// Coordinates use meters. The front of the normalized model faces +Z.
// Each wheel row is [axle Z, center height, half track, radius].
const e87 = {
  url: new URL('./bmw-116i-e87.glb?v=0.5.2', import.meta.url),
  wheels: [[-1.426, .322, .732, .314], [1.333, .322, .732, .314]],
  tyreWidths: [.198, .198],
  paintFamily: 3,
  normalScale: .26,
  clearcoat: .38,
  side: 'M366 116L339 100L308 86L250 79L252 108L261 120L335 123Z M228 81L199 81L167 85L171 118L230 119Z M164 86L148 89L138 98L146 117L166 118Z',
  frontGlass: 'M396 218L378 228L345 216L322 204L324 94L348 87L382 71L395 82Z',
  rearGlass: 'M118 235L90 234L76 207L70 153L74 102L89 68L116 70L111 120L111 179Z',
  rear: 'M208 136L222 133L239 135L249 141L246 151L227 154L211 148Z',
  amber: 'M210 137L228 136L238 139L235 144L212 144Z',
  reverse: 'M235 141L246 142L246 146L239 147Z',
  front: 'M210 159L220 152L235 149L256 150L265 154L265 164L245 169L216 170Z',
  frontAmber: 'M210 159L218 155L226 152L225 163L214 167Z',
};

export const models = {
  'bmw-116i': e87,
  'bmw-118i': { ...e87, tintFromCatalogue: true },
  'bmw-120i': { ...e87, tintFromCatalogue: true },
};
