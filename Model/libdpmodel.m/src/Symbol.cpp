// SVG symbols: a reader of the SVG subset that symbols need, and the
// libraries they come from.
#include <dp/Error.h>
#include <dp/Symbol.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <locale>
#include <memory>
#include <numbers>
#include <optional>
#include <set>
#include <sstream>
#include <string_view>

namespace dp {

namespace {

Error bad(const std::string &why) { return Error("bad-svg", why); }

// --- numbers ----------------------------------------------------------

bool isSpace(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

/// Reads the number at s, in the C locale whatever the process's is;
/// moves s past it. Returns nothing, s unmoved, when there is none.
std::optional<double> scanNumber(std::string_view &s)
{
    std::size_t i = 0;
    while (i < s.size() && (isSpace(s[i]) || s[i] == ','))
        ++i;
    const std::size_t from = i;
    auto digits = [&] {
        std::size_t n = 0;
        while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i])))
            ++i, ++n;
        return n;
    };
    if (i < s.size() && (s[i] == '+' || s[i] == '-'))
        ++i;
    std::size_t n = digits();
    if (i < s.size() && s[i] == '.') {
        ++i;
        n += digits();
    }
    if (n == 0)
        return std::nullopt;
    if (i < s.size() && (s[i] == 'e' || s[i] == 'E')) {
        std::size_t j = i + 1;
        if (j < s.size() && (s[j] == '+' || s[j] == '-'))
            ++j;
        if (j < s.size() && std::isdigit(static_cast<unsigned char>(s[j]))) {
            i = j;
            digits();
        }
    }
    std::istringstream in{std::string(s.substr(from, i - from))};
    in.imbue(std::locale::classic());
    double v = 0;
    in >> v;
    if (in.fail() || !std::isfinite(v))
        return std::nullopt;
    s.remove_prefix(i);
    return v;
}

double number(std::string_view &s, const char *what)
{
    if (auto v = scanNumber(s))
        return *v;
    throw bad(std::string("a number is missing in ") + what);
}

/// A length attribute: a number, maybe followed by px.
std::optional<double> length(const std::string &text)
{
    std::string_view s = text;
    auto v = scanNumber(s);
    while (!s.empty() && isSpace(s.front()))
        s.remove_prefix(1);
    if (!v || !(s.empty() || s == "px"))
        return std::nullopt;
    return v;
}

// --- a minimal XML reader -----------------------------------------------

struct Element {
    std::string name;
    std::map<std::string, std::string> attributes;
    std::vector<std::unique_ptr<Element>> children;
    std::string text;
};

std::string decode(std::string_view s)
{
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '&') {
            out += s[i];
            continue;
        }
        std::size_t end = s.find(';', i);
        if (end == std::string_view::npos)
            throw bad("an unfinished entity");
        std::string_view e = s.substr(i + 1, end - i - 1);
        if (e == "amp")
            out += '&';
        else if (e == "lt")
            out += '<';
        else if (e == "gt")
            out += '>';
        else if (e == "quot")
            out += '"';
        else if (e == "apos")
            out += '\'';
        else if (!e.empty() && e[0] == '#')
            out += '?'; // a character: not used by drawing attributes
        else
            throw bad("an unknown entity &" + std::string(e) + ";");
        i = end;
    }
    return out;
}

class XmlReader {
public:
    explicit XmlReader(std::string_view text) : s_(text) {}

    std::unique_ptr<Element> document()
    {
        std::unique_ptr<Element> root;
        while (true) {
            skipMisc();
            if (at_ >= s_.size())
                break;
            if (s_[at_] != '<')
                throw bad("text outside the svg element");
            if (root)
                throw bad("more than one root element");
            root = element();
        }
        if (!root)
            throw bad("no svg element");
        return root;
    }

private:
    static constexpr int kMaxDepth = 100;

    std::string_view s_;
    std::size_t at_ = 0;
    int depth_ = 0; ///< Of elements inside one another.

    bool startsWith(std::string_view p) const
    {
        return s_.substr(at_, p.size()) == p;
    }

