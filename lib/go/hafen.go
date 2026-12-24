// Package hafen holds Klanghafen's building blocks in Go. The same blocks with the same numbers
// as lib/c/hafen_lib.h; docs/library.md lists them. The build copies this package into every Go
// plugin:
//
//	import "hafenplugin/hafen"
//
//	var osc hafen.Osc                      // blocks are globals: nothing allocates
//	osc.Init(sampleRate)                   // in hafen_prepare; never copy a block afterwards
//	x := reverb.Tick(filter.Tick(osc.Saw()))
//	chain := hafen.Chain{&filter, &reverb} // the same, as a value: chain.Tick(x)
//
// The reverbs, chorus, pitch shifter and instruments are ports of the Synthesis ToolKit (STK)
// by Perry R. Cook and Gary P. Scavone: lib/LICENSE-STK.txt.
package hafen

import "math"

const (
	tau = float32(6.28318530718)
	pi  = float32(3.14159265359)
)

func sin(x float32) float32    { return float32(math.Sin(float64(x))) }
func cos(x float32) float32    { return float32(math.Cos(float64(x))) }
func exp(x float32) float32    { return float32(math.Exp(float64(x))) }
func pow(x, y float32) float32 { return float32(math.Pow(float64(x), float64(y))) }
func floor(x float32) float32  { return float32(math.Floor(float64(x))) }
func abs(x float32) float32    { return float32(math.Abs(float64(x))) }

func clamp(x, low, high float32) float32 {
	if x < low {
		return low
	}
	if x > high {
		return high
	}
	return x
}

// Db turns decibels into a factor.
func Db(db float32) float32 { return pow(10, db/20) }

// NoteHz is the pitch of a MIDI key.
func NoteHz(key float32) float32 { return 440 * pow(2, (key-69)/12) }

// Effect is something one sample goes into and one comes out of.
type Effect interface{ Tick(x float32) float32 }

// Chain sends a sample through its effects, one after the other.
type Chain []Effect

// Tick implements Effect, so a chain can be part of another.
func (c Chain) Tick(x float32) float32 {
	for _, effect := range c {
		x = effect.Tick(x)
	}
	return x
}

// Noise is white, -1..1, the same series every time.
type Noise struct{ state uint32 }

func (n *Noise) Init() { n.state = 22222 }
func (n *Noise) Tick() float32 {
	n.state = n.state*1664525 + 1013904223
	return float32(int32(n.state)) / 2147483648.0
}

func blep(t, step float32) float32 {
	if t < step {
		t /= step
		return t + t - t*t - 1
	}
	if t > 1-step {
		t = (t - 1) / step
		return t*t + t + t + 1
	}
	return 0
}

// Osc gives a sine, and a saw and square without aliasing (polyBLEP).
type Osc struct{ rate, phase, step float32 }

func (o *Osc) Freq(hz float32) { o.step = hz / o.rate }
func (o *Osc) Clear()          { o.phase = 0 }
func (o *Osc) Init(rate float32) {
	o.rate = rate
	o.Freq(440)
	o.Clear()
}
func (o *Osc) advance() {
	o.phase += o.step
	o.phase -= floor(o.phase)
}
func (o *Osc) Sine() float32 {
	y := sin(tau * o.phase)
	o.advance()
	return y
}
func (o *Osc) Saw() float32 {
	y := 2*o.phase - 1 - blep(o.phase, o.step)
	o.advance()
	return y
}
func (o *Osc) Square() float32 {
	half := o.phase + 0.5
	half -= floor(half)
	naive := float32(-1)
	if o.phase < 0.5 {
		naive = 1
	}
	y := naive + blep(o.phase, o.step) - blep(half, o.step)
	o.advance()
	return y
}
func (o *Osc) Triangle() float32 {
	y := 1 - 4*abs(o.phase-0.5)
	o.advance()
	return y
}

// Adsr is the envelope. Times in seconds, sustain 0..1.
type Adsr struct {
	rate, attack, decay, sustain, release, value, fall float32
	stage                                              int // 0 idle, 1 attack, 2 decay, 3 sustain, 4 release
}

