// A sidechain compressor in Go, compiled by TinyGo. The contract is in core/hafen_dsp.h, the
// parameters are in plugin.json.
package main

import "math"

const maxFrames = 1024

type stereo [2][maxFrames]float32

var (
	input               [2]stereo // by bus: the input, the sidechain
	output              stereo
	rate, envelope      float32 = 48000, 0
	threshold, ratio    float32 = -18, 4
	attackMs, releaseMs float32 = 10, 100
	key                 int     // the bus the level is taken from
)

func main() {}

//export hafen_prepare
func prepare(sampleRate float32) {
	rate = sampleRate
	envelope = 0
}

//export hafen_input
func inputBuffer(bus, channel int32) *float32 {
	return &input[bus][channel][0]
}

//export hafen_output
func outputBuffer(bus, channel int32) *float32 {
	return &output[channel][0]
}

//export hafen_set_param
func setParam(id int32, value float32) {
	switch id {
	case 0:
		threshold = value
	case 1:
		ratio = value
	case 2:
		attackMs = value
	case 3:
		releaseMs = value
	case 4:
		key = 0
		if value >= 0.5 {
			key = 1
		}
	}
}

//export hafen_reset
func reset() {
	envelope = 0
}

func coefficient(ms float32) float32 {
	return float32(math.Exp(float64(-1 / (ms * 0.001 * rate))))
}

//export hafen_process
func process(frames int32) {
	attack, release := coefficient(attackMs), coefficient(releaseMs)
	for i := range frames {
		level := max(abs(input[key][0][i]), abs(input[key][1][i]))
		smoothing := release
		if level > envelope {
			smoothing = attack
		}
		envelope = level + smoothing*(envelope-level)
		over := max(20*float32(math.Log10(float64(max(envelope, 1e-6))))-threshold, 0)
		gain := float32(math.Pow(10, float64(-over*(1-1/ratio)/20)))
		for c := range output {
			output[c][i] = input[0][c][i] * gain
		}
	}
}

func abs(x float32) float32 {
	return max(x, -x)
}
