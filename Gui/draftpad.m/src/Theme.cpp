// The look of the application: the Fusion style on every platform, a
// neutral light palette with one blue accent, flat toolbars whose
// buttons light up under the mouse, quiet panel headers: the look of
// today's CAD applications, the same on macOS, Windows and FreeBSD.
#include "Theme.h"

#include "Palette.h"

#include <QApplication>
#include <QFont>
#include <QPalette>
#include <QStyleFactory>

// @impl 0f87-6b1a-4e71-9b27
void applyTheme(QApplication &app)
{
    app.setStyle(QStyleFactory::create("Fusion"));
    QPalette p;
    const QColor window(0xf3, 0xf4, 0xf6), base(0xff, 0xff, 0xff);
    const QColor text(0x1f, 0x23, 0x28), muted(0x8a, 0x91, 0x99);
    p.setColor(QPalette::Window, window);
    p.setColor(QPalette::WindowText, text);
    p.setColor(QPalette::Base, base);
    p.setColor(QPalette::AlternateBase, QColor(0xf7, 0xf8, 0xfa));
    p.setColor(QPalette::Text, text);
    p.setColor(QPalette::Button, window);
    p.setColor(QPalette::ButtonText, text);
    p.setColor(QPalette::ToolTipBase, QColor(0x2b, 0x30, 0x36));
    p.setColor(QPalette::ToolTipText, QColor(0xf3, 0xf4, 0xf6));
    p.setColor(QPalette::Highlight, palette::accent);
    p.setColor(QPalette::HighlightedText, Qt::white);
    p.setColor(QPalette::PlaceholderText, muted);
    p.setColor(QPalette::Mid, QColor(0xd5, 0xd9, 0xde));
    p.setColor(QPalette::Disabled, QPalette::Text, muted);
    p.setColor(QPalette::Disabled, QPalette::WindowText, muted);
    p.setColor(QPalette::Disabled, QPalette::ButtonText, muted);
    app.setPalette(p);

    QFont font = app.font();
    if (font.pointSizeF() > 0 && font.pointSizeF() < 9.5)
        font.setPointSizeF(9.5);
    app.setFont(font);

    app.setStyleSheet(R"(
QMainWindow::separator { background: #dde1e6; width: 1px; height: 1px; }
QToolBar {
    background: #f3f4f6; border: none; spacing: 2px; padding: 3px 6px;
}
QToolBar::separator { background: #d5d9de; width: 1px; margin: 4px 6px; }
QToolBar QToolButton {
    border: 1px solid transparent; border-radius: 5px; padding: 3px;
}
QToolBar QToolButton:hover { background: #e3e8ef; border-color: #d5dbe3; }
QToolBar QToolButton:checked {
    background: #dbe7fb; border-color: #a9c4ef;
}
QToolBar QToolButton:pressed { background: #cddcf5; }
QMenuBar { background: #f3f4f6; border-bottom: 1px solid #dde1e6; }
QMenuBar::item { padding: 4px 10px; border-radius: 4px; }
QMenuBar::item:selected { background: #e3e8ef; }
QMenu { background: #ffffff; border: 1px solid #d5d9de; padding: 4px; }
QMenu::item { padding: 5px 24px 5px 10px; border-radius: 4px; }
QMenu::item:selected { background: #1e6fd9; color: white; }
QMenu::separator { height: 1px; background: #e4e7eb; margin: 4px 6px; }
QTabWidget::pane { border: none; border-top: 1px solid #dde1e6; }
QTabBar::tab {
    padding: 5px 14px; border: none; color: #5b636c; background: transparent;
}
QTabBar::tab:selected { color: #1f2328; border-bottom: 2px solid #1e6fd9; }
QTabBar::tab:hover:!selected { color: #1f2328; background: #e9ecf0; }
QTabBar#sheets::tab {
    padding: 4px 16px; margin-right: 1px; background: #e9ecf0;
    border: 1px solid #d5d9de; border-top: none;
    border-bottom-left-radius: 4px; border-bottom-right-radius: 4px;
}
QTabBar#sheets::tab:selected {
    background: #ffffff; color: #1e6fd9; font-weight: 600;
    border-bottom: 2px solid #1e6fd9;
}
QWidget#sheetRow { background: #f3f4f6; border-top: 1px solid #dde1e6; }
QTreeWidget, QTableWidget, QListWidget {
    border: none; background: #ffffff; outline: none;
}
QTreeWidget::item, QListWidget::item { padding: 2px 0; }
QTreeWidget::item:hover, QListWidget::item:hover { background: #f0f3f7; }
QTreeWidget::item:selected, QListWidget::item:selected,
QTableWidget::item:selected { background: #dbe7fb; color: #1f2328; }
QHeaderView::section {
    background: #f3f4f6; border: none; border-bottom: 1px solid #dde1e6;
    border-right: 1px solid #e4e7eb; padding: 4px 6px; color: #5b636c;
}
QSplitter::handle { background: #dde1e6; }
QSplitter::handle:horizontal { width: 1px; }
QSplitter::handle:vertical { height: 1px; }
QStatusBar { background: #f3f4f6; border-top: 1px solid #dde1e6; }
QStatusBar::item { border: none; }
QStatusBar QLabel { color: #3d444c; padding: 0 6px; }
QStatusBar QToolButton { border: none; padding: 1px 6px; }
QStatusBar QToolButton:hover { background: #e3e8ef; border-radius: 4px; }
QToolTip {
    background: #2b3036; color: #f3f4f6; border: none; padding: 5px 7px;
}
QPushButton {
    background: #ffffff; border: 1px solid #c9ced5; border-radius: 5px;
    padding: 4px 14px;
}
QPushButton:hover { background: #f0f3f7; }
QPushButton:default { border-color: #1e6fd9; }
QPushButton:disabled { color: #9aa1a9; background: #f3f4f6; }
QLineEdit, QSpinBox, QComboBox {
    background: #ffffff; border: 1px solid #c9ced5; border-radius: 4px;
    padding: 2px 6px;
}
QLineEdit:focus, QSpinBox:focus, QComboBox:focus { border-color: #1e6fd9; }
)");
}
