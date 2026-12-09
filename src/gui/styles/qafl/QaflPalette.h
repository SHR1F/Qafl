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

#ifndef QAFL_PALETTE_H
#define QAFL_PALETTE_H

#include "gui/qafl/settings/QaflSettings.h"
#include "gui/qafl/shell/QaflShell.h"
#include "gui/styles/qafl/QaflTokens.h"

#include <QBrush>
#include <QPalette>
#include <QString>

#include <functional>
#include <optional>

class QFrame;
class QPixmap;
class QToolButton;
class QWidget;
class StateColorPalette;

namespace Qafl
{
    // Token set for the current theme.
    Tokens tokens(bool dark);
    AccentTokens accentTokens(Settings::Accent accent, bool dark);

    // Resolve Qafl's tokens before Application updates the style and palette.
    void resolveTheme(QString& baseTheme);
    void setTheme(bool active, bool dark, bool highContrast = false);
    class ThemeApplyScope
    {
    public:
        ThemeApplyScope();
        ~ThemeApplyScope();
        ThemeApplyScope(const ThemeApplyScope&) = delete;
        ThemeApplyScope& operator=(const ThemeApplyScope&) = delete;
    };
    void notifyThemeApplied();
    void applyThemeMode(const QString& mode);
    // Register a widget-owned refresh. The caller initializes the widget separately.
    void installThemeRefresh(QWidget* widget, std::function<void()> refresh);
    void applyApplicationStyle();
    bool isActive();
    bool isDark();
    bool isHighContrast();
    Settings::Accent activeAccent();
    quint64 themeGeneration();
    int focusRingWidth();
    qreal focusRingWidth(qreal standardWidth);
    // Only effective with QStandardPaths test mode enabled.
    void setSystemHighContrastForTesting(std::optional<bool> enabled, std::optional<bool> dark = std::nullopt);
    inline Tokens current()
    {
        return tokens(isDark());
    }

    // Tag chip fill (TagsEdit). Returns the upstream brush unchanged when Qafl is not active.
    QBrush chipBrush(const QBrush& upstream);
    // Tag chip delete button: Qafl draws no filled square (calm style), only the x in
    // accent.subtle-text. Both return the upstream brush unchanged when Qafl is not active.
    QBrush chipCloseBackground(const QBrush& upstream);
    QBrush chipCloseGlyph(const QBrush& upstream);

    // Removes upstream QPushButton rules from the app stylesheet: QSS-painted buttons can't be
    // drawn by the Qafl painter. Called from BaseStyle::polish(QApplication*).
    QString adjustAppStyleSheet(const QString& qss);

    // Fill every QPalette role from the tokens. Called by LightStyle/DarkStyle::standardPalette.
    void fillPalette(QPalette& palette, bool dark);

    // Qafl stylesheet (qafl.qss with tokens substituted), appended after the upstream theme qss.
    QString styleSheet(bool dark);

    // Called first from LightStyle/DarkStyle::polish. Turns on hover tracking for controls and
    // item views. Returns true for windows so they inherit the application palette.
    bool polishWidget(QWidget* widget, bool dark);

    // Status / password-health colors used by StateColorPalette.
    void fillStateColors(StateColorPalette& palette, bool dark);

    // Message banners (KMessageWidget, QAFL-HOOK in setMessageType): status-tinted background,
    // text.primary text, 8px radius (DESIGN.md section 5). `type` is KMessageWidget::MessageType.
    // Does nothing when no Qafl theme is active.
    void styleMessageBanner(QFrame* content, QToolButton* closeButton, int type, const QPixmap& closeIcon, int margin);
} // namespace Qafl

#endif // QAFL_PALETTE_H