func (e *Adsr) Set(attack, decay, sustain, release float32) {
	e.attack, e.decay, e.sustain, e.release = attack, decay, sustain, release
}
func (e *Adsr) Clear() { e.value, e.stage = 0, 0 }
func (e *Adsr) Init(rate float32) {
	e.rate = rate
	e.Set(0.005, 0.1, 0.7, 0.2)
	e.Clear()
}
func (e *Adsr) On() { e.stage = 1 }
func (e *Adsr) Off() {
	if e.stage != 0 {
		e.stage = 4
		e.fall = e.value / max(1, e.release*e.rate)
	}
}
func (e *Adsr) Active() bool { return e.stage != 0 }
func (e *Adsr) Tick() float32 {
	switch e.stage {
	case 1:
		e.value += 1 / max(1, e.attack*e.rate)
		if e.value >= 1 {
			e.value, e.stage = 1, 2
		}
	case 2:
		e.value -= (1 - e.sustain) / max(1, e.decay*e.rate)
		if e.value <= e.sustain {
			e.value, e.stage = e.sustain, 3
		}
	case 3:
		e.value = e.sustain
	case 4:
		e.value -= e.fall
		if e.value <= 0 {
			e.value, e.stage = 0, 0
		}
	}
	return e.value
}

// OnePole is a lowpass; x minus the lowpass is a highpass.
type OnePole struct{ rate, a, y float32 }

func (f *OnePole) Set(hz float32) { f.a = exp(-tau * hz / f.rate) }
func (f *OnePole) Clear()         { f.y = 0 }
func (f *OnePole) Init(rate float32) {
	f.rate = rate
	f.Set(1000)
	f.Clear()
}
func (f *OnePole) Tick(x float32) float32 {
	f.y = (1-f.a)*x + f.a*f.y
	return f.y
}

// DcBlock removes a constant offset.
type DcBlock struct{ x1, y1 float32 }

func (f *DcBlock) Clear() { f.x1, f.y1 = 0, 0 }
func (f *DcBlock) Init()  { f.Clear() }
func (f *DcBlock) Tick(x float32) float32 {
	f.y1 = x - f.x1 + 0.995*f.y1
	f.x1 = x
	return f.y1
}

// Kind of a Biquad.
type Kind int

const (
	Lowpass Kind = iota
	Highpass
	Bandpass
	Notch
	Peak
	Lowshelf
	Highshelf
)

// Biquad uses the formulas of Robert Bristow-Johnson's audio EQ cookbook.
type Biquad struct{ rate, b0, b1, b2, a1, a2, x1, x2, y1, y2 float32 }

// Set takes q, the resonance (0.707 is flat), and db, the boost or cut of Peak and the shelves.
func (f *Biquad) Set(kind Kind, hz, q, db float32) {
	w := tau * clamp(hz, 10, f.rate*0.49) / f.rate
	cw, sw := cos(w), sin(w)
	alpha := sw / (2 * q)
	a := pow(10, db/40)
	s := 2 * float32(math.Sqrt(float64(a))) * alpha
	a0, a1, a2 := 1+alpha, -2*cw, 1-alpha
	var b0, b1, b2 float32
	switch kind {
	case Highpass:
		b0, b1 = (1+cw)/2, -(1+cw)
		b2 = b0
	case Bandpass:
		b0, b1, b2 = alpha, 0, -alpha
	case Notch:
		b0, b1, b2 = 1, -2*cw, 1
	case Peak:
		b0, b1, b2 = 1+alpha*a, -2*cw, 1-alpha*a
		a0, a2 = 1+alpha/a, 1-alpha/a
	case Lowshelf:
		b0 = a * ((a + 1) - (a-1)*cw + s)
		b1 = 2 * a * ((a - 1) - (a+1)*cw)
		b2 = a * ((a + 1) - (a-1)*cw - s)
		a0 = (a + 1) + (a-1)*cw + s
		a1 = -2 * ((a - 1) + (a+1)*cw)
		a2 = (a + 1) + (a-1)*cw - s
	case Highshelf:
		b0 = a * ((a + 1) + (a-1)*cw + s)
		b1 = -2 * a * ((a - 1) + (a+1)*cw)
		b2 = a * ((a + 1) + (a-1)*cw - s)
		a0 = (a + 1) - (a-1)*cw + s
		a1 = 2 * ((a - 1) - (a+1)*cw)
		a2 = (a + 1) - (a-1)*cw - s
	default: // Lowpass
		b0, b1 = (1-cw)/2, 1-cw
		b2 = b0
	}
	f.b0, f.b1, f.b2, f.a1, f.a2 = b0/a0, b1/a0, b2/a0, a1/a0, a2/a0
}
func (f *Biquad) Clear() { f.x1, f.x2, f.y1, f.y2 = 0, 0, 0, 0 }
func (f *Biquad) Init(rate float32) {
	f.rate = rate
	f.Set(Lowpass, 1000, 0.707, 0)
	f.Clear()
}
func (f *Biquad) Tick(x float32) float32 {
	y := f.b0*x + f.b1*f.x1 + f.b2*f.x2 - f.a1*f.y1 - f.a2*f.y2
	f.x2, f.x1 = f.x1, x
	f.y2, f.y1 = f.y1, y
	return y
}

