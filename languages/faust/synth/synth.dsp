// A synth in Faust: this is one voice. languages/faust/arch.c plays freq, gain and gate from the notes.
import("stdfaust.lib");

freq = nentry("freq", 440, 20, 20000, 0.01);
gain = nentry("gain", 1, 0, 1, 0.01);
gate = button("gate");

attack = hslider("Attack[id:0][unit:ms]", 5, 1, 1000, 1) / 1000;
release = hslider("Release[id:1][unit:ms][tail:ms]", 100, 5, 2000, 1) / 1000;
level = hslider("Level[id:2][unit:dB]", -12, -60, 0, 0.1) : ba.db2linear;

voice = os.osc(freq) * en.asr(attack, 1, release, gate) * gain * level;

process = voice <: _, _;
