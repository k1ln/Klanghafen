## Plucked strings in a reverb, built from the library in lib/nim. The contract is in
## core/hafen_dsp.h, the parameters are in plugin.json, the blocks in docs/library.md.
import hafen

const maxFrames = 1024

type String = object
  pluck: Pluck
  noteId, channel: int
  key: int # -1: let go

var
  strings: array[6, String]
  next = 0
  centre: DcBlock # takes out the constant offset a pluck leaves
  reverb: Freeverb
  outputs: array[2, array[maxFrames, float32]]
  amount: float32 = 0.3
  room: float32 = 0.7
  level: float32 = 0.5
  started = false

# Nim's fatal errors end in exit(), which a plugin must not have. Trap instead.
{.emit: """void __imported_wasi_snapshot_preview1_proc_exit(int code) { __builtin_trap(); }""".}

proc NimMain() {.importc, cdecl.} # runs the module's global initialisers

# -1 in a note off means "any".
proc matches(wanted: cint, actual: int): bool =
  wanted == -1 or wanted == actual

proc hafenReset() {.exportc: "hafen_reset", cdecl.} =
  for s in strings.mitems:
    s.pluck.clear()
    s.key = -1
  centre.clear()
  reverb.clear()

proc hafenPrepare(sampleRate: cfloat) {.exportc: "hafen_prepare", cdecl.} =
  if not started:
    NimMain()
    started = true
  for s in strings.mitems:
    s.pluck.init(sampleRate)
  centre.init()
  reverb.init(sampleRate)
  hafenReset()

proc hafenOutput(bus, channel: cint): ptr float32 {.exportc: "hafen_output", cdecl.} =
  addr outputs[channel][0]

proc hafenSetParam(id: cint, value: cfloat) {.exportc: "hafen_set_param", cdecl.} =
  case id
  of 0: amount = value / 100'f32
  of 1: room = value / 100'f32
  of 2: level = db(value)
  else: discard
  reverb.set(room, 0.25'f32, amount)

proc hafenNoteOn(noteId, channel, key: cint, velocity: cfloat) {.exportc: "hafen_note_on", cdecl.} =
  let i = next # the strings take turns
  next = (next + 1) mod strings.len
  strings[i].noteId = noteId
  strings[i].channel = channel
  strings[i].key = key
  strings[i].pluck.noteOn(noteHz(float32(key)), velocity)

proc hafenNoteOff(noteId, channel, key: cint, velocity: cfloat) {.exportc: "hafen_note_off", cdecl.} =
  for s in strings.mitems:
    if s.key >= 0 and matches(noteId, s.noteId) and matches(channel, s.channel) and matches(key, s.key):
      s.pluck.noteOff()
      s.key = -1

proc hafenTail(): cint {.exportc: "hafen_tail", cdecl.} =
  6 * 48000

proc hafenProcess(frames: cint) {.exportc: "hafen_process", cdecl.} =
  for i in 0 ..< frames:
    var x: float32 = 0
    for s in strings.mitems:
      x += s.pluck.tick()
    outputs[0][i] = level * reverb.tick(centre.tick(x))
    outputs[1][i] = level * reverb.right
