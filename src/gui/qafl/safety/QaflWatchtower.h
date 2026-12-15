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

#ifndef QAFL_WATCHTOWER_H
#define QAFL_WATCHTOWER_H

#include "config-keepassx.h"

#include <QDateTime>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QSharedPointer>
#include <QUuid>
#include <QTimer>
#include <QUrl>
#include <QWidget>

#include <array>
#include <memory>

class Database;
class DatabaseTabWidget;
class Entry;
class HibpDownloader;
class MainWindow;
class PasswordHealth;
class QBoxLayout;
class QLabel;
class QListView;
class QPushButton;
class QScrollArea;
class ReportsDialog;

namespace Qafl::Watchtower
{
    enum class Category
    {
        Reused,
        Weak,
        Breached,
        Expired,
        Expiring,
        Upgrades,
        MissingTotp = Upgrades, // Compatibility name for Home's existing report consumers.
        Old,
        Ignored,
        Count,
    };
    constexpr auto CategoryCount = static_cast<std::size_t>(Category::Count);
    constexpr int OldAfterDays = 365;
    constexpr int ExpiringWithinDays = 30;

    // Only derived metadata. In particular, reuse items carry just an entry pointer and a cluster ID.
    struct Item
    {
        QPointer<Entry> entry;
        int cluster = 0;
        QString reason;
        bool suggestTotp = false;
        bool suggestPasskey = false;
        int clusterSize = 0;
    };

    struct Report
    {
        std::array<QList<Item>, CategoryCount> items;
        int attention = 0;
        int uniqueAttention = 0;
        QSet<QUuid> affectedEntries;
        int eligible = 0;
        int score = 100;
        QList<int> reuseHeaders;
        int priorityReuseIndex = 0;

        const QList<Item>& of(Category category) const
        {
            return items[static_cast<std::size_t>(category)];
        }
        int count(Category category) const
        {
            return static_cast<int>(of(category).size());
        }
    };

    struct Site
    {
        bool totp = false;
        bool passkey = false;
        QUrl security;
        QUrl changePassword;
    };

    struct Survival
    {
        QString cipher;
        QString kdf;
        bool strongKdf = false;
        bool backupsOn = false;
    };

    // Uses a packaged directory and matches complete HTTP(S) domain labels, including subdomains.
    Site siteForWebsite(const QString& website);
    QString sharedCredentialFamily(const QString& website);
    QUrl websiteUrl(const QString& website);
    Survival vaultSurvival(const Database& database);
    Report analyze(const QSharedPointer<Database>& database, const QDateTime& now = QDateTime::currentDateTime());

    // GUI-thread service owned by its vault. Home and Safety Check share the same revision.
    class Analysis final : public QObject
    {
        Q_OBJECT

    public:
        static Analysis* forDatabase(Database* database);
        static const Report* cachedReport(const Database* database);
        ~Analysis() override;

        const Report* latest() const;
        bool isRunning() const;
        // An explicit refresh keeps the current report available while the same revision is rescanned.
        void request(bool refresh = false);
        void clear();

    signals:
        void reportChanged();

    private:
        explicit Analysis(Database* database);
        void watchGroups();
        void start();
        void collect();

        struct State;
        std::unique_ptr<State> m_state;
    };

    enum class Strength
    {
        VeryWeak,
        Weak,
        Good,
        Excellent,
    };
    Strength strengthOf(const PasswordHealth& health);
    QString reuseText(int count);
    QString attentionText(int count);
    bool countsForReuse(const Entry* entry, const QString& password);
    QDateTime passwordChangedAt(const Entry* entry);
    // True for a public website saved with http:// (not localhost, a private address or a
    // one-word intranet name), where switching to https:// is the safe default.
    bool usesPlainHttp(const QString& url);
    // The same address with https:// in place of http://, or an empty string when it doesn't apply.
    QString httpsVersion(const QString& url);

    inline constexpr auto RecoveryCodesAttribute = "Recovery Codes";

    struct RecoveryCodeItem
    {
        QString code;
        bool used = false;
    };

