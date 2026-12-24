// A plucked string in a reverb, from Faust's own libraries (stdfaust.lib). This is one voice:
// languages/faust/arch.c plays freq, gain and gate from the notes.
import("stdfaust.lib");
declare tail "6"; // seconds of sound after the input or the last note ends

freq = nentry("freq", 440, 20, 20000, 0.01);
gain = nentry("gain", 1, 0, 1, 0.01);
gate = button("gate");

reverb = hslider("Reverb[id:0][unit:%]", 30, 0, 100, 1) / 100;
room = hslider("Room[id:1][unit:%]", 70, 0, 100, 1) / 100;
level = hslider("Level[id:2][unit:dB]", -6, -36, 6, 0.1) : ba.db2linear;

// A period of noise into a delay line that averages: Karplus-Strong.
period = ma.SR / max(40, freq);
burst = no.noise * gain * en.ar(0.001, period / ma.SR, gate);
string = burst : + ~ (de.fdelay(8192, period - 1.5) <: (_ + _') / 2 * (0.996 - 0.05 * (1 - gate)));

echoes = re.mono_freeverb(0.7 + 0.28 * room, 0.5, 0.25, 0);
voice = string * level <: *(1 - reverb), (echoes : *(reverb * 0.1)) :> _;

process = voice <: _, _;
