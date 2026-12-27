/// @file CoreCommands.h
/// The core's own commands, by topic, a file each. Feature types, and the
/// commands specific to them, come from plugins; these act on any
/// feature.
#pragma once

#include <nlohmann/json.hpp>

namespace dp {

class Registry;

using json = nlohmann::json;

void addDocumentCommands(Registry &r);  ///< document.*, edit.undo, redo
void addFeatureCommands(Registry &r);   ///< feature.*
void addAttributeCommands(Registry &r); ///< attribute.*, feature.style
void addSymbolCommands(Registry &r);    ///< symbol.*, library.*
void addQueryCommands(Registry &r);     ///< vertex, solver, types, tools
void addInputCommands(Registry &r);     ///< input.*
void addLeaseCommands(Registry &r);     ///< lease.*
void addScriptCommands(Registry &r);    ///< script.*, macro.*
void addTabCommands(Registry &r);       ///< tab.*, layer.*

} // namespace dp