// Svf is a state variable filter (Andrew Simper): safe to sweep fast. Tick returns the lowpass.
type Svf struct {
	rate, k, a1, a2, a3, ic1, ic2 float32
	Low, Band, High               float32
}

func (f *Svf) Set(hz, q float32) {
	g := float32(math.Tan(float64(pi * clamp(hz, 10, f.rate*0.49) / f.rate)))
	f.k = 1 / q
	f.a1 = 1 / (1 + g*(g+f.k))
	f.a2 = g * f.a1
	f.a3 = g * f.a2
}
func (f *Svf) Clear() { f.ic1, f.ic2, f.Low, f.Band, f.High = 0, 0, 0, 0, 0 }
func (f *Svf) Init(rate float32) {
	f.rate = rate
	f.Set(1000, 0.707)
	f.Clear()
}
func (f *Svf) Tick(x float32) float32 {
	v3 := x - f.ic2
	v1 := f.a1*f.ic1 + f.a2*v3
	v2 := f.ic2 + f.a2*f.ic1 + f.a3*v3
	f.ic1 = 2*v1 - f.ic1
	f.ic2 = 2*v2 - f.ic2
	f.Low, f.Band, f.High = v2, v1, x-f.k*v1-v2
	return v2
}

// Ladder is a Moog style filter, 24 dB an octave (Stilson and Smith). Resonance 0..1 (near 1
// it sings by itself), drive 1 and up pushes the input into tanh.
type Ladder struct {
	rate, p, k, r, drive, scale, prev, oldx float32
	y                                       [4]float32
	old                                     [3]float32
}

func tanh(x float32) float32 { return float32(math.Tanh(float64(x))) }

func (f *Ladder) Set(hz, resonance, drive float32) {
	twice := f.rate * 2 // it runs at twice the rate
	w := 2 * clamp(hz, 20, twice*0.45) / twice
	f.p = w * (1.8 - 0.8*w)
	f.k = 2*f.p - 1
	t := (1 - f.p) * 1.386249
	t2 := 12 + t*t
	f.r = resonance * (t2 + 6*t) / (t2 - 6*t)
	f.drive = max(drive, 0.001)
	f.scale = 1 / tanh(f.drive)
}
func (f *Ladder) Clear() { f.prev, f.oldx, f.y, f.old = 0, 0, [4]float32{}, [3]float32{} }
func (f *Ladder) Init(rate float32) {
	f.rate = rate
	f.Set(1000, 0.3, 1)
	f.Clear()
}
func (f *Ladder) Tick(x float32) float32 {
	driven := tanh(f.drive*x) * f.scale
	sum := float32(0)
	for half := 1; half <= 2; half++ {
		in := f.prev + (driven-f.prev)*0.5*float32(half) - f.r*f.y[3]
		f.y[0] = in*f.p + f.oldx*f.p - f.k*f.y[0]
		for i := 1; i < 4; i++ {
			f.y[i] = f.y[i-1]*f.p + f.old[i-1]*f.p - f.k*f.y[i]
		}
		f.y[3] -= f.y[3] * f.y[3] * f.y[3] / 6
		f.oldx = in
		f.old = [3]float32{f.y[0], f.y[1], f.y[2]}
		sum += f.y[3]
	}
	f.prev = driven
	if !(abs(sum) < 1000) { // it ran away
		f.Clear()
		return 0
	}
	return sum * 0.5
}

// Delay is a delay line on memory you give it.
type Delay struct {
	data []float32
	at   int
}

func (d *Delay) Clear() {
	clear(d.data)
	d.at = 0
}
func (d *Delay) Init(buffer []float32) {
	d.data = buffer
	d.Clear()
}
func (d *Delay) Write(x float32) {
	d.data[d.at] = x
	d.at++
	if d.at == len(d.data) {
		d.at = 0
	}
}

