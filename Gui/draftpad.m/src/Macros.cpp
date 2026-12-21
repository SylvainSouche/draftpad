/// @file Macros.cpp
/// The Macro menu: recording what the user changes as a Lua script, and
/// running such a script. The core records and runs; here are the files.
#include "MainWindow.h"

#include <QAction>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QSaveFile>
#include <QSettings>

using json = nlohmann::json;

namespace {

const char *const kDirKey = "macros/dir";

/// The folder of the last macro.
QString macroDir()
{
    const QString dir = QSettings().value(kDirKey).toString();
    return dir.isEmpty() ? QDir::homePath() : dir;
}

void keepMacro(const QString &path)
{
    QSettings().setValue(kDirKey, QFileInfo(path).absolutePath());
    addRecentFile(path, Recent::Macros);
}

} // namespace

// @impl 0f87-6b20-1f08-9f13
void MainWindow::fillRecent(QMenu *menu, Recent kind, const QString &none,
                            std::function<bool(const QString &)> open)
{
    connect(menu, &QMenu::aboutToShow, this, [=, this] {
        menu->clear();
        const QStringList paths = recentFiles(kind);
        for (int i = 0; i < paths.size(); ++i) {
            const QString path = paths[i];
            QString name = QFileInfo(path).fileName();
            name.replace("&", "&&");
            QAction *a = menu->addAction(
                QString("&%1 %2").arg(i + 1).arg(name), this, [=] {
                    if (!open(path) && !QFileInfo::exists(path))
                        forgetRecentFile(path, kind);
                });
            a->setToolTip(QDir::toNativeSeparators(path));
            a->setStatusTip(QDir::toNativeSeparators(path));
        }
        if (paths.isEmpty())
            menu->addAction(none)->setEnabled(false);
        menu->addSeparator();
        menu->addAction(tr("&Clear Menu"), this,
                        [kind] { clearRecentFiles(kind); })
            ->setEnabled(!paths.isEmpty());
    });
}

// @impl 0f87-6b29-60dd-3a93
void MainWindow::buildMacroMenu()
{
    QMenu *menu = menuBar()->addMenu(tr("&Macro"));
    menu->setObjectName("macro");
    record_ = menu->addAction(QString(), this, [this] {
        if (recording_->isHidden())
            startMacro();
        else
            askStopMacro();
    });
    record_->setObjectName("recordMacro");
    discardMacro_ = menu->addAction(tr("&Discard Recording"), this, [this] {
        core_.run("macro.stop");
        showRecording();
        feedback_->setText(tr("Recording discarded"));
    });
    discardMacro_->setObjectName("discardMacro");
    menu->addSeparator();
    menu->addAction(tr("&Run Macro..."), this, [this] {
        const QString path = QFileDialog::getOpenFileName(
            this, tr("Run a macro"), macroDir(),
            tr("Macros (*.lua);;All files (*)"));
        if (!path.isEmpty())
            runMacro(path);
    })->setObjectName("runMacro");
    QMenu *recent = menu->addMenu(tr("Run Re&cent"));
    recent->setObjectName("recentMacros");
    fillRecent(recent, Recent::Macros, tr("No recent macros"),
               [this](const QString &path) { return runMacro(path); });
    showRecording();
}

void MainWindow::showRecording()
{
    const auto status = core_.run("macro.status");
    const bool on = status && status->value("recording", false);
    recording_->setVisible(on);
    record_->setText(on ? tr("&Stop Recording...") : tr("&Start Recording"));
    discardMacro_->setEnabled(on);
}

void MainWindow::startMacro()
{
    if (core_.run("macro.start"))
        feedback_->setText(tr("Recording: what you change goes in the "
                              "macro"));
    showRecording();
}

bool MainWindow::askStopMacro()
{
    const auto status = core_.run("macro.status");
    if (!status || status->value("script", std::string()).empty()) {
        core_.run("macro.stop");
        showRecording();
        feedback_->setText(tr("Nothing was recorded"));
        return true;
    }
    QString path;
    if (askMacroPath) {
        path = askMacroPath();
    } else {
        QFileDialog dialog(this, tr("Save the macro"), macroDir(),
                           tr("Macros (*.lua)"));
        dialog.setAcceptMode(QFileDialog::AcceptSave);
        dialog.setDefaultSuffix("lua");
        if (dialog.exec() == QDialog::Accepted)
            path = dialog.selectedFiles().value(0);
    }
    if (path.isEmpty()) {
        feedback_->setText(tr("Still recording"));
        return false;
    }
    return stopMacro(path);
}

bool MainWindow::stopMacro(const QString &path)
{
    const auto status = core_.run("macro.status");
    if (!status || !status->value("recording", false))
        return false;
    // Written first: a macro that cannot be saved is not lost.
    const QByteArray text = QByteArray::fromStdString(
        "-- A draftpad macro: Macro > Run Macro replays it.\n" +
        status->value("script", std::string()));
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) ||
        file.write(text) != text.size() || !file.commit()) {
        macroProblem(tr("The macro could not be saved; still recording"),
                     file.errorString());
        return false;
    }
    core_.run("macro.stop");
    showRecording();
    keepMacro(path);
    feedback_->setText(tr("Saved %1").arg(QDir::toNativeSeparators(path)));
    return true;
}

bool MainWindow::runMacro(const QString &path)
{
    const QString name = QFileInfo(path).fileName();
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        macroProblem(tr("%1 could not be read").arg(name),
                     file.errorString());
        return false;
    }
    const std::string code =
        QString::fromUtf8(file.readAll()).toStdString();
    QString why;
    const auto failed = connect(&core_, &Core::failed, this,
                                [&why](const QString &m) { why = m; });
    const bool ok =
        core_.run("script.run",
                  {{"code", code}, {"name", name.toStdString()}})
            .has_value();
    disconnect(failed);
    keepMacro(path);
    if (!ok) {
        macroProblem(tr("%1 failed; the drawing is unchanged").arg(name),
                     why);
        return false;
    }
    feedback_->setText(tr("Ran %1").arg(name));
    return true;
}

void MainWindow::macroProblem(const QString &title, const QString &why)
{
    feedback_->setText(title);
    auto *box = new QMessageBox(QMessageBox::Warning, tr("Macro"), title,
                                QMessageBox::Ok, this);
    box->setObjectName("macroProblem");
    box->setTextFormat(Qt::PlainText);
    box->setInformativeText(why);
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->open();
}

bool MainWindow::letMacroGo()
{
    const auto status = core_.run("macro.status");
    if (!status || status->value("script", std::string()).empty())
        return true;
    const auto answer = QMessageBox::question(
        this, tr("Macro being recorded"),
        tr("A macro is being recorded. Save it?"),
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
    if (answer == QMessageBox::Save)
        return askStopMacro();
    return answer == QMessageBox::Discard;
}
