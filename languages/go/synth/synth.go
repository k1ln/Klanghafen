// A synth in Go, compiled by TinyGo: 8 sine voices, per-note tuning and pitch bend. The contract
// is in core/hafen_dsp.h, the parameters are in plugin.json.
package main

import "math"

const (
	maxFrames        = 1024
	tuningExpression = 2 // HAFEN_EXPRESSION_TUNING
)

type voice struct {
	active, released                        bool
	noteID, channel, key                    int32
	velocity, tuning, phase, envelope, fall float32
	age                                     uint32
}

// -1 in a note off or an expression means "any".
func matches(wanted, actual int32) bool {
	return wanted == -1 || wanted == actual
}

func (v *voice) is(noteID, channel, key int32) bool {
	return v.active && matches(noteID, v.noteID) && matches(channel, v.channel) && matches(key, v.key)
}

var (
	voices                    [8]voice
	output                    [2][maxFrames]float32
	bend                      [16]float32 // semitones, per MIDI channel
	rate, attackMs, releaseMs float32     = 48000, 5, 100
	level                     float32     = 0.25
	notes                     uint32
)

func main() {}

//export hafen_reset
func reset() {
	voices = [8]voice{}
	bend = [16]float32{}
}

//export hafen_prepare
func prepare(sampleRate float32) {
	rate = sampleRate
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
		attackMs = value
	case 1:
		releaseMs = value
	case 2:
		level = float32(math.Pow(10, float64(value)/20))
	}
}

//export hafen_note_on
func noteOn(noteID, channel, key int32, velocity float32) {
	chosen := &voices[0]
	for i := range voices { // a free voice, or else the oldest
		v := &voices[i]
		if !v.active {
			chosen = v
			break
		}
		if v.age < chosen.age {
			chosen = v
		}
	}
	notes++
	*chosen = voice{active: true, noteID: noteID, channel: channel, key: key, velocity: velocity, age: notes}
}

//export hafen_note_off
func noteOff(noteID, channel, key int32, velocity float32) {
	for i := range voices {
		if v := &voices[i]; v.is(noteID, channel, key) && !v.released {
			v.released = true
			v.fall = v.envelope / (releaseMs * 0.001 * rate)
		}
	}
}

//export hafen_note_expression
func noteExpression(noteID, channel, key, expression int32, value float32) {
	for i := range voices {
		if v := &voices[i]; expression == tuningExpression && v.is(noteID, channel, key) {
			v.tuning = value
		}
	}
}

//export hafen_midi
func midi(status, data1, data2 int32) {
	if status&0xf0 == 0xe0 { // pitch bend, by 2 semitones
		bend[status&0x0f] = 2 * float32((data2<<7|data1)-8192) / 8192
	}
}

//export hafen_tail
func tail() int32 {
	return int32(releaseMs*0.001*rate) + 1
}

//export hafen_process
func process(frames int32) {
	rise := 1 / (attackMs * 0.001 * rate)
	clear(output[0][:frames])
	for n := range voices {
		v := &voices[n]
		if !v.active {
			continue
		}
		semitones := float32(v.key-69) + v.tuning + bend[v.channel&0x0f]
		step := 440 * float32(math.Pow(2, float64(semitones)/12)) / rate
		for i := range frames {
			if v.released {
				v.envelope -= v.fall
				if v.envelope <= 0 {
					v.active = false
					break
				}
			} else {
				v.envelope = min(v.envelope+rise, 1)
			}
			output[0][i] += float32(math.Sin(float64(6.2831853*v.phase))) * v.envelope * v.velocity * level
			v.phase += step
			v.phase -= float32(math.Floor(float64(v.phase)))
		}
	}
	copy(output[1][:frames], output[0][:frames])
}