    void skipTo(std::string_view end, const char *what)
    {
        std::size_t e = s_.find(end, at_);
        if (e == std::string_view::npos)
            throw bad(std::string("an unfinished ") + what);
        at_ = e + end.size();
    }

    /// Spaces, comments, the XML declaration, a doctype.
    void skipMisc()
    {
        while (at_ < s_.size()) {
            if (isSpace(s_[at_]))
                ++at_;
            else if (startsWith("<!--"))
                skipTo("-->", "comment");
            else if (startsWith("<?"))
                skipTo("?>", "declaration");
            else if (startsWith("<!DOCTYPE"))
                skipDoctype();
            else
                break;
        }
    }

    void skipDoctype()
    {
        int depth = 0;
        for (; at_ < s_.size(); ++at_) {
            if (s_[at_] == '[')
                ++depth;
            else if (s_[at_] == ']')
                --depth;
            else if (s_[at_] == '>' && depth == 0) {
                ++at_;
                return;
            }
        }
        throw bad("an unfinished doctype");
    }

    std::string name()
    {
        std::size_t from = at_;
        while (at_ < s_.size() &&
               (std::isalnum(static_cast<unsigned char>(s_[at_])) ||
                s_[at_] == ':' || s_[at_] == '-' || s_[at_] == '_' ||
                s_[at_] == '.'))
            ++at_;
        if (at_ == from)
            throw bad("a name is expected");
        return std::string(s_.substr(from, at_ - from));
    }

    void spaces()
    {
        while (at_ < s_.size() && isSpace(s_[at_]))
            ++at_;
    }

    // @impl 0f87-6b38-eb2a-760c
    std::unique_ptr<Element> element()
    {
        if (++depth_ > kMaxDepth)
            throw bad("elements nested too deep");
        auto e = elementHere();
        --depth_;
        return e;
    }

    std::unique_ptr<Element> elementHere()
    {
        auto e = std::make_unique<Element>();
        ++at_; // <
        e->name = name();
        while (true) {
            spaces();
            if (at_ >= s_.size())
                throw bad("an unfinished element " + e->name);
            if (startsWith("/>")) {
                at_ += 2;
                return e;
            }
            if (s_[at_] == '>') {
                ++at_;
                break;
            }
            std::string key = name();
            spaces();
            if (at_ >= s_.size() || s_[at_] != '=')
                throw bad("attribute " + key + " has no value");
            ++at_;
            spaces();
            if (at_ >= s_.size() || (s_[at_] != '"' && s_[at_] != '\''))
                throw bad("attribute " + key + " is not quoted");
            char q = s_[at_++];
            std::size_t end = s_.find(q, at_);
            if (end == std::string_view::npos)
                throw bad("attribute " + key + " is not closed");
            e->attributes[key] = decode(s_.substr(at_, end - at_));
            at_ = end + 1;
        }
        // Its content, to its end tag.
        while (true) {
            if (at_ >= s_.size())
                throw bad("element " + e->name + " is not closed");
            if (startsWith("<!--")) {
                skipTo("-->", "comment");
            } else if (startsWith("<![CDATA[")) {
                std::size_t from = at_ + 9;
                skipTo("]]>", "CDATA section");
                e->text += s_.substr(from, at_ - 3 - from);
            } else if (startsWith("</")) {
                at_ += 2;
                if (name() != e->name)
                    throw bad("element " + e->name + " is closed by "
                              "another");
                spaces();
                if (at_ >= s_.size() || s_[at_] != '>')
                    throw bad("an unfinished end tag");
                ++at_;
                return e;
            } else if (startsWith("<?")) {
                skipTo("?>", "instruction");
            } else if (s_[at_] == '<') {
                e->children.push_back(element());
            } else {
                std::size_t end = s_.find('<', at_);
                if (end == std::string_view::npos)
                    end = s_.size();
                e->text += decode(s_.substr(at_, end - at_));
                at_ = end;
            }
        }
    }
};

// --- geometry -----------------------------------------------------------

/// x' = a x + c y + e, y' = b x + d y + f, as SVG writes it.
struct Matrix {
    double a = 1, b = 0, c = 0, d = 1, e = 0, f = 0;

