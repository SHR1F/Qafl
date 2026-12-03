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
#include <QPointer>
#include <QSharedPointer>
#include <QTimer>
#include <QUrl>
#include <QWidget>

#include <array>
#include <memory>
#include <optional>

class Database;
class DatabaseTabWidget;
class Entry;
class HibpDownloader;
class MainWindow;
class PasswordHealth;
class QBoxLayout;
class QLabel;
class QPainter;
class QPushButton;
class QScrollArea;
class QVBoxLayout;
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
    };

    struct Report
    {
        std::array<QList<Item>, CategoryCount> items;
        int attention = 0;
        int eligible = 0;
        int score = 100;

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
    QUrl websiteUrl(const QString& website);
    Survival vaultSurvival(const Database& database);
    Report analyze(const QSharedPointer<Database>& database, const QDateTime& now = QDateTime::currentDateTime());

    QString scoreLabel(int score);
    void paintScoreRing(QPainter* painter, const QRect& rect, std::optional<int> score, qreal strokeWidth = 6.0);

    enum class Strength
    {
        VeryWeak,
        Weak,
        Good,
        Excellent,
    };
    Strength strengthOf(const PasswordHealth& health);
    QString reuseText(int count);
    bool countsForReuse(const Entry* entry, const QString& password);
    QDateTime passwordChangedAt(const Entry* entry);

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

    signals:
        void entryActivated(Entry* entry, bool rotate);
        void advancedReportsRequested();
        void backupSettingsRequested();
        void emergencySheetRequested();
        void breachCheckStarted();

    protected:
        void showEvent(QShowEvent* event) override;
        void hideEvent(QHideEvent* event) override;
        bool eventFilter(QObject* watched, QEvent* event) override;
        void changeEvent(QEvent* event) override;
        bool focusNextPrevChild(bool next) override;

    private:
        void reload();
        void refreshSurvival();
        void refreshAppearance();
        void populate();
        void populateDetails();
        void addEntryRow(const Item& item, Category category);
        void clearResults();
        void resetBreach();
        void confirmBreachCheck();
#ifdef KPXC_FEATURE_NETWORK
        void checkNextPassword();
#endif

        QWeakPointer<Database> m_database;
        std::unique_ptr<QObject> m_databaseSignals;
        QTimer m_refresh;
        Report m_report;
        Category m_category = Category::Reused;
        bool m_loaded = false;
        bool m_userSelected = false;
        bool m_changingIgnore = false;

        QScrollArea* m_scroll;
        QBoxLayout* m_split = nullptr;
        QBoxLayout* m_header;
        QBoxLayout* m_survivalLayout;
        QWidget* m_details;
        QVBoxLayout* m_detailLayout;
        QLabel* m_summary;
        QWidget* m_scoreRing;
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

    // Compatibility hook used by ReportsDialog. The Qafl overview is installed by Shell.
    void install(ReportsDialog* dialog);
    void styleNavigation(ReportsDialog* dialog);
    void installAction(MainWindow* window, DatabaseTabWidget* tabs);
}

#endif // QAFL_WATCHTOWER_H
