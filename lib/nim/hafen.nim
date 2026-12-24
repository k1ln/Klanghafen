## Klanghafen's building blocks in Nim. The same blocks with the same numbers as
## lib/c/hafen_lib.h; docs/library.md lists them.
##
##   import hafen
##   var osc: Osc                                # blocks are globals: nothing allocates
##   osc.init(sampleRate)                        # in hafen_prepare
##   let x = osc.saw().through(filter).through(reverb)
##
## The reverbs, chorus, pitch shifter and instruments are ports of the Synthesis ToolKit (STK)
## by Perry R. Cook and Gary P. Scavone: lib/LICENSE-STK.txt.
import std/math

const
  tau32 = 6.28318530718'f32
  pi32 = 3.14159265359'f32

func db*(value: float32): float32 = pow(10'f32, value / 20'f32)
func noteHz*(key: float32): float32 = 440'f32 * pow(2'f32, (key - 69'f32) / 12'f32)

template through*(x: float32, effect: untyped): float32 =
  ## Sends a sample through an effect: x.through(filter).through(reverb)
  effect.tick(x)

# ---- noise: white, -1..1, the same series every time

type Noise* = object
  state: uint32

proc init*(n: var Noise) = n.state = 22222'u32
proc tick*(n: var Noise): float32 =
  n.state = n.state * 1664525'u32 + 1013904223'u32
  float32(cast[int32](n.state)) / 2147483648'f32

# ---- oscillator

type Osc* = object
  rate, phase, step: float32

