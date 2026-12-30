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

#include "gui/styles/qafl/QaflType.h"

#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/settings/QaflSettings.h"

#include <QApplication>
#include <QEvent>
#include <QFontDatabase>
#include <QLabel>
#include <QPointer>
#include <QResource>
#include <QScopedValueRollback>
#include <QScreen>
#include <QWidget>
#include <QtMath>

#include <algorithm>

// Q_INIT_RESOURCE must be used outside of any namespace.
static void initQaflFontResources()
{
    Q_INIT_RESOURCE(qaflfonts);
}

namespace Qafl::Type
{
    namespace
    {
        constexpr auto DisplayFamily = "Qafl Display";

        bool useBundledFonts()
        {
            return isActive() && Settings::fontMode() == Settings::FontMode::Qafl;
        }

        qreal baseSize(const QFont& base)
        {
            if (base.pointSizeF() > 0) {
                return base.pointSizeF();
            }
            return base.pixelSize() * 72.0 / QGuiApplication::primaryScreen()->logicalDotsPerInchY();
        }

        QFont uiFont(qreal offset, QFont::Weight weight, qreal minimum = 0)
        {
            auto font = QApplication::font();
            font.setPointSizeF(qMax(minimum, baseSize(font) + offset));
            font.setStyleName({});
            font.setWeight(weight);
            return font;
        }

        QFont scaledPxFont(qreal pxAtDefault, QFont::Weight weight, qreal letterSpacing = 0.0)
        {
            auto font = QApplication::font();
            // Default UI font is 9 pt (12 px at 96 DPI); scale proportionally with user font-size settings.
            font.setPointSizeF(qMax<qreal>(8.0, pxAtDefault * baseSize(font) / 12.0));
            font.setStyleName({});
            font.setWeight(weight);
            if (letterSpacing > 0.0) {
                font.setLetterSpacing(QFont::AbsoluteSpacing, letterSpacing);
            }
            return font;
        }

        // Headings use the display face, which draws Latin and Arabic with one hand.
        QFont heading(QFont font)
        {
            if (useBundledFonts()) {
                font.setFamilies(QStringList{QLatin1String(DisplayFamily)} + font.families());
            }
            return font;
        }

        // The display face hangs its Arabic letters lower than the line that it reports, and a label cuts off what
        // is below its last line. Headings in Latin letters keep their height.
        constexpr qreal ArabicBelowLine = 0.2; // em

        bool hasArabic(const QString& text)
        {
            return std::any_of(text.cbegin(), text.cend(), [](QChar one) {
                return one.script() == QChar::Script_Arabic && one.isLetter();
            });
        }

        class WidgetFont : public QObject
        {
        public:
            WidgetFont(QWidget* widget, Style style)
                : QObject(widget)
                , m_widget(widget)
                , m_style(style)
            {
                setObjectName(QStringLiteral("qaflWidgetFont"));
                widget->installEventFilter(this);
                m_label = qobject_cast<QLabel*>(widget);
                followParent();
                refresh();
            }

            void setStyle(Style style)
            {
                m_style = style;
                refresh();
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (watched != m_widget) {
                    // A new text asks for a new layout, and the room has to be there when it is made.
                    if (event->type() == QEvent::LayoutRequest) {
                        makeRoom();
                    }
                    return false;
                }
                if (event->type() == QEvent::ParentChange) {
                    followParent();
                } else if (event->type() == QEvent::Show) {
                    makeRoom();
                }
                if (event->type() == QEvent::ApplicationFontChange
                    || (isActive() && (event->type() == QEvent::StyleChange || event->type() == QEvent::Polish
                                       || event->type() == QEvent::FontChange))) {
                    refresh();
                }
                return false;
            }

        private:
            void refresh()
            {
                if (m_refreshing) {
                    return;
                }
                const auto font = m_style();
                if (m_widget->font() != font) {
                    const QScopedValueRollback guard(m_refreshing, true);
                    m_widget->setFont(font);
                }
                makeRoom();
            }

            void followParent()
            {
                if (!m_label || m_parent == m_label->parentWidget()) {
                    return;
                }
                if (m_parent) {
                    m_parent->removeEventFilter(this);
                }
                m_parent = m_label->parentWidget();
                if (m_parent) {
                    m_parent->installEventFilter(this);
                }
            }

            void makeRoom()
            {
                if (!m_label) {
                    return;
                }
                const auto& font = m_label->font();
                const bool display = font.families().value(0) == QLatin1String(DisplayFamily);
                const int room = display && hasArabic(m_label->text())
                                     ? qCeil(QFontInfo(font).pixelSize() * ArabicBelowLine)
                                     : 0;
                if (room != m_room) {
                    auto margins = m_label->contentsMargins();
                    margins.setBottom(margins.bottom() + room - m_room);
                    m_room = room;
                    m_label->setContentsMargins(margins);
                }
            }

