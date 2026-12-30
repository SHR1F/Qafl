/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef QAFL_WINDOWFORM_H
#define QAFL_WINDOWFORM_H

#include "gui/qafl/settings/QaflSettingsPages.h"

#include <QStyledItemDelegate>

#include <functional>

class QAbstractItemView;
class QHBoxLayout;
class QProgressBar;
class QPushButton;
class QVBoxLayout;

// The parts of a small window, for Qafl's own ones and for those of KeePassXC that are put in order anew.
namespace Qafl::Windows
{
    // A new order for the controls that a window already has. The window keeps its controls and what they do,
    // and whatever has no place in the new order stays behind, unseen.
    class Form
    {
    public:
        explicit Form(QWidget* window, const QString& title = {});

        // A sentence. `quiet` is for what explains, the other for what is asked.
        QLabel* say(const QString& text, bool quiet = true);
        void add(QWidget* widget);
        void addField(const QString& title, QWidget* control, const QString& help = {});
        SettingsPages::Section rows(const QString& title = {});
        SettingsPages::CalmPage& page();
        // The buttons, in the order they are said here: what does it, the others, and the way out.
        void endWith(QPushButton* main, const QList<QPushButton*>& others, QPushButton* leave);
        void endWith(QWidget* buttonBox);
        QHBoxLayout* lastLine() const;

    private:
        QWidget* m_window;
        SettingsPages::CalmPage m_page;
        QHBoxLayout* m_end = nullptr;
    };

    enum class Look
    {
        Main,
        Danger,
        Other,
        Words,
    };
    void setLook(QPushButton* button, Look look);
    void setQuiet(QLabel* label, bool quiet = true);

    // A list or a table as a group of rows, like everywhere else. The first column is what it is called, the
    // others say more about it.
    class RowsDelegate final : public QStyledItemDelegate
    {
    public:
        struct Options
        {
            int title = 0; // the column that is the name of the row
            int ticks = -1; // the column that ends with a check mark when the row is chosen
            int rows = 0; // room for so many rows, or as many as there are, up to five
            std::function<QStringList(const QString&)> split; // one text into its name and what follows it
        };
        static void install(QAbstractItemView* view, const Options& options);
        static void install(QAbstractItemView* view)
        {
            install(view, Options());
        }

        void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override;
        QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override;

    private:
        RowsDelegate(QAbstractItemView* view, Options options);

        QAbstractItemView* m_view;
        Options m_options;
    };

    // A thin line instead of a filled bar: time that runs, or work that goes on.
    void makeThin(QProgressBar* bar);
} // namespace Qafl::Windows

#endif // QAFL_WINDOWFORM_H
