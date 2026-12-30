/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// The small windows that belong to an item or to the vault.

#include "QaflWindows_p.h"

#include "core/Merger.h"
#include "gui/qafl/settings/QaflSettingsPicks.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflNote.h"
#include "gui/styles/qafl/QaflType.h"

#include <QAbstractItemView>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QGroupBox>
#include <QHeaderView>
#include <QLabel>
#include <QFileInfo>
#include <QLineEdit>
#include <QMenu>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpression>
#include <QScreen>
#include <QSpinBox>
#include <QSplitter>
#include <QStackedWidget>
#include <QTableView>
#include <QTableWidget>
#include <QTextEdit>
#include <QToolButton>

namespace Qafl::Windows
{
    using namespace SettingsPages;

    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::Windows)
        };

        QPushButton* standard(QWidget* window, QDialogButtonBox::StandardButton which, const QString& words)
        {
            auto* box = window->findChild<QDialogButtonBox*>();
            auto* button = box ? box->button(which) : nullptr;
            if (button) {
                button->setText(words);
            }
            return button;
        }

        QWidget* buttons(QWidget* window)
        {
            return window->findChild<QDialogButtonBox*>();
        }

        void copyOfAnItem(QWidget* window)
        {
            Form form(window, Text::tr("Make a copy"));
            auto what = form.rows();
            addSwitch(form.page(),
                      what,
                      window->findChild<QCheckBox*>("titleClone"),
                      Text::tr("Say that it is a copy"),
                      Text::tr("With “Clone” after the title."));
            addSwitch(form.page(),
                      what,
                      window->findChild<QCheckBox*>("referencesClone"),
                      Text::tr("Keep them linked"),
                      Text::tr("The copy takes its username and password from the first one, also after a change."));
            addSwitch(form.page(),
                      what,
                      window->findChild<QCheckBox*>("historyClone"),
                      Text::tr("Copy its old versions too"),
                      Text::tr("Everything the item was before."));
            finalizeSection(what);
            standard(window, QDialogButtonBox::Ok, Text::tr("Make the copy"));
            form.endWith(buttons(window));
        }

        void codeSetup(QWidget* window)
        {
            auto* wrong = window->findChild<QLabel*>("invalidKeyLabel");
            const bool broken = wrong && !wrong->isHidden();
            Form form(window, Text::tr("Set up a one-time code"));
            auto* key = window->findChild<QLineEdit*>("seedEdit");
            key->setPlaceholderText(QStringLiteral("JBSW Y3DP EHPK 3PXP"));
            setLtrText(key);
            if (broken) {
                auto* note = new Note(window);
                note->set(Note::Kind::Warning, QStringLiteral("dialog-warning"), Text::tr("This key makes no codes"), Text::tr("Copy it from the site once more."));
                form.add(note);
            }
            form.addField(Text::tr("Setup key"), key, Text::tr("The site shows it beside the QR code, often under “can't scan it?”."));

            auto how = form.rows();
            auto* kind = addChoice(form.page(), how, "qaflCodeKind", Text::tr("Kind of code"), Text::tr("Nearly every site uses the first one."));
            kind->addItems({Text::tr("6 digits, every 30 seconds"), Text::tr("For Steam"), Text::tr("Set the numbers myself")});
            Picks::follow(kind,
                          {window->findChild<QRadioButton*>("radioDefault"),
                           window->findChild<QRadioButton*>("radioSteam"),
                           window->findChild<QRadioButton*>("radioCustom")});
            const auto number = [&](const char* name, const QString& title) {
                auto* control = window->findChild<QWidget*>(QLatin1String(name));
                addLabeledOption(form.page(), how, new QLabel(title, how.card), control, {}, false, true);
                control->setMinimumWidth(Metrics::s(120));
                return control->parentWidget();
            };
            const QList<QWidget*> numbers = {number("digitsSpinBox", Text::tr("Length")),
                                             number("stepSpinBox", Text::tr("A new code every")),
                                             number("algorithmComboBox", Text::tr("Algorithm"))};
            finalizeSection(how);
            // They stood in a block of their own that was switched on and off as a whole.
            const auto show = [kind, numbers, window] {
                for (auto* row : numbers) {
                    row->setVisible(kind->currentIndex() == 2);
                    row->setEnabled(true);
                    for (auto* control : row->findChildren<QWidget*>()) {
                        control->setEnabled(true);
                    }
                }
                Q_UNUSED(window)
            };
            show();
            QObject::connect(kind, &QComboBox::currentIndexChanged, kind, show);
            standard(window, QDialogButtonBox::Ok, Text::tr("Save"));
            form.endWith(buttons(window));
        }

        void codeNow(QWidget* window)
        {
            Form form(window, Text::tr("One-time code"));
            auto* code = window->findChild<QLabel*>("totpLabel");
            Type::apply(code, Type::verificationCode);
            code->setAlignment(Qt::AlignCenter);
            code->setLayoutDirection(Qt::LeftToRight);
            form.add(code);
            auto* bar = window->findChild<QProgressBar*>("progressBar");
            makeThin(bar);
            form.add(bar);
            auto* time = window->findChild<QLabel*>("timerLabel");
            Type::apply(time, Type::listSecondary);
            setQuiet(time);
            form.add(time);
            form.endWith(buttons(window));
        }

        int roomBelow(const QWidget* window)
        {
            const auto* host = window->parentWidget() ? window->parentWidget()->window() : window;
            return host->screen() ? host->screen()->availableGeometry().height() : QWIDGETSIZE_MAX;
        }

        void codeForAPhone(QWidget* window)
        {
            Form form(window, Text::tr("Point a phone camera here"));
            form.say(Text::tr("The phone then makes the same codes. The picture holds the secret behind them, so show it to nobody."));
            for (auto* label : window->findChildren<QLabel*>()) {
                if (label->wordWrap() && !label->isHidden() && label->margin() > 0) { // codes that some apps cannot make
                    label->setMargin(0);
                    setQuiet(label);
                    form.add(label);
                }
            }
            auto* picture = window->findChild<QStackedWidget*>();
            // As large as a camera likes it, and smaller where the screen has no room for that.
            picture->setFixedHeight(qBound(Metrics::s(180), roomBelow(window) - Metrics::s(330), Metrics::s(300)));
            form.add(picture);
            for (auto* label : window->findChildren<QLabel*>()) {
                if (label->alignment() == Qt::AlignCenter) { // "Closing in 44 seconds"
                    setQuiet(label);
                    form.add(label);
                }
            }
            form.endWith(buttons(window));
        }

        void icons(QWidget* window)
        {
            Form form(window, Text::tr("Asking websites for their icons"));
            auto* told = window->findChild<QLabel*>("progressLabel");
            Type::apply(told, Type::body);
            setQuiet(told);
            form.add(told);
            auto* bar = window->findChild<QProgressBar*>("progressBar");
            makeThin(bar);
            form.add(bar);
            auto* table = window->findChild<QTableView*>("tableView");
            RowsDelegate::Options options;
            options.rows = 5;
            RowsDelegate::install(table, options);
            table->setSelectionMode(QAbstractItemView::NoSelection);
            table->setFocusPolicy(Qt::NoFocus);
            table->horizontalHeader()->setStretchLastSection(false);
            table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
            form.add(table);
            auto* hint = window->findChild<QLabel*>("fallbackLabel");
            Type::apply(hint, Type::listSecondary);
            setQuiet(hint);
            form.add(hint);
            auto* stop = window->findChild<QPushButton*>("cancelButton");
            stop->setText(Text::tr("Stop"));
            form.endWith(window->findChild<QPushButton*>("closeButton"), {stop}, nullptr);
        }

        void plainPage(QWidget* window)
        {
            Form form(window, Text::tr("Save as a plain page?"));
            auto* note = new Note(window);
            note->set(Note::Kind::Danger,
                      QStringLiteral("dialog-warning"),
                      Text::tr("No lock at all"),
                      Text::tr("Whoever opens the file reads every password in it. Delete it when you are done."));
            form.add(note);
            auto how = form.rows();
            auto* order = window->findChild<QComboBox*>("sortingStrategy");
            addLabeledOption(form.page(), how, new QLabel(Text::tr("Items in order of"), how.card), order, {});
            finalizeSection(how);
            if (auto* write = standard(window, QDialogButtonBox::Ok, Text::tr("Save the page…"))) {
                setLook(write, Look::Danger);
            }
            form.endWith(buttons(window));
        }

        void changesOfAMerge(QWidget* window)
        {
            auto* table = window->findChild<QTableWidget*>("changeTable");
            enum Column
            {
                Folder,
                Title,
                Id,
                Kind,
                Details,
            };
            int added = 0, changed = 0, deleted = 0;
            const auto kind = [](const char* name) { return QCoreApplication::translate("Merger", name); };
            for (int row = 0; row < table->rowCount(); ++row) {
                const auto* item = table->item(row, Kind);
                const auto what = item ? item->text() : QString();
                (what == kind("Added") ? added : what == kind("Deleted") ? deleted : changed) += 1;
                if (auto* details = table->item(row, Details)) { // the one word that comes without a translation
                    static const QRegularExpression history(QStringLiteral("\\bHistory\\b"));
                    details->setText(details->text().replace(history, Text::tr("old versions")));
                }
            }
            auto* cancel = window->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Abort);
            const bool asks = cancel && !cancel->isHidden();
            Form form(window, asks ? Text::tr("Bring these changes in?") : Text::tr("What the merge changed"));
            if (table->rowCount() == 0) {
                form.say(Text::tr("Nothing. Both vaults hold the same."));
            } else {
                QStringList parts;
                if (added) {
                    parts << Text::tr("%n added", "changes of a merge", added);
                }
                if (changed) {
                    parts << Text::tr("%n changed", "changes of a merge", changed);
                }
                if (deleted) {
                    parts << Text::tr("%n deleted", "changes of a merge", deleted);
                }
                form.say(Text::tr("%1. The newer one wins, and what it replaces stays in the item's old versions.").arg(parts.join(Text::tr(", "))));
                RowsDelegate::Options options;
                options.title = Title;
                RowsDelegate::install(table, options);
                table->setColumnHidden(Folder, true);
                table->setColumnHidden(Id, true);
                table->horizontalHeader()->setSectionResizeMode(Title, QHeaderView::Stretch);
                table->horizontalHeader()->setSectionResizeMode(Kind, QHeaderView::ResizeToContents);
                table->horizontalHeader()->setSectionResizeMode(Details, QHeaderView::Stretch);
                form.add(table);
            }
            if (asks) {
                cancel->setText(Text::tr("Cancel"));
            } else {
                if (cancel) { // a button box shows a hidden button again when it changes its style
                    window->findChild<QDialogButtonBox*>()->removeButton(cancel);
                    delete cancel;
                }
                standard(window, QDialogButtonBox::Ok, Text::tr("Close"));
            }
            form.endWith(buttons(window));
        }

        void keyForServers(QWidget* window)
        {
            Form form(window, Text::tr("Make an SSH key"));
            auto what = form.rows();
            const auto add = [&](const char* name, const QString& title, const QString& detail) {
                auto* control = window->findChild<QWidget*>(QLatin1String(name));
                addLabeledOption(form.page(), what, new QLabel(title, what.card), control, detail);
            };
            add("typeComboBox", Text::tr("Kind"), Text::tr("Ed25519 is right for nearly every server."));
            add("bitsComboBox", Text::tr("Size"), {});
            finalizeSection(what);
            auto* comment = window->findChild<QLineEdit*>("commentLineEdit");
            keepTextAtStart(comment);
            form.addField(Text::tr("Comment"), comment, Text::tr("Servers show it beside the key."));
            standard(window, QDialogButtonBox::Ok, Text::tr("Make the key"));
            form.endWith(buttons(window));
        }

        void someCharacters(QWidget* window)
        {
            auto* grid = window->findChild<QGridLayout*>("charsGrid");
            Form form(window, Text::tr("Pick the characters it asks for"));
            form.say(Text::tr("Press them in the order they are asked for. The arrow keys and Enter work too."));
            const std::function<void(QLayout*)> release = [&](QLayout* layout) {
                for (int i = 0; layout && i < layout->count(); ++i) {
                    if (auto* inner = layout->itemAt(i)->layout(); inner == grid) {
                        layout->removeItem(grid);
                        grid->setParent(nullptr);
                        return;
                    } else if (inner) {
                        release(inner);
                    }
                }
            };
            release(window->findChild<QWidget*>("qaflOldOrder")->layout());
            grid->setSpacing(Metrics::s(4));
            form.page().layout->addLayout(grid);
            const int columns = grid->columnCount();
            for (int i = 0; i < grid->count(); ++i) {
                if (auto* button = qobject_cast<QPushButton*>(grid->itemAt(i)->widget())) {
                    setLook(button, Look::Other);
                    button->setAutoDefault(false);
                    button->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
                    button->setMinimumWidth(Metrics::s(columns > 10 ? 28 : 36));
                    button->setAccessibleName(Text::tr("Character %1").arg(i + 1));
                }
            }
            auto* picked = window->findChild<QWidget*>("selectedChars");
            setLtrText(qobject_cast<QLineEdit*>(picked) ? qobject_cast<QLineEdit*>(picked) : picked->findChild<QLineEdit*>());
            form.addField(Text::tr("Picked so far"), picked);
            auto how = form.rows();
            addSwitch(form.page(),
                      how,
                      window->findChild<QCheckBox*>("pressTab"),
                      Text::tr("Press Tab between them"),
                      Text::tr("For sites with one box for each character."));
            finalizeSection(how);
            standard(window, QDialogButtonBox::Ok, Text::tr("Type them"));
            form.endWith(buttons(window));
            window->setProperty("qaflSheetRoom", columns > 10 ? 640 : 500);
        }

        void whatToType(QWidget* window)
        {
            Form form(window, Text::tr("Which one should Qafl type?"));
            auto* search = window->findChild<QLineEdit*>("search");
            search->setPlaceholderText(Text::tr("Search"));
            search->setAccessibleName(Text::tr("Search"));
            form.add(search);
            auto* view = window->findChild<QTableView*>("view");
            RowsDelegate::Options options;
            options.title = 1;
            options.rows = 5;
            RowsDelegate::install(view, options);
            view->setColumnHidden(0, true);
            for (const int column : {1, 2, 3}) {
                view->horizontalHeader()->setSectionResizeMode(column, QHeaderView::Stretch);
            }
            form.add(view);
            auto how = form.rows();
            addSwitch(form.page(),
                      how,
                      window->findChild<QCheckBox*>("searchCheckBox"),
                      Text::tr("Search every item"),
                      Text::tr("Not only the ones that fit this window."));
            finalizeSection(how);
            auto* action = window->findChild<QToolButton*>("action");
            auto* type = new QPushButton(Text::tr("Type it"), window);
            type->setObjectName(QStringLiteral("qaflTypeIt"));
            type->setAutoDefault(false);
            type->setEnabled(action->isEnabled());
            QObject::connect(type, &QPushButton::clicked, action, &QToolButton::click);
            auto* part = new QPushButton(Text::tr("Only a part…"), window);
            part->setAutoDefault(false);
            part->setEnabled(action->isEnabled());
            QObject::connect(part, &QPushButton::clicked, action, [action, part] {
                if (auto* menu = action->menu()) {
                    menu->popup(part->mapToGlobal(part->isRightToLeft() ? part->rect().bottomRight() - QPoint(menu->sizeHint().width(), 0)
                                                                        : part->rect().bottomLeft()));
                }
            });
            form.endWith(type, {part}, window->findChild<QPushButton*>("cancelButton"));
            // The old button knows whether something is chosen.
            class Follow final : public QObject
            {
            public:
                Follow(QWidget* leader, QWidget* follower)
                    : QObject(follower)
                    , m_follower(follower)
                {
                    leader->installEventFilter(this);
                }

            protected:
                bool eventFilter(QObject* watched, QEvent* event) override
                {
                    if (event->type() == QEvent::EnabledChange) {
                        m_follower->setEnabled(static_cast<QWidget*>(watched)->isEnabled());
                    }
                    return false;
                }

            private:
                QWidget* m_follower;
            };
            new Follow(action, type);
            new Follow(action, part);
            window->setProperty("qaflSheetRoom", 640);
        }
        // A kept file that Qafl can show itself. Only a page or a formatted text can look in more than one way.
        void keptFile(QWidget* window, const char* context, const char* title)
        {
            const auto pattern = QCoreApplication::translate(context, title);
            const auto name = window->windowTitle().mid(pattern.indexOf(QStringLiteral("%1")));
            const auto ending = QFileInfo(name).suffix().toLower();
            const bool formatted = QStringList{"md", "markdown", "html", "htm", "xhtml"}.contains(ending);
            auto* file = window->findChild<QWidget*>("attachmentWidget");
            auto* buttons = window->findChild<QDialogButtonBox*>("dialogButtons");
            Form form(window, ltrIsolate(name));
            window->setProperty("qaflFits", false); // a long file may take the whole screen
            for (auto* text : file->findChildren<QTextEdit*>()) {
                styleProperty(text, "qaflFieldFrame", true);
            }
            if (auto* looks = file->findChild<QComboBox*>("typeComboBox")) {
                const QHash<QString, QString> names{{"PlainText", Text::tr("As plain text")},
                                                    {"Html", Text::tr("As a page")},
                                                    {"Markdown", Text::tr("With its formatting")}};
                for (int i = 0; i < looks->count(); ++i) {
                    looks->setItemText(i, names.value(looks->itemText(i), looks->itemText(i)));
                }
                looks->setAccessibleName(Text::tr("How to show it"));
                looks->setSizeAdjustPolicy(QComboBox::AdjustToContents);
                looks->setVisible(formatted);
                file->findChild<QLabel*>("typeLabel")->hide();
            }
            if (auto* split = file->findChild<QSplitter*>(); split && !formatted) {
                split->widget(1)->setVisible(buttons->button(QDialogButtonBox::Close));
                split->widget(0)->setVisible(!buttons->button(QDialogButtonBox::Close));
                // Mirrored, Qt puts a lone part one pixel past the edge.
                for (int i = 0; i < split->count(); ++i) {
                    split->widget(i)->setLayoutDirection(window->layoutDirection());
                }
                split->setLayoutDirection(Qt::LeftToRight);
                file->findChild<QPushButton*>("previewPushButton")->hide();
            }
            for (auto* top : file->findChildren<QHBoxLayout*>("horizontalLayout")) {
                for (int i = 0; i < top->count() && !formatted; ++i) {
                    if (auto* room = top->itemAt(i)->spacerItem(); room && !file->findChild<QWidget*>("imagesView")) {
                        room->changeSize(0, 0); // nothing is left in that line
                    }
                }
                top->invalidate();
            }
            if (auto* line = file->findChild<QFrame*>("line")) {
                line->hide();
            }
            file->setMinimumHeight(Metrics::s(160));
            form.add(file);
            if (buttons->button(QDialogButtonBox::Save)) {
                form.say(Text::tr("Shown from memory. Nothing was written to the disk."));
                standard(window, QDialogButtonBox::Save, Text::tr("Save a copy…"));
                standard(window, QDialogButtonBox::Open, Text::tr("Open with another app"));
            } else {
                standard(window, QDialogButtonBox::Ok, Text::tr("Done"));
            }
            form.endWith(buttons);
        }

        void lookAtFile(QWidget* window)
        {
            keptFile(window, "PreviewEntryAttachmentsDialog", "Preview: %1");
        }

        void editFile(QWidget* window)
        {
            keptFile(window, "EditEntryAttachmentsDialog", "Edit: %1");
        }
    } // namespace

    void addItemWindows(QHash<QString, Arrange>& windows)
    {
        windows.insert(QStringLiteral("PreviewEntryAttachmentsDialog"), lookAtFile);
        windows.insert(QStringLiteral("EditEntryAttachmentsDialog"), editFile);
        windows.insert(QStringLiteral("CloneDialog"), copyOfAnItem);
        windows.insert(QStringLiteral("TotpSetupDialog"), codeSetup);
        windows.insert(QStringLiteral("TotpDialog"), codeNow);
        windows.insert(QStringLiteral("TotpExportSettingsDialog"), codeForAPhone);
        windows.insert(QStringLiteral("IconDownloaderDialog"), icons);
        windows.insert(QStringLiteral("ExportDialog"), plainPage);
        windows.insert(QStringLiteral("MergeDialog"), changesOfAMerge);
        windows.insert(QStringLiteral("OpenSSHKeyGenDialog"), keyForServers);
        windows.insert(QStringLiteral("PickcharsDialog"), someCharacters);
        windows.insert(QStringLiteral("AutoTypeSelectDialog"), whatToType);
    }
} // namespace Qafl::Windows
