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

#include "QaflPalette.h"

#include "gui/styles/StateColorPalette.h"

#include <QColor>
#include <QDialog>
#include <QFile>
#include <QMainWindow>
#include <QMenuBar>
#include <QToolBar>
#include <QWidget>

#include <initializer_list>
#include <utility>

namespace Qafl
{
    namespace
    {
        QString hex(QRgb c)
        {
            return QColor(c).name(QColor::HexRgb).toUpper();
        }
    } // namespace

    Tokens tokens(bool dark)
    {
        if (!dark) {
            return LightTokens;
        }
        Tokens t = DarkTokens;
        // Temporary switch for the Phase 1 "dark accent A vs B" comparison screenshots.
        if (qgetenv("QAFL_DARK_ACCENT").toUpper() == "B") {
            t.accent = DarkAccentSoft;
            t.accentHover = DarkAccentSoftHover;
            t.healthExcellent = DarkAccentSoft;
        }
        return t;
    }

    void fillPalette(QPalette& p, bool dark)
    {
        const Tokens t = tokens(dark);
        auto all = [&p](QPalette::ColorRole role, QRgb c) { p.setColor(QPalette::All, role, QColor(c)); };

        // Calm, modern look: inactive windows keep the same colors as active ones.
        all(QPalette::Window, t.bgWindow);
        all(QPalette::WindowText, t.textPrimary);
        all(QPalette::Base, t.bgSurface);
        all(QPalette::AlternateBase, t.bgSurfaceAlt);
        all(QPalette::Text, t.textPrimary);
        all(QPalette::PlaceholderText, t.textPlaceholder);
        all(QPalette::BrightText, t.bgSurface);
        all(QPalette::Button, t.bgControl);
        all(QPalette::ButtonText, t.textPrimary);
        all(QPalette::ToolTipBase, t.bgTooltip);
        all(QPalette::ToolTipText, t.textPrimary);

        // Strong accent for controls (checked boxes, default buttons, focus). List rows use the
        // subtle accent through qafl.qss (selection-background-color).
        all(QPalette::Highlight, t.accent);
        all(QPalette::HighlightedText, t.accentOn);
        all(QPalette::Link, t.accent);
        all(QPalette::LinkVisited, t.accent);
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
        all(QPalette::Accent, t.accent);
#endif

        // Bevel roles, mapped onto surfaces and borders (no 3D look).
        all(QPalette::Light, dark ? t.bgElevated : t.bgSurface);
        all(QPalette::Midlight, t.bgControlHover);
        all(QPalette::Mid, t.borderSubtle);
        all(QPalette::Dark, t.borderStrong);
        all(QPalette::Shadow, t.borderInput);

        // Disabled state.
        for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText, QPalette::PlaceholderText}) {
            p.setColor(QPalette::Disabled, role, QColor(t.textDisabled));
        }
        p.setColor(QPalette::Disabled, QPalette::Base, QColor(t.bgWindow));
        p.setColor(QPalette::Disabled, QPalette::Button, QColor(t.bgWindow));
        p.setColor(QPalette::Disabled, QPalette::Highlight, QColor(t.borderStrong));
        p.setColor(QPalette::Disabled, QPalette::HighlightedText, QColor(t.textDisabled));
    }

    QString styleSheet(bool dark)
    {
        QFile file(QStringLiteral(":/styles/qafl/qafl.qss"));
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            qWarning("Failed to load Qafl stylesheet.");
            return {};
        }
        QString qss = QString::fromUtf8(file.readAll());

        const Tokens t = tokens(dark);
        const std::initializer_list<std::pair<const char*, QRgb>> vars = {
            {"bg.window", t.bgWindow},
            {"bg.surface", t.bgSurface},
            {"bg.elevated", t.bgElevated},
            {"bg.control", t.bgControl},
            {"bg.control-hover", t.bgControlHover},
            {"bg.tooltip", t.bgTooltip},
            {"border.subtle", t.borderSubtle},
            {"border.strong", t.borderStrong},
            {"border.input", t.borderInput},
            {"text.primary", t.textPrimary},
            {"text.secondary", t.textSecondary},
            {"accent.default", t.accent},
            {"accent.hover", t.accentHover},
            {"accent.on", t.accentOn},
            {"accent.subtle", t.accentSubtle},
            {"accent.subtle-text", t.accentSubtleText},
        };
        for (const auto& v : vars) {
            qss.replace(QStringLiteral("${%1}").arg(QLatin1String(v.first)), hex(v.second));
        }
        if (qss.contains(QStringLiteral("${"))) {
            qWarning("Qafl stylesheet has an unknown token.");
        }
        return qss;
    }

    bool polishWindow(QWidget* widget, bool dark)
    {
        if (qobject_cast<QMainWindow*>(widget) || qobject_cast<QDialog*>(widget) || qobject_cast<QMenuBar*>(widget)
            || qobject_cast<QToolBar*>(widget)) {
            auto palette = widget->palette();
            palette.setColor(QPalette::All, QPalette::Window, QColor(tokens(dark).bgWindow));
            widget->setPalette(palette);
            return true;
        }
        return false;
    }

    void fillStateColors(StateColorPalette& p, bool dark)
    {
        using R = StateColorPalette::ColorRole;
        const Tokens t = tokens(dark);
        // Error / Warning / Info / Incomplete are used as *backgrounds* behind normal text
        // (invalid URL, mismatching password), so they get the soft banner tints.
        p.setColor(R::Error, QColor(t.bannerDanger));
        p.setColor(R::Warning, QColor(t.bannerWarning));
        p.setColor(R::Info, QColor(t.bannerInfo));
        p.setColor(R::Incomplete, QColor(t.bannerWarning));

        p.setColor(R::HealthCritical, QColor(t.healthCritical));
        p.setColor(R::HealthBad, QColor(t.healthBad));
        p.setColor(R::HealthPoor, QColor(t.healthBad));
        p.setColor(R::HealthWeak, QColor(t.healthWeak));
        p.setColor(R::HealthOk, QColor(t.healthOk));
        p.setColor(R::HealthExcellent, QColor(t.healthExcellent));

        // True / False are used as *text* colors.
        p.setColor(R::True, QColor(t.accent));
        p.setColor(R::False, QColor(t.danger));
    }
} // namespace Qafl
