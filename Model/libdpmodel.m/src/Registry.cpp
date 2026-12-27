// Commands, and the registry of what the core and the plugins provide.
#include <dp/Error.h>
#include <dp/Registry.h>

#include <set>

namespace dp {

Command::~Command() = default;

nlohmann::json Command::inputSchema() const
{
    return {{"type", "object"}};
}

Access Command::access() const { return Access::Edits; }

SimpleCommand::SimpleCommand(std::string name, std::string description,
                             nlohmann::json schema, Access access,
                             Function function)
    : name_(std::move(name)), description_(std::move(description)),
      schema_(std::move(schema)), access_(access),
      function_(std::move(function))
{
}

std::string SimpleCommand::name() const { return name_; }

std::string SimpleCommand::description() const { return description_; }

nlohmann::json SimpleCommand::inputSchema() const { return schema_; }

Access SimpleCommand::access() const { return access_; }

nlohmann::json SimpleCommand::run(Session &session,
                                  const nlohmann::json &params) const
{
    return function_(session, params);
}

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

void Registry::addCommand(std::string name, std::string description,
                          nlohmann::json schema, Access access,
                          SimpleCommand::Function function)
{
    addCommand(std::make_unique<SimpleCommand>(
        std::move(name), std::move(description), std::move(schema), access,
        std::move(function)));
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

// @impl 0f87-6b19-b5f8-5f0e
void Registry::addTool(nlohmann::json tool)
{
    if (!tool.is_object() || !tool.contains("name") ||
        !tool["name"].is_string() || !tool.contains("forms") ||
        !tool["forms"].is_array() || tool["forms"].empty())
        throw Error("bad-tool", "a tool has a name and forms");
    static const std::set<std::string> kinds = {"point", "line", "circle",
                                                "curve", "feature"};
    for (const auto &form : tool["forms"]) {
        if (!form.contains("type") || !featureType(form.value("type", "")))
            throw Error("bad-tool", "a form makes a known type: " +
                                        form.dump());
        for (const auto &k : form.value("inputs", nlohmann::json::array()))
            if (!k.is_string() || !kinds.count(k.get<std::string>()))
                throw Error("bad-tool", "unknown input kind " + k.dump());
    }
    for (const auto &t : tools_)
        if (t["name"] == tool["name"])
            throw Error("duplicate-tool",
                        "tool " + tool["name"].get<std::string>() +
                            " already registered");
    tools_.push_back(std::move(tool));
}

} // namespace dp
