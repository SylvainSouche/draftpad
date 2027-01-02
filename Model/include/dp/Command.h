/// @file Command.h
/// An API command: every action of the application is one.
#pragma once

#include <dp/Export.h>

#include <nlohmann/json.hpp>

#include <functional>
#include <string>

namespace dp {

class Session;

/// What a command touches: whether it needs the lease, is recorded as an
/// operation, and what MCP clients are told of it.
enum class Access {
    Reads,   ///< Changes nothing.
    State,   ///< Changes the running application, not the drawing.
    Adds,    ///< An operation that only adds to the drawing.
    Edits,   ///< An operation that may change or delete what is there.
    History, ///< Changes the drawing, or its history, as no operation.
    Files,   ///< Writes a file, and changes no drawing.
};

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

    /// The JSON Schema of the parameters object (see Schema.h).
    virtual nlohmann::json inputSchema() const;

    /// What the command touches; Edits unless it says otherwise.
    virtual Access access() const;

    /// Whether it changes the drawing as one operation: it runs in a
    /// transaction, is solved, recorded for undo, and fully rolled back
    /// if it throws.
    bool modifiesModel() const
    {
        return access() == Access::Adds || access() == Access::Edits;
    }

    /// Whether it changes the drawing at all, so that it needs the lease.
    bool changesDrawing() const
    {
        return modifiesModel() || access() == Access::History;
    }

    /// Runs the command.
    /// @param session the session it acts on
    /// @param params  its parameters, an object
    /// @return its result, a JSON value; a picture is an object with an
    ///         "image", {"mimeType", "data" in base 64}, which an MCP
    ///         client gets as one
    /// @throws dp::Error on any failure
    virtual nlohmann::json run(Session &session,
                               const nlohmann::json &params) const = 0;
};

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
    /// @param access      what it touches
    /// @param function    what it does
    SimpleCommand(std::string name, std::string description,
                  nlohmann::json schema, Access access, Function function);

    std::string name() const override;
    std::string description() const override;
    nlohmann::json inputSchema() const override;
    Access access() const override;
    nlohmann::json run(Session &session,
                       const nlohmann::json &params) const override;

private:
    std::string name_;
    std::string description_;
    nlohmann::json schema_;
    Access access_;
    Function function_;
};

} // namespace dp
