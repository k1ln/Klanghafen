## See core/test/library/c/kit.c: the same blocks, the same way.
import hafen

var
  outputs: array[2, array[1024, float32]]
  rate: float32
  picked = 0
  t = 0
  started = false
  noise: Noise
  source, osc: Osc
  adsr: Adsr
  onepole: OnePole
  dcblock: DcBlock
  biquad: Biquad
  svf: Svf
  delay: Delay[4096]
  echoes: Echo
  chorus: Chorus
  pitch: PitchShift
  drive = Drive(amount: 0.6)
  compressor: Compressor
  prcrev: PrcRev
  jcrev: JcRev
  nrev: NRev
  freeverb: Freeverb
  pluck: Pluck
  clarinet: Clarinet
  flute: Flute
  ladder: Ladder

{.emit: """void __imported_wasi_snapshot_preview1_proc_exit(int code) { __builtin_trap(); }""".}

proc NimMain() {.importc, cdecl.}

proc start() =
  t = 0
  noise.init()
  source.init(rate)
  source.freq(110)
  osc.init(rate)
  osc.freq(1234)
  case picked
  of 4:
    adsr.init(rate)
    adsr.set(0.01, 0.05, 0.5, 0.1)
    adsr.on()
  of 5:
    onepole.init(rate)
    onepole.set(800)
  of 6: dcblock.init()
  of 7 .. 13:
    biquad.init(rate)
    biquad.set(Kind(picked - 7), 900, 2, 6)
  of 14 .. 16:
    svf.init(rate)
    svf.set(700, 4)
  of 17: delay.init()
  of 18:
    echoes.init(rate)
    echoes.set(0.11, 0.5, 0.5)
  of 19:
    chorus.init(rate)
    chorus.set(15, 1.5, 0.3, 0.5)
  of 20:
    pitch.init(rate)
    pitch.set(1.5, 0.8)
  of 22: compressor.init(rate)
  of 23:
    prcrev.init(rate)
    prcrev.set(1.5, 0.4)
  of 24:
    jcrev.init(rate)
    jcrev.set(1.5, 0.4)
  of 25:
    nrev.init(rate)
    nrev.set(1.5, 0.4)
  of 26:
    freeverb.init(rate)
    freeverb.set(0.6, 0.4, 0.5)
  of 27:
    pluck.init(rate)
    pluck.noteOn(220, 0.8)
  of 28:
    clarinet.init(rate)
    clarinet.noteOn(220, 0.8)
  of 29:
    flute.init(rate)
    flute.noteOn(440, 0.8)
  of 30:
    ladder.init(rate)
    ladder.set(700, 0.8, 2)
  else: discard

proc hafenPrepare(sampleRate: cfloat) {.exportc: "hafen_prepare", cdecl.} =
  if not started:
    NimMain()
    started = true
  rate = sampleRate
  picked = 0
  start()

proc hafenOutput(bus, channel: cint): ptr float32 {.exportc: "hafen_output", cdecl.} =
  addr outputs[channel][0]

proc hafenSetParam(id: cint, value: cfloat) {.exportc: "hafen_set_param", cdecl.} =
  picked = int(value)
  start()

proc hafenProcess(frames: cint) {.exportc: "hafen_process", cdecl.} =
  for i in 0 ..< frames:
    var x = 0'f32
    if t < 4800:
      x = 0.4'f32 * source.saw()
      x += 0.1'f32 * noise.tick()
    let release = t == 12000
    var left, right = 0'f32
    case picked
    of 0: left = osc.sine()
    of 1: left = osc.saw()
    of 2: left = osc.square()
    of 3: left = osc.triangle()
    of 4:
      if release: adsr.off()
      left = adsr.tick()
    of 5: left = x.through(onepole)
    of 6: left = dcblock.tick(x + 0.2'f32)
    of 7 .. 13: left = x.through(biquad)
    of 14: left = svf.tick(x)
    of 15:
      discard svf.tick(x)
      left = svf.band
    of 16:
      discard svf.tick(x)
      left = svf.high
    of 17:
      delay.write(x)
      left = delay.read(1000.25)
      right = delay.tap(7)
    of 18: left = x.through(echoes)
    of 19:
      left = chorus.tick(x)
      right = chorus.right
    of 20: left = x.through(pitch)
    of 21: left = x.through(drive)
    of 22: left = x.through(compressor)
    of 23:
      left = prcrev.tick(x)
      right = prcrev.right
    of 24:
      left = jcrev.tick(x)
      right = jcrev.right
    of 25:
      left = nrev.tick(x)
      right = nrev.right
    of 26:
      left = freeverb.tick(x)
      right = freeverb.right
    of 27:
      if release: pluck.noteOff()
      left = pluck.tick()
    of 28:
      if release: clarinet.noteOff()
      left = clarinet.tick()
    of 29:
      if release: flute.noteOff()
      left = flute.tick()
    of 30: left = ladder.tick(x)
    else: discard
    outputs[0][i] = left
    outputs[1][i] = right
    inc t
