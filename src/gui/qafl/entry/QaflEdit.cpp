/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "gui/qafl/entry/QaflEdit.h"
#include "gui/qafl/entry/QaflEditCard_p.h"
#include "gui/styles/qafl/QaflMetrics.h"

#include "gui/styles/qafl/QaflIcons.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/qafl/shell/QaflLayout.h"
#include "gui/qafl/home/QaflNewItem.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/settings/QaflSettingsPages.h"
#include "gui/styles/qafl/QaflType.h"
#include "gui/qafl/entry/QaflTypeCards.h"
#include "gui/qafl/safety/QaflWatchtower.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/PasswordHealth.h"
#include "core/Totp.h"
#include "gui/DatabaseWidget.h"
#include "gui/EditWidget.h"
#include "gui/Icons.h"
#include "gui/MainWindow.h"
#include "gui/PasswordGeneratorWidget.h"
#include "gui/PasswordWidget.h"
#include "gui/TotpSetupDialog.h"
#include "gui/entry/EntryAttachmentsWidget.h"
#include "gui/entry/EntryView.h"
#include "gui/group/GroupView.h"
#include "gui/tag/TagsEdit.h"

#include <QAction>
#include <QAbstractItemView>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QGroupBox>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QScreen>
#include <QScopedValueRollback>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QStyle>
#include <QTextDocument>
#include <QTimer>
#include <QTextEdit>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <memory>
#include <optional>

namespace Qafl::Edit
{
    using detail::Card;
    using detail::CardProperty;
    using detail::forwardingToFullEditor;
    using detail::PreserveSearchProperty;

    namespace detail
    {
        DatabaseWidget* forwardingToFullEditor = nullptr;
    }

    namespace
    {
        Card* editor(const DatabaseWidget* database)
        {
            return database ? static_cast<Card*>(database->property(CardProperty).value<QObject*>()) : nullptr;
        }
    }

    void styleFullEditor(EditWidget* editor)
    {
        if (!isActive()) {
            return;
        }

        if (!editor->property("qaflFullEditor").toBool()) {
            editor->setProperty("qaflFullEditor", true);
            const auto categories = editor->findChild<QListWidget*>("categoryList");
            SettingsPages::configureCategoryList(categories);
            SettingsPages::updateSidebarWidth(categories);
            SettingsPages::polishUpstreamWidgets(editor);
            auto headline = editor->headlineLabel();
            headline->setWordWrap(true);
            headline->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            headline->setAlignment(QStyle::visualAlignment(editor->layoutDirection(), Qt::AlignLeading)
                                   | Qt::AlignVCenter);

            if (const auto main = editor->findChild<QScrollArea*>("EditEntryWidgetMain")) {
                main->widget()->setMaximumWidth(Metrics::s(820));
                main->setAlignment(Qt::AlignLeading | Qt::AlignTop);
            }
            if (const auto notes = editor->findChild<QPlainTextEdit*>("notesEdit")) {
                notes->setMaximumHeight(Metrics::s(224));
                if (const auto form = qobject_cast<QGridLayout*>(notes->parentWidget()->layout())) {
                    form->setRowStretch(form->rowCount(), 1);
                }
            }
            for (const auto* name : {"notesEdit", "attributesEdit"}) {
                if (const auto field = editor->findChild<QAbstractScrollArea*>(QLatin1String(name))) {
                    SettingsPages::styleProperty(field, "qaflEditorField", true);
                }
            }
        }

        // Hide the redundant Apply button and unify terminology with the in-place editor.
        editor->showApplyButton(false);
        if (auto* buttons = editor->findChild<QDialogButtonBox*>(QStringLiteral("buttonBox"))) {
            if (auto* apply = buttons->button(QDialogButtonBox::Apply)) {
                apply->hide();
            }
        }
        if (auto* urlLabel = editor->findChild<QLabel*>(QStringLiteral("urlLabel"))) {
            urlLabel->setText(QCoreApplication::translate("Qafl::Edit::Card", "&Website:"));
        }
        if (auto* exclude = editor->findChild<QCheckBox*>(QStringLiteral("excludeReportsCheckBox"))) {
            exclude->setText(QCoreApplication::translate("Qafl::Edit::Card", "Exclude from Safety check"));
        }
        if (auto* attrsBox = editor->findChild<QGroupBox*>(QStringLiteral("attributesBox"))) {
            attrsBox->setTitle(QCoreApplication::translate("Qafl::Edit::Card", "Extra fields"));
        }

        // The standard buttons are recreated when the editor switches to or from history.
        SettingsPages::configureDialogChrome(editor);
    }