// Tap is the sample written n writes before the last one; 0 is the last.
func (d *Delay) Tap(n int) float32 {
	i := d.at - 1 - n
	if i < 0 {
		i += len(d.data)
	}
	return d.data[i]
}

// Read is the same between two samples.
func (d *Delay) Read(n float32) float32 {
	i := int(n)
	frac := n - float32(i)
	return d.Tap(i)*(1-frac) + d.Tap(i+1)*frac
}

const echoSize = 262144

// Echo goes up to 5 seconds at 48 kHz. Time in seconds, feedback and mix 0..1.
type Echo struct {
	rate, time, feedback, mix float32
	line                      Delay
	data                      [echoSize]float32
}

func (e *Echo) Set(time, feedback, mix float32) {
	e.time = clamp(time*e.rate, 1, echoSize-2)
	e.feedback, e.mix = feedback, mix
}
func (e *Echo) Clear() { e.line.Clear() }
func (e *Echo) Init(rate float32) {
	e.rate = rate
	e.line.Init(e.data[:])
	e.Set(0.3, 0.35, 0.3)
}
func (e *Echo) Tick(x float32) float32 {
	wet := e.line.Read(e.time - 1)
	e.line.Write(x + wet*e.feedback)
	return x + (wet-x)*e.mix
}

const chorusSize = 16384

// Chorus (STK). Delay in milliseconds (up to 50), sweep speed in Hz, depth and mix 0..1.
type Chorus struct {
	rate, base, depth, mix float32
	Right                  float32
	lfo                    [2]Osc
	line                   [2]Delay
	data                   [2][chorusSize]float32
}

func (c *Chorus) Set(delayMs, speed, depth, mix float32) {
	c.base = clamp(delayMs*0.001*c.rate, 2, chorusSize/2)
	c.lfo[0].Freq(speed)
	c.lfo[1].Freq(speed * 1.1111)
	c.depth, c.mix = depth, mix
}
func (c *Chorus) Clear() {
	for i := range 2 {
		c.line[i].Clear()
		c.lfo[i].Clear()
	}
	c.Right = 0
}
func (c *Chorus) Init(rate float32) {
	c.rate = rate
	for i := range 2 {
		c.lfo[i].Init(rate)
		c.line[i].Init(c.data[i][:])
	}
	c.Set(20, 0.2, 0.05, 0.5)
	c.Right = 0
}
func (c *Chorus) Tick(x float32) float32 {
	left := c.base * 0.707 * (1 + c.depth*c.lfo[0].Sine())
	right := c.base * 0.5 * (1 - c.depth*c.lfo[1].Sine())
	c.line[0].Write(x)
	c.line[1].Write(x)
	c.Right = c.mix*(c.line[1].Read(right)-x) + x
	return c.mix*(c.line[0].Read(left)-x) + x
}

const pitchLength = 5024

// PitchShift (STK): ratio 2 is an octave up, 0.5 an octave down.
type PitchShift struct {
	step, delay, mix float32
	line             Delay
	data             [8192]float32
}

func (p *PitchShift) Set(ratio, mix float32) {
	p.step = 1 - ratio
	if ratio == 1 {
		p.delay = pitchLength/2 + 12
	}
	p.mix = mix
}
func (p *PitchShift) Clear() { p.line.Clear() }
func (p *PitchShift) Init(rate float32) {
	p.delay = 0
	p.line.Init(p.data[:])
	p.Set(1, 0.5)
}
func (p *PitchShift) Tick(x float32) float32 {
	const length, half = float32(pitchLength), float32(pitchLength / 2)
	p.delay += p.step
	for p.delay >= length {
		p.delay -= length
	}
	for p.delay < 0 {
		p.delay += length
	}
	other := p.delay + half
	if other >= length {
		other -= length
	}
	fade := 0.5 * (cos(float32(int(p.delay))*(tau/length)) + 1)
	fadeOther := 0.5 * (cos(float32(int(other))*(tau/length)) + 1)
	early := p.line.Tap(int(other))
	p.line.Write(x)
	wet := fade*early + fadeOther*p.line.Read(p.delay)
	return p.mix*wet + (1-p.mix)*x
}

// Drive clips softly: amount 0 changes nothing, 1 is heavy.
func Drive(x, amount float32) float32 {
	gain := 1 + amount*amount*30
	return gain * x / (1 + (gain-1)*abs(x))
}

