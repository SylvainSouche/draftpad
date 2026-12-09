#include <dp/Document.h>
#include <dp/Error.h>
#include <dp/Evaluator.h>
#include <dp/FeatureType.h>
#include <dp/Registry.h>

#include <algorithm>
#include <cctype>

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

Document::Document(const Registry &registry) : registry_(&registry) {}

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
    std::size_t expected = type.params(f).size();
    if (f.params.size() != expected)
        throw Error("bad-feature",
                    "a " + f.type + " has " + std::to_string(expected) +
                        " parameters, not " +
                        std::to_string(f.params.size()));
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
    std::string base = displayName(type);
    for (int n = 1;; ++n) {
        std::string candidate = base + std::to_string(n);
        if (!findByName(candidate))
            return candidate;
    }
}

Id Document::add(Feature f)
{
    if (f.id == 0)
        f.id = IdGenerator::next();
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
                if (!ids.count(d) && get(d).anonymous)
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
        if (!f || !f->anonymous || referenceCount(id) != 0)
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

void Document::clear()
{
    features_.clear();
    unit_ = kDefaultUnit;
}

} // namespace dp
