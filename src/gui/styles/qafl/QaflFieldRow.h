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

#ifndef QAFL_FIELDROW_H
#define QAFL_FIELDROW_H

#include <QPointer>
#include <QTextLayout>
#include <QTimer>
#include <QToolButton>
#include <QWidget>

#include <functional>

class QHBoxLayout;
class QLabel;
class QVBoxLayout;

namespace Qafl
{
    // The word at the end of a field: "Copy" while the pointer or the keyboard is on the row, and a tick with
    // "Copied" for a moment after. It is a button too, for people who aim at words.
    class CopyWord : public QToolButton
    {
        Q_OBJECT

    public:
        explicit CopyWord(QWidget* parent = nullptr);

        // Shows the tick, and brings the word back after a moment.
        void showCopied();
        // Forgets the tick, because the row now shows something else.
        void reset();
        bool isCopied() const;
        // Only the icon, for the list layout's narrow rows.
        void setIconOnly(bool iconOnly);

        QSize sizeHint() const override;
        QSize minimumSizeHint() const override;

    signals:
        void copiedChanged(bool copied);

    protected:
        void paintEvent(QPaintEvent* event) override;
        void changeEvent(QEvent* event) override;

    private:
        QString word(bool copied) const;

        QTimer m_back;
        bool m_copied = false;
        bool m_iconOnly = false;
    };

    // One saved value inside a RowGroup. The row is the button (DESIGN.md section 23): pressing it anywhere
    // copies the value, dragging over the value still selects text.
    class FieldRow : public QWidget
    {
        Q_OBJECT

    public:
        explicit FieldRow(QWidget* parent = nullptr);

        // The button that does the copying. It is hidden until the pointer or the keyboard is on the row,
        // and keeps its room while hidden, so nothing moves.
        void setCopyButton(QToolButton* button);
        QToolButton* copyButton() const;
        void setCopyOnClick(bool enabled);
        // Copies as a press on the row does. False when there is nothing to copy.
        bool copy();
        void syncCopyVisibility();

    protected:
        bool event(QEvent* event) override;
        bool eventFilter(QObject* watched, QEvent* event) override;
        void focusInEvent(QFocusEvent* event) override;
        void focusOutEvent(QFocusEvent* event) override;
        void keyPressEvent(QKeyEvent* event) override;
        void mousePressEvent(QMouseEvent* event) override;
        void mouseReleaseEvent(QMouseEvent* event) override;
        void paintEvent(QPaintEvent* event) override;
        // Text of the row that is selected right now. Ctrl+C copies that instead of the whole value.
        virtual QString selectedText() const;

    private:
        void watch(QWidget* part);
        void unwatch(QObject* part);
        bool canCopy() const;
        bool handleKey(QKeyEvent* event);
        void release(QPoint globalPosition);

        QPointer<QToolButton> m_copyButton;
        QPoint m_pressPosition;
        bool m_pressed = false;
        bool m_hovered = false;
        bool m_copyOnClick = true;
    };

    // Words that wrap anywhere, can be selected by dragging and copied, and stand at the row's start side in
    // both languages. Secrets can color their digits and symbols.
    class ValueText : public QWidget
    {
        Q_OBJECT

    public:
        explicit ValueText(QWidget* parent = nullptr);

        // Codes, numbers and addresses stay left to right inside Arabic.
        void setValue(const QString& text, bool leftToRight, bool colored = false);
        // Dots in place of the value. Their number says nothing about the value.
        void setMasked(bool masked, int dots = 12);
        void setMono(bool mono);
        void setCrossedOut(bool crossedOut);
        QString text() const;
        QString selectedText() const;
        bool isMasked() const;
        void wipe();

        bool hasHeightForWidth() const override;
        int heightForWidth(int width) const override;
        QSize sizeHint() const override;
        QSize minimumSizeHint() const override;

    protected:
        void paintEvent(QPaintEvent* event) override;
        void changeEvent(QEvent* event) override;
        void mousePressEvent(QMouseEvent* event) override;
        void mouseMoveEvent(QMouseEvent* event) override;
        void mouseDoubleClickEvent(QMouseEvent* event) override;

    private:
        QFont valueFont() const;
        qreal layOut(QTextLayout& layout, qreal width) const;
        int positionAt(const QPointF& point) const;
        void clearSelection();

        QString m_text;
        int m_dots = 12;
        int m_anchor = -1;
        int m_cursor = -1;
        bool m_leftToRight = true;
        bool m_colored = false;
        bool m_masked = false;
        bool m_mono = false;
        bool m_crossedOut = false;
    };

    // A field that draws its own name and value: the ones every kind of item and every extra field share.
    class ValueRow : public FieldRow
    {
        Q_OBJECT

    public:
        struct Value
        {
            QString name;
            QString text;
            bool secret = false;
            bool mono = false;
            bool leftToRight = false; // also when the text starts with an Arabic letter
            QString objectName; // the value, the eye and the copy button get "Value", "Eye" and "Copy" added
            std::function<QString(const QString& text, bool revealed)> display;
            std::function<QString(const QString& text)> copied;
        };

        explicit ValueRow(QWidget* parent = nullptr);

        void setValue(const Value& value);
        QString name() const;
        QString shownText() const;
        bool isRevealed() const;
        void setRevealed(bool revealed);
        void wipe();

    protected:
        void changeEvent(QEvent* event) override;
        QString selectedText() const override;

    private:
        void refresh();

        Value m_value;
        QLabel* const m_name;
        ValueText* const m_text;
        CopyWord* const m_copy;
        QToolButton* const m_eye;
        bool m_revealed = false;
    };
} // namespace Qafl

#endif // QAFL_FIELDROW_H
