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

#include <QPointer>
#include <QWidget>

#include <memory>

class QAction;
class DatabaseTabWidget;
class DatabaseWidget;
class MainWindow;
class QFrame;
class QLabel;
class QLineEdit;
class QListView;
class QKeyEvent;

namespace Qafl
{
    class QaflCommandPalette final : public QWidget
    {
        Q_OBJECT

    public:
        static void install(MainWindow* window, DatabaseTabWidget* tabs);
        ~QaflCommandPalette() override;

    protected:
        bool eventFilter(QObject* object, QEvent* event) override;

    private:
        class Model;
        struct Snapshot;
        enum class Operation { Select, CopyUsername, CopyPassword, CopyUrl, CopyTotp, OpenUrl };

        QaflCommandPalette(MainWindow* window, DatabaseTabWidget* tabs);
        void open();
        void dismiss();
        void updateGeometryForWindow();
        void updateResults();
        void moveSelection(int offset);
        bool handleKey(QKeyEvent* event);
        void activateResult(const QModelIndex& index, Operation operation);
        QAction* action(const char* name) const;
        void showDatabasePage();

        MainWindow* const m_window;
        DatabaseTabWidget* const m_tabs;
        QFrame* m_card;
        QLineEdit* m_search;
        QLabel* m_hint;
        QListView* m_results;
        QLabel* m_footer;
        Model* m_model;
        QPointer<QWidget> m_previousFocus;
        QPointer<DatabaseWidget> m_database;
        std::unique_ptr<Snapshot> m_snapshot;
        QList<QMetaObject::Connection> m_databaseConnections;
    };
} // namespace Qafl

#endif // QAFL_COMMAND_PALETTE_H
