/*
 *  Copyright (C) 2026 Qafl contributors
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 2 or (at your option)
 *  version 3 of the License.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#ifndef QAFL_SHORTCUTS_H
#define QAFL_SHORTCUTS_H

#include <QKeySequence>
#include <QList>
#include <QRect>
#include <QString>
#include <QStringList>
#include <Qt>

class QObject;

class MainWindow;

namespace Qafl::Shortcuts
{
    enum Role
    {
        KindRole = Qt::UserRole,
        TokensRole,
        ShortcutTextRole,
        ActionEnabledRole,
        ActionIdRole,
    };

    struct RowGeometry
    {
        QRect labelRect;
        QRect keycapsGroupRect;
        QList<QRect> keycapRects;
    };

    // Every window-level QShortcut that should appear in the Ctrl+/ sheet carries a label set here.
    // The sheet lists curated rows first and then generates a row for every other labelled
    // QShortcut and every QAction with a shortcut, so the sheet cannot drift from what is bound.
    inline constexpr const char* LabelProperty = "qaflShortcutLabel";
    void describe(QObject* shortcut, const QString& label);

    void install(MainWindow* window);
    QStringList keycapTokens(const QKeySequence& sequence);
    QStringList keycapTokensFromNativeText(const QString& nativeText);
    RowGeometry computeRowGeometry(const QRect& rowRect, Qt::LayoutDirection direction, const QStringList& tokens);
} // namespace Qafl::Shortcuts

#endif // QAFL_SHORTCUTS_H
