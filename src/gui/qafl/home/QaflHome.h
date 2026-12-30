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

#include <functional>

class Database;
class DatabaseWidget;
class Entry;
class QGridLayout;
class QLabel;
class QLineEdit;
class QPushButton;
class QScrollArea;

namespace Qafl
{
    class Note;
    class RowList;
} // namespace Qafl

namespace Qafl::Watchtower
{
    class Analysis;
    struct Report;
} // namespace Qafl::Watchtower

namespace Qafl::Home
{
    constexpr int MaxRecentItems = 6;

    // Localized time-of-day greeting: morning (05:00-11:59), afternoon (12:00-17:59), evening (otherwise).
    QString greetingText(const QTime& time, const QString& name = {});

    // Up to `limit` non-recycled entries ordered by lastAccessTime descending.
    QList<Entry*> recentEntries(const QSharedPointer<Database>& database, int limit = MaxRecentItems);

    // Today: what stands on the item page while no item is chosen. One sentence on how the vault is, one thing
    // worth a minute, the items used lately and the few dates that matter. Never a list of everything.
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
        class Body;
        class Tile;

        void scheduleRefresh();
        void onDatabaseReplaced();
        void ensureSafetyAnalysis();
        void applySafetyResult();
        void clearSafetyAnalysis();
        void refreshGreeting();
        void refreshNamePrompt();
        void refreshStaticText();
        void refreshAdvice();
        void refreshDates(const Watchtower::Report* found, bool open, int told);
        void refreshLastBackup();
        void rebuildTiles();
        void placeTiles();
        void refreshTheme();
        void saveName();
        void dismissName();
        void cancelNameEdit();
        const Watchtower::Report* report() const;

        QPointer<DatabaseWidget> m_database;
        QPointer<Watchtower::Analysis> m_analysis;
        QTimer m_refreshTimer;
        QTimer m_safetyTimer;
        bool m_dirty = true;
        bool m_nameEditing = false;
        int m_columns = 0;
        QString m_lastBackup;
        quint64 m_backupScan = 0;

        QScrollArea* m_scroll;
        Body* m_body;
        QLabel* m_greeting;
        QLabel* m_sentence;

        QWidget* m_nameCard;
        QWidget* m_nameLinkRow;
        QPushButton* m_nameAdd;
        QPushButton* m_nameDismiss;
        QWidget* m_nameEditRow;
        QLineEdit* m_nameEdit;
        QPushButton* m_nameSave;

        Note* m_advice;
        std::function<void()> m_adviceStep;
        QPointer<Entry> m_changing; // its new password waits for an answer

        QLabel* m_recentHeading;
        QWidget* m_tilesHost;
        QGridLayout* m_tilesGrid;
        QList<Tile*> m_tiles;

        RowList* m_dates;
    };

    // The Today page of a vault, or nothing before its window parts are built.
    Widget* pageFor(const DatabaseWidget* database);
    bool isVisibleFor(const DatabaseWidget* database);
    void insertInFocusOrder(QList<QWidget*>& sequence, QWidget* entryView);
} // namespace Qafl::Home

#endif // QAFL_HOME_H
