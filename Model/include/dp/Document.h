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

/// A layer of a tab. Every feature is on one; a hidden layer's features
/// are still solved, but are not offered to clicks on the canvas.
struct DP_API Layer {
    Id id = 0;           ///< Stable identifier.
    std::string name;    ///< Unique within its tab.
    bool visible = true; ///< The eye of the Layers pane.

    /// Equality of every field.
    bool operator==(const Layer &) const = default;
};

/// A tab of a drawing, such as one level of a house: its own layers,
/// listed top first (the top one is drawn over the others).
struct DP_API Tab {
    Id id = 0;                 ///< Stable identifier.
    std::string name;          ///< Unique among the tabs.
    std::vector<Layer> layers; ///< Never empty; top first.

    /// Equality of every field.
    bool operator==(const Tab &) const = default;
};

/// The tabs of a drawing, in their order; never empty.
using Tabs = std::vector<Tab>;

/// The name of a new drawing's tab, and of a new tab's first layer.
inline constexpr const char *kDefaultName = "Default";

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

    // --- tabs and layers ---------------------------------------------

    /// The tabs, in their order, each with its layers, top first.
    const Tabs &tabs() const { return tabs_; }

    /// Replaces the tabs, without any check: for undo and redo, and for
    /// reading a file. The active tab and current layers are kept where
    /// they still exist.
    void setTabs(Tabs tabs);

    /// The tab of an identifier, or null.
    const Tab *findTab(Id id) const;

    /// The layer of an identifier, or null.
    const Layer *findLayer(Id id) const;

    /// The tab a layer belongs to, or null.
    const Tab *tabOfLayer(Id layer) const;

    /// The tab a feature is on, or null for none (an unknown layer).
    const Tab *tabOf(const Feature &f) const { return tabOfLayer(f.layer); }

    /// Whether a feature's layer is visible.
    bool visible(const Feature &f) const;

    /// Adds a tab with one layer named Default, after the others.
    /// @param name its name; empty for TabN, N its position
    /// @return the new tab's identifier
    /// @throws dp::Error "duplicate-name"
    Id addTab(std::string name = {});

    /// Adds a layer at the top of a tab's list.
    /// @param name its name; empty for LayerN, N the number of layers
    /// @return the new layer's identifier
    /// @throws dp::Error "unknown-tab", "duplicate-name"
    Id addLayer(Id tab, std::string name = {});

    /// Renames a tab or a layer.
    /// @throws dp::Error "unknown-tab", "duplicate-name", "bad-name"
    void renameTab(Id tab, std::string name);
    /// @copydoc renameTab
    void renameLayer(Id layer, std::string name);

    /// Moves a tab, or a layer within its tab, to a position.
    /// @throws dp::Error "unknown-tab", "unknown-layer"
    void moveTab(Id tab, std::size_t index);
    /// @copydoc moveTab
    void moveLayer(Id layer, std::size_t index);

    /// Shows or hides a layer.
    /// @throws dp::Error "unknown-layer"
    void setLayerVisible(Id layer, bool visible);

    /// Removes an empty tab or layer from the list; its features must be
    /// gone first. The last tab, and a tab's last layer, stay.
    /// @throws dp::Error "last-tab", "last-layer", "not-empty"
    void removeTab(Id tab);
    /// @copydoc removeTab
    void removeLayer(Id layer);

    /// The features on a layer, or on any layer of a tab.
    std::set<Id> featuresOnLayer(Id layer) const;
    /// @copydoc featuresOnLayer
    std::set<Id> featuresOnTab(Id tab) const;

    /// The active tab: the one new features go to.
    Id activeTab() const { return activeTab_; }

    /// Makes a tab the active one.
    /// @throws dp::Error "unknown-tab"
    void setActiveTab(Id tab);

    /// The current layer of a tab, or of the active tab when given none:
    /// the one new features go on.
    Id currentLayer(Id tab = 0) const;

    /// Makes a layer the current one of its tab.
    /// @throws dp::Error "unknown-layer"
    void setCurrentLayer(Id layer);

    /// Which tab is active and which layer of each tab is current: what
    /// undo and redo put back with the tabs.
    struct Focus {
        Id activeTab = 0;
        std::map<Id, Id> currentLayers; ///< tab -> its current layer
        bool operator==(const Focus &) const = default;
    };
    Focus focus() const { return {activeTab_, currentLayers_}; }
    /// Restores a focus, as far as its tabs and layers still exist.
    void setFocus(const Focus &f);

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

    /// Adds a feature. It gets a new identifier unless it has one, a
    /// generated name unless it has one or is anonymous, and the current
    /// layer of the active tab unless it is on one.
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

    /// Removes every feature, resets the unit, and leaves one tab and
    /// one layer, both named Default.
    void clear();

    // @impl 0f87-6b1c-3f2d-be22
    /// The symbols the drawing's styles use, by key, as SVG: a copy
    /// kept with it, so that it opens where its libraries are not. Only
    /// added to while the drawing is open (undo may still need one);
    /// saved are those in use.
    const std::map<std::string, std::string> &symbols() const
    {
        return symbols_;
    }
    /// Adds a symbol, checked (parseSymbol); one already there stays.
    /// @throws dp::Error "bad-svg"
    void defineSymbol(const std::string &key, const std::string &svg);
    /// The keys of the symbols the features' styles use.
    std::set<std::string> usedSymbols() const;

private:
    void check(const Feature &f) const;
    void release(const std::set<Id> &candidates);
    Tab *tab(Id id);
    Layer *layer(Id id);
    /// Puts the active tab and current layers back on existing ones.
    void settle();

    const Registry *registry_;
    std::string unit_ = kDefaultUnit;
    FeatureMap features_;
    Tabs tabs_;
    Id activeTab_ = 0;
    std::map<Id, Id> currentLayers_; ///< tab -> its current layer
    std::map<std::string, std::string> symbols_;
};

} // namespace dp
