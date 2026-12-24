// Gain in Faust. Sliders are the parameters of plugin.json; see languages/faust/arch.c for [id:N] and more.
// The program takes the channels of all input buses and gives those of all output buses.
import("stdfaust.lib");

gain = hslider("Gain[unit:dB]", 0, -60, 12, 0.01) : ba.db2linear : si.smoo;
process = *(gain), *(gain);
