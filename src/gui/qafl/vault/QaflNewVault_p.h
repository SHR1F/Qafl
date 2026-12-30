/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef QAFL_NEWVAULT_P_H
#define QAFL_NEWVAULT_P_H

#include "gui/qafl/settings/QaflSettingsPages.h"
#include "gui/qafl/vault/QaflNewVault.h"

#include <QObject>

#include <functional>

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QScrollArea;

namespace Qafl
{
    class CloudAccount;
    class ListRow;
    class Note;

    namespace Wizards
    {
        class Tile;
        class TileGrid;
    } // namespace Wizards
} // namespace Qafl

namespace Qafl::NewVault
{
    // Where the vault is kept: on this computer, in a folder that something else syncs, in a cloud account,
    // or in a folder of one's own choice.
    class Place final : public QObject
    {
    public:
        Place(SettingsPages::CalmPage& page, QObject* parent);

        // Called when another place is chosen.
        std::function<void()> changed;

        void setVaultName(const QString& name);
        // More than one device can reach it there.
        bool isShared() const;
        // Says what is missing, next to it.
        bool isSettled();
        void describe(CreationIntent& intent) const;
        // Stops a sign-in that waits for the browser.
        void stop();
        // Forgets what was typed, for the window's end.
        void wipe();

    private:
        enum class Kind
        {
            Computer,
            Synced,
            Account,
            Elsewhere,
        };
        struct Choice
        {
            Kind kind;
            QString folder;
            Wizards::Tile* tile;
        };

        void addChoice(Kind kind, const QString& glyph, const QString& title, const QString& detail, const QString& folder);
        void addAccount(SettingsPages::CalmPage& page);
        void choose(int index);
        bool askFolder(QString& folder);
        void changeFolder();
        void showProvider();
        void sayWhere();
        void complain(const QString& problem);
        QString folder() const;
        bool staysHere() const;
        const Choice& chosen() const;

        QScrollArea* const m_scroll;
        Wizards::TileGrid* m_grid = nullptr;
        QButtonGroup* m_group = nullptr;
        QList<Choice> m_choices;
        int m_chosen = 0;
        QString m_name;
        ListRow* m_file = nullptr;
        Note* m_problem = nullptr;
        QString m_folder; // for the copy of a vault in a cloud account
        QWidget* m_accountRows = nullptr;
        QComboBox* m_provider = nullptr;
        QCheckBox* m_keepCopy = nullptr;
        CloudAccount* m_account = nullptr;
    };
} // namespace Qafl::NewVault

#endif // QAFL_NEWVAULT_P_H
