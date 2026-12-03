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

#ifndef QAFL_HOME_H
#define QAFL_HOME_H

#include <QList>
#include <QPointer>
#include <QSharedPointer>
#include <QString>
#include <QTime>
#include <QTimer>
#include <QWeakPointer>
#include <QWidget>

class Database;
class DatabaseWidget;
class Entry;
class QFrame;
class QGridLayout;
class QLabel;
class QLineEdit;
class QPushButton;
class QScrollArea;
class QVBoxLayout;

namespace Qafl::Home
{
    constexpr int MaxRecentItems = 6;
    constexpr int MaxFavoriteItems = 8;

    // Localized time-of-day greeting: morning (05:00-11:59), afternoon (12:00-17:59), evening (otherwise).
    QString greetingText(const QTime& time, const QString& name = {});

    // Up to `limit` non-recycled entries ordered by lastAccessTime descending.
    QList<Entry*> recentEntries(const QSharedPointer<Database>& database, int limit = MaxRecentItems);

    // Up to `limit` non-recycled entries matching the FavoritesQuery tag rule.
    QList<Entry*> favoriteEntries(const QSharedPointer<Database>& database, int limit = MaxFavoriteItems);

    class Widget final : public QWidget
    {
        Q_OBJECT

    public:
        explicit Widget(DatabaseWidget* database, QWidget* parent = nullptr);
        ~Widget() override;

        void refresh();
        void clear();
        void collectFocusOrder(QList<QWidget*>& sequence) const;

    signals:
        void entryOpenRequested(Entry* entry);
        void entryFillRequested(Entry* entry);
        void safetyCheckRequested();
        void settingsRequested();
        void backupSettingsRequested();

    protected:
        void showEvent(QShowEvent* event) override;
        void hideEvent(QHideEvent* event) override;
        void resizeEvent(QResizeEvent* event) override;
        void changeEvent(QEvent* event) override;
        bool eventFilter(QObject* watched, QEvent* event) override;

    private:
        class GreetingHeader;
        class CardFrame;
        class SafetyRing;
        class StatusChip;
        class RecentRow;
        class FavoriteTile;

        void scheduleRefresh();
        void onDatabaseModified();
        void onDatabaseReplaced();
        void ensureSafetyAnalysis();
        void runSafetyAnalysis();
        void applySafetyResult(int score, int attention, int upgradeSuggestions, const QSharedPointer<Database>& database);
        void refreshGreetingAndPrompt();
        void refreshStaticText();
        void refreshConfigChips();
        void refreshSafetyDisplay();
        void rebuildRecentRows();
        void rebuildFavoriteTiles();
        void relayoutFavorites();
        void refreshTheme();
        void saveName();
        void dismissName();

        QPointer<DatabaseWidget> m_database;
        QWeakPointer<Database> m_analyzedDatabase;
        QTimer m_refreshTimer;
        QTimer m_safetyTimer;
        bool m_dirty = true;
        bool m_safetyDirty = true;
        bool m_hasSafetyResult = false;
        int m_safetyScore = 100;
        int m_attention = 0;
        int m_upgradeSuggestions = 0;
        int m_favoriteColumns = 0;

        QScrollArea* m_scroll = nullptr;
        QWidget* m_body = nullptr;
        QWidget* m_column = nullptr;

        GreetingHeader* m_greetingHeader = nullptr;

        CardFrame* m_nameCard = nullptr;
        QLabel* m_namePrompt = nullptr;
        QLabel* m_nameHint = nullptr;
        QLineEdit* m_nameEdit = nullptr;
        QPushButton* m_nameSave = nullptr;
        QPushButton* m_nameDismiss = nullptr;

        CardFrame* m_safetyCard = nullptr;
        SafetyRing* m_safetyRing = nullptr;
        QLabel* m_safetyHeading = nullptr;
        QLabel* m_safetySummary = nullptr;
        QPushButton* m_openSafetyButton = nullptr;

        StatusChip* m_backupChip = nullptr;
        StatusChip* m_totpChip = nullptr;
        StatusChip* m_autoLockChip = nullptr;

        QLabel* m_recentHeading = nullptr;
        CardFrame* m_recentCard = nullptr;
        QVBoxLayout* m_recentLayout = nullptr;
        QLabel* m_recentEmpty = nullptr;
        QList<RecentRow*> m_recentRows;

        QLabel* m_favoritesHeading = nullptr;
        QWidget* m_favoritesGridHost = nullptr;
        QGridLayout* m_favoritesGrid = nullptr;
        QLabel* m_favoritesEmpty = nullptr;
        QList<FavoriteTile*> m_favoriteTiles;
    };

    bool isVisibleFor(const DatabaseWidget* database);
    void hideFor(DatabaseWidget* database);
    void insertInFocusOrder(QList<QWidget*>& sequence, QWidget* entryView);
} // namespace Qafl::Home

#endif // QAFL_HOME_H
