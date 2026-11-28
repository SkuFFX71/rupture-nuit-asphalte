// Coordinates use meters. The front of the normalized model faces +Z.
// Each wheel row is [axle Z, center height, half track, radius].
const e87 = {
  url: new URL('./bmw-116i-e87.glb?v=0.5.2', import.meta.url),
  wheels: [[-1.426, .322, .732, .314], [1.333, .322, .732, .314]],
  tyreWidths: [.198, .198],
  fittedWheels: true,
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

const e30 = {
  url: new URL('./bmw-m3-e30.glb?v=0.5.3', import.meta.url),
  wheels: [[-1.215, .305, .715, .307], [1.411, .305, .715, .307]],
  tyreWidths: [.224, .224],
  fittedWheels: true,
  paintFamily: 1,
  normalScale: .32,
  clearcoat: .43,
  rimColor: 0xb2b7bf,
  side: 'M347 109L324 93L246 93L247 126L349 126Z M238 93L191 94L170 106L150 125L236 126Z',
  frontGlass: 'M395 200L380 222L355 217L332 205L332 93L355 81L381 70L395 96Z',
  rearGlass: 'M170 207L145 219L119 227L108 212L107 87L118 70L147 80L170 92Z',
  rear: 'M213 153L258 152L264 158L262 171L216 174L213 164Z',
  amber: 'M214 156L227 154L227 162L215 162Z',
  reverse: 'M246 156L256 156L258 162L246 161Z',
  front: 'M221 157L230 155L263 155L275 159L272 172L225 178L219 171Z',
  frontAmber: 'M225 187L239 185L241 192L226 193Z',
};

export const models = {
  'bmw-116i': e87,
  'bmw-118i': { ...e87, tintFromCatalogue: true },
  'bmw-120i': { ...e87, tintFromCatalogue: true },
  'm3-e30': e30,
};