// Overdrive is Drive as an Effect, for a Chain.
type Overdrive struct{ Amount float32 }

func (d *Overdrive) Tick(x float32) float32 { return Drive(x, d.Amount) }

// Compressor takes the threshold in dB, a ratio like 4 (to 1), attack and release in seconds.
// Gain is what it applies.
type Compressor struct {
	rate, threshold, ratio, attack, release, level float32
	Gain                                           float32
}

func (c *Compressor) Set(threshold, ratio, attack, release float32) {
	c.threshold, c.ratio = threshold, ratio
	c.attack = exp(-1 / max(1, attack*c.rate))
	c.release = exp(-1 / max(1, release*c.rate))
}
func (c *Compressor) Clear() { c.level, c.Gain = 0, 1 }
func (c *Compressor) Init(rate float32) {
	c.rate = rate
	c.Set(-18, 4, 0.005, 0.1)
	c.Clear()
}

// Key compresses x, listening to sidechain.
func (c *Compressor) Key(x, sidechain float32) float32 {
	in := abs(sidechain)
	keep := c.release
	if in > c.level {
		keep = c.attack
	}
	c.level = keep*c.level + (1-keep)*in
	over := 20*float32(math.Log10(float64(c.level+1e-9))) - c.threshold
	c.Gain = 1
	if over > 0 {
		c.Gain = Db(over * (1/c.ratio - 1))
	}
	return x * c.Gain
}
func (c *Compressor) Tick(x float32) float32 { return c.Key(x, x) }

func isPrime(n int) bool {
	if n%2 == 0 {
		return n == 2
	}
	for i := 3; i*i <= n; i += 2 {
		if n%i == 0 {
			return false
		}
	}
	return true
}

// A line length for this sample rate: STK takes the next odd prime.
func primeLength(length int, scale float32, most int) int {
	n := int(floor(scale * float32(length)))
	if n%2 == 0 {
		n++
	}
	for !isPrime(n) {
		n += 2
	}
	return min(n, most)
}

// One allpass of the Schroeder reverbs.
func allpass(line *Delay, length int, x float32) float32 {
	delayed := line.Tap(length)
	fed := 0.7*delayed + x
	line.Write(fed)
	return -(0.7 * fed) + delayed
}
func combGain(length int, t60, rate float32) float32 {
	return pow(10, -3*float32(length)/(t60*rate))
}

// PrcRev (Perry R. Cook) is the cheapest reverb.
type PrcRev struct {
	rate, mix float32
	Right     float32
	length    [4]int
	comb      [2]float32
	line      [4]Delay
	allpasses [2][4096]float32
	combs     [2][10240]float32
}

// Set takes t60, the seconds until the tail is 60 dB down.
func (r *PrcRev) Set(t60, mix float32) {
	for i := range 2 {
		r.comb[i] = combGain(r.length[i+2], t60, r.rate)
	}
	r.mix = mix
}
func (r *PrcRev) Clear() {
	for i := range r.line {
		r.line[i].Clear()
	}
	r.Right = 0
}
func (r *PrcRev) Init(rate float32) {
	lengths := [4]int{341, 613, 1557, 2137}
	r.rate = rate
	for i := range 4 {
		most := 10238
		if i < 2 {
			most = 4094
			r.line[i].Init(r.allpasses[i][:])
		} else {
			r.line[i].Init(r.combs[i-2][:])
		}
		r.length[i] = lengths[i]
		if rate != 44100 {
			r.length[i] = primeLength(lengths[i], rate/44100.0, most)
		}
	}
	r.Set(1, 0.3)
	r.Right = 0
}
func (r *PrcRev) Tick(x float32) float32 {
	a := allpass(&r.line[0], r.length[0], x)
	b := allpass(&r.line[1], r.length[1], a)
	var sides [2]float32
	for i := range 2 {
		line, n := &r.line[i+2], r.length[i+2]
		line.Write(b + r.comb[i]*line.Tap(n))
		sides[i] = r.mix*line.Tap(n) + (1-r.mix)*x
	}
	r.Right = sides[1]
	return sides[0]
}

// JcRev (John Chowning): three allpasses, four damped combs.
type JcRev struct {
	rate, mix  float32
	Right      float32
	length     [9]int
	comb, damp [4]float32
	line       [9]Delay
	combs      [4][8192]float32
	allpasses  [3][2048]float32
	outs       [2][1024]float32
}

