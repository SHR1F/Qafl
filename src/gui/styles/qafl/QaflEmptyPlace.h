/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef QAFL_EMPTYPLACE_H
#define QAFL_EMPTYPLACE_H

#include <QWidget>

class QHBoxLayout;
class QLabel;
class QPushButton;

namespace Qafl
{
    // A page with nothing on it yet, or nothing left to do: the open logo, what is so, one sentence, and at most
    // two buttons.
    class EmptyPlace : public QWidget
    {
        Q_OBJECT

    public:
        explicit EmptyPlace(QWidget* parent = nullptr);

        void set(const QString& title, const QString& sentence);
        QString title() const;
        // The logo is open, unless the place says that something is closed for good.
        void setLocked(bool locked);
        // The main button is the green bolt, the other one quiet.
        QPushButton* addMainButton(const QString& text);
        QPushButton* addButton(const QString& text);

    private:
        QPushButton* add(const QString& text, const char* look);

        class Logo;

        Logo* m_logo;
        QLabel* m_title;
        QLabel* m_sentence;
        QHBoxLayout* m_buttons;
    };
} // namespace Qafl

#endif // QAFL_EMPTYPLACE_H
