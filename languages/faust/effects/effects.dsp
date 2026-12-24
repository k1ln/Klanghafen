// Drive, filter, echo and reverb in a row, from Faust's own libraries (stdfaust.lib).
import("stdfaust.lib");
declare tail "6"; // seconds of sound after the input or the last note ends

drive = hslider("Drive[id:0][unit:%]", 20, 0, 100, 1) / 100;
cutoff = hslider("Cutoff[id:1][unit:Hz]", 6000, 200, 16000, 1);
echo = hslider("Echo[id:2][unit:%]", 25, 0, 100, 1) / 100;
reverb = hslider("Reverb[id:3][unit:%]", 25, 0, 100, 1) / 100;

gain = 1 + drive * drive * 30;
clip(x) = gain * x / (1 + (gain - 1) * abs(x));

// The signal split in two, the wet part mixed back in. ":" pipes one block into the next, "<:" splits
// and ":>" adds up again.
echoed(time) = _ <: *(1 - echo), ((+ ~ (de.delay(262144, samples - 1) * 0.35)) : de.delay(262144, samples) : *(echo)) :> _
with { samples = int(time * ma.SR); };
room(spread) = _ <: *(1 - reverb), (re.mono_freeverb(0.9, 0.5, 0.1, spread) : *(reverb * 0.1)) :> _;

side(time, spread) = clip : fi.lowpass(2, cutoff) : echoed(time) : room(spread);

process = side(0.25, 0), side(0.375, 23);
