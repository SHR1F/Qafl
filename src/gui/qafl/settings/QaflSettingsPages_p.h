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

#include <QCheckBox>
#include <QComboBox>
#include <QFrame>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QObject>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

#include <functional>

class ApplicationSettingsWidget;

namespace Qafl::SettingsPages::detail
{
        // Redesign spec 2.3: the eight Settings sections, in this order.
        enum PageIndex
        {
            GeneralPage = 0,
            SecurityPage = 1,
            BrowserPage = 2,
            AppearancePage = 3,
            SyncPage = 4,
            BackupsPage = 5,
            AdvancedPage = 6,
            AboutPage = 7,
            PageCount = 8
        };

        void addOptionRow(Section& section, QWidget* row, bool indented, bool initiallyHidden = false);
        QLabel* makePageTitle(CalmPage& page, const QString& title);

        class SettingsController final : public QObject
        {
        public:
            explicit SettingsController(ApplicationSettingsWidget* dialog);

            void openBackups();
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

            struct SearchEntry
        {
                int pageIndex = 0;
                QPointer<QWidget> section;
                QPointer<QWidget> row;
                QString foldedText;
            };

            void clearSearchIfActive();
            void ensurePagesBuilt();
            void buildPages();
            void recordTabOrder(const QVector<QWidget*>& order);
            void reapplyTabOrders();
            void registerPage(PageIndex id, const QString& title, const char* iconName, QScrollArea* page);
            void buildGeneralPage(QWidget* generalWidget, QWidget* generalContents);
            void buildAppearancePage(QWidget* generalWidget, QWidget* generalContents);
            void buildSecurityPage(QWidget* securityWidget, QWidget* generalContents);
            void buildBrowserPage(QWidget* browserWidget);
            void attachBrowserWidget(QWidget* browserWidget);
            void buildBrowserRows(QWidget* browserWidget);
            void buildBackupsPage(QWidget* generalWidget, QWidget* generalContents);
            void buildImportExportSections(CalmPage& page,
                                           QPushButton* importSettingsBtn,
                                           QPushButton* exportSettingsBtn,
                                           QPushButton* resetSettingsBtn);
            void buildAboutPage();
            void buildLanguageSection(CalmPage& page, QWidget* generalWidget, QWidget* generalContents);
            void buildAccessibilitySection(CalmPage& page);
            void buildSiteLogosSection(CalmPage& page, QWidget* generalContents);
            void buildLockingAndPrivacySection(CalmPage& page, QWidget* securityWidget);
            void buildDisplaySection(CalmPage& page, QWidget* generalContents);
            void buildItemsSection(CalmPage& page, QWidget* generalWidget, QWidget* generalContents);
            void buildPowerSections(CalmPage& page,
                                    QWidget* generalWidget,
                                    QWidget* generalContents,
                                    QWidget* securityWidget);
            void buildApplicationSettingsSection(CalmPage& page,
                                                 QPushButton* importSettingsBtn,
                                                 QPushButton* exportSettingsBtn,
                                                 QPushButton* resetSettingsBtn);
            void buildAdvancedPage(QWidget* generalWidget,
                                   QWidget* generalContents,
                                   QWidget* securityWidget,
                                   const QVector<DetachedPage>& initialExtras,
                                   QPushButton* importSettingsBtn,
                                   QPushButton* exportSettingsBtn,
                                   QPushButton* resetSettingsBtn);
            void addPowerTile(const QString& objectName,
                              const QString& iconName,
                              const QString& title,
                              const QString& subtitle,
                              std::function<void()> onClick);
            void showAdvancedSubPage(int subIndex, const QString& heading);
            void openAdvancedTabByTitle(const QString& title);
            QWidget* buildAutoTypeSubPage(QWidget* generalWidget, QWidget* parent);
            QWidget* buildAboutSubPage(QWidget* parent);
            void addAdvancedTab(const QString& title, QWidget* content);
            void absorbExtraPages();
            void syncDynamicControls();
            static QString unlockPresetDescription(Settings::UnlockPreset preset);
            void syncUnlockPresetState();
            void syncAccentState();
            void refreshRowDensities();
            void refreshBackupsAsync();
            void refreshGroupBoxMargins();
            void refreshDoneButtonDirection();
            void refreshRichText();
            void installSearchAndDoneChrome();
            void buildSearchIndex();
            void applySearchFilter(const QString& rawQuery);

            ApplicationSettingsWidget* const m_dialog;
            QListWidget* const m_categories;
            QStackedWidget* const m_stack;
            QPushButton* m_doneBtn = nullptr;
            QLineEdit* m_search = nullptr;
            QLabel* m_searchEmptyLabel = nullptr;
            QTimer* m_searchTimer = nullptr;
            QVector<SearchEntry> m_searchIndex;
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
            QPointer<QFrame> m_languageRestartBanner;
            QPointer<QCheckBox> m_reduceMotionCheck;
            QPointer<QCheckBox> m_focusRingsCheck;
            QPointer<QComboBox> m_highContrastCombo;
            QPointer<SettingsSegmented> m_unlockPresetSeg;
            QPointer<QLabel> m_unlockPresetCaption;
            QPointer<QCheckBox> m_quickUnlockCheck;
            Settings::UnlockPreset m_lastBiometricPreset = Settings::UnlockPreset::Balanced;
            QPointer<QListWidget> m_backupList;
            QPointer<QPushButton> m_restoreBackupButton;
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
            QStackedWidget* m_advancedStack = nullptr;
            QGridLayout* m_powerGrid = nullptr;
            int m_powerTileCount = 0;
            QPointer<QPushButton> m_advancedBackBtn;
            QPointer<QLabel> m_advancedTitle;
            QTabWidget* m_advancedTabs = nullptr;
            QPointer<QLabel> m_aboutTitle;
            QPointer<QLabel> m_aboutLinks;
            bool m_absorbQueued = false;
            bool m_absorbing = false;
            bool m_pagesBuilt = false;
        };
} // namespace Qafl::SettingsPages::detail

#endif // QAFL_SETTINGSPAGES_P_H
