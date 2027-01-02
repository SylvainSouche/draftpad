// The self test: the window as commands, for scripts and agents.
#include "SelfTest.h"

#include <dp/Error.h>
#include <dp/Session.h>

#include <QByteArray>
#include <QFile>
#include <QImage>
#include <QTemporaryDir>

#include <cmath>

using json = nlohmann::json;

void SelfTest::windowCommands()
{
    auto run = [&](const char *name, const json &p = json::object()) {
        return core.run(name, p).value_or(json::object());
    };
    core.run("document.new", {{"unit", "mm"}});
    const std::string id = run("feature.create",
                               {{"type", "line"},
                                {"name", "Seen"},
                                {"refs", {{0, 0}, {400, 0}}}})["id"];
    // The view.
    json r = run("view.set", {{"center", {"1 cm", 20}}, {"scale", 2}});
    check("view.set moves the view",
          port.state().center == QPointF(10, 20) && port.scale() == 2 &&
              r["scale"] == 2);
    run("view.set", {{"ratio", 0.1}});
    check("view.set sets the scale on paper",
          std::abs(port.ratio() - 0.1) < 1e-9);
    run("view.undo");
    check("view.undo goes back", port.scale() == 2);
    run("view.redo");
    check("view.redo goes forward", std::abs(port.ratio() - 0.1) < 1e-9);
    const double was = port.scale();
    run("view.zoom", {{"factor", 2}});
    check("view.zoom zooms", std::abs(port.scale() - 2 * was) < 1e-9);
    core.setSelection({});
    r = run("view.fit", {{"ids", {"Seen"}}});
    check("view.fit shows a feature, and leaves the selection",
          r["box"][0] < 0 && r["box"][2] > 400 && core.selection().empty());
    check("a scale that is not positive is refused",
          !core.run("view.set", {{"scale", 0}}) &&
              !core.run("view.zoom", {{"factor", -1}}) &&
              !core.run("view.set", {{"scale", 1}, {"ratio", 1}}));
    run("view.show", {{"allLayers", true}});
    check("view.show sets what shows",
          core.showing().allLayers && core.showing().otherTabs);
    run("view.show", {{"allLayers", false}});
    // Its picture.
    r = run("view.image");
    const QImage image = QImage::fromData(QByteArray::fromBase64(
        QByteArray::fromStdString(r["image"].value("data", ""))));
    check("view.image gives the picture of the view",
          !image.isNull() && r["image"]["mimeType"] == "image/png" &&
              image.width() >= v.width());
    QTemporaryDir dir;
    const QString pdf = dir.filePath("out.pdf");
    run("view.exportPdf", {{"path", pdf.toStdString()}, {"paper", "A3"}});
    check("view.exportPdf writes the file", QFile(pdf).size() > 0);
    check("view.exportPdf replaces no file by itself",
          !core.run("view.exportPdf", {{"path", pdf.toStdString()}}) &&
              core.lastErrorCode() == "file-exists");
    run("view.exportPdf", {{"path", pdf.toStdString()}, {"force", true}});
    check("an unknown paper is refused",
          !core.run("view.exportPdf",
                    {{"path", pdf.toStdString()}, {"paper", "B9"}}));
    // The selection and the tool.
    run("selection.set", {{"ids", {"Seen"}}});
    check("selection.set selects by name",
          core.selection() == std::vector<std::string>{id});
    run("selection.set", {{"ids", {"frame:origin"}}, {"add", true}});
    check("selection.set adds, the frame too",
          run("selection.get")["ids"] == json({id, "frame:origin"}));
    check("an unknown feature is not selected",
          !core.run("selection.set", {{"ids", {"Nobody"}}}) &&
              core.selection().size() == 2);
    run("selection.set", {{"ids", json::array()}});
    r = run("tool.set", {{"tool", "line"}, {"keep", true}});
    check("tool.set activates a tool",
          tools.tool() == Tool::Line && tools.persistent() &&
              r["tool"] == "line");
    const std::string constraint = core.tools().front()["name"];
    r = run("tool.set", {{"tool", constraint}});
    check("tool.set activates a plugin's tool",
          tools.tool() == Tool::Plugin && r["tool"] == constraint);
    check("an unknown tool is refused",
          !core.run("tool.set", {{"tool", "hammer"}}));
    run("tool.set", {{"tool", "select"}});
}

void SelfTest::windowLeases()
{
    // Another client reads the window freely, and drives it only under a
    // lease that covers it.
    dp::Session &s = core.session();
    const dp::ClientId agent = s.connect();
    auto code = [&](const char *name, const json &p) -> std::string {
        try {
            s.execute(name, p, agent);
        } catch (const dp::Error &e) {
            return e.code();
        }
        return "";
    };
    const json zoom = {{"factor", 2}};
    check("an agent reads the window without a lease",
          code("view.get", json::object()).empty() &&
              code("view.image", json::object()).empty() &&
              code("selection.get", json::object()).empty());
    check("an agent without a lease does not drive the window",
          code("view.zoom", zoom) == "no-lease");
    code("lease.request", {{"scope", "model"}});
    check("nor with a lease of the model only",
          code("view.zoom", zoom) == "no-lease");
    code("lease.request", {{"scope", "both"}});
    const double was = port.scale();
    check("it does with a lease of both",
          code("view.zoom", zoom).empty() && port.scale() > was);
    // What it just made can be shown at once.
    code("feature.create",
         {{"type", "point"}, {"name", "New"}, {"params", {900, 900}}});
    check("what an agent just made can be selected",
          code("selection.set", {{"ids", {"New"}}}).empty() &&
              core.selection() == std::vector<std::string>{idOf("New")});
    const std::uint64_t version = s.version();
    code("view.fit", json::object());
    check("driving the window changes no drawing", s.version() == version);
    s.disconnect(agent);
}