            QWidget* const m_widget;
            QLabel* m_label = nullptr;
            QPointer<QWidget> m_parent;
            int m_room = 0;
            Style m_style;
            bool m_refreshing = false;
        };
    } // namespace

    void ensureBundledFontsLoaded()
    {
        static const bool loaded = [] {
            initQaflFontResources();
            // docs/design/build_fonts.py writes these files.
            for (const auto* file : {"QaflUI-Regular", "QaflUI-Medium", "QaflUI-SemiBold",
                                     "QaflArabic-Regular", "QaflArabic-Medium", "QaflArabic-SemiBold",
                                     "QaflDisplay-Medium", "QaflDisplay-SemiBold",
                                     "QaflCode-Regular", "QaflCode-Medium", "QaflCode-SemiBold"}) {
                const auto path = QStringLiteral(":/fonts/qafl/%1.ttf").arg(QLatin1String(file));
                if (QFontDatabase::addApplicationFont(path) < 0) {
                    qWarning("Could not load bundled Qafl font %s", qPrintable(path));
                }
            }
            return true;
        }();
        Q_UNUSED(loaded);
    }

    void applyApplicationFont(QFont& font)
    {
#ifdef Q_OS_WIN
        static const auto classicFamilies = QStringList{QApplication::font("QMessageBox").family()};
        static const auto systemFamilies = [] {
            QStringList list{QStringLiteral("Segoe UI Variable Text"), QStringLiteral("Segoe UI Variable")};
            const auto fallback = QApplication::font("QMessageBox").family();
            if (!fallback.isEmpty() && !list.contains(fallback)) {
                list.append(fallback);
            }
            if (!list.contains(QStringLiteral("Segoe UI"))) {
                list.append(QStringLiteral("Segoe UI"));
            }
            return list;
        }();
#else
        static const auto classicFamilies = QApplication::font().families();
        static const auto systemFamilies = classicFamilies;
#endif
        if (useBundledFonts()) {
            ensureBundledFontsLoaded();
            font.setFamilies({QStringLiteral("Qafl UI"),
                              QStringLiteral("Qafl Arabic"),
                              QStringLiteral("Segoe UI Variable Text"),
                              QStringLiteral("Microsoft YaHei UI"),
                              QStringLiteral("Microsoft JhengHei UI"),
                              QStringLiteral("Yu Gothic UI"),
                              QStringLiteral("Malgun Gothic"),
                              QStringLiteral("Nirmala UI"),
                              QStringLiteral("Leelawadee UI"),
                              QStringLiteral("Segoe UI")});
        } else if (isActive()) {
            font.setFamilies(systemFamilies);
        } else {
            font.setFamilies(classicFamilies);
        }
    }

    QFont caption()
    {
        const qreal minSize = (isActive() && Settings::uiZoomPercent() < Settings::DefaultUiZoomPercent) ? 7.5 : 9.0;
        return uiFont(-1, QFont::Normal, minSize);
    }

    QFont captionStrong()
    {
        const qreal minSize = (isActive() && Settings::uiZoomPercent() < Settings::DefaultUiZoomPercent) ? 7.5 : 9.0;
        return uiFont(-1, QFont::DemiBold, minSize);
    }

    QFont body()
    {
        return uiFont(0, QFont::Normal);
    }

    QFont bodyStrong()
    {
        return uiFont(0, QFont::DemiBold);
    }

    // Row titles in a list of settings: a step lighter than section headings (DemiBold), so a
    // page reads heading > row > description instead of every line in bold.
    QFont bodyMedium()
    {
        return uiFont(0, QFont::Medium);
    }

    QFont subtitle()
    {
        return uiFont(1, QFont::DemiBold);
    }

    QFont title()
    {
        return heading(uiFont(4, QFont::DemiBold));
    }

    QFont display()
    {
        return heading(uiFont(10, QFont::DemiBold));
    }

    QFont mono()
    {
        auto font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
        QStringList families{QStringLiteral("Cascadia Mono"), QStringLiteral("Consolas")};
#ifndef Q_OS_WIN
        families.append(font.family());
#endif
        if (useBundledFonts()) {
            ensureBundledFontsLoaded();
            families.prepend(QStringLiteral("Qafl Code"));
        }
        font.setFamilies(families);
        font.setStyleHint(QFont::Monospace);
        font.setFixedPitch(true);
        font.setPointSizeF(baseSize(QApplication::font()));
        font.setStyleName({});
        font.setWeight(QFont::Normal);
        font.setStyle(QFont::StyleNormal);
#if QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)
        font.setFeature(QFont::Tag("tnum"), 1);
        font.setFeature(QFont::Tag("zero"), 1);
#endif
        return font;
    }