    void openFullEditor(DatabaseWidget* database, EditEntryWidget::Page page)
    {
        if (!database || database->isLocked() || !allowLeaving(database)) {
            return;
        }
        const QScopedValueRollback forward(forwardingToFullEditor, database);
        database->switchToEntryEdit();
        if (auto* editor = database->findChild<EditEntryWidget*>(QStringLiteral("editEntryWidget"))) {
            if (editor->isVisible()) {
                editor->switchToPage(page);
            }
        }
    }

    bool beginInPlace(DatabaseWidget* database,
                      Entry* entry,
                      std::function<void()> openFullEditor,
                      bool create,
                      std::function<void(bool)> finishCreate)
    {
        if (forwardingToFullEditor == database || !database->isEntryViewActive()) {
            return false;
        }
        if (auto* card = editor(database)) {
            if (card->entry() == entry) {
                card->focusTitle();
                return true;
            }
            if (!card->allowLeaving()) {
                return true;
            }
        }
        if (!create) {
            database->entryView()->setCurrentEntry(entry);
            if (database->currentSelectedEntry() != entry) {
                return false;
            }
        }
        if (auto* host = Layout::entryEditorHost(database, entry, create)) {
            auto* card = new Card(database, host, entry, std::move(openFullEditor), create, std::move(finishCreate));
            database->setProperty(CardProperty, QVariant::fromValue(static_cast<QObject*>(card)));
            Layout::showEntryEditor(database, card);
            card->focusTitle();
            return true;
        }
        return false;
    }

    bool isEditing(const DatabaseWidget* database)
    {
        return editor(database);
    }

    bool isModified(const DatabaseWidget* database)
    {
        const auto* card = editor(database);
        return card && card->isModified();
    }

    bool deferSearchRefresh(DatabaseWidget* database)
    {
        const bool preserveSelection = database->property(PreserveSearchProperty).toBool();
        if (preserveSelection) {
            database->setProperty(PreserveSearchProperty, {});
        }
        return isEditing(database) || preserveSelection;
    }

    QList<QWidget*> focusOrder(const DatabaseWidget* database)
    {
        auto* card = editor(database);
        return card ? card->focusOrder() : QList<QWidget*>{};
    }

    bool allowLeaving(DatabaseWidget* database)
    {
        auto* card = editor(database);
        return !card || card->allowLeaving();
    }

    bool allowEntrySelection(DatabaseWidget* database, Entry* entry)
    {
        auto* card = editor(database);
        if (!card || entry == card->entry()) {
            return true;
        }
        if (!card->entry() || card->allowLeaving()) {
            return true;
        }
        auto* view = database->entryView();
        const QSignalBlocker blocked(view->selectionModel());
        if (card->isCreating()) {
            view->clearSelection();
        } else {
            view->setCurrentEntry(card->entry());
        }
        view->viewport()->update();
        return false;
    }

    bool allowGroupSelection(DatabaseWidget* database)
    {
        auto* card = editor(database);
        if (!card) {
            return true;
        }
        if (database->currentGroup() != card->group() && card->allowLeaving()) {
            return true;
        }
        auto* view = database->groupView();
        const QSignalBlocker blocked(view->selectionModel());
        view->setCurrentGroup(card->group());
        view->viewport()->update();
        return false;
    }

    bool allowSettings(DatabaseWidget* database, MainWindow* window)
    {
        if (allowLeaving(database)) {
            return true;
        }
        if (auto* action = window->findChild<QAction*>(QStringLiteral("actionSettings"))) {
            const QSignalBlocker blocker(action);
            action->setChecked(false);
        }
        return false;
    }

    void clear(DatabaseWidget* database)
    {
        database->setProperty(PreserveSearchProperty, {});
        if (auto* card = editor(database)) {
            card->retire();
        }
    }
}
