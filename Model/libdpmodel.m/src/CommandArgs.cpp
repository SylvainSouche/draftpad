#include <dp/CommandArgs.h>
#include <dp/Command.h>
#include <dp/Document.h>
#include <dp/Error.h>

namespace dp {

SimpleCommand::SimpleCommand(std::string name, std::string description,
                             nlohmann::json schema, bool modifies,
                             Function function)
    : name_(std::move(name)), description_(std::move(description)),
      schema_(std::move(schema)), modifies_(modifies),
      function_(std::move(function))
{
}

std::string SimpleCommand::name() const { return name_; }

std::string SimpleCommand::description() const { return description_; }

nlohmann::json SimpleCommand::inputSchema() const { return schema_; }

bool SimpleCommand::modifiesModel() const { return modifies_; }

nlohmann::json SimpleCommand::run(Session &session,
                                  const nlohmann::json &params) const
{
    return function_(session, params);
}

Id featureArg(const Document &doc, const nlohmann::json &arg)
{
    if (!arg.is_string())
        throw Error("bad-params", "a feature is given by id or name, "
                                  "not " + arg.dump());
    std::string s = arg.get<std::string>();
    if (const Feature *f = doc.findByName(s))
        return f->id;
    if (!s.empty() && s.find_first_not_of("0123456789") ==
                          std::string::npos) {
        Id id = idFromString(s);
        doc.get(id);
        return id;
    }
    throw Error("unknown-feature", "no feature '" + s + "'");
}

// @impl 0f87-6b19-659a-0017
Ref refArg(const Document &doc, const nlohmann::json &arg)
{
    if (arg.is_string()) {
        std::string s = arg.get<std::string>();
        auto open = s.find('(');
        if (open != std::string::npos && s.back() == ')') {
            std::string vertex = s.substr(0, open);
            std::string target = s.substr(open + 1,
                                          s.size() - open - 2);
            return Ref{featureArg(doc, target), vertex};
        }
        return Ref{featureArg(doc, arg), {}};
    }
    if (arg.is_object()) {
        if (arg.contains("frame"))
            return refFromJson(arg);
        if (arg.contains("feature"))
            return Ref{featureArg(doc, arg.at("feature")),
                       arg.value("vertex", std::string())};
    }
    throw Error("bad-ref", "not a reference: " + arg.dump());
}

double valueArg(const nlohmann::json &arg, ValueKind kind,
                const std::string &drawingUnit)
{
    if (arg.is_number())
        return arg.get<double>();
    if (arg.is_string())
        return parseValue(arg.get<std::string>(), kind, drawingUnit);
    throw Error("bad-value", "not a value: " + arg.dump());
}

const nlohmann::json &required(const nlohmann::json &params,
                               const char *key)
{
    if (!params.contains(key))
        throw Error("bad-params",
                    std::string("missing parameter '") + key + "'");
    return params.at(key);
}

} // namespace dp
