// See core/test/library/c/kit.c: the same blocks, the same way.
package main

import "hafenplugin/hafen"

var (
	output [2][1024]float32
	rate   float32
	block  int
	t      int

	noise       hafen.Noise
	source, osc hafen.Osc
	adsr        hafen.Adsr
	onepole     hafen.OnePole
	dcblock     hafen.DcBlock
	biquad      hafen.Biquad
	svf         hafen.Svf
	delay       hafen.Delay
	delayData   [4096]float32
	echo        hafen.Echo
	chorus      hafen.Chorus
	pitch       hafen.PitchShift
	overdrive   = hafen.Overdrive{Amount: 0.6}
	driven      = hafen.Chain{&overdrive}
	compressor  hafen.Compressor
	prcrev      hafen.PrcRev
	jcrev       hafen.JcRev
	nrev        hafen.NRev
	freeverb    hafen.Freeverb
	pluck       hafen.Pluck
	clarinet    hafen.Clarinet
	flute       hafen.Flute
	ladder      hafen.Ladder
)

func main() {}

func start() {
	t = 0
	noise.Init()
	source.Init(rate)
	source.Freq(110)
	osc.Init(rate)
	osc.Freq(1234)
	switch block {
	case 4:
		adsr.Init(rate)
		adsr.Set(0.01, 0.05, 0.5, 0.1)
		adsr.On()
	case 5:
		onepole.Init(rate)
		onepole.Set(800)
	case 6:
		dcblock.Init()
	case 7, 8, 9, 10, 11, 12, 13:
		biquad.Init(rate)
		biquad.Set(hafen.Kind(block-7), 900, 2, 6)
	case 14, 15, 16:
		svf.Init(rate)
		svf.Set(700, 4)
	case 17:
		delay.Init(delayData[:])
	case 18:
		echo.Init(rate)
		echo.Set(0.11, 0.5, 0.5)
	case 19:
		chorus.Init(rate)
		chorus.Set(15, 1.5, 0.3, 0.5)
	case 20:
		pitch.Init(rate)
		pitch.Set(1.5, 0.8)
	case 22:
		compressor.Init(rate)
	case 23:
		prcrev.Init(rate)
		prcrev.Set(1.5, 0.4)
	case 24:
		jcrev.Init(rate)
		jcrev.Set(1.5, 0.4)
	case 25:
		nrev.Init(rate)
		nrev.Set(1.5, 0.4)
	case 26:
		freeverb.Init(rate)
		freeverb.Set(0.6, 0.4, 0.5)
	case 27:
		pluck.Init(rate)
		pluck.NoteOn(220, 0.8)
	case 28:
		clarinet.Init(rate)
		clarinet.NoteOn(220, 0.8)
	case 29:
		flute.Init(rate)
		flute.NoteOn(440, 0.8)
	case 30:
		ladder.Init(rate)
		ladder.Set(700, 0.8, 2)
	}
}

//export hafen_prepare
func prepare(sampleRate float32) {
	rate = sampleRate
	block = 0
	start()
}

//export hafen_output
func outputBuffer(bus, channel int32) *float32 {
	return &output[channel][0]
}

//export hafen_set_param
func setParam(id int32, value float32) {
	block = int(value)
	start()
}

//export hafen_process
func process(frames int32) {
	for i := range int(frames) {
		var x float32
		if t < 4800 {
			x = 0.4 * source.Saw()
			x += 0.1 * noise.Tick()
		}
		release := t == 12000
		var left, right float32
		switch block {
		case 0:
			left = osc.Sine()
		case 1:
			left = osc.Saw()
		case 2:
			left = osc.Square()
		case 3:
			left = osc.Triangle()
		case 4:
			if release {
				adsr.Off()
			}
			left = adsr.Tick()
		case 5:
			left = onepole.Tick(x)
		case 6:
			left = dcblock.Tick(x + 0.2)
		case 7, 8, 9, 10, 11, 12, 13:
			left = biquad.Tick(x)
		case 14:
			left = svf.Tick(x)
		case 15:
			svf.Tick(x)
			left = svf.Band
		case 16:
			svf.Tick(x)
			left = svf.High
		case 17:
			delay.Write(x)
			left, right = delay.Read(1000.25), delay.Tap(7)
		case 18:
			left = echo.Tick(x)
		case 19:
			left = chorus.Tick(x)
			right = chorus.Right
		case 20:
			left = pitch.Tick(x)
		case 21:
			left = driven.Tick(x)
		case 22:
			left = compressor.Tick(x)
		case 23:
			left = prcrev.Tick(x)
			right = prcrev.Right
		case 24:
			left = jcrev.Tick(x)
			right = jcrev.Right
		case 25:
			left = nrev.Tick(x)
			right = nrev.Right
		case 26:
			left = freeverb.Tick(x)
			right = freeverb.Right
		case 27:
			if release {
				pluck.NoteOff()
			}
			left = pluck.Tick()
		case 28:
			if release {
				clarinet.NoteOff()
			}
			left = clarinet.Tick()
		case 29:
			if release {
				flute.NoteOff()
			}
			left = flute.Tick()
		case 30:
			left = ladder.Tick(x)
		}
		output[0][i] = left
		output[1][i] = right
		t++
	}
}
