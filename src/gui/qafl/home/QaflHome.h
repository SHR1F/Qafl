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
class QToolButton;
class QVBoxLayout;

namespace Qafl::Watchtower
{
    class Analysis;
}

namespace Qafl::Home
{
    constexpr int MaxRecentItems = 6;
    constexpr int MaxRecentExpandedItems = 50;
    constexpr int MaxFavoriteItems = 8;
    constexpr int MaxAttentionRows = 3;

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
        class AttentionRow;
        class EntryListRow;

        void scheduleRefresh();
        void onDatabaseReplaced();
        void ensureSafetyAnalysis();
        void applySafetyResult();
        void clearSafetyAnalysis();
        void refreshGreetingAndPrompt();
        void refreshNamePromptRows();
        void refreshStaticText();
        void refreshAttention();
        void refreshSafetyDisplay();
        void rebuildAttentionRows();
        void rebuildRecentRows();
        void rebuildFavoriteRows();
        void relayoutQuickActions();
        void refreshTheme();
        void saveName();
        void dismissName();
        void cancelNameEdit();

        QPointer<DatabaseWidget> m_database;
        QPointer<Watchtower::Analysis> m_analysis;
        QTimer m_refreshTimer;
        QTimer m_safetyTimer;
        bool m_dirty = true;
        bool m_hasSafetyResult = false;
        bool m_nameEditing = false;
        bool m_showAllRecent = false;
        int m_attention = 0;
        int m_passwordAttention = 0;
        int m_upgradeSuggestions = 0;
        int m_recentTotal = 0;
        int m_quickColumns = 0;

        QScrollArea* m_scroll = nullptr;
        QWidget* m_body = nullptr;
        QWidget* m_column = nullptr;

        GreetingHeader* m_greetingHeader = nullptr;

        QWidget* m_nameCard = nullptr;
        QWidget* m_nameLinkRow = nullptr;
        QPushButton* m_nameAdd = nullptr;
        QPushButton* m_nameDismiss = nullptr;
        QWidget* m_nameEditRow = nullptr;
        QLineEdit* m_nameEdit = nullptr;
        QPushButton* m_nameSave = nullptr;

        CardFrame* m_safetyCard = nullptr;
        QLabel* m_safetyHeading = nullptr;
        QLabel* m_safetySummary = nullptr;
        QPushButton* m_openSafetyButton = nullptr;
        QWidget* m_attentionHost = nullptr;
        QVBoxLayout* m_attentionLayout = nullptr;
        QLabel* m_checkingRow = nullptr;
        QList<AttentionRow*> m_attentionRows;
        QWidget* m_allGoodRow = nullptr;
        QLabel* m_allGoodIcon = nullptr;
        QLabel* m_allGoodLabel = nullptr;

        QLabel* m_recentHeading = nullptr;
        QWidget* m_recentListHost = nullptr;
        QVBoxLayout* m_recentLayout = nullptr;
        QLabel* m_recentEmpty = nullptr;
        QPushButton* m_recentShowAll = nullptr;
        QList<EntryListRow*> m_recentRows;

        QWidget* m_favoritesSection = nullptr;
        QLabel* m_favoritesHeading = nullptr;
        QWidget* m_favoritesListHost = nullptr;
        QVBoxLayout* m_favoritesLayout = nullptr;
        QList<EntryListRow*> m_favoriteRows;

        QLabel* m_quickHeading = nullptr;
        QGridLayout* m_quickGrid = nullptr;
        QList<QToolButton*> m_quickButtons;
    };

    bool isVisibleFor(const DatabaseWidget* database);
    void hideFor(DatabaseWidget* database);
    void insertInFocusOrder(QList<QWidget*>& sequence, QWidget* entryView);
} // namespace Qafl::Home

#endif // QAFL_HOME_H
