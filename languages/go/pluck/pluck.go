// Plucked strings in a reverb, built from the library in lib/go. The contract is in
// core/hafen_dsp.h, the parameters are in plugin.json, the blocks in docs/library.md.
package main

import "hafenplugin/hafen"

const maxFrames = 1024

type guitarString struct {
	pluck           hafen.Pluck
	noteID, channel int32
	key             int32 // -1: let go
}

var (
	strings             [6]guitarString
	next                int
	centre              hafen.DcBlock // takes out the constant offset a pluck leaves
	reverb              hafen.Freeverb
	output              [2][maxFrames]float32
	amount, room, level float32 = 0.3, 0.7, 0.5
)

func main() {}

// -1 in a note off means "any".
func matches(wanted, actual int32) bool {
	return wanted == -1 || wanted == actual
}

//export hafen_reset
func reset() {
	for i := range strings {
		strings[i].pluck.Clear()
		strings[i].key = -1
	}
	centre.Clear()
	reverb.Clear()
}

//export hafen_prepare
func prepare(sampleRate float32) {
	for i := range strings {
		strings[i].pluck.Init(sampleRate)
	}
	centre.Init()
	reverb.Init(sampleRate)
	reset()
}

//export hafen_output
func outputBuffer(bus, channel int32) *float32 {
	return &output[channel][0]
}

//export hafen_set_param
func setParam(id int32, value float32) {
	switch id {
	case 0:
		amount = value / 100
	case 1:
		room = value / 100
	case 2:
		level = hafen.Db(value)
	}
	reverb.Set(room, 0.25, amount)
}

//export hafen_note_on
func noteOn(noteID, channel, key int32, velocity float32) {
	s := &strings[next] // the strings take turns
	next = (next + 1) % len(strings)
	s.noteID, s.channel, s.key = noteID, channel, key
	s.pluck.NoteOn(hafen.NoteHz(float32(key)), velocity)
}

//export hafen_note_off
func noteOff(noteID, channel, key int32, velocity float32) {
	for i := range strings {
		if s := &strings[i]; s.key >= 0 && matches(noteID, s.noteID) && matches(channel, s.channel) && matches(key, s.key) {
			s.pluck.NoteOff()
			s.key = -1
		}
	}
}

//export hafen_tail
func tail() int32 {
	return 6 * 48000
}

//export hafen_process
func process(frames int32) {
	for i := range frames {
		var x float32
		for s := range strings {
			x += strings[s].pluck.Tick()
		}
		output[0][i] = level * reverb.Tick(centre.Tick(x))
		output[1][i] = level * reverb.Right
	}
}