    Matrix operator*(const Matrix &m) const // this, then m inside it
    {
        return {a * m.a + c * m.b,       b * m.a + d * m.b,
                a * m.c + c * m.d,       b * m.c + d * m.d,
                a * m.e + c * m.f + e,   b * m.e + d * m.f + f};
    }
    std::pair<double, double> map(double x, double y) const
    {
        return {a * x + c * y + e, b * x + d * y + f};
    }
    double scale() const { return std::sqrt(std::abs(a * d - b * c)); }
};

Matrix parseTransform(const std::string &text)
{
    Matrix m;
    std::string_view s = text;
    while (true) {
        while (!s.empty() && (isSpace(s.front()) || s.front() == ','))
            s.remove_prefix(1);
        if (s.empty())
            return m;
        std::size_t open = s.find('(');
        if (open == std::string_view::npos)
            throw bad("a bad transform: " + text);
        std::string_view kind = s.substr(0, open);
        while (!kind.empty() && isSpace(kind.back()))
            kind.remove_suffix(1);
        std::size_t close = s.find(')', open);
        if (close == std::string_view::npos)
            throw bad("a bad transform: " + text);
        std::string_view args = s.substr(open + 1, close - open - 1);
        std::vector<double> v;
        while (auto x = scanNumber(args))
            v.push_back(*x);
        s.remove_prefix(close + 1);
        const double rad = std::numbers::pi / 180;
        Matrix t;
        if (kind == "matrix" && v.size() == 6) {
            t = {v[0], v[1], v[2], v[3], v[4], v[5]};
        } else if (kind == "translate" && (v.size() == 1 || v.size() == 2)) {
            t.e = v[0];
            t.f = v.size() == 2 ? v[1] : 0;
        } else if (kind == "scale" && (v.size() == 1 || v.size() == 2)) {
            t.a = v[0];
            t.d = v.size() == 2 ? v[1] : v[0];
        } else if (kind == "rotate" && (v.size() == 1 || v.size() == 3)) {
            const double co = std::cos(v[0] * rad), si = std::sin(v[0] * rad);
            Matrix r{co, si, -si, co, 0, 0};
            if (v.size() == 3)
                r = Matrix{1, 0, 0, 1, v[1], v[2]} * r *
                    Matrix{1, 0, 0, 1, -v[1], -v[2]};
            t = r;
        } else if (kind == "skewX" && v.size() == 1) {
            t.c = std::tan(v[0] * rad);
        } else if (kind == "skewY" && v.size() == 1) {
            t.b = std::tan(v[0] * rad);
        } else {
            throw bad("a bad transform: " + text);
        }
        m = m * t;
    }
}

/// The painting of an element, inherited from its parents.
struct Paint {
    bool fill = true;   // SVG's default: filled in black
    bool stroke = false;
    bool evenOdd = false;
    double width = 1;
    bool hidden = false;
    Matrix matrix;
};

bool painted(const std::string &value, const char *what)
{
    std::string v = value;
    v.erase(std::remove_if(v.begin(), v.end(),
                           [](char c) { return isSpace(c); }),
            v.end());
    if (v.rfind("url(", 0) == 0)
        throw bad(std::string("a ") + what + " by reference (" + value +
                  "): gradients and patterns are not drawn");
    return v != "none" && v != "transparent";
}

