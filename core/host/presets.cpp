#include "presets.h"

#include <cstdio>
#include <cstring>

#include "plugin.h"
#include "product.h"
#include "user_presets.h"

namespace hafen::presets {
namespace {

// User presets belong to a plugin, and an exported product is one of its own.
const char* ownId()
{
    const auto* own = product::identity();
    return own ? own->id.c_str() : manifest::id;
}

// Tells the host that all values may have changed, and that the project has to be saved.
void changed(Plugin& s)
{
    if (const auto* params = static_cast<const clap_host_params_t*>(s.host->get_extension(s.host, CLAP_EXT_PARAMS)))
        params->rescan(s.host, CLAP_PARAM_RESCAN_VALUES);
    if (const auto* state = static_cast<const clap_host_state_t*>(s.host->get_extension(s.host, CLAP_EXT_STATE)))
        state->mark_dirty(s.host);
}

// A factory preset's load key is its number, written so that keys sort in the order of
// plugin.json: VST3 and Audio Unit hosts remember presets by position.
std::string keyOf(std::size_t index)
{
    char key[8];
    std::snprintf(key, sizeof key, "%04zu", index);
    return key;
}

bool applyFactory(Params& params, std::size_t index)
{
    if (index >= manifest::presets.size())
        return false;
    for (std::size_t i = 0; i < Params::count; ++i)
        params.set(i, manifest::presets[index].values[i]);
    return true;
}

// Parameters the preset does not have get their default; ids the plugin lost are skipped.
bool applyUser(Params& params, const std::string& name)
{
    const auto values = userpresets::load(ownId(), name);
    if (!values)
        return false;
    for (std::size_t i = 0; i < Params::count; ++i)
        params.set(i, manifest::params[i].def);
    for (const auto& [id, value] : *values)
        if (const int i = Params::indexOf(id); i >= 0)
            params.set(static_cast<std::size_t>(i), value);
    return true;
}

// The CLAP host's side of a factory preset that is now in the parameters.
void announce(Plugin& s, std::size_t index)
{
    changed(s);
    if (const auto* host = static_cast<const clap_host_preset_load_t*>(s.host->get_extension(s.host, CLAP_EXT_PRESET_LOAD)))
        host->loaded(s.host, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, keyOf(index).c_str());
}

bool fromLocation(const clap_plugin_t* plugin, uint32_t kind, const char*, const char* key)
{
    if (kind != CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN || !key)
        return false;
    for (std::size_t i = 0; i < manifest::presets.size(); ++i)
        if (keyOf(i) == key && applyFactory(self(plugin).params, i)) {
            announce(self(plugin), i);
            return true;
        }
    return false;
}

// --- preset discovery: hosts list the factory presets without creating the plugin
struct Provider {
    clap_preset_discovery_provider_t clap;
    const clap_preset_discovery_indexer_t* indexer;
};

const clap_preset_discovery_provider_descriptor_t* descriptor()
{
    static const std::string id = std::string(ownId()) + ".presets";
    static const clap_preset_discovery_provider_descriptor_t d {
        CLAP_VERSION_INIT, id.c_str(), manifest::name, "Klanghafen" };
    return &d;
}

bool providerInit(const clap_preset_discovery_provider_t* p)
{
    const auto* indexer = static_cast<const Provider*>(p->provider_data)->indexer;
    const clap_preset_discovery_location_t location {
        CLAP_PRESET_DISCOVERY_IS_FACTORY_CONTENT, "Factory", CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr };
    return indexer->declare_location(indexer, &location);
}
void providerDestroy(const clap_preset_discovery_provider_t* p) { delete static_cast<Provider*>(p->provider_data); }

bool providerMetadata(const clap_preset_discovery_provider_t*, uint32_t kind, const char*,
                      const clap_preset_discovery_metadata_receiver_t* receiver)
{
    if (kind != CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN)
        return false;
    const clap_universal_plugin_id_t plugin { "clap", ownId() };
    for (std::size_t i = 0; i < manifest::presets.size(); ++i) {
        if (!receiver->begin_preset(receiver, manifest::presets[i].name, keyOf(i).c_str()))
            break;
        receiver->add_plugin_id(receiver, &plugin);
        receiver->set_flags(receiver, CLAP_PRESET_DISCOVERY_IS_FACTORY_CONTENT);
    }
    return true;
}
const void* providerExtension(const clap_preset_discovery_provider_t*, const char*) { return nullptr; }

uint32_t providerCount(const clap_preset_discovery_factory_t*) { return 1; }
const clap_preset_discovery_provider_descriptor_t* providerDescriptor(const clap_preset_discovery_factory_t*, uint32_t i)
{
    return i == 0 ? descriptor() : nullptr;
}
const clap_preset_discovery_provider_t* providerCreate(const clap_preset_discovery_factory_t*,
                                                       const clap_preset_discovery_indexer_t* indexer, const char* id)
{
    if (std::strcmp(id, descriptor()->id) != 0)
        return nullptr;
    auto* p = new Provider { {}, indexer };
    p->clap = { descriptor(), p, providerInit, providerDestroy, providerMetadata, providerExtension };
    return &p->clap;
}
const clap_preset_discovery_factory_t discovery { providerCount, providerDescriptor, providerCreate };

// Names are valid ones (user_presets.h), so they need no escaping.
std::string list(const std::vector<std::string>& names)
{
    std::string json = "[";
    for (const auto& name : names)
        json += (json.size() > 1 ? ",\"" : "\"") + name + "\"";
    return json + "]";
}

} // namespace

bool any() { return !manifest::presets.empty(); }

const void* factory(const char* id)
{
    const bool wanted = !std::strcmp(id, CLAP_PRESET_DISCOVERY_FACTORY_ID)
        || !std::strcmp(id, CLAP_PRESET_DISCOVERY_FACTORY_ID_COMPAT);
    return wanted && any() ? &discovery : nullptr;
}

const clap_plugin_preset_load_t loadExtension { fromLocation };

Answer page(Params& params, const std::string& op, bool user, const std::string& name)
{
    Answer out;
    bool ok = true;
    if (op == "preset-load") {
        if (user)
            out.loaded = applyUser(params, name);
        else
            for (std::size_t i = 0; i < manifest::presets.size(); ++i)
                if (name == manifest::presets[i].name && applyFactory(params, i)) {
                    out.loaded = true;
                    out.factory = static_cast<int>(i);
                }
        ok = out.loaded;
    } else if (op == "preset-save") {
        userpresets::Values values;
        for (std::size_t i = 0; i < Params::count; ++i)
            values.emplace_back(manifest::params[i].id, params.get(i));
        ok = userpresets::save(ownId(), name, values);
    } else if (op == "preset-delete") {
        ok = userpresets::remove(ownId(), name);
    }

    std::vector<std::string> factoryNames;
    for (std::size_t i = 0; i < manifest::presets.size(); ++i)
        factoryNames.emplace_back(manifest::presets[i].name);
    out.json = "{\"factory\":" + list(factoryNames) + ",\"user\":" + list(userpresets::list(ownId()))
        + ",\"canSave\":" + (userpresets::available() ? "true" : "false") + ",\"ok\":" + (ok ? "true" : "false") + "}";
    return out;
}

std::string fromPage(const clap_plugin_t* plugin, const std::string& op, bool user, const std::string& name)
{
    Plugin& s = self(plugin);
    if (manifest::pool) // the parameters belong to the loaded code: the app saves its own sounds
        return R"({"factory":[],"user":[],"canSave":false,"ok":false})";
    const Answer answer = page(s.params, op, user, name);
    if (answer.factory >= 0)
        announce(s, static_cast<std::size_t>(answer.factory));
    else if (answer.loaded)
        changed(s);
    return answer.json;
}

} // namespace hafen::presets
