/// @file Settings.h
/// The user's settings of the view: colors, grid, how far a press
/// moves before it is a drag, and the unit of new drawings. Kept
/// between sessions (QSettings).
#pragma once

#include <QColor>
#include <QString>
#include <QStringList>

#include <vector>

class QWidget;

/// What the user chose in the Settings dialog.
struct ViewSettings {
    QColor background;
    /// The origin reference and the axes.
    QColor frame;
    bool grid = true;
    /// The grid's finest lines are at least this many pixels apart.
    int gridSpacing = 6;
    /// A press moved further than this, in pixels, is a drag.
    int dragDistance = 4;
    /// The length unit of new drawings; its system (metric or imperial)
    /// follows from it.
    QString unit = "mm";
    /// Whether the view is drawn by the GPU (OpenGL) rather than the
    /// CPU; the CPU where OpenGL is not there.
    bool gpu = false;

    ViewSettings();
    /// The settings in use.
    static ViewSettings &current();
    /// Reads the saved settings; writes them.
    void load();
    void save() const;
};

// @impl 0f87-6b20-1f08-9f13
/// The files last opened or saved, or macros last recorded or run,
/// newest first, at most kRecentFiles, as absolute paths; kept between
/// sessions.
constexpr int kRecentFiles = 5;
/// The lists of files opened last.
enum class Recent { Drawings, Macros };
QStringList recentFiles(Recent kind = Recent::Drawings);
/// Puts a file first in the list.
void addRecentFile(const QString &path, Recent kind = Recent::Drawings);
/// Takes a file out of the list (one that no longer opens).
void forgetRecentFile(const QString &path, Recent kind = Recent::Drawings);
void clearRecentFiles(Recent kind = Recent::Drawings);

/// The length units offered, by system: metric (SI) and imperial.
const QStringList &metricUnits();
const QStringList &imperialUnits();
bool isImperial(const QString &unit);

/// The scales offered for a length unit, as drafting practice has
/// them: "1:1", "1:50", "1/4\" = 1'" ..., largest first; each with its
/// ratio of the drawing on paper to the real size.
struct ScaleChoice {
    QString label;
    double ratio;
};
std::vector<ScaleChoice> scalesFor(const QString &unit);

/// The Settings dialog: changes, and saves, the current settings when
/// accepted.
bool editSettings(QWidget *parent);
