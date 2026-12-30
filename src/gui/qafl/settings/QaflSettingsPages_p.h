/*
 *  Copyright (C) 2026 Qafl contributors
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 2 or (at your option)
 *  version 3 of the License.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#ifndef QAFL_SETTINGSPAGES_P_H
#define QAFL_SETTINGSPAGES_P_H

#include "gui/qafl/settings/QaflSettingsPages.h"
#include "gui/qafl/settings/QaflSettingsWidgets_p.h"
#include "gui/styles/qafl/QaflNote.h"
#include "gui/styles/qafl/QaflRows.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QObject>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QStackedWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

#include <functional>

class ApplicationSettingsWidget;

namespace Qafl::SettingsPages::detail
{
        // The eight pages, in the order of the list (DESIGN.md section 17.1).
        enum PageIndex
        {
            GeneralPage = 0,
            LookPage = 1,
            LockingPage = 2,
            BrowserPage = 3,
            BackupPage = 4,
            MovingPage = 5,
            AdvancedPage = 6,
            AboutPage = 7,
            PageCount = 8
        };

        QLabel* makePageTitle(CalmPage& page, const QString& title);
        void dressExtraPage(QWidget* content);

        class SettingsController final : public QObject
        {
        public:
            explicit SettingsController(ApplicationSettingsWidget* dialog);

            void openSectionById(const QString& sectionId);
            QFrame* cloudSyncSlotFrame() const;

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override;

        private:
            struct DetachedPage
        {
                QString title;
                QWidget* widget = nullptr;
            };

            struct BackupFile
            {
                QString path;
                QDateTime time;
                qint64 bytes = 0;
            };

            struct SearchEntry
        {
                int pageIndex = 0;
                QPointer<QWidget> section;
                QPointer<QWidget> row; // none for what stands in a section outside its rows
                QString words;
            };

            void clearSearchIfActive();
            void ensurePagesBuilt();
            void buildPages();
            void recordTabOrder(const QVector<QWidget*>& order);
            void reapplyTabOrders();
            void registerPage(PageIndex id, const QString& title, const char* iconName, QScrollArea* page);
            void buildGeneralPage(QWidget* generalWidget, QWidget* generalContents);
            void addQuickAccessRow(CalmPage& page, Section& section);
            void buildAppearancePage(QWidget* generalWidget, QWidget* generalContents);
            void addThemeCards(CalmPage& page);
            void addAccentRow(CalmPage& page, Section& section);
            void addSizeRows(CalmPage& page, Section& section);
            void nameLanguages();
            void addLanguageRow(CalmPage& page, Section& section, QWidget* generalWidget, QWidget* generalContents);
            void buildAccessibilitySection(CalmPage& page);
            void buildSiteLogosSection(CalmPage& page, QWidget* generalContents);
            void buildSecurityPage(QWidget* securityWidget);
            void addLockingSentence(CalmPage& page, QWidget* securityWidget);
            void addUnlockSection(CalmPage& page, QWidget* securityWidget);
            void addScreenshotRow(CalmPage& page, Section& section);
            void buildBrowserPage(QWidget* browserWidget);
            void attachBrowserWidget(QWidget* browserWidget);
            void buildBrowserRows(QWidget* browserWidget);
            Section addBrowserList(CalmPage& page, QWidget* browserWidget);
            void addPasskeysRow(CalmPage& page, Section& section);
            Section addBrowserAsking(CalmPage& page, QWidget* browserWidget);
            Section addBrowserMatching(CalmPage& page, QWidget* browserWidget);
            Section addBrowserSetup(CalmPage& page, QWidget* browserWidget);
            void addCustomBrowser(CalmPage& page, Section& section, QWidget* browserWidget);
            void buildBackupPage(QWidget* generalWidget, QWidget* generalContents);
            void addSavingSentence(CalmPage& page, QWidget* generalWidget, QWidget* generalContents);
            void addSyncSection(CalmPage& page);
            void addBackupsSection(CalmPage& page, QWidget* generalWidget, QWidget* generalContents);
            void addSavingSection(CalmPage& page, QWidget* generalWidget, QWidget* generalContents);
            void openBackupCopy(const QString& backup);
            void showBackups(const QVector<BackupFile>& backups);
            void buildMovingPage(QPushButton* importSettings, QPushButton* exportSettings, QPushButton* resetSettings);
            void opens(ListRow* row, const char* actionName, bool needsVault = true);
            void leave();
            void buildAboutPage();
            void addAboutHeader(CalmPage& page);
            void buildDisplaySection(CalmPage& page, QWidget* generalContents);
            void buildItemsSection(CalmPage& page, QWidget* generalWidget, QWidget* generalContents);
            void buildPowerSections(CalmPage& page,
                                    QWidget* generalWidget,
                                    QWidget* generalContents,
                                    QWidget* securityWidget);
            void buildAdvancedPage(QWidget* generalWidget,
                                   QWidget* generalContents,
                                   QWidget* securityWidget,
                                   const QVector<DetachedPage>& initialExtras);
            void buildAutoTypeSections(CalmPage& page, QWidget* generalWidget);
            void addAutoTypeShortcut(CalmPage& page, Section& section, QWidget* generalWidget);
            // Null is the list of everything on the page, the rest are the pages behind its last rows.
            void showAdvancedSubPage(QWidget* extra, const QString& heading);
            void addAdvancedExtra(const QString& title, QWidget* content);
            void absorbExtraPages();
            void syncDynamicControls();
            static QString unlockPresetDescription(Settings::UnlockPreset preset);
            void syncUnlockPresetState();
            void syncAccentState();
            void refreshRowDensities();
            void refreshBackupsAsync();
            void refreshGroupBoxMargins();
            void refreshDoneButtonDirection();
            void installSearchAndDoneChrome();
            void buildSearchIndex();
            bool onExtraPage(const QWidget* widget) const;
            void applySearchFilter(const QString& rawQuery);
            void showFoundPages(bool searching, const QSet<int>& pages);

            ApplicationSettingsWidget* const m_dialog;
            QListWidget* const m_categories;
            QStackedWidget* const m_stack;
            QPushButton* m_doneBtn = nullptr;
            QLineEdit* m_search = nullptr;
            QLabel* m_searchEmptyLabel = nullptr;
            QTimer* m_searchTimer = nullptr;
            QVector<SearchEntry> m_searchIndex;
            QVector<QWidget*> m_notInSearch; // words that say nothing about one setting
            bool m_searching = false;
            QVector<QVector<QPointer<QWidget>>> m_pageTabOrders;
            QScrollArea* m_generalScroll = nullptr;
            QScrollArea* m_backupsScroll = nullptr;
            QVector<int> m_registeredPages;
            QComboBox* m_neutrals = nullptr;
            QVector<QPointer<AccentSwatchButton>> m_accentButtons;
            QPointer<QLabel> m_accentCaption;
            QPointer<SettingsSegmented> m_densitySeg;
            QPointer<ZoomControl> m_appearanceZoom;
            QPointer<QComboBox> m_languageCombo;
            QPointer<Note> m_languageRestartBanner;
            QPointer<QCheckBox> m_reduceMotionCheck;
            QPointer<QCheckBox> m_focusRingsCheck;
            QPointer<QComboBox> m_highContrastCombo;
            QPointer<SettingsSegmented> m_unlockPresetSeg;
            QPointer<QLabel> m_unlockPresetCaption;
            QPointer<QCheckBox> m_quickUnlockCheck;
            Settings::UnlockPreset m_lastBiometricPreset = Settings::UnlockPreset::Balanced;
            Section m_backups;
            QPointer<QWidget> m_noBackups;
            QVector<QPointer<ListRow>> m_backupRows;
            QPointer<QFrame> m_cloudSyncSlot;
            quint64 m_backupScanGen = 0;
            bool m_backupsDirty = true;
            QPointer<QLineEdit> m_shortcutWidget;
            QPointer<QPushButton> m_shortcutConfigureButton;
            QWidget* m_browserColumn = nullptr;
            QVBoxLayout* m_browserLayout = nullptr;
            QPointer<QLabel> m_browserUnavailableLabel;
            QPointer<QWidget> m_browserWidget;
            QWidget* m_advancedHost = nullptr;
            QVBoxLayout* m_advancedLayout = nullptr;
            QWidget* m_advancedOverview = nullptr;
            QVector<QPointer<QWidget>> m_advancedExtras;
            QScrollArea* m_advancedScroll = nullptr;
            Section m_advancedMore;
            QPointer<QPushButton> m_advancedBackBtn;
            QPointer<QLabel> m_advancedTitle;
            bool m_absorbQueued = false;
            bool m_absorbing = false;
            bool m_pagesBuilt = false;
        };
} // namespace Qafl::SettingsPages::detail

#endif // QAFL_SETTINGSPAGES_P_H