/// An element's own presentation, attributes and style.
Paint paintOf(const Element &e, Paint p)
{
    std::map<std::string, std::string> props = e.attributes;
    if (auto it = e.attributes.find("style"); it != e.attributes.end()) {
        std::string_view s = it->second;
        while (!s.empty()) {
            std::size_t semi = s.find(';');
            std::string_view decl = s.substr(0, semi);
            s.remove_prefix(semi == std::string_view::npos ? s.size()
                                                           : semi + 1);
            std::size_t colon = decl.find(':');
            if (colon == std::string_view::npos)
                continue;
            auto trim = [](std::string_view v) {
                while (!v.empty() && isSpace(v.front()))
                    v.remove_prefix(1);
                while (!v.empty() && isSpace(v.back()))
                    v.remove_suffix(1);
                return std::string(v);
            };
            props[trim(decl.substr(0, colon))] =
                trim(decl.substr(colon + 1));
        }
    }
    if (auto it = props.find("fill"); it != props.end())
        p.fill = painted(it->second, "fill");
    if (auto it = props.find("stroke"); it != props.end())
        p.stroke = painted(it->second, "stroke");
    if (auto it = props.find("fill-rule"); it != props.end())
        p.evenOdd = it->second == "evenodd";
    if (auto it = props.find("stroke-width"); it != props.end()) {
        auto w = length(it->second);
        if (!w || *w < 0)
            throw bad("a bad stroke-width: " + it->second);
        p.width = *w;
    }
    if ((props.count("display") && props["display"] == "none") ||
        (props.count("visibility") && props["visibility"] == "hidden"))
        p.hidden = true;
    if (auto it = e.attributes.find("transform"); it != e.attributes.end())
        p.matrix = p.matrix * parseTransform(it->second);
    return p;
}

/// Builds an outline in the element's own units, mapped as it goes.
class Outline {
public:
    explicit Outline(const Matrix &m) : m_(m) {}

    void move(double x, double y)
    {
        add(SymbolPath::Step::Op::Move, {{x, y}});
        cx_ = sx_ = x, cy_ = sy_ = y;
    }
    void line(double x, double y)
    {
        add(SymbolPath::Step::Op::Line, {{x, y}});
        cx_ = x, cy_ = y;
    }
    void cubic(double x1, double y1, double x2, double y2, double x,
               double y)
    {
        add(SymbolPath::Step::Op::Cubic, {{x1, y1}, {x2, y2}, {x, y}});
        cx_ = x, cy_ = y;
    }
    void close()
    {
        SymbolPath::Step s;
        s.op = SymbolPath::Step::Op::Close;
        path_.steps.push_back(s);
        cx_ = sx_, cy_ = sy_;
    }
    /// An elliptical arc to (x, y), as SVG's A: made of cubics.
    void arc(double rx, double ry, double angle, bool large, bool sweep,
             double x, double y);

    double x() const { return cx_; }
    double y() const { return cy_; }
    double startX() const { return sx_; }
    double startY() const { return sy_; }
    SymbolPath take() { return std::move(path_); }

private:
    Matrix m_;
    SymbolPath path_;
    double cx_ = 0, cy_ = 0, sx_ = 0, sy_ = 0;

    void add(SymbolPath::Step::Op op,
             std::initializer_list<std::pair<double, double>> points)
    {
        SymbolPath::Step s;
        s.op = op;
        int i = op == SymbolPath::Step::Op::Cubic ? 0 : 2;
        for (auto [px, py] : points) {
            auto [mx, my] = m_.map(px, py);
            s.x[i] = mx;
            s.y[i] = my;
            ++i;
        }
        path_.steps.push_back(s);
    }
};

