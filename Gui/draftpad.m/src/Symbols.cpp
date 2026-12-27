// Symbols drawn: from their SVG, as the core reads it, to paths.
#include "Symbols.h"
#include "Core.h"

#include <dp/Error.h>
#include <dp/Symbol.h>

#include <QPainter>
#include <QPalette>
#include <QPixmap>

#include <algorithm>
#include <map>

using json = nlohmann::json;

namespace {

SymbolArt artOf(const dp::Symbol &s)
{
    SymbolArt art;
    art.box = QRectF(s.x, s.y, s.width, s.height);
    art.title = QString::fromStdString(s.title);
    using Op = dp::SymbolPath::Step::Op;
    for (const dp::SymbolPath &p : s.paths) {
        SymbolArt::Part part;
        for (const auto &st : p.steps) {
            switch (st.op) {
            case Op::Move:
                part.path.moveTo(st.x[2], st.y[2]);
                break;
            case Op::Line:
                part.path.lineTo(st.x[2], st.y[2]);
                break;
            case Op::Cubic:
                part.path.cubicTo(st.x[0], st.y[0], st.x[1], st.y[1],
                                  st.x[2], st.y[2]);
                break;
            case Op::Close:
                part.path.closeSubpath();
                break;
            }
        }
        part.path.setFillRule(p.evenOdd ? Qt::OddEvenFill : Qt::WindingFill);
        part.stroke = p.stroke;
        part.fill = p.fill;
        part.width = p.width;
        QRectF r = part.path.boundingRect();
        if (part.stroke)
            r.adjust(-p.width / 2, -p.width / 2, p.width / 2, p.width / 2);
        art.ink = art.ink.isNull() ? r : art.ink.united(r);
        art.parts.push_back(std::move(part));
    }
    return art;
}

} // namespace

const SymbolArt *symbolArt(Core &core, const std::string &key)
{
    // Read once per key and source: a drawing may keep an older copy of
    // a library's symbol than the library has.
    static std::map<std::string, std::pair<std::string, SymbolArt>> cache;
    const std::string *svg = key.empty() ? nullptr : core.symbolSource(key);
    if (!svg)
        return nullptr;
    try {
        auto it = cache.find(key);
        if (it == cache.end() || it->second.first != *svg)
            it = cache
                     .insert_or_assign(
                         key, std::pair{*svg, artOf(dp::parseSymbol(*svg))})
                     .first;
        return &it->second.second;
    } catch (const dp::Error &) {
        return nullptr;
    }
}

void drawSymbol(QPainter &p, const SymbolArt &art, QPointF c, double size,
                const QColor &color, double minWidth)
{
    const double side = std::max(art.box.width(), art.box.height());
    if (side <= 0 || size <= 0)
        return;
    const double k = size / side;
    p.save();
    p.translate(c);
    p.scale(k, k);
    p.translate(-art.box.center());
    for (const SymbolArt::Part &part : art.parts) {
        if (part.stroke) {
            QPen pen(color, std::max(part.width, minWidth / k));
            pen.setCapStyle(Qt::RoundCap);
            pen.setJoinStyle(Qt::RoundJoin);
            p.setPen(pen);
        } else {
            p.setPen(Qt::NoPen);
        }
        p.setBrush(part.fill ? QBrush(color) : Qt::NoBrush);
        p.drawPath(part.path);
    }
    p.restore();
}

QIcon symbolIcon(const SymbolArt &art, int size)
{
    const qreal ratio = 2;
    QPixmap pix(QSize(size, size) * ratio);
    pix.setDevicePixelRatio(ratio);
    pix.fill(Qt::transparent);
    QPainter p(&pix);
    p.setRenderHint(QPainter::Antialiasing);
    drawSymbol(p, art, QPointF(size, size) / 2, size - 2,
               QPalette().color(QPalette::Text), 1);
    return QIcon(pix);
}
