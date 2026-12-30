/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gui/qafl/vault/QaflNewVault.h"

#include "config-keepassx.h"
#include "core/Config.h"
#include "core/Database.h"
#include "gui/ApplicationSettingsWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/qafl/entry/QaflEmergencySheet.h"
#include "gui/qafl/settings/QaflSettingsPages.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/qafl/windows/QaflWindowForm.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflRows.h"
#include "gui/styles/qafl/QaflSheet.h"
#include "quickunlock/QuickUnlockInterface.h"

#include <QAction>
#include <QCoreApplication>
#include <QDialog>
#include <QDir>
#include <QFileInfo>
#include <QPointer>
#include <QPushButton>

namespace Qafl::NewVault
{
    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::VaultReady)
        };

        bool opensWithoutPassword()
        {
            try {
                return config()->get(Config::Security_QuickUnlock).toBool() && getQuickUnlock()->isAvailable();
            } catch (...) {
                return false;
            }
        }

        QString whereItIs(const DatabaseWidget* vault, const CreationIntent& intent)
        {
            const auto file = vault->database()->filePath();
            auto place = isolateLtr(QDir::toNativeSeparators(QFileInfo(file).absolutePath()));
#ifdef KPXC_FEATURE_NETWORK
            if (intent.storageMode == Cloud::StorageMode::CloudOnly) {
                place = intent.displayProvider;
            }
#else
            Q_UNUSED(intent)
#endif
            return config()->get(Config::AutoSaveAfterEveryChange).toBool()
                       ? Text::tr("It is kept in %1 and saves itself after every change.").arg(place)
                       : Text::tr("It is kept in %1.").arg(place);
        }

        void openBrowserSettings(QWidget* window)
        {
            auto* settings = window->findChild<ApplicationSettingsWidget*>(QStringLiteral("settingsWidget"));
            auto* open = window->findChild<QAction*>(QStringLiteral("actionSettings"));
            if (!settings || !open) {
                return;
            }
            if (!settings->isVisible()) {
                open->trigger();
            }
            SettingsPages::openSection(settings, QStringLiteral("browser"));
        }
    } // namespace

    void showReady(DatabaseWidget* vault, const CreationIntent& intent)
    {
        if (!isActive() || !intent.kept) {
            return;
        }
        auto* dialog = new QDialog(vault->window());
        dialog->setObjectName(QStringLiteral("qaflVaultReady"));
        dialog->setProperty("qaflSheetRoom", 500);
        Sheet::deleteAfterUse(dialog);
        Windows::Form form(dialog, Text::tr("Your vault is ready"));
        form.say(whereItIs(vault, intent));

        auto rows = form.rows(Text::tr("Worth doing now"));
        const auto add = [&](const char* name, const char* icon, const QString& title, const QString& detail) {
            return SettingsPages::addActionRow(form.page(), rows, name, QLatin1String(icon), title, detail);
        };
        const QPointer<DatabaseWidget> there(vault);
#ifdef KPXC_FEATURE_BROWSER
        if (!config()->get(Config::Browser_Enabled).toBool()) {
            auto* browser = add("qaflReadyBrowser",
                                "web",
                                Text::tr("Fill in your browser"),
                                Text::tr("Qafl puts the username and the password in for you."));
            QObject::connect(browser, &ListRow::clicked, dialog, [dialog, there] {
                dialog->accept();
                if (there) {
                    openBrowserSettings(there->window());
                }
            });
        }
#endif
        auto* sheet = add("qaflReadySheet",
                          "health",
                          Text::tr("Print an emergency sheet"),
                          Text::tr("Where the vault is, and what to do if this computer is lost."));
        QObject::connect(sheet, &ListRow::clicked, dialog, [dialog, there] {
            if (there && !there->isLocked()) {
                EmergencySheet::showDialog(dialog, EmergencySheet::readFacts(there->database().data()));
            }
        });
        if (opensWithoutPassword()) {
#ifdef Q_OS_MACOS
            const auto name = Text::tr("Touch ID");
            const auto detail = Text::tr("Opens the vault with your finger, once you have typed the password here.");
#else
            const auto name = Text::tr("Windows Hello");
            const auto detail = Text::tr("Your face, fingerprint or PIN opens it, once you have typed the password here.");
#endif
            auto* hello = add("qaflReadyHello", "fingerprint", name, detail);
            hello->setPressable(false);
            hello->setEnd(ListRow::End::Nothing);
        }
        SettingsPages::finalizeSection(rows);

        auto* go = new QPushButton(Text::tr("Go to my vault"), dialog);
        go->setObjectName(QStringLiteral("qaflReadyGo"));
        QObject::connect(go, &QPushButton::clicked, dialog, &QDialog::accept);
        form.endWith(go, {}, nullptr);
        dialog->open();
        go->setFocus(Qt::OtherFocusReason);
    }
} // namespace Qafl::NewVault
