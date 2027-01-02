// The commands of the drawing as a whole: its file, unit and history.
#include "CoreCommands.h"

#include <dp/CommandArgs.h>
#include <dp/Document.h>
#include <dp/Error.h>
#include <dp/Registry.h>
#include <dp/Schema.h>
#include <dp/Serializer.h>
#include <dp/Session.h>

namespace dp {

namespace arg = schema;

namespace {

/// document.new
json newDocument(Session &s, const json &p)
{
    s.resetDrawing();
    s.setFile(nullptr);
    s.document().clear();
    s.document().setUnit(p.value("unit", kDefaultUnit));
    s.solve();
    return json{{"unit", s.document().unit()}};
}

/// The drawing's file, if it is the one at a path and can be written.
DrawingFile *ownFile(Session &s, const std::string &path)
{
    DrawingFile *f = s.file();
    return f && !f->readOnly() && f->isAt(path) ? f : nullptr;
}

// @impl 0f87-6b38-c1c7-34c0
/// document.open
json openDocument(Session &s, const json &p)
{
    const std::string path = required(p, "path");
    const bool readOnly = p.value("readOnly", false);
    // The drawing's own file, which is locked already: read beside it.
    DrawingFile *own = ownFile(s, path);
    if (readOnly)
        own = nullptr;
    auto file = DrawingFile::open(path, readOnly || own);
    // The drawing there is stays until the other is known to be good.
    Document opened(s.registry());
    documentFromJson(opened, file->read());
    s.resetDrawing();
    s.document() = std::move(opened);
    if (own)
        own->readAs(*file);
    else
        s.setFile(std::move(file));
    s.solve();
    return json{{"path", s.file()->path()},
                {"readOnly", s.file()->readOnly()},
                {"features", s.document().features().size()}};
}

// @impl 0f87-6b38-eb2d-28b3
/// document.save
json saveDocument(Session &s, const json &p)
{
    const bool force = p.value("force", false);
    if (p.contains("path")) {
        const std::string path = p.at("path");
        const json content = documentToJson(s.mainDocument());
        if (DrawingFile *own = ownFile(s, path)) {
            own->write(content, force);
            return json{{"path", own->path()}};
        }
        auto file = DrawingFile::create(path, force);
        file->write(content, true);
        s.setFile(std::move(file));
    } else {
        if (!s.file())
            throw Error("no-file",
                        "the drawing has no file: give a path");
        s.file()->write(documentToJson(s.mainDocument()), force);
    }
    return json{{"path", s.file()->path()}};
}

/// document.close
json closeDocument(Session &s, const json &)
{
    s.resetDrawing();
    s.setFile(nullptr);
    s.document().clear();
    s.solve();
    return json::object();
}

/// document.info
json describeDocument(Session &s, const json &)
{
    json j = {{"unit", s.document().unit()},
              {"features", s.document().features().size()},
              {"canUndo", s.canUndo()},
              {"canRedo", s.canRedo()},
              {"version", s.version()},
              {"solve", solveReportToJson(s.lastSolve())}};
    if (s.file()) {
        j["path"] = s.file()->path();
        j["readOnly"] = s.file()->readOnly();
    }
    return j;
}

// @impl 0f87-6b19-659a-5e4b
/// document.setUnit
json setUnit(Session &s, const json &p)
{
    s.document().setUnit(required(p, "unit"));
    return json{{"unit", s.document().unit()}};
}

/// edit.undo
json undo(Session &s, const json &)
{
    std::string label = s.undo();
    s.solve();
    return json{{"undone", label}};
}

/// edit.redo
json redo(Session &s, const json &)
{
    std::string label = s.redo();
    s.solve();
    return json{{"redone", label}};
}

} // namespace

void addDocumentCommands(Registry &r)
{
    r.addCommand(
        "document.new", "Starts a new, empty drawing",
        arg::object({{"unit", arg::text(
                         "Its length unit: mm (the default), cm, m, in, "
                         "ft...")}}),
        Access::History, newDocument);
    r.addCommand(
        "document.open",
        "Opens a drawing file; a file in use can be opened read-only",
        arg::object({{"path", arg::text("The file to open")},
                     {"readOnly", arg::flag(
                         "Whether to open it only to read it")}}, {"path"}),
        Access::History, openDocument);
    r.addCommand(
        "document.save",
        "Saves the drawing; with a path, saves it as that file, which is "
        "then its own",
        arg::object({{"path", arg::text(
                         "The file to save it as; its own by default")},
                     {"force", arg::flag(
                         "Whether to replace another file, or its own when "
                         "that changed since it was read")}}),
        Access::Files, saveDocument);
    r.addCommand(
        "document.close", "Closes the drawing",
        arg::object(), Access::History, closeDocument);
    r.addCommand(
        "document.info", "Describes the drawing",
        arg::object(), Access::Reads, describeDocument);
    r.addCommand(
        "document.setUnit",
        "Sets the drawing's length unit; values are not converted",
        arg::object({{"unit", arg::text(
                         "A length unit: mm, cm, m, in, ft...")}}, {"unit"}),
        Access::Edits, setUnit);
    r.addCommand(
        "edit.undo", "Undoes the last operation",
        arg::object(), Access::History, undo);
    r.addCommand(
        "edit.redo", "Redoes the last undone operation",
        arg::object(), Access::History, redo);
}

} // namespace dp
