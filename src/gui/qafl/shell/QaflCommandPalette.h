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

#include <QPersistentModelIndex>
#include <QPointer>
#include <QWidget>

#include <memory>

class QAction;
class DatabaseTabWidget;
class DatabaseWidget;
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
    class QaflCommandPalette final : public QWidget
    {
        Q_OBJECT

    public:
        static void install(MainWindow* window, DatabaseTabWidget* tabs);
        static void openFor(MainWindow* window);
        static void dismissFor(MainWindow* window);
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
        void dismiss();
        void dismissWith(DismissReason reason);
        void clearSearchSilently();
        void handleSearchInput();
        void applyListSearch(const QString& query);
        bool applyListSearchIfNeeded(const QString& query);
        void updateGeometryForWindow();
        void updateResults();
        void moveSelection(int offset);
        bool handleKey(QKeyEvent* event);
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
        QLabel* m_footer;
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