func (r *JcRev) Set(t60, mix float32) {
	for i := range 4 {
		r.comb[i] = combGain(r.length[i], t60, r.rate)
	}
	r.mix = mix
}
func (r *JcRev) Clear() {
	for i := range r.line {
		r.line[i].Clear()
	}
	r.damp = [4]float32{}
	r.Right = 0
}
func (r *JcRev) Init(rate float32) {
	lengths := [9]int{1116, 1356, 1422, 1617, 225, 341, 441, 211, 179}
	r.rate = rate
	for i := range 9 {
		var buffer []float32
		switch {
		case i < 4:
			buffer = r.combs[i][:]
		case i < 7:
			buffer = r.allpasses[i-4][:]
		default:
			buffer = r.outs[i-7][:]
		}
		r.line[i].Init(buffer)
		r.length[i] = lengths[i]
		if rate != 44100 {
			r.length[i] = primeLength(lengths[i], rate/44100.0, len(buffer)-2)
		}
	}
	r.Set(1, 0.3)
	r.damp = [4]float32{}
	r.Right = 0
}
func (r *JcRev) Tick(x float32) float32 {
	a := x
	for i := 4; i < 7; i++ {
		a = allpass(&r.line[i], r.length[i], a)
	}
	var sum float32
	for i := range 4 {
		// The damping: a one pole lowpass with its pole at 0.2.
		r.damp[i] = 0.8*(r.comb[i]*r.line[i].Tap(r.length[i])) + 0.2*r.damp[i]
		fed := a + r.damp[i]
		r.line[i].Write(fed)
		sum += fed
	}
	r.line[7].Write(sum)
	r.line[8].Write(sum)
	dry := (1 - r.mix) * x
	r.Right = 0.7 * (r.mix*r.line[8].Tap(r.length[8]) + dry)
	return 0.7 * (r.mix*r.line[7].Tap(r.length[7]) + dry)
}

// NRev: six combs, then allpasses. Denser than the two above.
type NRev struct {
	rate, mix, lowpass float32
	Right              float32
	length             [14]int
	comb               [6]float32
	line               [14]Delay
	combs              [6][18432]float32
	allpasses          [8][4096]float32
}

func (r *NRev) Set(t60, mix float32) {
	for i := range 6 {
		r.comb[i] = combGain(r.length[i], t60, r.rate)
	}
	r.mix = mix
}
func (r *NRev) Clear() {
	for i := range r.line {
		r.line[i].Clear()
	}
	r.lowpass, r.Right = 0, 0
}
func (r *NRev) Init(rate float32) {
	lengths := [14]int{1433, 1601, 1867, 2053, 2251, 2399, 347, 113, 37, 59, 53, 43, 37, 29}
	r.rate = rate
	for i := range 14 {
		var buffer []float32
		if i < 6 {
			buffer = r.combs[i][:]
		} else {
			buffer = r.allpasses[i-6][:]
		}
		r.line[i].Init(buffer)
		r.length[i] = primeLength(lengths[i], rate/25641.0, len(buffer)-2)
	}
	r.Set(1, 0.3)
	r.lowpass, r.Right = 0, 0
}
func (r *NRev) Tick(x float32) float32 {
	var sum float32
	for i := range 6 {
		line := &r.line[i]
		line.Write(x + r.comb[i]*line.Tap(r.length[i]))
		sum += line.Tap(r.length[i])
	}
	for i := 6; i < 9; i++ {
		sum = allpass(&r.line[i], r.length[i], sum)
	}
	r.lowpass = 0.7*r.lowpass + 0.3*sum
	a := allpass(&r.line[9], r.length[9], r.lowpass)
	left := allpass(&r.line[10], r.length[10], a)
	right := allpass(&r.line[11], r.length[11], a)
	dry := (1 - r.mix) * x
	r.Right = r.mix*right + dry
	return r.mix*left + dry
}

// Freeverb (Jezar at Dreampoint, public domain), as in STK.
type Freeverb struct {
	room, damp, dry, wet float32
	Right                float32
	length               [24]int
	low                  [16]float32
	line                 [24]Delay
	combs                [16][8192]float32
	allpasses            [8][4096]float32
}

