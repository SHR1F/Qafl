/*
 *  Copyright (C) 2026 Qafl contributors
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 2 or (at your option)
 *  version 3 of the License.
 */

#ifndef QAFL_COMMAND_PALETTE_H
#define QAFL_COMMAND_PALETTE_H

#include <QList>
#include <QPersistentModelIndex>
#include <QPointer>
#include <QWidget>

#include <memory>

class QAction;
class DatabaseTabWidget;
class DatabaseWidget;
class Entry;
class MainWindow;
class QFrame;
class QKeyEvent;
class QLabel;
class QLineEdit;
class QListView;
class QPaintEvent;
class SearchWidget;

namespace Qafl
{
    namespace detail
    {
        struct Row;
        struct SearchItem;
    } // namespace detail

    class QaflCommandPalette final : public QWidget
    {
        Q_OBJECT

    public:
        static void install(MainWindow* window, DatabaseTabWidget* tabs);
        static void openFor(MainWindow* window);
        // The list of commands, as the button at the end of the top bar opens it. Again closes it.
        static void openCommands(MainWindow* window);
        static void dismissFor(MainWindow* window);
        // Goes to an item of an open vault, as choosing it here does.
        static void showItem(MainWindow* window, DatabaseWidget* database, Entry* entry);
        ~QaflCommandPalette() override;

    protected:
        bool eventFilter(QObject* object, QEvent* event) override;
        void paintEvent(QPaintEvent* event) override;

    private:
        class Model;
        class ReturnFilter;
        struct Snapshot;
        enum class Operation { Select, CopyUsername, CopyPassword, CopyUrl, CopyTotp, OpenUrl };
        enum class DismissReason { KeepWindowActive, RestoreSearchFocus, External };

        QaflCommandPalette(MainWindow* window,
                           DatabaseTabWidget* tabs,
                           SearchWidget* searchWidget,
                           QLineEdit* searchEdit);
        void toggleFromShortcut();
        void open();
        void indexVault();
        void followVault();
        void dismiss();
        void dismissWith(DismissReason reason);
        void clearSearchSilently();
        void handleSearchInput();
        void applyListSearch(const QString& query);
        void offerToKeepSearch();
        bool applyListSearchIfNeeded(const QString& query);
        void updateGeometryForWindow();
        void updateResults();
        void showCodeTargets();
        void present(QList<detail::Row> rows);
        static void addHeading(QList<detail::Row>& rows, const QString& title);
        static void addItem(QList<detail::Row>& rows, const detail::SearchItem& item, const QString& query);
        int addMatchingItems(QList<detail::Row>& rows, const QString& query) const;
        void addOftenUsed(QList<detail::Row>& rows) const;
        void addCommandList(QList<detail::Row>& rows, bool everything) const;
        void addNothingFound(QList<detail::Row>& rows, const QString& typed, bool commandsOnly) const;
        void browse();
        void collectCommands();
        QList<detail::Row> matchingCommands(const QString& query, bool everything) const;
        static QString areaTitle(int area);
        void moveSelection(int offset);
        bool handleKey(QKeyEvent* event);
        bool goTo(DatabaseWidget* widget, Entry* item);
        void activateResult(const QModelIndex& index, Operation operation);
        QAction* action(const char* name) const;
        void showDatabasePage();

        QPointer<MainWindow> m_window;
        QPointer<DatabaseTabWidget> m_tabs;
        QPointer<SearchWidget> m_searchWidget;
        QPointer<QLineEdit> m_search;
        QFrame* m_card;
        QLabel* m_hint;
        QListView* m_results;
        Model* m_model;
        QPointer<DatabaseWidget> m_database;
        QPersistentModelIndex m_pressedQuickIndex;
        int m_pressedQuickAction = 0;
        std::unique_ptr<Snapshot> m_snapshot;
        QList<QMetaObject::Connection> m_databaseConnections;
        bool m_suppressInput = false;
    };
} // namespace Qafl

#endif // QAFL_COMMAND_PALETTE_H
