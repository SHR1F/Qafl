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

#ifndef QAFL_SEARCHROW_H
#define QAFL_SEARCHROW_H

#include <QFont>
#include <QList>
#include <QRect>
#include <QString>
#include <QVariant>

class Entry;
class QColor;
class QIcon;
class QLineEdit;
class QPainter;
class QWidget;

// What the two searches share, the one in the window and Quick Access over the other programs: how text is
// read, and how a row of results looks. Rows are painted, so typing never builds a widget.
namespace Qafl::detail
{
    // Lower case, no marks, one form for each Arabic letter that has several. `offsets` maps every letter of
    // the answer back to its place in `text`, to show what matched.
    QString normalized(const QString& text, QList<int>* offsets = nullptr);

    // Empty for a protected field. Never resolves a reference, which could read a password.
    QString publicAttribute(const Entry* entry, const QString& key, bool vaultProtected);
    // The same, without a name that only points at another item: its text says nothing to a person.
    QString publicUsername(const Entry* entry, bool vaultProtected);
    QString urlHost(const QString& url);

    QString copyPasswordKeys();
    int wrappedHeight(const QFont& font, const QString& text, int width);

    // Where a row really is inside the space the list gives it.
    QRect rowBody(const QRect& space);
    qreal rowRadius();
    int itemRowHeight();

    int keycapWidth(const QString& text);
    // `onTint`: the cap lies on the chosen row.
    void drawKeycap(QPainter* painter, const QRect& rect, const QString& text, bool onTint);

    void drawRowGround(QPainter* painter, const QRect& row, bool selected, bool hovered);
    // The item's picture for a row, or its general icon when its title is protected.
    QPixmap itemPicture(const Entry* entry, const QWidget* widget);
    void drawRowPicture(QPainter* painter, const QRect& place, const QVariant& picture, const QColor& tint);
    void drawTintedIcon(QPainter* painter, const QIcon& icon, const QRect& rect, const QColor& color);
    // What was typed, short enough to stand inside a sentence.
    QString quoted(const QString& typed);
    void drawRowText(QPainter* painter,
                     const QRect& rect,
                     const QString& text,
                     const QFont& font,
                     const QColor& color,
                     Qt::LayoutDirection direction,
                     const QList<int>& highlights = {});
    // Title over username and website. Names and addresses keep their own direction inside the line.
    void drawItemText(QPainter* painter,
                      const QRect& rect,
                      Qt::LayoutDirection direction,
                      const QString& title,
                      const QString& username,
                      const QString& host,
                      const QList<int>& highlights,
                      const QColor& primary,
                      const QColor& secondary);
    // Typed text starts where the field starts, whichever language it is in, so the cursor of an empty field
    // stands at its placeholder and results never lie across the room from what was typed.
    void keepTextAtStart(QLineEdit* field);

    // A tinted strip that says why the results are not for the text as it stands.
    int noteHeight(const QString& text, int width);
    void drawNote(QPainter* painter, const QRect& space, const QString& text, Qt::LayoutDirection direction);
} // namespace Qafl::detail

#endif // QAFL_SEARCHROW_H
