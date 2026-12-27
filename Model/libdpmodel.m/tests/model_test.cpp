// Unit tests of the core library, with a minimal feature type of their
// own: the real types come from plugins, tested in their framework.
#include <atf-c++.hpp>

#include <dp/Document.h>
#include <dp/DrawingFile.h>
#include <dp/Error.h>
#include <dp/Evaluator.h>
#include <dp/Journal.h>
#include <dp/LocalServer.h>
#include <dp/Plugin.h>
#include <dp/Registry.h>
#include <dp/Relay.h>
#include <dp/RpcServer.h>
#include <dp/Schema.h>
#include <dp/Script.h>
#include <dp/Serializer.h>
#include <dp/Session.h>
#include <dp/Symbol.h>
#include <dp/Units.h>
#include <dp/testing/Documented.h>

#include <algorithm>
#include <clocale>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <map>
#include <sstream>
#include <thread>

#ifndef _WIN32 // the local socket: POSIX only for now
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#endif
#include <fstream>
#include <set>

using namespace dp;

namespace {

/// A point with x, y.
class TestPoint : public FeatureType {
public:
    std::string name() const override { return "pt"; }
    std::string description() const override { return "test point"; }
    Role role(const Feature &) const override { return Role::Geometry; }
    std::vector<ParamSpec> params(const Feature &) const override
    {
        return {{"x", ValueKind::Length}, {"y", ValueKind::Length}};
    }
    Shape shape(const Feature &) const override { return Shape::Point; }
    Vec2 point(const Feature &f, const Evaluator &) const override
    {
        return {f.params[0], f.params[1]};
    }
};

/// Links any number of features; puts its first point at x = value.
class TestLink : public FeatureType {
public:
    std::string name() const override { return "link"; }
    std::string description() const override { return "test link"; }
    Role role(const Feature &) const override
    {
        return Role::Constraint;
    }
    std::vector<ParamSpec> params(const Feature &) const override
    {
        return {};
    }
    int equationCount(const Feature &f,
                      const Evaluator &) const override
    {
        return f.props.contains("value") ? 1 : 0;
    }
    void residuals(const Feature &f, const Evaluator &ev,
                   double *out) const override
    {
        out[0] = ev.point(f.refs[0]).x - f.props["value"].get<double>();
    }
};

void registerTestTypes(Registry *r)
{
    r->addFeatureType(std::make_unique<TestPoint>());
    r->addFeatureType(std::make_unique<TestLink>());
}

std::unique_ptr<Registry> makeRegistry()
{
    auto r = std::make_unique<Registry>();
    registerTestTypes(r.get());
    registerCoreCommands(*r);
    return r;
}

Feature point(double x, double y, bool anonymous = false)
{
    Feature f;
    f.type = "pt";
    f.anonymous = anonymous;
    f.params = {x, y};
    return f;
}

Feature link(std::vector<Id> ids)
{
    Feature f;
    f.type = "link";
    for (Id id : ids)
        f.refs.push_back(Ref{id, {}});
    return f;
}

template <typename F> std::string errorCode(F f)
{
    try {
        f();
    } catch (const Error &e) {
        return e.code();
    }
    return "none";
}

} // namespace

ATF_TEST_CASE_WITHOUT_HEAD(ids_unique_and_ordered);
ATF_TEST_CASE_BODY(ids_unique_and_ordered)
{
    Id last = 0;
    std::set<Id> seen;
    for (int i = 0; i < 10000; ++i) {
        Id id = IdGenerator::next();
        ATF_REQUIRE(id > last);
        ATF_REQUIRE(seen.insert(id).second);
        last = id;
    }
    ATF_REQUIRE_EQ(idFromString(idToString(last)), last);
    ATF_REQUIRE_EQ(errorCode([] { idFromString("12a"); }), "bad-id");
    ATF_REQUIRE_EQ(errorCode([] { idFromString(""); }), "bad-id");
}

ATF_TEST_CASE_WITHOUT_HEAD(units);
ATF_TEST_CASE_BODY(units)
{
    ATF_REQUIRE_EQ(parseValue("12", ValueKind::Length, "mm"), 12.0);
    ATF_REQUIRE_EQ(parseValue("2 cm", ValueKind::Length, "mm"), 20.0);
    ATF_REQUIRE_EQ(parseValue("1in", ValueKind::Length, "mm"), 25.4);
    ATF_REQUIRE_EQ(parseValue("10 mm", ValueKind::Length, "cm"), 1.0);
    ATF_REQUIRE_EQ(parseValue("30 deg", ValueKind::Angle, "mm"), 30.0);
    ATF_REQUIRE(std::abs(parseValue("3.14159265358979 rad",
                                    ValueKind::Angle, "mm") -
                         180) < 1e-9);
    ATF_REQUIRE_EQ(errorCode([] {
                       parseValue("3 parsecs", ValueKind::Length, "mm");
                   }),
                   "unknown-unit");
    ATF_REQUIRE_EQ(errorCode([] {
                       parseValue("abc", ValueKind::Length, "mm");
                   }),
                   "bad-value");
    ATF_REQUIRE_EQ(errorCode([] {
                       parseValue("2 cm", ValueKind::Scalar, "mm");
                   }),
                   "bad-value");
}

ATF_TEST_CASE_WITHOUT_HEAD(document_names_and_refs);
ATF_TEST_CASE_BODY(document_names_and_refs)
{
    auto reg = makeRegistry();
    Document doc(*reg);
    Id a = doc.add(point(0, 0));
    Id b = doc.add(point(1, 0));
    ATF_REQUIRE_EQ(doc.get(a).name, "Pt1");
    ATF_REQUIRE_EQ(doc.get(b).name, "Pt2");
    Feature dup = point(2, 2);
    dup.name = "Pt1";
    ATF_REQUIRE_EQ(errorCode([&] { doc.add(dup); }), "duplicate-name");
    ATF_REQUIRE_EQ(errorCode([&] { doc.add(link({12345})); }),
                   "unknown-feature");
    Feature bad = point(0, 0);
    bad.params.pop_back();
    ATF_REQUIRE_EQ(errorCode([&] { doc.add(bad); }), "bad-feature");
    Id l = doc.add(link({a, b}));
    ATF_REQUIRE(doc.dependsOn(l, a));
    ATF_REQUIRE(!doc.dependsOn(a, l));
    // A reference back to a dependent would make a cycle.
    Feature cyc = doc.get(a);
    cyc.refs.push_back(Ref{l, {}});
    ATF_REQUIRE_EQ(errorCode([&] { doc.replace(cyc); }), "cycle");
}

ATF_TEST_CASE_WITHOUT_HEAD(delete_reports_dependents);
ATF_TEST_CASE_BODY(delete_reports_dependents)
{
    auto reg = makeRegistry();
    Document doc(*reg);
    Id a = doc.add(point(0, 0));
    Id l = doc.add(link({a}));
    try {
        doc.remove({a});
        ATF_FAIL("deleted a feature that has dependents");
    } catch (const Error &e) {
        ATF_REQUIRE_EQ(e.code(), "has-dependents");
        ATF_REQUIRE_EQ(e.data().size(), 1u);
        ATF_REQUIRE_EQ(e.data()[0]["id"], idToString(l));
    }
    doc.remove({a, l});
    ATF_REQUIRE(doc.features().empty());
}

ATF_TEST_CASE_WITHOUT_HEAD(anonymous_points_shared);
ATF_TEST_CASE_BODY(anonymous_points_shared)
{
    auto reg = makeRegistry();
    Document doc(*reg);
    Id p = doc.add(point(0, 0, true));
    ATF_REQUIRE(doc.get(p).name.empty());
    Id l1 = doc.add(link({p}));
    Id l2 = doc.add(link({p}));
    ATF_REQUIRE_EQ(doc.referenceCount(p), 2u);
    doc.remove({l1});
    ATF_REQUIRE(doc.find(p) != nullptr); // still referenced by l2
    // Editing l2 away from the point releases it: it is destroyed.
    Id q = doc.add(point(5, 5));
    Feature f = doc.get(l2);
    f.refs = {Ref{q, {}}};
    doc.replace(f);
    ATF_REQUIRE(doc.find(p) == nullptr);
    ATF_REQUIRE(doc.find(q) != nullptr); // named points are kept
}

