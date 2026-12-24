## Gain in Nim. The contract is in core/hafen_dsp.h.
import std/math

const maxFrames = 1024

var
  buffers: array[2, array[maxFrames, float32]]
  db: float32 = 0 # parameter 0
  current: float32 = 1
  snap = true
  started = false

# Nim's fatal errors end in exit(), which a plugin must not have. Trap instead.
{.emit: """void __imported_wasi_snapshot_preview1_proc_exit(int code) { __builtin_trap(); }""".}

proc NimMain() {.importc, cdecl.} # runs the module's global initialisers

proc hafenPrepare(sampleRate: cfloat) {.exportc: "hafen_prepare", cdecl.} =
  if not started:
    NimMain()
    started = true
  snap = true

proc hafenBuffer(channel: cint): ptr float32 {.exportc: "hafen_buffer", cdecl.} =
  addr buffers[channel][0]

proc hafenSetParam(index: cint, value: cfloat) {.exportc: "hafen_set_param", cdecl.} =
  if index == 0:
    db = value

proc hafenProcess(frames: cint) {.exportc: "hafen_process", cdecl.} =
  let target = pow(10'f32, db / 20'f32)
  if snap:
    current = target
    snap = false
  let step = (target - current) / float32(frames)
  for c in 0 .. 1:
    for i in 0 ..< frames:
      buffers[c][i] *= current + step * float32(i + 1)
  current = target
