// Rupture · synthèse sonore de la voiture (Web Audio, aucun échantillon enregistré).
// Moteur : fréquence d'allumage = régime / 60 × cylindres / 2, timbre selon la charge.
// Pneus : crissement d'après la glisse réelle des roues sur le bitume, gravillons sur terre et herbe.
// Ambiance : bruit de roulement et vent selon la vitesse.
(function (root, build) {
  if (typeof module === 'object') module.exports = build();
  else root.RuptureCarAudio = build();
})(globalThis, function () {
  'use strict';
  const clamp = (n, a, b) => Math.min(b, Math.max(a, n));

  function noiseBuffer(ctx, seconds = 2) {
    const buffer = ctx.createBuffer(1, Math.floor(ctx.sampleRate * seconds), ctx.sampleRate);
    const data = buffer.getChannelData(0);
    let brown = 0;
    for (let i = 0; i < data.length; i++) {
      const white = Math.random() * 2 - 1;
      // Mélange bruit blanc / brun : plus naturel pour le vent et le roulement.
      brown = (brown + .02 * white) / 1.02;
      data[i] = white * .55 + brown * 3.2;
    }
    return buffer;
  }

  function loop(ctx, buffer) {
    const source = ctx.createBufferSource();
    source.buffer = buffer; source.loop = true;
    source.loopStart = Math.random(); source.start(0, Math.random() * buffer.duration);
    return source;
  }

  // Harmoniques d'un échappement : fondamentale d'allumage forte, ordres pairs plus doux.
  function exhaustWave(ctx) {
    const real = new Float32Array(16), imag = new Float32Array(16);
    const amp = [0, 1, .62, .44, .36, .26, .21, .15, .13, .1, .08, .07, .05, .045, .035, .03];
    for (let i = 1; i < 16; i++) imag[i] = amp[i];
    return ctx.createPeriodicWave(real, imag);
  }

  function create(ctx, destination = ctx.destination) {
    const master = ctx.createGain(); master.gain.value = 0; master.connect(destination);
    const noise = noiseBuffer(ctx);

    // Moteur
    const engineFilter = ctx.createBiquadFilter(); engineFilter.type = 'lowpass'; engineFilter.Q.value = 1.1;
    const engineGain = ctx.createGain(); engineGain.gain.value = 0;
    engineFilter.connect(engineGain).connect(master);
    const firing = ctx.createOscillator(); firing.setPeriodicWave(exhaustWave(ctx));
    const firingGain = ctx.createGain(); firingGain.gain.value = .55;
    firing.connect(firingGain).connect(engineFilter); firing.start();
    // Ordre vilebrequin (½ allumage) : donne le grain et l'irrégularité.
    const crank = ctx.createOscillator(); crank.type = 'triangle';
    const crankGain = ctx.createGain(); crankGain.gain.value = .22;
    crank.connect(crankGain).connect(engineFilter); crank.start();
    // Légère modulation d'amplitude au rythme du vilebrequin : pulsations d'échappement.
    const pulse = ctx.createOscillator(); pulse.type = 'sine';
    const pulseDepth = ctx.createGain(); pulseDepth.gain.value = .18;
    pulse.connect(pulseDepth).connect(firingGain.gain); pulse.start();
    // Combustion : bruit filtré autour de la fréquence d'allumage, fort en charge.
    const combustion = loop(ctx, noise);
    const combustionFilter = ctx.createBiquadFilter(); combustionFilter.type = 'bandpass'; combustionFilter.Q.value = 2.2;
    const combustionGain = ctx.createGain(); combustionGain.gain.value = 0;
    combustion.connect(combustionFilter).connect(combustionGain).connect(engineFilter);
    // Admission : sifflement aigu à haut régime et plein gaz.
    const intake = ctx.createOscillator(); intake.type = 'sawtooth';
    const intakeFilter = ctx.createBiquadFilter(); intakeFilter.type = 'bandpass'; intakeFilter.Q.value = 3;
    const intakeGain = ctx.createGain(); intakeGain.gain.value = 0;
    intake.connect(intakeFilter).connect(intakeGain).connect(master); intake.start();

    // Pneus sur bitume : crissement résonant.
    const squeal = loop(ctx, noise);
    const squealFilter = ctx.createBiquadFilter(); squealFilter.type = 'bandpass'; squealFilter.Q.value = 7;
    const squealGain = ctx.createGain(); squealGain.gain.value = 0;
    squeal.connect(squealFilter).connect(squealGain).connect(master);
    // Terre / herbe : gravillons et frottement sourd.
    const gravel = loop(ctx, noise);
    const gravelFilter = ctx.createBiquadFilter(); gravelFilter.type = 'bandpass'; gravelFilter.frequency.value = 420; gravelFilter.Q.value = .7;
    const gravelGain = ctx.createGain(); gravelGain.gain.value = 0;
    gravel.connect(gravelFilter).connect(gravelGain).connect(master);
    // Roulement et vent.
    const road = loop(ctx, noise);
    const roadFilter = ctx.createBiquadFilter(); roadFilter.type = 'lowpass'; roadFilter.frequency.value = 160;
    const roadGain = ctx.createGain(); roadGain.gain.value = 0;
    road.connect(roadFilter).connect(roadGain).connect(master);
    const wind = loop(ctx, noise);
    const windFilter = ctx.createBiquadFilter(); windFilter.type = 'bandpass'; windFilter.Q.value = .5;
    const windGain = ctx.createGain(); windGain.gain.value = 0;
    wind.connect(windFilter).connect(windGain).connect(master);

    let limiterPhase = 0;
    return {
      master,
      // state : {active, rpm, idleRpm, redlineRpm, cylinders, throttle, load, limited, speed, squeal, gravel, wet, volume, brightness}
      update(state, dt = 1 / 30) {
        const t = ctx.currentTime;
        const set = (param, value, tau) => param.setTargetAtTime(value, t, tau);
        if (!state.active) { set(master.gain, 0, .12); return; }
        set(master.gain, clamp(state.volume ?? 1, 0, 2), .1);
        const cylinders = clamp(state.cylinders || 4, 1, 16);
        const rpm = clamp(state.rpm || 0, 300, 12000);
        const rev = clamp((rpm - state.idleRpm) / Math.max(1, state.redlineRpm - state.idleRpm), 0, 1);
        const load = clamp(state.load ?? state.throttle ?? 0, 0, 1);
        const fire = rpm / 60 * cylinders / 2;
        set(firing.frequency, fire, .03);
        set(crank.frequency, fire / 2, .03);
        set(pulse.frequency, rpm / 60, .03);
        set(combustionFilter.frequency, fire * 1.5, .05);
        // Rupteur : coupures rapides de l'allumage au régime maxi.
        limiterPhase = (limiterPhase + dt * 18) % 1;
        const cut = state.limited && limiterPhase < .45 ? .25 : 1;
        // En charge, le son s'ouvre (filtre plus haut, plus de combustion). Au lâcher : feutré.
        const brightness = state.brightness ?? 1;
        set(engineFilter.frequency, (220 + fire * (2.2 + 3.4 * load) + 1400 * rev * load) * brightness, .06);
        set(engineGain.gain, (.075 + .09 * load + .05 * rev) * cut, .045);
        set(combustionGain.gain, (.04 + .5 * load) * (.4 + .6 * rev), .06);
        set(intake.frequency, fire * 2, .04);
        set(intakeFilter.frequency, 900 + 2600 * rev, .08);
        set(intakeGain.gain, .012 * load * rev * rev, .08);

        const speed = Math.max(0, state.speed || 0);
        const squealAmount = clamp(state.squeal || 0, 0, 1);
        set(squealFilter.frequency, (state.wet ? 1500 : 1050) + 380 * squealAmount + speed * 4, .05);
        set(squealGain.gain, squealAmount * (state.wet ? .05 : .16) * clamp(speed / 4, 0, 1), .04);
        set(gravelGain.gain, clamp(state.gravel || 0, 0, 1) * clamp(speed / 12, 0, 1) * .22, .08);
        set(roadGain.gain, clamp(speed / 40, 0, 1) * (state.wet ? .16 : .1), .1);
        set(windFilter.frequency, 380 + speed * 14, .2);
        set(windGain.gain, clamp((speed / 55) ** 2, 0, 1) * .14, .15);
      },
      dispose() { try { master.disconnect(); } catch {} }
    };
  }

  // Quantité de crissement à partir des roues de la simulation (0 à 1).
  function tireNoise(wheels) {
    let squeal = 0, gravel = 0, wet = false;
    for (const wheel of wheels || []) {
      if (!wheel.hit || wheel.load < 200) continue;
      const slide = Math.max(Math.abs(wheel.slip || 0) - .12, Math.abs(wheel.slipAngle || 0) - .085);
      const amount = clamp(slide / .35, 0, 1) * clamp(wheel.load / 4000, .4, 1.2);
      if (wheel.surface === 'grass' || wheel.surface === 'dirt') gravel = Math.max(gravel, .55 + amount * .45);
      else { squeal = Math.max(squeal, amount); if (wheel.surface === 'wet') wet = true; }
    }
    return { squeal: clamp(squeal, 0, 1), gravel: clamp(gravel, 0, 1), wet };
  }

  return { create, tireNoise };
});