void Outline::arc(double rx, double ry, double angle, bool large,
                  bool sweep, double x, double y)
{
    const double x0 = cx_, y0 = cy_;
    rx = std::abs(rx);
    ry = std::abs(ry);
    if (rx < 1e-12 || ry < 1e-12 || (x0 == x && y0 == y)) {
        line(x, y);
        return;
    }
    // From the end points to the center (SVG 1.1, appendix F.6.5).
    const double phi = angle * std::numbers::pi / 180;
    const double co = std::cos(phi), si = std::sin(phi);
    const double dx = (x0 - x) / 2, dy = (y0 - y) / 2;
    const double x1 = co * dx + si * dy, y1 = -si * dx + co * dy;
    double lambda = x1 * x1 / (rx * rx) + y1 * y1 / (ry * ry);
    if (lambda > 1) {
        rx *= std::sqrt(lambda);
        ry *= std::sqrt(lambda);
    }
    double num = rx * rx * ry * ry - rx * rx * y1 * y1 - ry * ry * x1 * x1;
    double den = rx * rx * y1 * y1 + ry * ry * x1 * x1;
    double k = std::sqrt(std::max(0.0, num / den));
    if (large == sweep)
        k = -k;
    const double cxp = k * rx * y1 / ry, cyp = -k * ry * x1 / rx;
    const double ccx = co * cxp - si * cyp + (x0 + x) / 2;
    const double ccy = si * cxp + co * cyp + (y0 + y) / 2;
    auto angleOf = [](double ux, double uy, double vx, double vy) {
        return std::atan2(ux * vy - uy * vx, ux * vx + uy * vy);
    };
    double t1 = angleOf(1, 0, (x1 - cxp) / rx, (y1 - cyp) / ry);
    double dt = angleOf((x1 - cxp) / rx, (y1 - cyp) / ry, (-x1 - cxp) / rx,
                        (-y1 - cyp) / ry);
    if (!sweep && dt > 0)
        dt -= 2 * std::numbers::pi;
    else if (sweep && dt < 0)
        dt += 2 * std::numbers::pi;
    // Quarter turns at most, each a cubic.
    const int n = int(std::ceil(std::abs(dt) / (std::numbers::pi / 2) - 1e-9));
    const double step = dt / n;
    const double h = 4.0 / 3 * std::tan(step / 4);
    auto at = [&](double t) {
        return std::pair{ccx + rx * std::cos(t) * co - ry * std::sin(t) * si,
                         ccy + rx * std::cos(t) * si + ry * std::sin(t) * co};
    };
    auto tangent = [&](double t) {
        return std::pair{-rx * std::sin(t) * co - ry * std::cos(t) * si,
                         -rx * std::sin(t) * si + ry * std::cos(t) * co};
    };
    for (int i = 0; i < n; ++i) {
        double a = t1 + i * step, b = a + step;
        auto [ax, ay] = at(a);
        auto [bx, by] = i == n - 1 ? std::pair{x, y} : at(b);
        auto [tax, tay] = tangent(a);
        auto [tbx, tby] = tangent(b);
        cubic(ax + h * tax, ay + h * tay, bx - h * tbx, by - h * tby, bx,
              by);
    }
}

/// SVG path data.
void pathData(Outline &o, const std::string &d)
{
    std::string_view s = d;
    char last = 0;
    double lcx = 0, lcy = 0; // the last control point, for S and T
    char lastKind = 0;       // C/S or Q/T, for the reflections
    auto num = [&]() { return number(s, "path data"); };
    auto flag = [&]() {
        while (!s.empty() && (isSpace(s.front()) || s.front() == ','))
            s.remove_prefix(1);
        if (s.empty() || (s.front() != '0' && s.front() != '1'))
            throw bad("an arc flag is expected in path data");
        bool f = s.front() == '1';
        s.remove_prefix(1);
        return f;
    };
    while (true) {
        while (!s.empty() && (isSpace(s.front()) || s.front() == ','))
            s.remove_prefix(1);
        if (s.empty())
            break;
        char c = s.front();
        if (std::isalpha(static_cast<unsigned char>(c))) {
            s.remove_prefix(1);
        } else {
            if (!last)
                throw bad("path data starts without a command");
            c = last == 'M' ? 'L' : last == 'm' ? 'l' : last;
        }
        const bool rel = std::islower(static_cast<unsigned char>(c));
        const char k = char(std::toupper(static_cast<unsigned char>(c)));
        const double bx = rel ? o.x() : 0, by = rel ? o.y() : 0;
        char kind = 0;
        switch (k) {
        case 'M': {
            double x = num() + bx, y = num() + by;
            o.move(x, y);
            break;
        }
        case 'L': {
            double x = num() + bx, y = num() + by;
            o.line(x, y);
            break;
        }
        case 'H':
            o.line(num() + bx, o.y());
            break;
        case 'V':
            o.line(o.x(), num() + by);
            break;
        case 'C': {
            double x1 = num() + bx, y1 = num() + by, x2 = num() + bx,
                   y2 = num() + by, x = num() + bx, y = num() + by;
            o.cubic(x1, y1, x2, y2, x, y);
            lcx = x2, lcy = y2, kind = 'C';
            break;
        }
        case 'S': {
            double x1 = lastKind == 'C' ? 2 * o.x() - lcx : o.x();
            double y1 = lastKind == 'C' ? 2 * o.y() - lcy : o.y();
            double x2 = num() + bx, y2 = num() + by, x = num() + bx,
                   y = num() + by;
            o.cubic(x1, y1, x2, y2, x, y);
            lcx = x2, lcy = y2, kind = 'C';
            break;
        }
        case 'Q':
        case 'T': {
            double qx, qy;
            if (k == 'Q') {
                qx = num() + bx;
                qy = num() + by;
            } else {
                qx = lastKind == 'Q' ? 2 * o.x() - lcx : o.x();
                qy = lastKind == 'Q' ? 2 * o.y() - lcy : o.y();
            }
            double x = num() + bx, y = num() + by;
            o.cubic(o.x() + 2.0 / 3 * (qx - o.x()),
                    o.y() + 2.0 / 3 * (qy - o.y()), x + 2.0 / 3 * (qx - x),
                    y + 2.0 / 3 * (qy - y), x, y);
            lcx = qx, lcy = qy, kind = 'Q';
            break;
        }
        case 'A': {
            double rx = num(), ry = num(), angle = num();
            bool large = flag(), sweep = flag();
            double x = num() + bx, y = num() + by;
            o.arc(rx, ry, angle, large, sweep, x, y);
            break;
        }
        case 'Z':
            o.close();
            break;
        default:
            throw bad(std::string("unknown path command ") + c);
        }
        lastKind = kind;
        last = c;
    }
}

