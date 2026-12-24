## A sidechain compressor in Nim. The contract is in core/hafen_dsp.h, the parameters are in plugin.json.
import std/math

const maxFrames = 1024

type Stereo = array[2, array[maxFrames, float32]]

var
  inputs: array[2, Stereo] # by bus: the input, the sidechain
  outputs: Stereo
  rate: float32 = 48000
  envelope: float32 = 0
  threshold: float32 = -18
  ratio: float32 = 4
  attackMs: float32 = 10
  releaseMs: float32 = 100
  key = 0 # the bus the level is taken from
  started = false

# Nim's fatal errors end in exit(), which a plugin must not have. Trap instead.
{.emit: """void __imported_wasi_snapshot_preview1_proc_exit(int code) { __builtin_trap(); }""".}

proc NimMain() {.importc, cdecl.} # runs the module's global initialisers

proc hafenPrepare(sampleRate: cfloat) {.exportc: "hafen_prepare", cdecl.} =
  if not started:
    NimMain()
    started = true
  rate = sampleRate
  envelope = 0

proc hafenInput(bus, channel: cint): ptr float32 {.exportc: "hafen_input", cdecl.} =
  addr inputs[bus][channel][0]

proc hafenOutput(bus, channel: cint): ptr float32 {.exportc: "hafen_output", cdecl.} =
  addr outputs[channel][0]

proc hafenSetParam(id: cint, value: cfloat) {.exportc: "hafen_set_param", cdecl.} =
  case id
  of 0: threshold = value
  of 1: ratio = value
  of 2: attackMs = value
  of 3: releaseMs = value
  of 4: key = if value >= 0.5'f32: 1 else: 0
  else: discard

proc hafenReset() {.exportc: "hafen_reset", cdecl.} =
  envelope = 0

proc coefficient(ms: float32): float32 =
  exp(-1'f32 / (ms * 0.001'f32 * rate))

proc hafenProcess(frames: cint) {.exportc: "hafen_process", cdecl.} =
  let attack = coefficient(attackMs)
  let release = coefficient(releaseMs)
  for i in 0 ..< frames:
    let level = max(abs(inputs[key][0][i]), abs(inputs[key][1][i]))
    envelope = level + (if level > envelope: attack else: release) * (envelope - level)
    let over = max(20'f32 * log10(max(envelope, 1e-6'f32)) - threshold, 0'f32)
    let gain = pow(10'f32, -over * (1'f32 - 1'f32 / ratio) / 20'f32)
    for c in 0 .. 1:
      outputs[c][i] = inputs[0][c][i] * gain