ATF_TEST_CASE_WITHOUT_HEAD(journal_undo_redo);
ATF_TEST_CASE_BODY(journal_undo_redo)
{
    auto reg = makeRegistry();
    Session s(*reg);
    s.execute("feature.create", {{"type", "pt"}, {"params", {1, 2}}});
    s.execute("feature.set", {{"id", "Pt1"}, {"params", {3, 4}}});
    ATF_REQUIRE_EQ(s.document().findByName("Pt1")->params[0], 3.0);
    s.execute("edit.undo", nullptr);
    ATF_REQUIRE_EQ(s.document().findByName("Pt1")->params[0], 1.0);
    s.execute("edit.undo", nullptr);
    ATF_REQUIRE(s.document().features().empty());
    ATF_REQUIRE_EQ(errorCode([&] { s.execute("edit.undo", nullptr); }),
                   "nothing-to-undo");
    s.execute("edit.redo", nullptr);
    s.execute("edit.redo", nullptr);
    ATF_REQUIRE_EQ(s.document().findByName("Pt1")->params[0], 3.0);
    // A failing command leaves no trace.
    ATF_REQUIRE_EQ(errorCode([&] {
                       s.execute("feature.create",
                                 {{"type", "link"}, {"refs", {"Nope"}}});
                   }),
                   "unknown-feature");
    ATF_REQUIRE_EQ(s.document().features().size(), 1u);
}

ATF_TEST_CASE_WITHOUT_HEAD(solver_moves_and_reports);
ATF_TEST_CASE_BODY(solver_moves_and_reports)
{
    auto reg = makeRegistry();
    Session s(*reg);
    s.execute("feature.create", {{"type", "pt"}, {"params", {1, 2}}});
    s.execute("feature.create",
              {{"type", "link"}, {"refs", {"Pt1"}}, {"props",
                                                     {{"value", 7}}}});
    const Feature *p = s.document().findByName("Pt1");
    ATF_REQUIRE(std::abs(p->params[0] - 7) < 1e-9);
    ATF_REQUIRE_EQ(p->params[1], 2.0); // the minimum-norm step
    ATF_REQUIRE_EQ(s.lastSolve().dof, 1);
    // A second, conflicting link cannot be satisfied: nothing moves.
    s.execute("feature.create",
              {{"type", "link"}, {"refs", {"Pt1"}}, {"props",
                                                     {{"value", 9}}}});
    ATF_REQUIRE(!s.lastSolve().converged);
    ATF_REQUIRE_EQ(s.lastSolve().overConstraints.size(), 2u);
    // Looked up again: a command may replace the feature it was.
    p = s.document().findByName("Pt1");
    ATF_REQUIRE(std::abs(p->params[0] - 7) < 1e-9);
}

ATF_TEST_CASE_WITHOUT_HEAD(serializer_roundtrip);
ATF_TEST_CASE_BODY(serializer_roundtrip)
{
    auto reg = makeRegistry();
    Document doc(*reg);
    doc.setUnit("cm");
    Id a = doc.add(point(1.5, -2));
    doc.add(point(0, 0, true));
    doc.add(link({a}));
    nlohmann::json j = documentToJson(doc);
    ATF_REQUIRE_EQ(j["schema_version"], kSchemaVersion);
    ATF_REQUIRE(j["features"][0]["id"].is_string());
    Document copy(*reg);
    documentFromJson(copy, j);
    ATF_REQUIRE(copy.features() == doc.features());
    ATF_REQUIRE_EQ(copy.unit(), "cm");
    j["schema_version"] = kSchemaVersion + 1;
    ATF_REQUIRE_EQ(errorCode([&] { documentFromJson(copy, j); }),
                   "unsupported-schema");
}

ATF_TEST_CASE_WITHOUT_HEAD(file_lock_and_change);
ATF_TEST_CASE_BODY(file_lock_and_change)
{
    auto first = DrawingFile::create("drawing.json");
    first->write({{"format", "draftpad"}}, false);
    ATF_REQUIRE_EQ(errorCode([] { DrawingFile::open("drawing.json",
                                                    false); }),
                   "file-in-use");
    auto reader = DrawingFile::open("drawing.json", true);
    ATF_REQUIRE_EQ(reader->read()["format"], "draftpad");
    ATF_REQUIRE_EQ(errorCode([&] { reader->write({}, true); }),
                   "read-only");
    {
        std::ofstream other("drawing.json", std::ios::app);
        other << "\n\n";
    }
    ATF_REQUIRE(first->changedOnDisk());
    ATF_REQUIRE_EQ(errorCode([&] { first->write({}, false); }),
                   "file-changed");
    first->write({{"format", "draftpad"}}, true);
    ATF_REQUIRE(!first->changedOnDisk());
    first.reset(); // releases the lock
    ATF_REQUIRE(DrawingFile::open("drawing.json", false) != nullptr);
}

ATF_TEST_CASE_WITHOUT_HEAD(plugin_abi_check);
ATF_TEST_CASE_BODY(plugin_abi_check)
{
    Registry reg;
    DpPluginInfo good = {DP_PLUGIN_API_VERSION, DP_ABI_FINGERPRINT,
                         "test", "1", registerTestTypes};
    ATF_REQUIRE_EQ(PluginLoader::mismatch(good), "");
    DpPluginInfo oldApi = good;
    oldApi.apiVersion = DP_PLUGIN_API_VERSION + 1;
    ATF_REQUIRE(!PluginLoader::registerPlugin(oldApi, reg).loaded);
    DpPluginInfo otherAbi = good;
    otherAbi.abi = "gcc 3.4; libstdc++; c++98";
    PluginLoadResult r = PluginLoader::registerPlugin(otherAbi, reg);
    ATF_REQUIRE(!r.loaded);
    ATF_REQUIRE(r.error.find("ABI") != std::string::npos);
    ATF_REQUIRE(reg.featureType("pt") == nullptr);
    ATF_REQUIRE(PluginLoader::registerPlugin(good, reg).loaded);
    ATF_REQUIRE(reg.featureType("pt") != nullptr);
    PluginLoadResult missing = PluginLoader::load("nowhere.dylib", reg);
    ATF_REQUIRE(!missing.loaded);
}

ATF_TEST_CASE_WITHOUT_HEAD(rpc_and_mcp);
ATF_TEST_CASE_BODY(rpc_and_mcp)
{
    auto reg = makeRegistry();
    Session s(*reg);
    RpcServer server(s);
    using nlohmann::json;
    json init = json::parse(server.handle(
        R"({"jsonrpc":"2.0","id":1,"method":"initialize"})"));
    ATF_REQUIRE(init["result"].contains("protocolVersion"));
    ATF_REQUIRE_EQ(server.handle(
                       R"({"jsonrpc":"2.0","method":"notifications/x"})"),
                   "");
    json tools = json::parse(server.handle(
        R"({"jsonrpc":"2.0","id":2,"method":"tools/list"})"));
    bool found = false;
    for (const json &t : tools["result"]["tools"])
        found = found || t["name"] == "feature_create";
    ATF_REQUIRE(found);
    json call = json::parse(server.handle(
        R"({"jsonrpc":"2.0","id":3,"method":"tools/call","params":)"
        R"({"name":"feature_create","arguments":)"
        R"({"type":"pt","params":[1,2]}}})"));
    ATF_REQUIRE_EQ(call["result"]["isError"], false);
    json err = json::parse(server.handle(
        R"({"jsonrpc":"2.0","id":4,"method":"feature.get",)"
        R"("params":{"id":"Nope"}})"));
    ATF_REQUIRE_EQ(err["error"]["data"]["code"], "unknown-feature");
    json none = json::parse(server.handle(
        R"({"jsonrpc":"2.0","id":5,"method":"no.such"})"));
    ATF_REQUIRE_EQ(none["error"]["code"], -32601);
    json bad = json::parse(server.handle("{not json"));
    ATF_REQUIRE_EQ(bad["error"]["code"], -32700);
}

using json = nlohmann::json;

/// An answer of a server to a request, given as JSON.
json asked(RpcServer &server, const json &request)
{
    return json::parse(server.handle(request.dump()));
}

/// The answer to a method, called with an id.
json asked(RpcServer &server, const char *method, const json &params)
{
    return asked(server, {{"jsonrpc", "2.0"},
                          {"id", 7},
                          {"method", method},
                          {"params", params}});
}