    QList<RecoveryCodeItem> parseRecoveryCodes(const QString& raw);
    QString serializeRecoveryCodes(const QList<RecoveryCodeItem>& items);
    bool recoveryCodeStats(const Entry* entry, int& remainingOut, int& totalOut);

    class DetailModel;

    class Widget : public QWidget
    {
        Q_OBJECT

    public:
        explicit Widget(QWidget* parent = nullptr);
        ~Widget() override;

        void load(const QSharedPointer<Database>& database);
        void clear();
        bool isLoaded() const;

        const Report& report() const;
        Category currentCategory() const;
        void selectCategory(Category category);
        QWidget* categoryFocus() const;
        QString issueContext() const;
        void restoreDetailFocus();

    signals:
        void entryActivated(Entry* entry, bool rotate);
        void showItemsRequested(Category category);
        void advancedReportsRequested();
        void backupSettingsRequested();
        void emergencySheetRequested();
        void breachCheckStarted();
        void attentionChanged(int count);

    protected:
        void showEvent(QShowEvent* event) override;
        void hideEvent(QHideEvent* event) override;
        bool eventFilter(QObject* watched, QEvent* event) override;
        bool focusNextPrevChild(bool next) override;

    private:
        void reload();
        void refreshSurvival();
        void populate();
        void populateDetails();
        void applyReport();
        void updateDetailAction();
        void reorderCategories();
        void clearResults();
        void activateEntry(const QPointer<Entry>& entry, bool rotate);
        void resetBreach();
        void confirmBreachCheck();
#ifdef KPXC_FEATURE_NETWORK
        void checkNextPassword();
#endif

        QWeakPointer<Database> m_database;
        QPointer<Analysis> m_analysis;
        QTimer m_refresh;
        Report m_report;
        Category m_category = Category::Reused;
        bool m_loaded = false;
        bool m_userSelected = false;
        bool m_zeroExpanded = false;
        bool m_changingIgnore = false;
        QDateTime m_lastChecked;

        QScrollArea* m_scroll;
        QBoxLayout* m_split = nullptr;
        QBoxLayout* m_survivalLayout;
        QWidget* m_issues;
        QWidget* m_cleanState;
        QListView* m_list = nullptr;
        DetailModel* m_model;
        QLabel* m_detailHeading;
        QLabel* m_detailDescription;
        QPushButton* m_startUpdate;
        QPushButton* m_showItems = nullptr;
        QPointer<Entry> m_priorityEntry;
        QBoxLayout* m_categoryLayout = nullptr;
        QPushButton* m_passedRow = nullptr;
        QLabel* m_lastCheckedLabel = nullptr;
        QLabel* m_cleanTitle = nullptr;
        QLabel* m_cleanIcon = nullptr;
        int m_detailScroll = 0;
        int m_detailRow = -1;
        QLabel* m_summary;
        QWidget* m_scoreRing = nullptr;
        QPushButton* m_recheck;
        QPushButton* m_cleanRecheck = nullptr;
        QLabel* m_encryption;
        QPushButton* m_backup;
        QLabel* m_breachStatus;
        QPushButton* m_breachButton;
        QPointer<QWidget> m_breachConsent;
        std::array<QPushButton*, CategoryCount> m_categories{};

#ifdef KPXC_FEATURE_NETWORK
        QList<QList<QPointer<Entry>>> m_breachQueue;
        QList<QPointer<Entry>> m_breachHits;
        HibpDownloader* m_downloader = nullptr;
        bool m_breachAllowed = false;
#endif
    };

    // "Show items" (desktop audit Task 6): an internal list query that filters the main item list
    // to one Safety Check category, from the latest cached report.
    QString listQuery(Category category);
    bool isListQuery(const QString& query);
    QString listTitle(const QString& query);
    QList<Entry*> listEntries(const Database* database, const QString& query);

    // Compatibility hook used by ReportsDialog. The Qafl overview is installed by Shell.
    void install(ReportsDialog* dialog);
    void styleNavigation(ReportsDialog* dialog);
    void installAction(MainWindow* window, DatabaseTabWidget* tabs);
}

#endif // QAFL_WATCHTOWER_H
