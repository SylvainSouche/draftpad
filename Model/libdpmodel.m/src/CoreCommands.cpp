// The core's own commands, registered by topic.
#include "CoreCommands.h"

#include <dp/Registry.h>

namespace dp {

void registerCoreCommands(Registry &registry)
{
    addScriptCommands(registry);
    addInputCommands(registry);
    addLeaseCommands(registry);
    addDocumentCommands(registry);
    addFeatureCommands(registry);
    addAttributeCommands(registry);
    addSymbolCommands(registry);
    addQueryCommands(registry);
    addTabCommands(registry);
}

} // namespace dp