ATF_TEST_CASE_WITHOUT_HEAD(rpc_wrong_requests);
ATF_TEST_CASE_BODY(rpc_wrong_requests)
{
    auto reg = makeRegistry();
    Session s(*reg);
    RpcServer server(s);
    // Valid JSON that is no request is answered, and ends nothing.
    for (const char *line : {"[]", "5", "null", "\"x\"", "{}",
                             R"([{"jsonrpc":"2.0","id":1,"method":"ping"}])",
                             R"({"id":1,"method":5})"}) {
        const json r = json::parse(server.handle(line));
        ATF_REQUIRE_EQ(r["error"]["code"], -32600);
    }
    ATF_REQUIRE_EQ(asked(server, "ping", json::object())["id"], 7);
    // Params that are no object, or of the wrong type.
    json r = asked(server, "feature.get", json::array({1}));
    ATF_REQUIRE_EQ(r["error"]["data"]["code"], "bad-params");
    r = asked(server, "tab.create", {{"name", 5}});
    ATF_REQUIRE_EQ(r["error"]["code"], -32602);
    // A notification is never answered, whatever comes of it.
    ATF_REQUIRE_EQ(server.handle(R"({"method":"feature.get"})"), "");
    // A command is called with the parameters it has.
    r = asked(server, "feature.list", {{"tpye", "pt"}});
    ATF_REQUIRE_EQ(r["error"]["data"]["code"], "bad-params");
    const std::string why = r["error"]["message"];
    ATF_REQUIRE(why.find("'tpye'") != std::string::npos);
    ATF_REQUIRE(why.find("role, type") != std::string::npos);
    r = asked(server, "feature.get", json::object());
    ATF_REQUIRE_EQ(r["error"]["data"]["code"], "bad-params");
}

ATF_TEST_CASE_WITHOUT_HEAD(mcp_protocol);
ATF_TEST_CASE_BODY(mcp_protocol)
{
    auto reg = makeRegistry();
    Session s(*reg);
    RpcServer server(s);
    // The version asked for, when it is known; else the latest.
    auto version = [&](const json &params) {
        return asked(server, "initialize",
                     params)["result"]["protocolVersion"];
    };
    ATF_REQUIRE_EQ(version({{"protocolVersion", "2024-11-05"}}),
                   "2024-11-05");
    ATF_REQUIRE_EQ(version({{"protocolVersion", "1999-01-01"}}),
                   "2025-06-18");
    json r = asked(server, "initialize", json::object())["result"];
    ATF_REQUIRE(!r["instructions"].get<std::string>().empty());
    ATF_REQUIRE(r["capabilities"].contains("resources"));
    // The drawing, as its file has it.
    s.execute("feature.create", {{"type", "pt"}, {"name", "Here"}});
    r = asked(server, "resources/list", json::object())["result"];
    ATF_REQUIRE_EQ(r["resources"].size(), 2u);
    r = asked(server, "resources/read", {{"uri", "draftpad://drawing"}});
    const std::string text = r["result"]["contents"][0]["text"];
    ATF_REQUIRE(text.find("\"Here\"") != std::string::npos);
    ATF_REQUIRE(json::parse(text).is_object());
    r = asked(server, "resources/read", {{"uri", "draftpad://types"}});
    ATF_REQUIRE(r.contains("result"));
    r = asked(server, "resources/read", {{"uri", "draftpad://nothing"}});
    ATF_REQUIRE_EQ(r["error"]["code"], -32002);
    // Tool calls that are wrong: the request, or what the tool did.
    ATF_REQUIRE_EQ(asked(server, "tools/call",
                         json::object())["error"]["code"], -32602);
    r = asked(server, "tools/call", {{"name", "no_such"}});
    ATF_REQUIRE_EQ(r["error"]["code"], -32602);
    r = asked(server, "tools/call",
              {{"name", "tab_create"}, {"arguments", {{"name", 5}}}});
    ATF_REQUIRE_EQ(r["result"]["isError"], true);
    r = asked(server, "tools/call",
              {{"name", "feature_get"}, {"arguments", {{"id", "No"}}}});
    ATF_REQUIRE_EQ(r["result"]["isError"], true);
}

ATF_TEST_CASE_WITHOUT_HEAD(mcp_images);
ATF_TEST_CASE_BODY(mcp_images)
{
    // A result with a picture gives it as one, apart from the rest.
    auto reg = makeRegistry();
    reg->addCommand("test.picture", "A picture", schema::object(),
                    Access::Reads, [](Session &, const json &) {
                        return json{{"wide", 2},
                                    {"image",
                                     {{"mimeType", "image/png"},
                                      {"data", "AAAA"}}}};
                    });
    Session s(*reg);
    RpcServer server(s);
    const json r = asked(server, "tools/call", {{"name", "test_picture"}});
    const json &content = r["result"]["content"];
    ATF_REQUIRE_EQ(content.size(), 2u);
    ATF_REQUIRE_EQ(content[0]["type"], "image");
    ATF_REQUIRE_EQ(content[0]["data"], "AAAA");
    ATF_REQUIRE(r["result"]["structuredContent"] == json({{"wide", 2}}));
}

ATF_TEST_CASE_WITHOUT_HEAD(commands_documented);
ATF_TEST_CASE_BODY(commands_documented)
{
    // Every command says what it does, and what each parameter is; what
    // clients are told of it agrees with what it does.
    auto reg = makeRegistry();
    Session s(*reg);
    RpcServer server(s);
    std::map<std::string, json> tools;
    const json list = asked(server, "tools/list", json::object());
    for (const json &t : list["result"]["tools"])
        tools[t["name"]] = t;
    for (const Command *c : reg->commands()) {
        ATF_REQUIRE_EQ(dp::testing::undocumented(*c), "");
        std::string name = c->name();
        std::replace(name.begin(), name.end(), '.', '_');
        const json &hints = tools.at(name)["annotations"];
        ATF_REQUIRE_EQ(hints["readOnlyHint"].get<bool>(),
                       c->access() == Access::Reads);
        ATF_REQUIRE(!(hints["readOnlyHint"].get<bool>() &&
                      c->changesDrawing()));
    }
    ATF_REQUIRE_EQ(tools["feature_delete"]["annotations"]["destructiveHint"],
                   true);
    ATF_REQUIRE_EQ(tools["feature_create"]["annotations"]["destructiveHint"],
                   false);
}

ATF_TEST_CASE_WITHOUT_HEAD(leases_and_branches);
ATF_TEST_CASE_BODY(leases_and_branches)
{
    auto reg = makeRegistry();
    Session s(*reg);
    double t = 0;
    s.setClock([&] { return t; });
    s.leaseConfig() = {10, 1};
    ClientId gui = s.connect(), agent = s.connect();
    auto run = [&](ClientId c, const char *cmd, json p = json::object()) {
        return s.execute(cmd, p, c);
    };
    auto code = [&](ClientId c, const char *cmd, json p = json::object()) {
        return errorCode([&] { run(c, cmd, p); });
    };
    auto count = [&](ClientId c) {
        return run(c, "document.info")["features"].get<std::size_t>();
    };
    // The GUI user takes the free lease on the fly, first class: each
    // change is committed.
    run(gui, "feature.create", {{"type", "pt"}, {"params", {1, 2}}});
    ATF_REQUIRE_EQ(s.version(), 1u);
    ATF_REQUIRE_EQ(count(agent), 1u); // anyone reads the last commit
    ATF_REQUIRE_EQ(code(agent, "feature.create", {{"type", "pt"}}),
                   "no-lease");
    ATF_REQUIRE_EQ(code(agent, "edit.undo"), "no-lease");
    json r = run(agent, "lease.request", {{"class", "servant"}});
    ATF_REQUIRE(r["granted"] == false);
    ATF_REQUIRE(r["waiting"] == json::array({agent}));
    run(gui, "lease.extend");
    ATF_REQUIRE_EQ(code(gui, "lease.extend"), "extension-refused");
    run(gui, "lease.release");
    r = run(agent, "lease.status");
    ATF_REQUIRE(r["lease"]["mine"] == true);
    ATF_REQUIRE(r["lease"]["class"] == "servant");

    // The servant works on its branch, seen only by it.
    run(agent, "feature.create", {{"type", "pt"}, {"params", {5, 5}}});
    run(agent, "feature.set", {{"id", "Pt1"}, {"params", {9, 9}}});
    ATF_REQUIRE_EQ(count(agent), 2u);
    ATF_REQUIRE_EQ(count(gui), 1u);
    ATF_REQUIRE_EQ(s.mainDocument().findByName("Pt1")->params[0], 1.0);
    ATF_REQUIRE_EQ(s.version(), 1u);
    ATF_REQUIRE_EQ(code(gui, "feature.create", {{"type", "pt"}}),
                   "no-lease");
    // Undo goes through its own changes, then committed ones (negative
    // operations); redo comes back the same way.
    run(agent, "edit.undo");
    run(agent, "edit.undo");
    ATF_REQUIRE_EQ(count(agent), 1u);
    run(agent, "edit.undo"); // the GUI's committed creation
    ATF_REQUIRE_EQ(count(agent), 0u);
    ATF_REQUIRE_EQ(count(gui), 1u);
    ATF_REQUIRE_EQ(code(agent, "edit.undo"), "nothing-to-undo");
    run(agent, "edit.redo");
    run(agent, "edit.redo");
    ATF_REQUIRE_EQ(count(agent), 2u);
    // Committing publishes the branch.
    r = run(agent, "lease.commit");
    ATF_REQUIRE_EQ(r["committed"], 1);
    ATF_REQUIRE_EQ(count(gui), 2u);
    ATF_REQUIRE_EQ(s.version(), 2u);
    // Committed negative operations undo on the main branch.
    run(agent, "edit.undo");
    run(agent, "edit.undo");
    run(agent, "lease.commit");
    ATF_REQUIRE_EQ(count(gui), 0u);
    ATF_REQUIRE(s.journal().canRedo());

    // An expired lease leaves the branch; once main has changed, the
    // branch cannot be committed, only discarded.
    run(agent, "feature.create", {{"type", "pt"}, {"name", "Kept"}});
    t += 11;
    ATF_REQUIRE(!s.lease());
    run(gui, "feature.create", {{"type", "pt"}, {"params", {3, 3}}});
    ATF_REQUIRE_EQ(count(agent), 1u); // still its branch
    ATF_REQUIRE(run(agent, "document.info")["features"] == 1);
    ATF_REQUIRE_EQ(code(agent, "feature.create", {{"type", "pt"}}),
                   "no-lease");
    r = run(agent, "lease.request", {{"class", "servant"}});
    ATF_REQUIRE(r["granted"] == false);
    t += 11; // the GUI's lease expires: the agent's turn
    r = run(agent, "lease.status");
    ATF_REQUIRE(r["lease"]["mine"] == true);
    ATF_REQUIRE(r["branch"]["stale"] == true);
    ATF_REQUIRE_EQ(code(agent, "lease.commit"), "stale-branch");
    run(agent, "lease.discard");
    ATF_REQUIRE_EQ(count(agent), 1u); // the main branch again
    ATF_REQUIRE_EQ(run(agent, "lease.commit")["committed"], 0);
    // A servant does not replace the drawing.
    ATF_REQUIRE_EQ(code(agent, "document.new"), "needs-first-class");
}

