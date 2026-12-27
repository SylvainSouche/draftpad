/// @file Registry.h
/// What the plugins provide: feature types, commands and tools.
#pragma once

#include <dp/Command.h>
#include <dp/Export.h>
#include <dp/FeatureType.h>

#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace dp {

/// Holds the feature types and commands that the core and the plugins
/// register. Objects stay owned by the registry; the plugin libraries
/// that provide them are never unloaded.
class DP_API Registry {
public:
    Registry();
    ~Registry();
    Registry(const Registry &) = delete;
    Registry &operator=(const Registry &) = delete;

    /// Registers a feature type.
    /// @throws dp::Error "duplicate-type" when the name is taken
    void addFeatureType(std::unique_ptr<FeatureType> type);

    /// Registers a command.
    /// @throws dp::Error "duplicate-command" when the name is taken
    void addCommand(std::unique_ptr<Command> command);
    /// Registers a command made of a function (see SimpleCommand).
    void addCommand(std::string name, std::string description,
                    nlohmann::json schema, Access access,
                    SimpleCommand::Function function);

    /// The feature type of a name, or null.
    const FeatureType *featureType(std::string_view name) const;

    /// The command of a name, or null.
    const Command *command(std::string_view name) const;

    /// Every feature type, by name.
    std::vector<const FeatureType *> featureTypes() const;

    /// Every command, by name.
    std::vector<const Command *> commands() const;

    /// Registers a tool: how a GUI builds features of some types from
    /// clicks, as a toolbar button. A tool is
    /// {"name", "label", "group" ("constraint" or "annotation"),
    ///  "description", "forms": [{"inputs": [kind...], "type",
    ///  "props"}...], "leader": bool, "text": bool}, an input kind being
    /// "point", "line", "circle" (or arc), "curve" or "feature". The
    /// first form whose inputs match what was clicked is made; with
    /// leader, a last click places it (props.leader); with text, the
    /// user gives props.text and a click its props.position.
    /// @throws dp::Error "duplicate-tool" or "bad-tool"
    void addTool(nlohmann::json tool);

    /// Every tool, in the order registered.
    const std::vector<nlohmann::json> &tools() const { return tools_; }

private:
    std::vector<nlohmann::json> tools_;
    std::map<std::string, std::unique_ptr<FeatureType>, std::less<>>
        types_;
    std::map<std::string, std::unique_ptr<Command>, std::less<>>
        commands_;
};

/// Registers the core's own commands: document, edit, feature, vertex,
/// solver and type queries.
DP_API void registerCoreCommands(Registry &registry);

} // namespace dp
