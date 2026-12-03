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

#include <QDateTime>
#include <QList>
#include <QModelIndex>
#include <QPointer>
#include <QSharedPointer>
#include <QString>
#include <QWidget>

#include <array>
#include <optional>

class Database;
class DatabaseTabWidget;
class Entry;
class MainWindow;
class PasswordHealth;
class QLabel;
class QListView;
class QPainter;
class QPushButton;
class QRect;
class QStandardItemModel;
class ReportsDialog;

// Watchtower: a calm overview page in the Reports dialog (DESIGN.md, batch 19). Weak and reused passwords come from
// the existing PasswordHealth code, the other categories from entry metadata. Everything shown is derived text; no
// password, one-time-password secret or code, note or protected attribute ever reaches a model, tooltip or label.
//
// Later: "logins with few recovery codes left" plugs in as one more Category once recovery codes exist (batch 13).
// Add the enum value, one analyze() rule, one tile and the strings; nothing else needs to change.
namespace Qafl::Watchtower
{
    enum class Category
    {
        Weak,
        Reused,
        Old,
        Expiring,
        MissingTotp,
    };
    constexpr int CategoryCount = 5;

    // Passwords not changed for longer than this many days are "old"; items expiring within this many days are listed.
    constexpr int OldAfterDays = 365;
    constexpr int ExpiringWithinDays = 30;

    // One affected entry. Derived display text only (never a password, TOTP, notes or protected attribute).
    struct Item
    {
        QPointer<Entry> entry;
        QString title;
        QString username;
        QString group; // the group path
        QString reason;
    };

    struct Report
    {
        std::array<QList<Item>, CategoryCount> items;
        int attention = 0; // distinct entries in at least one category
        int eligible = 0;  // non-recycled, non-excluded entries with a password
        int score = 100;   // 0-100 overall safety score (100 when eligible == 0)

        const QList<Item>& of(Category category) const
        {
            return items[static_cast<size_t>(category)];
        }
        int count(Category category) const
        {
            return static_cast<int>(of(category).size());
        }
    };

    // Rating word for a 0-100 safety score (90-100 Excellent, 70-89 Good, 50-69 Fair, 0-49 Needs work).
    QString scoreLabel(int score);

    // Paints the Watchtower safety-score ring inside `rect` (track, status-colored arc, centered number).
    // Pass std::nullopt while computing to paint the empty track with an em dash.
    void paintScoreRing(QPainter* painter, const QRect& rect, std::optional<int> score, qreal strokeWidth = 6.0);

    // Reads the database (read-only) and sorts its entries into the categories. Recycle Bin entries and entries
    // excluded from reports are skipped, as on the Health Check page. Passwords are read only to hand them to
    // PasswordHealth and to compare them in memory; none is stored.
    Report analyze(const QSharedPointer<Database>& database, const QDateTime& now = QDateTime::currentDateTime());

    // Returns the cached report for an unmodified database if one was already computed today.
    std::optional<Report> cachedReport(const QSharedPointer<Database>& database);

    // Stores `report` in the database's in-memory cache (owned by rootGroup; cleared on any change or lock/close).
    void cacheReport(const QSharedPointer<Database>& database, const Report& report);

    // Strength tiers from the unadjusted PasswordHealth quality. Watchtower reports Bad and Poor as "very weak"
    // and uses the remaining KeePassXC quality levels directly.
    enum class Strength
    {
        VeryWeak,
        Weak,
        Good,
        Excellent,
    };
    Strength strengthOf(const PasswordHealth& health);
    QString reuseText(int count);

    // Whether the entry's password takes part in re-use counting, as in HealthChecker: outside the Recycle Bin and not
    // a reference to another entry's password. (Excluded entries count too.)
    bool countsForReuse(const Entry* entry, const QString& password);

    // When the entry's current password was set: the time of the first version that carries it, found by scanning
    // the history for the newest item with a different password. Falls back to the creation time. Read-only.
    QDateTime passwordChangedAt(const Entry* entry);

    class Widget : public QWidget
    {
        Q_OBJECT

    public:
        explicit Widget(QWidget* parent = nullptr);
        ~Widget() override;

        // Sets the database (weakly) and forgets the previous result. Computes on the next show.
        void load(const QSharedPointer<Database>& database);
        // Recomputes now (spins the event loop while the analysis runs on a worker thread).
        void reload();
        bool isLoaded() const;

        const Report& report() const;
        Category currentCategory() const;
        void selectCategory(Category category);

    signals:
        void entryActivated(Entry* entry);
        void breachCheckRequested();

    protected:
        void showEvent(QShowEvent* event) override;
        void hideEvent(QHideEvent* event) override;
        void resizeEvent(QResizeEvent* event) override;
        void changeEvent(QEvent* event) override;
        bool eventFilter(QObject* watched, QEvent* event) override;

    private slots:
        void activateRow(const QModelIndex& index);
        void showContextMenu(const QPoint& position);

    private:
        class ScoreRing;
        class Tile;
        class Card;

        void loadFromCacheOrReload();
        void populate();
        void relayoutTiles();
        void refreshIcons();
        Entry* entryAt(const QModelIndex& index) const;

        QWeakPointer<Database> m_database;
        Report m_report;
        Category m_category = Category::Weak;
        bool m_userSelected = false;
        bool m_loaded = false;
        bool m_loading = false;
        bool m_queued = false;

        QLabel* m_heading;
        ScoreRing* m_scoreRing;
        QLabel* m_scoreLabel;
        QLabel* m_summary;
        QWidget* m_tileHost;
        std::array<Tile*, CategoryCount> m_tiles{};
        int m_tileColumns = 0;
        QWidget* m_listSection;
        QWidget* m_filler;
        QLabel* m_listHeading;
        QLabel* m_listDescription;
        QListView* m_list;
        QLabel* m_empty;
        QStandardItemModel* m_model;
        Card* m_breachCard;
        QLabel* m_breachIcon;
        QPushButton* m_breachButton;
    };

    // QAFL-HOOK target (ReportsDialog constructor): inserts the Watchtower page first and wires it to the
    // dialog's existing entry-edit flow. Returns the page widget.
    Widget* install(ReportsDialog* dialog);
    void styleNavigation(ReportsDialog* dialog);

    // Selects the Watchtower page inside an opened Reports dialog.
    void showPage(ReportsDialog* dialog);

    // Adds the "Watchtower" action to the Database menu (enabled only when the current vault is unlocked).
    void installAction(MainWindow* window, DatabaseTabWidget* tabs);
} // namespace Qafl::Watchtower

#endif // QAFL_WATCHTOWER_H
