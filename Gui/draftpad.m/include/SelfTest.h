/// @file SelfTest.h
/// draftpad --selftest: drives the window as a user would, headless
/// (QT_QPA_PLATFORM=offscreen), and prints one PASS or FAIL per check.
#pragma once

class MainWindow;
class Core;

#include <QString>

/// Runs the checks; returns the process exit code (1 if any failed).
/// With grab, saves an image of the window at the end there.
int runSelfTest(MainWindow &window, Core &core,
                const QString &grab = QString());