// Set takes room, damp and mix, all 0..1.
func (r *Freeverb) Set(room, damp, mix float32) {
	wet, dry := 3*mix, 2*(1-mix)
	wet /= wet + dry
	dry /= wet + dry
	r.wet, r.dry = wet, dry
	r.room = room*0.28 + 0.7
	r.damp = damp * 0.4
}
func (r *Freeverb) Clear() {
	for i := range r.line {
		r.line[i].Clear()
	}
	r.low = [16]float32{}
	r.Right = 0
}
func (r *Freeverb) Init(rate float32) {
	combs := [8]int{1617, 1557, 1491, 1422, 1356, 1277, 1188, 1116}
	allpasses := [4]int{225, 556, 441, 341}
	scale := rate / 44100.0
	for i := range 24 {
		var buffer []float32
		var base, spread int
		if i < 16 {
			buffer, base = r.combs[i][:], combs[i%8]
		} else {
			buffer, base = r.allpasses[i-16][:], allpasses[i%4]
		}
		if (i >= 8 && i < 16) || i >= 20 {
			spread = 23
		}
		r.line[i].Init(buffer)
		r.length[i] = min(int(floor(scale*float32(base)))+spread, len(buffer)-2)
	}
	r.Set(0.75, 0.25, 0.3)
	r.low = [16]float32{}
	r.Right = 0
}
func (r *Freeverb) Tick(x float32) float32 {
	input := (x + x) * 0.015
	var sides [2]float32
	for i := range 16 {
		line := &r.line[i]
		r.low[i] = (1-r.damp)*line.Tap(r.length[i]-1) + r.damp*r.low[i]
		fed := input + r.room*r.low[i]
		line.Write(fed)
		sides[i/8] += fed
	}
	for i := 16; i < 24; i++ {
		line, side := &r.line[i], (i-16)/4
		delayed := line.Tap(r.length[i] - 1)
		fed := sides[side] + 0.5*delayed
		line.Write(fed)
		sides[side] = -fed + 1.5*delayed
	}
	r.Right = sides[1]*r.wet + x*r.dry
	return sides[0]*r.wet + x*r.dry
}

const pluckSize = 8192

// Pluck is a plucked string (Karplus-Strong, STK), down to 40 Hz.
type Pluck struct {
	rate, gain, coeff, apOut, zero float32
	lag                            int
	noise                          Noise
	line                           Delay
	data                           [pluckSize]float32
}

func (p *Pluck) Clear() {
	p.line.Clear()
	p.apOut, p.zero = 0, 0
}
func (p *Pluck) Init(rate float32) {
	p.rate, p.gain, p.coeff, p.lag = rate, 0, 0, 1
	p.noise.Init()
	p.line.Init(p.data[:])
	p.Clear()
}

// An allpass interpolated delay of lag samples plus a fraction.
func (p *Pluck) vibrate(x float32) float32 {
	p.line.Write(x)
	p.apOut = p.coeff*(p.line.Tap(p.lag)-p.apOut) + p.line.Tap(p.lag+1)
	return p.apOut
}
func (p *Pluck) NoteOn(hz, velocity float32) {
	// The loop is the line, the filter (half a sample) and one sample of feedback.
	length := clamp(p.rate/hz-1.5, 1.5, pluckSize-4)
	p.lag = int(length - 0.5)
	frac := length - float32(p.lag)
	p.coeff = (1 - frac) / (1 + frac)
	p.gain = 0.995 + hz*0.000005
	if p.gain >= 1 {
		p.gain = 0.99999
	}
	pole := 0.999 - velocity*0.15
	var pick float32
	for i := 0; float32(i) < length; i++ { // one period of filtered noise
		pick = (1-pole)*(velocity*0.5*p.noise.Tick()) + pole*pick
		p.vibrate(0.6*p.apOut + pick)
	}
}
func (p *Pluck) NoteOff() { p.gain = 0.5 }
func (p *Pluck) Tick() float32 {
	in := p.apOut * p.gain
	filtered := 0.5*in + 0.5*p.zero
	p.zero = in
	return 3 * p.vibrate(filtered)
}

const clarinetSize = 4096

// Clarinet (STK): a reed and a tube.
type Clarinet struct {
	rate, length, value, target, speed, outGain, zero, last float32
	noise                                                   Noise
	vibrato                                                 Osc
	bore                                                    Delay
	data                                                    [clarinetSize]float32
}

