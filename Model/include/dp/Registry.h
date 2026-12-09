/// @file Registry.h
/// What the plugins provide: feature types and commands.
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

    /// The feature type of a name, or null.
    const FeatureType *featureType(std::string_view name) const;

    /// The command of a name, or null.
    const Command *command(std::string_view name) const;

    /// Every feature type, by name.
    std::vector<const FeatureType *> featureTypes() const;

    /// Every command, by name.
    std::vector<const Command *> commands() const;

private:
    std::map<std::string, std::unique_ptr<FeatureType>, std::less<>>
        types_;
    std::map<std::string, std::unique_ptr<Command>, std::less<>>
        commands_;
};

/// Registers the core's own commands: document, edit, feature, vertex,
/// solver and type queries.
DP_API void registerCoreCommands(Registry &registry);

} // namespace dp
