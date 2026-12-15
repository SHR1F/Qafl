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

#ifndef QAFL_LAYOUT_P_H
#define QAFL_LAYOUT_P_H

#include "gui/qafl/shell/QaflLayout.h"

#include "config-keepassx.h"
#include "gui/styles/qafl/QaflCards.h"
#include "gui/qafl/shell/QaflCockpit.h"
#include "gui/qafl/entry/QaflEdit.h"
#ifdef KPXC_FEATURE_BROWSER
#include "gui/qafl/entry/QaflEnrollTotp.h"
#endif
#include "gui/qafl/home/QaflHome.h"
#include "gui/styles/qafl/QaflIcons.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflMotion.h"
#include "gui/qafl/home/QaflNewItem.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/entry/QaflQrScanner.h"
#include "gui/qafl/safety/QaflSafetySummary.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/qafl/shell/QaflShell.h"
#include "gui/qafl/entry/QaflSiteLogos.h"
#include "gui/styles/qafl/QaflType.h"
#include "gui/qafl/entry/QaflTypeCards.h"
#include "gui/qafl/safety/QaflWatchtower.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/EntryAttributes.h"
#include "core/EntrySearcher.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "core/Totp.h"
#include "gui/Clipboard.h"
#include "gui/DatabaseWidget.h"
#include "gui/EntryPreviewWidget.h"
#include "gui/Icons.h"
#include "gui/entry/EntryView.h"
#include "gui/group/GroupModel.h"
#include "gui/group/GroupView.h"
#include "gui/tag/TagModel.h"
#include "gui/tag/TagView.h"
#include "ui_EntryPreviewWidget.h"

#include <QAbstractItemModel>
#include <QAbstractItemView>
#include <QAction>
#include <QApplication>
#include <QCryptographicHash>
#include <QCheckBox>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QEasingCurve>
#include <QElapsedTimer>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QHash>
#include <QHeaderView>
#include <QIconEngine>
#include <QKeyEvent>
#include <QLayout>
#include <QLineEdit>
#include <QListView>
#include <QLocale>
#include <QMenu>
#include <QMouseEvent>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSettings>
#include <QRegularExpressionValidator>
#include <QScreen>
#include <QScopedValueRollback>
#include <QSet>
#include <QTimer>
#include <QScrollArea>
#include <QScrollBar>
#include <QStyleOption>
#include <QStyledItemDelegate>
#include <QStackedWidget>
#include <QTabBar>
#include <QTabWidget>
#include <QTextBlockFormat>
#include <QTextCursor>
#include <QTextEdit>
#include <QSplitter>
#include <QToolButton>
#include <QTreeView>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <array>
#include <functional>
#include <iterator>
#include <memory>
#include <vector>
#include <utility>

namespace Qafl::Layout
{
    namespace detail
    {
        constexpr int SidebarWidth = 240;
        constexpr int PreviewHeight = 240;
        constexpr int HandleWidth = 5;
        constexpr auto PreviewHeightProperty = "qaflPreviewHeight";
        constexpr auto PreviewCardProperty = "qaflPreviewCard";
        constexpr auto CardTagsProperty = "qaflCardTags";
        constexpr auto CopyHasValueProperty = "qaflCopyHasValue";
        constexpr auto TagsHeaderName = "qaflTagsHeader";
        const auto FavoriteTag = QStringLiteral("Favorite");
        const auto FavoritesQuery = QStringLiteral("tag:\"Favorite\"");
        constexpr QLatin1String TypeQueryPrefix{"qafl-type:"};

        template <typename Matches>
        void collectMatchingEntries(const Group* group,
                                    const Group* recycleBin,
                                    const Matches& matches,
                                    QList<Entry*>& out)
        {
            if (!group || group == recycleBin) {
                return;
            }
            for (Entry* entry : group->entries()) {
                if (matches(entry)) {
                    out.append(entry);
                }
            }
            for (const Group* child : group->children()) {
                collectMatchingEntries(child, recycleBin, matches, out);
            }
        }

        inline void collectSearchableEntries(const Group* group, const Group* recycleBin, bool inherited, QList<Entry*>& out)
        {
            if (group == recycleBin) {
                return;
            }
            const auto setting = group->searchingEnabled();
            const bool enabled = setting == Group::Inherit ? inherited : setting == Group::Enable;
            if (enabled) {
                out.append(group->entries());
            }
            for (const auto* child : group->children()) {
                collectSearchableEntries(child, recycleBin, enabled, out);
            }
        }

        inline bool hasRtl(QStringView text)
        {
            for (const QChar ch : text) {
                const auto dir = ch.direction();
                if (dir == QChar::DirR || dir == QChar::DirAL) {
                    return true;
                }
            }
            return false;
        }

        class ItemMoreIconEngine final : public QIconEngine
        {
        public:
            void paint(QPainter* painter, const QRect& rect, QIcon::Mode mode, QIcon::State) override
            {
                const auto colors = current();
                const QColor color(mode == QIcon::Disabled ? colors.iconDisabled : colors.textSecondary);
                painter->save();
                painter->setRenderHint(QPainter::Antialiasing);
                painter->setPen(Qt::NoPen);
                painter->setBrush(color);
                const qreal cy = rect.center().y() + 0.5;
                const qreal cx = rect.center().x() + 0.5;
                const qreal r = qMax<qreal>(1.25, rect.width() * 0.085);
                const qreal step = rect.width() * 0.28;
                for (const qreal dx : {-step, 0.0, step}) {
                    painter->drawEllipse(QPointF(cx + dx, cy), r, r);
                }
                painter->restore();
            }

            QPixmap pixmap(const QSize& size, QIcon::Mode mode, QIcon::State state) override
            {
                QPixmap pm(size);
                pm.fill(Qt::transparent);
                QPainter painter(&pm);
                paint(&painter, QRect(QPoint(0, 0), size), mode, state);
                return pm;
            }

            QIconEngine* clone() const override
            {
                return new ItemMoreIconEngine();
            }
        };

        class FieldsCard final : public QFrame
        {
        public:
            explicit FieldsCard(QWidget* parent)
                : QFrame(parent)
            {
                setObjectName(QStringLiteral("qaflFieldsCard"));
                setFrameShape(QFrame::NoFrame);
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                const auto colors = current();
                painter.setBrush(QColor(colors.bgElevated));
                painter.setPen(QPen(QColor(colors.borderSubtle), 1.0));
                painter.drawRoundedRect(
                    QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), Metrics::sf(10.0), Metrics::sf(10.0));
            }
        };

        class HairlineDivider final : public QWidget
        {
        public:
            explicit HairlineDivider(QWidget* parent)
                : QWidget(parent)
            {
                setFixedHeight(1);
                setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                QPainter painter(this);
                // In Dark, border.subtle is almost the card colour (1.05:1), so the rows ran together.
                // border.strong gives the same quiet step the light theme has (DESIGN.md v1.1).
                const auto& tokens = current();
                painter.fillRect(rect(), QColor(Qafl::isDark() ? tokens.borderStrong : tokens.borderSubtle));
            }
        };

