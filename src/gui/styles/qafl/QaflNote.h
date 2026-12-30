/*
 *  Copyright (C) 2026 Qafl contributors
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 2 or (at your option)
 *  version 3 of the License.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#ifndef QAFL_NOTE_H
#define QAFL_NOTE_H

#include <QFrame>

class QBoxLayout;
class QLabel;
class QPushButton;

namespace Qafl
{
    // A tinted block that tells one thing: a sentence, a second quieter one, and at most two buttons
    // (DESIGN.md section 5). Amber means "yours to look at", red "you will lose something"; nothing
    // else is amber or red.
    class Note : public QFrame
    {
        Q_OBJECT

    public:
        enum class Kind
        {
            Quiet,
            Good,
            Info,
            Warning,
            Danger,
        };

        explicit Note(QWidget* parent = nullptr);

        void set(Kind kind, const QString& iconName, const QString& title, const QString& detail = {});
        Kind kind() const;
        QString title() const;
        QString detail() const;
        // The main button is the bolt; the other one is quiet. Hidden while they have no words.
        QPushButton* mainButton() const;
        QPushButton* otherButton() const;
        void setMainButton(const QString& text);
        void setOtherButton(const QString& text);
        // The button that is the page's own main step is green, on every other note it stays quiet.
        void setMainButtonFilled(bool filled);

    protected:
        void paintEvent(QPaintEvent* event) override;
        void resizeEvent(QResizeEvent* event) override;

    private:
        void refresh();
        void arrange();

        Kind m_kind = Kind::Quiet;
        QString m_iconName;
        QBoxLayout* m_line;
        QBoxLayout* m_buttons;
        QLabel* m_icon;
        QLabel* m_title;
        QLabel* m_detail;
        QPushButton* m_main;
        QPushButton* m_other;
    };
} // namespace Qafl

#endif // QAFL_NOTE_H
