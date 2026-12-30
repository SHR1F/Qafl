/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef QAFL_CODES_H
#define QAFL_CODES_H

#include <QPointer>
#include <QTimer>
#include <QWidget>

class Database;
class DatabaseWidget;
class Entry;
class QBoxLayout;
class QLabel;
class QListView;
class QPushButton;

namespace Qafl
{
    class EmptyPlace;
    class TimeBar;
}

// Every one-time code of the vault on one page. They all run on the same clock, so one bar tells their time.
namespace Qafl::Codes
{
    class Model;

    class Page final : public QWidget
    {
        Q_OBJECT

    public:
        explicit Page(DatabaseWidget* database, QWidget* parent = nullptr);
        ~Page() override;

        // Reads the vault again; keeps the chosen code and the scroll position.
        void load();
        void clear();
        int count() const;
        void focusCodes();
        void copy(Entry* entry);

    signals:
        void entryOpenRequested(Entry* entry);
        void scanRequested();

    protected:
        void showEvent(QShowEvent* event) override;
        void hideEvent(QHideEvent* event) override;
        void resizeEvent(QResizeEvent* event) override;
        void changeEvent(QEvent* event) override;
        bool eventFilter(QObject* watched, QEvent* event) override;

    private:
        void follow();
        void tick();
        void arrange();
        void placeMargins();
        void showMenu(const QPoint& position, const QModelIndex& index);

        QPointer<DatabaseWidget> m_database;
        QPointer<Database> m_followed;
        Model* m_model;
        QListView* m_list;
        QLabel* m_time;
        TimeBar* m_bar;
        QBoxLayout* m_below = nullptr;
        QPushButton* m_scan;
        EmptyPlace* m_empty;
        QTimer m_tick;
        QTimer m_reload;
        qint64 m_second = -1;
    };
} // namespace Qafl::Codes

#endif // QAFL_CODES_H