        class PasskeyPlate final : public QWidget
        {
        public:
            explicit PasskeyPlate(QWidget* parent)
                : QWidget(parent)
            {
                setObjectName(QStringLiteral("qaflPasskeyIcon"));
                const int side = Metrics::s(32);
                setFixedSize(side, side);
                connect(&Settings::changes(), &Settings::Changes::uiZoomChanged, this, [this] {
                    const int s = Metrics::s(32);
                    setFixedSize(s, s);
                    update();
                });
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing, true);
                const auto colors = current();
                painter.setPen(Qt::NoPen);
                painter.setBrush(QColor(colors.accentSubtle));
                painter.drawRoundedRect(
                    QRectF(rect()), Metrics::sf(Metrics::RadiusContainer), Metrics::sf(Metrics::RadiusContainer));
                const int iconSide = Metrics::s(18);
                const QRect iconRect((width() - iconSide) / 2, (height() - iconSide) / 2, iconSide, iconSide);
                icons()->icon(QStringLiteral("passkey"), true, QColor(colors.accent)).paint(&painter, iconRect);
            }
        };

        class CollapsibleCard final : public QWidget
        {
        public:
            CollapsibleCard(const char* name,
                            const QString& iconName,
                            const QString& title,
                            QWidget* parent,
                            bool initiallyExpanded = false)
                : QWidget(parent)
                , m_iconName(iconName)
                , m_expanded(initiallyExpanded)
            {
                setObjectName(QLatin1String(name));
                setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Maximum);
                auto* outer = new QVBoxLayout(this);
                outer->setContentsMargins(0, Metrics::s(Metrics::Space6), 0, 0);
                outer->setSpacing(0);

                m_frame = new FieldsCard(this);
                auto* frameLayout = new QVBoxLayout(m_frame);
                frameLayout->setContentsMargins(0, 0, 0, 0);
                frameLayout->setSpacing(0);

                m_header = new QWidget(m_frame);
                m_header->setObjectName(QStringLiteral("qaflCollapsibleHeader"));
                m_header->setCursor(Qt::PointingHandCursor);
                m_header->setMinimumHeight(Metrics::s(38));
                m_header->installEventFilter(this);
                auto* hLayout = new QHBoxLayout(m_header);
                hLayout->setContentsMargins(
                    Metrics::s(Metrics::Space4), Metrics::s(6), Metrics::s(Metrics::Space3), Metrics::s(6));
                hLayout->setSpacing(Metrics::s(Metrics::Space2));

                m_icon = new QLabel(m_header);
                m_icon->setFixedSize(Metrics::s(16), Metrics::s(16));
                m_title = new QLabel(title, m_header);
                m_title->setTextFormat(Qt::PlainText);
                m_title->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                Type::apply(m_title, Type::captionStrong);

                m_countChip = new QLabel(m_header);
                m_countChip->setTextFormat(Qt::PlainText);
                Type::apply(m_countChip, Type::caption);
                m_countChip->hide();

                m_headerActions = new QHBoxLayout;
                m_headerActions->setContentsMargins(0, 0, 0, 0);
                m_headerActions->setSpacing(Metrics::s(Metrics::Space1));

                m_chevron = new QToolButton(m_header);
                m_chevron->setAutoRaise(true);
                m_chevron->setCheckable(false);
                m_chevron->setCursor(Qt::PointingHandCursor);
                m_chevron->setFixedSize(Metrics::s(24), Metrics::s(24));
                m_chevron->setFocusPolicy(Qt::TabFocus);
                connect(m_chevron, &QToolButton::clicked, this, [this] { setExpanded(!m_expanded); });

                hLayout->addWidget(m_icon, 0, Qt::AlignVCenter);
                hLayout->addWidget(m_title, 0, Qt::AlignVCenter);
                hLayout->addWidget(m_countChip, 0, Qt::AlignVCenter);
                hLayout->addStretch(1);
                hLayout->addLayout(m_headerActions);
                hLayout->addWidget(m_chevron, 0, Qt::AlignVCenter);
                frameLayout->addWidget(m_header);

                m_divider = new HairlineDivider(m_frame);
                m_divider->setVisible(m_expanded);
                frameLayout->addWidget(m_divider);

                m_body = new QWidget(m_frame);
                m_bodyLayout = new QVBoxLayout(m_body);
                m_bodyLayout->setContentsMargins(Metrics::s(Metrics::Space4),
                                                 Metrics::s(Metrics::Space3),
                                                 Metrics::s(Metrics::Space4),
                                                 Metrics::s(14));
                m_bodyLayout->setSpacing(Metrics::s(Metrics::Space2));
                m_body->setVisible(m_expanded);
                frameLayout->addWidget(m_body);

                outer->addWidget(m_frame);
                refreshVisuals();
                installThemeRefresh(this, [this] { refreshVisuals(); });
                connect(&Settings::changes(), &Settings::Changes::uiZoomChanged, this, [this] {
                    m_header->setMinimumHeight(Metrics::s(38));
                    refreshVisuals();
                });
            }

            QVBoxLayout* bodyLayout() const
            {
                return m_bodyLayout;
            }

            QHBoxLayout* headerActions() const
            {
                return m_headerActions;
            }

            void setTitle(const QString& title)
            {
                m_title->setText(title);
                m_chevron->setAccessibleName(title);
            }

            void setCountText(const QString& text)
            {
                m_countChip->setText(text);
                m_countChip->setVisible(!text.isEmpty());
            }

            bool isExpanded() const
            {
                return m_expanded;
            }

            void setExpanded(bool expanded)
            {
                if (m_expanded == expanded) {
                    return;
                }
                m_expanded = expanded;
                m_divider->setVisible(expanded);
                m_body->setVisible(expanded);
                refreshVisuals();
            }

            void setDisclosureEnabled(bool enabled)
            {
                m_disclosureEnabled = enabled;
                m_chevron->setVisible(enabled);
                m_header->setCursor(enabled ? Qt::PointingHandCursor : Qt::ArrowCursor);
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (m_disclosureEnabled && watched == m_header && event->type() == QEvent::MouseButtonRelease) {
                    const auto* me = static_cast<QMouseEvent*>(event);
                    if (me->button() == Qt::LeftButton) {
                        setExpanded(!m_expanded);
                        return true;
                    }
                }
                return QWidget::eventFilter(watched, event);
            }

            void changeEvent(QEvent* event) override
            {
                QWidget::changeEvent(event);
                if (event->type() == QEvent::LayoutDirectionChange) {
                    refreshVisuals();
                }
            }

        private:
            void refreshVisuals()
            {
                const auto colors = current();
                const int iconSide = Metrics::iconSizeSmall();
                const bool rtl = isRightToLeft();
                const QColor secColor(colors.textSecondary);
                const QColor priColor(colors.textPrimary);
                const bool themeChanged = (m_cachedIconSide != iconSide || m_cachedPrimary != priColor
                                           || m_cachedSecondary != secColor);
                if (themeChanged) {
                    m_cachedIconSide = iconSide;
                    m_cachedPrimary = priColor;
                    m_cachedSecondary = secColor;
                    m_icon->setFixedSize(iconSide, iconSide);
                    m_icon->setPixmap(
                        icons()->icon(m_iconName, true, secColor)
                            .pixmap(QSize(iconSide, iconSide), devicePixelRatioF()));
                    auto titlePal = m_title->palette();
                    titlePal.setColor(QPalette::All, QPalette::WindowText, priColor);
                    m_title->setPalette(titlePal);
                    auto countPal = m_countChip->palette();
                    countPal.setColor(QPalette::All, QPalette::WindowText, secColor);
                    m_countChip->setPalette(countPal);
                }
                if (themeChanged || m_cachedExpanded != m_expanded || m_cachedRtl != rtl) {
                    m_cachedExpanded = m_expanded;
                    m_cachedRtl = rtl;
                    const QString chevName = m_expanded ? QStringLiteral("chevron-down")
                                                        : (rtl ? QStringLiteral("chevron-left")
                                                               : QStringLiteral("chevron-right"));
                    m_chevron->setIcon(icons()->icon(chevName, true, secColor));
                    m_chevron->setIconSize(Metrics::size(14, 14));
                }
            }

            QString m_iconName;
            bool m_expanded = false;
            bool m_disclosureEnabled = true;
            int m_cachedIconSide = -1;
            int m_cachedExpanded = -1;
            int m_cachedRtl = -1;
            QColor m_cachedPrimary;
            QColor m_cachedSecondary;
            FieldsCard* m_frame = nullptr;
            QWidget* m_header = nullptr;
            QLabel* m_icon = nullptr;
            QLabel* m_title = nullptr;
            QLabel* m_countChip = nullptr;
            QHBoxLayout* m_headerActions = nullptr;
            QToolButton* m_chevron = nullptr;
            HairlineDivider* m_divider = nullptr;
            QWidget* m_body = nullptr;
            QVBoxLayout* m_bodyLayout = nullptr;
        };

        class HoverCopyRow final : public QWidget
        {
        public:
            explicit HoverCopyRow(QWidget* parent)
                : QWidget(parent)
            {
                setAttribute(Qt::WA_Hover, true);
                setMouseTracking(true);
                setFocusPolicy(Qt::StrongFocus);
                m_timer.setInterval(std::chrono::milliseconds(16));
                connect(&m_timer, &QTimer::timeout, this, &HoverCopyRow::step);
                connect(qApp, &QApplication::focusChanged, this, [this](QWidget*, QWidget*) { syncCopyVisibility(); });
                // Hover comes from this row's own HoverEnter/HoverLeave. Keys are watched on the row
                // and its children only, never through an application-wide filter that every mouse
                // move in the app would pass through.
            }

            void setCopyButton(QToolButton* button)
            {
                m_copyButton = button;
                if (button) {
                    button->setProperty("qaflHoverReveal", true);
                    button->setProperty("qaflValueVisible", true);
                    button->setFocusPolicy(Qt::NoFocus);
                    button->setVisible(false);
                }
            }

            QToolButton* copyButton() const
            {
                return m_copyButton;
            }

            void setCopyOnClick(bool enabled)
            {
                m_copyOnClick = enabled;
            }

            void syncCopyVisibility()
            {
                if (!m_copyButton) {
                    return;
                }
                const bool reveal = m_hovered || hasFocus()
                                    || (QApplication::focusWidget() && isAncestorOf(QApplication::focusWidget()));
                const bool want = reveal && m_copyButton->property(CopyHasValueProperty).toBool()
                                  && m_copyButton->property("qaflValueVisible").toBool();
                if (m_copyButton->isVisible() != want) {
                    m_copyButton->setVisible(want);
                }
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (event->type() == QEvent::KeyPress) {
                    auto* key = static_cast<QKeyEvent*>(event);
                    const bool enter = key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter;
                    const bool copyShortcut = key->key() == Qt::Key_C && key->modifiers() == Qt::ControlModifier;
                    auto* focus = QApplication::focusWidget();
                    if ((enter || copyShortcut) && !key->isAutoRepeat() && focus
                        && (focus == this || isAncestorOf(focus)) && !qobject_cast<QAbstractButton*>(watched)
                        && m_copyButton && m_copyButton->property(CopyHasValueProperty).toBool()) {
                        m_copyButton->click();
                        event->accept();
                        return true;
                    }
                }
                return QWidget::eventFilter(watched, event);
            }

            bool event(QEvent* e) override
            {
                if (e->type() == QEvent::ChildAdded) {
                    if (auto* child = qobject_cast<QWidget*>(static_cast<QChildEvent*>(e)->child())) {
                        child->installEventFilter(this);
                    }
                } else if (e->type() == QEvent::ChildRemoved) {
                    if (auto* child = static_cast<QChildEvent*>(e)->child()) {
                        child->removeEventFilter(this);
                    }
                } else if (e->type() == QEvent::KeyPress && eventFilter(this, e)) {
                    return true;
                }
                if (e->type() == QEvent::HoverEnter) {
                    m_hovered = true;
                    animateTo(1.0);
                    syncCopyVisibility();
                } else if (e->type() == QEvent::HoverLeave) {
                    m_hovered = false;
                    animateTo(0.0);
                    syncCopyVisibility();
                }
                return QWidget::event(e);
            }

            void focusInEvent(QFocusEvent* event) override
            {
                QWidget::focusInEvent(event);
                syncCopyVisibility();
                update();
            }

            void focusOutEvent(QFocusEvent* event) override
            {
                QWidget::focusOutEvent(event);
                syncCopyVisibility();
                update();
            }

            void keyPressEvent(QKeyEvent* event) override
            {
                const bool enter = event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter;
                const bool copyShortcut =
                    event->key() == Qt::Key_C && event->modifiers() == Qt::ControlModifier;
                if ((enter || copyShortcut) && !event->isAutoRepeat() && m_copyButton
                    && m_copyButton->property(CopyHasValueProperty).toBool()) {
                    m_copyButton->click();
                    event->accept();
                    return;
                }
                QWidget::keyPressEvent(event);
            }

            void mousePressEvent(QMouseEvent* event) override
            {
                if (event->button() == Qt::LeftButton) {
                    m_pressPos = event->pos();
                    m_pressed = true;
                }
                QWidget::mousePressEvent(event);
            }

            void mouseReleaseEvent(QMouseEvent* event) override
            {
                if (m_pressed && event->button() == Qt::LeftButton) {
                    m_pressed = false;
                    // Single click without text-selection drag copies the row's value (1Password behavior).
                    if ((event->pos() - m_pressPos).manhattanLength() <= 4 && m_copyOnClick && m_copyButton
                        && m_copyButton->isVisible() && m_copyButton->isEnabled()) {
                        QWidget* child = childAt(event->pos());
                        if (!qobject_cast<QAbstractButton*>(child)) {
                            m_copyButton->click();
                            event->accept();
                            return;
                        }
                    }
                }
                QWidget::mouseReleaseEvent(event);
            }

            void paintEvent(QPaintEvent* event) override
            {
                if ((m_hoverT > 0.005 || hasFocus()) && isActive()) {
                    QPainter painter(this);
                    painter.setRenderHint(QPainter::Antialiasing, true);
                    const auto colors = current();
                    const bool dark = isDark();
                    const bool highContrast = isHighContrast();
                    const QRectF washRect = QRectF(rect()).adjusted(
                        Metrics::sf(2.0), Metrics::sf(2.0), Metrics::sf(-2.0), Metrics::sf(-2.0));
                    QColor lift(colors.textPrimary);
                    lift.setAlpha(qRound((dark ? 10.0 : 7.0) * m_hoverT));
                    QColor tint(colors.accent);
                    tint.setAlpha(qRound((dark ? 22.0 : 18.0) * m_hoverT));
                    painter.setPen(Qt::NoPen);
                    painter.setBrush(lift);
                    painter.drawRoundedRect(
                        washRect, Metrics::sf(Metrics::RadiusControl), Metrics::sf(Metrics::RadiusControl));
                    painter.setBrush(tint);
                    painter.drawRoundedRect(
                        washRect, Metrics::sf(Metrics::RadiusControl), Metrics::sf(Metrics::RadiusControl));
                    QColor stroke(highContrast ? colors.borderStrong : colors.accent);
                    const qreal emphasis = hasFocus() ? 1.0 : m_hoverT;
                    stroke.setAlpha(qRound((highContrast ? 180.0 : (dark ? 45.0 : 40.0)) * emphasis));
                    painter.setPen(QPen(stroke, 1.0));
                    painter.setBrush(Qt::NoBrush);
                    painter.drawRoundedRect(washRect.adjusted(0.5, 0.5, -0.5, -0.5),
                                            Metrics::sf(Metrics::RadiusControl),
                                            Metrics::sf(Metrics::RadiusControl));
                }
                QWidget::paintEvent(event);
            }

        private:
            static constexpr qreal DurationMs = 110.0;

            void animateTo(qreal target)
            {
                m_target = target;
                if (!Motion::enabled()) {
                    m_timer.stop();
                    m_hoverT = target;
                    syncCopyEmphasis();
                    update();
                    return;
                }
                m_startT = m_hoverT;
                m_clock.restart();
                if (!m_timer.isActive()) {
                    m_timer.start();
                }
            }

            void step()
            {
                const qreal raw = std::clamp(static_cast<qreal>(m_clock.elapsed()) / DurationMs, 0.0, 1.0);
                const qreal eased = QEasingCurve(QEasingCurve::OutCubic).valueForProgress(raw);
                m_hoverT = m_startT + (m_target - m_startT) * eased;
                syncCopyEmphasis();
                update();
                if (raw >= 1.0) {
                    m_timer.stop();
                }
            }

            void syncCopyEmphasis()
            {
                if (m_copyButton) {
                    const bool emph = m_hoverT > 0.15;
                    if (m_copyButton->property("qaflRowHover").toBool() != emph) {
                        m_copyButton->setProperty("qaflRowHover", emph);
                        m_copyButton->update();
                    }
                }
            }

            QPointer<QToolButton> m_copyButton;
            QPoint m_pressPos;
            QTimer m_timer;
            QElapsedTimer m_clock;
            qreal m_hoverT = 0.0;
            qreal m_startT = 0.0;
            qreal m_target = 0.0;
            bool m_pressed = false;
            bool m_hovered = false;
            bool m_copyOnClick = true;
        };

        inline HoverCopyRow* hoverCopyRowFor(QWidget* widget)
        {
            for (auto* parent = widget ? widget->parentWidget() : nullptr; parent; parent = parent->parentWidget()) {
                if (auto* row = dynamic_cast<HoverCopyRow*>(parent)) {
                    return row;
                }
            }
            return nullptr;
        }

        class CopyActionButton final : public QToolButton
        {
        public:
            explicit CopyActionButton(QWidget* parent)
                : QToolButton(parent)
            {
                setAutoRaise(true);
                setCursor(Qt::PointingHandCursor);
                setFocusPolicy(Qt::TabFocus);
                Type::apply(this, Type::metaText);
            }

            void setQuietStyle(bool quiet)
            {
                if (m_quiet != quiet) {
                    m_quiet = quiet;
                    update();
                }
            }

        protected:
            void paintEvent(QPaintEvent* event) override
            {
                if (isActive() && property("qaflCopied").toBool()) {
                    QPainter painter(this);
                    painter.setRenderHint(QPainter::Antialiasing, true);
                    const auto colors = current();
                    const bool copied = property("qaflCopied").toBool();
                    const bool rowHover = property("qaflRowHover").toBool();
                    const QColor bg = copied ? QColor(colors.bannerSuccess)
                                             : ((underMouse() || rowHover) ? QColor(colors.bgControlHover)
                                                                           : QColor(colors.bgSurface));
                    const QColor border = copied ? QColor(colors.accent)
                                                 : (rowHover ? QColor(colors.accent) : QColor(colors.borderStrong));
                    painter.setBrush(bg);
                    painter.setPen(QPen(border, 1.0));
                    painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5),
                                            Metrics::sf(Metrics::RadiusControl),
                                            Metrics::sf(Metrics::RadiusControl));
                }
                QToolButton::paintEvent(event);
            }

        private:
            bool m_quiet = false;
        };

        class PasskeyBadge final : public QLabel
        {
        public:
            explicit PasskeyBadge(QWidget* parent)
                : QLabel(parent)
            {
                setObjectName(QStringLiteral("qaflPasskeyBadge"));
                setTextFormat(Qt::PlainText);
                setAlignment(Qt::AlignCenter);
                setFixedHeight(Metrics::s(22));
                setContentsMargins(Metrics::margins(8, 0));
                Type::apply(this, Type::captionStrong);
            }

        protected:
            void paintEvent(QPaintEvent* event) override
            {
                {
                    QPainter painter(this);
                    painter.setRenderHint(QPainter::Antialiasing);
                    const auto colors = current();
                    painter.setPen(Qt::NoPen);
                    painter.setBrush(QColor(colors.bannerSuccess));
                    painter.drawRoundedRect(QRectF(rect()), Metrics::sf(11.0), Metrics::sf(11.0));
                }
                QLabel::paintEvent(event);
            }
        };


        class DisclosureButton final : public QToolButton
        {
        public:
            explicit DisclosureButton(QWidget* parent)
                : QToolButton(parent)
            {
                setCheckable(true);
                setChecked(false);
                setAutoRaise(true);
                setFocusPolicy(Qt::TabFocus);
                setMinimumHeight(Metrics::s(28));
                setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
                Type::apply(this, Type::metaText);
            }

            QSize sizeHint() const override
            {
                constexpr int LeadingPad = 6;
                constexpr int ChevronBox = 14;
                constexpr int Gap = 6;
                constexpr int TrailingPad = 8;
                // horizontalAdvance() rounds, while eliding compares fractional widths: add a few pixels
                // of slack so a label that fits is never cut ("Last edited 2026-12-11 12:…").
                const int width = Metrics::s(LeadingPad) + Metrics::s(ChevronBox) + Metrics::s(Gap)
                                  + fontMetrics().horizontalAdvance(text()) + Metrics::s(TrailingPad) + 3;
                return {width, qMax(minimumHeight(), fontMetrics().height() + Metrics::s(8))};
            }

            QSize minimumSizeHint() const override
            {
                return sizeHint();
            }

        protected:
            void keyPressEvent(QKeyEvent* event) override
            {
                if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && !event->isAutoRepeat()) {
                    click();
                    event->accept();
                    return;
                }
                QToolButton::keyPressEvent(event);
            }

            void paintEvent(QPaintEvent*) override
            {
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                const auto colors = current();
                const qreal inset = isHighContrast() && hasFocus() ? focusRingWidth() / 2.0 : 0.0;
                const auto pill = QRectF(rect()).adjusted(inset, 1 + inset, -inset, -1 - inset);
                painter.setPen(Qt::NoPen);
                painter.setBrush(isEnabled() && underMouse() ? QColor(colors.bgControlHover) : Qt::transparent);
                if (hasFocus()) {
                    painter.setPen(QPen(QColor(colors.accent), focusRingWidth(1.5)));
                }
                painter.drawRoundedRect(pill, Metrics::sf(Metrics::RadiusControl), Metrics::sf(Metrics::RadiusControl));

                QStyleOption branch;
                branch.initFrom(this);
                branch.state |= QStyle::State_Children;
                branch.state.setFlag(QStyle::State_Open, isChecked());
                branch.rect =
                    QStyle::visualRect(layoutDirection(), rect(), QRect(Metrics::s(6), 0, Metrics::s(14), height()));
                Painter::drawPrimitive(QStyle::PE_IndicatorBranch, &branch, &painter, this);

                painter.setPen(QColor(isEnabled() ? colors.textSecondary : colors.textDisabled));
                const QRect labelRect = rect().adjusted(Metrics::s(26), 0, Metrics::s(-8), 0);
                const QString label = painter.fontMetrics().elidedText(text(), Qt::ElideRight, labelRect.width());
                painter.drawText(QStyle::visualRect(layoutDirection(), rect(), labelRect),
                                 QStyle::visualAlignment(layoutDirection(), Qt::AlignLeading | Qt::AlignVCenter),
                                 label);
            }
        };

        inline DatabaseWidget* databaseWidget(QWidget* widget)
        {
            for (auto parent = widget->parentWidget(); parent; parent = parent->parentWidget()) {
                if (auto database = qobject_cast<DatabaseWidget*>(parent)) {
                    return database;
                }
            }
            return nullptr;
        }

        inline bool canEditEntries(const DatabaseWidget* widget)
        {
            if (!widget || widget->isLocked()) {
                return false;
            }
            const auto path = widget->database()->filePath();
            if (path.isEmpty()) {
                return true;
            }
            // Cache filesystem writability check per DatabaseWidget (5s TTL) instead of stat-ing on every selection.
            auto* mutableWidget = const_cast<DatabaseWidget*>(widget);
            const QString cachedPath = mutableWidget->property("qaflWritablePath").toString();
            const qint64 cachedTs = mutableWidget->property("qaflWritableTs").toLongLong();
            const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
            if (cachedPath == path && (nowMs - cachedTs) < 5000 && mutableWidget->property("qaflWritableVal").isValid()) {
                return mutableWidget->property("qaflWritableVal").toBool();
            }
            const QFileInfo file(path);
            const bool writable = !file.exists() || file.isWritable();
            mutableWidget->setProperty("qaflWritablePath", path);
            mutableWidget->setProperty("qaflWritableTs", nowMs);
            mutableWidget->setProperty("qaflWritableVal", writable);
            return writable;
        }

        inline bool canEditEntry(EntryPreviewWidget* preview, const Entry* entry)
        {
            const auto widget = databaseWidget(preview);
            return entry && canEditEntries(widget) && entry->database() == widget->database().data()
                   && !entry->isRecycled();
        }

        inline void setFavorite(Entry* entry, bool favorite)
        {
            if (isFavorite(entry) == favorite) {
                return;
            }
            auto tags = entry->tagList();
            if (favorite) {
                tags.append(FavoriteTag);
            } else {
                tags.removeIf([](const QString& tag) { return isFavoriteTag(tag); });
            }
            entry->beginUpdate();
            entry->setTags(tags.join(QLatin1Char(';')));
            entry->endUpdate();
        }

        inline void refreshFavoriteButton(EntryPreviewWidget* preview, QToolButton* button, const Entry* entry, bool restyle = false)
        {
            const bool favorite = isFavorite(entry);
            button->setEnabled(canEditEntry(preview, entry));
            if (!restyle && button->isChecked() == favorite && !button->icon().isNull()) {
                return;
            }
            button->setChecked(favorite);
            button->setIcon(IconTheme::favoriteStar(favorite));
            const auto label = favorite ? EntryPreviewWidget::tr("Remove from Favorites")
                                        : EntryPreviewWidget::tr("Add to Favorites");
            button->setToolTip(label);
            button->setAccessibleName(label);
        }

        class WidgetObserver : public QObject
        {
        public:
            WidgetObserver(QWidget* widget, std::function<void(QEvent::Type)> update)
                : QObject(widget)
                , m_update(std::move(update))
            {
                widget->installEventFilter(this);
            }

        protected:
            bool eventFilter(QObject*, QEvent* event) override
            {
                if (isActive()) {
                    m_update(event->type());
                }
                return false;
            }

        private:
            std::function<void(QEvent::Type)> m_update;
        };

        inline void followVisibility(QWidget* widget, std::function<void(bool)> update)
        {
            update(widget->isVisible());
            new WidgetObserver(widget, [widget, update = std::move(update)](QEvent::Type event) {
                if (event == QEvent::Show || event == QEvent::Hide) {
                    update(widget->isVisible());
                }
            });
        }

        inline void rememberPreviewHeight(QSplitter* splitter)
        {
            const int height = splitter->sizes().value(1);
            if (height > 0) {
                splitter->setProperty(PreviewHeightProperty, height);
            }
        }

        inline QList<int> sizesForPreview(const QSplitter* splitter, Qt::Orientation orientation)
        {
            const auto rect = splitter->contentsRect();
            const bool horizontal = orientation == Qt::Horizontal;
            const int rememberedHeight = splitter->property(PreviewHeightProperty).toInt();
            const int available = (horizontal ? rect.width() : rect.height()) - splitter->handleWidth();
            // Spec 2.1: the list column defaults to 320-400 px and the item pane takes the rest
            // (its content is centred and capped, polish guide D). Keep manually dragged widths.
            const int defaultListWidth = qBound(Metrics::s(320), qRound(available * 0.34), Metrics::s(400));
            const int defaultWidth = qMax(Settings::MinimumCardWidth, available - defaultListWidth);
            constexpr int MinimumReadableListWidth = 240;
            const int maxCardWidth = qMax(Settings::MinimumCardWidth, available - MinimumReadableListWidth);
            const int extent = horizontal ? qMin(Settings::cardWidth(defaultWidth), maxCardWidth)
                                          : (rememberedHeight > 0 ? rememberedHeight : PreviewHeight);
            return {qMax(1, available - extent), extent};
        }

        inline void restorePreviewOnShow(QSplitter* splitter)
        {
            auto preview = splitter->widget(1);
            QObject::connect(splitter, &QSplitter::splitterMoved, preview, [splitter] {
                if (!isActive()) {
                    return;
                }
                if (splitter->orientation() == Qt::Horizontal) {
                    const int width = splitter->sizes().value(1);
                    if (width > 0) {
                        Settings::setCardWidth(width);
                    }
                } else {
                    rememberPreviewHeight(splitter);
                }
            });
            new WidgetObserver(preview, [preview, splitter](QEvent::Type event) {
                if (event == QEvent::Hide && splitter->orientation() == Qt::Vertical) {
                    rememberPreviewHeight(splitter);
                } else if (event == QEvent::Show) {
                    // Let the splitter process the child's visibility before restoring its size.
                    QMetaObject::invokeMethod(preview, [preview, splitter] {
                        if (isActive() && preview->isVisible()) {
                            splitter->refresh();
                            splitter->setSizes(sizesForPreview(splitter, splitter->orientation()));
                        }
                    }, Qt::QueuedConnection);
                }
            });
            new WidgetObserver(splitter, [preview, splitter](QEvent::Type event) {
                if (event == QEvent::Resize && preview->isVisible() && splitter->orientation() == Qt::Horizontal) {
                    splitter->setSizes(sizesForPreview(splitter, Qt::Horizontal));
                }
            });
        }

        inline void setColor(QWidget* widget, QRgb Tokens::*color, std::initializer_list<QPalette::ColorRole> roles)
        {
            auto apply = [widget, color, roles = QList<QPalette::ColorRole>(roles)] {
                auto* scroll = qobject_cast<QAbstractScrollArea*>(widget);
                if (!isActive()) {
                    widget->setPalette(QPalette());
                    if (scroll && scroll->viewport()) {
                        scroll->viewport()->setPalette(QPalette());
                    }
                    return;
                }
                auto palette = widget->palette();
                const QColor value(current().*color);
                for (auto role : roles) {
                    palette.setColor(QPalette::All, role, value);
                }
                widget->setPalette(palette);
                if (scroll && scroll->viewport()) {
                    auto vp = scroll->viewport()->palette();
                    for (auto role : roles) {
                        vp.setColor(QPalette::All, role, value);
                    }
                    scroll->viewport()->setPalette(vp);
                }
            };
            apply();
            installThemeRefresh(widget, std::move(apply));
        }

        class MetaTagChip final : public QLabel
        {
        public:
            explicit MetaTagChip(QWidget* parent)
                : QLabel(parent)
            {
                setObjectName(QStringLiteral("qaflMetaTagChip"));
                setTextFormat(Qt::PlainText);
                setAlignment(Qt::AlignCenter);
                setFixedHeight(Metrics::s(20));
                setContentsMargins(Metrics::margins(8, 0));
                Type::apply(this, Type::caption);
                setColor(this, &Tokens::textSecondary, {QPalette::WindowText});
            }

        protected:
            void paintEvent(QPaintEvent* event) override
            {
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                const auto colors = current();
                painter.setPen(QPen(QColor(colors.borderSubtle), 1.0));
                painter.setBrush(QColor(colors.bgControl));
                painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5),
                                        Metrics::sf(10.0),
                                        Metrics::sf(10.0));
                QLabel::paintEvent(event);
            }
        };

        class SubtitleLinkLabel final : public ElidedLabel
        {
        public:
            explicit SubtitleLinkLabel(QWidget* parent)
                : ElidedLabel(parent)
            {
                setTextFormat(Qt::PlainText);
                setTextInteractionFlags(Qt::NoTextInteraction);
                setCursor(Qt::PointingHandCursor);
                setFocusPolicy(Qt::TabFocus);
                setAttribute(Qt::WA_Hover, true);
                setElideMode(Qt::ElideRight);
                setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
                alignWithLayoutDirection();
            }

            void setActivateCallback(std::function<void()> callback)
            {
                m_activate = std::move(callback);
            }

            QSize sizeHint() const override
            {
                const auto margins = contentsMargins();
                // ElidedLabel elides to width() - 2; ask for that slack (plus rounding) so a fitting text never elides.
                const int textWidth = fontMetrics().horizontalAdvance(rawText()) + 3;
                const int height = ElidedLabel::sizeHint().height();
                return {textWidth + margins.left() + margins.right(), height};
            }

            QSize minimumSizeHint() const override
            {
                return {0, ElidedLabel::minimumSizeHint().height()};
            }

        protected:
            // The text is a web address wrapped in an LTR isolate. QLabel aligns non-absolute
            // flags by the text's own direction, so Qt::AlignLeading put the address on the left
            // in Arabic. Align by the widget's direction instead, like every other field value.
            void alignWithLayoutDirection()
            {
                setAlignment(Qt::AlignAbsolute | (isRightToLeft() ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter);
            }

            bool event(QEvent* event) override
            {
                if (event->type() == QEvent::LayoutDirectionChange) {
                    alignWithLayoutDirection();
                } else if (event->type() == QEvent::HoverEnter) {
                    m_hovered = true;
                    update();
                } else if (event->type() == QEvent::HoverLeave) {
                    m_hovered = false;
                    update();
                }
                return ElidedLabel::event(event);
            }

            void focusInEvent(QFocusEvent* event) override
            {
                QLabel::focusInEvent(event);
                update();
            }

            void focusOutEvent(QFocusEvent* event) override
            {
                QLabel::focusOutEvent(event);
                update();
            }

            void mousePressEvent(QMouseEvent* event) override
            {
                // Mouse activation deliberately does not take focus: hiding a
                // focused subtitle link during the next entry's refresh proved
                // fragile. Keyboard users Tab to the link and press Enter/Space.
                if (event->button() == Qt::LeftButton) {
                    event->accept();
                    return;
                }
                QLabel::mousePressEvent(event);
            }

            void mouseReleaseEvent(QMouseEvent* event) override
            {
                if (event->button() == Qt::LeftButton && rect().contains(event->pos())) {
                    activate();
                    event->accept();
                    return;
                }
                QLabel::mouseReleaseEvent(event);
            }

            void keyPressEvent(QKeyEvent* event) override
            {
                if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter || event->key() == Qt::Key_Space)
                    && !event->isAutoRepeat()) {
                    activate();
                    event->accept();
                    return;
                }
                QLabel::keyPressEvent(event);
            }

            void paintEvent(QPaintEvent* event) override
            {
                ElidedLabel::paintEvent(event);
                if (!isEnabled()) {
                    return;
                }
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing, true);
                const auto colors = current();
                if (hasFocus()) {
                    painter.setPen(QPen(QColor(colors.accent), 1.0));
                    painter.setBrush(Qt::NoBrush);
                    painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5),
                                            Metrics::sf(Metrics::RadiusControl),
                                            Metrics::sf(Metrics::RadiusControl));
                }
                if (m_hovered || hasFocus()) {
                    const QFontMetrics metrics(font());
                    const int textWidth = metrics.horizontalAdvance(text());
                    if (textWidth > 0) {
                        const int x = isRightToLeft() ? width() - textWidth : 0;
                        const int y = (height() - metrics.height()) / 2 + metrics.ascent() + Metrics::s(2);
                        painter.setPen(QPen(palette().color(QPalette::WindowText), 1.0));
                        painter.drawLine(x, y, x + textWidth, y);
                    }
                }
            }

        private:
            void activate()
            {
                if (m_activate) {
                    m_activate();
                }
            }

            std::function<void()> m_activate;
            bool m_hovered = false;
        };

        class FolderChip final : public QWidget
        {
        public:
            explicit FolderChip(QWidget* parent)
                : QWidget(parent)
            {
                setObjectName(QStringLiteral("qaflFolderChip"));
                setCursor(Qt::PointingHandCursor);
                setFocusPolicy(Qt::TabFocus);
                setAttribute(Qt::WA_Hover, true);
                setFixedHeight(Metrics::s(20));
                auto* layout = new QHBoxLayout(this);
                layout->setContentsMargins(Metrics::s(Metrics::Space2), 0, Metrics::s(Metrics::Space2), 0);
                layout->setSpacing(Metrics::s(Metrics::Space1));
                m_icon = new QLabel(this);
                m_icon->setObjectName(QStringLiteral("qaflFolderChipIcon"));
                m_icon->setFixedSize(Metrics::s(14), Metrics::s(14));
                m_icon->setAttribute(Qt::WA_TransparentForMouseEvents, true);
                m_text = new QLabel(this);
                m_text->setObjectName(QStringLiteral("qaflFolderChipText"));
                m_text->setTextFormat(Qt::PlainText);
                m_text->setTextInteractionFlags(Qt::NoTextInteraction);
                m_text->setAttribute(Qt::WA_TransparentForMouseEvents, true);
                m_text->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                Type::apply(m_text, Type::caption);
                setColor(m_text, &Tokens::textSecondary, {QPalette::WindowText});
                layout->addWidget(m_icon, 0, Qt::AlignVCenter);
                layout->addWidget(m_text, 0, Qt::AlignVCenter);
                refreshIcon();
                installThemeRefresh(this, [this] { refreshIcon(); });
            }

            void setText(const QString& text)
            {
                m_text->setText(text);
                setAccessibleName(text);
            }

            QLabel* iconLabel() const
            {
                return m_icon;
            }

            void setActivateCallback(std::function<void()> callback)
            {
                m_activate = std::move(callback);
            }

        protected:
            bool event(QEvent* event) override
            {
                if (event->type() == QEvent::HoverEnter) {
                    m_hovered = true;
                    update();
                } else if (event->type() == QEvent::HoverLeave) {
                    m_hovered = false;
                    update();
                }
                return QWidget::event(event);
            }

            void focusInEvent(QFocusEvent* event) override
            {
                QWidget::focusInEvent(event);
                update();
            }

            void focusOutEvent(QFocusEvent* event) override
            {
                QWidget::focusOutEvent(event);
                update();
            }

            void mousePressEvent(QMouseEvent* event) override
            {
                if (event->button() == Qt::LeftButton) {
                    event->accept();
                    return;
                }
                QWidget::mousePressEvent(event);
            }

            void mouseReleaseEvent(QMouseEvent* event) override
            {
                if (event->button() == Qt::LeftButton && rect().contains(event->pos()) && m_activate) {
                    m_activate();
                    event->accept();
                    return;
                }
                QWidget::mouseReleaseEvent(event);
            }

            void keyPressEvent(QKeyEvent* event) override
            {
                if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter || event->key() == Qt::Key_Space)
                    && !event->isAutoRepeat() && m_activate) {
                    m_activate();
                    event->accept();
                    return;
                }
                QWidget::keyPressEvent(event);
            }

            void paintEvent(QPaintEvent* event) override
            {
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                const auto colors = current();
                painter.setPen(QPen(QColor(colors.borderSubtle), 1.0));
                painter.setBrush(QColor(m_hovered ? colors.bgControlHover : colors.bgControl));
                painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5),
                                        Metrics::sf(10.0),
                                        Metrics::sf(10.0));
                if (hasFocus()) {
                    painter.setPen(QPen(QColor(colors.accent), 1.0));
                    painter.setBrush(Qt::NoBrush);
                    painter.drawRoundedRect(QRectF(rect()).adjusted(1.5, 1.5, -1.5, -1.5),
                                            Metrics::sf(9.0),
                                            Metrics::sf(9.0));
                }
                QWidget::paintEvent(event);
            }

        private:
            void refreshIcon()
            {
                // The Qafl outline folder (same glyph as the sidebar tree), tinted to the chip's text colour.
                QPixmap pixmap = IconTheme::outlineIcon(QStringLiteral("folder"))
                                     .pixmap(m_icon->size(), devicePixelRatioF(), QIcon::Normal);
                if (!pixmap.isNull()) {
                    QPainter painter(&pixmap);
                    painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
                    painter.fillRect(pixmap.rect(), QColor(current().textSecondary));
                }
                m_icon->setPixmap(pixmap);
            }

            QLabel* m_icon = nullptr;
            QLabel* m_text = nullptr;
            std::function<void()> m_activate;
            bool m_hovered = false;
        };

        class FlowLayout final : public QLayout
        {
        public:
            FlowLayout(QWidget* parent, int horizontalSpacing, int verticalSpacing)
                : QLayout(parent)
                , m_horizontalSpacing(horizontalSpacing)
                , m_verticalSpacing(verticalSpacing)
            {
                setContentsMargins(0, 0, 0, 0);
            }

            ~FlowLayout() override
            {
                clearItems();
            }

            void addItem(QLayoutItem* item) override
            {
                m_items.append(item);
            }

            Qt::Orientations expandingDirections() const override
            {
                return {};
            }

            bool hasHeightForWidth() const override
            {
                return true;
            }

            int heightForWidth(int width) const override
            {
                return doLayout(QRect(0, 0, width, 0), true);
            }

            int count() const override
            {
                return m_items.count();
            }

            QLayoutItem* itemAt(int index) const override
            {
                return m_items.value(index);
            }

            QSize minimumSize() const override
            {
                QSize size;
                for (auto* item : m_items) {
                    size = size.expandedTo(item->minimumSize());
                }
                const auto margins = contentsMargins();
                size += QSize(margins.left() + margins.right(), margins.top() + margins.bottom());
                return size;
            }

            void setGeometry(const QRect& rect) override
            {
                QLayout::setGeometry(rect);
                doLayout(rect, false);
            }

            QSize sizeHint() const override
            {
                return minimumSize();
            }

            QLayoutItem* takeAt(int index) override
            {
                if (index < 0 || index >= m_items.count()) {
                    return nullptr;
                }
                return m_items.takeAt(index);
            }

        private:
            void clearItems()
            {
                while (!m_items.isEmpty()) {
                    delete m_items.takeFirst();
                }
            }

            int doLayout(const QRect& rect, bool testOnly) const
            {
                const auto margins = contentsMargins();
                const int innerWidth = rect.width() - margins.left() - margins.right();
                const bool rtl = parentWidget() && parentWidget()->isRightToLeft();
                int x = 0;
                int y = margins.top();
                int lineHeight = 0;
                for (auto* item : m_items) {
                    if (!item->widget() || item->widget()->isHidden()) {
                        continue;
                    }
                    const QSize itemSize = item->sizeHint();
                    const int nextX = x + itemSize.width() + m_horizontalSpacing;
                    if (x > 0 && nextX - m_horizontalSpacing > innerWidth) {
                        x = 0;
                        y += lineHeight + m_verticalSpacing;
                        lineHeight = 0;
                    }
                    if (!testOnly) {
                        const int itemX = rtl ? rect.x() + rect.width() - margins.right() - x - itemSize.width()
                                              : rect.x() + margins.left() + x;
                        item->setGeometry(QRect(itemX, y, itemSize.width(), itemSize.height()));
                    }
                    x = nextX;
                    lineHeight = qMax(lineHeight, itemSize.height());
                }
                return y + lineHeight + margins.bottom();
            }

            QList<QLayoutItem*> m_items;
            int m_horizontalSpacing = 0;
            int m_verticalSpacing = 0;
        };

        inline void applyTileMask(QLabel* label)
        {
            if (!label || label->width() <= 0 || label->height() <= 0) {
                return;
            }
            const qreal radius =
                qMin(Metrics::sf(Metrics::RadiusContainer), qMin(label->width(), label->height()) / 2.0);
            QPainterPath path;
            path.addRoundedRect(QRectF(label->rect()), radius, radius);
            label->setMask(QRegion(path.toFillPolygon().toPolygon()));
        }

        inline QString leafFolderName(const Entry* entry)
        {
            const auto* group = entry ? entry->group() : nullptr;
            if (!group || !group->parentGroup()) {
                return {};
            }
            if (entry->database() && entry->database()->rootGroup() == group) {
                return {};
            }
            return group->name();
        }

        inline QString subtitleDomain(const Entry* entry)
        {
            QString host = IconTheme::normalizedOrigin(entry).host();
            if (host.startsWith(QStringLiteral("www."), Qt::CaseInsensitive)) {
                host = host.mid(4);
            }
            return host;
        }

        inline QString visibleSubtitleUsername(const Entry* entry)
        {
            if (!entry || !entry->attributes()) {
                return {};
            }
            const auto* metadata = entry->database() ? entry->database()->metadata() : nullptr;
            if (config()->get(Config::GUI_HideUsernames).toBool() || (metadata && metadata->protectUsername())
                || entry->attributes()->isProtected(EntryAttributes::UserNameKey)) {
                return {};
            }
            return entry->resolveMultiplePlaceholders(entry->username()).trimmed();
        }

        inline void polishSidebarView(QAbstractItemView* view)
        {
            view->setFrameShape(QFrame::NoFrame);
            setColor(view, &Tokens::bgWindow, {QPalette::Base, QPalette::Window});
            view->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
            view->setTextElideMode(Qt::ElideRight);
        }

        class TagsHeader : public QToolButton
        {
        public:
            explicit TagsHeader(const QString& title, QWidget* parent)
                : QToolButton(parent)
            {
                setObjectName(QLatin1String(TagsHeaderName));
                setText(title);
                setAccessibleName(title);
                setCheckable(true);
                setFocusPolicy(Qt::StrongFocus);
                setMinimumHeight(Metrics::s(28));
                setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
                Type::apply(this, Type::captionStrong);
            }

            QSize sizeHint() const override
            {
                auto size = QToolButton::sizeHint();
                size.setHeight(qMax(minimumHeight(), fontMetrics().height() + Metrics::s(8)));
                return size;
            }

        protected:
            void keyPressEvent(QKeyEvent* event) override
            {
                if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
                    if (!event->isAutoRepeat()) {
                        click();
                    }
                    event->accept();
                    return;
                }
                QAbstractButton::keyPressEvent(event);
            }

            void paintEvent(QPaintEvent*) override
            {
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                const auto colors = current();
                const qreal inset = isHighContrast() && hasFocus() ? 0.5 : 0.0;
                const auto pill = QRectF(rect()).adjusted(Metrics::sf(4), 1 + inset, Metrics::sf(-4), -1 - inset);
                painter.setPen(Qt::NoPen);
                painter.setBrush(isEnabled() && underMouse() ? QColor(colors.bgControlHover) : Qt::transparent);
                if (hasFocus()) {
                    painter.setPen(QPen(QColor(colors.accent), focusRingWidth(1.0)));
                }
                painter.drawRoundedRect(pill, Metrics::sf(Metrics::RadiusControl), Metrics::sf(Metrics::RadiusControl));

                QStyleOption branch;
                branch.initFrom(this);
                branch.state |= QStyle::State_Children;
                branch.state.setFlag(QStyle::State_Open, isChecked());
                branch.rect =
                    QStyle::visualRect(layoutDirection(), rect(), QRect(Metrics::s(8), 0, Metrics::s(16), height()));
                Painter::drawPrimitive(QStyle::PE_IndicatorBranch, &branch, &painter, this);

                painter.setPen(QColor(isEnabled() ? colors.textSecondary : colors.textDisabled));
                const auto labelRect = rect().adjusted(Metrics::s(28), 0, Metrics::s(-8), 0);
                const auto label = painter.fontMetrics().elidedText(text(), Qt::ElideRight, labelRect.width());
                painter.drawText(QStyle::visualRect(layoutDirection(), rect(), labelRect),
                                 QStyle::visualAlignment(layoutDirection(), Qt::AlignLeading | Qt::AlignVCenter),
                                 label);
            }
        };

        class SidebarSearchDelegate final : public QStyledItemDelegate
        {
        public:
            using QStyledItemDelegate::QStyledItemDelegate;
            static constexpr int RowHeight = 34;

            QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
            {
                auto size = QStyledItemDelegate::sizeHint(option, index);
                size.setHeight(RowHeight);
                return size;
            }
        };

        // D1 Tags disclosure state is remembered per vault in the Qafl UI-state
        // store (qafl.ini next to the config), collapsed by default. The global
        // MainWindow/TagsExpanded key kept for the standalone layout is no longer
        // written by the sidebar.
        inline QString tagsExpandedKeyFor(const DatabaseWidget* databaseWidget)
        {
            QString identity;
            const auto db = databaseWidget ? databaseWidget->database() : QSharedPointer<Database>();
            if (db && !db->filePath().isEmpty()) {
                identity = QFileInfo(db->filePath()).absoluteFilePath();
            } else if (db) {
                identity = QStringLiteral("uuid:%1").arg(db->uuid().toString());
            }
            if (identity.isEmpty()) {
                return {};
            }
            const QString hash =
                QString::fromLatin1(QCryptographicHash::hash(identity.toUtf8(), QCryptographicHash::Sha256).toHex().left(16));
            return QStringLiteral("Sidebar/TagsExpanded/%1").arg(hash);
        }

        inline bool tagsExpandedForVault(const DatabaseWidget* databaseWidget)
        {
            const QString key = tagsExpandedKeyFor(databaseWidget);
            if (key.isEmpty()) {
                return false;
            }
            const auto fileName =
                QFileInfo(config()->getFileName()).absoluteDir().filePath(QStringLiteral("qafl.ini"));
            return QSettings(fileName, QSettings::IniFormat).value(key, false).toBool();
        }

        inline void setTagsExpandedForVault(const DatabaseWidget* databaseWidget, bool expanded)
        {
            const QString key = tagsExpandedKeyFor(databaseWidget);
            if (key.isEmpty()) {
                return;
            }
            const auto fileName =
                QFileInfo(config()->getFileName()).absoluteDir().filePath(QStringLiteral("qafl.ini"));
            QSettings settings(fileName, QSettings::IniFormat);
            settings.setValue(key, expanded);
            settings.sync();
        }

        inline void polishTagsSection(QSplitter* splitter, QAbstractItemView* view, QLabel* title)
        {
            auto* section = title->parentWidget();
            auto* database = databaseWidget(splitter);
            auto* tags = qobject_cast<TagView*>(view);
            auto* header = new TagsHeader(QCoreApplication::translate("Qafl::Shell", "Tags"), section);
            delete section->layout()->replaceWidget(title, header);
            delete title;
            section->layout()->setContentsMargins(0, 0, 0, Metrics::s(Metrics::Space1));
            section->layout()->setSpacing(0);
            splitter->setCollapsible(1, false);
            splitter->handle(1)->setEnabled(false);

            const auto addSearches = [section, database, tags](const char* name, const char* label) {
                auto* heading = new QLabel(QCoreApplication::translate("Qafl::Shell", label), section);
                heading->setContentsMargins(Metrics::margins(12, 0));
                heading->setFixedHeight(Metrics::s(28));
                Type::apply(heading, Type::subtitle);
                auto* searches = new TagView(section);
                searches->setObjectName(QLatin1String(name));
                searches->setAccessibleName(heading->text());
                searches->setSelectionMode(QAbstractItemView::SingleSelection);
                searches->setDatabase(database->database());
                section->layout()->addWidget(heading);
                section->layout()->addWidget(searches);
                QObject::connect(database, &DatabaseWidget::databaseReplaced, searches, [database, searches] {
                    searches->setDatabase(database->database());
                });
                const auto search = [database, tags, searches](const QModelIndex& index) {
                    if (index.isValid() && !searches->isRowHidden(index.row()) && !database->isLocked()) {
                        tags->clearSelection();
                        const auto query = index.data(Qt::UserRole).toString();
                        if (query.isEmpty()) {
                            database->endSearch();
                        }
                        emit database->requestSearch(query);
                    }
                };
                QObject::connect(searches, &QAbstractItemView::clicked, searches, search);
                QObject::connect(searches, &QAbstractItemView::activated, searches, search);
                return qMakePair(heading, searches);
            };

            const auto saved = addSearches("qaflSavedSearches", QT_TRANSLATE_NOOP("Qafl::Shell", "Saved searches"));
            const auto classic = addSearches("qaflClassicSearches", QT_TRANSLATE_NOOP("Qafl::Shell", "Built-in searches"));
            const std::array<TagView*, 3> views{tags, saved.second, classic.second};
            const std::array<QWidget*, 3> headings{header, saved.first, classic.first};
            const std::array<TagModel::TagType, 3> kinds{TagModel::TAG, TagModel::SAVED_SEARCH, TagModel::DEFAULT_SEARCH};
            const auto updateHeight = [splitter, section, header, views, headings, kinds] {
                if (!isActive()) {
                    return;
                }
                if (section->property("qaflRailHidden").toBool()) {
                    section->hide();
                    return;
                }
                constexpr int RowHeight = SidebarSearchDelegate::RowHeight;
                const int sidebarHeight = splitter->contentsRect().height();
                int headingHeight = 0;
                std::array<int, 3> counts{};
                std::array<int, 3> visibleRows{};
                const bool classicEnabled = Settings::classicSidebarSearches();
                for (size_t i = 0; i < views.size(); ++i) {
                    auto* list = views[i];
                    auto* model = qobject_cast<TagModel*>(list->model());
                    for (int row = 0; row < model->rowCount(); ++row) {
                        const auto index = model->index(row, 0);
                        const auto query = index.data(Qt::UserRole).toString();
                        const bool show = model->itemType(index) == kinds[i]
                                          && (i != 2 || (classicEnabled
                                                         && query != u"*" && !isFavoritesQuery(query)));
                        list->setRowHidden(row, !show);
                        counts[i] += int(show);
                    }
                    headings[i]->setVisible(counts[i] > 0);
                    if (counts[i]) {
                        headingHeight += qMax(headings[i]->minimumHeight(), headings[i]->sizeHint().height());
                    }
                    if (i == 0 && !header->isChecked()) {
                        counts[i] = 0;
                    }
                }

                if (section->property("qaflInSidebar").toBool()) {
                    // D1 scrolling column: lists size naturally to their rows and the
                    // outer sidebar scroll area handles overflow (no splitter budget).
                    int height = headingHeight;
                    for (size_t i = 0; i < views.size(); ++i) {
                        views[i]->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
                        views[i]->setVisible(counts[i] > 0);
                        if (counts[i] > 0) {
                            views[i]->setFixedHeight(counts[i] * Metrics::s(RowHeight));
                            height += counts[i] * Metrics::s(RowHeight);
                        }
                    }
                    section->setVisible(height > 0);
                    if (section->minimumHeight() != 0 || section->maximumHeight() != QWIDGETSIZE_MAX) {
                        section->setMinimumHeight(0);
                        section->setMaximumHeight(QWIDGETSIZE_MAX);
                    }
                    return;
                }
                for (auto* list : views) {
                    list->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
                }

                // Allocate scrolling lists in whole rows so the lower edge never bisects a row.
                // (Only used outside the D1 sidebar, where the section stays in the splitter.)
                const int budgetHeight = sidebarHeight * 2 / 5;
                int available = qMax(0, (budgetHeight - headingHeight - Metrics::s(4)) / Metrics::s(RowHeight));
                for (size_t i = 0; i < views.size(); ++i) {
                    if (counts[i]) {
                        ++visibleRows[i];
                        --available;
                    }
                }
                while (available > 0) {
                    bool grew = false;
                    for (size_t i = 0; i < views.size() && available > 0; ++i) {
                        if (visibleRows[i] < counts[i]) {
                            ++visibleRows[i];
                            --available;
                            grew = true;
                        }
                    }
                    if (!grew) {
                        break;
                    }
                }
                int height = headingHeight;
                for (size_t i = 0; i < views.size(); ++i) {
                    views[i]->setVisible(visibleRows[i] > 0);
                    if (visibleRows[i]) {
                        views[i]->setFixedHeight(static_cast<int>(visibleRows[i]) * Metrics::s(RowHeight));
                        height += static_cast<int>(visibleRows[i]) * Metrics::s(RowHeight);
                    }
                }
                section->setVisible(height > 0);
                if (height > 0) {
                    const int target = height + Metrics::s(4);
                    section->setFixedHeight(target);
                    if (sidebarHeight > 0 && splitter->count() >= 2) {
                        splitter->setSizes({qMax(1, sidebarHeight - target), target});
                    }
                }
            };

            for (auto* list : views) {
                list->setProperty("qaflSidebarSearches", true);
                list->setItemDelegate(new SidebarSearchDelegate(list));
                list->setUniformItemSizes(true);
                list->setContentsMargins(0, 0, 0, 0);
                list->setIconSize(Metrics::size(16, 16));
                list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
                list->setVerticalScrollMode(QAbstractItemView::ScrollPerItem);
                QObject::connect(list->model(), &QAbstractItemModel::modelReset, section, updateHeight);
            }
            QObject::connect(header, &QAbstractButton::clicked, header, [database, updateHeight](bool expanded) {
                setTagsExpandedForVault(database, expanded);
                updateHeight();
            });
            QObject::connect(database, &DatabaseWidget::databaseReplaced, header, [database, header, updateHeight] {
                const QSignalBlocker blocker(header);
                header->setChecked(tagsExpandedForVault(database));
                updateHeight();
            });
            QObject::connect(&Settings::changes(), &Settings::Changes::classicSidebarSearchesChanged, section, updateHeight);
            auto* resizeUpdate = new QTimer(section);
            resizeUpdate->setSingleShot(true);
            QObject::connect(resizeUpdate, &QTimer::timeout, section, updateHeight);
            new WidgetObserver(splitter, [resizeUpdate = QPointer<QTimer>(resizeUpdate)](QEvent::Type event) {
                // Let the splitter finish laying out its children before changing their visibility and size.
                if (resizeUpdate && (event == QEvent::Resize || event == QEvent::Show)) {
                    resizeUpdate->start(0);
                }
            });
            header->setChecked(tagsExpandedForVault(database));
            updateHeight();
            new WidgetObserver(section, [updateHeight](QEvent::Type event) {
                if (event == QEvent::DynamicPropertyChange) {
                    updateHeight();
                }
            });
        }

        inline void polishPreviewHeader(QLabel* title, QLabel* icon)
        {
            // ElidedLabel can shrink below the width of its current text.
            title->setSizePolicy(QSizePolicy::Ignored, title->sizePolicy().verticalPolicy());
            if (auto* elided = qobject_cast<ElidedLabel*>(title)) {
                elided->setElideMode(Qt::ElideRight);
            }
            Type::apply(title, Type::title);
            // The preview sets the entry or group pixmap on each refresh. Scale the display only.
            icon->setFixedSize(Metrics::s(24), Metrics::s(24));
            icon->setScaledContents(true);
        }

        inline void polishPreviewAction(QToolButton* button)
        {
            button->setAutoRaise(true);
            button->setFixedSize(Metrics::s(24), Metrics::s(24));
            button->setIconSize(Metrics::size(16, 16));
        }

        inline QToolButton* addCopyButton(QHBoxLayout* row,
                                   QWidget* value,
                                   const char* objectName,
                                   const QString& name,
                                   void (DatabaseWidget::*copy)())
        {
            auto button = new CopyActionButton(row->parentWidget());
            button->setObjectName(QLatin1String(objectName));
            polishPreviewAction(button);
            const auto refreshIcon = [button] {
                const bool copied = button->property("qaflCopied").toBool();
                const auto colors = current();
                button->setIcon(icons()->icon(copied ? QStringLiteral("dialog-ok") : QStringLiteral("attributes-copy"),
                                              true,
                                              QColor(copied ? colors.success : colors.textSecondary)));
                if (button->toolButtonStyle() == Qt::ToolButtonTextBesideIcon) {
                    button->setText(copied ? EntryPreviewWidget::tr("Copied") : EntryPreviewWidget::tr("Copy"));
                }
            };
            refreshIcon();
            installThemeRefresh(button, refreshIcon);
            button->setToolTip(name);
            button->setAccessibleName(name);
            row->addWidget(button);
            followVisibility(value, [button](bool visible) {
                button->setProperty("qaflValueVisible", visible);
                if (auto* hoverRow = hoverCopyRowFor(button)) {
                    hoverRow->syncCopyVisibility();
                } else {
                    button->setVisible(visible && button->property(CopyHasValueProperty).toBool());
                }
            });

            auto* resetTimer = new QTimer(button);
            resetTimer->setSingleShot(true);
            QObject::connect(resetTimer, &QTimer::timeout, button, [button, name, refreshIcon] {
                button->setProperty("qaflCopied", false);
                button->setToolTip(name);
                refreshIcon();
                button->update();
            });

            QObject::connect(button, &QToolButton::clicked, button, [button, copy, resetTimer, refreshIcon] {
                if (!isActive()) {
                    return;
                }
                if (auto database = databaseWidget(button)) {
                    (database->*copy)();
                    button->setProperty("qaflCopied", true);
                    button->setToolTip(EntryPreviewWidget::tr("Copied"));
                    refreshIcon();
                    button->update();
                    resetTimer->start(1400);
                }
            });
            return button;
        }

        inline void refreshCopyButton(QToolButton* button, const QWidget* field, bool hasValue)
        {
            if (button->property(CopyHasValueProperty).toBool() != hasValue) {
                button->setProperty(CopyHasValueProperty, hasValue);
            }
            if (auto* hoverRow = hoverCopyRowFor(button)) {
                hoverRow->syncCopyVisibility();
            } else {
                button->setVisible(hasValue && field->isVisible());
            }
        }

        class FillButton final : public QPushButton
        {
        public:
            explicit FillButton(QWidget* parent)
                : QPushButton(parent)
            {
                setObjectName(QStringLiteral("qaflFillButton"));
                setProperty("qaflPrimaryButton", true);
                setAutoDefault(false);
                setDefault(false);
                setFocusPolicy(Qt::TabFocus);
                setFixedHeight(Metrics::s(32));
                setIconSize(Metrics::size(16, 16));
                setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
                Type::apply(this, Type::controlLabel); // Same size as Open site and Edit beside it.
                refreshText();
                refreshIcon();
                installThemeRefresh(this, [this] {
                    refreshIcon();
                    updateGeometry();
                    update();
                });
                connect(this, &QPushButton::clicked, this, [this] {
                    if (isActive() && m_action && m_action->isEnabled()) {
                        m_action->trigger();
                    }
                });
                sync();
            }

            void setCardsMode(bool cards)
            {
                if (m_cardsMode == cards) {
                    return;
                }
                m_cardsMode = cards;
                setProperty("qaflPrimaryButton", true);
                setProperty("qaflSecondaryButton", false);
                setIconSize(cards ? Metrics::size(15, 15) : Metrics::size(16, 16));
                Type::apply(this, Type::controlLabel);
                refreshIcon();
                updateGeometry();
                update();
            }

            void setEntry(const Entry* entry)
            {
                m_recycled = entry && entry->isRecycled();
                m_login = entry && QLatin1String(NewItem::detectType(entry).id) == QLatin1String("login");
                sync();
            }

            void sync()
            {
                bindAction();
                const bool available = isActive() && m_action && m_action->isVisible() && m_action->isEnabled()
                                       && !m_recycled && (!m_cardsMode || m_login);
                setEnabled(available);
                setVisible(available);
                refreshTooltip();
            }

            QSize sizeHint() const override
            {
                constexpr int HorizontalPadding = 10;
                constexpr int IconGap = 5;
                const int textWidth = fontMetrics().horizontalAdvance(text());
                const int iconWidth = icon().isNull() ? 0 : iconSize().width() + Metrics::s(IconGap);
                return {Metrics::s(HorizontalPadding) * 2 + iconWidth + textWidth, Metrics::s(32)};
            }

            QSize minimumSizeHint() const override
            {
                return sizeHint();
            }

        protected:
            void keyPressEvent(QKeyEvent* event) override
            {
                if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && !event->isAutoRepeat()) {
                    click();
                    event->accept();
                    return;
                }
                QPushButton::keyPressEvent(event);
            }

            void changeEvent(QEvent* event) override
            {
                QPushButton::changeEvent(event);
                switch (event->type()) {
                case QEvent::StyleChange:
                case QEvent::ThemeChange:
                    refreshIcon();
                    updateGeometry();
                    break;
                case QEvent::LanguageChange:
                    refreshText();
                    refreshTooltip();
                    updateGeometry();
                    break;
                case QEvent::ParentChange:
                    sync();
                    break;
                default:
                    break;
                }
            }

            void showEvent(QShowEvent* event) override
            {
                QPushButton::showEvent(event);
                if (!m_action) {
                    sync();
                }
            }

        private:
            void bindAction()
            {
                QWidget* top = window();
                if (!top || (top == m_actionWindow && m_action && m_sequenceAction)) {
                    return;
                }
                m_actionWindow = top;
                auto* action = top->findChild<QAction*>(QStringLiteral("actionEntryAutoType"));
                if (action && action != m_action) {
                    if (m_action) {
                        disconnect(m_action, &QAction::changed, this, &FillButton::sync);
                    }
                    m_action = action;
                    connect(m_action, &QAction::changed, this, &FillButton::sync);
                }
                auto* sequence = top->findChild<QAction*>(QStringLiteral("actionEntryAutoTypeSequence"));
                if (sequence && sequence != m_sequenceAction) {
                    if (m_sequenceAction) {
                        disconnect(m_sequenceAction, &QAction::changed, this, &FillButton::refreshTooltip);
                    }
                    m_sequenceAction = sequence;
                    connect(m_sequenceAction, &QAction::changed, this, &FillButton::refreshTooltip);
                }
            }

            void refreshText()
            {
                const QString label = EntryPreviewWidget::tr("Fill");
                setText(label);
                setAccessibleName(label);
            }

            void refreshIcon()
            {
                const auto colors = current();
                setIcon(icons()->icon(QStringLiteral("auto-type"), true, QColor(colors.accentOn)));
            }

            void refreshTooltip()
            {
                QKeySequence shortcut = m_action ? m_action->shortcut() : QKeySequence();
                if (shortcut.isEmpty() && m_sequenceAction) {
                    shortcut = m_sequenceAction->shortcut();
                }
                if (shortcut.isEmpty()) {
                    shortcut = QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_V);
                }
                const QString shortcutText = shortcut.toString(QKeySequence::NativeText);
                setToolTip(shortcutText.isEmpty()
                               ? EntryPreviewWidget::tr("Fill into the previous window")
                               : EntryPreviewWidget::tr("Fill into the previous window (%1)").arg(shortcutText));
            }

            QPointer<QAction> m_action;
            QPointer<QAction> m_sequenceAction;
            QPointer<QWidget> m_actionWindow;
            bool m_cardsMode = false;
            bool m_recycled = false;
            bool m_login = false;
        };

        class DetailsActionButton final : public QPushButton
        {
        public:
            DetailsActionButton(QWidget* parent, const char* name, const char* iconName)
                : QPushButton(parent)
                , m_iconName(iconName)
            {
                setObjectName(QLatin1String(name));
                setProperty("qaflSecondaryButton", true);
                setAutoDefault(false);
                setDefault(false);
                setFocusPolicy(Qt::TabFocus);
                setFixedHeight(Metrics::s(32));
                setIconSize(Metrics::size(15, 15));
                setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
                Type::apply(this, Type::controlLabelRegular);
                refreshIcon();
                installThemeRefresh(this, [this] {
                    refreshIcon();
                    updateGeometry();
                    update();
                });
                hide();
            }

            void setLabel(const QString& label, const QKeySequence& shortcut = {})
            {
                setText(label);
                setAccessibleName(label);
                const auto keys = shortcut.toString(QKeySequence::NativeText);
                setToolTip(keys.isEmpty() ? label : QStringLiteral("%1 (%2)").arg(label, keys));
            }

            QSize sizeHint() const override
            {
                constexpr int HorizontalPadding = 10;
                constexpr int IconGap = 5;
                const int textWidth = fontMetrics().horizontalAdvance(text());
                const int iconWidth = icon().isNull() ? 0 : iconSize().width() + Metrics::s(IconGap);
                return {Metrics::s(HorizontalPadding) * 2 + iconWidth + textWidth, Metrics::s(32)};
            }

            QSize minimumSizeHint() const override
            {
                return sizeHint();
            }

        protected:
            void keyPressEvent(QKeyEvent* event) override
            {
                if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && !event->isAutoRepeat()) {
                    click();
                    event->accept();
                    return;
                }
                QPushButton::keyPressEvent(event);
            }

        private:
            void refreshIcon()
            {
                setIcon(icons()->icon(QLatin1String(m_iconName), true, QColor(current().textPrimary)));
            }

            const char* const m_iconName;
        };

        inline FillButton* addFillButton(EntryPreviewWidget* preview, Ui::EntryPreviewWidget* ui)
        {
            auto* button = new FillButton(ui->pageEntry);
            ui->entryHorizontalLayout->insertWidget(ui->entryHorizontalLayout->indexOf(ui->entryCloseButton), button);
            new WidgetObserver(preview, [button](QEvent::Type event) {
                if (event == QEvent::ParentChange || event == QEvent::Show) {
                    button->sync();
                }
            });
            return button;
        }

        inline QToolButton* addFavoriteButton(EntryPreviewWidget* preview, Ui::EntryPreviewWidget* ui, const QPointer<Entry>& entry)
        {
            auto button = new QToolButton(ui->pageEntry);
            button->setObjectName(QStringLiteral("qaflFavoriteButton"));
            button->setCheckable(true);
            polishPreviewAction(button);
            ui->entryHorizontalLayout->insertWidget(ui->entryHorizontalLayout->indexOf(ui->entryCloseButton), button);
            const auto refresh = [preview, button, &entry] { refreshFavoriteButton(preview, button, entry); };
            refresh();
            installThemeRefresh(button, [preview, button, &entry] { refreshFavoriteButton(preview, button, entry, true); });
            new WidgetObserver(button, [preview, button, &entry, refresh](QEvent::Type event) {
                if (event == QEvent::LanguageChange) {
                    refreshFavoriteButton(preview, button, entry, true);
                } else if (event == QEvent::Show) {
                    refresh();
                }
            });
            if (auto database = databaseWidget(preview)) {
                QObject::connect(database, &DatabaseWidget::currentModeChanged, button, refresh);
                QObject::connect(database, &DatabaseWidget::databaseFilePathChanged, button, refresh);
            }
            QObject::connect(button, &QToolButton::clicked, button, [preview, button, &entry] {
                if (isActive() && canEditEntry(preview, entry)) {
                    setFavorite(entry, !isFavorite(entry));
                }
                refreshFavoriteButton(preview, button, entry, true);
            });
            return button;
        }
        struct Field
        {
            QLabel* label;
            QWidget* value;
            QLayout* valueRow = nullptr;
        };

        // The Designer grid and its layout items are reused in both layouts. Only their positions change.
        class FieldStack
        {
        public:
            FieldStack(QGridLayout* grid, std::initializer_list<Field> fields)
                : m_grid(grid)
                , m_fields(fields)
            {
            }

            void rememberLabelAlignments(QHash<QLabel*, Qt::Alignment>& alignments) const
            {
                for (const auto& field : m_fields) {
                    alignments.insert(field.label, field.label->alignment());
                    if (auto value = qobject_cast<QLabel*>(field.value)) {
                        alignments.insert(value, value->alignment());
                    }
                }
            }

            void insertBefore(QLabel* field, QWidget* section)
            {
                m_section = section;
                m_beforeField = field;
            }

            void prepend(QWidget* widget)
            {
                m_top = widget;
            }

            void stack()
            {
                for (int i = 0; i < m_grid->count(); ++i) {
                    Cell cell{m_grid->itemAt(i), 0, 0, 0, 0};
                    m_grid->getItemPosition(i, &cell.row, &cell.column, &cell.rows, &cell.columns);
                    m_cells.append(cell);
                }
                while (auto item = m_grid->takeAt(0)) {
                    if (item->spacerItem()) {
                        m_spacers.emplace_back(item);
                    }
                }

                m_body = new QVBoxLayout;
                m_body->setSpacing(Metrics::s(Metrics::Space3));
                m_grid->addLayout(m_body, 0, 0, 1, m_grid->columnCount());
                if (m_top) {
                    m_body->addWidget(m_top);
                }
                for (const auto& field : m_fields) {
                    if (field.label == m_beforeField) {
                        m_body->addWidget(m_section);
                    }
                    auto pair = new QVBoxLayout;
                    pair->setSpacing(Metrics::s(Metrics::Space1));
                    m_body->addLayout(pair);
                    pair->addItem(itemFor(field.label));
                    if (field.valueRow) {
                        pair->addLayout(field.valueRow);
                    } else {
                        pair->addItem(itemFor(field.value));
                    }
                }
            }

            void unstack()
            {
                if (m_top) {
                    m_body->removeWidget(m_top);
                }
                if (m_section) {
                    m_body->removeWidget(m_section);
                }
                while (auto pair = m_body->takeAt(0)) {
                    while (pair->layout()->takeAt(0)) {
                        // Each item is still referenced by its original grid cell.
                    }
                    delete pair;
                }
                m_grid->removeItem(m_body);
                delete m_body;
                m_body = nullptr;

                for (const auto& cell : m_cells) {
                    if (auto layout = cell.item->layout()) {
                        m_grid->addLayout(layout, cell.row, cell.column, cell.rows, cell.columns);
                    } else {
                        m_grid->addItem(cell.item, cell.row, cell.column, cell.rows, cell.columns);
                    }
                }
                for (auto& spacer : m_spacers) {
                    spacer.release();
                }
                m_spacers.clear();
                m_cells.clear();
            }

        private:
            struct Cell
            {
                QLayoutItem* item;
                int row;
                int column;
                int rows;
                int columns;
            };

            QLayoutItem* itemFor(QWidget* widget) const
            {
                const auto cell = std::find_if(m_cells.cbegin(), m_cells.cend(), [widget](const Cell& candidate) {
                    return candidate.item->widget() == widget;
                });
                Q_ASSERT(cell != m_cells.cend());
                return cell->item;
            }

            QGridLayout* const m_grid;
            const QList<Field> m_fields;
            QList<Cell> m_cells;
            std::vector<std::unique_ptr<QLayoutItem>> m_spacers;
            QVBoxLayout* m_body = nullptr;
            QWidget* m_section = nullptr;
            QWidget* m_top = nullptr;
            QLabel* m_beforeField = nullptr;
        };

        class SavedGrid
        {
        public:
            ~SavedGrid()
            {
                for (const auto& cell : m_cells) {
                    if (cell.layout && !cell.layout->parent()) {
                        delete cell.layout;
                    }
                }
            }

            void capture(QGridLayout* grid)
            {
                m_grid = grid;
                m_cells.clear();
                for (int i = 0; i < grid->count(); ++i) {
                    Cell cell;
                    auto* item = grid->itemAt(i);
                    cell.widget = item->widget();
                    cell.layout = item->layout();
                    grid->getItemPosition(i, &cell.row, &cell.column, &cell.rows, &cell.columns);
                    m_cells.push_back(std::move(cell));
                }
                int idx = 0;
                while (auto* item = grid->takeAt(0)) {
                    if (item->spacerItem()) {
                        m_cells[idx].spacer.reset(item);
                    } else if (auto* layout = item->layout()) {
                        layout->setParent(nullptr);
                    } else {
                        // Delete QWidgetItem wrapper only; the widget itself stays alive.
                        delete item;
                    }
                    ++idx;
                }
            }

            void restore()
            {
                if (!m_grid) {
                    return;
                }
                for (auto& cell : m_cells) {
                    if (cell.widget) {
                        m_grid->addWidget(cell.widget, cell.row, cell.column, cell.rows, cell.columns);
                        cell.widget->show();
                    } else if (cell.layout) {
                        cell.layout->setParent(nullptr);
                        m_grid->addLayout(cell.layout, cell.row, cell.column, cell.rows, cell.columns);
                    } else if (cell.spacer) {
                        m_grid->addItem(cell.spacer.release(), cell.row, cell.column, cell.rows, cell.columns);
                    }
                }
                m_cells.clear();
            }

        private:
            struct Cell
            {
                QPointer<QWidget> widget;
                QPointer<QLayout> layout;
                std::unique_ptr<QLayoutItem> spacer;
                int row = 0;
                int column = 0;
                int rows = 1;
                int columns = 1;
            };

            QGridLayout* m_grid = nullptr;
            std::vector<Cell> m_cells;
        };

        class PreviewCard : public QObject
        {
        public:
            PreviewCard(EntryPreviewWidget* preview,
                        Ui::EntryPreviewWidget* ui,
                        QHBoxLayout* urlRow,
                        const QPointer<Entry>& entry,
                        const bool& locked);

            QWidget* editorHost() const;

            void prepareForCreateEditor();

            void showEditor(QWidget* editor);

            void clearSecrets();

            void setEntry(const Entry* entry);

            void apply(bool cards);

            void setTitle(const QString& title, const QString& fullTitle, const Group* group);

            void refreshBreadcrumb();

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override;

        private:

            void syncHeaderActions(const Entry* entry);

            void maskPassword();

            void applyTypography(bool cards);

            void applyColors();

            void startGuidedRotation();

            void closeGuidedRotation();

            void refreshStaticText();

            void refreshStaticIcons();

            void updateFieldsCardVisibility();

            void syncAttributesDeduplication();

            void refreshCardsSections(const Entry* entry);

            void refreshDeferredSections(const Entry* entry);

            void refreshAttachmentsCard(const Entry* entry);

            void refreshHistoryCard(const Entry* entry);

            void refreshFooterMeta(const Entry* entry);

            void refreshTimestamps();

            void updateEntryNotesHeight();

            void alignText();

            static void repositionValue(QHBoxLayout* row, QWidget* value, bool cards);

            static void setScrollable(QVBoxLayout* layout, QWidget* contents, QScrollArea*& scroll, bool cards);

            void updateHeading();

            void arrangeHeaderActions();

            void updatePasswordActionChips();

            void clearRecoveryState();

            void updateRecoveryRevealText();

            void refreshRecoveryCard(const Entry* entry);

            void rebuildRecoveryRows();

            void refreshLinkedLoginPill(const Entry* entry);

            void moveDetectedNoteSecret();

            void rebuildContextChips(const Entry* entry);

            void refreshSubtitle(const Entry* entry);
            void refreshWebsiteLink(const Entry* entry);
            void syncWebsiteCopyVisibility();

            void rebuildCustomRows(const Entry* entry);

            void rebuildExtraUrlRows(const Entry* entry);

            void syncNotesCopyVisibility();

            void updateNotesCollapse();

            void clearDynamicRows();

            QMenu* findEntryContextMenu();

            void augmentEntryContextMenu(QMenu* menu);

            void unaugmentEntryContextMenu(QMenu* menu);

            void showPasswordLargeType();

            EntryPreviewWidget* const m_preview;
            Ui::EntryPreviewWidget* const m_ui;
            QHBoxLayout* const m_urlRow;
            const QPointer<Entry>& m_entry;
            FillButton* const m_fill;
            DetailsActionButton* const m_openSite;
            DetailsActionButton* const m_edit;
            QToolButton* const m_favorite;
            QToolButton* const m_more;
            Cockpit::ClipboardCountdownButton* m_clipboardCountdown = nullptr;
            QPushButton* m_restore = nullptr;
            QToolButton* const m_copyUsername;
            QToolButton* const m_copyPassword;
            QToolButton* m_largeTypePassword = nullptr;
            QToolButton* const m_copyUrl;
            Cards::TotpPreview* m_totp = nullptr;
            SavedGrid m_entryGrid;
            SavedGrid m_advancedGrid;
            SavedGrid m_autotypeGrid;
            FieldStack m_groupFields;
            QScrollArea* m_entryScroll = nullptr;
            QScrollArea* m_groupScroll = nullptr;
            QWidget* m_topBar = nullptr;
            QPointer<QWidget> m_editor;
            bool m_previewWasHidden = false;
            QGridLayout* m_topBarLayout = nullptr;
            QWidget* m_topBarActionsHost = nullptr;
            QHBoxLayout* m_topBarActions = nullptr;
            QWidget* m_trailingActionsHost = nullptr;
            QHBoxLayout* m_trailingActions = nullptr;
            bool m_headerActionsStacked = false;
            QWidget* m_cardsContainer = nullptr;
            QVBoxLayout* m_cardsBody = nullptr;
            QWidget* m_titleWidget = nullptr;
            QVBoxLayout* m_titleLayout = nullptr;
            QWidget* m_identityRow = nullptr;
            QHBoxLayout* m_identityLayout = nullptr;
            QVBoxLayout* m_heroText = nullptr;
            QWidget* m_subtitleHost = nullptr;
            SubtitleLinkLabel* m_subtitleUsername = nullptr;
            QLabel* m_subtitleSeparator = nullptr;
            SubtitleLinkLabel* m_subtitleDomain = nullptr;
            QLabel* m_subtitleFolder = nullptr;
            QWidget* m_chipsHost = nullptr;
            FlowLayout* m_chipsLayout = nullptr;
            QPointer<QLabel> m_folderChipIcon;
            QWidget* m_rotationWrap = nullptr;
            QVBoxLayout* m_rotationLayout = nullptr;
            QPointer<Cockpit::GuidedRotationBar> m_rotationBar;
            TypeCards::VisualHost* m_typeCards = nullptr;
            QPointer<QTableWidget> m_attributesTable;
            bool m_passkeyVisible = false;
            FieldsCard* m_fieldsCard = nullptr;
            QVBoxLayout* m_fieldsLayout = nullptr;
            HairlineDivider* m_dividerAfterSafety = nullptr;
            HairlineDivider* m_dividerBeforeTotp = nullptr;
            HairlineDivider* m_dividerBeforeAddTotp = nullptr;
            QList<QPointer<QWidget>> m_customRows;
            QList<QPointer<QWidget>> m_extraUrlRows;
            // What the custom and extra URL rows were built from; an unchanged item reuses its rows.
            QString m_extraRowsSignature;
            QWidget* m_usernameRow = nullptr;
            QVBoxLayout* m_usernameCol = nullptr;
            QHBoxLayout* m_usernameActions = nullptr;
            HairlineDivider* m_dividerAfterUsername = nullptr;
            QWidget* m_passwordRow = nullptr;
            QVBoxLayout* m_passwordCol = nullptr;
            QHBoxLayout* m_passwordHeaderRow = nullptr;
            QHBoxLayout* m_passwordBadgeSlot = nullptr;
            QHBoxLayout* m_passwordActions = nullptr;
            HairlineDivider* m_dividerBeforeWebsite = nullptr;
            QWidget* m_verificationBlock = nullptr;
            QWidget* m_totpRow = nullptr;
            QVBoxLayout* m_totpCol = nullptr;
            QHBoxLayout* m_totpActions = nullptr;
            QLabel* m_totpTitleLabel = nullptr;
            QWidget* m_noTotpRow = nullptr;
            QWidget* m_noPasswordRow = nullptr;
            QLabel* m_noPasswordIcon = nullptr;
            QPushButton* m_noPasswordBtn = nullptr;
            SubtitleLinkLabel* m_websiteLink = nullptr;
            QPushButton* m_useHttpsBtn = nullptr;
            QLabel* m_noTotpIcon = nullptr;
            QPushButton* m_noTotpSetupBtn = nullptr;
            HairlineDivider* m_dividerBeforePasskey = nullptr;
            QWidget* m_passkeyRow = nullptr;
            PasskeyPlate* m_passkeyPlate = nullptr;
            QLabel* m_passkeyTitleLabel = nullptr;
            QLabel* m_passkeyDetailLabel = nullptr;
            QLabel* m_passkeySubtitleLabel = nullptr;
            PasskeyBadge* m_passkeyBadge = nullptr;
            QWidget* m_websiteBlock = nullptr;
            QVBoxLayout* m_websiteLayout = nullptr;
            CollapsibleCard* m_notesCard = nullptr;
            QWidget* m_notesBlock = nullptr;
            QVBoxLayout* m_notesLayout = nullptr;
            QToolButton* m_notesCopyBtn = nullptr;
            QPushButton* m_notesShowMoreBtn = nullptr;
            bool m_notesExpanded = false;
            bool m_notesLong = false;
            QWidget* m_tagsBlock = nullptr;
            QVBoxLayout* m_tagsLayout = nullptr;
            SafetySummary::Section* m_safety = nullptr;
            QWidget* m_timestampsBlock = nullptr;
            DisclosureButton* m_lastEditedToggle = nullptr;
            QWidget* m_timestampsDetails = nullptr;
            QGridLayout* m_timestampsGrid = nullptr;
            QLabel* m_createdTitleLabel = nullptr;
            QLabel* m_createdValueLabel = nullptr;
            QLabel* m_modifiedTitleLabel = nullptr;
            QLabel* m_modifiedValueLabel = nullptr;
            CollapsibleCard* m_attachmentsCard = nullptr;
            QWidget* m_attachmentsRowsHost = nullptr;
            QVBoxLayout* m_attachmentsRowsLayout = nullptr;
            QPushButton* m_addAttachmentBtn = nullptr;
            CollapsibleCard* m_historyCard = nullptr;
            QWidget* m_historyListHost = nullptr;
            QVBoxLayout* m_historyListLayout = nullptr;
            CollapsibleCard* m_advancedCard = nullptr;
            QPushButton* m_changeLogoBtn = nullptr;
            QPushButton* m_openClassicBtn = nullptr;
            QLabel* m_footerMetaLabel = nullptr;
            QWidget* m_editedHost = nullptr;
            QPushButton* m_historyLinkBtn = nullptr;
            QAction* m_moreAttachAction = nullptr;
            QAction* m_moreAutoTypeAction = nullptr;
            QAction* m_moreAdvancedAction = nullptr;
            QAction* m_moreLargeTypeAction = nullptr;
            QPointer<QMenu> m_augmentedMenu;
            QWidget* m_attributesBlock = nullptr;
            QVBoxLayout* m_attributesLayout = nullptr;
            QWidget* m_attachmentsBlock = nullptr;
            QVBoxLayout* m_attachmentsLayout = nullptr;
            QWidget* m_autotypeBlock = nullptr;
            QVBoxLayout* m_autotypeLayout = nullptr;
            const Qt::Alignment m_usernameAlignment;
            const QString m_originalUrlTitle;
            QHash<QLabel*, Qt::Alignment> m_labelAlignments;
            QSet<QString> m_handledAttributes;
            QPointer<const Entry> m_deferredEntry;
            QPointer<const Entry> m_deferredShownEntry;
            quint64 m_deferredGeneration = 0;
            QString m_title;
            QString m_fullTitle;
            QStringList m_pathParts;
            QString m_path;
            bool m_showUsernameRow = true;
            bool m_showWebsiteRow = false;
            bool m_showPasswordRow = true;
            bool m_showNoTotpRow = false;
            bool m_showNoPasswordRow = false;
            bool m_totpVisible = false;
            bool m_active = false;
            QWidget* m_recoveryBlock = nullptr;
            QLabel* m_recoveryTitleLabel = nullptr;
            QLabel* m_recoveryCountLabel = nullptr;
            QToolButton* m_recoveryReveal = nullptr;
            QToolButton* m_recoveryCopyNext = nullptr;
            QWidget* m_recoveryListContainer = nullptr;
            QVBoxLayout* m_recoveryListLayout = nullptr;
            QList<Watchtower::RecoveryCodeItem> m_recoveryItems;
            QPushButton* m_linkedLoginPill = nullptr;
            QUuid m_linkedTargetUuid;
        };

        inline PreviewCard* previewCard(const QWidget* preview)
        {
            return static_cast<PreviewCard*>(preview->property(PreviewCardProperty).value<QObject*>());
        }
    } // namespace detail
} // namespace Qafl::Layout

#endif // QAFL_LAYOUT_P_H
