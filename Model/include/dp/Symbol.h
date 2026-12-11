/// @file Symbol.h
/// Symbols: small SVG drawings a point can be drawn as, or carry as a
/// marker annotation, and the libraries they come from.
#pragma once

#include <dp/Export.h>

#include <map>
#include <string>
#include <utility>
#include <vector>

namespace dp {

// @impl 0f87-6b1c-3f2d-be22
/// One outline of a symbol, in the symbol's own units, y down as in SVG.
struct DP_API SymbolPath {
    /// A step of the outline: a move, a line or a cubic curve to its
    /// last point, or a close.
    struct Step {
        enum class Op { Move, Line, Cubic, Close };
        Op op = Op::Move;
        double x[3] = {0, 0, 0}; ///< A cubic's two controls, then its end.
        double y[3] = {0, 0, 0};
    };
    std::vector<Step> steps;
    bool stroke = false; ///< Drawn along, width wide.
    bool fill = false;   ///< Filled.
    bool evenOdd = false; ///< Filled by the even-odd rule.
    double width = 1;    ///< The stroke's width.
};

/// A symbol, read from SVG. It is drawn in one color, the feature's;
/// the center of its view box is the point it is placed at.
struct DP_API Symbol {
    std::string title;  ///< Its <title>, or empty.
    double x = 0, y = 0, width = 0, height = 0; ///< Its view box.
    std::vector<SymbolPath> paths;
};

/// Reads a symbol from SVG. Understood: svg, g, path, line, polyline,
/// polygon, rect, circle, ellipse; transform, fill, stroke, stroke-width,
/// fill-rule, also in a style attribute; title, desc, metadata and
/// editors' own elements are ignored. Anything else that would change
/// the drawing (text, images, gradients, CSS, use) is refused, with the
/// reason.
/// @throws dp::Error "bad-svg"
DP_API Symbol parseSymbol(const std::string &svg);

/// A symbol of a library, as symbol.list gives it.
struct DP_API SymbolEntry {
    std::string key;      ///< library/category/name
    std::string library;  ///< The library's name.
    std::string category; ///< A subfolder of the library.
    std::string name;     ///< The file's name, without .svg.
    std::string title;    ///< Its title, or its name.
    std::string svg;      ///< Its source.
};

/// A library of symbols: the default one, or a folder of SVG files
/// whose subfolders are its categories.
struct DP_API SymbolLibrary {
    std::string name;
    std::string path; ///< Empty for the default library.
    std::vector<SymbolEntry> symbols; ///< By category, then name.
    /// The files that could not be read, with why.
    std::vector<std::pair<std::string, std::string>> refused;
};

/// The name of the library that comes with draftpad.
inline constexpr const char *kDefaultLibrary = "draftpad";

/// The library that comes with draftpad: common 2D CAD symbols for
/// electricity, plumbing and drainage, HVAC, and general drawing.
DP_API const SymbolLibrary &defaultLibrary();

/// Reads a folder as a library, named after it unless a name is given.
/// @throws dp::Error "bad-library" when it is not a readable folder
DP_API SymbolLibrary readLibrary(const std::string &path,
                                 std::string name = std::string());

/// The libraries a session draws its symbols from: the default one
/// first, then those added.
class DP_API SymbolLibraries {
public:
    SymbolLibraries();

    const std::vector<SymbolLibrary> &all() const { return libraries_; }

    /// Adds a library (readLibrary); returns it.
    /// @throws dp::Error "bad-library" or "name-taken"
    const SymbolLibrary &add(const std::string &path,
                             const std::string &name = std::string());

    /// Removes an added library.
    /// @throws dp::Error "unknown-library"; the default one cannot go
    void remove(const std::string &name);

    /// The symbol of a key, or null.
    const SymbolEntry *find(const std::string &key) const;

private:
    std::vector<SymbolLibrary> libraries_;
};

/// The (key, svg) pairs of the default library, as generated from
/// Model/symbols by scripts/default_symbols.py.
const std::vector<std::pair<const char *, const char *>> &
defaultSymbolSources();

} // namespace dp
