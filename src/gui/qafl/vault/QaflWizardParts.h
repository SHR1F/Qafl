/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef QAFL_WIZARDPARTS_H
#define QAFL_WIZARDPARTS_H

#include <QAbstractButton>
#include <QPixmap>

#include <functional>

class QLabel;
class QWizard;

namespace Qafl::Door
{
    class Side;
}

// What the two windows with steps have in common: making a vault and bringing passwords in.
namespace Qafl::Wizards
{
    struct Header
    {
        QWidget* root = nullptr;
        QLabel* step = nullptr;
        QLabel* title = nullptr;
        QLabel* sentence = nullptr;
    };
    // "Step 1 of 2" with a short line for each step, the heading and one sentence.
    Header makeHeader(QWidget* parent, int step, int steps, const QString& title, const QString& sentence);

    // One of several to choose from: a place, or an app.
    class Tile final : public QAbstractButton
    {
    public:
        enum class Shape
        {
            Line, // the picture beside the words
            Block, // the picture above them
        };

        Tile(Shape shape, QWidget* parent);

        void setGlyph(const QString& icon);
        void setPicture(const std::function<QPixmap(int side, qreal ratio)>& picture);
        void setWords(const QString& title, const QString& detail);

        // Enter or a double click: chosen, and on to the next step.
        std::function<void()> taken;
        // An arrow, Home or End, when the group moves on its own terms.
        std::function<void(int key)> arrow;

        QSize sizeHint() const override;

    protected:
        void mouseDoubleClickEvent(QMouseEvent* event) override;
        void keyPressEvent(QKeyEvent* event) override;
        void paintEvent(QPaintEvent* event) override;

    private:
        int tileHeight() const;

        const Shape m_shape;
        QString m_glyph;
        std::function<QPixmap(int, qreal)> m_picture;
        QString m_title;
        QString m_detail;
    };

    // Tiles beside each other, as many to a line as fit. One of them is chosen.
    class TileGrid final : public QWidget
    {
    public:
        TileGrid(int leastWidth, QWidget* parent);

        void addTile(Tile* tile);

        bool hasHeightForWidth() const override;
        int heightForWidth(int width) const override;
        QSize sizeHint() const override;
        QSize minimumSizeHint() const override;

    protected:
        void resizeEvent(QResizeEvent* event) override;
        void changeEvent(QEvent* event) override;

    private:
        int columns(int width) const;
        void place();

        const int m_leastWidth;
        QList<Tile*> m_tiles;
    };

    // The door on one side and the pages on the other, with the buttons in Qafl's look. On a small screen the
    // window takes what there is, and the pages get the door's room when they need it.
    void dress(QWizard* wizard, Door::Side* door, int pageWidth);
} // namespace Qafl::Wizards

#endif // QAFL_WIZARDPARTS_H