double attr(const Element &e, const char *key, double fallback = 0)
{
    auto it = e.attributes.find(key);
    if (it == e.attributes.end())
        return fallback;
    auto v = length(it->second);
    if (!v)
        throw bad(e.name + " has a bad " + key + ": " + it->second);
    return *v;
}

/// The points of a polyline or polygon.
std::vector<double> points(const Element &e)
{
    auto it = e.attributes.find("points");
    std::vector<double> v;
    if (it == e.attributes.end())
        return v;
    std::string_view s = it->second;
    while (auto x = scanNumber(s))
        v.push_back(*x);
    if (v.size() % 2)
        throw bad(e.name + " has an odd number of coordinates");
    return v;
}

/// Ellipse by four cubics.
void ellipse(Outline &o, double cx, double cy, double rx, double ry)
{
    const double k = 0.5522847498307936;
    o.move(cx + rx, cy);
    o.cubic(cx + rx, cy + k * ry, cx + k * rx, cy + ry, cx, cy + ry);
    o.cubic(cx - k * rx, cy + ry, cx - rx, cy + k * ry, cx - rx, cy);
    o.cubic(cx - rx, cy - k * ry, cx - k * rx, cy - ry, cx, cy - ry);
    o.cubic(cx + k * rx, cy - ry, cx + rx, cy - k * ry, cx + rx, cy);
    o.close();
}

const std::set<std::string> kIgnored = {"title", "desc", "metadata",
                                        "defs"};
const std::set<std::string> kShapes = {"path",    "line",   "polyline",
                                       "polygon", "rect",   "circle",
                                       "ellipse"};

