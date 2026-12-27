// The commands on symbols and their libraries.
#include "CoreCommands.h"

#include <dp/CommandArgs.h>
#include <dp/Document.h>
#include <dp/Error.h>
#include <dp/Registry.h>
#include <dp/Schema.h>
#include <dp/Session.h>
#include <dp/Symbol.h>

#include <set>

namespace dp {

namespace arg = schema;

namespace {

// @impl 0f87-6b1c-3f2d-be22
json libraryJson(const SymbolLibrary &l)
{
    json refused = json::array();
    for (const auto &[file, why] : l.refused)
        refused.push_back({{"file", file}, {"reason", why}});
    std::set<std::string> categories;
    for (const SymbolEntry &e : l.symbols)
        categories.insert(e.category);
    json j = {{"name", l.name},
              {"symbols", l.symbols.size()},
              {"categories", categories},
              {"refused", refused}};
    if (!l.path.empty())
        j["path"] = l.path;
    return j;
}

/// symbol.list
json listSymbols(Session &s, const json &p)
{
    json list = json::array();
    for (const SymbolLibrary &l : s.symbolLibraries().all())
        for (const SymbolEntry &e : l.symbols) {
            if (p.contains("library") && p["library"] != e.library)
                continue;
            if (p.contains("category") &&
                p["category"] != e.category)
                continue;
            list.push_back({{"key", e.key},
                            {"library", e.library},
                            {"category", e.category},
                            {"name", e.name},
                            {"title", e.title}});
        }
    return list;
}

/// symbol.get
json getSymbol(Session &s, const json &p)
{
    const std::string key = required(p, "key");
    const std::string &svg = s.symbolSource(key);
    const SymbolEntry *e = s.symbolLibraries().find(key);
    return json{{"key", key},
                {"title", e ? e->title : parseSymbol(svg).title},
                {"svg", svg},
                {"inDrawing",
                 s.document().symbols().count(key) > 0}};
}

/// library.list
json listLibraries(Session &s, const json &)
{
    json list = json::array();
    for (const SymbolLibrary &l : s.symbolLibraries().all())
        list.push_back(libraryJson(l));
    return list;
}

/// library.add
json addLibrary(Session &s, const json &p)
{
    return libraryJson(s.symbolLibraries().add(
        required(p, "path"), p.value("name", std::string())));
}

/// library.remove
json removeLibrary(Session &s, const json &p)
{
    s.symbolLibraries().remove(required(p, "name"));
    return json{{"removed", p["name"]}};
}

} // namespace

void addSymbolCommands(Registry &r)
{
    r.addCommand(
        "symbol.list",
        "Lists the symbols of the libraries, the default one first: key "
        "(library/category/name), library, category, name, title",
        arg::object({{"library", arg::text("Only those of this library")},
                     {"category", arg::text("Only those of this category")}}),
        Access::Reads, listSymbols);
    r.addCommand(
        "symbol.get",
        "The SVG of a symbol: the drawing's own copy, else a library's",
        arg::object({{"key", arg::text("The symbol: library/category/name")}},
                    {"key"}),
        Access::Reads, getSymbol);
    r.addCommand(
        "library.list", "Lists the symbol libraries, the default one first",
        arg::object(), Access::Reads, listLibraries);
    r.addCommand(
        "library.add",
        "Adds a folder of SVG files as a symbol library, its subfolders the "
        "categories; named after the folder unless a name is given. The files "
        "that cannot be read are listed with why",
        arg::object({{"path", arg::text("The folder")},
                     {"name", arg::text("The name to give it")}}, {"path"}),
        Access::State, addLibrary);
    r.addCommand(
        "library.remove",
        "Removes an added symbol library; drawings keep their copies of its "
        "symbols",
        arg::object({{"name", arg::text("The library")}}, {"name"}),
        Access::State, removeLibrary);
}

} // namespace dp