func blep(at, step: float32): float32 =
  var t = at
  if t < step:
    t /= step
    return t + t - t * t - 1'f32
  if t > 1'f32 - step:
    t = (t - 1'f32) / step
    return t * t + t + t + 1'f32
  0'f32

proc freq*(o: var Osc, hz: float32) = o.step = hz / o.rate
proc clear*(o: var Osc) = o.phase = 0
proc init*(o: var Osc, rate: float32) =
  o.rate = rate
  o.freq(440)
  o.clear()
proc advance(o: var Osc) =
  o.phase += o.step
  o.phase -= floor(o.phase)
proc sine*(o: var Osc): float32 =
  result = sin(tau32 * o.phase)
  o.advance()
proc saw*(o: var Osc): float32 =
  result = 2'f32 * o.phase - 1'f32 - blep(o.phase, o.step)
  o.advance()
proc square*(o: var Osc): float32 =
  var half = o.phase + 0.5'f32
  half -= floor(half)
  let naive = if o.phase < 0.5'f32: 1'f32 else: -1'f32
  result = naive + blep(o.phase, o.step) - blep(half, o.step)
  o.advance()
proc triangle*(o: var Osc): float32 =
  result = 1'f32 - 4'f32 * abs(o.phase - 0.5'f32)
  o.advance()

# ---- envelope: times in seconds, sustain 0..1

type Adsr* = object
  rate, attack, decay, sustain, release, value, fall: float32
  stage: int32 # 0 idle, 1 attack, 2 decay, 3 sustain, 4 release

proc set*(e: var Adsr, attack, decay, sustain, release: float32) =
  e.attack = attack
  e.decay = decay
  e.sustain = sustain
  e.release = release
proc clear*(e: var Adsr) =
  e.value = 0
  e.stage = 0
proc init*(e: var Adsr, rate: float32) =
  e.rate = rate
  e.set(0.005, 0.1, 0.7, 0.2)
  e.clear()
proc on*(e: var Adsr) = e.stage = 1
proc off*(e: var Adsr) =
  if e.stage != 0:
    e.stage = 4
    e.fall = e.value / max(1'f32, e.release * e.rate)
func active*(e: Adsr): bool = e.stage != 0
proc tick*(e: var Adsr): float32 =
  case e.stage
  of 1:
    e.value += 1'f32 / max(1'f32, e.attack * e.rate)
    if e.value >= 1'f32:
      e.value = 1
      e.stage = 2
  of 2:
    e.value -= (1'f32 - e.sustain) / max(1'f32, e.decay * e.rate)
    if e.value <= e.sustain:
      e.value = e.sustain
      e.stage = 3
  of 3:
    e.value = e.sustain
  of 4:
    e.value -= e.fall
    if e.value <= 0:
      e.value = 0
      e.stage = 0
  else: discard
  e.value

# ---- one pole lowpass (x - lowpass is a highpass) and DC blocker

type
  OnePole* = object
    rate, a, y: float32
  DcBlock* = object
    x1, y1: float32

proc set*(f: var OnePole, hz: float32) = f.a = exp(-tau32 * hz / f.rate)
proc clear*(f: var OnePole) = f.y = 0
proc init*(f: var OnePole, rate: float32) =
  f.rate = rate
  f.set(1000)
  f.clear()
proc tick*(f: var OnePole, x: float32): float32 =
  f.y = (1'f32 - f.a) * x + f.a * f.y
  f.y

proc clear*(f: var DcBlock) =
  f.x1 = 0
  f.y1 = 0
proc init*(f: var DcBlock) = f.clear()
proc tick*(f: var DcBlock, x: float32): float32 =
  f.y1 = x - f.x1 + 0.995'f32 * f.y1
  f.x1 = x
  f.y1

# ---- biquad: Robert Bristow-Johnson's audio EQ cookbook

type
  Kind* = enum lowpass, highpass, bandpass, notch, peak, lowshelf, highshelf
  Biquad* = object
    rate, b0, b1, b2, a1, a2, x1, x2, y1, y2: float32

proc set*(f: var Biquad, kind: Kind, hz: float32, q = 0.707'f32, gainDb = 0'f32) =
  ## q: resonance (0.707 is flat); gainDb: boost or cut of peak and the shelves.
  let w = tau32 * clamp(hz, 10'f32, f.rate * 0.49'f32) / f.rate
  let cw = cos(w)
  let sw = sin(w)
  let alpha = sw / (2'f32 * q)
  let a = pow(10'f32, gainDb / 40'f32)
  let s = 2'f32 * sqrt(a) * alpha
  var a0 = 1'f32 + alpha
  var a1 = -2'f32 * cw
  var a2 = 1'f32 - alpha
  var b0, b1, b2: float32
  case kind
  of lowpass:
    b0 = (1'f32 - cw) / 2'f32
    b1 = 1'f32 - cw
    b2 = b0
  of highpass:
    b0 = (1'f32 + cw) / 2'f32
    b1 = -(1'f32 + cw)
    b2 = b0
  of bandpass:
    b0 = alpha
    b1 = 0
    b2 = -alpha
  of notch:
    b0 = 1
    b1 = -2'f32 * cw
    b2 = 1
  of peak:
    b0 = 1'f32 + alpha * a
    b1 = -2'f32 * cw
    b2 = 1'f32 - alpha * a
    a0 = 1'f32 + alpha / a
    a2 = 1'f32 - alpha / a
  of lowshelf:
    b0 = a * ((a + 1'f32) - (a - 1'f32) * cw + s)
    b1 = 2'f32 * a * ((a - 1'f32) - (a + 1'f32) * cw)
    b2 = a * ((a + 1'f32) - (a - 1'f32) * cw - s)
    a0 = (a + 1'f32) + (a - 1'f32) * cw + s
    a1 = -2'f32 * ((a - 1'f32) + (a + 1'f32) * cw)
    a2 = (a + 1'f32) + (a - 1'f32) * cw - s
  of highshelf:
    b0 = a * ((a + 1'f32) + (a - 1'f32) * cw + s)
    b1 = -2'f32 * a * ((a - 1'f32) + (a + 1'f32) * cw)
    b2 = a * ((a + 1'f32) + (a - 1'f32) * cw - s)
    a0 = (a + 1'f32) - (a - 1'f32) * cw + s
    a1 = 2'f32 * ((a - 1'f32) - (a + 1'f32) * cw)
    a2 = (a + 1'f32) - (a - 1'f32) * cw - s
  f.b0 = b0 / a0
  f.b1 = b1 / a0
  f.b2 = b2 / a0
  f.a1 = a1 / a0
  f.a2 = a2 / a0
proc clear*(f: var Biquad) =
  f.x1 = 0
  f.x2 = 0
  f.y1 = 0
  f.y2 = 0
proc init*(f: var Biquad, rate: float32) =
  f.rate = rate
  f.set(lowpass, 1000)
  f.clear()
proc tick*(f: var Biquad, x: float32): float32 =
  let y = f.b0 * x + f.b1 * f.x1 + f.b2 * f.x2 - f.a1 * f.y1 - f.a2 * f.y2
  f.x2 = f.x1
  f.x1 = x
  f.y2 = f.y1
  f.y1 = y
  y

# ---- state variable filter (Andrew Simper): safe to sweep fast

type Svf* = object
  rate, k, a1, a2, a3, ic1, ic2: float32
  low*, band*, high*: float32

proc set*(f: var Svf, hz: float32, q = 0.707'f32) =
  let g = tan(pi32 * clamp(hz, 10'f32, f.rate * 0.49'f32) / f.rate)
  f.k = 1'f32 / q
  f.a1 = 1'f32 / (1'f32 + g * (g + f.k))
  f.a2 = g * f.a1
  f.a3 = g * f.a2
proc clear*(f: var Svf) =
  f.ic1 = 0
  f.ic2 = 0
  f.low = 0
  f.band = 0
  f.high = 0
proc init*(f: var Svf, rate: float32) =
  f.rate = rate
  f.set(1000)
  f.clear()
proc tick*(f: var Svf, x: float32): float32 =
  ## Returns the lowpass; .band and .high are the other two.
  let v3 = x - f.ic2
  let v1 = f.a1 * f.ic1 + f.a2 * v3
  let v2 = f.ic2 + f.a2 * f.ic1 + f.a3 * v3
  f.ic1 = 2'f32 * v1 - f.ic1
  f.ic2 = 2'f32 * v2 - f.ic2
  f.low = v2
  f.band = v1
  f.high = x - f.k * v1 - v2
  v2

# ---- ladder filter: the Moog shape, 24 dB an octave (Stilson and Smith)

type
  Ladder* = object
    rate, p, k, r, drive, scale, prev, oldx: float32
    y: array[4, float32]
    old: array[3, float32]

proc set*(f: var Ladder, hz, resonance: float32, drive = 1'f32) =
  ## resonance 0..1 (near 1 it sings by itself), drive 1 and up pushes the input into tanh.
  let twice = f.rate * 2'f32 # it runs at twice the rate
  let w = 2'f32 * clamp(hz, 20'f32, twice * 0.45'f32) / twice
  f.p = w * (1.8'f32 - 0.8'f32 * w)
  f.k = 2'f32 * f.p - 1'f32
  let t = (1'f32 - f.p) * 1.386249'f32
  let t2 = 12'f32 + t * t
  f.r = resonance * (t2 + 6'f32 * t) / (t2 - 6'f32 * t)
  f.drive = max(drive, 0.001'f32)
  f.scale = 1'f32 / tanh(f.drive)

proc clear*(f: var Ladder) =
  f.prev = 0
  f.oldx = 0
  f.y = [0'f32, 0, 0, 0]
  f.old = [0'f32, 0, 0]

proc init*(f: var Ladder, rate: float32) =
  f.rate = rate
  f.set(1000, 0.3)
  f.clear()

proc tick*(f: var Ladder, x: float32): float32 =
  let driven = tanh(f.drive * x) * f.scale
  var sum = 0'f32
  for part in [0.5'f32, 1'f32]:
    let input = f.prev + (driven - f.prev) * part - f.r * f.y[3]
    f.y[0] = input * f.p + f.oldx * f.p - f.k * f.y[0]
    for i in 1 .. 3:
      f.y[i] = f.y[i - 1] * f.p + f.old[i - 1] * f.p - f.k * f.y[i]
    f.y[3] -= f.y[3] * f.y[3] * f.y[3] / 6'f32
    f.oldx = input
    f.old = [f.y[0], f.y[1], f.y[2]]
    sum += f.y[3]
  f.prev = driven
  if not (abs(sum) < 1000'f32): # it ran away
    f.clear()
    return 0
  sum * 0.5'f32

# ---- delay line of N samples

type Delay*[N: static int] = object
  data: array[N, float32]
  at: int

proc clear*[N](d: var Delay[N]) =
  zeroMem(addr d.data, sizeof(d.data))
  d.at = 0
proc init*[N](d: var Delay[N]) = d.clear()
proc write*[N](d: var Delay[N], x: float32) =
  d.data[d.at] = x
  d.at = if d.at + 1 == N: 0 else: d.at + 1
func tap*[N](d: Delay[N], back: int): float32 =
  ## The sample written `back` writes before the last one; 0 is the last.
  var i = d.at - 1 - back
  if i < 0: i += N
  d.data[i]
func read*[N](d: Delay[N], back: float32): float32 =
  let i = int(back)
  let frac = back - float32(i)
  d.tap(i) * (1'f32 - frac) + d.tap(i + 1) * frac

# ---- echo, up to 5 seconds at 48 kHz

const echoSize = 262144

type Echo* = object
  rate, time, feedback, mix: float32
  line: Delay[echoSize]

proc set*(e: var Echo, time, feedback, mix: float32) =
  e.time = clamp(time * e.rate, 1'f32, float32(echoSize - 2))
  e.feedback = feedback
  e.mix = mix
proc clear*(e: var Echo) = e.line.clear()
proc init*(e: var Echo, rate: float32) =
  e.rate = rate
  e.clear()
  e.set(0.3, 0.35, 0.3)
proc tick*(e: var Echo, x: float32): float32 =
  let wet = e.line.read(e.time - 1'f32)
  e.line.write(x + wet * e.feedback)
  x + (wet - x) * e.mix

# ---- chorus (STK)

const chorusSize = 16384

type Chorus* = object
  rate, base, depth, mix: float32
  right*: float32
  lfo: array[2, Osc]
  line: array[2, Delay[chorusSize]]

proc set*(c: var Chorus, delayMs, speed, depth, mix: float32) =
  c.base = clamp(delayMs * 0.001'f32 * c.rate, 2'f32, float32(chorusSize div 2))
  c.lfo[0].freq(speed)
  c.lfo[1].freq(speed * 1.1111'f32)
  c.depth = depth
  c.mix = mix
proc clear*(c: var Chorus) =
  for i in 0 ..< 2:
    c.line[i].clear()
    c.lfo[i].clear()
  c.right = 0
proc init*(c: var Chorus, rate: float32) =
  c.rate = rate
  for i in 0 ..< 2:
    c.lfo[i].init(rate)
    c.line[i].clear()
  c.set(20, 0.2, 0.05, 0.5)
  c.right = 0
proc tick*(c: var Chorus, x: float32): float32 =
  let left = c.base * 0.707'f32 * (1'f32 + c.depth * c.lfo[0].sine())
  let right = c.base * 0.5'f32 * (1'f32 - c.depth * c.lfo[1].sine())
  c.line[0].write(x)
  c.line[1].write(x)
  c.right = c.mix * (c.line[1].read(right) - x) + x
  c.mix * (c.line[0].read(left) - x) + x

# ---- pitch shifter (STK): 2 is an octave up, 0.5 an octave down

const pitchLength = 5024

type PitchShift* = object
  step, delay, mix: float32
  line: Delay[8192]

proc set*(p: var PitchShift, ratio, mix: float32) =
  p.step = 1'f32 - ratio
  if ratio == 1'f32:
    p.delay = float32(pitchLength div 2 + 12)
  p.mix = mix
proc clear*(p: var PitchShift) = p.line.clear()
proc init*(p: var PitchShift, rate: float32) =
  p.delay = 0
  p.clear()
  p.set(1, 0.5)
proc tick*(p: var PitchShift, x: float32): float32 =
  let length = float32(pitchLength)
  let half = float32(pitchLength div 2)
  p.delay += p.step
  while p.delay >= length: p.delay -= length
  while p.delay < 0: p.delay += length
  var other = p.delay + half
  if other >= length: other -= length
  let fade = 0.5'f32 * (cos(float32(int(p.delay)) * (tau32 / length)) + 1'f32)
  let fadeOther = 0.5'f32 * (cos(float32(int(other)) * (tau32 / length)) + 1'f32)
  let early = p.line.tap(int(other))
  p.line.write(x)
  let wet = fade * early + fadeOther * p.line.read(p.delay)
  p.mix * wet + (1'f32 - p.mix) * x

# ---- drive (soft clipping) and compressor

func drive*(x, amount: float32): float32 =
  ## amount 0 changes nothing, 1 is heavy.
  let gain = 1'f32 + amount * amount * 30'f32
  gain * x / (1'f32 + (gain - 1'f32) * abs(x))

type
  Drive* = object
    amount*: float32
  Compressor* = object
    rate, threshold, ratio, attack, release, level: float32
    gain*: float32

func tick*(d: Drive, x: float32): float32 = drive(x, d.amount)

proc set*(c: var Compressor, threshold, ratio, attack, release: float32) =
  ## Threshold in dB, ratio like 4 (to 1), attack and release in seconds.
  c.threshold = threshold
  c.ratio = ratio
  c.attack = exp(-1'f32 / max(1'f32, attack * c.rate))
  c.release = exp(-1'f32 / max(1'f32, release * c.rate))
proc clear*(c: var Compressor) =
  c.level = 0
  c.gain = 1
proc init*(c: var Compressor, rate: float32) =
  c.rate = rate
  c.set(-18, 4, 0.005, 0.1)
  c.clear()
proc key*(c: var Compressor, x, sidechain: float32): float32 =
  ## sidechain: what it listens to, the signal itself or another one.
  let input = abs(sidechain)
  let keep = if input > c.level: c.attack else: c.release
  c.level = keep * c.level + (1'f32 - keep) * input
  let over = 20'f32 * log10(c.level + 1e-9'f32) - c.threshold
  c.gain = if over > 0: db(over * (1'f32 / c.ratio - 1'f32)) else: 1'f32
  x * c.gain
proc tick*(c: var Compressor, x: float32): float32 = c.key(x, x)

# ---- reverbs

func isPrime(n: int): bool =
  if n mod 2 == 0: return n == 2
  var i = 3
  while i * i <= n:
    if n mod i == 0: return false
    i += 2
  true
func primeLength(length: int, scale: float32, most: int): int =
  ## A line length for this sample rate: STK takes the next odd prime.
  var n = int(floor(scale * float32(length)))
  if n mod 2 == 0: inc n
  while not isPrime(n): n += 2
  min(n, most)
proc allpass[N](line: var Delay[N], length: int, x: float32): float32 =
  let delayed = line.tap(length)
  let fed = 0.7'f32 * delayed + x
  line.write(fed)
  -(0.7'f32 * fed) + delayed
func combGain(length: int, t60, rate: float32): float32 =
  pow(10'f32, -3'f32 * float32(length) / (t60 * rate))

type
  PrcRev* = object ## Perry R. Cook's reverb, the cheapest
    rate, mix: float32
    right*: float32
    length: array[4, int]
    comb: array[2, float32]
    allpasses: array[2, Delay[4096]]
    combs: array[2, Delay[10240]]
  JcRev* = object ## John Chowning's
    rate, mix: float32
    right*: float32
    length: array[9, int]
    comb, damp: array[4, float32]
    combs: array[4, Delay[8192]]
    allpasses: array[3, Delay[2048]]
    outs: array[2, Delay[1024]]
  NRev* = object ## denser than the two above
    rate, mix, lowpassed: float32
    right*: float32
    length: array[14, int]
    comb: array[6, float32]
    combs: array[6, Delay[18432]]
    allpasses: array[8, Delay[4096]]
  Freeverb* = object ## Jezar at Dreampoint's, public domain, as in STK
    room, damp, dry, wet: float32
    right*: float32
    length: array[24, int]
    low: array[16, float32]
    combs: array[16, Delay[8192]]
    allpasses: array[8, Delay[4096]]

proc set*(r: var PrcRev, t60, mix: float32) =
  ## t60: seconds until the tail is 60 dB down.
  for i in 0 ..< 2:
    r.comb[i] = combGain(r.length[i + 2], t60, r.rate)
  r.mix = mix
proc clear*(r: var PrcRev) =
  for i in 0 ..< 2:
    r.allpasses[i].clear()
    r.combs[i].clear()
  r.right = 0
proc init*(r: var PrcRev, rate: float32) =
  const lengths = [341, 613, 1557, 2137]
  r.rate = rate
  for i in 0 ..< 4:
    let most = if i < 2: 4094 else: 10238
    r.length[i] = if rate == 44100'f32: lengths[i] else: primeLength(lengths[i], rate / 44100'f32, most)
  r.clear()
  r.set(1, 0.3)
proc tick*(r: var PrcRev, x: float32): float32 =
  let a = allpass(r.allpasses[0], r.length[0], x)
  let b = allpass(r.allpasses[1], r.length[1], a)
  var sides: array[2, float32]
  for i in 0 ..< 2:
    let length = r.length[i + 2]
    r.combs[i].write(b + r.comb[i] * r.combs[i].tap(length))
    sides[i] = r.mix * r.combs[i].tap(length) + (1'f32 - r.mix) * x
  r.right = sides[1]
  sides[0]

proc set*(r: var JcRev, t60, mix: float32) =
  for i in 0 ..< 4:
    r.comb[i] = combGain(r.length[i], t60, r.rate)
  r.mix = mix
proc clear*(r: var JcRev) =
  for d in r.combs.mitems: d.clear()
  for d in r.allpasses.mitems: d.clear()
  for d in r.outs.mitems: d.clear()
  for v in r.damp.mitems: v = 0
  r.right = 0
proc init*(r: var JcRev, rate: float32) =
  const lengths = [1116, 1356, 1422, 1617, 225, 341, 441, 211, 179]
  r.rate = rate
  for i in 0 ..< 9:
    let size = if i < 4: 8192 elif i < 7: 2048 else: 1024
    r.length[i] = if rate == 44100'f32: lengths[i] else: primeLength(lengths[i], rate / 44100'f32, size - 2)
  r.clear()
  r.set(1, 0.3)
proc tick*(r: var JcRev, x: float32): float32 =
  var a = x
  for i in 0 ..< 3:
    a = allpass(r.allpasses[i], r.length[i + 4], a)
  var sum = 0'f32
  for i in 0 ..< 4:
    # The damping: a one pole lowpass with its pole at 0.2.
    r.damp[i] = 0.8'f32 * (r.comb[i] * r.combs[i].tap(r.length[i])) + 0.2'f32 * r.damp[i]
    let fed = a + r.damp[i]
    r.combs[i].write(fed)
    sum += fed
  r.outs[0].write(sum)
  r.outs[1].write(sum)
  let dry = (1'f32 - r.mix) * x
  r.right = 0.7'f32 * (r.mix * r.outs[1].tap(r.length[8]) + dry)
  0.7'f32 * (r.mix * r.outs[0].tap(r.length[7]) + dry)

proc set*(r: var NRev, t60, mix: float32) =
  for i in 0 ..< 6:
    r.comb[i] = combGain(r.length[i], t60, r.rate)
  r.mix = mix
proc clear*(r: var NRev) =
  for d in r.combs.mitems: d.clear()
  for d in r.allpasses.mitems: d.clear()
  r.lowpassed = 0
  r.right = 0
proc init*(r: var NRev, rate: float32) =
  const lengths = [1433, 1601, 1867, 2053, 2251, 2399, 347, 113, 37, 59, 53, 43, 37, 29]
  r.rate = rate
  for i in 0 ..< 14:
    let size = if i < 6: 18432 else: 4096
    r.length[i] = primeLength(lengths[i], rate / 25641'f32, size - 2)
  r.clear()
  r.set(1, 0.3)
proc tick*(r: var NRev, x: float32): float32 =
  var sum = 0'f32
  for i in 0 ..< 6:
    r.combs[i].write(x + r.comb[i] * r.combs[i].tap(r.length[i]))
    sum += r.combs[i].tap(r.length[i])
  for i in 0 ..< 3:
    sum = allpass(r.allpasses[i], r.length[i + 6], sum)
  r.lowpassed = 0.7'f32 * r.lowpassed + 0.3'f32 * sum
  let a = allpass(r.allpasses[3], r.length[9], r.lowpassed)
  let left = allpass(r.allpasses[4], r.length[10], a)
  let right = allpass(r.allpasses[5], r.length[11], a)
  let dry = (1'f32 - r.mix) * x
  r.right = r.mix * right + dry
  r.mix * left + dry

proc set*(r: var Freeverb, room, damp, mix: float32) =
  ## All 0..1.
  var wet = 3'f32 * mix
  var dry = 2'f32 * (1'f32 - mix)
  wet /= wet + dry
  dry /= wet + dry
  r.wet = wet
  r.dry = dry
  r.room = room * 0.28'f32 + 0.7'f32
  r.damp = damp * 0.4'f32
proc clear*(r: var Freeverb) =
  for d in r.combs.mitems: d.clear()
  for d in r.allpasses.mitems: d.clear()
  for v in r.low.mitems: v = 0
  r.right = 0
proc init*(r: var Freeverb, rate: float32) =
  const combLengths = [1617, 1557, 1491, 1422, 1356, 1277, 1188, 1116]
  const allpassLengths = [225, 556, 441, 341]
  let scale = rate / 44100'f32
  for i in 0 ..< 24:
    let comb = i < 16
    let size = if comb: 8192 else: 4096
    let base = if comb: combLengths[i mod 8] else: allpassLengths[i mod 4]
    let spread = if (comb and i >= 8) or i >= 20: 23 else: 0
    r.length[i] = min(int(floor(scale * float32(base))) + spread, size - 2)
  r.clear()
  r.set(0.75, 0.25, 0.3)
proc tick*(r: var Freeverb, x: float32): float32 =
  let input = (x + x) * 0.015'f32
  var sides: array[2, float32]
  for i in 0 ..< 16:
    r.low[i] = (1'f32 - r.damp) * r.combs[i].tap(r.length[i] - 1) + r.damp * r.low[i]
    let fed = input + r.room * r.low[i]
    r.combs[i].write(fed)
    sides[i div 8] += fed
  for i in 0 ..< 8:
    let side = i div 4
    let delayed = r.allpasses[i].tap(r.length[i + 16] - 1)
    let fed = sides[side] + 0.5'f32 * delayed
    r.allpasses[i].write(fed)
    sides[side] = -fed + 1.5'f32 * delayed
  r.right = sides[1] * r.wet + x * r.dry
  sides[0] * r.wet + x * r.dry

# ---- instruments (STK): noteOn(hz, velocity), noteOff, tick

const
  pluckSize = 8192
  clarinetSize = 4096
  fluteSize = 8192

type
  Pluck* = object ## plucked string (Karplus-Strong), down to 40 Hz
    rate, gain, coeff, apOut, zero: float32
    lag: int
    noise: Noise
    line: Delay[pluckSize]
  Clarinet* = object
    rate, length, value, target, speed, outGain, zero, last: float32
    noise: Noise
    vibrato: Osc
    bore: Delay[clarinetSize]
  Flute* = object ## it plays a little sharp
    rate, boreLength, jetLength, pole, lowpassed, dcIn, dcOut, last: float32
    value, target, attack, decayStep, release, pressure, outGain: float32
    stage: int32
    noise: Noise
    vibrato: Osc
    bore, jet: Delay[fluteSize]

proc clear*(p: var Pluck) =
  p.line.clear()
  p.apOut = 0
  p.zero = 0
proc init*(p: var Pluck, rate: float32) =
  p.rate = rate
  p.gain = 0
  p.coeff = 0
  p.lag = 1
  p.noise.init()
  p.clear()
proc vibrate(p: var Pluck, x: float32): float32 =
  # An allpass interpolated delay of lag samples plus a fraction.
  p.line.write(x)
  p.apOut = p.coeff * (p.line.tap(p.lag) - p.apOut) + p.line.tap(p.lag + 1)
  p.apOut
proc noteOn*(p: var Pluck, hz, velocity: float32) =
  # The loop is the line, the filter (half a sample) and one sample of feedback.
  let length = clamp(p.rate / hz - 1.5'f32, 1.5'f32, float32(pluckSize - 4))
  p.lag = int(length - 0.5'f32)
  let frac = length - float32(p.lag)
  p.coeff = (1'f32 - frac) / (1'f32 + frac)
  p.gain = 0.995'f32 + hz * 0.000005'f32
  if p.gain >= 1'f32: p.gain = 0.99999'f32
  let pole = 0.999'f32 - velocity * 0.15'f32
  var pick = 0'f32
  var i = 0
  while float32(i) < length: # one period of filtered noise
    pick = (1'f32 - pole) * (velocity * 0.5'f32 * p.noise.tick()) + pole * pick
    discard p.vibrate(0.6'f32 * p.apOut + pick)
    inc i
proc noteOff*(p: var Pluck) = p.gain = 0.5
proc tick*(p: var Pluck): float32 =
  let input = p.apOut * p.gain
  let filtered = 0.5'f32 * input + 0.5'f32 * p.zero
  p.zero = input
  3'f32 * p.vibrate(filtered)

proc clear*(c: var Clarinet) =
  c.bore.clear()
  c.vibrato.clear()
  c.value = 0
  c.target = 0
  c.zero = 0
  c.last = 0
proc init*(c: var Clarinet, rate: float32) =
  c.rate = rate
  c.length = 100
  c.speed = 0.001
  c.outGain = 1
  c.noise.init()
  c.vibrato.init(rate)
  c.vibrato.freq(5.735)
  c.clear()
proc noteOn*(c: var Clarinet, hz, velocity: float32) =
  c.length = clamp(c.rate / hz * 0.5'f32 - 0.5'f32 - 1'f32, 1'f32, float32(clarinetSize - 3))
  c.target = 0.55'f32 + velocity * 0.3'f32
  c.speed = velocity * 0.005'f32
  c.outGain = velocity + 0.001'f32
proc noteOff*(c: var Clarinet) =
  c.target = 0
  c.speed = 0.005
proc tick*(c: var Clarinet): float32 =
  c.value = if c.value < c.target: min(c.value + c.speed, c.target) else: max(c.value - c.speed, c.target)
  var breath = c.value
  breath += breath * 0.2'f32 * c.noise.tick()
  breath += breath * 0.1'f32 * c.vibrato.sine()
  let back = 0.5'f32 * c.last + 0.5'f32 * c.zero
  c.zero = c.last
  let difference = -0.95'f32 * back - breath
  let reed = clamp(0.7'f32 - 0.3'f32 * difference, -1'f32, 1'f32)
  c.bore.write(breath + difference * reed)
  c.last = c.bore.read(c.length)
  c.last * c.outGain

proc clear*(f: var Flute) =
  f.bore.clear()
  f.jet.clear()
  f.vibrato.clear()
  f.lowpassed = 0
  f.dcIn = 0
  f.dcOut = 0
  f.last = 0
  f.value = 0
  f.target = 0
  f.stage = 0
proc init*(f: var Flute, rate: float32) =
  f.rate = rate
  f.boreLength = 100
  f.jetLength = 32
  f.pole = 0.7'f32 - 0.1'f32 * 22050'f32 / rate
  f.attack = 0.001
  f.decayStep = 0.2'f32 / (0.01'f32 * rate)
  f.release = 0.001
  f.pressure = 0
  f.outGain = 1
  f.noise.init()
  f.vibrato.init(rate)
  f.vibrato.freq(5.925)
  f.clear()
proc noteOn*(f: var Flute, hz, velocity: float32) =
  let tube = hz * 0.66666'f32
  let w = tau32 * tube / f.rate
  let phaseDelay = arctan2(f.pole * sin(w), 1'f32 - f.pole * cos(w)) / w
  f.boreLength = clamp(f.rate / tube - phaseDelay - 1'f32, 1'f32, float32(fluteSize - 3))
  f.jetLength = f.boreLength * 0.32'f32
  f.pressure = (1.1'f32 + velocity * 0.2'f32) / 0.8'f32
  f.attack = velocity * 0.02'f32
  f.outGain = velocity + 0.001'f32
  f.target = 1
  f.stage = 1
proc noteOff*(f: var Flute) =
  f.release = 0.01
  f.target = 0
  f.stage = 4
proc tick*(f: var Flute): float32 =
  case f.stage
  of 1:
    f.value += f.attack
    if f.value >= f.target:
      f.value = f.target
      f.target = 0.8
      f.stage = 2
  of 2:
    f.value = max(f.value - f.decayStep, f.target)
  of 4:
    f.value -= f.release
    if f.value <= 0:
      f.value = 0
      f.stage = 0
  else: discard
  var breath = f.pressure * f.value
  let noise = 0.15'f32 * f.noise.tick()
  breath += breath * (noise + 0.05'f32 * f.vibrato.sine())
  f.lowpassed = (1'f32 - f.pole) * f.last + f.pole * f.lowpassed
  let reflected = -f.lowpassed
  f.jet.write(breath - 0.5'f32 * reflected)
  let jet = f.jet.read(f.jetLength)
  let table = clamp(jet * (jet * jet - 1'f32), -1'f32, 1'f32)
  f.dcOut = table - f.dcIn + 0.99'f32 * f.dcOut
  f.dcIn = table
  f.bore.write(f.dcOut + 0.5'f32 * reflected)
  f.last = f.bore.read(f.boreLength)
  0.3'f32 * f.last * f.outGain
