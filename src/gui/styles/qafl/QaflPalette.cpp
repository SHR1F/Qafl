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

#include "QaflIcons.h"
#include "QaflMenus.h"
#include "QaflSettings.h"
#include "gui/styles/StateColorPalette.h"

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QColor>
#include <QComboBox>
#include <QDialog>
#include <QLineEdit>
#include <QRegularExpression>
#include <QScrollBar>
#include <QTabBar>
#include <QFile>
#include <QFrame>
#include <QPainter>
#include <QPixmap>
#include <QToolButton>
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

    namespace
    {
        bool g_active = false;
        bool g_dark = false;
        auto g_neutrals = Settings::Neutrals::Warm;
    } // namespace

    Tokens tokens(bool dark)
    {
        if (g_neutrals == Settings::Neutrals::Cool) {
            return dark ? CoolDarkTokens : CoolLightTokens;
        }
        return dark ? NightDarkTokens : WarmLightTokens;
    }

    void setTheme(bool active, bool dark)
    {
        const auto neutrals = active ? Settings::neutrals() : g_neutrals;
        const bool activeChanged = active != g_active;
        const bool changed = activeChanged || (active && (dark != g_dark || neutrals != g_neutrals));
        g_active = active;
        g_dark = dark;
        g_neutrals = neutrals;
        Menus::setActive(active);
        if (activeChanged) {
            emit Settings::changes().themeActiveChanged(active);
        }
        if (changed) {
            IconTheme::clearLetterTiles();
            if (Settings::iconStyle() == Settings::IconStyle::Outline) {
                emit Settings::changes().databaseIconsChanged();
            } else {
                emit Settings::changes().letterTilesChanged();
            }
        }
    }

    bool isActive()
    {
        return g_active;
    }

    bool isDark()
    {
        return g_dark;
    }

    QBrush chipBrush(const QBrush& upstream)
    {
        return isActive() ? QBrush(QColor(current().chipBg)) : upstream;
    }

    QBrush chipCloseBackground(const QBrush& upstream)
    {
        return isActive() ? QBrush(Qt::NoBrush) : upstream;
    }

    QBrush chipCloseGlyph(const QBrush& upstream)
    {
        return isActive() ? QBrush(QColor(current().accentSubtleText)) : upstream;
    }

    QString adjustAppStyleSheet(const QString& qss)
    {
        if (!isActive()) {
            return qss;
        }
        // Buttons and popup menus are painted by the Qafl styles.
        // Comments are removed first so a commented brace can't confuse the match.
        QString clean = qss;
        clean.remove(QRegularExpression(QStringLiteral(R"(/\*.*?\*/)"),
                                        QRegularExpression::DotMatchesEverythingOption));
        // The upstream qss has no nested braces, so each "selectors { body }" is one rule.
        static const QRegularExpression rule(QStringLiteral(R"(([^{}]*)\{([^}]*)\})"));
        QString out;
        auto it = rule.globalMatch(clean);
        while (it.hasNext()) {
            const auto m = it.next();
            const auto selectors = m.captured(1).trimmed();
            if (!selectors.startsWith(QLatin1String("QPushButton")) && selectors != QLatin1String("QMenu")
                && !selectors.startsWith(QLatin1String("QMenu::"))) {
                out += m.captured(0) + QLatin1Char('\n');
            }
        }
        return out;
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
        all(QPalette::Shadow, t.borderStrong); // decorative frames; inputs get border.input in the painter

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
            {"text.selected-secondary", t.textSelectedSecondary},
            {"text.disabled", t.textDisabled},
            {"accent.default", t.accent},
            {"accent.hover", t.accentHover},
            {"accent.on", t.accentOn},
            {"accent.subtle", t.accentSubtle},
            {"accent.subtle-text", t.accentSubtleText},
            {"accent.selected", t.accentSelected},
            {"chip.bg", t.chipBg},
            {"banner.info", t.bannerInfo},
            {"banner.warning", t.bannerWarning},
        };
        for (const auto& v : vars) {
            qss.replace(QStringLiteral("${%1}").arg(QLatin1String(v.first)), hex(v.second));
        }
        if (qss.contains(QStringLiteral("${"))) {
            qWarning("Qafl stylesheet has an unknown token.");
        }
        return qss;
    }

    bool polishWidget(QWidget* widget, bool dark)
    {
        if (!widget) {
            return false;
        }
        // Hover states (and, later, hover animations) need hover events.
        if (qobject_cast<QAbstractButton*>(widget) || qobject_cast<QComboBox*>(widget)
            || qobject_cast<QLineEdit*>(widget) || qobject_cast<QScrollBar*>(widget)
            || qobject_cast<QTabBar*>(widget)) {
            widget->setAttribute(Qt::WA_Hover, true);
        }
        if (auto view = qobject_cast<QAbstractItemView*>(widget)) {
            view->viewport()->setAttribute(Qt::WA_Hover, true);
        }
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
        p.setColor(R::True, QColor(t.success));
        p.setColor(R::False, QColor(t.danger));
    }
    void styleMessageBanner(QFrame* content, QToolButton* closeButton, int type, const QPixmap& closeIcon, int margin)
    {
        if (!isActive() || !content || !closeButton) {
            return;
        }
        const Tokens t = current();
        // KMessageWidget::MessageType: Positive, Information, Warning, Error.
        QColor bg, status;
        switch (type) {
        case 0:
            bg = QColor(t.bannerSuccess);
            status = QColor(t.success);
            break;
        case 2:
            bg = QColor(t.bannerWarning);
            status = QColor(t.warning);
            break;
        case 3:
            bg = QColor(t.bannerDanger);
            status = QColor(t.danger);
            break;
        default:
            bg = QColor(t.bannerInfo);
            status = QColor(t.info);
            break;
        }
        auto mix = [](const QColor& a, const QColor& b, qreal f) {
            return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * f,
                                    a.greenF() + (b.greenF() - a.greenF()) * f,
                                    a.blueF() + (b.blueF() - a.blueF()) * f);
        };
        const bool unlockError = type == 3 && content->parentWidget()->property("qaflUnlockMessages").toBool();
        const QColor text(unlockError ? t.danger : t.textPrimary);

        QPixmap icon = closeIcon;
        if (!icon.isNull()) {
            QPainter p(&icon);
            p.setCompositionMode(QPainter::CompositionMode_SourceIn);
            p.fillRect(icon.rect(), text);
        }
        closeButton->setIcon(icon);
        closeButton->setStyleSheet(QStringLiteral("QToolButton { background: transparent; border: none; border-radius: 4px; }"
                                                  "QToolButton:hover, QToolButton:focus { background: %1; }")
                                       .arg(mix(bg, status, 0.18).name()));
        content->setStyleSheet(QStringLiteral(".QFrame { background-color: %1; border: 1px solid %2; border-radius: 8px;"
                                              " margin: %3px; padding: 5px; }"
                                              ".QLabel { color: %4; }")
                                   .arg(bg.name(), mix(bg, status, 0.35).name())
                                   .arg(margin)
                                   .arg(text.name()));
    }
} // namespace Qafl
