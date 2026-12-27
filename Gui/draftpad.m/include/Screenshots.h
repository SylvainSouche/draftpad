/// @file Screenshots.h
/// draftpad --screenshots: the documentation's images of the window.
#pragma once

#include <QString>

class MainWindow;
class Core;

/// draftpad --screenshots DIR FILE: opens a drawing and saves the
/// documentation's images of the window in a directory (window.png,
/// select.png, leader.png, ruler.png, attributes.png). Returns the
/// exit code.
int takeScreenshots(MainWindow &window, Core &core, const QString &dir,
                    const QString &file);