func (c *Clarinet) Clear() {
	c.bore.Clear()
	c.vibrato.Clear()
	c.value, c.target, c.zero, c.last = 0, 0, 0, 0
}
func (c *Clarinet) Init(rate float32) {
	c.rate, c.length, c.speed, c.outGain = rate, 100, 0.001, 1
	c.noise.Init()
	c.vibrato.Init(rate)
	c.vibrato.Freq(5.735)
	c.bore.Init(c.data[:])
	c.Clear()
}
func (c *Clarinet) NoteOn(hz, velocity float32) {
	c.length = clamp(c.rate/hz*0.5-0.5-1, 1, clarinetSize-3)
	c.target = 0.55 + velocity*0.3
	c.speed = velocity * 0.005
	c.outGain = velocity + 0.001
}
func (c *Clarinet) NoteOff() { c.target, c.speed = 0, 0.005 }
func (c *Clarinet) Tick() float32 {
	if c.value < c.target {
		c.value = min(c.value+c.speed, c.target)
	} else {
		c.value = max(c.value-c.speed, c.target)
	}
	breath := c.value
	breath += breath * 0.2 * c.noise.Tick()
	breath += breath * 0.1 * c.vibrato.Sine()
	back := 0.5*c.last + 0.5*c.zero
	c.zero = c.last
	difference := -0.95*back - breath
	reed := clamp(0.7-0.3*difference, -1, 1)
	c.bore.Write(breath + difference*reed)
	c.last = c.bore.Read(c.length)
	return c.last * c.outGain
}

const fluteSize = 8192

// Flute (STK): a jet of air and a tube, down to 40 Hz. It plays a little sharp.
type Flute struct {
	rate, boreLength, jetLength, pole, lowpass, dcIn, dcOut, last  float32
	value, target, attack, decayStep, release, pressure, outGain float32
	stage                                                          int
	noise                                                          Noise
	vibrato                                                        Osc
	bore, jet                                                      Delay
	boreData, jetData                                              [fluteSize]float32
}

func (f *Flute) Clear() {
	f.bore.Clear()
	f.jet.Clear()
	f.vibrato.Clear()
	f.lowpass, f.dcIn, f.dcOut, f.last, f.value, f.target, f.stage = 0, 0, 0, 0, 0, 0, 0
}
func (f *Flute) Init(rate float32) {
	f.rate, f.boreLength, f.jetLength = rate, 100, 32
	f.pole = 0.7 - 0.1*22050.0/rate
	f.attack, f.release, f.pressure, f.outGain = 0.001, 0.001, 0, 1
	f.decayStep = 0.2 / (0.01 * rate)
	f.noise.Init()
	f.vibrato.Init(rate)
	f.vibrato.Freq(5.925)
	f.bore.Init(f.boreData[:])
	f.jet.Init(f.jetData[:])
	f.Clear()
}
func (f *Flute) NoteOn(hz, velocity float32) {
	tube := hz * 0.66666
	w := tau * tube / f.rate
	phaseDelay := float32(math.Atan2(float64(f.pole*sin(w)), float64(1-f.pole*cos(w)))) / w
	f.boreLength = clamp(f.rate/tube-phaseDelay-1, 1, fluteSize-3)
	f.jetLength = f.boreLength * 0.32
	f.pressure = (1.1 + velocity*0.2) / 0.8
	f.attack = velocity * 0.02
	f.outGain = velocity + 0.001
	f.target, f.stage = 1, 1
}
func (f *Flute) NoteOff() { f.release, f.target, f.stage = 0.01, 0, 4 }
func (f *Flute) Tick() float32 {
	switch f.stage {
	case 1:
		f.value += f.attack
		if f.value >= f.target {
			f.value, f.target, f.stage = f.target, 0.8, 2
		}
	case 2:
		f.value = max(f.value-f.decayStep, f.target)
	case 4:
		f.value -= f.release
		if f.value <= 0 {
			f.value, f.stage = 0, 0
		}
	}
	breath := f.pressure * f.value
	noise := 0.15 * f.noise.Tick()
	breath += breath * (noise + 0.05*f.vibrato.Sine())
	f.lowpass = (1-f.pole)*f.last + f.pole*f.lowpass
	reflected := -f.lowpass
	f.jet.Write(breath - 0.5*reflected)
	jet := f.jet.Read(f.jetLength)
	table := clamp(jet*(jet*jet-1), -1, 1)
	f.dcOut = table - f.dcIn + 0.99*f.dcOut
	f.dcIn = table
	f.bore.Write(f.dcOut + 0.5*reflected)
	f.last = f.bore.Read(f.boreLength)
	return 0.3 * f.last * f.outGain
}
