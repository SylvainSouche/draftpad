// The geometry of features now, by reference.
#include <dp/Document.h>
#include <dp/Error.h>
#include <dp/Evaluator.h>

namespace dp {

const Feature &Evaluator::feature(Id id) const { return doc_.get(id); }

const FeatureType &Evaluator::typeOf(const Feature &f) const
{
    return doc_.typeOf(f);
}

Shape Evaluator::shape(const Ref &ref) const
{
    if (ref.id == 0)
        return ref.vertex == "origin" ? Shape::Point : Shape::Line;
    if (!ref.vertex.empty())
        return Shape::Point;
    const Feature &f = feature(ref.id);
    return typeOf(f).shape(f);
}

// @impl 0f87-6b19-659a-0017
Vec2 Evaluator::point(const Ref &ref) const
{
    if (ref.id == 0) {
        if (ref.vertex == "origin")
            return {0, 0};
        throw Error("bad-ref", ref.vertex + " is not a point");
    }
    const Feature &f = feature(ref.id);
    const FeatureType &t = typeOf(f);
    if (!ref.vertex.empty())
        return t.vertex(f, ref.vertex, *this);
    return t.point(f, *this);
}

Line Evaluator::line(const Ref &ref) const
{
    if (ref.id == 0) {
        if (ref.vertex == "x-axis")
            return {{0, 0}, {1, 0}, true};
        if (ref.vertex == "y-axis")
            return {{0, 0}, {0, 1}, true};
        throw Error("bad-ref", ref.vertex + " is not a line");
    }
    if (!ref.vertex.empty())
        throw Error("bad-ref", "a vertex is not a line");
    const Feature &f = feature(ref.id);
    return typeOf(f).line(f, *this);
}

Circle Evaluator::circle(const Ref &ref) const
{
    if (ref.id == 0 || !ref.vertex.empty())
        throw Error("bad-ref", "not a circle");
    const Feature &f = feature(ref.id);
    return typeOf(f).circle(f, *this);
}

} // namespace dp
