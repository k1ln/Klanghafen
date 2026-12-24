// A sidechain compressor in Faust. [id:N] is the parameter's id in plugin.json.
// The inputs are those of all buses in order: left, right, sidechain left, sidechain right.
import("stdfaust.lib");

threshold = hslider("Threshold[id:0][unit:dB]", -18, -60, 0, 0.1);
ratio = hslider("Ratio[id:1]", 4, 1, 20, 0.1);
attack = hslider("Attack[id:2][unit:ms]", 10, 0.1, 200, 0.1) / 1000;
release = hslider("Release[id:3][unit:ms]", 100, 10, 1000, 1) / 1000;
key = nentry("Key[id:4]", 0, 0, 1, 1);

compress(l, r, side_l, side_r) = l * gain, r * gain
with {
    level = select2(key, max(abs(l), abs(r)), max(abs(side_l), abs(side_r)));
    envelope = level : an.amp_follower_ar(attack, release);
    over = max(0, ba.linear2db(max(envelope, 0.000001)) - threshold);
    gain = ba.db2linear(0 - over * (1 - 1 / ratio));
};

process = compress;
