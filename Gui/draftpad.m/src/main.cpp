// draftpad: the Qt 6 GUI. It runs the core in-process and drives it
// through the command API.
//
// Usage: draftpad [--selftest | --screenshots DIR] [FILE]
#include "Core.h"
#include "MainWindow.h"
#include "SelfTest.h"

#include <QApplication>
#include <QDir>
#include <QStringList>

#include <cstdio>

// @impl 0f87-6b19-a995-59a9
int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setApplicationName("draftpad");
    QStringList args = QApplication::arguments().mid(1);
    bool selfTest = args.removeAll("--selftest") > 0;
    QString shots;
    if (int i = int(args.indexOf("--screenshots"));
        i >= 0 && i + 1 < args.size()) {
        shots = args[i + 1];
        args.remove(i, 2);
    }

    Core core;
    // Plugins: $DRAFTPAD_PLUGIN_PATH, then the lib folder next to bin.
    int plugins = 0;
    for (const QString &dir :
         qEnvironmentVariable("DRAFTPAD_PLUGIN_PATH")
             .split(':', Qt::SkipEmptyParts))
        plugins += core.loadPlugins(dir);
    plugins += core.loadPlugins(
        QDir(QApplication::applicationDirPath()).filePath("../lib"));
    if (plugins == 0)
        std::fprintf(stderr, "draftpad: no plugin loaded\n");

    MainWindow window(core);
    window.show();
    if (selfTest)
        return runSelfTest(window, core);
    if (!shots.isEmpty())
        return args.isEmpty()
                   ? 2
                   : takeScreenshots(window, core, shots, args.first());
    if (!args.isEmpty())
        window.openFile(args.first());
    return QApplication::exec();
}
