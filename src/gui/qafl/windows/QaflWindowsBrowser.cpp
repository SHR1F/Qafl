/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// What the browser asks, and what belongs to passkeys. The questions come from src/browser, which stays as it is.

#include "QaflWindows_p.h"

#include "gui/Icons.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflNote.h"
#include "gui/styles/qafl/QaflType.h"

#include <QAbstractItemView>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QHeaderView>
#include <QLabel>
#include <QListWidget>
#include <QProgressBar>
#include <QPushButton>
#include <QTableWidget>
#include <QUrl>

namespace Qafl::Windows
{
    using namespace SettingsPages;

    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::Windows)
        };

        // The part of a finished sentence that was put in for %1.
        QString filledIn(const QLabel* label, const char* context, const char* sentence)
        {
            const auto pattern = QCoreApplication::translate(context, sentence);
            const int at = pattern.indexOf(QStringLiteral("%1"));
            const auto text = label ? label->text() : QString();
            return at < 0 ? text : text.mid(at, text.size() - (pattern.size() - 2));
        }

        // "Lumen Bank - sara@example.com" and "Personal (C:\…\personal.kdbx)".
        QStringList nameAndMore(const QString& text)
        {
            if (const int dash = text.lastIndexOf(QStringLiteral(" - ")); dash > 0 && dash + 3 < text.size()) {
                return {text.left(dash), text.mid(dash + 3)};
            }
            if (const int brace = text.indexOf(QStringLiteral(" (")); brace > 0 && text.endsWith(QLatin1Char(')'))) {
                return {text.left(brace), text.mid(brace + 2, text.size() - brace - 3)};
            }
            return {text};
        }

        void chooseFrom(QAbstractItemView* view)
        {
            RowsDelegate::Options options;
            options.ticks = 0;
            options.split = nameAndMore;
            RowsDelegate::install(view, options);
            if (auto* table = qobject_cast<QTableWidget*>(view)) {
                table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
            }
        }

        void showTime(Form& form, QWidget* window)
        {
            auto* bar = window->findChild<QProgressBar*>("progressBar");
            makeThin(bar);
            form.add(bar);
            auto* time = window->findChild<QLabel*>("timeoutLabel");
            Type::apply(time, Type::listSecondary);
            setQuiet(time);
            form.add(time);
        }

        void siteWantsLogins(QWidget* window)
        {
            const auto* site = window->findChild<QLabel*>("siteLabel");
            const auto host = QUrl(site->toolTip()).host();
            Form form(window, Text::tr("Let %1 use these?").arg(ltrIsolate(host.isEmpty() ? site->toolTip() : host)));
            form.say(Text::tr("The browser fills in what you choose here. A press on a row takes it out."));
            auto* table = window->findChild<QTableWidget*>("itemsTable");
            RowsDelegate::Options options;
            options.ticks = 1;
            RowsDelegate::install(table, options);
            table->setSelectionMode(QAbstractItemView::MultiSelection);
            table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Fixed);
            table->horizontalHeader()->setMinimumSectionSize(0);
            table->setColumnWidth(2, Metrics::s(48));
            for (int row = 0; row < table->rowCount(); ++row) {
                if (auto* never = qobject_cast<QPushButton*>(table->cellWidget(row, 2))) {
                    never->setFlat(true);
                    never->setAutoDefault(false);
                    never->setCursor(Qt::PointingHandCursor);
                    never->setAccessibleName(never->toolTip());
                    // A bin would say that the item goes away. It is only not asked about here again.
                    const auto draw = [table, never, row] {
                        const bool taken = table->item(row, 0) && table->item(row, 0)->flags() == Qt::NoItemFlags;
                        never->setIcon(icons()->icon(taken ? QStringLiteral("undo") : QStringLiteral("dialog-close")));
                    };
                    draw();
                    QObject::connect(never, &QPushButton::pressed, never, draw);
                }
            }
            form.add(table);
            auto how = form.rows();
            addSwitch(form.page(),
                      how,
                      window->findChild<QCheckBox*>("rememberDecisionCheckBox"),
                      Text::tr("Don't ask again"),
                      Text::tr("For this website and these items."));
            finalizeSection(how);
            auto* allow = window->findChild<QPushButton*>("allowButton");
            allow->setText(Text::tr("Allow"));
            auto* deny = window->findChild<QPushButton*>("denyButton");
            deny->setText(Text::tr("Don't allow"));
            form.endWith(allow, {}, deny);
            window->setProperty("qaflSheetRoom", 500);
        }

        void whichVault(QWidget* window)
        {
            Form form(window, Text::tr("Which vault should keep it?"));
            form.say(Text::tr("The browser wants to save a login, and more than one vault is open."));
            auto* list = window->findChild<QListWidget*>("itemsList");
            chooseFrom(list);
            form.add(list);
            auto* save = window->findChild<QPushButton*>("okButton");
            save->setText(Text::tr("Save it there"));
            form.endWith(save, {}, window->findChild<QPushButton*>("cancelButton"));
        }

        void passkey(QWidget* window)
        {
            constexpr auto Context = "BrowserPasskeysConfirmationDialog";
            const auto site = ltrIsolate(filledIn(window->findChild<QLabel*>("relyingPartyLabel"), Context, "Relying Party: %1"));
            const auto* user = window->findChild<QLabel*>("usernameLabel");
            const auto name = ltrIsolate(filledIn(user, Context, "Username: %1"));
            const bool signsIn = user->isHidden();
            auto* table = window->findChild<QTableWidget*>("credentialsTable");
            const bool known = !table->isHidden();
            auto* confirm = window->findChild<QPushButton*>("confirmButton");
            auto* update = window->findChild<QPushButton*>("updateButton");
            auto* cancel = window->findChild<QPushButton*>("cancelButton");

            Form form(window,
                      signsIn ? Text::tr("Sign in to %1 with a passkey?").arg(site)
                      : known ? Text::tr("%1 already has a passkey here").arg(site)
                              : Text::tr("Make a passkey for %1?").arg(site));
            form.say(signsIn ? Text::tr("Qafl answers for you. No password is typed or sent.")
                     : known ? Text::tr("Make another one for %1, or replace the one you choose.").arg(name)
                             : Text::tr("%1 signs in there with it from now on, without a password. It is kept in your vault.").arg(name));
            if (known) {
                chooseFrom(table);
                form.add(table);
            }
            showTime(form, window);
            confirm->setText(signsIn ? Text::tr("Sign in") : known ? Text::tr("Make another one") : Text::tr("Make it"));
            update->setText(known ? Text::tr("Replace it") : Text::tr("Add it to an item"));
            cancel->setText(Text::tr("Cancel"));
            form.endWith(confirm, signsIn ? QList<QPushButton*>() : QList<QPushButton*>{update}, cancel);
            window->setProperty("qaflSheetRoom", 500);
        }

        void passkeysToFiles(QWidget* window)
        {
            Form form(window, Text::tr("Save passkeys as files?"));
            auto* note = new Note(window);
            note->set(Note::Kind::Warning,
                      QStringLiteral("dialog-warning"),
                      Text::tr("Whoever has the file can sign in as you"),
                      Text::tr("Keep it only as long as you need it."));
            form.add(note);
            auto* table = window->findChild<QTableWidget*>("itemsTable");
            chooseFrom(table);
            table->setSelectionMode(QAbstractItemView::MultiSelection);
            form.add(table);
            form.say(Text::tr("Each one becomes a file with the name of its item."));
            auto* save = window->findChild<QPushButton*>("exportButton");
            save->setText(Text::tr("Choose a folder…"));
            form.endWith(save, {}, window->findChild<QPushButton*>("cancelButton"));
        }

        void passkeyFromFile(QWidget* window)
        {
            constexpr auto Context = "PasskeyImportDialog";
            const auto site = ltrIsolate(filledIn(window->findChild<QLabel*>("relyingPartyLabel"), Context, "Relying Party: %1"));
            const auto name = ltrIsolate(filledIn(window->findChild<QLabel*>("usernameLabel"), Context, "Username: %1"));
            const auto usual = QCoreApplication::translate(Context, "Import");
            auto* bring = window->findChild<QPushButton*>("importButton");
            // The browser asks with this window too, when a new passkey belongs to an item that is already there.
            const bool fromBrowser = bring->text() != usual;
            Form form(window, fromBrowser ? Text::tr("Where does this passkey belong?") : Text::tr("Bring in this passkey?"));
            form.say(Text::tr("It signs %1 in to %2.").arg(name, site));
            const auto* places = window->findChild<QWidget*>("groupBox");
            if (places && !places->isHidden()) {
                auto where = form.rows();
                const auto add = [&](const char* object, const QString& title) {
                    auto* pick = window->findChild<QComboBox*>(QLatin1String(object));
                    pick->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
                    pick->setMinimumWidth(Metrics::s(240));
                    addLabeledOption(form.page(), where, new QLabel(title, where.card), pick, {});
                };
                add("selectDatabaseCombobBox", Text::tr("Vault"));
                add("selectGroupComboBox", Text::tr("Folder"));
                add("selectEntryComboBox", Text::tr("Item"));
                finalizeSection(where);
            }
            bring->setText(fromBrowser ? Text::tr("Add it there") : Text::tr("Bring it in"));
            form.endWith(bring, {}, window->findChild<QPushButton*>("cancelButton"));
            window->setProperty("qaflSheetRoom", 500);
        }
    } // namespace

    void addBrowserWindows(QHash<QString, Arrange>& windows)
    {
        windows.insert(QStringLiteral("BrowserAccessControlDialog"), siteWantsLogins);
        windows.insert(QStringLiteral("BrowserEntrySaveDialog"), whichVault);
        windows.insert(QStringLiteral("BrowserPasskeysConfirmationDialog"), passkey);
        windows.insert(QStringLiteral("PasskeyExportDialog"), passkeysToFiles);
        windows.insert(QStringLiteral("PasskeyImportDialog"), passkeyFromFile);
    }
} // namespace Qafl::Windows
