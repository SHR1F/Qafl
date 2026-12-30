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

#ifndef QAFL_SMALLWINDOW_H
#define QAFL_SMALLWINDOW_H

#include <QDialog>
#include <QPointer>

class QHBoxLayout;
class QLabel;
class QPushButton;
class QVBoxLayout;

namespace Qafl
{
    // The one shape of Qafl's own small windows: a sheet over the dimmed window it belongs to, with a title
    // that says what it is, a sentence when one helps, the content, and the buttons at the end of the reading
    // line. Escape closes it, and it goes away when the vault locks.
    class SmallWindow : public QDialog
    {
        Q_OBJECT

    public:
        enum class Width
        {
            Narrow, // one question or one picture
            Usual,
            Wide, // lists
        };

        SmallWindow(QWidget* parent, const QString& title, Width width = Width::Usual);
        ~SmallWindow() override;

        void setTitle(const QString& title);
        // Secrets, codes and file names stay left to right.
        void setTitleLeftToRight(bool leftToRight);
        QVBoxLayout* body() const;
        // A quieter sentence in the body.
        QLabel* addText(const QString& text);
        // The bolt-shaped main button, a quiet one, and one that is only words. In this order on screen.
        QPushButton* addMainButton(const QString& text);
        QPushButton* addButton(const QString& text);
        QPushButton* addWordButton(const QString& text);
        // A small window of a vault closes with it.
        template <typename Vault> void closeWith(Vault* vault)
        {
            if (vault) {
                connect(vault, &Vault::databaseLockRequested, this, &QDialog::reject);
                connect(vault, &Vault::databaseLocked, this, &QDialog::reject);
                connect(vault, &Vault::databaseReplaced, this, &QDialog::reject);
            }
        }

    protected:
        bool event(QEvent* event) override;
        void showEvent(QShowEvent* event) override;
        void hideEvent(QHideEvent* event) override;
        void mousePressEvent(QMouseEvent* event) override;
        void paintEvent(QPaintEvent* event) override;

    private:
        class Veil;

        QPushButton* add(const QString& text, const char* look);
        void place();

        QPointer<Veil> m_veil;
        QLabel* m_title;
        QVBoxLayout* m_body;
        QHBoxLayout* m_buttons;
        QWidget* m_buttonsHost;
    };
} // namespace Qafl

#endif // QAFL_SMALLWINDOW_H
