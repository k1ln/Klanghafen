// Drive, filter, echo and reverb in a row, built from the library in lib/go. The contract is in
// core/hafen_dsp.h, the parameters are in plugin.json, the blocks in docs/library.md.
package main

import "hafenplugin/hafen"

const maxFrames = 1024

// One per channel.
type side struct {
	drive  hafen.Overdrive
	filter hafen.Svf
	echo   hafen.Echo
	reverb hafen.Freeverb
	chain  hafen.Chain // the four in the order the sound goes through them
}

var (
	sides         [2]side
	input, output [2][maxFrames]float32
)

func main() {}

//export hafen_reset
func reset() {
	for i := range sides {
		s := &sides[i]
		s.filter.Clear()
		s.echo.Clear()
		s.reverb.Clear()
	}
}

//export hafen_prepare
func prepare(sampleRate float32) {
	for i := range sides {
		s := &sides[i]
		s.filter.Init(sampleRate)
		s.echo.Init(sampleRate)
		s.reverb.Init(sampleRate)
		if s.chain == nil { // allocated once
			s.chain = hafen.Chain{&s.drive, &s.filter, &s.echo, &s.reverb}
		}
	}
}

//export hafen_input
func inputBuffer(bus, channel int32) *float32 {
	return &input[channel][0]
}

//export hafen_output
func outputBuffer(bus, channel int32) *float32 {
	return &output[channel][0]
}

//export hafen_set_param
func setParam(id int32, value float32) {
	for i := range sides {
		s := &sides[i]
		switch id {
		case 0:
			s.drive.Amount = value / 100
		case 1:
			s.filter.Set(value, 0.707)
		case 2:
			s.echo.Set([2]float32{0.25, 0.375}[i], 0.35, value/100) // seconds
		case 3:
			s.reverb.Set(0.7, 0.25, value/100)
		}
	}
}

//export hafen_tail
func tail() int32 {
	return 6 * 48000
}

//export hafen_process
func process(frames int32) {
	for c := range sides {
		s := &sides[c]
		for i := range frames {
			x := s.chain.Tick(input[c][i])
			if c == 1 { // the right side of the second reverb: wider
				x = s.reverb.Right
			}
			output[c][i] = x
		}
	}
}
