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

#ifndef QAFL_SETTINGSWIDGETS_P_H
#define QAFL_SETTINGSWIDGETS_P_H

#include "gui/qafl/settings/QaflSettingsPages.h"

#include "gui/styles/qafl/QaflDialogs.h"
#include "gui/styles/qafl/QaflIcons.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/qafl/shell/QaflLinks.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflMotion.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/qafl/entry/QaflSiteLogos.h"
#include "gui/styles/qafl/QaflType.h"

#include "autotype/AutoType.h"

#include <QAbstractButton>
#include <QCoreApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QToolButton>
#include <QWidget>

namespace Qafl::SettingsPages::detail
{
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::SettingsPages)
        };

        // Compact segmented pill control (used for Density, Language quick switch, High Contrast).
        class SettingsSegmented final : public QWidget
        {
        public:
            explicit SettingsSegmented(QWidget* parent = nullptr)
                : QWidget(parent)
                , m_group(new QButtonGroup(this))
                , m_layout(new QHBoxLayout(this))
            {
                m_group->setExclusive(true);
                m_layout->setContentsMargins(Metrics::margins(3, 3));
                m_layout->setSpacing(Metrics::s(2));
                setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
                setMinimumHeight(Metrics::s(32));
                installThemeRefresh(this, [this] { update(); });
                connect(&Settings::changes(), &Settings::Changes::uiZoomChanged, this, [this] {
                    setMinimumHeight(Metrics::s(32));
                    updateGeometry();
                    update();
                });
            }

            QToolButton* addSegment(const QString& objectName,
                                    const QString& label,
                                    const QVariant& value,
                                    const QString& description)
            {
                auto* btn = new QToolButton(this);
                btn->setObjectName(objectName);
                btn->setText(label);
                btn->setAccessibleName(label);
                btn->setAccessibleDescription(description);
                btn->setProperty("qaflSegmentValue", value);
                btn->setCheckable(true);
                btn->setAutoRaise(true);
                btn->setFocusPolicy(Qt::StrongFocus);
                btn->setCursor(Qt::PointingHandCursor);
                btn->setMinimumHeight(Metrics::s(26));
                btn->setProperty("qaflSettingsSegment", true);
                Type::apply(btn, Type::captionStrong);
                m_group->addButton(btn);
                m_layout->addWidget(btn);
                m_buttons.append(btn);
                connect(btn, &QToolButton::toggled, this, [this] { update(); });
                return btn;
            }

            void setCurrentValue(const QVariant& value)
            {
                const QSignalBlocker blocker(m_group);
                for (auto* btn : m_buttons) {
                    const QSignalBlocker b(btn);
                    btn->setChecked(btn->property("qaflSegmentValue") == value);
                }
                update();
            }

            QButtonGroup* buttonGroup() const
            {
                return m_group;
            }

            const QVector<QToolButton*>& buttons() const
            {
                return m_buttons;
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                const auto t = current();
                QPainter p(this);
                p.setRenderHint(QPainter::Antialiasing);
                const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
                p.setBrush(QColor(t.bgControl));
                p.setPen(QPen(QColor(t.borderSubtle), 1.0));
                p.drawRoundedRect(r, Metrics::sf(7.0), Metrics::sf(7.0));

                for (auto* btn : m_buttons) {
                    if (btn->isChecked() && btn->isVisible()) {
                        const QRectF pill = QRectF(btn->geometry()).adjusted(0.5, 0.5, -0.5, -0.5);
                        p.setBrush(QColor(t.bgSurface));
                        p.setPen(QPen(QColor(t.borderStrong), 1.0));
                        p.drawRoundedRect(pill, Metrics::sf(5.0), Metrics::sf(5.0));
                        break;
                    }
                }
            }

        private:
            QButtonGroup* const m_group;
            QHBoxLayout* const m_layout;
            QVector<QToolButton*> m_buttons;
        };

        class AccentSwatchButton final : public QAbstractButton
        {
        public:
            AccentSwatchButton(const char* objectName,
                               Settings::Accent accent,
                               const QString& label,
                               const QString& description,
                               QWidget* parent)
                : QAbstractButton(parent)
                , m_accent(accent)
            {
                setObjectName(QLatin1String(objectName));
                setText(label);
                setToolTip(label);
                setAccessibleName(label);
                setAccessibleDescription(description);
                setCheckable(true);
                setFocusPolicy(Qt::StrongFocus);
                setCursor(Qt::PointingHandCursor);
                setFixedSize(Metrics::s(32), Metrics::s(32));
                installThemeRefresh(this, [this] { update(); });
            }

            Settings::Accent accent() const
            {
                return m_accent;
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                const auto colors = current();
                const auto preset = accentTokens(m_accent, isDark());
                const bool active = isChecked();
                const bool hover = isEnabled() && underMouse();

                QPainter p(this);
                p.setRenderHint(QPainter::Antialiasing);

                const QRectF outer =
                    QRectF(rect()).adjusted(Metrics::sf(2.0), Metrics::sf(2.0), Metrics::sf(-2.0), Metrics::sf(-2.0));
                if (active || hasFocus()) {
                    p.setPen(QPen(QColor(hasFocus() ? colors.accent : colors.textPrimary), focusRingWidth(2.0)));
                    p.setBrush(Qt::NoBrush);
                    p.drawEllipse(outer);
                }

                const QRectF dot =
                    outer.adjusted(Metrics::sf(3.0), Metrics::sf(3.0), Metrics::sf(-3.0), Metrics::sf(-3.0));
                QColor fill(hover ? preset.accentHover : preset.accent);
                if (!isEnabled()) {
                    fill.setAlpha(110);
                }
                p.setPen(QPen(QColor(colors.borderSubtle), 1.0));
                p.setBrush(fill);
                p.drawEllipse(dot);

                if (active) {
                    QPainterPath check;
                    check.moveTo(dot.left() + dot.width() * 0.27, dot.top() + dot.height() * 0.52);
                    check.lineTo(dot.left() + dot.width() * 0.44, dot.top() + dot.height() * 0.69);
                    check.lineTo(dot.left() + dot.width() * 0.74, dot.top() + dot.height() * 0.34);
                    p.setPen(QPen(QColor(preset.accentOn), 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                    p.setBrush(Qt::NoBrush);
                    p.drawPath(check);
                }
            }

        private:
            Settings::Accent m_accent;
        };

        // Live 85%..150% interface zoom control (synced across Appearance & Accessibility).
        class ZoomControl final : public QWidget
        {
        public:
            ZoomControl(const QString& prefix, QWidget* parent)
                : QWidget(parent)
            {
                setObjectName(prefix + QStringLiteral("Control"));
                // Keep numeric zoom stepper visually consistent (- left, + right) even in RTL.
                setLayoutDirection(Qt::LeftToRight);
                auto* row = new QHBoxLayout(this);
                row->setContentsMargins(0, 0, 0, 0);
                row->setSpacing(Metrics::s(6));

                m_minus = new QToolButton(this);
                m_minus->setObjectName(prefix + QStringLiteral("OutButton"));
                m_minus->setText(QStringLiteral("\u2212"));
                m_minus->setAccessibleName(Text::tr("Zoom out"));
                m_minus->setAccessibleDescription(Text::tr("Decrease interface text and element size by 5%."));
                m_minus->setFixedSize(Metrics::buttonHeightSmall(), Metrics::buttonHeightSmall());
                m_minus->setFocusPolicy(Qt::StrongFocus);
                m_minus->setCursor(Qt::PointingHandCursor);
                Type::apply(m_minus, Type::bodyStrong);

                m_slider = new QSlider(Qt::Horizontal, this);
                m_slider->setObjectName(prefix + QStringLiteral("Slider"));
                m_slider->setRange(Settings::MinUiZoomPercent, Settings::MaxUiZoomPercent);
                m_slider->setSingleStep(5);
                m_slider->setPageStep(10);
                m_slider->setTickPosition(QSlider::NoTicks);
                m_slider->setMinimumWidth(Metrics::s(132));
                m_slider->setMaximumWidth(Metrics::s(168));
                m_slider->setProperty("qaflGeneratorSlider", true);
                m_slider->setProperty("qaflSliderRtl", false);
                m_slider->setAccessibleName(Text::tr("Interface zoom"));
                m_slider->setAccessibleDescription(Text::tr("Scale text and controls across Qafl between 85% and 150%."));

                m_plus = new QToolButton(this);
                m_plus->setObjectName(prefix + QStringLiteral("InButton"));
                m_plus->setText(QStringLiteral("+"));
                m_plus->setAccessibleName(Text::tr("Zoom in"));
                m_plus->setAccessibleDescription(Text::tr("Increase interface text and element size by 5%."));
                m_plus->setFixedSize(Metrics::buttonHeightSmall(), Metrics::buttonHeightSmall());
                m_plus->setFocusPolicy(Qt::StrongFocus);
                m_plus->setCursor(Qt::PointingHandCursor);
                Type::apply(m_plus, Type::bodyStrong);

                m_value = new QLabel(this);
                m_value->setObjectName(prefix + QStringLiteral("ValueLabel"));
                m_value->setAlignment(Qt::AlignCenter);
                m_value->setMinimumWidth(Metrics::s(44));
                Type::apply(m_value, Type::captionStrong);

                m_reset = new QPushButton(Text::tr("Reset"), this);
                m_reset->setObjectName(prefix + QStringLiteral("ResetButton"));
                m_reset->setAccessibleName(Text::tr("Reset zoom"));
                m_reset->setAccessibleDescription(Text::tr("Reset interface zoom to 100%."));
                m_reset->setProperty("qaflDialogAction", QStringLiteral("ghost"));
                m_reset->setFocusPolicy(Qt::StrongFocus);
                Type::apply(m_reset, Type::captionStrong);

                row->addWidget(m_minus);
                row->addWidget(m_slider);
                row->addWidget(m_plus);
                row->addWidget(m_value);
                row->addWidget(m_reset);

                connect(m_slider, &QSlider::valueChanged, this, [](int value) {
                    const int snapped = ((value + 2) / 5) * 5;
                    Settings::setUiZoomPercent(snapped);
                });
                connect(m_minus, &QToolButton::clicked, this, [] {
                    Settings::setUiZoomPercent(Settings::uiZoomPercent() - 5);
                });
                connect(m_plus, &QToolButton::clicked, this, [] {
                    Settings::setUiZoomPercent(Settings::uiZoomPercent() + 5);
                });
                connect(m_reset, &QPushButton::clicked, this, [] {
                    Settings::setUiZoomPercent(Settings::DefaultUiZoomPercent);
                });
                connect(&Settings::changes(), &Settings::Changes::uiZoomChanged, this, &ZoomControl::syncFromSettings);
                syncFromSettings();
            }

            void appendToTabOrder(QVector<QWidget*>& order) const
            {
                order.append(m_minus);
                order.append(m_slider);
                order.append(m_plus);
                order.append(m_reset);
            }

            void syncFromSettings()
            {
                const int pct = Settings::uiZoomPercent();
                const QSignalBlocker blocker(m_slider);
                m_slider->setValue(pct);
                m_value->setText(QStringLiteral("%1%").arg(Qafl::formatNumber(pct)));
                m_minus->setEnabled(pct > Settings::MinUiZoomPercent);
                m_plus->setEnabled(pct < Settings::MaxUiZoomPercent);
                m_reset->setEnabled(pct != Settings::DefaultUiZoomPercent);
            }

        private:
            QToolButton* m_minus = nullptr;
            QSlider* m_slider = nullptr;
            QToolButton* m_plus = nullptr;
            QLabel* m_value = nullptr;
            QPushButton* m_reset = nullptr;
        };
} // namespace Qafl::SettingsPages::detail

#endif // QAFL_SETTINGSWIDGETS_P_H
