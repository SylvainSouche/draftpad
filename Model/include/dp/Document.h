/// @file Document.h
/// A drawing: its features, in creation order, and its unit.
#pragma once

#include <dp/Export.h>
#include <dp/Feature.h>
#include <dp/Id.h>
#include <dp/Units.h>

#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace dp {

class Registry;
class FeatureType;

/// A drawing. Features are kept by identifier; identifiers increase with
/// creation, so iteration order is creation order.
///
/// The document keeps its features consistent: every reference resolves,
/// names are unique, references form no cycle, and every feature fits
/// its type. Anonymous points are shared and reference-counted: one is
/// destroyed when the last feature that referenced it releases it.
class DP_API Document {
public:
    /// The features, by identifier.
    using FeatureMap = std::map<Id, Feature>;

    /// An empty drawing in the default unit, using a registry's types.
    explicit Document(const Registry &registry);

    /// The registry of types the document uses.
    const Registry &registry() const { return *registry_; }

    /// The length unit of the drawing.
    const std::string &unit() const { return unit_; }

    /// Changes the length unit; values are not converted.
    /// @throws dp::Error "unknown-unit"
    void setUnit(std::string unit);

    /// Every feature, in creation order.
    const FeatureMap &features() const { return features_; }

    /// The feature of an identifier, or null.
    const Feature *find(Id id) const;

    /// The feature of an identifier.
    /// @throws dp::Error "unknown-feature"
    const Feature &get(Id id) const;

    /// The feature of a name, or null.
    const Feature *findByName(std::string_view name) const;

    /// The type of a feature.
    /// @throws dp::Error "unknown-type"
    const FeatureType &typeOf(const Feature &f) const;

    /// A name not yet used for a feature of a type, such as "Point3".
    std::string uniqueName(const std::string &type) const;

    /// Adds a feature. It gets a new identifier unless it has one, and a
    /// generated name unless it has one or is anonymous.
    /// @return the identifier of the added feature
    /// @throws dp::Error when the feature is not valid
    Id add(Feature f);

    /// Replaces the feature of the same identifier, for an edit. The
    /// anonymous points it no longer references are released.
    /// @throws dp::Error when the result is not valid
    void replace(const Feature &f);

    /// Sets the solver variables of a feature, unchecked: for the solver.
    void setParams(Id id, const std::vector<double> &params);

    /// The features that reference a feature directly.
    std::vector<Id> dependents(Id id) const;

    /// The number of references to a feature.
    std::size_t referenceCount(Id id) const;

    /// True when a feature depends on another, directly or not.
    bool dependsOn(Id feature, Id other) const;

    /// Removes features that nothing outside the set references.
    /// Anonymous features that depend on them go with them, and what
    /// depends on those is a conflict too. The anonymous points they
    /// referenced are released, and the points anchored to them freed.
    /// @throws dp::Error "has-dependents", with the dependents as data
    void remove(const std::set<Id> &ids);

    /// What remove() would also delete, and the conflicts it would meet.
    /// @param ids       the features to delete
    /// @param conflicts receives the dependents outside the deletion
    /// @return the features actually deleted
    std::set<Id> deletionOf(const std::set<Id> &ids,
                            nlohmann::json &conflicts) const;

    /// Restores a feature as it was, or erases it when given nothing,
    /// without any check: for undo and redo, which restore a state that
    /// was valid.
    void restore(Id id, const std::optional<Feature> &f);

    /// Removes every feature and resets the unit.
    void clear();

private:
    void check(const Feature &f) const;
    void release(const std::set<Id> &candidates);

    const Registry *registry_;
    std::string unit_ = kDefaultUnit;
    FeatureMap features_;
};

} // namespace dp
