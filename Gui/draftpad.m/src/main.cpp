// draftpad: the Qt 6 GUI. It runs the core in-process and drives it
// through the command API.
//
// Usage: draftpad [--selftest | --screenshots DIR] [--no-socket] [FILE]
//
// The self test, with a FILE, times a change to it instead.
//
// Unless --no-socket, scripts and agents reach the open drawing on a
// local socket only the user can open; its path is printed on stderr,
// and shown in Help > About.
#include "Core.h"
#include "GuiCommands.h"
#include "MainWindow.h"
#include "Screenshots.h"
#include "SelfTest.h"
#include "Settings.h"
#include "Styles.h"
#include "Theme.h"

#include <QApplication>
#include <QDir>
#include <QSettings>
#include <QTemporaryDir>
#include <QStringList>

#include <cstdio>

// @impl 0f87-6b19-a995-59a9
int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setApplicationName("draftpad");
    QApplication::setOrganizationName("draftpad");
    applyTheme(app);
    QStringList args = QApplication::arguments().mid(1);
    bool selfTest = args.removeAll("--selftest") > 0;
    bool socket = args.removeAll("--no-socket") == 0;
    QString shots;
    if (int i = int(args.indexOf("--screenshots"));
        i >= 0 && i + 1 < args.size()) {
        shots = args[i + 1];
        args.remove(i, 2);
    }

    // The user's settings; the self test and screenshots use the
    // defaults, to be the same everywhere, and save theirs apart.
    QTemporaryDir testSettings;
    if (!selfTest && shots.isEmpty()) {
        ViewSettings::current().load();
        Styles::current().load();
    } else {
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope,
                           testSettings.path());
    }

    Core core;
    // Plugins: $DRAFTPAD_PLUGIN_PATH, then the lib folder next to bin.
    int plugins = 0;
    for (const QString &dir :
         qEnvironmentVariable("DRAFTPAD_PLUGIN_PATH")
             .split(QDir::listSeparator(), Qt::SkipEmptyParts))
        plugins += core.loadPlugins(dir);
    plugins += core.loadPlugins(
        QDir(QApplication::applicationDirPath()).filePath("../lib"));
    if (plugins == 0)
        std::fprintf(stderr, "draftpad: no plugin loaded\n");

    // @impl 0f87-6b1a-783f-f0ed
    // The first drawing is in the unit of the settings.
    core.run("document.new",
             {{"unit", ViewSettings::current().unit.toStdString()}});

    MainWindow window(core);
    addGuiCommands(core, window);

    // @impl 0f87-6b1a-4b77-4b19
    if (socket && !selfTest && shots.isEmpty()) {
        QString path = core.serve();
        if (!path.isEmpty())
            std::fprintf(stderr, "draftpad: serving on %s\n",
                         qPrintable(path));
    }

    // The self test and screenshots draw, but show nothing on screen.
    if (selfTest || !shots.isEmpty())
        window.setAttribute(Qt::WA_DontShowOnScreen);
    window.show();
    if (selfTest)
        return args.isEmpty()
                   ? SelfTest(window, core).run()
                   : SelfTest(window, core).changeTime(args.first());
    if (!shots.isEmpty())
        return args.isEmpty()
                   ? 2
                   : takeScreenshots(window, core, shots, args.first());
    if (!args.isEmpty())
        window.openFile(args.first());
    return QApplication::exec();
}
