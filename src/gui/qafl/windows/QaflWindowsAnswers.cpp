/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "QaflWindows_p.h"

#include "gui/MessageBox.h"

#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QMessageBox>
#include <QPushButton>

namespace Qafl::Windows
{
    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::Windows)
        };

        // What the buttons of one question say: the act itself, never a plain yes or no.
        struct Answers
        {
            const char* context = nullptr;
            const char* title = nullptr;
            std::vector<std::pair<MessageBox::Button, const char*>> words = {};
            MessageBox::Button main = MessageBox::NoButton; // where the safe one is not the first
            MessageBox::Button loses = MessageBox::NoButton;
            MessageBox::Button harmless = MessageBox::NoButton; // where nothing is lost behind a red word
            MessageBox::Button leave = MessageBox::NoButton; // where no answer is a plain way out
        };

        const std::vector<Answers>& answers()
        {
            using B = MessageBox;
            // Where the question is asked, its title in the code, and the words for its buttons. After those comes
            // the safe answer where that is not the first, then the one that loses something.
            // A question that is not here keeps the words it came with.
            static const std::vector<Answers> all{
                {"BrowserService",
                 "KeePassXC - Create a new group",
                 {{B::Yes, QT_TRANSLATE_NOOP("Qafl::Windows", "Make it")}, {B::No, QT_TRANSLATE_NOOP("Qafl::Windows", "Don't")}}},
                {"BrowserService",
                 "KeePassXC - Delete entry",
                 {{B::Yes, QT_TRANSLATE_NOOP("Qafl::Windows", "Delete")}, {B::No, QT_TRANSLATE_NOOP("Qafl::Windows", "Keep it")}},
                 B::NoButton,
                 B::Yes},
                {"BrowserService", "KeePassXC - Update Entry", {{B::Save, QT_TRANSLATE_NOOP("Qafl::Windows", "Update it")}}},
                {"ApplicationSettingsWidget",
                 "Confirm Reset",
                 {{B::Reset, QT_TRANSLATE_NOOP("Qafl::Windows", "Go back to defaults")}}},
                {"DatabaseOpenWidget",
                 "KeePassXC database file selected",
                 {{B::Yes, QT_TRANSLATE_NOOP("Qafl::Windows", "Use it anyway")},
                  {B::Cancel, QT_TRANSLATE_NOOP("Qafl::Windows", "Choose another")}},
                 B::Cancel},
                {"KeyFileEditWidget",
                 "Suspicious Key File",
                 {{B::Continue, QT_TRANSLATE_NOOP("Qafl::Windows", "Use it anyway")},
                  {B::Cancel, QT_TRANSLATE_NOOP("Qafl::Windows", "Choose another")}},
                 B::Cancel},
                {"DatabaseSettingsWidgetDatabaseKey",
                 "Weak password",
                 {{B::ContinueWithWeakPass, QT_TRANSLATE_NOOP("Qafl::Windows", "Use it anyway")},
                  {B::Cancel, QT_TRANSLATE_NOOP("Qafl::Windows", "Make it stronger")}},
                 B::Cancel},
                {"DatabaseTabWidget",
                 "Export Confirmation",
                 {{B::Yes, QT_TRANSLATE_NOOP("Qafl::Windows", "Write the file")}, {B::No, QT_TRANSLATE_NOOP("Qafl::Windows", "Cancel")}},
                 B::NoButton,
                 B::Yes},
                {"ReportsWidgetPasskeys",
                 "Export Confirmation",
                 {{B::Yes, QT_TRANSLATE_NOOP("Qafl::Windows", "Go on")}, {B::No, QT_TRANSLATE_NOOP("Qafl::Windows", "Cancel")}}},
                {"PasskeyExporter",
                 "Overwrite Existing File?",
                 {{B::Yes, QT_TRANSLATE_NOOP("Qafl::Windows", "Replace it")}, {B::No, QT_TRANSLATE_NOOP("Qafl::Windows", "Keep it")}},
                 B::NoButton,
                 B::Yes},
                {"DatabaseWidget",
                 "Confirm Auto-Type",
                 {{B::Yes, QT_TRANSLATE_NOOP("Qafl::Windows", "Type it")}, {B::No, QT_TRANSLATE_NOOP("Qafl::Windows", "Cancel")}}},
                {"DatabaseWidget", "Confirm Delete Group", {{B::Delete, QT_TRANSLATE_NOOP("Qafl::Windows", "Delete for good")}}},
                {"DatabaseWidget",
                 "Lock Database?",
                 {{B::Discard, QT_TRANSLATE_NOOP("Qafl::Windows", "Lock anyway")},
                  {B::Cancel, QT_TRANSLATE_NOOP("Qafl::Windows", "Keep editing")}}},
                {"DatabaseWidget",
                 "File has changed",
                 {{B::Yes, QT_TRANSLATE_NOOP("Qafl::Windows", "Show it")}, {B::No, QT_TRANSLATE_NOOP("Qafl::Windows", "Not now")}}},
                {"DatabaseWidget",
                 "Reload database",
                 {{B::Overwrite, QT_TRANSLATE_NOOP("Qafl::Windows", "Keep only mine")},
                  {B::Ignore, QT_TRANSLATE_NOOP("Qafl::Windows", "Keep mine for now")},
                  {B::Discard, QT_TRANSLATE_NOOP("Qafl::Windows", "Take the other")}}},
                {"MainWindow",
                 "Check for updates on startup?",
                 {{B::Yes, QT_TRANSLATE_NOOP("Qafl::Windows", "Look for them")}, {B::No, QT_TRANSLATE_NOOP("Qafl::Windows", "No thanks")}}},
                {"MainWindow",
                 "Restart Application?",
                 {{B::Yes, QT_TRANSLATE_NOOP("Qafl::Windows", "Start again")}, {B::No, QT_TRANSLATE_NOOP("Qafl::Windows", "Later")}}},
                {"QObject",
                 "Confirm Replace Entry References",
                 {{B::Overwrite, QT_TRANSLATE_NOOP("Qafl::Windows", "Copy, then delete")},
                  {B::Skip, QT_TRANSLATE_NOOP("Qafl::Windows", "Keep this one")},
                  {B::Delete, QT_TRANSLATE_NOOP("Qafl::Windows", "Delete anyway")}},
                 B::Overwrite,
                 B::NoButton,
                 B::Overwrite,
                 B::Skip},
                {"QObject",
                 "Shortcut Conflict",
                 {{B::Overwrite, QT_TRANSLATE_NOOP("Qafl::Windows", "Use them here")},
                  {B::Discard, QT_TRANSLATE_NOOP("Qafl::Windows", "Leave them")}},
                 B::Overwrite,
                 B::NoButton,
                 B::Overwrite,
                 B::Discard},
                {"CsvImportWidget", "No Title Selected", {{B::Continue, QT_TRANSLATE_NOOP("Qafl::Windows", "Import anyway")}}},
                {"DatabaseSettingsWidgetBrowser",
                 "Delete the selected key?",
                 {{B::Yes, QT_TRANSLATE_NOOP("Qafl::Windows", "Disconnect it")}}},
                {"DatabaseSettingsWidgetBrowser",
                 "Disconnect all browsers",
                 {{B::Yes, QT_TRANSLATE_NOOP("Qafl::Windows", "Disconnect them")}}},
                {"DatabaseSettingsWidgetBrowser",
                 "Forget all site-specific settings on entries",
                 {{B::Yes, QT_TRANSLATE_NOOP("Qafl::Windows", "Forget them")}}},
                {"DatabaseSettingsWidgetBrowser",
                 "Refresh database ID",
                 {{B::Yes, QT_TRANSLATE_NOOP("Qafl::Windows", "Give it a new one")}}},
                {"DatabaseSettingsWidgetGeneral",
                 "Delete Recycle Bin",
                 {{B::Delete, QT_TRANSLATE_NOOP("Qafl::Windows", "Delete for good")}, {B::No, QT_TRANSLATE_NOOP("Qafl::Windows", "Leave them there")}}},
                {"DatabaseSettingsWidgetMaintenance",
                 "Confirm Deletion",
                 {{B::Skip, QT_TRANSLATE_NOOP("Qafl::Windows", "Only the unused")}},
                 B::Delete,
                 B::NoButton,
                 B::NoButton,
                 B::Skip},
                {"EditEntryWidget",
                 "Auto-Type Validation Error",
                 {{B::Yes, QT_TRANSLATE_NOOP("Qafl::Windows", "Correct it")}, {B::No, QT_TRANSLATE_NOOP("Qafl::Windows", "Save it anyway")}}},
                {"EditEntryWidget",
                 "Remove Spaces in Password?",
                 {{B::Remove, QT_TRANSLATE_NOOP("Qafl::Windows", "Remove it")}, {B::Cancel, QT_TRANSLATE_NOOP("Qafl::Windows", "Keep it")}},
                 B::Remove,
                 B::NoButton,
                 B::Remove},
                {"EditEntryWidget",
                 "Unsaved Changes",
                 {{B::Discard, QT_TRANSLATE_NOOP("Qafl::Windows", "Drop them")},
                  {B::Cancel, QT_TRANSLATE_NOOP("Qafl::Windows", "Keep editing")}}},
                {"EditGroupWidget",
                 "Keep the changes to this folder?",
                 {{B::Discard, QT_TRANSLATE_NOOP("Qafl::Windows", "Drop them")},
                  {B::Cancel, QT_TRANSLATE_NOOP("Qafl::Windows", "Keep editing")}}},
                {"DatabaseSettingsWidgetRemote",
                 "Save Remote Settings",
                 {{B::Discard, QT_TRANSLATE_NOOP("Qafl::Windows", "Drop them")}}},
                {"EntryAttachmentsWidget",
                 "Confirm Overwrite Attachment",
                 {{B::No, QT_TRANSLATE_NOOP("Qafl::Windows", "Keep the old one")}}},
                {"EntryAttachmentsWidget",
                 "Confirm Attachment",
                 {{B::Yes, QT_TRANSLATE_NOOP("Qafl::Windows", "Add it")}, {B::No, QT_TRANSLATE_NOOP("Qafl::Windows", "Leave it out")}}},
                {"EntryAttachmentsWidget",
                 "Attachment modified",
                 {{B::Save, QT_TRANSLATE_NOOP("Qafl::Windows", "Keep it")}, {B::Discard, QT_TRANSLATE_NOOP("Qafl::Windows", "Drop it")}}},
            };
            return all;
        }
    } // namespace

    void sayAnswers(QMessageBox* question, const QDialogButtonBox* box)
    {
        const auto buttonFor = [box](MessageBox::Button answer) -> QPushButton* {
            for (auto* button : box->buttons()) {
                if (button->property("qaflAnswer").toInt() == static_cast<int>(answer)) {
                    return qobject_cast<QPushButton*>(button);
                }
            }
            return nullptr;
        };
        if (auto* leave = buttonFor(MessageBox::Discard)) {
            leave->setText(Text::tr("Don't save"));
        }
        const auto title = question->windowTitle();
        for (const auto& known : answers()) {
            if (title != QCoreApplication::translate(known.context, known.title)) {
                continue;
            }
            for (const auto& [answer, words] : known.words) {
                if (auto* button = buttonFor(answer)) {
                    button->setText(QCoreApplication::translate("Qafl::Windows", words));
                }
            }
            for (const auto& [answer, mark] : {std::pair{known.main, MainAnswer},
                                               std::pair{known.loses, "qaflLosing"},
                                               std::pair{known.harmless, "qaflHarmless"},
                                               std::pair{known.leave, WayOut}}) {
                if (auto* button = answer == MessageBox::NoButton ? nullptr : buttonFor(answer)) {
                    button->setProperty(mark, true);
                }
            }
            if (auto* leave = known.leave == MessageBox::NoButton ? nullptr : buttonFor(known.leave)) {
                question->setEscapeButton(leave);
            }
            return;
        }
    }
} // namespace Qafl::Windows
