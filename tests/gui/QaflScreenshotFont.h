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

#ifndef QAFL_SCREENSHOT_FONT_H
#define QAFL_SCREENSHOT_FONT_H

#include <QApplication>
#include <QDir>
#include <QFontDatabase>

namespace Qafl::Test
{
    inline void applyScreenshotFont()
    {
#ifdef Q_OS_WIN
        if (QGuiApplication::platformName() != QStringLiteral("offscreen")) {
            return;
        }

        // The offscreen platform requests generic Sans Serif, which can resolve to an unrelated
        // installed face. Select the family used by the native Windows QMessageBox font.
        const auto family = QStringLiteral("Segoe UI");
        if (!QFontDatabase::hasFamily(family)) {
            const auto windows = qEnvironmentVariable("WINDIR");
            if (windows.isEmpty()) {
                return;
            }
            const QDir fonts(QDir(windows).filePath(QStringLiteral("Fonts")));
            QFontDatabase::addApplicationFont(fonts.filePath(QStringLiteral("segoeui.ttf")));
            QFontDatabase::addApplicationFont(fonts.filePath(QStringLiteral("seguisb.ttf")));
        }
        if (!QFontDatabase::hasFamily(family)) {
            return;
        }

        auto font = QApplication::font("QMessageBox");
        font.setFamily(family);
        font.setHintingPreference(QFont::PreferDefaultHinting);
        QApplication::setFont(font);
#endif
    }
} // namespace Qafl::Test

#endif // QAFL_SCREENSHOT_FONT_H