void walk(const Element &e, const Paint &parent, Symbol &out)
{
    for (const auto &child : e.children) {
        const Element &c = *child;
        if (c.name == "title") {
            if (out.title.empty()) {
                std::string t = c.text;
                auto b = t.find_first_not_of(" \t\r\n");
                auto f = t.find_last_not_of(" \t\r\n");
                out.title =
                    b == std::string::npos ? "" : t.substr(b, f - b + 1);
            }
            continue;
        }
        // Editors' own elements (sodipodi:, inkscape:) draw nothing.
        if (kIgnored.count(c.name) || c.name.find(':') != std::string::npos)
            continue;
        if (c.name != "g" && !kShapes.count(c.name))
            throw bad("<" + c.name + "> is not drawn by draftpad: a symbol "
                      "is made of paths, lines, polylines, polygons, "
                      "rectangles, circles and ellipses");
        Paint p = paintOf(c, parent);
        if (p.hidden)
            continue;
        if (c.name == "g") {
            walk(c, p, out);
            continue;
        }
        Outline o(p.matrix);
        if (c.name == "path") {
            auto it = c.attributes.find("d");
            if (it != c.attributes.end())
                pathData(o, it->second);
        } else if (c.name == "line") {
            o.move(attr(c, "x1"), attr(c, "y1"));
            o.line(attr(c, "x2"), attr(c, "y2"));
        } else if (c.name == "polyline" || c.name == "polygon") {
            std::vector<double> v = points(c);
            for (std::size_t i = 0; i + 1 < v.size(); i += 2)
                i == 0 ? o.move(v[i], v[i + 1]) : o.line(v[i], v[i + 1]);
            if (c.name == "polygon" && !v.empty())
                o.close();
        } else if (c.name == "rect") {
            double x = attr(c, "x"), y = attr(c, "y"), w = attr(c, "width"),
                   h = attr(c, "height");
            double rx = attr(c, "rx", -1), ry = attr(c, "ry", -1);
            if (rx < 0)
                rx = ry < 0 ? 0 : ry;
            if (ry < 0)
                ry = rx;
            rx = std::min(rx, w / 2);
            ry = std::min(ry, h / 2);
            if (rx <= 0 || ry <= 0) {
                o.move(x, y);
                o.line(x + w, y);
                o.line(x + w, y + h);
                o.line(x, y + h);
                o.close();
            } else {
                o.move(x + rx, y);
                o.line(x + w - rx, y);
                o.arc(rx, ry, 0, false, true, x + w, y + ry);
                o.line(x + w, y + h - ry);
                o.arc(rx, ry, 0, false, true, x + w - rx, y + h);
                o.line(x + rx, y + h);
                o.arc(rx, ry, 0, false, true, x, y + h - ry);
                o.line(x, y + ry);
                o.arc(rx, ry, 0, false, true, x + rx, y);
                o.close();
            }
        } else if (c.name == "circle") {
            double r = attr(c, "r");
            ellipse(o, attr(c, "cx"), attr(c, "cy"), r, r);
        } else { // ellipse
            ellipse(o, attr(c, "cx"), attr(c, "cy"), attr(c, "rx"),
                    attr(c, "ry"));
        }
        SymbolPath path = o.take();
        // A line is never filled.
        path.fill = p.fill && c.name != "line";
        path.stroke = p.stroke;
        path.evenOdd = p.evenOdd;
        path.width = p.width * p.matrix.scale();
        if (!path.steps.empty() && (path.fill || path.stroke))
            out.paths.push_back(std::move(path));
    }
}

} // namespace

Symbol parseSymbol(const std::string &svg)
{
    std::unique_ptr<Element> root = XmlReader(svg).document();
    if (root->name != "svg")
        throw bad("the root element is <" + root->name + ">, not <svg>");
    Symbol s;
    if (auto it = root->attributes.find("viewBox");
        it != root->attributes.end()) {
        std::string_view v = it->second;
        s.x = number(v, "the viewBox");
        s.y = number(v, "the viewBox");
        s.width = number(v, "the viewBox");
        s.height = number(v, "the viewBox");
    } else {
        s.width = attr(*root, "width", -1);
        s.height = attr(*root, "height", -1);
    }
    if (!(s.width > 0) || !(s.height > 0))
        throw bad("a symbol needs a viewBox, or a width and a height");
    walk(*root, paintOf(*root, Paint()), s);
    if (s.paths.empty())
        throw bad("the symbol draws nothing");
    return s;
}

// --- libraries ------------------------------------------------------------

namespace {

namespace fs = std::filesystem;

/// Paths as UTF-8 text, both ways.
fs::path toPath(const std::string &s)
{
    return fs::path(std::u8string(s.begin(), s.end()));
}

std::string text(const std::u8string &u)
{
    return std::string(u.begin(), u.end());
}

} // namespace

