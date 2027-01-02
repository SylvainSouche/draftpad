// A drawing: its features and who depends on whom, its tabs and layers.
#include <dp/Document.h>
#include <dp/Error.h>
#include <dp/Evaluator.h>
#include <dp/FeatureType.h>
#include <dp/Registry.h>
#include <dp/Symbol.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <set>
#include <string_view>

namespace dp {

namespace {

std::string displayName(const std::string &type)
{
    std::string s = type;
    if (!s.empty())
        s[0] = static_cast<char>(std::toupper((unsigned char)s[0]));
    return s;
}

bool isFrameElement(const std::string &v)
{
    return v == "origin" || v == "x-axis" || v == "y-axis";
}

} // namespace

Document::Document(const Registry &registry) : registry_(&registry)
{
    clear();
}

void Document::setUnit(std::string unit)
{
    if (!isLengthUnit(unit))
        throw Error("unknown-unit", "unknown length unit '" + unit + "'");
    unit_ = std::move(unit);
}

const Feature *Document::find(Id id) const
{
    auto it = features_.find(id);
    return it == features_.end() ? nullptr : &it->second;
}

const Feature &Document::get(Id id) const
{
    if (const Feature *f = find(id))
        return *f;
    throw Error("unknown-feature", "no feature " + idToString(id));
}

const Feature *Document::findByName(std::string_view name) const
{
    if (name.empty())
        return nullptr;
    for (const auto &[id, f] : features_)
        if (f.name == name)
            return &f;
    return nullptr;
}

const FeatureType &Document::typeOf(const Feature &f) const
{
    if (const FeatureType *t = registry_->featureType(f.type))
        return *t;
    throw Error("unknown-type", "unknown feature type '" + f.type + "'");
}

void Document::check(const Feature &f) const
{
    const FeatureType &type = typeOf(f);
    type.checkProps(f);
    if (!findLayer(f.layer))
        throw Error("unknown-layer", "no layer " + idToString(f.layer));
    std::size_t expected = type.params(f).size();
    if (f.params.size() != expected)
        throw Error("bad-feature",
                    "a " + f.type + " has " + std::to_string(expected) +
                        " parameters, not " +
                        std::to_string(f.params.size()));
    for (double v : f.params)
        if (!std::isfinite(v))
            throw Error("bad-value", "a parameter is a finite number");
    if (f.anonymous && !f.name.empty())
        throw Error("bad-feature", "an anonymous feature has no name");
    if (!f.anonymous) {
        if (f.name.empty())
            throw Error("bad-feature", "a feature needs a name");
        const Feature *other = findByName(f.name);
        if (other && other->id != f.id)
            throw Error("duplicate-name",
                        "the name '" + f.name + "' is taken");
    }
    for (const Ref &r : f.refs) {
        if (r.id == 0) {
            if (!isFrameElement(r.vertex))
                throw Error("bad-ref", "unknown frame element '" +
                                           r.vertex + "'");
            continue;
        }
        if (r.id == f.id)
            throw Error("cycle", "a feature cannot reference itself");
        const Feature &target = get(r.id);
        if (!r.vertex.empty()) {
            auto names = typeOf(target).vertices(target);
            if (std::find(names.begin(), names.end(), r.vertex) ==
                names.end())
                throw Error("unknown-vertex", "a " + target.type +
                                                  " has no vertex '" +
                                                  r.vertex + "'");
        }
        if (f.id != 0 && dependsOn(r.id, f.id))
            throw Error("cycle", "this reference would make a cycle");
    }
    // @impl 0f87-6b19-72c5-acc8
    for (const Ref &a : f.anchors) {
        if (a.id == f.id)
            throw Error("cycle", "a point cannot be anchored to itself");
        if (a.id != 0)
            get(a.id);
        Shape s = Evaluator(*this).shape(a);
        if (type.shape(f) != Shape::Point)
            throw Error("bad-anchor", "only a point is anchored");
        if (s == Shape::Point && (a.vertex.empty() || a.id == 0))
            throw Error("bad-anchor", "a point is anchored to a curve or "
                                      "a vertex, not to a point");
        if (a.id != 0 && f.id != 0 && dependsOn(a.id, f.id))
            throw Error("cycle", "this anchor would make a cycle");
    }
    type.validate(f, Evaluator(*this));
}

std::string Document::uniqueName(const std::string &type) const
{
    const std::string base = displayName(type);
    // Those that start the same are found once, not for each number: a
    // script makes thousands of features.
    std::set<std::string_view> taken;
    for (const auto &[id, f] : features_)
        if (f.name.starts_with(base))
            taken.insert(f.name);
    for (int n = 1;; ++n)
        if (std::string candidate = base + std::to_string(n);
            !taken.contains(candidate))
            return candidate;
}

Id Document::add(Feature f)
{
    if (f.id == 0)
        f.id = IdGenerator::next();
    if (f.layer == 0)
        f.layer = currentLayer();
    if (features_.count(f.id))
        throw Error("duplicate-id",
                    "identifier already used: " + idToString(f.id));
    if (!f.anonymous && f.name.empty()) {
        typeOf(f); // fail on an unknown type before naming
        f.name = uniqueName(f.type);
    }
    check(f);
    Id id = f.id;
    features_.emplace(id, std::move(f));
    return id;
}

void Document::replace(const Feature &f)
{
    const Feature &old = get(f.id);
    check(f);
    std::set<Id> released;
    for (const Ref &r : old.refs)
        if (r.id != 0)
            released.insert(r.id);
    features_[f.id] = f;
    release(released);
}

void Document::setParams(Id id, const std::vector<double> &params)
{
    auto it = features_.find(id);
    if (it != features_.end())
        it->second.params = params;
}

std::vector<Id> Document::dependents(Id id) const
{
    std::vector<Id> v;
    for (const auto &[fid, f] : features_)
        for (const Ref &r : f.refs)
            if (r.id == id) {
                v.push_back(fid);
                break;
            }
    return v;
}

std::size_t Document::referenceCount(Id id) const
{
    std::size_t n = 0;
    for (const auto &[fid, f] : features_)
        for (const Ref &r : f.refs)
            if (r.id == id)
                ++n;
    return n;
}

bool Document::dependsOn(Id feature, Id other) const
{
    std::vector<Id> stack{feature};
    std::set<Id> seen;
    while (!stack.empty()) {
        Id id = stack.back();
        stack.pop_back();
        if (id == other)
            return true;
        if (!seen.insert(id).second)
            continue;
        if (const Feature *f = find(id)) {
            for (const Ref &r : f->refs)
                if (r.id != 0)
                    stack.push_back(r.id);
            for (const Ref &r : f->anchors)
                if (r.id != 0)
                    stack.push_back(r.id);
        }
    }
    return false;
}

// @impl 0f87-6b19-659a-e014
std::set<Id> Document::deletionOf(const std::set<Id> &requested,
                                  nlohmann::json &conflicts) const
{
    // A feature depending only through anonymous features (a cut, an
    // anonymous point) is a dependent of the deleted feature itself: the
    // anonymous ones go with it, and their dependents are the conflicts.
    // @impl 0f87-6b19-72c5-b1ca
    std::set<Id> ids = requested;
    for (Id id : requested)
        get(id);
    // An anonymous point kept on what is deleted goes with it too,
    // unless that is a guide: removing a guide frees its points.
    // @impl 0f87-6b19-79bc-8614
    auto anchoredTo = [&](Id id) {
        std::vector<Id> v;
        const Feature &target = get(id);
        if (typeOf(target).role(target) == Role::Guide)
            return v;
        for (const auto &[fid, f] : features_)
            for (const Ref &a : f.anchors)
                if (a.id == id && f.anonymous) {
                    v.push_back(fid);
                    break;
                }
        return v;
    };
    for (bool grew = true; grew;) {
        grew = false;
        for (Id id : std::set<Id>(ids)) {
            for (Id d : dependents(id))
                if (const Feature &f = get(d);
                    !ids.count(d) &&
                    (f.anonymous ||
                     (typeOf(f).isPart(f) && f.refs[0].id == id)))
                    grew = ids.insert(d).second || grew;
            for (Id d : anchoredTo(id))
                grew = ids.insert(d).second || grew;
        }
    }
    conflicts = nlohmann::json::array();
    for (Id id : ids)
        for (Id d : dependents(id))
            if (!ids.count(d))
                conflicts.push_back({{"id", idToString(d)},
                                     {"name", get(d).name},
                                     {"type", get(d).type},
                                     {"dependsOn", idToString(id)}});
    return ids;
}

void Document::remove(const std::set<Id> &requested)
{
    nlohmann::json conflicts;
    std::set<Id> ids = deletionOf(requested, conflicts);
    if (!conflicts.empty())
        throw Error("has-dependents",
                    "other features depend on what is deleted",
                    conflicts);
    std::set<Id> released;
    for (Id id : ids) {
        for (const Ref &r : get(id).refs)
            if (r.id != 0 && !ids.count(r.id))
                released.insert(r.id);
    }
    for (Id id : ids)
        features_.erase(id);
    // @impl 0f87-6b19-72c5-acc8
    // Points anchored to what is removed are freed, and stay in place.
    for (auto &[fid, f] : features_)
        std::erase_if(f.anchors,
                      [&](const Ref &r) { return ids.count(r.id) > 0; });
    release(released);
}

// @impl 0f87-6b19-659a-e014
void Document::release(const std::set<Id> &candidates)
{
    std::vector<Id> stack(candidates.begin(), candidates.end());
    while (!stack.empty()) {
        Id id = stack.back();
        stack.pop_back();
        const Feature *f = find(id);
        if (!f || !f->anonymous || typeOf(*f).isPart(*f) ||
            referenceCount(id) != 0)
            continue;
        for (const Ref &r : f->refs)
            if (r.id != 0)
                stack.push_back(r.id);
        features_.erase(id);
    }
}

void Document::restore(Id id, const std::optional<Feature> &f)
{
    if (f)
        features_[id] = *f;
    else
        features_.erase(id);
}

void Document::defineSymbol(const std::string &key, const std::string &svg)
{
    if (symbols_.count(key))
        return;
    parseSymbol(svg);
    symbols_[key] = svg;
}

std::set<std::string> Document::usedSymbols() const
{
    std::set<std::string> keys;
    for (const auto &[id, f] : features_)
        for (const std::string &k : symbolKeys(f.style))
            keys.insert(k);
    return keys;
}

void Document::clear()
{
    features_.clear();
    symbols_.clear();
    unit_ = kDefaultUnit;
    tabs_.clear();
    currentLayers_.clear();
    activeTab_ = 0;
    tabs_.push_back({IdGenerator::next(), kDefaultName,
                     {{IdGenerator::next(), kDefaultName, true}}});
    settle();
}

// --- tabs and layers ------------------------------------------------------

namespace {

void checkName(const std::string &name)
{
    if (name.empty())
        throw Error("bad-name", "a name is not empty");
}

} // namespace

Tab *Document::tab(Id id)
{
    for (Tab &t : tabs_)
        if (t.id == id)
            return &t;
    return nullptr;
}

Layer *Document::layer(Id id)
{
    for (Tab &t : tabs_)
        for (Layer &l : t.layers)
            if (l.id == id)
                return &l;
    return nullptr;
}

const Tab *Document::findTab(Id id) const
{
    return const_cast<Document *>(this)->tab(id);
}

const Layer *Document::findLayer(Id id) const
{
    return const_cast<Document *>(this)->layer(id);
}

const Tab *Document::tabOfLayer(Id id) const
{
    for (const Tab &t : tabs_)
        for (const Layer &l : t.layers)
            if (l.id == id)
                return &t;
    return nullptr;
}

bool Document::visible(const Feature &f) const
{
    const Layer *l = findLayer(f.layer);
    return !l || l->visible;
}

void Document::setTabs(Tabs tabs)
{
    tabs_ = std::move(tabs);
    settle();
}

void Document::settle()
{
    if (tabs_.empty()) // never: but a tab is always there to add to
        tabs_.push_back({IdGenerator::next(), kDefaultName,
                         {{IdGenerator::next(), kDefaultName, true}}});
    for (Tab &t : tabs_)
        if (t.layers.empty())
            t.layers.push_back({IdGenerator::next(), kDefaultName, true});
    if (!findTab(activeTab_))
        activeTab_ = tabs_.front().id;
    for (auto it = currentLayers_.begin(); it != currentLayers_.end();)
        if (!findTab(it->first))
            it = currentLayers_.erase(it);
        else
            ++it;
    for (const Tab &t : tabs_) {
        Id &cur = currentLayers_[t.id];
        const Tab *owner = tabOfLayer(cur);
        if (!owner || owner->id != t.id)
            cur = t.layers.front().id;
    }
}

// @impl 0f87-6b19-f781-c154
Id Document::addTab(std::string name)
{
    if (name.empty())
        for (std::size_t n = tabs_.size() + 1; name.empty(); ++n) {
            std::string candidate = "Tab" + std::to_string(n);
            bool used = false;
            for (const Tab &t : tabs_)
                used = used || t.name == candidate;
            if (!used)
                name = candidate;
        }
    for (const Tab &t : tabs_)
        if (t.name == name)
            throw Error("duplicate-name", "a tab is already named " + name);
    Tab t{IdGenerator::next(), name,
          {{IdGenerator::next(), kDefaultName, true}}};
    tabs_.push_back(t);
    settle();
    return t.id;
}

// @impl 0f87-6b19-f781-c154
Id Document::addLayer(Id tabId, std::string name)
{
    Tab *t = tab(tabId);
    if (!t)
        throw Error("unknown-tab", "no tab " + idToString(tabId));
    auto used = [&](const std::string &n) {
        for (const Layer &l : t->layers)
            if (l.name == n)
                return true;
        return false;
    };
    if (name.empty())
        for (std::size_t n = t->layers.size() + 1; name.empty(); ++n)
            if (!used("Layer" + std::to_string(n)))
                name = "Layer" + std::to_string(n);
    if (used(name))
        throw Error("duplicate-name",
                    "a layer of " + t->name + " is already named " + name);
    Layer l{IdGenerator::next(), name, true};
    t->layers.insert(t->layers.begin(), l);
    return l.id;
}

void Document::renameTab(Id id, std::string name)
{
    checkName(name);
    Tab *t = tab(id);
    if (!t)
        throw Error("unknown-tab", "no tab " + idToString(id));
    for (const Tab &o : tabs_)
        if (o.id != id && o.name == name)
            throw Error("duplicate-name", "a tab is already named " + name);
    t->name = std::move(name);
}

void Document::renameLayer(Id id, std::string name)
{
    checkName(name);
    Layer *l = layer(id);
    if (!l)
        throw Error("unknown-layer", "no layer " + idToString(id));
    for (const Layer &o : tabOfLayer(id)->layers)
        if (o.id != id && o.name == name)
            throw Error("duplicate-name",
                        "a layer of this tab is already named " + name);
    l->name = std::move(name);
}

namespace {

template <class T>
void moveTo(std::vector<T> &v, Id id, std::size_t index)
{
    auto it = std::find_if(v.begin(), v.end(),
                           [&](const T &x) { return x.id == id; });
    T x = *it;
    v.erase(it);
    v.insert(v.begin() + std::min(index, v.size()), x);
}

} // namespace

void Document::moveTab(Id id, std::size_t index)
{
    if (!tab(id))
        throw Error("unknown-tab", "no tab " + idToString(id));
    moveTo(tabs_, id, index);
}

void Document::moveLayer(Id id, std::size_t index)
{
    if (!layer(id))
        throw Error("unknown-layer", "no layer " + idToString(id));
    moveTo(tab(tabOfLayer(id)->id)->layers, id, index);
}

void Document::setLayerVisible(Id id, bool visible)
{
    Layer *l = layer(id);
    if (!l)
        throw Error("unknown-layer", "no layer " + idToString(id));
    l->visible = visible;
}

// @impl 0f87-6b19-f781-c154
void Document::removeTab(Id id)
{
    if (!tab(id))
        throw Error("unknown-tab", "no tab " + idToString(id));
    if (tabs_.size() == 1)
        throw Error("last-tab", "a drawing keeps at least one tab");
    if (!featuresOnTab(id).empty())
        throw Error("not-empty", "the tab still has features");
    std::erase_if(tabs_, [&](const Tab &t) { return t.id == id; });
    settle();
}

void Document::removeLayer(Id id)
{
    const Tab *t = tabOfLayer(id);
    if (!t)
        throw Error("unknown-layer", "no layer " + idToString(id));
    if (t->layers.size() == 1)
        throw Error("last-layer", "a tab keeps at least one layer");
    if (!featuresOnLayer(id).empty())
        throw Error("not-empty", "the layer still has features");
    std::erase_if(tab(t->id)->layers,
                  [&](const Layer &l) { return l.id == id; });
    settle();
}

std::set<Id> Document::featuresOnLayer(Id id) const
{
    std::set<Id> ids;
    for (const auto &[fid, f] : features_)
        if (f.layer == id)
            ids.insert(fid);
    return ids;
}

std::set<Id> Document::featuresOnTab(Id id) const
{
    std::set<Id> ids;
    if (const Tab *t = findTab(id))
        for (const Layer &l : t->layers)
            ids.merge(featuresOnLayer(l.id));
    return ids;
}

void Document::setActiveTab(Id id)
{
    if (!tab(id))
        throw Error("unknown-tab", "no tab " + idToString(id));
    activeTab_ = id;
}

Id Document::currentLayer(Id tabId) const
{
    auto it = currentLayers_.find(tabId ? tabId : activeTab_);
    return it == currentLayers_.end() ? 0 : it->second;
}

void Document::setFocus(const Focus &f)
{
    if (findTab(f.activeTab))
        activeTab_ = f.activeTab;
    for (const auto &[tab, layer] : f.currentLayers) {
        const Tab *owner = tabOfLayer(layer);
        if (owner && owner->id == tab)
            currentLayers_[tab] = layer;
    }
}

void Document::setCurrentLayer(Id id)
{
    const Tab *t = tabOfLayer(id);
    if (!t)
        throw Error("unknown-layer", "no layer " + idToString(id));
    currentLayers_[t->id] = id;
}

} // namespace dp
