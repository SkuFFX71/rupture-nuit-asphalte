const GREEN_SECONDS = 25;
const AMBER_SECONDS = 3;
const PHASE_SECONDS = GREEN_SECONDS + AMBER_SECONDS + 2;

export const LIGHT_ASPECT = Object.freeze({ red: 0, amber: 1, green: 2 });

export function signalAspect(seconds, junction, phase, phaseCount) {
  const cycle = phaseCount * PHASE_SECONDS;
  const offset = junction % cycle;
  const time = ((seconds + offset) % cycle + cycle) % cycle;
  if (Math.floor(time / PHASE_SECONDS) !== phase) return LIGHT_ASPECT.red;
  const tick = time % PHASE_SECONDS;
  if (tick < GREEN_SECONDS) return LIGHT_ASPECT.green;
  if (tick < GREEN_SECONDS + AMBER_SECONDS) return LIGHT_ASPECT.amber;
  return LIGHT_ASPECT.red;
}
