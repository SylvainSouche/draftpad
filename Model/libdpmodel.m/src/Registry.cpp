#include <dp/Error.h>
#include <dp/Registry.h>

namespace dp {

Command::~Command() = default;

nlohmann::json Command::inputSchema() const
{
    return {{"type", "object"}};
}

bool Command::changesDrawing() const { return modifiesModel(); }

bool Command::modifiesModel() const { return true; }

Registry::Registry() = default;
Registry::~Registry() = default;

void Registry::addFeatureType(std::unique_ptr<FeatureType> type)
{
    std::string name = type->name();
    if (types_.count(name))
        throw Error("duplicate-type", "type already registered: " + name);
    types_.emplace(std::move(name), std::move(type));
}

void Registry::addCommand(std::unique_ptr<Command> command)
{
    std::string name = command->name();
    if (commands_.count(name))
        throw Error("duplicate-command",
                    "command already registered: " + name);
    commands_.emplace(std::move(name), std::move(command));
}

const FeatureType *Registry::featureType(std::string_view name) const
{
    auto it = types_.find(name);
    return it == types_.end() ? nullptr : it->second.get();
}

const Command *Registry::command(std::string_view name) const
{
    auto it = commands_.find(name);
    return it == commands_.end() ? nullptr : it->second.get();
}

std::vector<const FeatureType *> Registry::featureTypes() const
{
    std::vector<const FeatureType *> v;
    for (const auto &[name, t] : types_)
        v.push_back(t.get());
    return v;
}

std::vector<const Command *> Registry::commands() const
{
    std::vector<const Command *> v;
    for (const auto &[name, c] : commands_)
        v.push_back(c.get());
    return v;
}

} // namespace dp
