#include "menu.h"

#include <cstdio>

#include <clap/ext/context-menu.h>

namespace hafen {
namespace {

// The host's menu of a parameter, item by item, as the page shows it.
struct Menu {
    std::string items;
    void add(const std::string& item) { items += (items.empty() ? "" : ",") + item; }
};

std::string quoted(const char* text)
{
    std::string out = "\"";
    for (const char* c = text ? text : ""; *c; ++c) {
        if (*c == '"' || *c == '\\')
            out += '\\';
        if (static_cast<unsigned char>(*c) >= 0x20)
            out += *c;
    }
    return out + '"';
}

bool addItem(const clap_context_menu_builder_t* builder, clap_context_menu_item_kind_t kind, const void* data)
{
    Menu& menu = *static_cast<Menu*>(builder->ctx);
    const auto entry = [&](const char* label, clap_id action, bool enabled, bool checked) {
        menu.add("{\"label\":" + quoted(label) + ",\"action\":" + std::to_string(action)
            + ",\"enabled\":" + (enabled ? "true" : "false") + ",\"checked\":" + (checked ? "true" : "false") + "}");
    };
    switch (kind) {
    case CLAP_CONTEXT_MENU_ITEM_ENTRY: {
        const auto& item = *static_cast<const clap_context_menu_entry_t*>(data);
        entry(item.label, item.action_id, item.is_enabled, false);
        break;
    }
    case CLAP_CONTEXT_MENU_ITEM_CHECK_ENTRY: {
        const auto& item = *static_cast<const clap_context_menu_check_entry_t*>(data);
        entry(item.label, item.action_id, item.is_enabled, item.is_checked);
        break;
    }
    case CLAP_CONTEXT_MENU_ITEM_SEPARATOR: menu.add("{\"separator\":true}"); break;
    case CLAP_CONTEXT_MENU_ITEM_BEGIN_SUBMENU:
        menu.add("{\"group\":" + quoted(static_cast<const clap_context_menu_submenu_t*>(data)->label) + "}");
        break;
    case CLAP_CONTEXT_MENU_ITEM_END_SUBMENU: menu.add("{\"end\":true}"); break;
    case CLAP_CONTEXT_MENU_ITEM_TITLE:
        menu.add("{\"label\":" + quoted(static_cast<const clap_context_menu_item_title_t*>(data)->title)
            + ",\"enabled\":false}");
        break;
    default: return false;
    }
    return true;
}

bool supportsItem(const clap_context_menu_builder_t*, clap_context_menu_item_kind_t) { return true; }

const clap_host_context_menu_t* hostMenus(const clap_host_t* host)
{
    const void* menus = host->get_extension(host, CLAP_EXT_CONTEXT_MENU);
    if (!menus)
        menus = host->get_extension(host, CLAP_EXT_CONTEXT_MENU_COMPAT);
    return static_cast<const clap_host_context_menu_t*>(menus);
}

} // namespace

// The DAW's own menu for a parameter. The DAW shows it where it can; else the page does, from the
// items. `at` is "x y" in the window.
std::string openHostMenu(const clap_host_t* host, clap_id param, const std::string& at)
{
    const auto* menus = hostMenus(host);
    const clap_context_menu_target_t target { CLAP_CONTEXT_MENU_TARGET_KIND_PARAM, param };
    if (!menus)
        return "{\"items\":[]}";
    int x = 0, y = 0;
    std::sscanf(at.c_str(), "%d %d", &x, &y);
    if (menus->can_popup && menus->can_popup(host) && menus->popup && menus->popup(host, &target, 0, x, y))
        return "{\"shown\":true}";
    Menu menu;
    const clap_context_menu_builder_t builder { &menu, addItem, supportsItem };
    if (menus->populate)
        menus->populate(host, &target, &builder);
    return "{\"items\":[" + menu.items + "]}";
}

std::string pickHostMenu(const clap_host_t* host, clap_id param, clap_id action)
{
    const auto* menus = hostMenus(host);
    const clap_context_menu_target_t target { CLAP_CONTEXT_MENU_TARGET_KIND_PARAM, param };
    const bool done = menus && menus->perform && menus->perform(host, &target, action);
    return done ? "{\"ok\":true}" : "{\"ok\":false}";
}

} // namespace hafen
