## A synth in Nim: 8 sine voices, per-note tuning and pitch bend. The contract is in
## core/hafen_dsp.h, the parameters are in plugin.json.
import std/math

const
  maxFrames = 1024
  tuningExpression = 2 # HAFEN_EXPRESSION_TUNING

type Voice = object
  active, released: bool
  noteId, channel, key: int
  velocity, tuning, phase, envelope, fall: float32
  age: int

var
  voices: array[8, Voice]
  outputs: array[2, array[maxFrames, float32]]
  bend: array[16, float32] # semitones, per MIDI channel
  rate: float32 = 48000
  attackMs: float32 = 5
  releaseMs: float32 = 100
  level: float32 = 0.25
  notes = 0
  started = false

# Nim's fatal errors end in exit(), which a plugin must not have. Trap instead.
{.emit: """void __imported_wasi_snapshot_preview1_proc_exit(int code) { __builtin_trap(); }""".}

proc NimMain() {.importc, cdecl.} # runs the module's global initialisers

# -1 in a note off or an expression means "any".
proc matches(wanted: cint, actual: int): bool =
  wanted == -1 or wanted == actual

proc isNote(v: Voice, noteId, channel, key: cint): bool =
  v.active and matches(noteId, v.noteId) and matches(channel, v.channel) and matches(key, v.key)

proc hafenReset() {.exportc: "hafen_reset", cdecl.} =
  for v in voices.mitems:
    v = Voice()
  for b in bend.mitems:
    b = 0

proc hafenPrepare(sampleRate: cfloat) {.exportc: "hafen_prepare", cdecl.} =
  if not started:
    NimMain()
    started = true
  rate = sampleRate
  hafenReset()

proc hafenOutput(bus, channel: cint): ptr float32 {.exportc: "hafen_output", cdecl.} =
  addr outputs[channel][0]

proc hafenSetParam(id: cint, value: cfloat) {.exportc: "hafen_set_param", cdecl.} =
  case id
  of 0: attackMs = value
  of 1: releaseMs = value
  of 2: level = pow(10'f32, value / 20'f32)
  else: discard

proc hafenNoteOn(noteId, channel, key: cint, velocity: cfloat) {.exportc: "hafen_note_on", cdecl.} =
  var chosen = 0
  for i in 0 ..< voices.len: # a free voice, or else the oldest
    if not voices[i].active:
      chosen = i
      break
    if voices[i].age < voices[chosen].age:
      chosen = i
  inc notes
  voices[chosen] = Voice(active: true, noteId: noteId, channel: channel, key: key, velocity: velocity, age: notes)

proc hafenNoteOff(noteId, channel, key: cint, velocity: cfloat) {.exportc: "hafen_note_off", cdecl.} =
  for v in voices.mitems:
    if v.isNote(noteId, channel, key) and not v.released:
      v.released = true
      v.fall = v.envelope / (releaseMs * 0.001'f32 * rate)

proc hafenNoteExpression(noteId, channel, key, expression: cint, value: cfloat)
    {.exportc: "hafen_note_expression", cdecl.} =
  if expression != tuningExpression:
    return
  for v in voices.mitems:
    if v.isNote(noteId, channel, key):
      v.tuning = value

proc hafenMidi(status, data1, data2: cint) {.exportc: "hafen_midi", cdecl.} =
  if (status and 0xf0) == 0xe0: # pitch bend, by 2 semitones
    bend[status and 0x0f] = 2'f32 * float32(((data2 shl 7) or data1) - 8192) / 8192'f32

proc hafenTail(): cint {.exportc: "hafen_tail", cdecl.} =
  cint(releaseMs * 0.001'f32 * rate) + 1

proc hafenProcess(frames: cint) {.exportc: "hafen_process", cdecl.} =
  let rise = 1'f32 / (attackMs * 0.001'f32 * rate)
  for i in 0 ..< frames:
    outputs[0][i] = 0
  for v in voices.mitems:
    if not v.active:
      continue
    let semitones = float32(v.key - 69) + v.tuning + bend[v.channel and 0x0f]
    let step = 440'f32 * pow(2'f32, semitones / 12'f32) / rate
    for i in 0 ..< frames:
      if v.released:
        v.envelope -= v.fall
        if v.envelope <= 0:
          v.active = false
          break
      else:
        v.envelope = min(v.envelope + rise, 1'f32)
      outputs[0][i] += sin(6.2831853'f32 * v.phase) * v.envelope * v.velocity * level
      v.phase += step
      v.phase -= floor(v.phase)
  for i in 0 ..< frames:
    outputs[1][i] = outputs[0][i]
