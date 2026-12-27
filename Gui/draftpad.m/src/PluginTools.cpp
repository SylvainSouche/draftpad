// The plugins' tools: constraints and annotations made from clicks, as
// tools.list describes them.
#include "ToolController.h"

#include <algorithm>

using json = nlohmann::json;

const json &ToolController::forms() const
{
    // A reference into the tool, never into a copy: exactForm() returns
    // a pointer to one of these.
    static const json none = json::array();
    auto it = plugin_.find("forms");
    return it != plugin_.end() && it->is_array() ? *it : none;
}

std::vector<std::string> ToolController::nextKinds() const
{
    // The kinds the forms still taking more inputs want next.
    std::vector<std::string> next;
    for (const json &form : forms()) {
        const json &in = form["inputs"];
        if (in.size() <= now_.picked.size())
            continue;
        bool prefix = true;
        for (std::size_t i = 0; i < now_.picked.size(); ++i)
            prefix = prefix && in[i] == now_.picked[i].kind;
        std::string k = in[now_.picked.size()];
        if (prefix && std::find(next.begin(), next.end(), k) == next.end())
            next.push_back(k);
    }
    return next;
}

const json *ToolController::exactForm() const
{
    for (const json &form : forms()) {
        const json &in = form["inputs"];
        if (in.size() != now_.picked.size())
            continue;
        bool same = true;
        for (std::size_t i = 0; i < now_.picked.size(); ++i)
            same = same && in[i] == now_.picked[i].kind;
        if (same)
            return &form;
    }
    return nullptr;
}

// @impl 0f87-6b19-b5f8-84b4
std::optional<ToolPick> ToolController::pick(QPointF screen)
{
    look(screen);
    std::vector<std::string> next = nextKinds();
    auto wants = [&](const std::string &k) {
        return std::find(next.begin(), next.end(), k) != next.end();
    };
    // A point where there is one, a vertex or a crossing comes first;
    // but a vertex gives way to its own feature when the tool takes it
    // (a click on the middle of a line is a click on the line).
    const Candidate &c = under_.candidates.front();
    bool yields = false;
    if (c.kind == Candidate::Kind::Vertex && c.input.is_object())
        if (const Shape *f = core_.shape(c.input.value("feature", "")))
            for (const std::string &k : f->inputKinds())
                yields = yields || (k != "point" && k != "feature" &&
                                    wants(k));
    if (wants("point") && c.dof == 0 && !yields) {
        std::string id = c.kind == Candidate::Kind::Point && c.input.is_string()
                             ? c.input.get<std::string>()
                             : std::string();
        return ToolPick{"point", c.input, c.at, id};
    }
    // @impl 0f87-6b19-e19a-543b
    // The frame, on the overlay or the origin reference: the origin
    // for a point, an axis for a line.
    if (std::string id = frameAt(screen); !id.empty()) {
        const Shape *f = core_.shape(id);
        for (const std::string &k : f->inputKinds())
            if (wants(k))
                return ToolPick{k, Core::refOf(id), f->a, id};
        return std::nullopt;
    }
    // Then the nearest feature of a kind the tool takes.
    for (const std::string &id : under_.features) {
        const Shape *s = core_.shape(id);
        if (!s)
            continue;
        bool taken = false;
        for (const ToolPick &k : now_.picked)
            taken = taken || k.id == id;
        if (taken)
            continue;
        for (const std::string &k : s->inputKinds())
            if (wants(k))
                return ToolPick{k, id, port_.toWorld(screen), id};
    }
    return std::nullopt;
}

void ToolController::clickPlugin(QPointF screen)
{
    auto nothing = [this] {
        emit prompt(tr("Nothing here that %1 takes")
                        .arg(QString::fromStdString(
                            plugin_.value("label", ""))));
    };
    auto place = [this] {
        now_.placing = true;
        updatePrompt();
        emit changed();
    };
    if (now_.placing) {
        makePlugin(leaderAt(screen));
        return;
    }
    const std::optional<ToolPick> k = pick(screen);
    if (plugin_.value("text", false) && now_.picked.empty()) {
        // A text: on a feature, a leader to it; elsewhere, free.
        if (k) {
            now_.picked.push_back(*k);
            place();
        } else {
            makePlugin(port_.toWorld(screen));
        }
        return;
    }
    if (!k) {
        nothing();
        return;
    }
    now_.picked.push_back(*k);
    if (exactForm()) {
        if (plugin_.value("leader", false))
            place();
        else
            makePlugin(std::nullopt);
        return;
    }
    if (nextKinds().empty()) { // no form goes on from here
        now_.picked.pop_back();
        nothing();
        return;
    }
    updatePrompt();
    emit changed();
}

void ToolController::makePlugin(std::optional<QPointF> at)
{
    const json *form = exactForm();
    if (!form) {
        finish();
        return;
    }
    json props = form->value("props", json::object());
    if (plugin_.value("text", false)) {
        const std::optional<QString> text =
            askText ? askText() : std::nullopt;
        if (!text || text->isEmpty()) {
            finish();
            return;
        }
        props["text"] = text->toStdString();
        if (at)
            props["position"] = {at->x(), at->y()};
    } else if (at) {
        props["leader"] = {at->x(), at->y()};
    }
    json refs = json::array();
    for (const ToolPick &k : now_.picked)
        refs.push_back(k.value);
    core_.run("feature.create",
              {{"type", (*form)["type"]}, {"refs", refs}, {"props", props}});
    finish();
}
