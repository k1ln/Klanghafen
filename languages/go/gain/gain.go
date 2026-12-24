// Gain in Go, compiled by TinyGo. The contract is in core/hafen_dsp.h, the parameters are in
// plugin.json.
package main

import "math"

const maxFrames = 1024

var (
	input, output [2][maxFrames]float32
	db            float32 // parameter 0
	current       float32 = 1
	snap                  = true
)

func main() {}

//export hafen_prepare
func prepare(sampleRate float32) {
	snap = true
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
	if id == 0 {
		db = value
	}
}

//export hafen_process
func process(frames int32) {
	end := float32(math.Pow(10, float64(db)/20))
	if snap {
		current = end
		snap = false
	}
	step := (end - current) / float32(frames)
	for c := range output {
		for i := range frames {
			output[c][i] = input[c][i] * (current + step*float32(i+1))
		}
	}
	current = end
}