const SymbolLibrary &defaultLibrary()
{
    static const SymbolLibrary library = [] {
        SymbolLibrary l;
        l.name = kDefaultLibrary;
        for (const auto &[key, svg] : defaultSymbolSources()) {
            SymbolEntry e;
            e.key = key;
            std::string_view k = key;
            std::size_t a = k.find('/'), b = k.rfind('/');
            e.library = std::string(k.substr(0, a));
            e.category = std::string(k.substr(a + 1, b - a - 1));
            e.name = std::string(k.substr(b + 1));
            e.svg = svg;
            e.title = parseSymbol(e.svg).title;
            if (e.title.empty())
                e.title = e.name;
            l.symbols.push_back(std::move(e));
        }
        return l;
    }();
    return library;
}

SymbolLibrary readLibrary(const std::string &path, std::string name)
{
    std::error_code ec;
    fs::path root = toPath(path);
    if (!fs::is_directory(root, ec))
        throw Error("bad-library", path + " is not a folder");
    if (name.empty())
        name = text(root.filename().u8string());
    if (name.empty())
        name = text(root.parent_path().filename().u8string());
    SymbolLibrary l;
    l.name = name;
    l.path = path;
    std::vector<fs::path> files;
    for (auto it = fs::recursive_directory_iterator(
             root, fs::directory_options::skip_permission_denied, ec);
         !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (it.depth() > 1)
            it.disable_recursion_pending();
        std::string ext = text(it->path().extension().u8string());
        std::transform(ext.begin(), ext.end(), ext.begin(), [](char c) {
            return char(std::tolower(static_cast<unsigned char>(c)));
        });
        if (it->is_regular_file(ec) && ext == ".svg")
            files.push_back(it->path());
    }
    if (ec)
        throw Error("bad-library", path + " cannot be read: " + ec.message());
    std::sort(files.begin(), files.end());
    for (const fs::path &f : files) {
        fs::path rel = fs::relative(f, root, ec);
        std::string file = text(rel.generic_u8string());
        // Its folder is its category; at the top, "other".
        std::string category =
            rel.has_parent_path()
                ? text(rel.parent_path().generic_u8string())
                : "other";
        try {
            std::ifstream in(f, std::ios::binary);
            std::stringstream content;
            content << in.rdbuf();
            if (!in)
                throw bad("it cannot be read");
            SymbolEntry e;
            e.svg = content.str();
            e.title = parseSymbol(e.svg).title;
            e.library = name;
            e.category = category;
            e.name = text(f.stem().u8string());
            if (e.title.empty())
                e.title = e.name;
            e.key = name + "/" + category + "/" + e.name;
            l.symbols.push_back(std::move(e));
        } catch (const Error &e) {
            l.refused.emplace_back(file, e.what());
        }
    }
    return l;
}

SymbolLibraries::SymbolLibraries() { libraries_.push_back(defaultLibrary()); }

const SymbolLibrary &SymbolLibraries::add(const std::string &path,
                                          const std::string &name)
{
    SymbolLibrary l = readLibrary(path, name);
    if (l.name.find('/') != std::string::npos)
        throw Error("bad-library", "a library's name has no /");
    for (const SymbolLibrary &o : libraries_)
        if (o.name == l.name)
            throw Error("name-taken", "there is already a library named " +
                                          l.name);
    libraries_.push_back(std::move(l));
    return libraries_.back();
}

void SymbolLibraries::remove(const std::string &name)
{
    if (name == kDefaultLibrary)
        throw Error("unknown-library", "the default library stays");
    auto it = std::find_if(libraries_.begin(), libraries_.end(),
                           [&](const SymbolLibrary &l) {
                               return l.name == name;
                           });
    if (it == libraries_.end())
        throw Error("unknown-library", "no library named " + name);
    libraries_.erase(it);
}

const SymbolEntry *SymbolLibraries::find(const std::string &key) const
{
    for (const SymbolLibrary &l : libraries_)
        for (const SymbolEntry &e : l.symbols)
            if (e.key == key)
                return &e;
    return nullptr;
}

} // namespace dp
