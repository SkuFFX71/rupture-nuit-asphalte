(function (root, build) {
  if (typeof module === 'object') module.exports = build();
  else root.RupturePhysics = build();
})(globalThis, function () {
  'use strict';

  const HZ = 120;
  const SUBSTEPS = 2;
  const GRAVITY = 9.81;
  const IDENTITY = { x: 0, y: 0, z: 0, w: 1 };
  const ZERO = { x: 0, y: 0, z: 0 };
  const UP = { x: 0, y: 1, z: 0 };
  const GRID = 48;
  const CELL = 1.5;
  const SECTOR = 24;
  const clamp = (n, min, max) => Math.min(max, Math.max(min, n));
  const v = (x, y, z) => ({ x, y, z });
  const add = (a, b) => v(a.x + b.x, a.y + b.y, a.z + b.z);
  const sub = (a, b) => v(a.x - b.x, a.y - b.y, a.z - b.z);
  const mul = (a, s) => v(a.x * s, a.y * s, a.z * s);
  const dot = (a, b) => a.x * b.x + a.y * b.y + a.z * b.z;
  const cross = (a, b) => v(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
  const norm = a => mul(a, 1 / (Math.hypot(a.x, a.y, a.z) || 1));
  function rotate(q, a) {
    const t = mul(cross(q, a), 2);
    return add(a, add(mul(t, q.w), cross(q, t)));
  }

  function groundNormal(height, point) {
    const d = .22, { x, z } = point;
    return norm(v(height(x - d, z) - height(x + d, z), 2 * d, height(x, z - d) - height(x, z + d)));
  }

  function castHeightRay(height, origin, down, limit) {
    const signedHeight = a => origin.y + down.y * a - height(origin.x + down.x * a, origin.z + down.z * a);
    let a = 0, fa = signedHeight(0);
    if (fa <= 0 || down.y >= -.08) return null;
    let b = limit, fb = signedHeight(b);
    if (fb > 0) return null;
    for (let i = 0; i < 5; i++) {
      const x = (a * fb - b * fa) / (fb - fa);
      const f = signedHeight(x);
      if (Math.abs(f) < .0008) return x;
      if (f > 0) { a = x; fa = f; }
      else { b = x; fb = f; }
    }
    return (a * fb - b * fa) / (fb - fa);
  }

  function makeSuspension(config) {
    const wheels = [];
    for (const front of [true, false]) {
      const chassis = config.chassis;
      const track = front ? chassis.frontTrack : chassis.rearTrack;
      const radius = front ? config.wheel.frontRadius : config.wheel.rearRadius;
      const tune = front ? config.suspension.front : config.suspension.rear;
      for (const side of [-1, 1]) wheels.push({ front, side, radius, tune, mount: v(side * track / 2, tune.mountHeight, (front ? 1 : -1) * chassis.wheelbase / 2) });
    }
    return wheels;
  }

  const suspension = {
    reset(car) {
      car.wheels = makeSuspension(car.config);
      for (const wheel of car.wheels) {
        wheel.hit = null;
        wheel.load = 0;
        wheel.normal = UP;
        wheel.length = wheel.tune.rest;
      }
    },
    step(car, input, dt) {
      const at = car.body.translation(), orientation = car.body.rotation();
      const down = rotate(orientation, v(0, -1, 0));
      const height = car.ground.height;
      for (const wheel of car.wheels) {
        const tune = wheel.tune;
        const origin = add(at, rotate(orientation, wheel.mount));
        const limit=tune.droop+wheel.radius;
        const ground=castHeightRay(height,origin,down,limit);
        const deck=car.bridgeHandles?.size && down.y<-.08
          ? car.world.castRayAndGetNormal(new car.rapier.Ray(origin,down),limit,true,
            undefined,undefined,undefined,car.body,collider=>car.bridgeHandles.has(collider.handle))
          : null;
        const onDeck=deck?.normal.y>.3&&(ground===null||deck.timeOfImpact<ground);
        const distance=onDeck?deck.timeOfImpact:ground;
        const lastLength = wheel.length;
        wheel.length = distance === null ? tune.droop : clamp(distance - wheel.radius, tune.min, tune.droop);
        const normal = onDeck?deck.normal:distance===null?UP:groundNormal(height, add(origin, mul(down, distance)));
        const point = distance === null ? null : add(origin, mul(down, distance));
        const compression = tune.rest - wheel.length;
        const damperSpeed = car.config.suspension.maxDamperSpeed;
        const compressionSpeed = wheel.hit && point ? clamp((lastLength - wheel.length) / dt, -damperSpeed, damperSpeed) : 0;
        const bump = Math.max(0, tune.min + tune.bumpStopTravel - wheel.length);
        wheel.load = point ? Math.max(0, compression * tune.spring + compressionSpeed * (compressionSpeed >= 0 ? tune.bump : tune.rebound) + bump * tune.bumpStop) : 0;
        wheel.hit = point;
        wheel.normal = normal;
        if (point && car.config.tires) {
          const tires = car.config.tires;
          wheel.surface = car.ground.surface(point.x, point.z,onDeck);
          // La météo (si le terrain la fournit) module l'adhérence : chaussée mouillée, aquaplaning.
          const speed = Math.hypot(car.body.linvel().x, car.body.linvel().z);
          const grip = car.ground.grip ? car.ground.grip(wheel.surface, speed, tires.surface) : tires.surface[wheel.surface] ?? tires.surface.asphalt;
          const driveGrip = tires.driveSurface?.[wheel.surface] ?? grip;
          const response = 1 - Math.exp(-dt / tires.gripResponseSeconds);
          wheel.grip = (wheel.grip ?? grip) + (grip - (wheel.grip ?? grip)) * response;
          wheel.driveGrip = (wheel.driveGrip ?? driveGrip) + (driveGrip - (wheel.driveGrip ?? driveGrip)) * response;
        }
      }
      for (let axle = 0; axle < car.wheels.length; axle += 2) {
        const left = car.wheels[axle], right = car.wheels[axle + 1];
        if (!left.hit || !right.hit) continue;
        const force = (right.length - left.length) * left.tune.antiRoll;
        left.load += force;
        right.load -= force;
      }
      for (const wheel of car.wheels) {
        wheel.load = clamp(wheel.load, 0, car.config.suspension.maxNormalLoad);
        if (wheel.hit && wheel.load > 0) car.body.addForceAtPoint(mul(wheel.normal, wheel.load), wheel.hit, true);
      }
    }
  };

  function magic(slip, { b, c, e }) {
    const scaled = b * slip;
    return Math.sin(c * Math.atan(scaled - e * (scaled - Math.atan(scaled))));
  }

  function tireGrip(wheel, cfg, surface = wheel.grip) {
    const loadFactor = (Math.max(cfg.minLoadForSensitivity, wheel.load) / cfg.referenceLoad) ** -cfg.loadSensitivity;
    const temp = Math.abs(wheel.temperature - cfg.optimalTemperature) / cfg.temperatureGripWidth;
    const tempFactor = 1 - Math.min(cfg.maximumTemperatureGripLoss, temp * temp * cfg.temperatureGripGain);
    return wheel.load * surface * loadFactor * tempFactor * (1 - cfg.wornGripLoss * wheel.wear) * (wheel.flat ? .38 : 1);
  }

  function wheelOmega(previous, drive, brake, inertia, dt, radius, groundOmega, force) {
    const external = previous * inertia / dt + drive - force(0) * radius;
    if (Math.abs(external) <= brake) return 0;
    const free = previous + dt / inertia * (drive - Math.sign(external) * brake);
    let lo = Math.min(free, groundOmega), hi = Math.max(free, groundOmega);
    if (hi - lo < .0001) return free;
    for (let i = 0; i < 14; i++) {
      const omega = (lo + hi) * .5;
      const residual = omega - free + dt / inertia * radius * force(omega);
      if (residual > 0) hi = omega;
      else lo = omega;
    }
    return (lo + hi) * .5;
  }

  const tires = {
    reset(car) {
      for (const wheel of car.wheels) Object.assign(wheel, { omega: 0, angle: 0, steer: 0, slip: 0, slipAngle: 0, temperature: car.config.tires.initialTemperature, wear: 0, force: ZERO, usage: 0, drive: 0, brake: 0 });
    },
    step(car, input, dt) {
      const body = car.body, cfg = car.config.tires, inertia = car.config.wheel.inertia;
      const brakes = car.config.brakes;
      const brakingGripBlend = clamp((input.brake || 0) / (brakes?.fullGripPedal ?? 1), 0, 1);
      const orientation = body.rotation();
      const center = body.worldCom(), velocity = body.linvel(), angular = body.angvel();
      for (const wheel of car.wheels) {
        wheel.force = ZERO; wheel.usage = 0;
        if (!wheel.hit || wheel.load < 1) {
          const omega = wheel.omega + wheel.drive / inertia * dt;
          wheel.omega = Math.sign(omega) * Math.max(0, Math.abs(omega) - wheel.brake / inertia * dt);
          wheel.slip = wheel.slipAngle = 0;
        } else {
          const kind = wheel.surface;
          const lateralCurve = wheel.front ? cfg.frontLateral : cfg.rearLateral;
          const axleDamage=wheel.front?car.damage.front:car.damage.rear;
          const sideDamage=wheel.side<0?car.damage.left:car.damage.right;
          const lateralMu=(wheel.front?cfg.muYFront:cfg.muYRear)*(1-.22*Math.max(axleDamage,sideDamage));
          const heading = rotate(orientation, v(Math.sin(wheel.steer), 0, Math.cos(wheel.steer)));
          const forward = norm(sub(heading, mul(wheel.normal, dot(heading, wheel.normal))));
          const side = cross(wheel.normal, forward);
          const speed = add(velocity, cross(angular, sub(wheel.hit, center)));
          const longitudinal = dot(speed, forward), lateral = dot(speed, side);
          const floor = Math.max(cfg.slipSpeedFloor, Math.abs(longitudinal));
          wheel.slipAngle = Math.atan2(lateral, floor);
          const base = tireGrip(wheel, cfg);
          const maxX = cfg.muX * base, maxY = lateralMu * base;
          const curveDemand=magic(wheel.slipAngle,lateralCurve);
          const normalRoad=!car.config.driftAssist&&!input.handbrake&&(kind==='asphalt'||kind==='wet');
          // Retain a progressive sliding-force tail rather than abruptly losing lateral force after the peak.
          const slipFloor=normalRoad?.76*clamp(Math.abs(wheel.slipAngle)/.20,0,1):0;
          const sideDemand=-Math.sign(wheel.slipAngle)*Math.max(Math.abs(curveDemand),slipFloor);
          const slipRatio = omega => (omega * wheel.radius - longitudinal) / floor;
          const rawX = omega => magic(slipRatio(omega), cfg.longitudinal);
          const rawY = omega => {
            const slide = clamp((Math.abs(slipRatio(omega)) - cfg.combinedSlideStart) / (cfg.combinedSlideFull - cfg.combinedSlideStart), 0, 1);
            return sideDemand * (1 - Math.min(cfg.combinedSlideLoss, car.config.driftAssist ? .24 : .40) * slide);
          };
          const service = wheel.serviceBrake || 0;
          const serviceGrip = service > 0 && (wheel.front || !input.handbrake)
            ? 1 + ((brakes?.brakingGrip?.[kind] ?? 1) - 1) * brakingGripBlend
            : 1;
          const powered = input.throttle > 0 && car.engine?.reaction > 0 && !service && !input.handbrake;
          const driveGrip = powered && wheel.grip > 0 ? wheel.driveGrip / wheel.grip : 1;
          const force = omega => {
            const x = rawX(omega);
            const gripScale = powered && x * wheel.drive > 0 ? driveGrip : x * longitudinal < 0 ? serviceGrip : 1;
            return maxX * gripScale * x / Math.max(1, Math.hypot(x, rawY(omega)));
          };
          let brake=wheel.brake;
          if((input.abs??brakes?.abs)&&service>0&&Math.abs(longitudinal)>brakes.absMinSpeed&&
            (wheel.front||!input.handbrake)){
            const sign=Math.sign(longitudinal);
            const target=(longitudinal-sign*brakes.absSlip*floor)/wheel.radius;
            // Limit the caliper torque to the slip the contact patch can sustain this step.
            const available=sign*((wheel.omega-target)*inertia/dt+wheel.drive-wheel.radius*force(target));
            brake=Math.min(service,Math.max(0,available));
            wheel.absPressure=brake/service;
          }
          wheel.omega = wheelOmega(wheel.omega, wheel.drive, brake, inertia, dt, wheel.radius, longitudinal / wheel.radius, force);
          wheel.slip = slipRatio(wheel.omega);
          const lateralDemand = rawY(wheel.omega);
          const demand = Math.hypot(rawX(wheel.omega), lateralDemand);
          const fx = force(wheel.omega), fy = maxY * lateralDemand / Math.max(1, demand);
          const rolling = (cfg.rollingResistance[kind] ?? cfg.rollingResistance.asphalt) * (wheel.flat ? 6 : 1) * wheel.load * clamp(longitudinal / cfg.rollingSpeedFloor, -1, 1);
          wheel.force = add(mul(forward, fx - rolling), mul(side, fy));
          wheel.usage = Math.min(1, demand);
          body.addForceAtPoint(wheel.force, wheel.hit, true);
          const heat = Math.abs(fx * (wheel.omega * wheel.radius - longitudinal)) + Math.abs(fy * lateral);
          wheel.temperature += dt * heat / cfg.heatCapacity;
          wheel.wear = Math.min(1, wheel.wear + dt * heat / cfg.wearEnergy);
        }
        wheel.temperature += (cfg.ambientTemperature - wheel.temperature) * cfg.cooling * dt;
        if(car.config.brakes){
          const tune=car.config.brakes;
          const heat=wheel.serviceBrake*wheel.absPressure*Math.abs(wheel.omega);
          wheel.brakeTemperature+=dt*(heat/tune.heatCapacity-tune.cooling*(wheel.brakeTemperature-tune.ambientTemperature));
        }
        wheel.angle += wheel.omega * dt;
      }
    }
  };

  const RPM = 60 / (2 * Math.PI);
  function sampleTorque(curve, rpm) {
    for (let i = 1; i < curve.length; i++) {
      const [rpmTo, torqueTo] = curve[i];
      if (rpm > rpmTo) continue;
      const [rpmFrom, torqueFrom] = curve[i - 1];
      return torqueFrom + (torqueTo - torqueFrom) * clamp((rpm - rpmFrom) / (rpmTo - rpmFrom), 0, 1);
    }
    return curve.at(-1)[1];
  }

  const engine = {
    reset(car) {
      car.engine = { omega: car.config.engine.idleRpm / RPM, torque: 0, reaction: 0, limited: false, boost: 0, temperature: 90, overheating: false };
    },
    step(car, input, dt) {
      const cfg = car.config.engine, state = car.engine;
      const rpm = state.omega * RPM;
      state.limited = rpm >= cfg.redlineRpm || (state.limited && rpm > cfg.redlineRpm - cfg.limiterHysteresisRpm);
      const requested=clamp(input.throttle||0,0,1);
      const rearSlip=Math.max(0,...car.wheels.filter(w=>!w.front).map(w=>Math.abs(w.slip||0)-.7));
      const modulation=car.config.driftAssist&&!input.handbrake?1-.27*clamp(rearSlip/1.1,0,1):1;
      const stable=roadStability(car,input);
      const roadModulation=stable?1-stable.blend*Math.max(stable.oversteer*.68,stable.yawExcess*.32):1;
      let throttle=requested*modulation*roadModulation*(1-.72*car.damage.engine);
      // Liquide de refroidissement : ~90 °C normalement. Un radiateur abîmé chauffe en charge ;
      // au-delà de 118 °C le calculateur passe en mode dégradé (puissance réduite) jusqu'à 108 °C.
      const radiator=car.damage.radiator||0;
      const heatTarget=90+radiator*(40+45*requested);
      state.temperature+=(heatTarget-state.temperature)*(1-Math.exp(-dt/(heatTarget>state.temperature?45:70)));
      state.overheating=state.temperature>118||(state.overheating&&state.temperature>108);
      if(state.overheating)throttle=Math.min(throttle,.4);
      // Turbo : la courbe de couple correspond à la pression pleine ; la pression monte avec un temps de réponse
      // et seulement au-dessus du régime où le turbo commence à souffler (temps de réponse réel du turbo).
      const turbo=cfg.turbo;
      if(turbo){
        const spool=clamp((rpm-turbo.spoolRpm)/Math.max(1,turbo.fullRpm-turbo.spoolRpm),0,1);
        const target=throttle*spool;
        const tau=target>state.boost?turbo.response:turbo.response*.45;
        state.boost+=(target-state.boost)*(1-Math.exp(-dt/tau));
        throttle=throttle*(1-turbo.share)+turbo.share*state.boost;
      }
      const drag = cfg.engineBrakeBase + cfg.engineBrakePerRad * state.omega;
      const idleTorque = drag + (cfg.idleRpm / RPM - state.omega) * cfg.idleGain;
      state.torque = (state.limited ? 0 : sampleTorque(cfg.torqueCurve, rpm) * throttle)
        + (1 - throttle) * clamp(idleTorque, 0, cfg.maxIdleTorque) - drag * (1 - throttle);
      const target = car.transmission?.grassEngineTarget;
      if (target !== undefined && state.omega > target) {
        // Match engine torque to the load the tires can accept while the clutch is slipping.
        const correction = (target - state.omega) * cfg.flywheelInertia / car.config.transmission.grassTraction.engineResponseSeconds;
        state.torque = Math.min(state.torque, Math.max(-drag, state.reaction + correction));
      }
      state.omega = Math.max(0, state.omega + dt * (state.torque - state.reaction) / cfg.flywheelInertia);
    }
  };

  function differentialBias(options) {
    return options.type === 'torsen' ? (options.torqueBias - 1) / (options.torqueBias + 1) : options.lockFraction;
  }

  function axleTorque(left, right, total, options, budgets) {
    const cap = options.preload + Math.abs(total) * differentialBias(options) * .5;
    let correction = options.type === 'open' ? 0 : clamp((left.omega - right.omega) * options.viscosity, -cap, cap);
    if (budgets && options.type !== 'open') {
      // Bias torque toward the loaded wheel within the differential's capacity.
      const sign = Math.sign(total), half = Math.abs(total) * .5;
      const lower = Math.max(-cap, half - budgets[0]), upper = Math.min(cap, budgets[1] - half);
      correction = sign * clamp(correction * sign, lower, upper);
    }
    left.drive = total * .5 - correction;
    right.drive = total * .5 + correction;
  }

  function grassAxleBudgets(left, right, fraction, car, traction) {
    if (traction === undefined || !fraction || (left.surface !== 'grass' && right.surface !== 'grass')) return null;
    const tires = car.config.tires;
    return [left, right].map(wheel => {
      if (!wheel.hit || wheel.load < 1) return 0;
      const lateral = magic(wheel.slipAngle, wheel.front ? tires.frontLateral : tires.rearLateral);
      return tires.muX * tireGrip(wheel, tires, wheel.driveGrip) * wheel.radius / Math.hypot(1, lateral) * traction;
    });
  }

  function grassAxleLimit([left, right], fraction, diff) {
    const shared = 2 * Math.min(left, right);
    if (diff.type === 'open') return shared / fraction;
    const biased = (shared + 2 * diff.preload) / (1 - differentialBias(diff));
    return Math.min(left + right, biased) / fraction;
  }

  function looseAxleBudget(left, right, fraction, car) {
    if (!fraction || ![left, right].some(wheel => wheel.surface === 'grass' || wheel.surface === 'dirt')) return Infinity;
    const budget = wheel => wheel.load * (wheel.grip || 0) * car.config.tires.muX * wheel.radius;
    const a = budget(left), b = budget(right);
    const diff = car.config.transmission.differential;
    const share = diff.type === 'open' ? 0 : diff.lockFraction;
    return (2 * Math.min(a, b) + share * Math.abs(a - b)) * car.config.transmission.looseTractionFraction / fraction;
  }

  const transmission = {
    reset(car) {
      car.transmission = { gear: 1, shiftTime: 0, manual: false, clutch: 0, output: 0 };
    },
    step(car, input, dt) {
      const cfg = car.config.transmission, state = car.transmission;
      const eng = car.engine, gears = cfg.forwardRatios;
      const rpm = eng.omega * RPM;
      const v = dot(car.body.linvel(), rotate(car.body.rotation(), { x: 0, y: 0, z: 1 }));
      state.manual = input.manual ?? state.manual;
      state.shiftTime = Math.max(0, state.shiftTime - dt);
      let target = state.gear;
      if (input.reverse && Math.abs(v) < 1) target = -1;
      else if (!input.reverse && state.gear === -1 && Math.abs(v) < 1) target = 1;
      else if (state.manual && car.shiftRequest && state.gear > 0) {
        const requested = clamp(state.gear + car.shiftRequest, 1, gears.length);
        const rpmAfterShift = Math.abs(v) / car.config.wheel.rearRadius * gears[requested - 1] * cfg.finalDrive * RPM;
        if (requested >= state.gear || rpmAfterShift < car.config.engine.redlineRpm) target = requested;
      }
      else if (!state.manual && target > 0 && state.shiftTime === 0) {
        const coupledRpm = Math.abs(v) / car.config.wheel.rearRadius * gears[target - 1] * cfg.finalDrive * RPM;
        if (rpm >= cfg.upshiftRpm && coupledRpm >= cfg.upshiftRpm * cfg.upshiftMinimumCoupling && state.clutch > .85 && input.throttle > .30) target = Math.min(gears.length, target + 1);
        else if (rpm < cfg.downshiftRpm && target > 1) target--;
      }
      car.shiftRequest = 0;
      if (target !== state.gear) {
        state.gear = target;
        state.shiftTime = state.manual ? cfg.manualShiftDuration : cfg.automaticShiftDuration;
      }
      const ratio = (target < 0 ? -cfg.reverseRatio : gears[target - 1]) * cfg.finalDrive;
      const [fl, fr, rl, rr] = car.wheels;
      const axleSpeed = ((fl.omega + fr.omega) * cfg.frontShare + (rl.omega + rr.omega) * (1 - cfg.frontShare)) * .5;
      const launch = clamp(Math.max(Math.abs(v) / cfg.coupledSpeed, (rpm - car.config.engine.idleRpm) / (cfg.clutchLaunchRpm - car.config.engine.idleRpm) * input.throttle), 0, 1);
      const engage = state.shiftTime > 0 || (input.handbrake && cfg.frontShare < .5) ? 0 : launch * (1 - clamp(input.clutch || 0, 0, 1));
      state.clutch = engage;
      const capacity = cfg.clutchCapacity * engage;
      eng.reaction = clamp((eng.omega - axleSpeed * ratio) * cfg.clutchStiffness * engage, -capacity, capacity);
      state.grassEngineTarget = undefined;
      let frontBudgets, rearBudgets;
      if (eng.reaction > 0 && input.throttle > 0) {
        const frontShare = cfg.frontShare, rearShare = 1 - frontShare;
        const grass = cfg.grassTraction;
        let traction = grass?.torqueFraction;
        if (grass?.launchTorqueFraction !== undefined) {
          const blend = clamp(Math.abs(v) * 3.6 / grass.launchBlendKmh, 0, 1);
          traction = grass.launchTorqueFraction + (traction - grass.launchTorqueFraction) * blend;
        }
        frontBudgets = grassAxleBudgets(fl, fr, frontShare, car, traction);
        rearBudgets = grassAxleBudgets(rl, rr, rearShare, car, traction);
        const frontLimit = frontBudgets ? grassAxleLimit(frontBudgets, frontShare, cfg.differential) : looseAxleBudget(fl, fr, frontShare, car);
        const rearLimit = rearBudgets ? grassAxleLimit(rearBudgets, rearShare, cfg.differential) : looseAxleBudget(rl, rr, rearShare, car);
        const available = Math.min(frontLimit, rearLimit) / Math.abs(ratio * cfg.efficiency);
        if (eng.reaction > available && (frontBudgets || rearBudgets)) {
          const coupledOmega = Math.abs(v * ratio) / car.config.wheel.rearRadius;
          state.grassEngineTarget = Math.max(cfg.clutchLaunchRpm / RPM, coupledOmega + cfg.grassTraction.rpmHeadroom / RPM);
        }
        eng.reaction = Math.min(eng.reaction, available);
      }
      state.output = eng.reaction * ratio * cfg.efficiency;
      axleTorque(fl, fr, state.output * cfg.frontShare, cfg.differential, frontBudgets);
      axleTorque(rl, rr, state.output * (1 - cfg.frontShare), cfg.differential, rearBudgets);
    }
  };

  const brakes = {
    reset(car) {
      for (const wheel of car.wheels) {
        wheel.absPressure = 1;
        wheel.brakeTemperature = car.config.brakes.ambientTemperature;
      }
    },
    step(car, input, dt) {
      const cfg = car.config.brakes, pedal = clamp(input.brake || 0, 0, 1);
      const stable=roadStability(car,input);
      // Selective braking generates a corrective yaw moment via the actual tire forces.
      const esc=stable?clamp((Math.abs(stable.error)-(stable.sport?.22:.10))/.45,0,1)*stable.blend:0;
      const correctSide=stable?Math.sign(stable.error):0;
      // Survirage : on freine surtout l'avant ; sous-virage : surtout l'arrière.
      const escFront=stable?.understeer ? .35 : 1, escRear=stable?.understeer ? 1 : .45;
      const serviceTorque = cfg.maxTorque * pedal * (1 + ((cfg.serviceBoost ?? 1) - 1) * pedal);
      for (const wheel of car.wheels) {
        wheel.absPressure=1;
        const fade = 1 - cfg.maximumFade * clamp((wheel.brakeTemperature - cfg.fadeFrom) / (cfg.fadeTo - cfg.fadeFrom), 0, 1);
        const bias = wheel.front ? cfg.frontBias : 1 - cfg.frontBias;
        const share=wheel.front?escFront:escRear;
        const intervention=stable&&wheel.side===correctSide&&wheel.hit?cfg.maxTorque*.32*share*esc*(1-.6*pedal):0;
        const service = (serviceTorque * bias * .5+intervention)*fade;
        wheel.serviceBrake=service;
        wheel.brake = service + (!wheel.front && input.handbrake ? cfg.handbrakeTorquePerRearWheel : 0);
      }
    }
  };

  function aeroForce(config, speed) { return .5 * config.airDensity * speed * speed; }

  const aero = {
    step(car) {
      const cfg = car.config.aero;
      const body = car.body, velocity = body.linvel(), orientation = body.rotation(), position = body.translation();
      const speed = Math.hypot(velocity.x, velocity.y, velocity.z);
      const pressure = aeroForce(cfg, speed);
      const center = add(position, rotate(orientation, v(0, cfg.centerOfPressureHeight, 0)));
      body.addForceAtPoint(mul(norm(velocity), -pressure * cfg.dragArea), center, true);
      const up = rotate(orientation, UP), half = car.config.chassis.wheelbase / 2;
      for (const [z, area] of [[half, cfg.frontDownforceArea], [-half, cfg.rearDownforceArea]]) {
        const point = add(position, rotate(orientation, v(0, 0, z)));
        body.addForceAtPoint(mul(up, -pressure * area), point, true);
      }
    }
  };

  // Road stability assistance: use measured tire contact, not a velocity clamp.
  // Modes ESP : 'on' (standard), 'sport' (intervient plus tard), 'off' (coupé).
  // L'ESP ne touche jamais au volant : il agit seulement par freinage sélectif et réduction des gaz.
  function roadStability(car,input){
    const mode=input.esc??'on';
    if(mode==='off'||car.config.stabilityAssist===false||car.config.driftAssist||input.handbrake)return null;
    const sport=mode==='sport';
    const contacts=car.wheels.filter(w=>w.hit&&w.load>150);
    if(contacts.length<3||contacts.some(w=>w.surface!=='asphalt'&&w.surface!=='wet'))return null;
    const q=car.body.rotation(),velocity=car.body.linvel();
    const forward=rotate(q,v(0,0,1)),right=rotate(q,v(1,0,0));
    const speed=dot(velocity,forward),lateral=dot(velocity,right);
    if(speed<8)return null;
    const beta=Math.atan2(lateral,speed),yaw=car.body.angvel().y;
    const grip=contacts.reduce((sum,w)=>sum+(w.grip??1),0)/contacts.length;
    const mu=Math.min(car.config.tires.muYFront,car.config.tires.muYRear)*grip;
    const lateralBudget=GRAVITY*clamp(mu,.35,1.35)*.86;
    const blend=clamp((speed-8)/9,0,1);
    const maxAngle=Math.atan(car.config.chassis.wheelbase*lateralBudget/(speed*speed));
    const desiredYaw=clamp(speed*Math.tan(car.rack)/car.config.chassis.wheelbase,-lateralBudget/speed,lateralBudget/speed);
    // The velocity vector should align with the heading; a positive beta calls for positive yaw.
    const desired=desiredYaw+clamp(beta*2.0,-.55,.55);
    const error=desired-yaw;
    const oversteer=clamp((Math.abs(beta)-(sport?.10:.045))/.17,0,1);
    const yawExcess=clamp((Math.abs(error)-(sport?.22:.10))/.60,0,1);
    // Sous-virage : la voiture tourne moins que ce que demandent les roues avant.
    const understeer=Math.abs(yaw)<Math.abs(desiredYaw)&&yaw*desiredYaw>=0;
    return {speed,beta,yaw,blend,maxAngle,desiredYaw,error,oversteer,yawExcess,grip,sport,understeer};
  }

  const steering = {
    reset(car) { car.rack = 0; car.feedback = 0; },
    step(car, input, dt) {
      const cfg = car.config.steering, chassis = car.config.chassis;
      const velocity = car.body.linvel(), speed = Math.hypot(velocity.x, velocity.z);
      const command = clamp(input.steer || 0, -1, 1);
      const orientation = car.body.rotation();
      const side = rotate(orientation, v(1, 0, 0));
      const forward = rotate(orientation, v(0, 0, 1));
      const along = dot(velocity, forward);
      const slide = Math.atan2(dot(velocity, side), Math.max(1, along));
      // Un volant physique (input.directSteer) agit en direct, avec une démultiplication fixe comme une vraie crémaillère.
      // L'aide qui réduit le braquage avec la vitesse ne concerne que le clavier et la manette.
      let available = input.directSteer ? 1 : Math.max(cfg.minimumHighSpeedFraction, 1 / (1 + (speed / cfg.highSpeedReference) ** 2));
      if (!input.directSteer && along > 4 && command * slide > 0 && command * car.body.angvel().y < 0) {
        const correction = clamp((Math.abs(slide) - cfg.counterSteerStart) / (cfg.counterSteerFull - cfg.counterSteerStart), 0, 1);
        available += Math.max(0, cfg.counterSteerMinimumFraction - available) * correction;
      }
      const curve=input.directSteer?1:cfg.steeringCurve;
      let target=Math.sign(command)*Math.abs(command)**curve*available*cfg.maxWheelAngle;
      if(car.config.driftAssist&&along>4&&!input.handbrake){
        const blend=clamp((Math.abs(slide)-.12)/.30,0,1)*.38*(1-.7*Math.abs(command));
        const correction=clamp(slide-.10*car.body.angvel().y,-cfg.maxWheelAngle,cfg.maxWheelAngle);
        target+=(correction-target)*blend;
      }
      const damage=car.damage;
      target=clamp(target*(1-.22*damage.front)+.045*(damage.right-damage.left),-cfg.maxWheelAngle,cfg.maxWheelAngle);
      const rate = Math.abs(target) > Math.abs(car.rack) ? cfg.rackRate : cfg.returnRate;
      car.rack += clamp(target - car.rack, -rate * dt, rate * dt);
      const curvature = Math.tan(car.rack) / chassis.wheelbase;
      let align = 0;
      for (const wheel of car.wheels) {
        if (!wheel.front) continue;
        wheel.steer = Math.atan(chassis.wheelbase * curvature / (1 - wheel.mount.x * curvature));
        align -= dot(wheel.force, side) * (cfg.casterTrail + cfg.pneumaticTrail * (1 - wheel.usage));
      }
      car.feedback = clamp(align / cfg.feedbackScale, -1, 1);
    }
  };

  function buildingCollider(rapier, building) {
    const {polygon,rings,roofFaces,w,d,h,y,x,z} = building;
    if (!polygon) return rapier.ColliderDesc.cuboid(w/2,h/2,d/2).setTranslation(x,y+h/2,z);
    const vertices = [], triangles = [], count=polygon.length/2;
    for (let i=0;i<count;i++) vertices.push(polygon[i*2],0,polygon[i*2+1],polygon[i*2],h,polygon[i*2+1]);
    for (let r=0;r<rings.length;r++) {
      const start=rings[r], end=rings[r+1]||count;
      for (let j=start;j<end;j++) {
        const a=j*2,b=(j+1===end?start:j+1)*2;
        triangles.push(a,a+1,b,b,a+1,b+1);
      }
    }
    for (const face of roofFaces) triangles.push(face*2+1);
    return rapier.ColliderDesc.trimesh(new Float32Array(vertices),new Uint32Array(triangles)).setTranslation(x,y,z);
  }

  class Vehicle {
    constructor(rapier, config, ground) {
      this.rapier = rapier;
      this.config = config;
      this.ground = ground;
      this.world = new rapier.World(v(0, -GRAVITY, 0));
      this.world.timestep = 1 / (HZ * SUBSTEPS);
      this.world.integrationParameters.numSolverIterations = 8;
      this.world.integrationParameters.maxCcdSubsteps = 2;
      const chassis = config.chassis;
      const desc = rapier.RigidBodyDesc.dynamic()
        .setAdditionalMassProperties(chassis.mass, chassis.centerOfMass, chassis.inertia, IDENTITY)
        .setAngularDamping(chassis.angularDamping).setCcdEnabled(true).setCanSleep(false);
      this.body = this.world.createRigidBody(desc);
      this.chassisColliders=[];
      for (const shape of chassis.colliders) {
        const collider = rapier.ColliderDesc.cuboid(...shape.half)
          .setTranslation(...shape.center).setDensity(0)
          .setFriction(chassis.bodyFriction).setRestitution(chassis.restitution);
        this.chassisColliders.push(this.world.createCollider(collider, this.body));
      }
      this.body.recomputeMassPropertiesFromColliders();
      this.sector = null;
      this.groundCollider = null;
      this.sceneryColliders = [];
      this.subsystems = config.suspension ? [suspension] : [];
      if (config.steering) this.subsystems.push(steering);
      if (config.transmission) this.subsystems.push(transmission);
      if (config.engine) this.subsystems.push(engine);
      if (config.brakes) this.subsystems.push(brakes);
      if (config.tires) this.subsystems.push(tires);
      if (config.aero) this.subsystems.push(aero);
      this.reset(0, 0, 0);
    }

    reset(x, z, yaw, surfaceY) {
      this.ensureGround(x, z);
      const position = v(x, (surfaceY??this.ground.height(x,z)) + this.config.chassis.spawnClearance, z);
      const orientation = { ...IDENTITY, y: Math.sin(yaw / 2), w: Math.cos(yaw / 2) };
      this.body.setTranslation(position, true);
      this.body.setRotation(orientation, true);
      this.body.setLinvel(ZERO, true);
      this.body.setAngvel(ZERO, true);
      this.body.resetForces(true);
      this.body.resetTorques(true);
      this.shiftRequest = 0;
      this.damage={front:0,rear:0,left:0,right:0,engine:0,lastImpact:0};
      this.damageRevision=(this.damageRevision||0)+1;
      this.impactCooldown=0;
      for (const system of this.subsystems) system.reset?.(this);
      this.current = this.snapshot();
      this.previous = this.current;
    }

    ensureGround(x, z) {
      const sx = Math.round(x / SECTOR), sz = Math.round(z / SECTOR);
      if (this.sector && this.sector[0] === sx && this.sector[1] === sz) return;
      const cx = sx * SECTOR, cz = sz * SECTOR;
      const vertices = new Float32Array((GRID + 1) ** 2 * 3);
      const indices = new Uint32Array(GRID * GRID * 6);
      for (let j = 0; j <= GRID; j++) {
        for (let i = 0; i <= GRID; i++) {
          const px = (i - GRID / 2) * CELL, pz = (j - GRID / 2) * CELL;
          const row = (j * (GRID + 1) + i) * 3;
          vertices[row] = px;
          vertices[row + 1] = this.ground.height(px + cx, pz + cz);
          vertices[row + 2] = pz;
          if (i === GRID || j === GRID) continue;
          const a = row / 3, b = a + GRID + 1;
          indices.set([a, b, a + 1, a + 1, b, b + 1], (j * GRID + i) * 6);
        }
      }
      if (this.groundCollider) this.world.removeCollider(this.groundCollider, false);
      this.groundCollider = this.world.createCollider(this.rapier.ColliderDesc.trimesh(vertices, indices, this.rapier.TriMeshFlags.FIX_INTERNAL_EDGES)
        .setTranslation(cx, 0, cz).setFriction(this.config.chassis.bodyFriction));
      for (const collider of this.sceneryColliders) this.world.removeCollider(collider, false);
      this.sceneryColliders.length = 0;
      for (const building of this.ground.buildings?.(cx, cz, GRID * CELL / 2) || []) {
        const collider = buildingCollider(this.rapier, building)
          .setFriction(this.config.chassis.bodyFriction);
        this.sceneryColliders.push(this.world.createCollider(collider));
      }
      this.sector = [sx, sz];
    }

    // Only solid scenery contacts count, excluding ordinary terrain forces.
    impactImpulse(){
      let total=0;
      for(const chassis of this.chassisColliders)this.world.contactPairsWith(chassis,other=>{
        if(other.handle===this.groundCollider?.handle||this.chassisColliders.some(c=>c.handle===other.handle))return;
        this.world.contactPair(chassis,other,manifold=>{
          for(let i=0;i<manifold.numContacts();i++)total+=Math.max(0,manifold.contactImpulse(i));
        });
      });
      return total;
    }
    applyImpact(impulse,before,after,orientation){
      const delta=sub(before,after);
      const speed=Math.min(impulse/this.config.chassis.mass,Math.hypot(delta.x,delta.z)*1.35);
      if(speed<1.5||this.impactCooldown>0)return;
      const severity=clamp((speed-1.5)/19,0,1);
      const right=dot(delta,rotate(orientation,v(1,0,0))),forward=dot(delta,rotate(orientation,v(0,0,1)));
      const zone=Math.abs(forward)>Math.abs(right)?(forward>0?'front':'rear'):(right>0?'right':'left');
      const d=this.damage;
      d[zone]=Math.min(1,d[zone]+severity*(1-.25*d[zone]));
      d.engine=Math.min(1,d.engine+severity*(zone==='front'?.60:zone==='rear'?.30:.20));
      if(zone==='front')d.radiator=Math.min(1,(d.radiator||0)+severity*.9);
      // Un choc violent contre une bordure ou un mur peut crever le pneu du côté touché.
      if(severity>.35&&Math.random()<(severity-.35)*1.3){
        const front=zone==='front'||(zone!=='rear'&&forward>0), side=zone==='left'?-1:zone==='right'?1:(right>0?1:-1);
        const wheel=this.wheels?.find(w=>w.front===front&&w.side===side);
        if(wheel&&!wheel.flat){wheel.flat=true;wheel.radius*=.9;d.flat=(d.flat||0)+1;}
      }
      d.lastImpact=speed*3.6;
      this.damageRevision++;
      this.impactCooldown=.11;
    }
    step(input) {
      const { x, z } = this.body.translation();
      this.ensureGround(x, z);
      this.previous = this.current;
      const before=this.body.linvel(),orientation=this.body.rotation();
      this.impactCooldown=Math.max(0,this.impactCooldown-1/HZ);
      let impulse=0;
      for (let substep = 0; substep < SUBSTEPS; substep++) {
        this.body.resetForces(false);
        this.body.resetTorques(false);
        const dt = this.world.timestep;
        for (const system of this.subsystems) system.step?.(this, input, dt);
        const preStep=this.body.linvel();
        this.world.step();
        const postStep=this.body.linvel();
        if(Math.hypot(preStep.x-postStep.x,preStep.z-postStep.z)>.30)impulse+=this.impactImpulse();
      }
      if(impulse>0)this.applyImpact(impulse,before,this.body.linvel(),orientation);
      this.current = this.snapshot();
    }

    snapshot() {
      return { position: this.body.translation(), orientation: this.body.rotation(),
        wheels: this.wheels?.map(w => ({ y: w.mount.y - w.length, angle: w.angle || 0, steer: w.steer || 0 })) || [] };
    }

    shift(change) { this.shiftRequest = Math.sign(change); }

    dispose() { this.world.free(); }
  }

  return { Vehicle, HZ, SUBSTEPS, GRAVITY, RPM, sampleTorque, roadStability, v, add, sub, mul, dot, cross, norm, rotate, clamp, ZERO, UP };
});
