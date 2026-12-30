/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef QAFL_VAULTSETTINGS_P_H
#define QAFL_VAULTSETTINGS_P_H

#include "gui/qafl/settings/QaflSettingsPages.h"

#include <QObject>
#include <QPointer>
#include <QVariant>
#include <QVector>

#include <functional>

class DatabaseSettingsDialog;
class DatabaseSettingsWidgetBrowser;
class DatabaseSettingsWidgetDatabaseKey;
class DatabaseSettingsWidgetEncryption;
class KeyComponentWidget;
class QAbstractItemView;
class QComboBox;
class QScrollArea;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSlider;
class QStackedWidget;
class QTabWidget;

namespace Qafl::VaultSettings
{
    // The settings that live in the vault's own file, on three pages: what it is, how it opens and the rest.
    // KeePassXC's pages stay alive behind them, because they load and save everything.
    class Controller final : public QObject
    {
    public:
        explicit Controller(DatabaseSettingsDialog* dialog);

        // The numbers of the pages are the ones KeePassXC goes to when saving stops: the key and its encryption
        // on the second, the commands on the third.
        enum Page
        {
            VaultPage,
            OpeningPage,
            MorePage,
        };

        void showEncryption();
        void showOpening();
        void showCommands();

    protected:
        bool eventFilter(QObject* watched, QEvent* event) override;

    private:
        struct Credential
        {
            QPointer<KeyComponentWidget> widget;
            QPointer<QWidget> row;
            bool set = false;
        };

        void buildPages();
        void buildNavigation();
        void registerPage(const QString& title, const char* icon, const SettingsPages::CalmPage& page);
        void prepareButtons();

        void buildVaultPage(QWidget* general);
        void addAtTheDoor(SettingsPages::CalmPage& page, QWidget* general);
        void addOldVersions(SettingsPages::CalmPage& page, QWidget* general);

        void buildOpeningPage(DatabaseSettingsWidgetDatabaseKey* keys, DatabaseSettingsWidgetEncryption* encryption);
        void addCredential(SettingsPages::Section& section,
                           KeyComponentWidget* widget,
                           const char* name,
                           const QString& title,
                           const QString& detail);
        void showCredential(int index);
        void sayWhatOpensIt();
        void addEncryption(SettingsPages::CalmPage& page, DatabaseSettingsWidgetEncryption* encryption);
        void addEncryptionNumbers(SettingsPages::CalmPage& page, SettingsPages::Section& section);
        void readOpeningTime();
        void chooseOpeningTime(int index);
        void showNumbers(bool shown);

        void buildMorePage(QWidget* browser, QWidget* icons, QWidget* commands, QWidget* sharing, QWidget* secretService);
        void addBrowsers(SettingsPages::CalmPage& page, QWidget* browser);
        void listConnections();
        void addIcons(SettingsPages::CalmPage& page, QWidget* icons);
        void addCommands(SettingsPages::CalmPage& page, QWidget* commands);
        void addSharing(SettingsPages::CalmPage& page, QWidget* sharing, QWidget* secretService);
        ListRow* addFolded(SettingsPages::CalmPage& page,
                           SettingsPages::Section& section,
                           const char* name,
                           const QString& icon,
                           const QString& title,
                           const QString& detail,
                           QWidget* content);

        QVariantList choices() const;
        void leave();

        DatabaseSettingsDialog* const m_dialog;
        QListWidget* const m_categories;
        QStackedWidget* const m_stack;
        QPointer<QPushButton> m_back;
        QVariantList m_before;
        bool m_built = false;
        bool m_asking = false;

        QVector<Credential> m_credentials;
        QLabel* m_opensWith = nullptr;
        QScrollArea* m_openingScroll = nullptr;
        SettingsPages::Section m_encryption;
        QTabWidget* m_encryptionTabs = nullptr;
        QSlider* m_openingSlider = nullptr;
        QComboBox* m_openingTime = nullptr;
        QComboBox* m_format = nullptr;
        QLabel* m_formatWords = nullptr;
        QVector<QPair<QWidget*, QWidget*>> m_numberRows; // a row and the control in it
        bool m_numbersShown = false;

        QScrollArea* m_moreScroll = nullptr;
        SettingsPages::Section m_browsers;
        QAbstractItemView* m_browserKeys = nullptr;
        QWidget* m_browserPage = nullptr;
        QVector<QWidget*> m_browserRows;
        ListRow* m_commands = nullptr;
        ListRow* m_secretService = nullptr;
        QPointer<QWidget> m_commandsPage;
    };
} // namespace Qafl::VaultSettings

#endif // QAFL_VAULTSETTINGS_P_H
