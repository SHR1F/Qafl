/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef QAFL_SENTENCE_H
#define QAFL_SENTENCE_H

#include <QComboBox>
#include <QList>
#include <QWidget>

namespace Qafl
{
    // One choice in the middle of a sentence: a combo box that is a word of it.
    class SentencePick final : public QComboBox
    {
        Q_OBJECT

    public:
        explicit SentencePick(QWidget* parent = nullptr);

        // What the sentence shows for the choice, which can differ from its name in the list.
        QString shownText() const;

        QSize sizeHint() const override;
        QSize minimumSizeHint() const override;
        void showPopup() override;

    protected:
        void paintEvent(QPaintEvent* event) override;
        void wheelEvent(QWheelEvent* event) override;
        void changeEvent(QEvent* event) override;

    };

    // "The vault locks after [15 minutes] without use." The words and the choices wrap together, in both directions.
    class Sentence final : public QWidget
    {
        Q_OBJECT

    public:
        explicit Sentence(QWidget* parent = nullptr);

        SentencePick* addPick(const QString& name, const QString& accessibleName, const QString& description);
        // %1 stands for the first pick, and so on. One that the text leaves out is hidden.
        void setText(const QString& text);
        // The sentence as it reads now, choices included.
        QString words() const;

        bool hasHeightForWidth() const override;
        int heightForWidth(int width) const override;
        QSize sizeHint() const override;
        QSize minimumSizeHint() const override;

    protected:
        void paintEvent(QPaintEvent* event) override;
        void resizeEvent(QResizeEvent* event) override;
        void changeEvent(QEvent* event) override;
        bool event(QEvent* event) override;

    private:
        struct Piece
        {
            QString before;
            QString after;
            int pick = -1;
        };
        struct Placed
        {
            QString word;
            QRect rect;
            int pick = -1;
        };

        QList<Placed> place(int width, int* height) const;
        void arrange();

        QString m_text;
        QList<Piece> m_pieces;
        QList<SentencePick*> m_picks;
        QList<Placed> m_placed;
    };
} // namespace Qafl

#endif // QAFL_SENTENCE_H
