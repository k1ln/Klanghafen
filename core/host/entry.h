// What the plugin library offers to entry.cpp, which every format compiles in.
#pragma once

bool hafenEntryInit(const char* pluginPath);
void hafenEntryDeinit();
const void* hafenEntryFactory(const char* factoryId);
