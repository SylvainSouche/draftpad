/// @file DeletionPanel.h
/// The deletion panel: the features that depend on what is deleted,
/// listed; each one in turn is shown in the view, and is given new
/// inputs, clicked in the view, or is deleted too. Nothing changes
/// until every one is resolved and the deletion is confirmed: the
/// core then deletes and resolves in one step. Cancel, at any time,
/// changes nothing.
#pragma once

#include "ToolController.h"

#include <QDialog>

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

class QLabel;
class QListWidget;
class QPushButton;

/// Asks what becomes of each feature that depends on a deleted one.
class DeletionPanel : public QDialog {
    Q_OBJECT
public:
    /// command and params: the deletion (feature.delete, edit.cut,
    /// tab.delete, layer.delete); conflicts: its dependents, as the
    /// core lists them ({id, name, type, dependsOn}).
    DeletionPanel(Core &core, ToolController &tools, std::string command,
                  nlohmann::json params, const nlohmann::json &conflicts,
                  QWidget *parent = nullptr);
    ~DeletionPanel() override;

    /// Makes a dependent the one being resolved: shown in the view.
    void choose(int row);
    /// A click in the view: the current dependent's next new input.
    void take(const ToolController::Pick &k);
    /// Deletes the current dependent too.
    void deleteCurrent();
    /// Runs the deletion, resolved as chosen.
    void confirm();
    /// Deletes every dependent too.
    void cascade();
    QListWidget &list() { return *list_; }
    QPushButton &okButton() { return *ok_; }

    /// Closes it, giving the view's clicks back to the commands.
    void done(int result) override;

signals:
    /// The deletion was done. (No json in a signal: with mingw, Qt's
    /// meta-types meet json's implicit conversions and Windows' MSG.)
    void deleted();

private:
    /// A dependent: what it uses that is deleted, each with its new
    /// input once given; or deleted too.
    struct Dependent {
        std::string id;
        QString name;
        std::vector<std::string> uses; ///< deleted inputs, in order
        std::map<std::string, nlohmann::json> replace;
        bool remove = false;
        bool resolved() const
        {
            return remove || replace.size() == uses.size();
        }
    };
    void refresh();
    /// Adds the dependents a core's has-dependents error lists; whether
    /// any was new.
    bool addConflicts(const nlohmann::json &conflicts);
    /// The deleted input the current dependent needs a new one for.
    std::optional<std::string> pending() const;
    void run(nlohmann::json params);

    Core &core_;
    ToolController &tools_;
    std::string command_;
    nlohmann::json params_;
    std::vector<Dependent> dependents_;
    int current_ = 0;
    QListWidget *list_;
    QLabel *what_, *error_;
    QPushButton *ok_, *remove_;
};