ATF_TEST_CASE_WITHOUT_HEAD(rpc_clients);
ATF_TEST_CASE_BODY(rpc_clients)
{
    auto reg = makeRegistry();
    Session s(*reg);
    auto call = [](RpcServer &server, const char *method, json params) {
        return json::parse(server.handle(
            json{{"jsonrpc", "2.0"}, {"id", 1}, {"method", method},
                 {"params", params}}
                .dump()));
    };
    auto agent = std::make_unique<RpcServer>(s);
    RpcServer other(s);
    ATF_REQUIRE(agent->client() != other.client());
    call(*agent, "feature.create", {{"type", "pt"}});
    json refused = call(other, "feature.create", {{"type", "pt"}});
    ATF_REQUIRE(refused["error"]["data"]["code"] == "no-lease");
    agent.reset(); // a client that goes away gives its lease up
    json ok = call(other, "feature.create", {{"type", "pt"}});
    ATF_REQUIRE(ok.contains("result"));
}

#ifndef _WIN32
namespace {

/// A test client of a local socket.
struct SocketClient {
    int fd = -1;
    std::string buffer;
    int next = 1;

    explicit SocketClient(const std::string &path)
    {
        fd = socket(AF_UNIX, SOCK_STREAM, 0);
        sockaddr_un a{};
        a.sun_family = AF_UNIX;
        std::strncpy(a.sun_path, path.c_str(), sizeof a.sun_path - 1);
        if (connect(fd, reinterpret_cast<sockaddr *>(&a), sizeof a) != 0)
            ATF_FAIL("cannot connect");
    }
    ~SocketClient() { close(fd); }

    /// The next message, or null after 5 s.
    json receive()
    {
        for (;;) {
            auto nl = buffer.find('\n');
            if (nl != std::string::npos) {
                json j = json::parse(buffer.substr(0, nl));
                buffer.erase(0, nl + 1);
                return j;
            }
            pollfd p{fd, POLLIN, 0};
            if (poll(&p, 1, 5000) <= 0)
                return nullptr;
            char buf[4096];
            ssize_t n = read(fd, buf, sizeof buf);
            if (n <= 0)
                return nullptr;
            buffer.append(buf, static_cast<std::size_t>(n));
        }
    }
    /// Calls a method; notifications that come first are kept aside.
    json call(const std::string &method, json params = json::object())
    {
        int id = next++;
        std::string line = json{{"jsonrpc", "2.0"}, {"id", id},
                                {"method", method}, {"params", params}}
                               .dump() + "\n";
        ATF_REQUIRE(write(fd, line.data(), line.size()) ==
                    static_cast<ssize_t>(line.size()));
        for (json j = receive(); !j.is_null(); j = receive()) {
            if (j.contains("id") && j["id"] == id)
                return j;
            notes.push_back(j);
        }
        return nullptr;
    }
    /// The notification of a method, waiting for it if needed.
    json note(const std::string &method)
    {
        for (;;) {
            for (auto it = notes.begin(); it != notes.end(); ++it)
                if ((*it)["method"] == method) {
                    json j = *it;
                    notes.erase(it);
                    return j;
                }
            json j = receive();
            if (j.is_null())
                return nullptr;
            notes.push_back(j);
        }
    }
    std::vector<json> notes;
};

} // namespace

ATF_TEST_CASE_WITHOUT_HEAD(local_socket_clients);
ATF_TEST_CASE_BODY(local_socket_clients)
{
    auto reg = makeRegistry();
    Session s(*reg);
    char dir[] = "/tmp/dpsockXXXXXX";
    ATF_REQUIRE(mkdtemp(dir));
    std::string path = std::string(dir) + "/s.sock";
    auto server = std::make_unique<LocalServer>(s, path, false);
    struct stat st;
    ATF_REQUIRE(stat(path.c_str(), &st) == 0);
    ATF_REQUIRE_EQ(st.st_mode & 0777, 0600u);
    // A second server on a live socket is refused.
    ATF_REQUIRE_EQ(errorCode([&] { LocalServer again(s, path, false); }),
                   "socket-in-use");
    std::thread loop([&] { server->run(); });
    {
        SocketClient gui(path), agent(path);
        json r = gui.call("feature.create", {{"type", "pt"}});
        ATF_REQUIRE(r.contains("result"));
        // The other client hears that the drawing changed.
        json n = agent.note("drawing.changed");
        ATF_REQUIRE(!n.is_null() && n["params"]["version"] == 1);
        r = agent.call("lease.request", {{"class", "servant"}});
        ATF_REQUIRE(r["result"]["granted"] == false);
        gui.call("lease.release");
        // The lease comes to the one that waited, and it is told.
        n = agent.note("lease.granted");
        ATF_REQUIRE(!n.is_null() && n["params"]["class"] == "servant");
        r = agent.call("feature.create", {{"type", "pt"}});
        ATF_REQUIRE(r.contains("result"));
        r = gui.call("document.info");
        ATF_REQUIRE(r["result"]["features"] == 1); // not committed yet
        agent.call("lease.commit");
        ATF_REQUIRE(!gui.note("drawing.changed").is_null());
        r = gui.call("document.info");
        ATF_REQUIRE(r["result"]["features"] == 2);
    }
    server->stop();
    loop.join();
    server.reset();
    ATF_REQUIRE(stat(path.c_str(), &st) != 0); // the socket is removed
    rmdir(dir);
    // A directory open to others is refused.
    char wide[] = "/tmp/dpsockXXXXXX";
    ATF_REQUIRE(mkdtemp(wide));
    chmod(wide, 0755);
    ATF_REQUIRE_EQ(errorCode([&] {
                       LocalServer bad(s, std::string(wide) + "/s.sock",
                                       false);
                   }),
                   "bad-socket-dir");
    rmdir(wide);
}

/// The lines a descriptor gives until it ends.
std::vector<json> linesOf(int fd)
{
    std::string all;
    char buf[4096];
    for (ssize_t n; (n = read(fd, buf, sizeof buf)) > 0;)
        all.append(buf, std::size_t(n));
    std::vector<json> lines;
    std::stringstream ss(all);
    for (std::string line; std::getline(ss, line);)
        lines.push_back(json::parse(line));
    return lines;
}

