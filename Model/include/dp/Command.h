/// @file Command.h
/// An API command: every action of the application is one.
#pragma once

#include <dp/Export.h>

#include <nlohmann/json.hpp>

#include <functional>
#include <string>

namespace dp {

class Session;

/// One command of the API. The GUI holds no logic: each user action is
/// one command, and scripts and MCP clients call the same commands.
/// Plugins register commands of their own.
class DP_API Command {
public:
    virtual ~Command();

    /// Unique dotted name, such as "feature.create".
    virtual std::string name() const = 0;

    /// One-line description, for help and MCP tool listings.
    virtual std::string description() const = 0;

    /// The JSON Schema of the parameters object.
    virtual nlohmann::json inputSchema() const;

    /// True when the command changes the drawing. Such a command runs in
    /// a transaction: it is solved, recorded for undo, and fully rolled
    /// back if it throws.
    virtual bool modifiesModel() const;

    /// Whether the command changes the drawing, so that it needs the
    /// lease: every command that modifies the model, and those that
    /// manage the history themselves (undo, redo, open, new, close).
    virtual bool changesDrawing() const;

    /// Runs the command.
    /// @param session the session it acts on
    /// @param params  its parameters, an object
    /// @return its result, a JSON value
    /// @throws dp::Error on any failure
    virtual nlohmann::json run(Session &session,
                               const nlohmann::json &params) const = 0;
};

} // namespace dp

namespace dp {

/// A command made of a function, for commands that need no class of
/// their own.
class DP_API SimpleCommand : public Command {
public:
    /// The function that runs the command.
    using Function = std::function<nlohmann::json(
        Session &, const nlohmann::json &)>;

    /// Builds a command.
    /// @param name        its dotted name
    /// @param description its one-line description
    /// @param schema      the JSON Schema of its parameters
    /// @param modifies    whether it changes the drawing
    /// @param function    what it does
    SimpleCommand(std::string name, std::string description,
                  nlohmann::json schema, bool modifies, Function function);

    std::string name() const override;
    std::string description() const override;
    nlohmann::json inputSchema() const override;
    bool modifiesModel() const override;
    bool changesDrawing() const override;
    /// Marks a command that changes the drawing without being recorded
    /// as one operation, such as undo.
    SimpleCommand &setChangesDrawing(bool changes);
    nlohmann::json run(Session &session,
                       const nlohmann::json &params) const override;

private:
    std::string name_;
    std::string description_;
    nlohmann::json schema_;
    bool modifies_;
    bool changes_;
    Function function_;
};

} // namespace dp
