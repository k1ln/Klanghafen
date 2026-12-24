// Audio buses, surround layouts and note ports, from plugin.json.
#include <cstdio>

#include "plugin.h"

namespace hafen {
namespace {

// The speaker order of a surround bus, or nullptr if this channel count has none.
const uint8_t* speakers(int channels)
{
    static const uint8_t map[] = { CLAP_SURROUND_FL, CLAP_SURROUND_FR, CLAP_SURROUND_FC, CLAP_SURROUND_LFE,
        CLAP_SURROUND_BL, CLAP_SURROUND_BR, CLAP_SURROUND_SL, CLAP_SURROUND_SR, // 5.1 ends at 6, 7.1 at 8
        CLAP_SURROUND_TFL, CLAP_SURROUND_TFR, CLAP_SURROUND_TBL, CLAP_SURROUND_TBR }; // 7.1.4 at 12
    return channels == 6 || channels == 8 || channels == 12 ? map : nullptr;
}

const manifest::Bus* bus(bool isInput, uint32_t index)
{
    if (isInput)
        return index < manifest::inputs.size() ? &manifest::inputs[index] : nullptr;
    return index < manifest::outputs.size() ? &manifest::outputs[index] : nullptr;
}

uint32_t audioCount(const clap_plugin_t*, bool isInput)
{
    return static_cast<uint32_t>(isInput ? manifest::inputs.size() : manifest::outputs.size());
}

bool audioGet(const clap_plugin_t*, uint32_t index, bool isInput, clap_audio_port_info_t* info)
{
    const auto* b = bus(isInput, index);
    if (!b)
        return false;
    *info = {};
    info->id = index;
    std::snprintf(info->name, sizeof info->name, "%s", b->name);
    info->flags = index == 0 ? CLAP_AUDIO_PORT_IS_MAIN : 0;
    info->channel_count = static_cast<uint32_t>(b->channels);
    info->port_type = b->channels == 1 ? CLAP_PORT_MONO : b->channels == 2 ? CLAP_PORT_STEREO
                    : speakers(b->channels)                                ? CLAP_PORT_SURROUND
                                                                           : nullptr;
    // The main input and output may share buffers.
    const auto* other = bus(!isInput, 0);
    info->in_place_pair = index == 0 && other && other->channels == b->channels ? 0 : CLAP_INVALID_ID;
    return true;
}

uint32_t noteCount(const clap_plugin_t*, bool isInput) { return (isInput ? manifest::midiIn : manifest::midiOut) ? 1 : 0; }

bool noteGet(const clap_plugin_t* p, uint32_t index, bool isInput, clap_note_port_info_t* info)
{
    if (index >= noteCount(p, isInput))
        return false;
    *info = {};
    info->id = 0;
    info->supported_dialects = CLAP_NOTE_DIALECT_CLAP | CLAP_NOTE_DIALECT_MIDI;
    info->preferred_dialect = CLAP_NOTE_DIALECT_CLAP;
    std::snprintf(info->name, sizeof info->name, "%s", isInput ? "MIDI in" : "MIDI out");
    return true;
}

bool maskSupported(const clap_plugin_t*, uint64_t mask)
{
    for (const int channels : { 6, 8, 12 }) {
        uint64_t own = 0;
        for (int c = 0; c < channels; ++c)
            own |= uint64_t { 1 } << speakers(channels)[c];
        if (mask == own)
            return true;
    }
    return false;
}

uint32_t channelMap(const clap_plugin_t*, bool isInput, uint32_t index, uint8_t* map, uint32_t capacity)
{
    const auto* b = bus(isInput, index);
    const uint8_t* order = b ? speakers(b->channels) : nullptr;
    if (!order || capacity < static_cast<uint32_t>(b->channels))
        return 0;
    for (int c = 0; c < b->channels; ++c)
        map[c] = order[c];
    return static_cast<uint32_t>(b->channels);
}

} // namespace

Layout layout()
{
    Layout out;
    for (const auto& b : manifest::inputs)
        out.inputs.push_back(b.channels);
    for (const auto& b : manifest::outputs)
        out.outputs.push_back(b.channels);
    return out;
}

bool hasSurround()
{
    for (const auto& b : manifest::inputs)
        if (speakers(b.channels))
            return true;
    for (const auto& b : manifest::outputs)
        if (speakers(b.channels))
            return true;
    return false;
}

const clap_plugin_audio_ports_t audioPorts { audioCount, audioGet };
const clap_plugin_note_ports_t notePorts { noteCount, noteGet };
const clap_plugin_surround_t surround { maskSupported, channelMap };

} // namespace hafen
