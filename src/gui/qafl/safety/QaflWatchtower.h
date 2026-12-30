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
#include <QUrl>
#include <QWidget>

#include <array>
#include <memory>

class Database;
class DatabaseTabWidget;
class Entry;
class MainWindow;
class PasswordHealth;
class QBoxLayout;
class QLabel;
class QPushButton;
class QVBoxLayout;
class ReportsDialog;

namespace Qafl
{
    class EmptyPlace;
    class Note;
} // namespace Qafl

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
        bool plainHttp = false;
    };

    // Which passwords the leak check found, as salted hashes. Only in memory, and gone when the vault locks.
    struct Leaks
    {
        QByteArray salt;
        QSet<QByteArray> hashes;
        QDateTime checkedAt; // invalid while nobody has asked for the check
    };

    struct Report
    {
        std::array<QList<Item>, CategoryCount> items;
        int attention = 0;
        int uniqueAttention = 0;
        QSet<QUuid> affectedEntries;
        int eligible = 0;
        QList<int> reuseHeaders;
        int priorityReuseIndex = 0;
        quint64 serial = 0; // tells one result from the next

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
        // What the last check found, also while a change waits for the next one.
        static const Report* shownReport(const Database* database);
        ~Analysis() override;

        // Null as soon as something in the vault changed.
        const Report* latest() const;
        const Report* shown() const;
        bool isRunning() const;
        // An explicit refresh keeps the current report available while the same revision is rescanned.
        void request(bool refresh = false);
        // From now on every change is followed by a check of its own.
        void keepFresh();
        void setLeaks(const Leaks& leaks);
        const Leaks& leaks() const;
        void clear();

    signals:
        void reportChanged();

    private:
        explicit Analysis(Database* database);
        void watchGroups();
        void outdate();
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

    class IssueList;
    class LeakCheck;
    class Pins;
    enum class RowAction;

    // The Safety page (DESIGN.md sections 6 and 14): the checks stand on the door as pins, and under them is
    // what the chosen one found. Everything here is worked out on this computer; only the leak check asks the
    // internet, when someone presses its button.
    class Widget : public QWidget
    {
        Q_OBJECT

    public:
        explicit Widget(QWidget* parent = nullptr);
        ~Widget() override;

        void load(const QSharedPointer<Database>& database);
        void clear();
        // Something is on screen: the last result stays while the next check runs.
        bool isLoaded() const;

        const Report& report() const;
        // The chosen pin. Items that ended and items that end soon share one.
        Category currentCategory() const;
        void selectCategory(Category category);
        QString issueContext() const;
        void restoreDetailFocus();

    signals:
        // With `change` the person wants the guided change of its password, not the item itself.
        void entryActivated(Entry* entry, bool change);
        void codeRequested(Entry* entry);
        void showItemsRequested(Category category);
        void vaultRequested();
        void advancedReportsRequested();
        void backupSettingsRequested();
        void emergencySheetRequested();
        void breachCheckStarted();

    protected:
        void showEvent(QShowEvent* event) override;
        void hideEvent(QHideEvent* event) override;
        void resizeEvent(QResizeEvent* event) override;
        bool focusNextPrevChild(bool next) override;

    private:
        class Head;
        class Skeleton;

        QWidget* buildBody();
        QWidget* buildFooter();
        void applyReport();
        void populate();
        void populateHead(bool nothing, bool clean);
        void populateBody(bool nothing, bool clean);
        void populateLeaks();
        void populateFooter();
        void askAboutChange();
        void chooseFirstOpen();
        void act(Entry* entry, RowAction action);
        void leaveOut(Entry* entry);
        void showLeftOut();
        void startLeakCheck();
        void showMenu();

        QWeakPointer<Database> m_database;
        QPointer<Analysis> m_analysis;
        Report m_report;
        Category m_category = Category::Reused;
        bool m_loaded = false;
        bool m_userSelected = false;
        int m_row = -1;
        int m_scroll = 0;
        LeakCheck* m_leakCheck;

        Head* m_head;
        QBoxLayout* m_headWords = nullptr;
        QBoxLayout* m_bodyLine = nullptr;
        QBoxLayout* m_footerLine = nullptr;
        QLabel* m_heading;
        QLabel* m_sentence;
        Pins* m_pins;
        QVBoxLayout* m_body = nullptr;
        Note* m_changing = nullptr;
        QPointer<Entry> m_changingEntry;
        QWidget* m_words = nullptr;
        QLabel* m_title = nullptr;
        QLabel* m_explain = nullptr;
        QPushButton* m_showItems = nullptr;
        IssueList* m_list = nullptr;
        Note* m_leakNote = nullptr;
        QPushButton* m_next = nullptr;
        EmptyPlace* m_empty = nullptr;
        QPushButton* m_emptyLeaks = nullptr;
        Skeleton* m_skeleton = nullptr;
        QLabel* m_privacy = nullptr;
        QPushButton* m_leftOut = nullptr;
        QPushButton* m_more = nullptr;
    };

    // An internal list query that filters the main item list to the items of one check.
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
