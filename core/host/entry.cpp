// The one symbol a CLAP exports. clap-wrapper builds VST3, AU and the standalone around it.
#include <clap/clap.h>

#include "entry.h"

extern "C" CLAP_EXPORT const clap_plugin_entry_t clap_entry {
    CLAP_VERSION_INIT, hafenEntryInit, hafenEntryDeinit, hafenEntryFactory };