ATF_TEST_CASE_WITHOUT_HEAD(relay_to_socket);
ATF_TEST_CASE_BODY(relay_to_socket)
{
    // A client on stdin and stdout, joined to a server found by its
    // default place.
    char dir[] = "/tmp/dprelayXXXXXX";
    ATF_REQUIRE(mkdtemp(dir));
    setenv("TMPDIR", dir, 1);
    ATF_REQUIRE(liveSockets().empty());
    auto reg = makeRegistry();
    Session s(*reg);
    LocalServer server(s, LocalServer::defaultSocketPath(), false);
    std::thread loop([&] { server.run(); });
    ATF_REQUIRE(liveSockets() == std::vector{server.socketPath()});
    int in[2], out[2];
    ATF_REQUIRE(pipe(in) == 0 && pipe(out) == 0);
    std::thread joined([&] {
        relay(server.socketPath(), in[0], out[1]);
        close(out[1]);
    });
    // What was asked before the end is answered, however long.
    const std::string asks =
        R"({"id":1,"method":"tools/list"})" "\n"
        R"({"id":2,"method":"feature.create","params":{"type":"pt"}})" "\n";
    ATF_REQUIRE(write(in[1], asks.data(), asks.size()) ==
                ssize_t(asks.size()));
    close(in[1]);
    const std::vector<json> lines = linesOf(out[0]);
    joined.join();
    server.stop();
    loop.join();
    ATF_REQUIRE_EQ(lines.size(), 2u);
    ATF_REQUIRE(lines[0]["result"]["tools"].size() > 40);
    ATF_REQUIRE(lines[1].contains("result"));
    ATF_REQUIRE_EQ(s.document().features().size(), 1u);
    ATF_REQUIRE_EQ(errorCode([] { relay("/tmp/no/such.sock", 0, 1); }),
                   "socket-failed");
}
#endif // _WIN32