    QFont listTitle()
    {
        return scaledPxFont(14.0, QFont::Medium);
    }

    QFont listTitleSelected()
    {
        return scaledPxFont(14.0, QFont::DemiBold);
    }

    QFont listSecondary()
    {
        return scaledPxFont(12.5, QFont::Normal);
    }

    QFont listSection()
    {
        return scaledPxFont(11.5, QFont::DemiBold, 0.6);
    }

    QFont controlLabel()
    {
        return scaledPxFont(13.5, QFont::DemiBold);
    }

    QFont controlLabelRegular()
    {
        return scaledPxFont(13.5, QFont::Medium);
    }

    QFont detailTitle()
    {
        return heading(scaledPxFont(24.0, QFont::DemiBold));
    }

    QFont fieldLabel()
    {
        return scaledPxFont(12.5, QFont::Normal);
    }

    QFont fieldValue()
    {
        return scaledPxFont(15.5, QFont::Medium);
    }

    QFont noteText()
    {
        return scaledPxFont(14.0, QFont::Normal);
    }

    QFont fieldValueMono()
    {
        auto font = mono();
        font.setPointSizeF(qMax<qreal>(8.0, 15.5 * baseSize(QApplication::font()) / 12.0));
        font.setLetterSpacing(QFont::AbsoluteSpacing, 0.5);
        return font;
    }

    QFont verificationCode()
    {
        auto font = mono();
        font.setPointSizeF(qMax<qreal>(14.0, 26.0 * baseSize(QApplication::font()) / 12.0));
        font.setWeight(QFont::DemiBold);
        font.setLetterSpacing(QFont::AbsoluteSpacing, 1.5);
        return font;
    }

    QFont metaText()
    {
        return scaledPxFont(13.0, QFont::Normal);
    }

    QFont sidebarLabel()
    {
        return scaledPxFont(13.5, QFont::Medium);
    }

    QFont sidebarLabelStrong()
    {
        return scaledPxFont(13.5, QFont::DemiBold);
    }

    QFont vaultName()
    {
        return heading(scaledPxFont(15.0, QFont::DemiBold));
    }

    QFont pageTitle()
    {
        return heading(scaledPxFont(20.0, QFont::DemiBold));
    }

    QFont sectionHeading()
    {
        return heading(scaledPxFont(15.0, QFont::DemiBold));
    }

    QFont sentence()
    {
        return heading(scaledPxFont(18.0, QFont::Medium));
    }

    QFont sentencePick()
    {
        return heading(scaledPxFont(16.0, QFont::DemiBold));
    }

    QFont searchText()
    {
        return scaledPxFont(18.0, QFont::Normal);
    }

    QFont badge()
    {
        return scaledPxFont(11.5, QFont::DemiBold);
    }

    QFont keycap()
    {
        return scaledPxFont(12.0, QFont::Medium);
    }

    QFont keycapMono()
    {
        auto font = mono();
        font.setPointSizeF(qMax<qreal>(8.0, 12.0 * baseSize(QApplication::font()) / 12.0));
        font.setWeight(QFont::Medium);
        return font;
    }

    // One big size without hinting, so the outline does not depend on the text size in use.
    QFont tileLetters()
    {
        auto font = bodyStrong();
        font.setPixelSize(64);
        font.setHintingPreference(QFont::PreferNoHinting);
        return font;
    }

    QFont largeTypeChar()
    {
        auto font = mono();
        font.setPointSizeF(qMax<qreal>(14.0, 28.0 * baseSize(QApplication::font()) / 12.0));
        font.setWeight(QFont::DemiBold);
        return font;
    }

    QFont largeTypeIndex()
    {
        auto font = mono();
        font.setPointSizeF(qMax<qreal>(8.0, 10.5 * baseSize(QApplication::font()) / 12.0));
        font.setWeight(QFont::Normal);
        return font;
    }

    QTextCharFormat matched(const QColor& color)
    {
        QTextCharFormat format;
        format.setForeground(color);
        format.setFontWeight(QFont::Bold);
        return format;
    }

    void startWithLanguage(QLabel* label, Qt::Alignment vertical)
    {
        label->setAlignment((label->isRightToLeft() ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignAbsolute | vertical);
    }

    void apply(QWidget* widget, Style style)
    {
        for (auto* child : widget->children()) {
            if (auto* existing = dynamic_cast<WidgetFont*>(child)) {
                existing->setStyle(style);
                return;
            }
        }
        new WidgetFont(widget, style);
    }

    void applyMono(QWidget* widget)
    {
        widget->setLayoutDirection(Qt::LeftToRight);
        apply(widget, mono);
    }
} // namespace Qafl::Type
