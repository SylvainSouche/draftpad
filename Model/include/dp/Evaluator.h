/// @file Evaluator.h
/// Read access to the current geometry of a document, by reference.
#pragma once

#include <dp/Export.h>
#include <dp/Feature.h>
#include <dp/FeatureType.h>
#include <dp/Geometry.h>

#include <map>
#include <memory>
#include <string>

namespace dp {

class Document;

/// Resolves references into geometry. Feature types use it to reach the
/// features they reference, whatever plugin those come from.
class DP_API Evaluator {
public:
    /// An evaluator over the current state of a document.
    explicit Evaluator(const Document &doc) : doc_(doc) {}

    // @impl 0f87-6b29-6dfd-c45d
    /// An evaluator over the same document moved very little since
    /// another one, which lasts longer: what that one keeps in
    /// structure() holds here too.
    Evaluator(const Document &doc, const Evaluator &near)
        : doc_(doc), near_(near.near_ ? near.near_ : &near)
    {
    }

    /// The document evaluated.
    const Document &document() const { return doc_; }

    /// The feature with an identifier.
    /// @throws dp::Error "unknown-feature"
    const Feature &feature(Id id) const;

    /// The type of a feature.
    /// @throws dp::Error "unknown-type"
    const FeatureType &typeOf(const Feature &f) const;

    /// How a reference can be used: a vertex or the origin is a point,
    /// an axis is a line, otherwise it is the referenced feature's shape.
    Shape shape(const Ref &ref) const;

    /// The position a reference designates.
    /// @throws dp::Error "bad-ref" when it is not a point
    Vec2 point(const Ref &ref) const;

    /// The line a reference designates.
    /// @throws dp::Error "bad-ref" when it is not a line
    Line line(const Ref &ref) const;

    /// The circle a reference designates.
    /// @throws dp::Error "bad-ref" when it is not a circle
    Circle circle(const Ref &ref) const;

    // @impl 0f87-6b22-88ef-7110
    /// What a plugin works out once for the whole document, such as how
    /// its walls join; empty at first. An evaluator that keeps it is not
    /// used again once the document has changed.
    std::shared_ptr<void> &memo(const std::string &key) const
    {
        return memo_[key];
    }

    // @impl 0f87-6b29-6dfd-c45d
    /// The same, for what does not change while things move very little,
    /// such as which walls are near which.
    std::shared_ptr<void> &structure(const std::string &key) const
    {
        return near_ ? near_->structure_[key] : structure_[key];
    }

private:
    const Document &doc_;
    mutable std::map<std::string, std::shared_ptr<void>> memo_;
    mutable std::map<std::string, std::shared_ptr<void>> structure_;
    const Evaluator *near_ = nullptr;
};

} // namespace dp
