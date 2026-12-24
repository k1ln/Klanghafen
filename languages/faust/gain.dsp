// Gain in Faust. Sliders become parameters 0, 1, ... in the order they appear.
// The program must have 2 inputs and 2 outputs.
import("stdfaust.lib");

gain = hslider("Gain[unit:dB]", 0, -60, 12, 0.01) : ba.db2linear : si.smoo;
process = *(gain), *(gain);