ATF_TEST_CASE_WITHOUT_HEAD(lua_scripts);
ATF_TEST_CASE_BODY(lua_scripts)
{
    auto reg = makeRegistry();
    Session s(*reg);
    auto script = [&](const std::string &code) {
        return s.execute("script.run", {{"code", code}});
    };
    auto code = [&](const char *cmd, const std::string &lua) {
        return errorCode([&] { s.execute(cmd, {{"code", lua}}); });
    };
    // Commands as functions; results as tables; print to the output.
    json r = script(R"(
        for i = 1, 3 do dp.feature.create{type = "pt", params = {i, 0}} end
        local p = dp.feature.get{id = "Pt2"}
        print("x", p.params[1])
        return p.name, #dp.feature.list{}
    )");
    ATF_REQUIRE(r["result"] == json::array({"Pt2", 3}));
    ATF_REQUIRE_EQ(r["output"], "x\t2.0\n");
    // The whole script is one step to undo.
    s.execute("edit.undo", nullptr);
    ATF_REQUIRE(s.document().features().empty());
    s.execute("edit.redo", nullptr);
    // A failing command raises an error a script can catch...
    r = script(R"(
        local ok, e = pcall(dp.feature.get, {id = "Nope"})
        return ok, e.code
    )");
    ATF_REQUIRE(r["result"] == json::array({false, "unknown-feature"}));
    // ...and an uncaught one undoes everything the script did.
    ATF_REQUIRE_EQ(code("script.run", R"(
        dp.feature.create{type = "pt"}
        dp.feature.get{id = "Nope"}
    )"), "unknown-feature");
    ATF_REQUIRE_EQ(s.document().features().size(), 3u);
    ATF_REQUIRE_EQ(code("script.run", "error('boom')"), "script-error");
    // The sandbox: no files, no OS, no loading code.
    ATF_REQUIRE_EQ(code("script.run", "return io.open('/etc/passwd')"),
                   "script-error");
    ATF_REQUIRE_EQ(code("script.run", "return os.execute('true')"),
                   "script-error");
    ATF_REQUIRE_EQ(code("script.run", "return load('return 1')()"),
                   "script-error");
    ATF_REQUIRE_EQ(code("script.run", "return require('os')"),
                   "script-error");
    // Limits on time and memory.
    ATF_REQUIRE_EQ(code("script.run", "while true do end"), "script-limit");
    ATF_REQUIRE_EQ(code("script.run",
                        "local t = {} for i = 1, 1e9 do t[i] = i end"),
                   "script-limit");
    // History and leases stay outside scripts; a query only reads.
    ATF_REQUIRE_EQ(code("script.run", "dp.edit.undo()"), "not-in-script");
    ATF_REQUIRE_EQ(code("script.run", "dp.lease.release()"),
                   "not-in-script");
    r = s.execute("script.query",
                  {{"code", "return #dp.feature.list{}"}});
    ATF_REQUIRE_EQ(r["result"], 3);
    ATF_REQUIRE_EQ(code("script.query", "dp.feature.create{type = 'pt'}"),
                   "read-only-script");
    // JSON null and empty arrays survive the trip.
    r = script("return {a = dp.null, b = dp.array{}, c = {}}");
    ATF_REQUIRE(r["result"] == json({{"a", nullptr},
                                     {"b", json::array()},
                                     {"c", json::object()}}));
}

ATF_TEST_CASE_WITHOUT_HEAD(lua_macros);
ATF_TEST_CASE_BODY(lua_macros)
{
    auto reg = makeRegistry();
    Session s(*reg);
    s.execute("macro.start", nullptr);
    s.execute("feature.create",
              {{"type", "pt"}, {"name", "A"}, {"params", {1, 2}}});
    s.execute("feature.set", {{"id", "A"}, {"params", {3, "1 cm"}}});
    s.execute("script.run",
              {{"code", "dp.feature.create{type = 'pt', name = 'B'}"}});
    ATF_REQUIRE_EQ(errorCode([&] {
                       s.execute("script.run",
                                 {{"code", "dp.feature.create{type='pt'}"
                                           " error('no')"}});
                   }),
                   "script-error");
    s.execute("document.info", nullptr); // reading is not recorded
    std::string macro = s.execute("macro.stop", nullptr)["script"];
    ATF_REQUIRE_EQ(macro,
                   "local r = {}\n"
                   "r[1] = dp.feature.create{name = \"A\", "
                   "params = {1, 2}, type = \"pt\"}\n"
                   "dp.feature.set{id = \"A\", params = {3, \"1 cm\"}}\n"
                   "r[2] = dp.feature.create{name = \"B\", "
                   "type = \"pt\"}\n");
    // Replayed on a new drawing, it does the same.
    Session other(*reg);
    other.execute("script.run", {{"code", macro}});
    ATF_REQUIRE_EQ(other.document().findByName("A")->params[1], 10.0);
    ATF_REQUIRE(other.document().findByName("B"));
    ATF_REQUIRE_EQ(luaLiteral(json::parse(R"({"a b": [], "c": null})")),
                   "{[\"a b\"] = dp.array{}, c = dp.null}");
}

ATF_TEST_CASE_WITHOUT_HEAD(macro_undo);
ATF_TEST_CASE_BODY(macro_undo)
{
    auto reg = makeRegistry();
    Session s(*reg);
    s.execute("feature.create",
              {{"type", "pt"}, {"name", "Z"}, {"params", {0, 0}}});
    const std::string z = idToString(s.document().findByName("Z")->id);
    auto status = [&] { return s.execute("macro.status", nullptr); };
    ATF_REQUIRE_EQ(status()["recording"], false);
    s.execute("macro.start", nullptr);
    ATF_REQUIRE(status()["recording"].get<bool>());
    ATF_REQUIRE_EQ(status()["script"], "");
    // As a drag does: each step undoes the last. Z, which was there
    // before, is not then called by the result of a step undone.
    for (int i = 1; i <= 3; ++i) {
        if (i > 1)
            s.execute("edit.undo", nullptr);
        s.execute("feature.set", {{"id", z}, {"params", {i, i}}});
    }
    const std::string dragged = status()["script"];
    ATF_REQUIRE_EQ(dragged.find("undo"), std::string::npos);
    ATF_REQUIRE_EQ(dragged.find("{1, 1}"), std::string::npos);
    ATF_REQUIRE(dragged.find("{3, 3}") != std::string::npos);
    ATF_REQUIRE(dragged.find("id = \"" + z + "\"") != std::string::npos);
    // Setting what is so already is no change, and not recorded.
    s.execute("feature.set", {{"id", z}, {"params", {3, 3}}});
    ATF_REQUIRE_EQ(status()["script"], dragged);
    // Everything a script did is undone and redone together.
    s.execute("script.run",
              {{"code", "dp.feature.create{type = 'pt', name = 'A'}"
                        " dp.feature.create{type = 'pt', name = 'B'}"}});
    const std::string both = status()["script"];
    s.execute("edit.undo", nullptr);
    ATF_REQUIRE_EQ(status()["script"], dragged);
    s.execute("edit.redo", nullptr);
    ATF_REQUIRE_EQ(status()["script"], both);
    // The undo of what came before the recording leaves it as it is.
    s.execute("edit.undo", nullptr);
    s.execute("edit.undo", nullptr);
    s.execute("edit.undo", nullptr);
    ATF_REQUIRE_EQ(status()["script"], "");
    s.execute("edit.redo", nullptr);
    ATF_REQUIRE_EQ(status()["script"], "");
    // A tab or layer made current is no operation, but says where new
    // features go; a new drawing is nothing a macro can do.
    std::string tab = s.execute("tab.list", nullptr)["tabs"][0]["id"];
    s.execute("tab.create", nullptr);
    json made = s.execute("layer.create", {{"tab", tab}});
    s.execute("tab.activate", {{"tab", tab}});
    s.execute("layer.setCurrent", {{"layer", made["layers"][1]["id"]}});
    s.execute("feature.create", {{"type", "pt"}, {"name", "L"}});
    std::string macro = status()["script"];
    ATF_REQUIRE(macro.find("dp.tab.activate") != std::string::npos);
    ATF_REQUIRE(macro.find("dp.layer.setCurrent") != std::string::npos);
    s.execute("document.new", nullptr);
    ATF_REQUIRE_EQ(status()["script"], macro);
    s.execute("macro.stop", nullptr);
    ATF_REQUIRE_EQ(status()["recording"], false);
}

ATF_TEST_CASE_WITHOUT_HEAD(input_quantization);
ATF_TEST_CASE_BODY(input_quantization)
{
    auto reg = makeRegistry();
    Session s(*reg);
    auto snap = [&](json p) { return s.execute("input.snap", p); };
    auto near = [](const json &v, double x) {
        return std::abs(v.get<double>() - x) < 1e-9;
    };
    // By default, one drawing unit and 45 degrees.
    json r = snap({{"at", {1.4, 2.6}}});
    ATF_REQUIRE(near(r["at"][0], 1) && near(r["at"][1], 3));
    s.execute("input.setQuantization", {{"step", "5 mm"}});
    r = snap({{"at", {7, 13}}});
    ATF_REQUIRE(near(r["at"][0], 5) && near(r["at"][1], 15));
    // From a previous point: the nearest base angle, a rounded length.
    r = snap({{"at", {10, 9}}, {"from", {0, 0}}});
    ATF_REQUIRE(near(r["angle"], 45) && near(r["at"][0], 10) &&
                near(r["at"][1], 10) && r["along"]);
    // @impl 0f87-6b1f-f1df-5886
    // From off the grid: along the direction where it crosses a grid
    // line, at a rounded length, or a grid point, whichever is nearest.
    r = snap({{"at", {9, 0.2}}, {"from", {0.3, 0.1}}});
    ATF_REQUIRE(r["along"] && near(r["angle"], 0) && near(r["at"][0], 10) &&
                near(r["at"][1], 0.1));
    r = snap({{"at", {7.6, 7.4}}, {"from", {0.3, 0.1}}}); // 45, length 10
    ATF_REQUIRE(r["along"] && near(r["at"][0], 0.3 + 10 / std::sqrt(2.0)) &&
                near(r["length"], 10));
    r = snap({{"at", {9.4, 4.6}}, {"from", {0.3, 0.1}}});
    ATF_REQUIRE(!r["along"] && near(r["at"][0], 10) && near(r["at"][1], 5));
    s.execute("input.setQuantization", {{"angle", 30}});
    r = snap({{"at", {-10, 1}}, {"from", {0, 0}}});
    ATF_REQUIRE(near(r["angle"], 180) && near(r["at"][1], 0));
    // The step follows the drawing unit: 5 mm is 0.5 cm.
    s.execute("document.setUnit", {{"unit", "cm"}});
    r = snap({{"at", {0.7, 0.2}}});
    ATF_REQUIRE(near(r["at"][0], 0.5) && near(r["at"][1], 0));
    ATF_REQUIRE_EQ(errorCode([&] {
                       s.execute("input.setQuantization", {{"angle", 0}});
                   }),
                   "bad-value");
    // Nothing is kept in the drawing; a reader may snap too.
    std::uint64_t v = s.version();
    ClientId reader = s.connect();
    s.execute("input.snap", {{"at", {1, 1}}}, reader);
    ATF_REQUIRE_EQ(s.version(), v);
}

ATF_TEST_CASE_WITHOUT_HEAD(tabs_and_layers);
ATF_TEST_CASE_BODY(tabs_and_layers)
{
    auto reg = makeRegistry();
    Session s(*reg);
    auto tabs = [&] { return s.execute("tab.list", nullptr)["tabs"]; };
    // A new drawing: one tab and one layer, both Default.
    ATF_REQUIRE_EQ(tabs().size(), 1u);
    ATF_REQUIRE_EQ(tabs()[0]["name"], "Default");
    ATF_REQUIRE_EQ(tabs()[0]["layers"][0]["name"], "Default");
    s.execute("feature.create",
              {{"type", "pt"}, {"name", "A"}, {"params", {1, 2}}});
    // A new tab is TabN, and active; a new layer LayerN, on top, current.
    nlohmann::json t2 = s.execute("tab.create", nullptr);
    ATF_REQUIRE_EQ(t2["name"], "Tab2");
    ATF_REQUIRE(t2["active"].get<bool>());
    nlohmann::json l2 = s.execute("layer.create", nullptr);
    ATF_REQUIRE_EQ(l2["layers"][0]["name"], "Layer2");
    ATF_REQUIRE(l2["layers"][0]["current"].get<bool>());
    Id layer2 = idFromString(l2["layers"][0]["id"]);
    // New features go on the current layer of the active tab, and may
    // refer to another tab's.
    s.execute("feature.create",
              {{"type", "pt"}, {"name", "B"}, {"params", {3, 4}}});
    s.execute("feature.create",
              {{"type", "link"}, {"name", "L"}, {"refs", {"A", "B"}}});
    ATF_REQUIRE_EQ(s.document().findByName("B")->layer, layer2);
    ATF_REQUIRE(s.document().findByName("A")->layer != layer2);
    // A feature changes layer within its tab only.
    ATF_REQUIRE_EQ(errorCode([&] {
                       s.execute("feature.set",
                                 {{"id", "A"}, {"layer", "Layer2"}});
                   }),
                   "other-tab");
    s.execute("feature.set", {{"id", "B"},
                              {"layer", t2["layers"][0]["id"]}});
    ATF_REQUIRE(s.document().findByName("B")->layer != layer2);
    s.execute("edit.undo", nullptr);
    ATF_REQUIRE_EQ(s.document().findByName("B")->layer, layer2);
    // Names are unique among tabs, and among the layers of a tab.
    ATF_REQUIRE_EQ(errorCode([&] {
                       s.execute("tab.rename",
                                 {{"tab", "Tab2"}, {"name", "Default"}});
                   }),
                   "duplicate-name");
    s.execute("tab.rename", {{"tab", "Tab2"}, {"name", "Level 1"}});
    s.execute("tab.move", {{"tab", "Level 1"}, {"index", 0}});
    ATF_REQUIRE_EQ(tabs()[0]["name"], "Level 1");
    // A hidden layer offers nothing to a click, but is still there.
    s.execute("layer.setVisible", {{"layer", "Layer2"}, {"visible", false}});
    nlohmann::json c = s.execute("input.candidates",
                                 {{"at", {3, 4}}, {"tolerance", 0.1}});
    ATF_REQUIRE_EQ(c["candidates"][0]["kind"], "free");
    ATF_REQUIRE(s.document().findByName("B") != nullptr);
    // The last layer of a tab, and the last tab, stay.
    ATF_REQUIRE_EQ(errorCode([&] {
                       s.execute("layer.delete", {{"layer", "Default"}});
                       s.execute("layer.delete", {{"layer", "Layer2"}});
                   }),
                   "last-layer");
    // Deleting a tab deletes what is on it; what refers to it from
    // another tab is a dependent to resolve.
    s.execute("tab.activate", {{"tab", "Default"}});
    ATF_REQUIRE_EQ(errorCode([&] {
                       s.execute("tab.delete", {{"tab", "Level 1"}});
                   }),
                   "none");
    ATF_REQUIRE(s.document().findByName("B") == nullptr);
    ATF_REQUIRE(s.document().findByName("L") == nullptr);
    ATF_REQUIRE_EQ(errorCode([&] {
                       s.execute("tab.delete", {{"tab", "Default"}});
                   }),
                   "last-tab");
    s.execute("edit.undo", nullptr);
    ATF_REQUIRE_EQ(tabs().size(), 2u);
    ATF_REQUIRE(s.document().findByName("L") != nullptr);
    s.execute("tab.activate", {{"tab", "Level 1"}});
    ATF_REQUIRE_EQ(errorCode([&] {
                       s.execute("tab.delete", {{"tab", "Default"}});
                   }),
                   "has-dependents");
    s.execute("tab.delete", {{"tab", "Default"}, {"cascade", true}});
    ATF_REQUIRE(s.document().findByName("L") == nullptr);
    ATF_REQUIRE(s.document().findByName("B") != nullptr);
}

// @impl 0f87-6b1a-a49c-c727
ATF_TEST_CASE_WITHOUT_HEAD(hidden_world);
ATF_TEST_CASE_BODY(hidden_world)
{
    auto reg = makeRegistry();
    Session s(*reg);
    s.execute("feature.create",
              {{"type", "pt"}, {"name", "A"}, {"params", {0, 0}}});
    std::string p = s.execute("feature.create", {{"type", "pt"},
                                                  {"anonymous", true},
                                                  {"params", {3, 4}}})["id"];
    s.execute("feature.create",
              {{"type", "link"}, {"name", "L1"}, {"refs", {"A", p}}});
    s.execute("feature.create",
              {{"type", "link"}, {"name", "L2"}, {"refs", {"A", p}}});
    const Document &doc = s.document();
    auto hidden = [&](const std::string &id) {
        return doc.get(doc.findByName(id) ? doc.findByName(id)->id
                                          : idFromString(id))
            .hidden;
    };
    auto offered = [&](double x, double y, nlohmann::json show) {
        show["at"] = {x, y};
        show["tolerance"] = 0.1;
        return s.execute("input.candidates", show)["candidates"][0]["kind"] ==
               "point";
    };
    // An anonymous point is hidden when all that uses it is.
    s.execute("feature.hide", {{"ids", {"L1"}}});
    ATF_REQUIRE(hidden("L1") && !hidden(p));
    s.execute("feature.hide", {{"ids", {"L2"}}, {"hidden", true}});
    ATF_REQUIRE(hidden("L2") && hidden(p) && !hidden("A"));
    // A click is offered the world shown: the hidden one, or the other.
    ATF_REQUIRE(!offered(3, 4, nlohmann::json::object()));
    ATF_REQUIRE(offered(3, 4, {{"hidden", true}}));
    ATF_REQUIRE(offered(0, 0, nlohmann::json::object()));
    ATF_REQUIRE(!offered(0, 0, {{"hidden", true}}));
    // Without hidden, each one switches; it is one undoable step.
    s.execute("feature.hide", {{"ids", {"L1", "A"}}});
    ATF_REQUIRE(!hidden("L1") && hidden("A") && !hidden(p));
    s.execute("edit.undo", nullptr);
    ATF_REQUIRE(hidden("L1") && !hidden("A") && hidden(p));
    // Saved with the feature.
    ATF_REQUIRE(featureToJson(*doc.findByName("L1")).value("hidden", false));
    ATF_REQUIRE(featureFromJson(featureToJson(*doc.findByName("L1"))).hidden);
    ATF_REQUIRE(!featureToJson(*doc.findByName("A")).contains("hidden"));
    // Hidden layers, on demand; other tabs', unless only the active one.
    s.execute("layer.setVisible", {{"layer", "Default"}, {"visible", false}});
    ATF_REQUIRE(!offered(0, 0, nlohmann::json::object()));
    ATF_REQUIRE(offered(0, 0, {{"allLayers", true}}));
    s.execute("layer.setVisible", {{"layer", "Default"}, {"visible", true}});
    s.execute("tab.create", nlohmann::json::object());
    ATF_REQUIRE(offered(0, 0, nlohmann::json::object()));
    ATF_REQUIRE(!offered(0, 0, {{"otherTabs", false}}));
}

// @impl 0f87-6b19-f781-c154
ATF_TEST_CASE_WITHOUT_HEAD(undo_keeps_focus);
ATF_TEST_CASE_BODY(undo_keeps_focus)
{
    auto reg = makeRegistry();
    Session s(*reg);
    // Undoing a new tab goes back to the tab active before, not the
    // first one.
    s.execute("tab.create", {{"name", "Second"}});
    Id second = s.document().activeTab();
    s.execute("tab.create", {{"name", "Third"}});
    s.execute("edit.undo", nullptr);
    ATF_REQUIRE_EQ(s.document().activeTab(), second);
    // Undoing a new layer gives the current layer back.
    s.execute("layer.create", {{"name", "Upper"}});
    s.execute("layer.setCurrent", {{"layer", "Default"}});
    Id current = s.document().currentLayer();
    s.execute("layer.create", {{"name", "Top"}});
    s.execute("edit.undo", nullptr);
    ATF_REQUIRE_EQ(s.document().currentLayer(), current);
    s.execute("edit.redo", nullptr);
    ATF_REQUIRE(s.document().currentLayer() != current);
}

ATF_TEST_CASE_WITHOUT_HEAD(tabs_saved);
ATF_TEST_CASE_BODY(tabs_saved)
{
    auto reg = makeRegistry();
    Session s(*reg);
    s.execute("tab.create", {{"name", "Roof"}});
    s.execute("layer.create", {{"name", "Fluids"}});
    s.execute("layer.setVisible", {{"layer", "Fluids"}, {"visible", false}});
    s.execute("feature.create", {{"type", "pt"}, {"params", {1, 2}}});
    nlohmann::json j = documentToJson(s.document());
    Document copy(*reg);
    documentFromJson(copy, j);
    ATF_REQUIRE(copy.tabs() == s.document().tabs());
    ATF_REQUIRE_EQ(copy.activeTab(), s.document().activeTab());
    ATF_REQUIRE_EQ(copy.currentLayer(), s.document().currentLayer());
    ATF_REQUIRE_EQ(copy.features().begin()->second.layer,
                   s.document().currentLayer());
    // A file from before tabs: everything on the one Default layer.
    j.erase("tabs");
    j.erase("activeTab");
    j["features"][0].erase("layer");
    documentFromJson(copy, j);
    ATF_REQUIRE_EQ(copy.tabs().size(), 1u);
    ATF_REQUIRE_EQ(copy.features().begin()->second.layer,
                   copy.tabs()[0].layers[0].id);
}

// @impl 0f87-6b1c-3f2d-be22
/// Fails the test with a message unless it holds.
void need(bool ok, const std::string &message)
{
    if (!ok)
        ATF_FAIL(message);
}

std::string svgError(const std::string &svg)
{
    try {
        parseSymbol(svg);
    } catch (const Error &e) {
        return e.code() + ": " + e.what();
    }
    return "";
}

ATF_TEST_CASE_WITHOUT_HEAD(svg_symbols_read);
ATF_TEST_CASE_BODY(svg_symbols_read)
{
    // Whatever the locale: under a French one, "0.5" is still a half.
    const char *was = std::setlocale(LC_NUMERIC, nullptr);
    const std::string saved = was ? was : "C";
    if (!std::setlocale(LC_NUMERIC, "fr_FR.UTF-8"))
        std::setlocale(LC_NUMERIC, "French_France");
    const std::string head =
        "<?xml version=\"1.0\"?>\n<!-- a comment -->\n"
        "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 10 10\" "
        "xmlns:inkscape=\"x\">";
    Symbol a = parseSymbol(
        head + "<title> A test </title><metadata><x/></metadata>"
               "<inkscape:grid/>"
               "<g transform=\"translate(1,2) scale(2)\" "
               "style=\"fill:none;stroke:#000;stroke-width:0.5\">"
               "<path d=\"M0 0 l1.5.5h1v1c0 1 1 1 1 0s1-1 1 0q1 1 2 0t1 0"
               "a1 1 0 0 1 1 1z\"/></g>"
               "<circle cx=\"5\" cy=\"5\" r=\"1\" display=\"none\"/>"
               "<rect x=\"0\" y=\"0\" width=\"4\" height=\"2\" rx=\"1\"/>"
               "<line x1=\"0\" y1=\"0\" x2=\"1\" y2=\"1\"/></svg>");
    std::setlocale(LC_NUMERIC, saved.c_str());
    ATF_REQUIRE_EQ(a.title, "A test");
    ATF_REQUIRE(a.width == 10 && a.height == 10);
    // The group's path, mapped; the hidden circle left out; a line,
    // filled by default but never as a line, has no paint: left out.
    ATF_REQUIRE_EQ(a.paths.size(), 2u);
    const SymbolPath &p = a.paths[0];
    ATF_REQUIRE(p.stroke && !p.fill);
    ATF_REQUIRE(std::abs(p.width - 1) < 1e-12); // 0.5, scaled by 2
    ATF_REQUIRE(p.steps[0].op == SymbolPath::Step::Op::Move);
    ATF_REQUIRE(p.steps[0].x[2] == 1 && p.steps[0].y[2] == 2);
    ATF_REQUIRE(std::abs(p.steps[1].x[2] - 4) < 1e-12 &&
                std::abs(p.steps[1].y[2] - 3) < 1e-12); // (1.5, .5)
    ATF_REQUIRE(p.steps.back().op == SymbolPath::Step::Op::Close);
    ATF_REQUIRE(a.paths[1].fill && !a.paths[1].stroke); // the rect
    // An arc ends where it says, a quarter circle as one cubic.
    Symbol q = parseSymbol(head + "<path stroke=\"black\" fill=\"none\" "
                                  "d=\"M10 5 A5 5 0 0 1 5 10\"/></svg>");
    const auto &c = q.paths[0].steps[1];
    ATF_REQUIRE(c.op == SymbolPath::Step::Op::Cubic);
    ATF_REQUIRE(std::abs(c.x[2] - 5) < 1e-9 && std::abs(c.y[2] - 10) < 1e-9);
    ATF_REQUIRE(std::abs(c.x[0] - 10) < 1e-9 && c.y[0] > 5);
    // Rotated about a point.
    Symbol r = parseSymbol(head + "<line stroke=\"black\" x1=\"6\" y1=\"5\" "
                                  "x2=\"7\" y2=\"5\" "
                                  "transform=\"rotate(90 5 5)\"/></svg>");
    ATF_REQUIRE(std::abs(r.paths[0].steps[0].x[2] - 5) < 1e-9 &&
                std::abs(r.paths[0].steps[0].y[2] - 6) < 1e-9);
    // What draftpad does not draw is refused, saying what.
    std::map<std::string, std::string> refused = {
        {head + "<text>A</text></svg>", "<text>"},
        {head + "<image href=\"x.png\"/></svg>", "<image>"},
        {head + "<style>path{fill:red}</style></svg>", "<style>"},
        {head + "<path fill=\"url(#g)\" d=\"M0 0H1\"/></svg>", "gradients"},
        {head + "<path d=\"M0 0H1\"></svg>", "closed"},
        {"<svg><path d=\"M0 0H1\"/></svg>", "viewBox"},
        {head + "<path d=\"M0 0 X1\"/></svg>", "unknown path command"},
        {head + "</svg>", "draws nothing"},
        {"<html/>", "not <svg>"}};
    for (const auto &[svg, why] : refused) {
        std::string e = svgError(svg);
        need(e.rfind("bad-svg", 0) == 0 && e.find(why) != std::string::npos,
             svg + " -> " + e);
    }
}

ATF_TEST_CASE_WITHOUT_HEAD(symbol_libraries);
ATF_TEST_CASE_BODY(symbol_libraries)
{
    // The default library: every symbol read, titled, in its four
    // categories.
    const SymbolLibrary &d = defaultLibrary();
    ATF_REQUIRE_EQ(d.name, "draftpad");
    std::set<std::string> categories;
    for (const SymbolEntry &e : d.symbols) {
        categories.insert(e.category);
        need(!parseSymbol(e.svg).paths.empty(), e.key);
        need(e.title != e.name, e.key + " has no title");
        ATF_REQUIRE_EQ(e.key, "draftpad/" + e.category + "/" + e.name);
    }
    ATF_REQUIRE(d.symbols.size() >= 60);
    ATF_REQUIRE((categories == std::set<std::string>{
                                   "electrical", "general", "hvac",
                                   "plumbing"}));
    // A folder: its subfolders are categories, a file at the top is
    // "other"; what cannot be read is listed with why.
    namespace fs = std::filesystem;
    fs::create_directories("mine/pumps");
    const std::string ok = "<svg viewBox=\"0 0 4 4\"><circle cx=\"2\" "
                           "cy=\"2\" r=\"1\"/></svg>";
    std::ofstream("mine/pumps/small.svg") << ok;
    std::ofstream("mine/loose.SVG") << ok;
    std::ofstream("mine/pumps/broken.svg") << "<svg><text>x</text></svg>";
    std::ofstream("mine/pumps/notes.txt") << "not a symbol";
    SymbolLibraries libs;
    const SymbolLibrary &m = libs.add("mine");
    ATF_REQUIRE_EQ(m.name, "mine");
    ATF_REQUIRE_EQ(m.symbols.size(), 2u);
    ATF_REQUIRE(libs.find("mine/pumps/small") != nullptr);
    ATF_REQUIRE(libs.find("mine/other/loose") != nullptr);
    ATF_REQUIRE_EQ(libs.find("mine/pumps/small")->title, "small");
    ATF_REQUIRE_EQ(m.refused.size(), 1u);
    ATF_REQUIRE_EQ(m.refused[0].first, "pumps/broken.svg");
    ATF_REQUIRE(libs.find("draftpad/electrical/socket-outlet") != nullptr);
    auto code = [&](auto f) -> std::string {
        try {
            f();
        } catch (const Error &e) {
            return e.code();
        }
        return "";
    };
    ATF_REQUIRE_EQ(code([&] { libs.add("mine"); }), "name-taken");
    ATF_REQUIRE_EQ(code([&] { libs.add("none"); }), "bad-library");
    ATF_REQUIRE_EQ(code([&] { libs.remove("draftpad"); }),
                   "unknown-library");
    libs.add("mine", "Other name");
    libs.remove("mine");
    ATF_REQUIRE(libs.find("mine/pumps/small") == nullptr);
    ATF_REQUIRE(libs.find("Other name/pumps/small") != nullptr);
}

ATF_INIT_TEST_CASES(tcs)
{
    ATF_ADD_TEST_CASE(tcs, svg_symbols_read);
    ATF_ADD_TEST_CASE(tcs, symbol_libraries);
    ATF_ADD_TEST_CASE(tcs, tabs_and_layers);
    ATF_ADD_TEST_CASE(tcs, tabs_saved);
    ATF_ADD_TEST_CASE(tcs, leases_and_branches);
    ATF_ADD_TEST_CASE(tcs, rpc_clients);
#ifndef _WIN32
    ATF_ADD_TEST_CASE(tcs, local_socket_clients);
    ATF_ADD_TEST_CASE(tcs, relay_to_socket);
#endif
    ATF_ADD_TEST_CASE(tcs, lua_scripts);
    ATF_ADD_TEST_CASE(tcs, lua_macros);
    ATF_ADD_TEST_CASE(tcs, macro_undo);
    ATF_ADD_TEST_CASE(tcs, input_quantization);
    ATF_ADD_TEST_CASE(tcs, ids_unique_and_ordered);
    ATF_ADD_TEST_CASE(tcs, units);
    ATF_ADD_TEST_CASE(tcs, document_names_and_refs);
    ATF_ADD_TEST_CASE(tcs, delete_reports_dependents);
    ATF_ADD_TEST_CASE(tcs, anonymous_points_shared);
    ATF_ADD_TEST_CASE(tcs, journal_undo_redo);
    ATF_ADD_TEST_CASE(tcs, solver_moves_and_reports);
    ATF_ADD_TEST_CASE(tcs, serializer_roundtrip);
    ATF_ADD_TEST_CASE(tcs, file_lock_and_change);
    ATF_ADD_TEST_CASE(tcs, plugin_abi_check);
    ATF_ADD_TEST_CASE(tcs, rpc_and_mcp);
    ATF_ADD_TEST_CASE(tcs, rpc_wrong_requests);
    ATF_ADD_TEST_CASE(tcs, mcp_protocol);
    ATF_ADD_TEST_CASE(tcs, mcp_images);
    ATF_ADD_TEST_CASE(tcs, commands_documented);
    ATF_ADD_TEST_CASE(tcs, undo_keeps_focus);
    ATF_ADD_TEST_CASE(tcs, hidden_world);
}
