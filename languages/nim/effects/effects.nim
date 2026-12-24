## Drive, filter, echo and reverb in a row, built from the library in lib/nim. The contract is in
## core/hafen_dsp.h, the parameters are in plugin.json, the blocks in docs/library.md.
import hafen

const maxFrames = 1024

type Channel = object # one per channel
  drive: Drive
  filter: Svf
  echo: Echo
  reverb: Freeverb

var
  channels: array[2, Channel]
  inputs, outputs: array[2, array[maxFrames, float32]]
  started = false

# Nim's fatal errors end in exit(), which a plugin must not have. Trap instead.
{.emit: """void __imported_wasi_snapshot_preview1_proc_exit(int code) { __builtin_trap(); }""".}

proc NimMain() {.importc, cdecl.} # runs the module's global initialisers

proc hafenReset() {.exportc: "hafen_reset", cdecl.} =
  for c in channels.mitems:
    c.filter.clear()
    c.echo.clear()
    c.reverb.clear()

proc hafenPrepare(sampleRate: cfloat) {.exportc: "hafen_prepare", cdecl.} =
  if not started:
    NimMain()
    started = true
  for c in channels.mitems:
    c.filter.init(sampleRate)
    c.echo.init(sampleRate)
    c.reverb.init(sampleRate)

proc hafenInput(bus, channel: cint): ptr float32 {.exportc: "hafen_input", cdecl.} =
  addr inputs[channel][0]

proc hafenOutput(bus, channel: cint): ptr float32 {.exportc: "hafen_output", cdecl.} =
  addr outputs[channel][0]

proc hafenSetParam(id: cint, value: cfloat) {.exportc: "hafen_set_param", cdecl.} =
  for i in 0 ..< channels.len:
    case id
    of 0: channels[i].drive.amount = value / 100'f32
    of 1: channels[i].filter.set(value)
    of 2: channels[i].echo.set(if i == 0: 0.25'f32 else: 0.375'f32, 0.35'f32, value / 100'f32) # seconds
    of 3: channels[i].reverb.set(0.7'f32, 0.25'f32, value / 100'f32)
    else: discard

proc hafenTail(): cint {.exportc: "hafen_tail", cdecl.} =
  6 * 48000

proc hafenProcess(frames: cint) {.exportc: "hafen_process", cdecl.} =
  for side in 0 ..< channels.len:
    for i in 0 ..< frames:
      let x = inputs[side][i]
        .through(channels[side].drive)
        .through(channels[side].filter)
        .through(channels[side].echo)
        .through(channels[side].reverb)
      # The right side of the second reverb: wider.
      outputs[side][i] = if side == 0: x else: channels[side].reverb.right
