#pragma once
#include "Common.h"
#include "Plugins/PluginScanner.h"

namespace PluginHelpers
{
    inline String categoryOf (const PluginDescription& d)    { return PluginScanner::categoryOf (d); }
}
