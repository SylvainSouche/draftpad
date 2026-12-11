/// @file SelfTest.h
/// draftpad --selftest: drives the window as a user would, headless
/// (QT_QPA_PLATFORM=offscreen), and prints one PASS or FAIL per check.
#pragma once

#include <QString>

class MainWindow;
class Core;

/// Runs the checks; returns the process exit code (1 if any failed).
int runSelfTest(MainWindow &window, Core &core);

/// draftpad --screenshots DIR FILE: opens a drawing and saves the
/// documentation's images of the window in a directory (window.png,
/// select.png, leader.png, ruler.png, attributes.png). Returns the
/// exit code.
int takeScreenshots(MainWindow &window, Core &core, const QString &dir,
                    const QString &file);
