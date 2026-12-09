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
#include <QLineEdit>
#include <QListView>
#include <QLocale>
#include <QMenu>
#include <QMouseEvent>
#include <QMimeData>
#include <QPainter>
#include <QPushButton>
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
    namespace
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

        void collectSearchableEntries(const Group* group, const Group* recycleBin, bool inherited, QList<Entry*>& out)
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

        bool hasRtl(QStringView text)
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
                painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 10.0, 10.0);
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
                painter.fillRect(rect(), QColor(current().borderSubtle));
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
                painter.drawRoundedRect(QRectF(rect()), 8.0, 8.0);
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
                outer->setContentsMargins(0, 12, 0, 0);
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
                hLayout->setContentsMargins(16, 6, 12, 6);
                hLayout->setSpacing(8);

                m_icon = new QLabel(m_header);
                m_icon->setFixedSize(16, 16);
                m_title = new QLabel(title, m_header);
                m_title->setTextFormat(Qt::PlainText);
                m_title->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                Type::apply(m_title, Type::bodyStrong);

                m_countChip = new QLabel(m_header);
                m_countChip->setTextFormat(Qt::PlainText);
                Type::apply(m_countChip, Type::caption);
                m_countChip->hide();

                m_headerActions = new QHBoxLayout;
                m_headerActions->setContentsMargins(0, 0, 0, 0);
                m_headerActions->setSpacing(4);

                m_chevron = new QToolButton(m_header);
                m_chevron->setAutoRaise(true);
                m_chevron->setCheckable(false);
                m_chevron->setCursor(Qt::PointingHandCursor);
                m_chevron->setFixedSize(24, 24);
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
                m_bodyLayout->setContentsMargins(16, 12, 16, 14);
                m_bodyLayout->setSpacing(8);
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

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (watched == m_header && event->type() == QEvent::MouseButtonRelease) {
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
                    m_chevron->setIconSize({14, 14});
                }
            }

            QString m_iconName;
            bool m_expanded = false;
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
                m_timer.setInterval(std::chrono::milliseconds(16));
                connect(&m_timer, &QTimer::timeout, this, &HoverCopyRow::step);
            }

            void setCopyButton(QToolButton* button)
            {
                m_copyButton = button;
            }

        protected:
            bool event(QEvent* e) override
            {
                if (e->type() == QEvent::HoverEnter) {
                    animateTo(1.0);
                } else if (e->type() == QEvent::HoverLeave) {
                    animateTo(0.0);
                }
                return QWidget::event(e);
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
                    if ((event->pos() - m_pressPos).manhattanLength() <= 4 && m_copyButton && m_copyButton->isVisible()
                        && m_copyButton->isEnabled()) {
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
                if (m_hoverT > 0.005 && isActive()) {
                    QPainter painter(this);
                    painter.setRenderHint(QPainter::Antialiasing, true);
                    const auto colors = current();
                    const bool dark = isDark();
                    const bool highContrast = Settings::themeOverride() != Settings::ThemeOverride::None;
                    const QRectF washRect = QRectF(rect()).adjusted(2.0, 2.0, -2.0, -2.0);
                    const QColor lift = dark ? QColor(255, 255, 255, qRound(10.0 * m_hoverT))
                                             : QColor(0, 0, 0, qRound(7.0 * m_hoverT));
                    QColor tint(colors.accent);
                    tint.setAlpha(qRound((dark ? 22.0 : 18.0) * m_hoverT));
                    painter.setPen(Qt::NoPen);
                    painter.setBrush(lift);
                    painter.drawRoundedRect(washRect, 6.0, 6.0);
                    painter.setBrush(tint);
                    painter.drawRoundedRect(washRect, 6.0, 6.0);
                    QColor stroke(highContrast ? colors.borderStrong : colors.accent);
                    stroke.setAlpha(qRound((highContrast ? 180.0 : (dark ? 45.0 : 40.0)) * m_hoverT));
                    painter.setPen(QPen(stroke, 1.0));
                    painter.setBrush(Qt::NoBrush);
                    painter.drawRoundedRect(washRect.adjusted(0.5, 0.5, -0.5, -0.5), 6.0, 6.0);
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
        };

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
                if (isActive() && (m_quiet || property("qaflCopied").toBool())) {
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
                    painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 6.0, 6.0);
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
                setFixedHeight(22);
                setContentsMargins(8, 0, 8, 0);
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
                    painter.drawRoundedRect(QRectF(rect()), 11.0, 11.0);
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
                setMinimumHeight(28);
                setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
                Type::apply(this, Type::metaText);
            }

            QSize sizeHint() const override
            {
                constexpr int LeadingPad = 6;
                constexpr int ChevronBox = 14;
                constexpr int Gap = 6;
                constexpr int TrailingPad = 8;
                const int width = LeadingPad + ChevronBox + Gap + fontMetrics().horizontalAdvance(text()) + TrailingPad;
                return {width, qMax(minimumHeight(), fontMetrics().height() + 8)};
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
                painter.drawRoundedRect(pill, 6, 6);

                QStyleOption branch;
                branch.initFrom(this);
                branch.state |= QStyle::State_Children;
                branch.state.setFlag(QStyle::State_Open, isChecked());
                branch.rect = QStyle::visualRect(layoutDirection(), rect(), QRect(6, 0, 14, height()));
                Painter::drawPrimitive(QStyle::PE_IndicatorBranch, &branch, &painter, this);

                painter.setPen(QColor(isEnabled() ? colors.textSecondary : colors.textDisabled));
                const QRect labelRect = rect().adjusted(26, 0, -8, 0);
                const QString label = painter.fontMetrics().elidedText(text(), Qt::ElideRight, labelRect.width());
                painter.drawText(QStyle::visualRect(layoutDirection(), rect(), labelRect),
                                 QStyle::visualAlignment(layoutDirection(), Qt::AlignLeading | Qt::AlignVCenter),
                                 label);
            }
        };

        DatabaseWidget* databaseWidget(QWidget* widget)
        {
            for (auto parent = widget->parentWidget(); parent; parent = parent->parentWidget()) {
                if (auto database = qobject_cast<DatabaseWidget*>(parent)) {
                    return database;
                }
            }
            return nullptr;
        }

        bool canEditEntries(const DatabaseWidget* widget)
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

        bool canEditEntry(EntryPreviewWidget* preview, const Entry* entry)
        {
            const auto widget = databaseWidget(preview);
            return entry && canEditEntries(widget) && entry->database() == widget->database().data()
                   && !entry->isRecycled();
        }

        void setFavorite(Entry* entry, bool favorite)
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

        void refreshFavoriteButton(EntryPreviewWidget* preview, QToolButton* button, const Entry* entry, bool restyle = false)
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

        void followVisibility(QWidget* widget, std::function<void(bool)> update)
        {
            update(widget->isVisible());
            new WidgetObserver(widget, [widget, update = std::move(update)](QEvent::Type event) {
                if (event == QEvent::Show || event == QEvent::Hide) {
                    update(widget->isVisible());
                }
            });
        }

        void rememberPreviewHeight(QSplitter* splitter)
        {
            const int height = splitter->sizes().value(1);
            if (height > 0) {
                splitter->setProperty(PreviewHeightProperty, height);
            }
        }

        QList<int> sizesForPreview(const QSplitter* splitter, Qt::Orientation orientation)
        {
            const auto rect = splitter->contentsRect();
            const bool horizontal = orientation == Qt::Horizontal;
            const int rememberedHeight = splitter->property(PreviewHeightProperty).toInt();
            const int available = (horizontal ? rect.width() : rect.height()) - splitter->handleWidth();
            // In a wide vault, give readable titles and credentials room instead of
            // filling the window with a wide entry list. Keep manually dragged widths.
            const int defaultWidth = qBound(Settings::MinimumCardWidth, qRound(available * 0.48), 620);
            constexpr int MinimumReadableListWidth = 240;
            const int maxCardWidth = qMax(Settings::MinimumCardWidth, available - MinimumReadableListWidth);
            const int extent = horizontal ? qMin(Settings::cardWidth(defaultWidth), maxCardWidth)
                                          : (rememberedHeight > 0 ? rememberedHeight : PreviewHeight);
            return {qMax(1, available - extent), extent};
        }

        void restorePreviewOnShow(QSplitter* splitter)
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

        void setColor(QWidget* widget, QRgb Tokens::*color, std::initializer_list<QPalette::ColorRole> roles)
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

        void polishSidebarView(QAbstractItemView* view)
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
                setMinimumHeight(28);
                setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
                Type::apply(this, Type::subtitle);
            }

            QSize sizeHint() const override
            {
                auto size = QToolButton::sizeHint();
                size.setHeight(qMax(minimumHeight(), fontMetrics().height() + 8));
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
                const auto pill = QRectF(rect()).adjusted(4, 1 + inset, -4, -1 - inset);
                painter.setPen(Qt::NoPen);
                painter.setBrush(isEnabled() && underMouse() ? QColor(colors.bgControlHover) : Qt::transparent);
                if (hasFocus()) {
                    painter.setPen(QPen(QColor(colors.accent), focusRingWidth(1.0)));
                }
                painter.drawRoundedRect(pill, 6, 6);

                QStyleOption branch;
                branch.initFrom(this);
                branch.state |= QStyle::State_Children;
                branch.state.setFlag(QStyle::State_Open, isChecked());
                branch.rect = QStyle::visualRect(layoutDirection(), rect(), QRect(8, 0, 16, height()));
                Painter::drawPrimitive(QStyle::PE_IndicatorBranch, &branch, &painter, this);

                painter.setPen(QColor(isEnabled() ? colors.textSecondary : colors.textDisabled));
                const auto labelRect = rect().adjusted(28, 0, -8, 0);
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

        void polishTagsSection(QSplitter* splitter, QAbstractItemView* view, QLabel* title)
        {
            auto* section = title->parentWidget();
            auto* database = databaseWidget(splitter);
            auto* tags = qobject_cast<TagView*>(view);
            auto* header = new TagsHeader(QCoreApplication::translate("Qafl::Shell", "Tags"), section);
            delete section->layout()->replaceWidget(title, header);
            delete title;
            section->layout()->setContentsMargins(0, 0, 0, 4);
            section->layout()->setSpacing(0);
            splitter->setCollapsible(1, false);
            splitter->handle(1)->setEnabled(false);

            const auto addSearches = [section, database, tags](const char* name, const char* label) {
                auto* heading = new QLabel(QCoreApplication::translate("Qafl::Shell", label), section);
                heading->setContentsMargins(12, 0, 12, 0);
                heading->setFixedHeight(28);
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

                // Allocate scrolling lists in whole rows so the lower edge never bisects a row.
                const bool tagsOnly = splitter->property("qaflRailMode").toString() == QLatin1String("tags");
                const int budgetHeight = tagsOnly ? qMax(180, sidebarHeight - 240) : (sidebarHeight * 2 / 5);
                int available = qMax(0, (budgetHeight - headingHeight - 4) / RowHeight);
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
                        views[i]->setFixedHeight(visibleRows[i] * RowHeight);
                        height += visibleRows[i] * RowHeight;
                    }
                }
                section->setVisible(height > 0);
                if (height > 0) {
                    const int target = height + 4;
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
                list->setIconSize({16, 16});
                list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
                list->setVerticalScrollMode(QAbstractItemView::ScrollPerItem);
                QObject::connect(list->model(), &QAbstractItemModel::modelReset, section, updateHeight);
            }
            QObject::connect(header, &QAbstractButton::clicked, header, &Settings::setTagsExpanded);
            QObject::connect(&Settings::changes(), &Settings::Changes::tagsExpandedChanged, header, [header, updateHeight](bool expanded) {
                header->setChecked(expanded);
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
            header->setChecked(Settings::tagsExpanded());
            updateHeight();
            new WidgetObserver(section, [updateHeight](QEvent::Type event) {
                if (event == QEvent::DynamicPropertyChange) {
                    updateHeight();
                }
            });
        }

        void polishPreviewHeader(QLabel* title, QLabel* icon)
        {
            // ElidedLabel can shrink below the width of its current text.
            title->setSizePolicy(QSizePolicy::Ignored, title->sizePolicy().verticalPolicy());
            Type::apply(title, Type::title);
            // The preview sets the entry or group pixmap on each refresh. Scale the display only.
            icon->setFixedSize(24, 24);
            icon->setScaledContents(true);
        }

        void polishPreviewAction(QToolButton* button)
        {
            button->setAutoRaise(true);
            button->setFixedSize(24, 24);
            button->setIconSize({16, 16});
        }

        QToolButton* addCopyButton(QHBoxLayout* row,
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
                button->setVisible(visible && button->property(CopyHasValueProperty).toBool());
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

        void refreshCopyButton(QToolButton* button, const QWidget* field, bool hasValue)
        {
            if (button->property(CopyHasValueProperty).toBool() != hasValue) {
                button->setProperty(CopyHasValueProperty, hasValue);
            }
            button->setVisible(hasValue && field->isVisible());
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
                setFixedHeight(32);
                setIconSize({16, 16});
                setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
                Type::apply(this, Type::bodyStrong);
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
                setIconSize(cards ? QSize(15, 15) : QSize(16, 16));
                Type::apply(this, Type::bodyStrong);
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
                const int iconWidth = icon().isNull() ? 0 : iconSize().width() + IconGap;
                return {HorizontalPadding * 2 + iconWidth + textWidth, 32};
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
                setFixedHeight(32);
                setIconSize({15, 15});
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
                const int iconWidth = icon().isNull() ? 0 : iconSize().width() + IconGap;
                return {HorizontalPadding * 2 + iconWidth + textWidth, 32};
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

        FillButton* addFillButton(EntryPreviewWidget* preview, Ui::EntryPreviewWidget* ui)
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

        QToolButton* addFavoriteButton(EntryPreviewWidget* preview, Ui::EntryPreviewWidget* ui, const QPointer<Entry>& entry)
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
                m_body->setSpacing(12);
                m_grid->addLayout(m_body, 0, 0, 1, m_grid->columnCount());
                if (m_top) {
                    m_body->addWidget(m_top);
                }
                for (const auto& field : m_fields) {
                    if (field.label == m_beforeField) {
                        m_body->addWidget(m_section);
                    }
                    auto pair = new QVBoxLayout;
                    pair->setSpacing(4);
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
                        const bool& locked)
                : QObject(preview)
                , m_preview(preview)
                , m_ui(ui)
                , m_urlRow(urlRow)
                , m_entry(entry)
                , m_fill(addFillButton(preview, ui))
                , m_openSite(new DetailsActionButton(ui->pageEntry, "qaflOpenSiteButton", "external-link"))
                , m_edit(new DetailsActionButton(ui->pageEntry, "qaflEditButton", "entry-edit"))
                , m_favorite(addFavoriteButton(preview, ui, entry))
                , m_more(new QToolButton(ui->pageEntry))
                , m_copyUsername(addCopyButton(ui->horizontalLayout_6, ui->entryUsernameLabel, "qaflCopyUsername",
                                               EntryPreviewWidget::tr("Copy username"), &DatabaseWidget::copyUsername))
                , m_copyPassword(addCopyButton(ui->horizontalLayout_7, ui->entryPasswordLabel, "qaflCopyPassword",
                                               EntryPreviewWidget::tr("Copy password"), &DatabaseWidget::copyPassword))
                , m_copyUrl(addCopyButton(urlRow, ui->entryUrlLabel, "qaflCopyUrl",
                                         EntryPreviewWidget::tr("Copy URL"), &DatabaseWidget::copyURL))
                , m_groupFields(ui->gridLayout_2,
                                {{ui->groupSearchingTitleLabel, ui->groupSearchingLabel},
                                 {ui->groupAutotypeTitleLabel, ui->groupAutotypeLabel},
                                 {ui->groupExpirationTitleLabel, ui->groupExpirationLabel},
                                 {ui->groupNotesTitleLabel, nullptr, ui->horizontalLayout_4}})
                , m_usernameAlignment(ui->entryUsernameLabel->alignment())
                , m_originalUrlTitle(ui->entryUrlTitleLabel->text())
            {
                m_groupFields.rememberLabelAlignments(m_labelAlignments);
                for (QLabel* label : QList<QLabel*>{ui->entryTitleLabel,
                                                    ui->groupTitleLabel,
                                                    ui->entryUsernameTitleLabel,
                                                    ui->entryPasswordTitleLabel,
                                                    ui->entryPasswordLabel,
                                                    ui->entryUrlTitleLabel,
                                                    ui->entryUrlLabel,
                                                    ui->entryNotesTitleLabel,
                                                    ui->entryTagsTitleLabel,
                                                    ui->entryExpirationTitleLabel,
                                                    ui->entryExpirationLabel,
                                                    ui->attributesTitleLabel,
                                                    ui->attachmentsTitleLabel,
                                                    ui->entrySequenceTitleLabel,
                                                    ui->entrySequenceLabel}) {
                    m_labelAlignments.insert(label, label->alignment());
                }

                // The Cards action bar sits under the hero, with item controls on the trailing edge.
                m_topBar = new QWidget(ui->pageEntry);
                m_topBar->setObjectName(QStringLiteral("qaflDetailsTopBar"));
                m_topBar->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
                m_topBarLayout = new QGridLayout(m_topBar);
                m_topBarLayout->setContentsMargins(0, 0, 0, 12);
                m_topBarLayout->setHorizontalSpacing(6);
                m_topBarLayout->setVerticalSpacing(4);
                m_topBarLayout->setColumnStretch(1, 1);
                m_topBarActionsHost = new QWidget(m_topBar);
                m_topBarActions = new QHBoxLayout(m_topBarActionsHost);
                m_topBarActions->setContentsMargins(0, 0, 0, 0);
                m_topBarActions->setSpacing(4);
                m_topBarActions->addWidget(m_openSite);
                m_topBarActions->addWidget(m_edit);
                m_trailingActionsHost = new QWidget(m_topBar);
                m_trailingActions = new QHBoxLayout(m_trailingActionsHost);
                m_trailingActions->setContentsMargins(0, 0, 0, 0);
                m_trailingActions->setSpacing(4);
                m_clipboardCountdown = new Cockpit::ClipboardCountdownButton(m_trailingActionsHost);
                m_trailingActions->addWidget(m_clipboardCountdown, 0, Qt::AlignVCenter);
                if (auto* database = databaseWidget(preview)) {
                    connect(database, &DatabaseWidget::databaseLockRequested, m_clipboardCountdown,
                            &Cockpit::ClipboardCountdownButton::clearCountdown);
                    connect(database, &DatabaseWidget::databaseLocked, m_clipboardCountdown,
                            &Cockpit::ClipboardCountdownButton::clearCountdown);
                }
                m_restore = new QPushButton(m_topBarActionsHost);
                m_restore->setObjectName(QStringLiteral("qaflRestoreButton"));
                m_restore->setProperty("qaflPrimaryButton", true);
                m_restore->setAutoDefault(false);
                m_restore->setFixedHeight(32);
                m_restore->setIcon(icons()->icon("entry-restore"));
                Type::apply(m_restore, Type::bodyStrong);
                m_topBarActions->addWidget(m_restore);
                m_restore->hide();
                connect(m_restore, &QPushButton::clicked, this, [this] {
                    if (auto* database = databaseWidget(m_preview); database && Edit::allowLeaving(database)) {
                        restoreRecycledEntry(database, m_entry);
                    }
                });
                m_topBarLayout->addWidget(m_topBarActionsHost, 0, 0, Qt::AlignLeading);
                m_topBarLayout->addWidget(m_trailingActionsHost, 0, 2, Qt::AlignTrailing);
                new WidgetObserver(m_topBar, [this](QEvent::Type event) {
                    if (event == QEvent::Resize || event == QEvent::Show || event == QEvent::LayoutRequest) {
                        arrangeHeaderActions();
                    }
                });
                m_topBar->hide();

                connect(m_openSite, &QPushButton::clicked, this, [this] {
                    if (auto* database = databaseWidget(m_preview);
                        isActive() && m_active && database && m_entry && !m_entry->isRecycled()
                        && !m_entry->url().isEmpty()) {
                        database->openUrlForEntry(m_entry);
                    }
                });
                connect(m_edit, &QPushButton::clicked, this, [this] {
                    if (!isActive() || !m_active || !canEditEntry(m_preview, m_entry)) {
                        return;
                    }
                    auto* database = databaseWidget(m_preview);
                    const QPointer<Entry> entry = m_entry;
                    if (database->currentSelectedEntry() != entry) {
                        database->entryView()->setCurrentEntry(entry);
                    }
                    if (entry && database->currentSelectedEntry() != entry && entry->group()) {
                        database->groupView()->setCurrentGroup(entry->group());
                        database->entryView()->setCurrentEntry(entry);
                    }
                    if (entry && database->currentSelectedEntry() == entry) {
                        database->switchToEntryEdit();
                    }
                });

                m_more->setObjectName(QStringLiteral("qaflItemMoreButton"));
                m_more->setAutoRaise(true);
                m_more->setToolButtonStyle(Qt::ToolButtonIconOnly);
                m_more->setFixedSize(28, 28);
                m_more->setIconSize({18, 18});
                m_more->setIcon(QIcon(new ItemMoreIconEngine()));
                m_more->setFocusPolicy(Qt::TabFocus);
                m_more->hide();
                connect(m_more, &QToolButton::clicked, this, [this] {
                    if (!isActive()) {
                        return;
                    }
                    if (auto* database = databaseWidget(m_preview)) {
                        const auto anchor = m_more->mapToGlobal(
                            m_more->isRightToLeft() ? m_more->rect().bottomRight() : m_more->rect().bottomLeft());
                        emit database->entryContextMenuRequested(anchor);
                    }
                });
                new WidgetObserver(preview, [this](QEvent::Type event) {
                    if (event == QEvent::ParentChange || event == QEvent::Show) {
                        syncHeaderActions(m_entry);
                    }
                });

                // Unified scrollable body container (Cards mode), created once and reused across selections.
                m_cardsContainer = new QWidget(ui->entryGeneralWidget);
                m_cardsContainer->setObjectName(QStringLiteral("qaflDetailsBody"));
                m_cardsBody = new QVBoxLayout(m_cardsContainer);
                m_cardsBody->setContentsMargins(24, 14, 24, 18);
                m_cardsBody->setSpacing(0);

                // Title and metadata share the hero alongside the entry tile.
                m_titleWidget = new QWidget(m_cardsContainer);
                m_titleWidget->setObjectName(QStringLiteral("qaflTitleBlock"));
                m_titleLayout = new QHBoxLayout(m_titleWidget);
                m_titleLayout->setContentsMargins(0, 0, 0, 12);
                m_titleLayout->setSpacing(16);
                m_heroText = new QVBoxLayout;
                m_heroText->setSpacing(3);
                auto* metadata = new QWidget(m_titleWidget);
                auto* metadataLayout = new QHBoxLayout(metadata);
                metadataLayout->setContentsMargins(0, 0, 0, 0);
                metadataLayout->setSpacing(6);
                m_itemType = new QLabel(metadata);
                m_itemType->setTextFormat(Qt::PlainText);
                Type::apply(m_itemType, Type::metaText);
                setColor(m_itemType, &Tokens::textSecondary, {QPalette::WindowText});
                metadataLayout->addWidget(m_itemType);
                m_folderIcon = new QLabel(metadata);
                m_folderIcon->setObjectName(QStringLiteral("qaflBreadcrumbIcon"));
                m_folderIcon->setFixedSize(14, 14);
                metadataLayout->addWidget(m_folderIcon);
                m_groupPath = new ElidedLabel(metadata);
                m_groupPath->setObjectName(QStringLiteral("qaflEntryGroupPath"));
                m_groupPath->setTextFormat(Qt::PlainText);
                m_groupPath->setElideMode(Qt::ElideRight);
                m_groupPath->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
                Type::apply(m_groupPath, Type::metaText);
                setColor(m_groupPath, &Tokens::textSecondary, {QPalette::WindowText});
                new WidgetObserver(m_groupPath, [path = m_groupPath](QEvent::Type event) {
                    if (event == QEvent::FontChange || event == QEvent::Show) {
                        QMetaObject::invokeMethod(path, "updateElidedText");
                    }
                });
                metadataLayout->addWidget(m_groupPath, 1);
                m_heroText->addWidget(metadata);
                m_tagsBlock = new QWidget(m_titleWidget);
                m_tagsBlock->setObjectName(QStringLiteral("qaflTagsBlock"));
                m_tagsLayout = new QVBoxLayout(m_tagsBlock);
                m_tagsLayout->setContentsMargins(0, 0, 0, 0);
                m_tagsBlock->hide();
                m_heroText->addWidget(m_tagsBlock);
                m_titleLayout->addLayout(m_heroText, 1);
                m_cardsBody->addWidget(m_titleWidget);
                m_cardsBody->addWidget(m_topBar);

                // Inline 3-step Guided Password Rotation container pinned above fields card when active.
                m_rotationWrap = new QWidget(m_cardsContainer);
                m_rotationWrap->setObjectName(QStringLiteral("qaflRotationWrap"));
                m_rotationLayout = new QVBoxLayout(m_rotationWrap);
                m_rotationLayout->setContentsMargins(0, 0, 0, 12);
                m_rotationLayout->setSpacing(0);
                m_rotationWrap->hide();
                m_cardsBody->addWidget(m_rotationWrap);

                // Type-aware visual card host (Payment Card, Wi-Fi QR, API Key, non-login templates).
                m_typeCards = new TypeCards::VisualHost(m_cardsContainer);
                m_cardsBody->addWidget(m_typeCards);

                // Bordered fields card (10px radius, bg.elevated, 1px border.subtle)
                m_fieldsCard = new FieldsCard(m_cardsContainer);
                auto* fieldsLayout = new QVBoxLayout(m_fieldsCard);
                fieldsLayout->setContentsMargins(0, 0, 0, 0);
                fieldsLayout->setSpacing(0);

                auto* usernameHoverRow = new HoverCopyRow(m_fieldsCard);
                usernameHoverRow->setCopyButton(m_copyUsername);
                m_usernameRow = usernameHoverRow;
                m_usernameRow->setObjectName(QStringLiteral("qaflUsernameRow"));
                m_usernameRow->setMinimumHeight(Metrics::detailFieldMinHeight());
                auto* usernameRowLayout = new QHBoxLayout(m_usernameRow);
                usernameRowLayout->setContentsMargins(16, 7, 14, 7);
                usernameRowLayout->setSpacing(12);
                m_usernameCol = new QVBoxLayout;
                m_usernameCol->setContentsMargins(0, 0, 0, 0);
                m_usernameCol->setSpacing(2);
                m_usernameActions = new QHBoxLayout;
                m_usernameActions->setContentsMargins(0, 0, 0, 0);
                m_usernameActions->setSpacing(4);
                usernameRowLayout->addLayout(m_usernameCol, 1);
                usernameRowLayout->addLayout(m_usernameActions);
                fieldsLayout->addWidget(m_usernameRow);

                m_dividerAfterUsername = new HairlineDivider(m_fieldsCard);
                fieldsLayout->addWidget(m_dividerAfterUsername);

                auto* passwordHoverRow = new HoverCopyRow(m_fieldsCard);
                passwordHoverRow->setCopyButton(m_copyPassword);
                m_passwordRow = passwordHoverRow;
                m_passwordRow->setObjectName(QStringLiteral("qaflPasswordRow"));
                m_passwordRow->setMinimumHeight(Metrics::detailFieldMinHeight());
                auto* passwordRowLayout = new QHBoxLayout(m_passwordRow);
                passwordRowLayout->setContentsMargins(16, 7, 14, 7);
                passwordRowLayout->setSpacing(12);
                m_passwordCol = new QVBoxLayout;
                m_passwordCol->setContentsMargins(0, 0, 0, 0);
                m_passwordCol->setSpacing(3);
                m_passwordHeaderRow = new QHBoxLayout;
                m_passwordHeaderRow->setContentsMargins(0, 0, 0, 0);
                m_passwordHeaderRow->setSpacing(6);
                m_passwordBadgeSlot = new QHBoxLayout;
                m_passwordBadgeSlot->setContentsMargins(0, 0, 0, 0);
                m_passwordBadgeSlot->setSpacing(0);
                m_passwordHeaderRow->addLayout(m_passwordBadgeSlot);
                m_passwordHeaderRow->addStretch(1);
                m_passwordActions = new QHBoxLayout;
                m_passwordActions->setContentsMargins(0, 0, 0, 0);
                m_passwordActions->setSpacing(4);
                m_largeTypePassword = new QToolButton(m_passwordRow);
                m_largeTypePassword->setObjectName(QStringLiteral("qaflLargeTypePassword"));
                m_largeTypePassword->setAutoRaise(true);
                m_largeTypePassword->setFocusPolicy(Qt::TabFocus);
                m_largeTypePassword->setFixedSize(28, 28);
                m_largeTypePassword->setIconSize({16, 16});
                m_largeTypePassword->hide();
                connect(m_largeTypePassword, &QToolButton::clicked, this, [this] {
                    if (!m_active || !m_entry) {
                        return;
                    }
                    const QString secret = m_entry->resolveMultiplePlaceholders(m_entry->password());
                    if (!secret.isEmpty()) {
                        Cockpit::showLargeType(m_preview, m_title, secret, databaseWidget(m_preview));
                    }
                });
                passwordRowLayout->addLayout(m_passwordCol, 1);
                passwordRowLayout->addLayout(m_passwordActions);
                fieldsLayout->addWidget(m_passwordRow);
                new WidgetObserver(m_passwordRow, [this](QEvent::Type event) {
                    if (event == QEvent::Resize || event == QEvent::Show) {
                        updatePasswordActionChips();
                    }
                });
                connect(m_ui->togglePasswordButton, &QAbstractButton::toggled, this, [this](bool) {
                    updatePasswordActionChips();
                });

                m_dividerBeforeWebsite = new HairlineDivider(m_fieldsCard);
                fieldsLayout->addWidget(m_dividerBeforeWebsite);
                auto* websiteHoverRow = new HoverCopyRow(m_fieldsCard);
                websiteHoverRow->setCopyButton(m_copyUrl);
                m_websiteBlock = websiteHoverRow;
                m_websiteBlock->setObjectName(QStringLiteral("qaflWebsiteBlock"));
                m_websiteBlock->setMinimumHeight(Metrics::detailFieldMinHeight());
                m_websiteLayout = new QVBoxLayout(m_websiteBlock);
                m_websiteLayout->setContentsMargins(16, 7, 14, 7);
                m_websiteLayout->setSpacing(2);
                fieldsLayout->addWidget(m_websiteBlock);
                m_cardsBody->addWidget(m_fieldsCard);

                m_verificationBlock = new QWidget(m_cardsContainer);
                auto* verificationWrap = new QVBoxLayout(m_verificationBlock);
                verificationWrap->setContentsMargins(0, 12, 0, 0);
                auto* verificationCard = new FieldsCard(m_verificationBlock);
                verificationCard->setObjectName(QStringLiteral("qaflVerificationCard"));
                verificationWrap->addWidget(verificationCard);
                auto* verificationLayout = new QVBoxLayout(verificationCard);
                verificationLayout->setContentsMargins(0, 0, 0, 0);
                verificationLayout->setSpacing(0);
                m_verificationBlock->hide();
                m_cardsBody->addWidget(m_verificationBlock);

                m_totpRow = new QWidget(verificationCard);
                m_totpRow->setObjectName(QStringLiteral("qaflTotpRow"));
                m_totpRow->setMinimumHeight(Metrics::detailFieldMinHeight());
                auto* totpRowLayout = new QHBoxLayout(m_totpRow);
                totpRowLayout->setContentsMargins(16, 10, 14, 10);
                totpRowLayout->setSpacing(12);
                m_totpCol = new QVBoxLayout;
                m_totpCol->setContentsMargins(0, 0, 0, 0);
                m_totpCol->setSpacing(2);
                m_totpTitleLabel = new QLabel(m_totpRow);
                m_totpTitleLabel->setObjectName(QStringLiteral("qaflTotpTitleLabel"));
                m_totpTitleLabel->setTextFormat(Qt::PlainText);
                Type::apply(m_totpTitleLabel, Type::fieldLabel);
                setColor(m_totpTitleLabel, &Tokens::textSecondary, {QPalette::WindowText});
                m_totpCol->addWidget(m_totpTitleLabel);
                m_totpActions = new QHBoxLayout;
                m_totpActions->setContentsMargins(0, 0, 0, 0);
                m_totpActions->setSpacing(6);
                totpRowLayout->addLayout(m_totpCol, 1);
                totpRowLayout->addLayout(m_totpActions);
                m_totpRow->hide();
                verificationLayout->addWidget(m_totpRow);

                // Standalone calm "No verification code saved" callout for Login items without TOTP.
                m_noTotpRow = new QWidget(verificationCard);
                m_noTotpRow->setObjectName(QStringLiteral("qaflNoTotpRow"));
                m_noTotpRow->setMinimumHeight(Metrics::detailFieldMinHeight());
                auto* noTotpLayout = new QHBoxLayout(m_noTotpRow);
                noTotpLayout->setContentsMargins(16, 7, 14, 7);
                noTotpLayout->setSpacing(12);
                m_noTotpIcon = new QLabel(m_noTotpRow);
                m_noTotpIcon->setFixedSize(20, 20);
                auto* noTotpCol = new QVBoxLayout;
                noTotpCol->setContentsMargins(0, 0, 0, 0);
                noTotpCol->setSpacing(2);
                m_noTotpTitle = new QLabel(EntryPreviewWidget::tr("No verification code saved"), m_noTotpRow);
                m_noTotpTitle->setObjectName(QStringLiteral("qaflNoTotpTitle"));
                m_noTotpTitle->setTextFormat(Qt::PlainText);
                Type::apply(m_noTotpTitle, Type::bodyStrong);
                setColor(m_noTotpTitle, &Tokens::textPrimary, {QPalette::WindowText});
                m_noTotpSubtitle = new QLabel(
                    EntryPreviewWidget::tr("Add a one-time code to sign in faster and protect this account."),
                    m_noTotpRow);
                m_noTotpSubtitle->setTextFormat(Qt::PlainText);
                m_noTotpSubtitle->setWordWrap(true);
                Type::apply(m_noTotpSubtitle, Type::caption);
                setColor(m_noTotpSubtitle, &Tokens::textSecondary, {QPalette::WindowText});
                noTotpCol->addWidget(m_noTotpTitle);
                noTotpCol->addWidget(m_noTotpSubtitle);
                m_noTotpSetupBtn = new QPushButton(EntryPreviewWidget::tr("Set up code"), m_noTotpRow);
                m_noTotpSetupBtn->setObjectName(QStringLiteral("qaflNoTotpSetupBtn"));
                m_noTotpSetupBtn->setProperty("qaflSecondaryButton", true);
                m_noTotpSetupBtn->setAutoDefault(false);
                m_noTotpSetupBtn->setFixedHeight(Metrics::buttonHeightSmall());
                Type::apply(m_noTotpSetupBtn, Type::controlLabel);
                connect(m_noTotpSetupBtn, &QPushButton::clicked, this, [this] {
                    auto* database = databaseWidget(m_preview);
                    if (!database || !m_entry || !canEditEntries(database) || database->currentSelectedEntry() != m_entry) {
                        return;
                    }
                    const auto applyScannedPayload = [this, database](const QString& payload) {
                        if (payload.trimmed().isEmpty() || !database || database->isLocked()) {
                            return;
                        }
#ifdef KPXC_FEATURE_BROWSER
                        if (EnrollTotp::enrollFromUri(m_preview, database, payload)) {
                            Motion::showToast(m_preview->window(), EntryPreviewWidget::tr("2FA verification code saved"));
                            if (m_entry) {
                                setEntry(m_entry);
                            }
                        }
#else
                        if (Entry* editable = database->currentSelectedEntry(); editable && editable == m_entry) {
                            const auto parsed = Totp::parseSettings(payload);
                            if (parsed && !parsed->key.isEmpty()) {
                                editable->setTotp(parsed);
                                Motion::showToast(m_preview->window(), EntryPreviewWidget::tr("2FA verification code saved"));
                                setEntry(m_entry);
                                return;
                            }
                        }
                        database->setupTotp();
#endif
                    };

                    QMenu menu(m_noTotpSetupBtn);
                    menu.setObjectName(QStringLiteral("qaflNoTotpSetupMenu"));
                    const bool canDecode = QrScanner::isDecoderAvailable();
                    auto* screenAct = menu.addAction(icons()->icon(QStringLiteral("monitor")),
                                                     EntryPreviewWidget::tr("Scan QR from screen"));
                    auto* clipAct = menu.addAction(icons()->icon(QStringLiteral("clipboard-text")),
                                                   EntryPreviewWidget::tr("Read QR from clipboard"));
                    auto* fileAct = menu.addAction(icons()->icon(QStringLiteral("document-open")),
                                                   EntryPreviewWidget::tr("Import QR image…"));
                    menu.addSeparator();
                    auto* manualAct = menu.addAction(icons()->icon(QStringLiteral("totp-edit")),
                                                     EntryPreviewWidget::tr("Enter setup key manually"));
                    screenAct->setEnabled(canDecode);
                    clipAct->setEnabled(canDecode);
                    fileAct->setEnabled(canDecode);

                    const QPoint anchor = m_noTotpSetupBtn->layoutDirection() == Qt::RightToLeft
                                              ? m_noTotpSetupBtn->mapToGlobal(m_noTotpSetupBtn->rect().bottomRight())
                                              : m_noTotpSetupBtn->mapToGlobal(m_noTotpSetupBtn->rect().bottomLeft());
                    QAction* chosen = menu.exec(anchor);
                    if (!chosen) {
                        return;
                    }
                    if (chosen == manualAct) {
                        database->setupTotp();
                    } else if (chosen == screenAct) {
                        auto* overlay = new QrScanner::ScreenSnipOverlay();
                        connect(overlay, &QrScanner::ScreenSnipOverlay::qrDecoded, this,
                                [overlay, applyScannedPayload](const QString& payload) {
                                    applyScannedPayload(payload);
                                    overlay->deleteLater();
                                });
                        connect(overlay, &QrScanner::ScreenSnipOverlay::scanFailed, this,
                                [this, overlay](const QString& err) {
                                    Motion::showToast(m_preview->window(), err);
                                    overlay->deleteLater();
                                });
                        connect(overlay, &QrScanner::ScreenSnipOverlay::canceled, overlay, &QObject::deleteLater);
                        overlay->startCapture();
                    } else if (chosen == clipAct) {
                        const auto res = QrScanner::scanFromClipboard();
                        if (res.ok) {
                            applyScannedPayload(res.payload);
                        } else if (!res.error.isEmpty()) {
                            Motion::showToast(m_preview->window(), res.error);
                        }
                    } else if (chosen == fileAct) {
                        const auto res = QrScanner::scanFromFile(m_preview);
                        if (res.ok) {
                            applyScannedPayload(res.payload);
                        } else if (!res.error.isEmpty()) {
                            Motion::showToast(m_preview->window(), res.error);
                        }
                    }
                });
                noTotpLayout->addWidget(m_noTotpIcon, 0, Qt::AlignVCenter);
                noTotpLayout->addLayout(noTotpCol, 1);
                noTotpLayout->addWidget(m_noTotpSetupBtn, 0, Qt::AlignVCenter);
                m_noTotpRow->hide();
                verificationLayout->addWidget(m_noTotpRow);

                m_dividerBeforePasskey = new HairlineDivider(verificationCard);
                m_dividerBeforePasskey->hide();
                verificationLayout->addWidget(m_dividerBeforePasskey);

                m_passkeyRow = new QWidget(verificationCard);
                m_passkeyRow->setObjectName(QStringLiteral("qaflPasskeyRow"));
                m_passkeyRow->setMinimumHeight(Metrics::detailFieldMinHeight());
                auto* passkeyRowLayout = new QHBoxLayout(m_passkeyRow);
                passkeyRowLayout->setContentsMargins(16, 10, 14, 10);
                passkeyRowLayout->setSpacing(12);
                m_passkeyPlate = new PasskeyPlate(m_passkeyRow);
                auto* passkeyCol = new QVBoxLayout;
                passkeyCol->setContentsMargins(0, 0, 0, 0);
                passkeyCol->setSpacing(2);
                m_passkeyTitleLabel = new QLabel(m_passkeyRow);
                m_passkeyTitleLabel->setObjectName(QStringLiteral("qaflPasskeyTitleLabel"));
                m_passkeyTitleLabel->setTextFormat(Qt::PlainText);
                Type::apply(m_passkeyTitleLabel, Type::fieldLabel);
                setColor(m_passkeyTitleLabel, &Tokens::textSecondary, {QPalette::WindowText});
                m_passkeyDetailLabel = new QLabel(m_passkeyRow);
                m_passkeyDetailLabel->setObjectName(QStringLiteral("qaflPasskeyDetailLabel"));
                m_passkeyDetailLabel->setTextFormat(Qt::PlainText);
                m_passkeyDetailLabel->setLayoutDirection(Qt::LeftToRight);
                Type::apply(m_passkeyDetailLabel, Type::fieldValue);
                setColor(m_passkeyDetailLabel, &Tokens::textPrimary, {QPalette::WindowText});
                m_passkeySubtitleLabel = new QLabel(m_passkeyRow);
                m_passkeySubtitleLabel->setObjectName(QStringLiteral("qaflPasskeySubtitleLabel"));
                m_passkeySubtitleLabel->setTextFormat(Qt::PlainText);
                m_passkeySubtitleLabel->setWordWrap(true);
                Type::apply(m_passkeySubtitleLabel, Type::caption);
                setColor(m_passkeySubtitleLabel, &Tokens::textSecondary, {QPalette::WindowText});
                passkeyCol->addWidget(m_passkeyTitleLabel);
                passkeyCol->addWidget(m_passkeyDetailLabel);
                passkeyCol->addWidget(m_passkeySubtitleLabel);
                m_passkeyBadge = new PasskeyBadge(m_passkeyRow);
                setColor(m_passkeyBadge, &Tokens::successText, {QPalette::WindowText});
                passkeyRowLayout->addWidget(m_passkeyPlate, 0, Qt::AlignVCenter);
                passkeyRowLayout->addLayout(passkeyCol, 1);
                passkeyRowLayout->addWidget(m_passkeyBadge, 0, Qt::AlignVCenter);
                m_passkeyRow->hide();
                verificationLayout->addWidget(m_passkeyRow);

                m_linkedLoginPill = new QPushButton(m_cardsContainer);
                m_linkedLoginPill->setObjectName(QStringLiteral("qaflLinkedLoginPill"));
                m_linkedLoginPill->setProperty("qaflSoftButton", true);
                m_linkedLoginPill->setAutoDefault(false);
                m_linkedLoginPill->setCursor(Qt::PointingHandCursor);
                Type::apply(m_linkedLoginPill, Type::captionStrong);
                m_linkedLoginPill->setVisible(false);
                m_cardsBody->addWidget(m_linkedLoginPill, 0, Qt::AlignLeading);
                connect(m_linkedLoginPill, &QPushButton::clicked, this, [this] {
                    auto* database = databaseWidget(m_preview);
                    if (!database || !database->database() || m_linkedTargetUuid.isNull()) {
                        return;
                    }
                    if (Entry* target = database->database()->rootGroup()->findEntryByUuid(m_linkedTargetUuid)) {
                        database->entryView()->setCurrentEntry(target);
                    }
                });

                m_recoveryBlock = new QWidget(m_cardsContainer);
                m_recoveryBlock->setObjectName(QStringLiteral("qaflRecoveryBlock"));
                auto* recoveryWrapLayout = new QVBoxLayout(m_recoveryBlock);
                recoveryWrapLayout->setContentsMargins(0, 12, 0, 0);
                recoveryWrapLayout->setSpacing(0);
                auto* recoveryCard = new FieldsCard(m_recoveryBlock);
                recoveryCard->setObjectName(QStringLiteral("qaflRecoveryCard"));
                auto* recoveryCardLayout = new QVBoxLayout(recoveryCard);
                recoveryCardLayout->setContentsMargins(16, 12, 16, 12);
                recoveryCardLayout->setSpacing(8);
                auto* recoveryHeader = new QHBoxLayout;
                recoveryHeader->setContentsMargins(0, 0, 0, 0);
                recoveryHeader->setSpacing(8);
                m_recoveryTitleLabel = new QLabel(recoveryCard);
                m_recoveryTitleLabel->setObjectName(QStringLiteral("qaflRecoveryTitleLabel"));
                m_recoveryTitleLabel->setTextFormat(Qt::PlainText);
                Type::apply(m_recoveryTitleLabel, Type::fieldLabel);
                setColor(m_recoveryTitleLabel, &Tokens::textSecondary, {QPalette::WindowText});
                m_recoveryCountLabel = new QLabel(recoveryCard);
                m_recoveryCountLabel->setObjectName(QStringLiteral("qaflRecoveryCount"));
                m_recoveryCountLabel->setTextFormat(Qt::PlainText);
                Type::apply(m_recoveryCountLabel, Type::captionStrong);
                m_recoveryReveal = new QToolButton(recoveryCard);
                m_recoveryReveal->setObjectName(QStringLiteral("qaflRecoveryReveal"));
                m_recoveryReveal->setCheckable(true);
                m_recoveryReveal->setAutoRaise(true);
                m_recoveryReveal->setFocusPolicy(Qt::TabFocus);
                m_recoveryReveal->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
                m_recoveryReveal->setFixedHeight(26);
                m_recoveryReveal->setIconSize({15, 15});
                Type::apply(m_recoveryReveal, Type::metaText);
                m_recoveryCopyNext = new QToolButton(recoveryCard);
                m_recoveryCopyNext->setObjectName(QStringLiteral("qaflRecoveryCopyNext"));
                m_recoveryCopyNext->setAutoRaise(true);
                m_recoveryCopyNext->setFocusPolicy(Qt::TabFocus);
                m_recoveryCopyNext->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
                m_recoveryCopyNext->setFixedHeight(26);
                m_recoveryCopyNext->setIconSize({15, 15});
                Type::apply(m_recoveryCopyNext, Type::metaText);
                recoveryHeader->addWidget(m_recoveryTitleLabel);
                recoveryHeader->addWidget(m_recoveryCountLabel);
                recoveryHeader->addStretch(1);
                recoveryHeader->addWidget(m_recoveryReveal, 0, Qt::AlignVCenter);
                recoveryHeader->addWidget(m_recoveryCopyNext, 0, Qt::AlignVCenter);
                recoveryCardLayout->addLayout(recoveryHeader);
                m_recoveryListContainer = new QWidget(recoveryCard);
                m_recoveryListLayout = new QVBoxLayout(m_recoveryListContainer);
                m_recoveryListLayout->setContentsMargins(0, 2, 0, 0);
                m_recoveryListLayout->setSpacing(6);
                recoveryCardLayout->addWidget(m_recoveryListContainer);
                recoveryWrapLayout->addWidget(recoveryCard);
                m_recoveryBlock->hide();
                m_cardsBody->addWidget(m_recoveryBlock);

                connect(m_recoveryReveal, &QAbstractButton::toggled, this, [this](bool) {
                    updateRecoveryRevealText();
                    rebuildRecoveryRows();
                });
                connect(m_recoveryCopyNext, &QAbstractButton::clicked, this, [this] {
                    for (const auto& item : m_recoveryItems) {
                        if (!item.used && !item.code.trimmed().isEmpty()) {
                            clipboard()->setText(item.code.trimmed());
                            break;
                        }
                    }
                });

                m_totp = new Cards::TotpPreview(preview,
                                                {ui->entryHorizontalLayout,
                                                 ui->verticalLayout_2,
                                                 ui->entryTotpLabel,
                                                 ui->entryTotpProgress,
                                                 ui->entryTotpButton,
                                                 m_totpRow,
                                                 m_totpCol,
                                                 m_totpActions,
                                                 [this](bool visible) {
                                                     m_totpVisible = visible;
                                                     updateFieldsCardVisibility();
                                                 }},
                                                locked);

                // Collapsible Notes card (open by default when non-empty, header Copy button, auto-sizing body).
                m_notesCard = new CollapsibleCard("qaflNotesCard",
                                                  QStringLiteral("document-edit"),
                                                  EntryPreviewWidget::tr("Notes"),
                                                  m_cardsContainer,
                                                  true);
                auto* copyNotesBtn = new CopyActionButton(m_notesCard);
                copyNotesBtn->setObjectName(QStringLiteral("qaflCopyNotes"));
                copyNotesBtn->setQuietStyle(true);
                copyNotesBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
                copyNotesBtn->setText(EntryPreviewWidget::tr("Copy"));
                copyNotesBtn->setFixedHeight(Metrics::buttonHeightSmall());
                copyNotesBtn->setIconSize({14, 14});
                copyNotesBtn->setIcon(icons()->icon(QStringLiteral("attributes-copy"), true, QColor(current().textSecondary)));
                connect(copyNotesBtn, &QToolButton::clicked, this, [this, copyNotesBtn] {
                    if (!m_entry) {
                        return;
                    }
                    const QString text = m_entry->resolveMultiplePlaceholders(m_entry->notes());
                    if (!text.isEmpty()) {
                        clipboard()->setText(text);
                        copyNotesBtn->setProperty("qaflCopied", true);
                        copyNotesBtn->setText(EntryPreviewWidget::tr("Copied"));
                        copyNotesBtn->setIcon(icons()->icon(QStringLiteral("dialog-ok"), true, QColor(current().success)));
                        QPointer<CopyActionButton> guard(copyNotesBtn);
                        QTimer::singleShot(1400, this, [guard] {
                            if (guard) {
                                guard->setProperty("qaflCopied", false);
                                guard->setText(EntryPreviewWidget::tr("Copy"));
                                guard->setIcon(icons()->icon(QStringLiteral("attributes-copy"),
                                                             true,
                                                             QColor(current().textSecondary)));
                                guard->update();
                            }
                        });
                    }
                });
                m_notesCard->headerActions()->addWidget(copyNotesBtn);
                m_notesBlock = new QWidget(m_notesCard);
                m_notesBlock->setObjectName(QStringLiteral("qaflNotesBlock"));
                m_notesLayout = new QVBoxLayout(m_notesBlock);
                m_notesLayout->setContentsMargins(0, 0, 0, 0);
                m_notesLayout->setSpacing(2);
                m_notesCard->bodyLayout()->addWidget(m_notesBlock);
                m_cardsBody->addWidget(m_notesCard);
                new WidgetObserver(m_notesCard, [this](QEvent::Type event) {
                    if (event == QEvent::Resize || event == QEvent::Show) {
                        updateEntryNotesHeight();
                    }
                });

                const auto syncWrap = [](QWidget* child, QWidget* wrap) {
                    wrap->setVisible(!child->isHidden());
                    new WidgetObserver(child, [child, wrap](QEvent::Type event) {
                        if (event == QEvent::ShowToParent || event == QEvent::HideToParent || event == QEvent::Show
                            || event == QEvent::Hide) {
                            wrap->setVisible(!child->isHidden());
                        }
                    });
                };

                m_safety = new SafetySummary::Section(m_cardsContainer, m_passwordBadgeSlot);
                connect(m_safety, &SafetySummary::Section::rotatePasswordRequested, this, &PreviewCard::startGuidedRotation);
                connect(m_safety, &SafetySummary::Section::moveNoteSecretRequested, this, &PreviewCard::moveDetectedNoteSecret);
                connect(m_safety, &SafetySummary::Section::setupTotpRequested, this, [this] {
                    if (auto* database = databaseWidget(m_preview);
                        database && m_entry && canEditEntries(database) && database->currentSelectedEntry() == m_entry) {
                        database->setupTotp();
                    }
                });
                connect(m_safety, &SafetySummary::Section::historyRequested, this, [this] {
                    if (auto* database = databaseWidget(m_preview);
                        database && m_entry && canEditEntries(database) && !m_entry->historyItems().isEmpty()) {
                        Edit::openFullEditor(database, EditEntryWidget::Page::History);
                    }
                });
                m_attentionWrap = new QWidget(m_cardsContainer);
                m_attentionWrap->setObjectName(QStringLiteral("qaflAttentionWrap"));
                auto* attentionLayout = new QVBoxLayout(m_attentionWrap);
                attentionLayout->setContentsMargins(0, 0, 0, 14);
                attentionLayout->setSpacing(0);
                attentionLayout->addWidget(m_safety->attention());
                syncWrap(m_safety->attention(), m_attentionWrap);
                m_cardsBody->insertWidget(m_cardsBody->indexOf(m_topBar) + 1, m_attentionWrap);

                m_safetyWrap = new QWidget(m_cardsContainer);
                m_safetyWrap->setObjectName(QStringLiteral("qaflSafetyWrap"));
                auto* safetyLayout = new QVBoxLayout(m_safetyWrap);
                safetyLayout->setContentsMargins(4, 14, 4, 0);
                safetyLayout->setSpacing(0);
                safetyLayout->addWidget(m_safety);
                syncWrap(m_safety, m_safetyWrap);
                m_cardsBody->addWidget(m_safetyWrap);

                // Collapsed "Last edited <date>" disclosure expanding Created / Modified / Expires.
                m_timestampsBlock = new QWidget(m_cardsContainer);
                m_timestampsBlock->setObjectName(QStringLiteral("qaflTimestampsBlock"));
                auto* tsLayout = new QVBoxLayout(m_timestampsBlock);
                tsLayout->setContentsMargins(4, 12, 4, 2);
                tsLayout->setSpacing(6);
                m_lastEditedToggle = new DisclosureButton(m_timestampsBlock);
                m_lastEditedToggle->setObjectName(QStringLiteral("qaflLastEditedToggle"));
                tsLayout->addWidget(m_lastEditedToggle, 0, Qt::AlignLeading);

                m_timestampsDetails = new QWidget(m_timestampsBlock);
                m_timestampsDetails->setObjectName(QStringLiteral("qaflTimestampsDetails"));
                m_timestampsGrid = new QGridLayout(m_timestampsDetails);
                m_timestampsGrid->setContentsMargins(20, 0, 0, 0);
                m_timestampsGrid->setHorizontalSpacing(12);
                m_timestampsGrid->setVerticalSpacing(4);
                m_timestampsGrid->setColumnStretch(1, 1);
                m_createdTitleLabel = new QLabel(m_timestampsDetails);
                m_createdTitleLabel->setObjectName(QStringLiteral("qaflCreatedTitleLabel"));
                m_createdTitleLabel->setTextFormat(Qt::PlainText);
                Type::apply(m_createdTitleLabel, Type::fieldLabel);
                setColor(m_createdTitleLabel, &Tokens::textSecondary, {QPalette::WindowText});
                m_createdValueLabel = new QLabel(m_timestampsDetails);
                m_createdValueLabel->setObjectName(QStringLiteral("qaflCreatedLabel"));
                m_createdValueLabel->setTextFormat(Qt::PlainText);
                Type::apply(m_createdValueLabel, Type::metaText);
                setColor(m_createdValueLabel, &Tokens::textSecondary, {QPalette::WindowText});
                m_modifiedTitleLabel = new QLabel(m_timestampsDetails);
                m_modifiedTitleLabel->setObjectName(QStringLiteral("qaflModifiedTitleLabel"));
                m_modifiedTitleLabel->setTextFormat(Qt::PlainText);
                Type::apply(m_modifiedTitleLabel, Type::fieldLabel);
                setColor(m_modifiedTitleLabel, &Tokens::textSecondary, {QPalette::WindowText});
                m_modifiedValueLabel = new QLabel(m_timestampsDetails);
                m_modifiedValueLabel->setObjectName(QStringLiteral("qaflModifiedLabel"));
                m_modifiedValueLabel->setTextFormat(Qt::PlainText);
                Type::apply(m_modifiedValueLabel, Type::metaText);
                setColor(m_modifiedValueLabel, &Tokens::textSecondary, {QPalette::WindowText});
                m_timestampsGrid->addWidget(m_createdTitleLabel, 0, 0);
                m_timestampsGrid->addWidget(m_createdValueLabel, 0, 1);
                m_timestampsGrid->addWidget(m_modifiedTitleLabel, 1, 0);
                m_timestampsGrid->addWidget(m_modifiedValueLabel, 1, 1);
                m_timestampsDetails->hide();
                tsLayout->addWidget(m_timestampsDetails);
                connect(m_lastEditedToggle, &QToolButton::toggled, this, [this](bool expanded) {
                    m_timestampsDetails->setVisible(expanded);
                    refreshTimestamps();
                });
                m_cardsBody->addWidget(m_timestampsBlock);

                // Collapsible Attachments card (clean rows + Save as… + Add file).
                m_attachmentsCard = new CollapsibleCard("qaflAttachmentsCard",
                                                        QStringLiteral("paperclip"),
                                                        EntryPreviewWidget::tr("Attachments"),
                                                        m_cardsContainer,
                                                        true);
                m_attachmentsBlock = new QWidget(m_attachmentsCard);
                m_attachmentsBlock->setObjectName(QStringLiteral("qaflAttachmentsBlock"));
                m_attachmentsLayout = new QVBoxLayout(m_attachmentsBlock);
                m_attachmentsLayout->setContentsMargins(0, 0, 0, 0);
                m_attachmentsLayout->setSpacing(6);
                m_attachmentsRowsHost = new QWidget(m_attachmentsBlock);
                m_attachmentsRowsLayout = new QVBoxLayout(m_attachmentsRowsHost);
                m_attachmentsRowsLayout->setContentsMargins(0, 0, 0, 0);
                m_attachmentsRowsLayout->setSpacing(6);
                m_attachmentsLayout->addWidget(m_attachmentsRowsHost);
                m_addAttachmentBtn = new QPushButton(EntryPreviewWidget::tr("+ Add file"), m_attachmentsCard);
                m_addAttachmentBtn->setObjectName(QStringLiteral("qaflAddAttachmentButton"));
                m_addAttachmentBtn->setProperty("qaflSecondaryButton", true);
                m_addAttachmentBtn->setAutoDefault(false);
                m_addAttachmentBtn->setFixedHeight(Metrics::buttonHeightSmall());
                Type::apply(m_addAttachmentBtn, Type::captionStrong);
                connect(m_addAttachmentBtn, &QPushButton::clicked, this, [this] {
                    if (auto* database = databaseWidget(m_preview); database && m_entry && canEditEntry(m_preview, m_entry)) {
                        Edit::openFullEditor(database, EditEntryWidget::Page::Advanced);
                    }
                });
                m_attachmentsCard->headerActions()->addWidget(m_addAttachmentBtn);
                m_attachmentsCard->bodyLayout()->addWidget(m_attachmentsBlock);
                m_attachmentsCard->hide();
                m_cardsBody->addWidget(m_attachmentsCard);

                // Collapsible Item History card (inline timeline + Restore this version).
                m_historyCard = new CollapsibleCard("qaflHistoryCard",
                                                    QStringLiteral("view-history"),
                                                    EntryPreviewWidget::tr("Item history"),
                                                    m_cardsContainer,
                                                    false);
                m_historyListHost = new QWidget(m_historyCard);
                m_historyListLayout = new QVBoxLayout(m_historyListHost);
                m_historyListLayout->setContentsMargins(0, 0, 0, 0);
                m_historyListLayout->setSpacing(8);
                m_historyCard->bodyLayout()->addWidget(m_historyListHost);
                m_historyCard->hide();
                m_cardsBody->addWidget(m_historyCard);

                // Collapsible Advanced Item Properties card (collapsed by default unless unhandled custom fields exist).
                m_advancedCard = new CollapsibleCard("qaflAdvancedCard",
                                                     QStringLiteral("hammer-wrench"),
                                                     EntryPreviewWidget::tr("Advanced item properties"),
                                                     m_cardsContainer,
                                                     false);
                m_attributesBlock = new QWidget(m_advancedCard);
                m_attributesBlock->setObjectName(QStringLiteral("qaflAttributesBlock"));
                m_attributesLayout = new QVBoxLayout(m_attributesBlock);
                m_attributesLayout->setContentsMargins(0, 0, 0, 0);
                m_attributesLayout->setSpacing(4);
                m_attributesBlock->hide();
                m_advancedCard->bodyLayout()->addWidget(m_attributesBlock);

                m_autotypeBlock = new QWidget(m_advancedCard);
                m_autotypeBlock->setObjectName(QStringLiteral("qaflAutotypeBlock"));
                m_autotypeLayout = new QVBoxLayout(m_autotypeBlock);
                m_autotypeLayout->setContentsMargins(0, 4, 0, 0);
                m_autotypeLayout->setSpacing(4);
                m_autotypeBlock->hide();
                m_advancedCard->bodyLayout()->addWidget(m_autotypeBlock);

                auto* advancedActionsRow = new QHBoxLayout;
                advancedActionsRow->setContentsMargins(0, 4, 0, 0);
                advancedActionsRow->setSpacing(8);
                m_changeLogoBtn = new QPushButton(EntryPreviewWidget::tr("Change logo…"), m_advancedCard);
                m_changeLogoBtn->setObjectName(QStringLiteral("qaflChangeLogoButton"));
                m_changeLogoBtn->setProperty("qaflSecondaryButton", true);
                m_changeLogoBtn->setAutoDefault(false);
                m_changeLogoBtn->setFixedHeight(Metrics::buttonHeightSmall());
                Type::apply(m_changeLogoBtn, Type::captionStrong);
                connect(m_changeLogoBtn, &QPushButton::clicked, this, [this] {
                    if (auto* database = databaseWidget(m_preview); database && m_entry && canEditEntry(m_preview, m_entry)) {
                        Edit::openFullEditor(database, EditEntryWidget::Page::Icon);
                    }
                });
                m_openClassicBtn = new QPushButton(EntryPreviewWidget::tr("Open in classic editor"), m_advancedCard);
                m_openClassicBtn->setObjectName(QStringLiteral("qaflOpenClassicEditorButton"));
                m_openClassicBtn->setProperty("qaflSecondaryButton", true);
                m_openClassicBtn->setAutoDefault(false);
                m_openClassicBtn->setFixedHeight(Metrics::buttonHeightSmall());
                Type::apply(m_openClassicBtn, Type::captionStrong);
                connect(m_openClassicBtn, &QPushButton::clicked, this, [this] {
                    if (auto* database = databaseWidget(m_preview); database && m_entry && canEditEntry(m_preview, m_entry)) {
                        Edit::openFullEditor(database, EditEntryWidget::Page::Main);
                    }
                });
                advancedActionsRow->addWidget(m_changeLogoBtn, 0);
                advancedActionsRow->addWidget(m_openClassicBtn, 0);
                advancedActionsRow->addStretch(1);
                m_advancedCard->bodyLayout()->addLayout(advancedActionsRow);
                m_cardsBody->addWidget(m_advancedCard);

                // Clean footer meta line ("Edited <date> · Logo: <source>").
                m_footerMetaLabel = new QLabel(m_cardsContainer);
                m_footerMetaLabel->setObjectName(QStringLiteral("qaflFooterMeta"));
                m_footerMetaLabel->setTextFormat(Qt::PlainText);
                m_footerMetaLabel->setContentsMargins(4, 6, 4, 0);
                Type::apply(m_footerMetaLabel, Type::caption);
                setColor(m_footerMetaLabel, &Tokens::textSecondary, {QPalette::WindowText});
                m_cardsBody->addWidget(m_footerMetaLabel);

                for (auto* btn : {m_ui->togglePasswordButton, m_largeTypePassword, m_copyPassword, m_copyUsername, m_copyUrl}) {
                    if (btn) {
                        Type::apply(btn, Type::metaText);
                    }
                }

                // Keyboard-first detail navigation (c=copy password, r=reveal, l=large type, e=edit).
                m_cardsContainer->installEventFilter(this);

                const auto refreshDetailMetrics = [this] {
                    const int rowH = Metrics::detailFieldMinHeight();
                    for (auto* row : {m_usernameRow, m_passwordRow, m_websiteBlock, m_totpRow, m_noTotpRow, m_passkeyRow}) {
                        if (row) {
                            row->setMinimumHeight(rowH);
                        }
                    }
                    updatePasswordActionChips();
                };
                connect(&Settings::changes(), &Settings::Changes::uiZoomChanged, this, refreshDetailMetrics);
                connect(&Settings::changes(), &Settings::Changes::densityChanged, this, refreshDetailMetrics);

                m_cardsBody->addStretch(1);
                m_cardsContainer->hide();

                connect(ui->entryNotesTextEdit, &QTextEdit::textChanged, this, &PreviewCard::updateEntryNotesHeight);
                connect(ui->entryUsernameLabel, &QLineEdit::textChanged, this, [this](const QString& text) {
                    if (m_active) {
                        m_ui->entryUsernameLabel->setLayoutDirection(hasRtl(text) ? Qt::RightToLeft : Qt::LeftToRight);
                    }
                });
                connect(ui->entryTabWidget, &QTabWidget::currentChanged, this, [this](int index) {
                    if (m_active && index != 0) {
                        m_ui->entryTabWidget->setCurrentIndex(0);
                    }
                });
                m_attributesTable = ui->entryAttributesTable;
                if (auto* attrModel = ui->entryAttributesTable->model()) {
                    const auto syncRows = [this] { syncAttributesDeduplication(); };
                    connect(attrModel, &QAbstractItemModel::modelReset, this, syncRows, Qt::QueuedConnection);
                    connect(attrModel, &QAbstractItemModel::rowsInserted, this, syncRows, Qt::QueuedConnection);
                    connect(attrModel, &QAbstractItemModel::rowsRemoved, this, syncRows, Qt::QueuedConnection);
                    connect(attrModel, &QAbstractItemModel::dataChanged, this, syncRows, Qt::QueuedConnection);
                }
                preview->installEventFilter(this);
                installThemeRefresh(preview, [this] {
                    applyColors();
                    if (isActive()) {
                        refreshStaticIcons();
                        if (m_entry && m_ui->togglePasswordButton->isChecked()) {
                            QMetaObject::invokeMethod(m_preview, "setPasswordVisible", Q_ARG(bool, true));
                        }
                    }
                    m_preview->update();
                });
                refreshStaticText();
                refreshStaticIcons();
            }

            QWidget* editorHost() const
            {
                return m_ui->pageEntry;
            }

            void prepareForCreateEditor()
            {
                clearSecrets();
                m_previewWasHidden = m_preview->isHidden();
                m_ui->stackedWidget->setCurrentWidget(m_ui->pageEntry);
            }

            void showEditor(QWidget* editor)
            {
                if (editor) {
                    m_previewWasHidden = m_preview->isHidden();
                    m_ui->verticalLayout_3->addWidget(editor, 1);
                    m_preview->show();
                } else {
                    if (m_editor) {
                        m_ui->verticalLayout_3->removeWidget(m_editor);
                    }
                    m_preview->setVisible(!m_previewWasHidden);
                    // Closing the inline editor must not strand focus on the removed
                    // editor or deactivate the main window; hand focus back to the
                    // entry view so shortcuts (e.g. Ctrl+K) keep working.
                    if (auto* database = databaseWidget(m_preview)) {
                        if (auto* view = database->entryView()) {
                            m_preview->window()->activateWindow();
                            view->setFocus(Qt::OtherFocusReason);
                        }
                    }
                }
                m_editor = editor;
                syncHeaderActions(m_entry);
                m_ui->entryTabWidget->setVisible(!editor);
                if (editor) {
                    closeGuidedRotation();
                    maskPassword();
                    if (m_typeCards) {
                        m_typeCards->clearSecrets();
                    }
                    editor->show();
                }
            }

            void clearSecrets()
            {
                closeGuidedRotation();
                if (m_clipboardCountdown) {
                    m_clipboardCountdown->clearCountdown();
                }
                m_totp->setEntry(nullptr);
                m_passkeyVisible = false;
                m_passkeyDetailLabel->clear();
                m_passkeyRow->hide();
                m_dividerBeforePasskey->hide();
                clearRecoveryState();
                m_linkedTargetUuid = QUuid();
                if (m_linkedLoginPill) {
                    m_linkedLoginPill->setText({});
                    m_linkedLoginPill->hide();
                }
                if (m_typeCards) {
                    m_typeCards->clearSecrets();
                }
                m_handledAttributes.clear();
                m_title.clear();
                m_fullTitle.clear();
                m_path.clear();
                m_pathParts.clear();
                m_groupPath->setRawText({});
                m_ui->entryTitleLabel->setRawText({});
            }

            void setEntry(const Entry* entry)
            {
                if (m_rotationBar && m_rotationBar->entry() != entry) {
                    closeGuidedRotation();
                }
                if (m_editor) {
                    maskPassword();
                }
                m_fill->setEntry(entry);
                if (m_recoveryReveal) {
                    const QSignalBlocker blocked(m_recoveryReveal);
                    m_recoveryReveal->setChecked(false);
                }
                refreshFavoriteButton(m_preview, m_favorite, entry);
                syncHeaderActions(entry);
                refreshCopyButton(m_copyUsername, m_ui->entryUsernameLabel, !entry->username().isEmpty());
                refreshCopyButton(m_copyPassword, m_ui->entryPasswordLabel, !entry->password().isEmpty());
                refreshCopyButton(m_copyUrl, m_ui->entryUrlLabel, !entry->url().isEmpty());
                m_largeTypePassword->setVisible(m_active && entry && !entry->password().isEmpty());
                updatePasswordActionChips();
                m_totp->setEntry(entry);
                m_safety->setEntry(entry);
                if (m_active) {
                    refreshCardsSections(entry);
                }
            }

            void apply(bool cards)
            {
                if (cards == m_active) {
                    return;
                }
                m_active = cards;
                m_preview->setMinimumWidth(cards ? Settings::MinimumCardWidth : 0);
                m_preview->setAutoFillBackground(true);
                m_ui->verticalLayout_7->setContentsMargins(0, 0, 0, 0);
                m_ui->pageEntry->layout()->setContentsMargins(cards ? QMargins() : QMargins(16, 16, 16, 16));
                m_ui->entryGeneralTab->layout()->setContentsMargins(cards ? QMargins() : QMargins(8, 4, 8, 0));
                m_ui->entryTabWidget->setDocumentMode(cards);
                m_ui->entryTabWidget->tabBar()->setVisible(!cards);
                m_ui->entryTabWidget->setFocusProxy(cards ? nullptr : m_ui->entryTabWidget->tabBar());
                if (cards) {
                    m_ui->entryTabWidget->setCurrentIndex(0);
                }
                m_ui->groupTabWidget->setDocumentMode(cards);
                m_ui->entryIcon->setFixedSize(cards ? IconTheme::DetailTileSize : 24,
                                              cards ? IconTheme::DetailTileSize : 24);
                m_ui->groupIcon->setFixedSize(cards ? 32 : 24, cards ? 32 : 24);

                m_fill->setCardsMode(cards);
                m_fill->setEntry(m_entry);
                m_favorite->setFocusPolicy(Qt::TabFocus);
                m_favorite->setFixedSize(cards ? 28 : 24, cards ? 28 : 24);
                m_favorite->setIconSize(cards ? QSize(17, 17) : QSize(16, 16));

                for (auto* button : {m_copyUsername,
                                     m_copyPassword,
                                     m_copyUrl,
                                     m_ui->togglePasswordButton,
                                     m_ui->toggleUsernameButton,
                                     m_ui->toggleEntryNotesButton}) {
                    button->setAutoRaise(true);
                    button->setFocusPolicy(Qt::TabFocus);
                    button->setFixedSize(cards ? 28 : 24, cards ? 28 : 24);
                    button->setIconSize({16, 16});
                    if (button == m_ui->toggleUsernameButton || button == m_ui->toggleEntryNotesButton) {
                        button->setProperty("qaflGhostToggle", cards);
                    }
                }
                if (!cards) {
                    for (auto* button : {m_ui->togglePasswordButton, m_largeTypePassword, m_copyPassword}) {
                        button->setToolButtonStyle(Qt::ToolButtonIconOnly);
                        button->setText({});
                        button->setFixedSize(24, 24);
                    }
                }
                m_ui->entryTotpButton->setFocusPolicy(Qt::TabFocus);

                if (cards) {
                    // Move header widgets into top bar and title block.
                    m_ui->entryHorizontalLayout->removeWidget(m_fill);
                    m_ui->entryHorizontalLayout->removeWidget(m_favorite);
                    m_ui->entryCloseButton->hide();
                    m_topBarActions->insertWidget(0, m_fill, 0, Qt::AlignVCenter);
                    m_trailingActions->addWidget(m_favorite, 0, Qt::AlignVCenter);
                    m_trailingActions->addWidget(m_more, 0, Qt::AlignVCenter);

                    m_ui->horizontalLayout->removeWidget(m_ui->entryIcon);
                    m_ui->horizontalLayout->removeWidget(m_ui->entryTitleLabel);
                    m_ui->entryTitleLabel->setMinimumWidth(0);
                    m_titleLayout->insertWidget(0, m_ui->entryIcon, 0, Qt::AlignTop);
                    m_heroText->insertWidget(0, m_ui->entryTitleLabel);

                    // Capture upstream grids and place fields into Cards containers.
                    m_entryGrid.capture(m_ui->gridLayout);
                    m_advancedGrid.capture(m_ui->gridLayout_1);
                    m_autotypeGrid.capture(m_ui->gridLayout_3);
                    m_ui->verticalLayout_4->removeWidget(m_ui->entryAutotypeTree);
                    m_ui->gridLayout->setRowStretch(3, 0);

                    m_ui->horizontalLayout_6->removeWidget(m_ui->toggleUsernameButton);
                    m_ui->horizontalLayout_6->removeWidget(m_ui->entryUsernameLabel);
                    m_ui->horizontalLayout_6->removeWidget(m_copyUsername);
                    m_usernameCol->addWidget(m_ui->entryUsernameTitleLabel);
                    m_usernameCol->addWidget(m_ui->entryUsernameLabel);
                    m_usernameActions->addWidget(m_ui->toggleUsernameButton, 0, Qt::AlignVCenter);
                    m_usernameActions->addWidget(m_copyUsername, 0, Qt::AlignVCenter);

                    m_ui->horizontalLayout_7->removeWidget(m_ui->togglePasswordButton);
                    m_ui->horizontalLayout_7->removeWidget(m_ui->passwordScrollArea);
                    m_ui->horizontalLayout_7->removeWidget(m_copyPassword);
                    m_passwordHeaderRow->insertWidget(0, m_ui->entryPasswordTitleLabel);
                    m_passwordCol->addLayout(m_passwordHeaderRow);
                    m_passwordCol->addWidget(m_ui->passwordScrollArea);
                    m_passwordActions->addWidget(m_ui->togglePasswordButton, 0, Qt::AlignVCenter);
                    m_passwordActions->addWidget(m_largeTypePassword, 0, Qt::AlignVCenter);
                    m_passwordActions->addWidget(m_copyPassword, 0, Qt::AlignVCenter);
                    m_largeTypePassword->setVisible(m_entry && !m_entry->password().isEmpty());
                    m_clipboardCountdown->setActive(true);

                    m_websiteLayout->addWidget(m_ui->entryUrlTitleLabel);
                    m_websiteLayout->addLayout(m_urlRow);

                    repositionValue(m_ui->horizontalLayout_3, m_ui->entryNotesTextEdit, true);
                    m_notesLayout->addWidget(m_ui->entryNotesTitleLabel);
                    m_ui->entryNotesTitleLabel->hide();
                    m_notesLayout->addLayout(m_ui->horizontalLayout_3);

                    m_tagsLayout->addWidget(m_ui->entryTagsTitleLabel);
                    m_ui->entryTagsTitleLabel->hide();
                    m_tagsLayout->addWidget(m_ui->entryTagsList);

                    m_timestampsGrid->addWidget(m_ui->entryExpirationTitleLabel, 2, 0);
                    m_timestampsGrid->addWidget(m_ui->entryExpirationLabel, 2, 1);

                    m_attributesLayout->addWidget(m_ui->attributesTitleLabel);
                    m_attributesLayout->addWidget(m_ui->entryAttributesTable);
                    m_attachmentsLayout->addWidget(m_ui->attachmentsTitleLabel);
                    m_attachmentsLayout->addWidget(m_ui->entryAttachmentsWidget);
                    m_autotypeLayout->addWidget(m_ui->entrySequenceTitleLabel);
                    m_autotypeLayout->addWidget(m_ui->entrySequenceLabel);
                    m_autotypeLayout->addWidget(m_ui->entryAutotypeTree);

                    m_ui->gridLayout->addWidget(m_cardsContainer, 0, 0, 1, m_ui->gridLayout->columnCount());
                    m_cardsContainer->show();

                    m_totp->setActive(true);
                    m_safety->setAvailable(true);
                    m_ui->entryUsernameLabel->setTextMargins(0, 0, 0, 0);
                    m_ui->entryAttributesTable->setMaximumHeight(160);
                    m_ui->entryAttachmentsWidget->setMaximumHeight(160);
                    m_ui->entryAutotypeTree->setMaximumHeight(120);
                } else {
                    closeGuidedRotation();
                    m_clipboardCountdown->setActive(false);
                    m_largeTypePassword->hide();
                    m_safety->setAvailable(false);
                    m_totp->setActive(false);
                    if (m_typeCards) {
                        m_typeCards->clearSecrets();
                        m_typeCards->hide();
                    }
                    m_handledAttributes.clear();
                    syncAttributesDeduplication();
                    m_showUsernameRow = true;
                    m_showPasswordRow = true;
                    m_showWebsiteRow = false;
                    m_totpVisible = false;
                    updateFieldsCardVisibility();

                    // Restore widgets back to original Designer layouts.
                    m_ui->gridLayout->removeWidget(m_cardsContainer);
                    m_cardsContainer->hide();

                    m_usernameCol->removeWidget(m_ui->entryUsernameTitleLabel);
                    m_usernameCol->removeWidget(m_ui->entryUsernameLabel);
                    m_usernameActions->removeWidget(m_ui->toggleUsernameButton);
                    m_usernameActions->removeWidget(m_copyUsername);
                    m_ui->horizontalLayout_6->addWidget(m_ui->toggleUsernameButton);
                    m_ui->horizontalLayout_6->addWidget(m_ui->entryUsernameLabel);
                    m_ui->horizontalLayout_6->addWidget(m_copyUsername);

                    m_passwordHeaderRow->removeWidget(m_ui->entryPasswordTitleLabel);
                    m_passwordCol->removeItem(m_passwordHeaderRow);
                    m_passwordCol->removeWidget(m_ui->passwordScrollArea);
                    m_passwordActions->removeWidget(m_ui->togglePasswordButton);
                    m_passwordActions->removeWidget(m_largeTypePassword);
                    m_passwordActions->removeWidget(m_copyPassword);
                    m_ui->horizontalLayout_7->addWidget(m_ui->togglePasswordButton);
                    m_ui->horizontalLayout_7->addWidget(m_ui->passwordScrollArea);
                    m_ui->horizontalLayout_7->addWidget(m_copyPassword);

                    m_websiteLayout->removeWidget(m_ui->entryUrlTitleLabel);
                    m_websiteLayout->removeItem(m_urlRow);
                    m_urlRow->setParent(nullptr);
                    m_notesLayout->removeWidget(m_ui->entryNotesTitleLabel);
                    m_ui->entryNotesTitleLabel->show();
                    m_notesLayout->removeItem(m_ui->horizontalLayout_3);
                    m_ui->horizontalLayout_3->setParent(nullptr);
                    repositionValue(m_ui->horizontalLayout_3, m_ui->entryNotesTextEdit, false);
                    m_tagsLayout->removeWidget(m_ui->entryTagsTitleLabel);
                    m_tagsLayout->removeWidget(m_ui->entryTagsList);
                    m_timestampsGrid->removeWidget(m_ui->entryExpirationTitleLabel);
                    m_timestampsGrid->removeWidget(m_ui->entryExpirationLabel);

                    m_attributesLayout->removeWidget(m_ui->attributesTitleLabel);
                    m_attributesLayout->removeWidget(m_ui->entryAttributesTable);
                    m_attachmentsLayout->removeWidget(m_ui->attachmentsTitleLabel);
                    m_attachmentsLayout->removeWidget(m_ui->entryAttachmentsWidget);
                    m_autotypeLayout->removeWidget(m_ui->entrySequenceTitleLabel);
                    m_autotypeLayout->removeWidget(m_ui->entrySequenceLabel);
                    m_autotypeLayout->removeWidget(m_ui->entryAutotypeTree);

                    m_ui->entryAttributesTable->setMaximumHeight(QWIDGETSIZE_MAX);
                    m_ui->entryAttachmentsWidget->setMaximumHeight(QWIDGETSIZE_MAX);
                    m_ui->entryAttachmentsWidget->show();
                    m_ui->attachmentsTitleLabel->show();
                    m_ui->entryAutotypeTree->setMaximumHeight(QWIDGETSIZE_MAX);

                    m_entryGrid.restore();
                    m_advancedGrid.restore();
                    m_autotypeGrid.restore();
                    m_ui->verticalLayout_4->addWidget(m_ui->entryAutotypeTree);
                    m_ui->entryAutotypeTree->show();
                    m_ui->gridLayout->setRowStretch(3, 1);

                    m_topBar->hide();
                    m_groupPath->hide();
                    m_folderIcon->hide();
                    m_favorite->show();
                    m_trailingActions->removeWidget(m_favorite);
                    m_topBarActions->removeWidget(m_fill);
                    m_trailingActions->removeWidget(m_more);
                    m_titleLayout->removeWidget(m_ui->entryIcon);
                    m_heroText->removeWidget(m_ui->entryTitleLabel);
                    m_ui->horizontalLayout->addWidget(m_ui->entryIcon);
                    m_ui->horizontalLayout->addWidget(m_ui->entryTitleLabel);
                    m_ui->entryHorizontalLayout->insertWidget(
                        m_ui->entryHorizontalLayout->indexOf(m_ui->entryCloseButton), m_fill);
                    m_ui->entryHorizontalLayout->insertWidget(
                        m_ui->entryHorizontalLayout->indexOf(m_ui->entryCloseButton), m_favorite);
                    m_ui->entryCloseButton->show();
                }

                repositionValue(m_ui->horizontalLayout_4, m_ui->groupNotesTextEdit, cards);
                if (cards) {
                    m_groupFields.stack();
                } else {
                    m_groupFields.unstack();
                }

                setScrollable(m_ui->verticalLayout_5, m_ui->entryGeneralWidget, m_entryScroll, cards);
                setScrollable(m_ui->verticalLayout_8, m_ui->groupGeneralWidget, m_groupScroll, cards);
                syncHeaderActions(m_entry);
                applyTypography(cards);
                applyColors();
                refreshStaticText();
                if (cards && m_entry) {
                    refreshCardsSections(m_entry);
                }
                updateEntryNotesHeight();
                m_ui->groupNotesTextEdit->setMaximumHeight(cards ? 128 : QWIDGETSIZE_MAX);
                updateHeading();
                alignText();
                m_preview->update();
            }

            void setTitle(const QString& title, const QString& fullTitle, const Group* group)
            {
                m_title = title.isEmpty() ? fullTitle : title;
                m_fullTitle = fullTitle;
                m_pathParts = (group && !title.isEmpty()) ? group->hierarchy() : QStringList{};
                refreshBreadcrumb();
                updateHeading();
            }

            void refreshBreadcrumb()
            {
                m_path = formatBreadcrumb(m_pathParts, m_preview->isRightToLeft());
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (watched == m_cardsContainer && m_active && event->type() == QEvent::KeyPress) {
                    const auto* key = static_cast<QKeyEvent*>(event);
                    if (key->modifiers() == Qt::NoModifier) {
                        if (key->key() == Qt::Key_C && m_copyPassword && m_copyPassword->isVisible()) {
                            m_copyPassword->click();
                            return true;
                        }
                        if (key->key() == Qt::Key_R && m_ui->togglePasswordButton->isVisible()) {
                            m_ui->togglePasswordButton->click();
                            return true;
                        }
                        if (key->key() == Qt::Key_L && m_largeTypePassword && m_largeTypePassword->isVisible()) {
                            m_largeTypePassword->click();
                            return true;
                        }
                        if (key->key() == Qt::Key_E && m_edit && m_edit->isVisible()) {
                            m_edit->click();
                            return true;
                        }
                    }
                }
                switch (event->type()) {
                case QEvent::LayoutDirectionChange:
                    if (m_active) {
                        refreshBreadcrumb();
                        updateHeading();
                        alignText();
                        m_lastEditedToggle->update();
                    }
                    break;
                case QEvent::StyleChange:
                case QEvent::ThemeChange:
                    applyColors();
                    refreshStaticIcons();
                    if (m_entry && m_ui->togglePasswordButton->isChecked()) {
                        QMetaObject::invokeMethod(m_preview, "setPasswordVisible", Q_ARG(bool, true));
                    }
                    break;
                case QEvent::LanguageChange:
                    refreshStaticText();
                    refreshTimestamps();
                    updateHeading();
                    break;
                default:
                    break;
                }
                return false;
            }

        private:
            void syncHeaderActions(const Entry* entry)
            {
                if (!entry && m_preview) {
                    if (const auto* db = databaseWidget(m_preview); db && db->numberOfSelectedEntries() == 1) {
                        entry = db->currentSelectedEntry();
                    }
                }
                const bool hasActions = m_active && isActive() && entry;
                const bool recycled = hasActions && entry->isRecycled();
                m_fill->setEntry(entry);
                m_topBar->setVisible(hasActions && !m_editor);
                m_openSite->setVisible(hasActions && !recycled && !entry->url().isEmpty()
                                       && databaseWidget(m_preview));
                m_edit->setVisible(hasActions && canEditEntry(m_preview, entry));
                m_more->setVisible(hasActions);
                m_restore->setVisible(recycled);
                if (m_active) {
                    m_favorite->setVisible(hasActions && !recycled);
                }
                if (recycled) {
                    const auto* folder = entry->previousParentGroup();
                    const auto label = folder && !folder->isRecycled() && !folder->name().isEmpty()
                                           ? EntryPreviewWidget::tr("Restore to %1").arg(folder->name())
                                           : EntryPreviewWidget::tr("Restore");
                    m_restore->setText(m_restore->fontMetrics().elidedText(label, Qt::ElideRight, 205));
                    m_restore->setAccessibleName(label);
                    m_restore->setToolTip(label);
                }
            }

            void maskPassword()
            {
                if (m_entry) {
                    m_ui->togglePasswordButton->setChecked(false);
                    QMetaObject::invokeMethod(m_preview, "setPasswordVisible", Q_ARG(bool, false));
                }
            }

            void applyTypography(bool cards)
            {
                Type::apply(m_ui->entryTitleLabel, cards ? Type::detailTitle : Type::title);
                Type::apply(m_ui->entryPasswordLabel, cards ? Type::fieldValueMono : Type::mono);
                Type::apply(m_ui->entryUsernameLabel, cards ? Type::fieldValue : Type::body);
                Type::apply(m_ui->entryUrlLabel, cards ? Type::fieldValue : Type::body);
                Type::apply(m_ui->entryExpirationLabel, cards ? Type::metaText : Type::body);
                const auto labelStyle = cards ? Type::fieldLabel : Type::bodyStrong;
                for (QLabel* label : {m_ui->entryUsernameTitleLabel,
                                      m_ui->entryPasswordTitleLabel,
                                      m_ui->entryUrlTitleLabel,
                                      m_ui->entryNotesTitleLabel,
                                      m_ui->entryTagsTitleLabel,
                                      m_ui->entryExpirationTitleLabel,
                                      m_ui->attributesTitleLabel,
                                      m_ui->attachmentsTitleLabel,
                                      m_ui->entrySequenceTitleLabel}) {
                    Type::apply(label, labelStyle);
                }
            }

            void applyColors()
            {
                if (!isActive()) {
                    m_ui->passwordScrollArea->setPalette(QPalette());
                    m_ui->passwordScrollArea->viewport()->setPalette(QPalette());
                    m_lastEditedToggle->setPalette(QPalette());
                    m_ui->entryExpirationLabel->setPalette(QPalette());
                    m_ui->entryAttributesTable->setPalette(QPalette());
                    return;
                }
                const auto colors = current();
                auto passwordPalette = m_ui->passwordScrollArea->palette();
                const QColor fieldBg(m_active ? colors.bgElevated : colors.bgSurface);
                passwordPalette.setColor(QPalette::All, QPalette::Window, fieldBg);
                passwordPalette.setColor(QPalette::All, QPalette::Base, fieldBg);
                m_ui->passwordScrollArea->setPalette(passwordPalette);
                m_ui->passwordScrollArea->viewport()->setPalette(passwordPalette);

                auto togglePalette = m_lastEditedToggle->palette();
                togglePalette.setColor(QPalette::All, QPalette::ButtonText, QColor(colors.textSecondary));
                togglePalette.setColor(QPalette::All, QPalette::WindowText, QColor(colors.textSecondary));
                m_lastEditedToggle->setPalette(togglePalette);

                auto expPalette = m_ui->entryExpirationLabel->palette();
                expPalette.setColor(QPalette::All, QPalette::WindowText,
                                    QColor(m_active ? colors.textSecondary : colors.textPrimary));
                m_ui->entryExpirationLabel->setPalette(expPalette);

                auto tablePalette = m_ui->entryAttributesTable->palette();
                tablePalette.setColor(QPalette::All, QPalette::Base, QColor(colors.bgSurface));
                m_ui->entryAttributesTable->setPalette(tablePalette);
            }

            void startGuidedRotation()
            {
                if (!m_active || !m_entry || m_entry->isRecycled()) {
                    return;
                }
                auto* database = databaseWidget(m_preview);
                if (database && !canEditEntries(database)) {
                    return;
                }
                if (m_rotationBar && m_rotationBar->entry() == m_entry) {
                    m_rotationBar->show();
                    m_rotationWrap->show();
                    if (auto* copyNew = m_rotationBar->findChild<QPushButton*>(QStringLiteral("qaflRotateCopyNew"))) {
                        copyNew->setFocus(Qt::OtherFocusReason);
                    }
                    return;
                }
                closeGuidedRotation();
                m_rotationBar = new Cockpit::GuidedRotationBar(m_rotationWrap, m_entry.data(), database);
                m_rotationLayout->addWidget(m_rotationBar);
                m_rotationBar->show();
                m_rotationWrap->show();
                connect(m_rotationBar, &Cockpit::GuidedRotationBar::finished, this, [this](bool saved) {
                    closeGuidedRotation();
                    if (saved && m_entry) {
                        m_preview->refresh();
                    }
                });
                if (auto* copyNew = m_rotationBar->findChild<QPushButton*>(QStringLiteral("qaflRotateCopyNew"))) {
                    copyNew->setFocus(Qt::OtherFocusReason);
                }
            }

            void closeGuidedRotation()
            {
                if (m_rotationBar) {
                    auto* bar = m_rotationBar.data();
                    if (auto* focused = QApplication::focusWidget();
                        focused && (focused == bar || bar->isAncestorOf(focused))) {
                        if (m_copyPassword && m_copyPassword->isVisible() && m_copyPassword->isEnabled()) {
                            m_copyPassword->setFocus(Qt::OtherFocusReason);
                        } else if (m_edit && m_edit->isVisible() && m_edit->isEnabled()) {
                            m_edit->setFocus(Qt::OtherFocusReason);
                        } else {
                            m_preview->setFocus(Qt::OtherFocusReason);
                        }
                    }
                    m_rotationBar.clear();
                    bar->disconnect(this);
                    bar->wipeAndClose();
                    m_rotationLayout->removeWidget(bar);
                    bar->deleteLater();
                }
                if (m_rotationWrap) {
                    m_rotationWrap->hide();
                }
            }

            void refreshStaticText()
            {
                m_totpTitleLabel->setText(EntryPreviewWidget::tr("One-time code"));
                m_passkeyTitleLabel->setText(EntryPreviewWidget::tr("Passkey"));
                const auto largeTypeText = EntryPreviewWidget::tr("Show in large type");
                m_largeTypePassword->setToolTip(largeTypeText);
                m_largeTypePassword->setAccessibleName(largeTypeText);
                m_createdTitleLabel->setText(EntryPreviewWidget::tr("Created"));
                m_modifiedTitleLabel->setText(EntryPreviewWidget::tr("Last modified"));
                if (m_recoveryTitleLabel) {
                    m_recoveryTitleLabel->setText(EntryPreviewWidget::tr("Recovery codes"));
                }
                if (m_recoveryCopyNext) {
                    const auto copyNextText = EntryPreviewWidget::tr("Copy next");
                    m_recoveryCopyNext->setText(copyNextText);
                    m_recoveryCopyNext->setToolTip(copyNextText);
                }
                updateRecoveryRevealText();
                updatePasswordActionChips();
                m_openSite->setLabel(EntryPreviewWidget::tr("Open site"));
                auto* window = m_preview->window();
                const auto* editAction = window->findChild<QAction*>(QStringLiteral("actionEntryEdit"));
                m_edit->setLabel(EntryPreviewWidget::tr("Edit"), editAction ? editAction->shortcut() : QKeySequence());
                const auto moreText = EntryPreviewWidget::tr("More actions");
                m_more->setToolTip(moreText);
                m_more->setAccessibleName(moreText);
                m_passkeyBadge->setText(EntryPreviewWidget::tr("Site-bound"));
                if (m_noTotpTitle) {
                    m_noTotpTitle->setText(EntryPreviewWidget::tr("No verification code saved"));
                    m_noTotpSubtitle->setText(
                        EntryPreviewWidget::tr("Add a one-time code to sign in faster and protect this account."));
                    m_noTotpSetupBtn->setText(EntryPreviewWidget::tr("Set up code"));
                }
                if (m_notesCard) {
                    m_notesCard->setTitle(EntryPreviewWidget::tr("Notes"));
                }
                if (m_attachmentsCard) {
                    m_attachmentsCard->setTitle(EntryPreviewWidget::tr("Attachments"));
                    if (m_addAttachmentBtn) {
                        m_addAttachmentBtn->setText(EntryPreviewWidget::tr("+ Add file"));
                    }
                }
                if (m_historyCard) {
                    m_historyCard->setTitle(EntryPreviewWidget::tr("Item history"));
                }
                if (m_advancedCard) {
                    m_advancedCard->setTitle(EntryPreviewWidget::tr("Advanced item properties"));
                    if (m_changeLogoBtn) {
                        m_changeLogoBtn->setText(EntryPreviewWidget::tr("Change logo…"));
                    }
                    if (m_openClassicBtn) {
                        m_openClassicBtn->setText(EntryPreviewWidget::tr("Open in classic editor"));
                    }
                }
                m_ui->entryUrlTitleLabel->setText(m_active ? EntryPreviewWidget::tr("Website") : m_originalUrlTitle);
            }

            void refreshStaticIcons()
            {
                const auto colors = current();
                m_folderIcon->setPixmap(
                    icons()->icon(QStringLiteral("document-open"), true, QColor(colors.textPlaceholder))
                        .pixmap(m_folderIcon->size(), m_folderIcon->devicePixelRatioF()));
                m_largeTypePassword->setIcon(
                    icons()->icon(QStringLiteral("monitor"), true, QColor(colors.textSecondary)));
                if (m_passkeyPlate) {
                    m_passkeyPlate->update();
                }
                if (m_noTotpIcon) {
                    m_noTotpIcon->setPixmap(
                        icons()->icon(QStringLiteral("totp"), true, QColor(colors.info))
                            .pixmap(m_noTotpIcon->size(), m_noTotpIcon->devicePixelRatioF()));
                }
                if (m_recoveryReveal) {
                    m_recoveryReveal->setIcon(
                        icons()->icon(QStringLiteral("password-show"), true, QColor(colors.textSecondary)));
                }
                if (m_recoveryCopyNext) {
                    m_recoveryCopyNext->setIcon(
                        icons()->icon(QStringLiteral("attributes-copy"), true, QColor(colors.textSecondary)));
                }
                if (m_linkedLoginPill) {
                    m_linkedLoginPill->setIcon(
                        icons()->icon(QStringLiteral("entry-clone"), true, QColor(colors.accent)));
                }
            }

            void updateFieldsCardVisibility()
            {
                if (!m_fieldsCard) {
                    return;
                }
                m_usernameRow->setVisible(m_showUsernameRow);
                m_passwordRow->setVisible(m_showPasswordRow);
                m_websiteBlock->setVisible(m_showWebsiteRow);
                m_dividerAfterUsername->setVisible(m_showUsernameRow && m_showPasswordRow);
                m_dividerBeforeWebsite->setVisible(m_showWebsiteRow && (m_showUsernameRow || m_showPasswordRow));
                const bool showNoTotp = m_showNoTotpRow && !m_totpVisible;
                if (m_noTotpRow) {
                    m_noTotpRow->setVisible(showNoTotp);
                }
                m_dividerBeforePasskey->setVisible(m_passkeyVisible && (m_totpVisible || showNoTotp));
                m_passkeyRow->setVisible(m_passkeyVisible);
                m_fieldsCard->setVisible(m_showUsernameRow || m_showPasswordRow || m_showWebsiteRow);
                m_verificationBlock->setVisible(m_totpVisible || showNoTotp || m_passkeyVisible);
            }

            void syncAttributesDeduplication()
            {
                auto* table = m_attributesTable.data();
                if (!table || !m_attributesBlock) {
                    return;
                }
                if (!m_active) {
                    for (int row = 0; row < table->rowCount(); ++row) {
                        table->setRowHidden(row, false);
                    }
                    return;
                }
                for (int row = 0; row < table->rowCount(); ++row) {
                    const auto* keyItem = table->item(row, 0);
                    table->setRowHidden(row, !keyItem || m_handledAttributes.contains(keyItem->text()));
                }
                // The table is repopulated after the details refresh. Use the current entry's
                // keys so leftover rows from the previous entry cannot expose an empty section.
                const auto keys = m_entry ? visibleCustomAttributes(m_entry->attributes()) : QStringList{};
                m_attributesBlock->setVisible(std::any_of(keys.cbegin(), keys.cend(), [this](const QString& key) {
                    return !m_handledAttributes.contains(key);
                }));
            }

            void refreshCardsSections(const Entry* entry)
            {
                // Below-the-fold cards (recovery codes, attachments, history) rebuild
                // widgets on every selection. Defer them to the next event-loop turn;
                // a rapid re-selection supersedes the pending entry. The synchronous
                // section visibility below still reflects the new entry immediately.
                // Never leave another entry's recovery codes, history or attachment rows on screen (or clickable)
                // while the deferred rebuild is pending: clear them now; only the rebuild is deferred.
                if (m_deferredShownEntry.data() != entry) {
                    m_deferredShownEntry.clear();
                    clearRecoveryState();
                    if (m_recoveryBlock) {
                        m_recoveryBlock->hide();
                    }
                    if (m_historyCard) {
                        m_historyCard->hide();
                    }
                    for (auto* rows : {m_historyListLayout, m_attachmentsRowsLayout}) {
                        while (rows) {
                            auto* item = rows->takeAt(0);
                            if (!item) {
                                break;
                            }
                            delete item->widget();
                            delete item;
                        }
                    }
                }
                m_deferredEntry = entry;
                ++m_deferredGeneration;
                const auto generation = m_deferredGeneration;
                QPointer<PreviewCard> guard(this);
                QMetaObject::invokeMethod(
                    m_preview,
                    [guard, generation] {
                        if (!guard || guard->m_deferredGeneration != generation) {
                            return;
                        }
                        const auto* deferred = guard->m_deferredEntry.data();
                        if (deferred && guard->m_active && guard->m_entry.data() == deferred) {
                            guard->refreshDeferredSections(deferred);
                        }
                    },
                    Qt::QueuedConnection);
                if (m_typeCards) {
                    m_typeCards->setEntry(entry, databaseWidget(m_preview));
                }

                const bool hasPasskey = entry && entry->hasPasskey();
                m_passkeyVisible = hasPasskey;
                refreshLinkedLoginPill(entry);
                if (hasPasskey) {
                    const auto* attrs = entry->attributes();
                    QStringList parts;
                    const auto rp = attrs->isProtected(EntryAttributes::KPEX_PASSKEY_RELYING_PARTY)
                                        ? QString()
                                        : attrs->value(EntryAttributes::KPEX_PASSKEY_RELYING_PARTY).trimmed();
                    QString pkUser;
                    if (!attrs->isProtected(EntryAttributes::KPEX_PASSKEY_USERNAME)) {
                        pkUser = attrs->value(EntryAttributes::KPEX_PASSKEY_USERNAME).trimmed();
                    }
                    if (pkUser.isEmpty() && !attrs->isProtected(EntryAttributes::KPXC_PASSKEY_USERNAME)) {
                        pkUser = attrs->value(EntryAttributes::KPXC_PASSKEY_USERNAME).trimmed();
                    }
                    if (!rp.isEmpty()) {
                        parts.append(isolateLtr(rp));
                    }
                    if (!pkUser.isEmpty()) {
                        parts.append(isolateLtr(pkUser));
                    }
                    m_passkeyDetailLabel->setText(parts.isEmpty() ? EntryPreviewWidget::tr("Saved on this device")
                                                                  : parts.join(QStringLiteral(" · ")));
                    if (m_passkeySubtitleLabel) {
                        const QString site = rp.isEmpty() ? m_title : isolateLtr(rp);
                        m_passkeySubtitleLabel->setText(
                            EntryPreviewWidget::tr("Signs you in to %1 without a password. Stays in this vault.")
                                .arg(site));
                        m_passkeySubtitleLabel->setVisible(!site.isEmpty());
                    }
                } else {
                    m_passkeyDetailLabel->clear();
                    if (m_passkeySubtitleLabel) {
                        m_passkeySubtitleLabel->clear();
                        m_passkeySubtitleLabel->hide();
                    }
                }

                const auto& itemType = NewItem::detectType(entry);
                const bool isLogin = QLatin1String(itemType.id) == QLatin1String("login");
                const bool hasAttention = m_safety && m_safety->attention() && !m_safety->attention()->isHidden();
                m_showUsernameRow = isLogin || !entry->username().isEmpty();
                m_showPasswordRow = (isLogin || !entry->password().isEmpty()) && !TypeCards::handlesPassword(entry);
                m_showWebsiteRow = !entry->url().isEmpty();
                // Show calm standalone TOTP callout on healthy logins; avoid duplicating when attention banner already flags missing TOTP.
                m_showNoTotpRow = isLogin && !entry->hasTotp() && !entry->isRecycled() && !hasAttention;
                if (m_noTotpSetupBtn) {
                    m_noTotpSetupBtn->setEnabled(canEditEntry(m_preview, entry));
                }
                updateFieldsCardVisibility();
                const bool hasNotes = !entry->notes().isEmpty();
                m_notesBlock->setVisible(hasNotes);
                if (m_notesCard) {
                    m_notesCard->setVisible(hasNotes);
                    if (hasNotes) {
                        m_notesCard->setExpanded(true);
                    }
                }
                updateEntryNotesHeight();
                m_tagsBlock->setVisible(!previewTags(entry).isEmpty());

                const auto handled = TypeCards::handledCustomAttributes(entry);
                m_handledAttributes = QSet<QString>(handled.cbegin(), handled.cend());
                m_handledAttributes.insert(QLatin1String(Watchtower::RecoveryCodesAttribute));
                const bool hasAttachments = !entry->attachments()->isEmpty();
                const bool hasAutoType = !entry->defaultAutoTypeSequence().isEmpty()
                                         || !entry->autoTypeAssociations()->getAll().isEmpty();
                syncAttributesDeduplication();
                m_attachmentsBlock->setVisible(hasAttachments);
                if (m_attachmentsCard) {
                    // Card visibility is synchronous; only its rows are deferred.
                    m_attachmentsCard->setVisible(hasAttachments);
                    if (hasAttachments) {
                        m_attachmentsCard->setCountText(QString::number(entry->attachments()->keys().size()));
                    }
                }
                m_autotypeBlock->setVisible(hasAutoType);
                if (m_advancedCard) {
                    const bool hasCustomAttrs = !m_attributesBlock->isHidden();
                    m_advancedCard->setVisible(true);
                    // Keep Advanced collapsed by default, but expand when unhandled custom fields exist.
                    m_advancedCard->setExpanded(hasCustomAttrs);
                    const bool editable = canEditEntry(m_preview, entry);
                    if (m_changeLogoBtn) {
                        m_changeLogoBtn->setEnabled(editable);
                    }
                    if (m_openClassicBtn) {
                        m_openClassicBtn->setEnabled(editable);
                    }
                }

                // Keep LTR values left-to-right inside RTL locales (equivalent to <bdi>).
                m_ui->entryUsernameLabel->setLayoutDirection(
                    hasRtl(m_ui->entryUsernameLabel->text()) ? Qt::RightToLeft : Qt::LeftToRight);
                m_ui->entryPasswordLabel->setLayoutDirection(Qt::LeftToRight);
                m_ui->entryUrlLabel->setLayoutDirection(Qt::LeftToRight);
                m_ui->entryTitleLabel->setLayoutDirection(hasRtl(m_title) ? Qt::RightToLeft : Qt::LeftToRight);

                refreshTimestamps();
                refreshFooterMeta(entry);
            }

            void refreshDeferredSections(const Entry* entry)
            {
                m_deferredShownEntry = entry;
                refreshRecoveryCard(entry);
                refreshAttachmentsCard(entry);
                refreshHistoryCard(entry);
            }

            void refreshAttachmentsCard(const Entry* entry)
            {
                if (!m_attachmentsCard || !m_attachmentsRowsLayout) {
                    return;
                }
                const auto* attachments = entry ? entry->attachments() : nullptr;
                const QStringList keys = attachments ? attachments->keys() : QStringList{};
                if (keys.isEmpty()) {
                    if (m_attachmentsRowsLayout->count() > 0) {
                        while (auto* item = m_attachmentsRowsLayout->takeAt(0)) {
                            delete item->widget();
                            delete item;
                        }
                    }
                    if (!m_attachmentsCard->isHidden()) {
                        m_attachmentsCard->hide();
                    }
                    return;
                }
                while (auto* item = m_attachmentsRowsLayout->takeAt(0)) {
                    delete item->widget();
                    delete item;
                }
                m_attachmentsCard->setCountText(QString::number(keys.size()));
                m_attachmentsCard->show();
                m_attachmentsCard->setExpanded(true);
                if (m_addAttachmentBtn) {
                    m_addAttachmentBtn->setEnabled(canEditEntry(m_preview, entry));
                }
                const auto colors = current();
                for (const QString& key : keys) {
                    const QByteArray data = attachments->value(key);
                    auto* row = new QWidget(m_attachmentsRowsHost);
                    auto* rowLayout = new QHBoxLayout(row);
                    rowLayout->setContentsMargins(0, 2, 0, 2);
                    rowLayout->setSpacing(8);
                    auto* iconLbl = new QLabel(row);
                    iconLbl->setFixedSize(16, 16);
                    iconLbl->setPixmap(
                        icons()->icon(QStringLiteral("paperclip"), true, QColor(colors.textSecondary))
                            .pixmap({16, 16}, m_preview->devicePixelRatioF()));
                    auto* nameLbl = new QLabel(key, row);
                    nameLbl->setTextFormat(Qt::PlainText);
                    nameLbl->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                    Type::apply(nameLbl, Type::body);
                    setColor(nameLbl, &Tokens::textPrimary, {QPalette::WindowText});
                    auto* sizeLbl = new QLabel(Settings::uiLocale().formattedDataSize(data.size()), row);
                    sizeLbl->setTextFormat(Qt::PlainText);
                    Type::apply(sizeLbl, Type::caption);
                    setColor(sizeLbl, &Tokens::textSecondary, {QPalette::WindowText});
                    auto* saveBtn = new QPushButton(EntryPreviewWidget::tr("Save as…"), row);
                    saveBtn->setProperty("qaflSecondaryButton", true);
                    saveBtn->setAutoDefault(false);
                    saveBtn->setFixedHeight(Metrics::buttonHeightSmall());
                    Type::apply(saveBtn, Type::captionStrong);
                    connect(saveBtn, &QPushButton::clicked, this, [this, key] {
                        if (!m_entry || !m_entry->attachments()->hasKey(key)) {
                            return;
                        }
                        const QString dest =
                            QFileDialog::getSaveFileName(m_preview, EntryPreviewWidget::tr("Save attachment"), key);
                        if (!dest.isEmpty()) {
                            QFile out(dest);
                            if (out.open(QIODevice::WriteOnly)) {
                                out.write(m_entry->attachments()->value(key));
                            }
                        }
                    });
                    rowLayout->addWidget(iconLbl, 0, Qt::AlignVCenter);
                    rowLayout->addWidget(nameLbl, 1, Qt::AlignVCenter);
                    rowLayout->addWidget(sizeLbl, 0, Qt::AlignVCenter);
                    rowLayout->addWidget(saveBtn, 0, Qt::AlignVCenter);
                    m_attachmentsRowsLayout->addWidget(row);
                }
                // Keep upstream attachment widget hidden inside Cards mode since custom rows render cleanly.
                m_ui->entryAttachmentsWidget->hide();
                m_ui->attachmentsTitleLabel->hide();
            }

            void refreshHistoryCard(const Entry* entry)
            {
                if (!m_historyCard || !m_historyListLayout) {
                    return;
                }
                const auto history = entry ? entry->historyItems() : QList<Entry*>{};
                if (history.isEmpty()) {
                    if (m_historyListLayout->count() > 0) {
                        while (auto* item = m_historyListLayout->takeAt(0)) {
                            delete item->widget();
                            delete item;
                        }
                    }
                    if (!m_historyCard->isHidden()) {
                        m_historyCard->hide();
                    }
                    return;
                }
                while (auto* item = m_historyListLayout->takeAt(0)) {
                    delete item->widget();
                    delete item;
                }
                m_historyCard->setCountText(QString::number(history.size()));
                m_historyCard->show();
                const bool editable = canEditEntry(m_preview, entry);
                // Show most recent history snapshots first (capped at 10 inline).
                const int startIdx = static_cast<int>(history.size()) - 1;
                const int minIdx = (std::max)(0, startIdx - 9);
                for (int idx = startIdx; idx >= minIdx; --idx) {
                    const Entry* hist = history.at(idx);
                    if (!hist) {
                        continue;
                    }
                    QStringList changes;
                    if (hist->password() != entry->password()) {
                        changes.append(EntryPreviewWidget::tr("Password changed"));
                    }
                    if (hist->username() != entry->username()) {
                        changes.append(EntryPreviewWidget::tr("Username changed"));
                    }
                    if (hist->url() != entry->url()) {
                        changes.append(EntryPreviewWidget::tr("Website changed"));
                    }
                    if (hist->notes() != entry->notes()) {
                        changes.append(EntryPreviewWidget::tr("Notes updated"));
                    }
                    if (changes.isEmpty()) {
                        changes.append(EntryPreviewWidget::tr("Item updated"));
                    }
                    auto* row = new QWidget(m_historyListHost);
                    auto* rowLayout = new QHBoxLayout(row);
                    rowLayout->setContentsMargins(0, 2, 0, 2);
                    rowLayout->setSpacing(10);
                    auto* textCol = new QVBoxLayout;
                    textCol->setContentsMargins(0, 0, 0, 0);
                    textCol->setSpacing(1);
                    auto* summaryLbl = new QLabel(changes.join(QStringLiteral(" · ")), row);
                    summaryLbl->setTextFormat(Qt::PlainText);
                    summaryLbl->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                    Type::apply(summaryLbl, Type::body);
                    setColor(summaryLbl, &Tokens::textPrimary, {QPalette::WindowText});
                    auto* dateLbl = new QLabel(formatDateTime(hist->timeInfo().lastModificationTime()), row);
                    dateLbl->setTextFormat(Qt::PlainText);
                    dateLbl->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                    Type::apply(dateLbl, Type::caption);
                    setColor(dateLbl, &Tokens::textSecondary, {QPalette::WindowText});
                    textCol->addWidget(summaryLbl);
                    textCol->addWidget(dateLbl);
                    rowLayout->addLayout(textCol, 1);

                    auto* restoreBtn = new QPushButton(EntryPreviewWidget::tr("Restore this version"), row);
                    restoreBtn->setObjectName(QStringLiteral("qaflHistoryRestoreBtn"));
                    restoreBtn->setProperty("qaflSecondaryButton", true);
                    restoreBtn->setAutoDefault(false);
                    restoreBtn->setFixedHeight(Metrics::buttonHeightSmall());
                    restoreBtn->setEnabled(editable);
                    Type::apply(restoreBtn, Type::captionStrong);
                    connect(restoreBtn, &QPushButton::clicked, this, [this, idx] {
                        if (!m_entry || !canEditEntry(m_preview, m_entry)) {
                            return;
                        }
                        auto* mutableEntry = const_cast<Entry*>(m_entry.data());
                        const auto items = mutableEntry->historyItems();
                        if (idx >= 0 && idx < items.size()) {
                            mutableEntry->beginUpdate();
                            mutableEntry->copyDataFrom(items.at(idx));
                            mutableEntry->endUpdate();
                            m_preview->refresh();
                        }
                    });
                    rowLayout->addWidget(restoreBtn, 0, Qt::AlignVCenter);
                    m_historyListLayout->addWidget(row);
                }
            }

            void refreshFooterMeta(const Entry* entry)
            {
                if (!m_footerMetaLabel) {
                    return;
                }
                if (!entry || !m_active) {
                    m_footerMetaLabel->clear();
                    m_footerMetaLabel->hide();
                    return;
                }
                const QString edited = formatDateTime(entry->timeInfo().lastModificationTime());
                QString logoSource;
                if (!entry->iconUuid().isNull()) {
                    logoSource = EntryPreviewWidget::tr("Custom logo");
                } else if (IconTheme::hasBuiltInBrand(IconTheme::normalizedOrigin(entry))) {
                    logoSource = EntryPreviewWidget::tr("Built-in catalog");
                } else {
                    logoSource = EntryPreviewWidget::tr("Letter tile");
                }
                const QString metaText = EntryPreviewWidget::tr("Edited %1 · Logo: %2").arg(edited, logoSource);
                if (m_footerMetaLabel->text() != metaText) {
                    m_footerMetaLabel->setText(metaText);
                }
                if (m_footerMetaLabel->isHidden()) {
                    m_footerMetaLabel->show();
                }
            }

            void refreshTimestamps()
            {
                if (!m_active || !m_entry) {
                    m_lastEditedToggle->setText({});
                    m_createdValueLabel->clear();
                    m_modifiedValueLabel->clear();
                    return;
                }
                const auto& time = m_entry->timeInfo();
                const auto modifiedText = formatDateTime(time.lastModificationTime());
                const auto toggleText = EntryPreviewWidget::tr("Last edited %1").arg(modifiedText);
                m_lastEditedToggle->setText(toggleText);
                m_lastEditedToggle->setAccessibleName(toggleText);
                if (time.expires()) {
                    m_ui->entryExpirationLabel->setText(formatDateTime(time.expiryTime()));
                }
                if (m_lastEditedToggle->isChecked()) {
                    m_createdValueLabel->setText(formatDateTime(time.creationTime()));
                    m_modifiedValueLabel->setText(modifiedText);
                } else {
                    m_createdValueLabel->clear();
                    m_modifiedValueLabel->clear();
                }
            }

            void updateEntryNotesHeight()
            {
                constexpr int MinNotesHeight = 80;
                constexpr int MaxNotesHeight = 480;
                const auto notes = m_ui->entryNotesTextEdit;
                if (!m_active) {
                    if (notes->minimumHeight() != 0) {
                        notes->setMinimumHeight(0);
                    }
                    if (notes->maximumHeight() != QWIDGETSIZE_MAX) {
                        notes->setMaximumHeight(QWIDGETSIZE_MAX);
                    }
                    if (notes->verticalScrollBarPolicy() != Qt::ScrollBarAsNeeded) {
                        notes->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
                    }
                    return;
                }
                auto* doc = notes->document();
                if (doc->isEmpty()) {
                    if (notes->minimumHeight() != 0) {
                        notes->setMinimumHeight(0);
                    }
                    if (notes->maximumHeight() != 0) {
                        notes->setMaximumHeight(0);
                    }
                    if (notes->verticalScrollBarPolicy() != Qt::ScrollBarAlwaysOff) {
                        notes->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
                    }
                    return;
                }
                {
                    const QSignalBlocker blockEdit(notes);
                    const QSignalBlocker blockDoc(doc);
                    if (qFuzzyCompare(doc->documentMargin(), 4.0) == false) {
                        doc->setDocumentMargin(4.0);
                    }
                    QTextCursor cursor(doc);
                    cursor.select(QTextCursor::Document);
                    QTextBlockFormat fmt = cursor.blockFormat();
                    if (fmt.lineHeightType() != QTextBlockFormat::ProportionalHeight
                        || std::abs(fmt.lineHeight() - 145.0) > 0.5) {
                        fmt.setLineHeight(145.0, QTextBlockFormat::ProportionalHeight);
                        cursor.mergeBlockFormat(fmt);
                    }
                }
                const int availW = notes->viewport()->width() > 60
                                       ? notes->viewport()->width()
                                       : (m_notesCard && m_notesCard->width() > 60 ? m_notesCard->width() - 36 : 360);
                if (qAbs(doc->textWidth() - availW) > 0.5) {
                    doc->setTextWidth(static_cast<qreal>(availW));
                }
                const int docH = static_cast<int>(std::ceil(doc->size().height())) + 14;
                const int targetH = std::clamp(docH, MinNotesHeight, MaxNotesHeight);
                if (notes->minimumHeight() != targetH) {
                    notes->setMinimumHeight(targetH);
                }
                if (notes->maximumHeight() != targetH) {
                    notes->setMaximumHeight(targetH);
                }
                const auto policy = docH > MaxNotesHeight ? Qt::ScrollBarAsNeeded : Qt::ScrollBarAlwaysOff;
                if (notes->verticalScrollBarPolicy() != policy) {
                    notes->setVerticalScrollBarPolicy(policy);
                }
            }

            void alignText()
            {
                const auto leading = QStyle::visualAlignment(m_preview->layoutDirection(), Qt::AlignLeading);
                for (auto it = m_labelAlignments.cbegin(); it != m_labelAlignments.cend(); ++it) {
                    it.key()->setAlignment(m_active ? (it.value() & Qt::AlignVertical_Mask) | leading : it.value());
                }
                const auto userLeading = (m_usernameAlignment & Qt::AlignVertical_Mask) | leading;
                m_ui->entryUsernameLabel->setAlignment(m_active ? userLeading : m_usernameAlignment);
                if (m_active) {
                    m_itemType->setAlignment(Qt::AlignVCenter | leading);
                    m_groupPath->setAlignment(Qt::AlignVCenter | leading);
                    m_totpTitleLabel->setAlignment(Qt::AlignVCenter | leading);
                    m_passkeyTitleLabel->setAlignment(Qt::AlignVCenter | leading);
                    m_passkeyDetailLabel->setAlignment(Qt::AlignVCenter | leading);
                    if (m_passkeySubtitleLabel) {
                        m_passkeySubtitleLabel->setAlignment(Qt::AlignVCenter | leading);
                    }
                    if (m_recoveryTitleLabel) {
                        m_recoveryTitleLabel->setAlignment(Qt::AlignVCenter | leading);
                    }
                    if (m_footerMetaLabel) {
                        m_footerMetaLabel->setAlignment(Qt::AlignVCenter | leading);
                    }
                    m_createdTitleLabel->setAlignment(Qt::AlignVCenter | leading);
                    m_createdValueLabel->setAlignment(Qt::AlignVCenter | leading);
                    m_modifiedTitleLabel->setAlignment(Qt::AlignVCenter | leading);
                    m_modifiedValueLabel->setAlignment(Qt::AlignVCenter | leading);
                    m_ui->entryPasswordLabel->setLayoutDirection(Qt::LeftToRight);
                    m_ui->entryUrlLabel->setLayoutDirection(Qt::LeftToRight);
                    m_ui->entryTitleLabel->setLayoutDirection(hasRtl(m_title) ? Qt::RightToLeft : Qt::LeftToRight);
                    if (auto* totpValue = m_totpRow->findChild<QLabel*>(QStringLiteral("qaflTotpValue"))) {
                        totpValue->setAlignment(Qt::AlignVCenter | leading);
                    }
                } else {
                    m_ui->entryUsernameLabel->unsetLayoutDirection();
                    m_ui->entryPasswordLabel->unsetLayoutDirection();
                    m_ui->entryUrlLabel->unsetLayoutDirection();
                    m_ui->entryTitleLabel->unsetLayoutDirection();
                }
                for (auto notes : {m_ui->entryNotesTextEdit, m_ui->groupNotesTextEdit}) {
                    auto option = notes->document()->defaultTextOption();
                    option.setAlignment(m_active ? leading : Qt::AlignLeft);
                    notes->document()->setDefaultTextOption(option);
                }
                auto tags = m_ui->entryTagsList;
                tags->setProperty(CardTagsProperty, m_active && m_preview->isRightToLeft());
                tags->tags(tags->tags());
            }

            static void repositionValue(QHBoxLayout* row, QWidget* value, bool cards)
            {
                auto item = row->takeAt(row->indexOf(value));
                row->insertItem(cards ? 0 : 1, item);
            }

            static void setScrollable(QVBoxLayout* layout, QWidget* contents, QScrollArea*& scroll, bool cards)
            {
                if (cards) {
                    if (!scroll) {
                        scroll = new QScrollArea(layout->parentWidget());
                        scroll->setObjectName(contents->objectName() + QStringLiteral("Scroll"));
                        scroll->setFrameShape(QFrame::NoFrame);
                        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
                        scroll->setWidgetResizable(true);
                        scroll->setFocusPolicy(Qt::NoFocus); // Clicks in the details card keep focus in the item list.
                        scroll->viewport()->setAutoFillBackground(false);
                        setColor(scroll, &Tokens::bgSurface, {QPalette::Window, QPalette::Base});
                        scroll->setStyleSheet(QStringLiteral("*[blendIn=\"true\"] { background-color: transparent; }"));
                    }
                    layout->removeWidget(contents);
                    scroll->setWidget(contents);
                    contents->setAutoFillBackground(false);
                    layout->addWidget(scroll);
                    scroll->show();
                } else {
                    layout->removeWidget(scroll);
                    scroll->hide();
                    scroll->takeWidget();
                    contents->setAutoFillBackground(false);
                    layout->addWidget(contents);
                    contents->show();
                }
            }

            void updateHeading()
            {
                m_ui->entryTitleLabel->setRawText(m_active ? m_title : m_fullTitle);
                if (m_active) {
                    m_ui->entryTitleLabel->setLayoutDirection(hasRtl(m_title) ? Qt::RightToLeft : Qt::LeftToRight);
                    m_itemType->setText(m_entry ? NewItem::typeName(NewItem::detectType(m_entry)) : QString());
                    m_groupPath->setRawText(m_path);
                    const bool hasPath = !m_groupPath->rawText().isEmpty();
                    m_folderIcon->setVisible(hasPath);
                    m_groupPath->setVisible(true);
                } else {
                    m_folderIcon->hide();
                    m_groupPath->hide();
                }
            }

            void arrangeHeaderActions()
            {
                const auto margins = m_topBarLayout->contentsMargins();
                const int usableWidth = m_topBar->width() - margins.left() - margins.right();
                const int inlineWidth = m_topBarActions->sizeHint().width() + m_trailingActions->sizeHint().width()
                                        + 2 * m_topBarLayout->horizontalSpacing();
                const bool stack = usableWidth < inlineWidth;
                if (stack == m_headerActionsStacked) {
                    return;
                }
                m_headerActionsStacked = stack;
                m_topBarLayout->removeWidget(m_trailingActionsHost);
                if (stack) {
                    m_topBarLayout->addWidget(m_trailingActionsHost, 1, 0, 1, 3, Qt::AlignTrailing);
                } else {
                    m_topBarLayout->addWidget(m_trailingActionsHost, 0, 2, Qt::AlignTrailing);
                }
            }

            void updatePasswordActionChips()
            {
                if (!m_active) {
                    return;
                }
                const int btnH = Metrics::buttonHeightSmall();
                const bool compact = m_passwordRow && m_passwordRow->width() > 0 && m_passwordRow->width() < 460;
                const QString revealLabel = m_ui->togglePasswordButton->isChecked() ? EntryPreviewWidget::tr("Hide")
                                                                                    : EntryPreviewWidget::tr("Reveal");
                const struct
                {
                    QToolButton* button;
                    QString text;
                    bool quiet;
                } buttons[] = {
                    {m_ui->togglePasswordButton, revealLabel, false},
                    {m_largeTypePassword, EntryPreviewWidget::tr("Large type"), false},
                    {m_copyPassword, EntryPreviewWidget::tr("Copy"), true},
                    {m_copyUsername, EntryPreviewWidget::tr("Copy"), true},
                    {m_copyUrl, EntryPreviewWidget::tr("Copy"), true},
                };
                for (const auto& spec : buttons) {
                    if (!spec.button) {
                        continue;
                    }
                    if (auto* copyBtn = dynamic_cast<CopyActionButton*>(spec.button)) {
                        copyBtn->setQuietStyle(spec.quiet && m_active);
                    }
                    const bool copied = spec.button->property("qaflCopied").toBool();
                    if (compact) {
                        if (spec.button->toolButtonStyle() != Qt::ToolButtonIconOnly) {
                            spec.button->setToolButtonStyle(Qt::ToolButtonIconOnly);
                        }
                        if (!spec.button->text().isEmpty()) {
                            spec.button->setText({});
                        }
                        if (spec.button->minimumSize() != QSize(btnH, btnH)
                            || spec.button->maximumSize() != QSize(btnH, btnH)) {
                            spec.button->setFixedSize(btnH, btnH);
                        }
                    } else {
                        if (spec.button->toolButtonStyle() != Qt::ToolButtonTextBesideIcon) {
                            spec.button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
                        }
                        const QString desiredText = copied ? EntryPreviewWidget::tr("Copied") : spec.text;
                        if (spec.button->text() != desiredText) {
                            spec.button->setText(desiredText);
                        }
                        if (spec.button->minimumHeight() != btnH || spec.button->maximumHeight() != btnH
                            || spec.button->maximumWidth() != QWIDGETSIZE_MAX) {
                            spec.button->setMinimumSize(0, btnH);
                            spec.button->setMaximumSize(QWIDGETSIZE_MAX, btnH);
                        }
                    }
                }
            }

            void clearRecoveryState()
            {
                if (m_recoveryReveal) {
                    const QSignalBlocker blocked(m_recoveryReveal);
                    m_recoveryReveal->setChecked(false);
                    updateRecoveryRevealText();
                }
                for (auto& item : m_recoveryItems) {
                    item.code.fill(QChar());
                    item.code.clear();
                }
                m_recoveryItems.clear();
                if (m_recoveryListLayout) {
                    while (auto* child = m_recoveryListLayout->takeAt(0)) {
                        delete child->widget();
                        delete child;
                    }
                }
                if (m_recoveryCountLabel) {
                    m_recoveryCountLabel->clear();
                }
                if (m_recoveryBlock) {
                    m_recoveryBlock->hide();
                }
            }

            void updateRecoveryRevealText()
            {
                if (!m_recoveryReveal) {
                    return;
                }
                const auto label = m_recoveryReveal->isChecked() ? EntryPreviewWidget::tr("Hide")
                                                                 : EntryPreviewWidget::tr("Reveal");
                m_recoveryReveal->setText(label);
                m_recoveryReveal->setToolTip(label);
            }

            void refreshRecoveryCard(const Entry* entry)
            {
                clearRecoveryState();
                if (!m_recoveryBlock || !entry) {
                    return;
                }
                const auto* attrs = entry->attributes();
                if (!attrs) {
                    return;
                }
                const auto raw = attrs->value(QLatin1String(Watchtower::RecoveryCodesAttribute));
                if (raw.trimmed().isEmpty()) {
                    return;
                }
                m_recoveryItems = Watchtower::parseRecoveryCodes(raw);
                if (m_recoveryItems.isEmpty()) {
                    return;
                }
                int remaining = 0;
                int total = 0;
                Watchtower::recoveryCodeStats(entry, remaining, total);
                const auto colors = current();
                setColor(m_recoveryCountLabel,
                         remaining <= 2 ? &Tokens::warning : &Tokens::textSecondary,
                         {QPalette::WindowText});
                m_recoveryCountLabel->setText(EntryPreviewWidget::tr("%1 of %2 left").arg(remaining).arg(total));
                m_recoveryCopyNext->setEnabled(remaining > 0);
                m_recoveryBlock->show();
                rebuildRecoveryRows();
                Q_UNUSED(colors);
            }

            void rebuildRecoveryRows()
            {
                if (!m_recoveryListLayout) {
                    return;
                }
                while (auto* child = m_recoveryListLayout->takeAt(0)) {
                    delete child->widget();
                    delete child;
                }
                const bool revealed = m_recoveryReveal && m_recoveryReveal->isChecked();
                const auto* database = databaseWidget(m_preview);
                const bool editable = m_entry && !m_entry->isRecycled() && canEditEntries(database);
                const auto colors = current();
                for (int i = 0; i < m_recoveryItems.size(); ++i) {
                    const auto& item = m_recoveryItems.at(i);
                    auto* row = new QWidget(m_recoveryListContainer);
                    auto* rowLayout = new QHBoxLayout(row);
                    rowLayout->setContentsMargins(0, 0, 0, 0);
                    rowLayout->setSpacing(10);

                    auto* check = new QCheckBox(EntryPreviewWidget::tr("Used"), row);
                    check->setObjectName(QStringLiteral("qaflRecoveryItemCheck"));
                    check->setChecked(item.used);
                    check->setEnabled(editable);
                    Type::apply(check, Type::metaText);
                    connect(check, &QCheckBox::toggled, this, [this, i](bool checked) {
                        if (!m_entry || i < 0 || i >= m_recoveryItems.size()) {
                            return;
                        }
                        m_recoveryItems[i].used = checked;
                        auto* target = const_cast<Entry*>(m_entry.data());
                        const QString serialized = Watchtower::serializeRecoveryCodes(m_recoveryItems);
                        target->beginUpdate();
                        target->attributes()->set(
                            QLatin1String(Watchtower::RecoveryCodesAttribute), serialized, true);
                        target->endUpdate();
                        m_preview->refresh();
                    });

                    auto* codeLabel = new QLabel(row);
                    codeLabel->setObjectName(QStringLiteral("qaflRecoveryItemCode"));
                    codeLabel->setTextFormat(Qt::PlainText);
                    codeLabel->setLayoutDirection(Qt::LeftToRight);
                    codeLabel->setAlignment(
                        QStyle::visualAlignment(m_preview->layoutDirection(), Qt::AlignLeading) | Qt::AlignVCenter);
                    Type::apply(codeLabel, Type::fieldValueMono);
                    auto font = codeLabel->font();
                    font.setStrikeOut(item.used);
                    codeLabel->setFont(font);
                    setColor(codeLabel,
                             item.used ? &Tokens::textSecondary : &Tokens::textPrimary,
                             {QPalette::WindowText});
                    if (revealed) {
                        codeLabel->setText(item.code);
                    } else {
                        const QString trimmed = item.code.trimmed();
                        const int maskLen = qBound(4, trimmed.size(), 12);
                        codeLabel->setText(QString(maskLen, QChar(0x2022)));
                    }

                    rowLayout->addWidget(check, 0, Qt::AlignVCenter);
                    rowLayout->addWidget(codeLabel, 1, Qt::AlignVCenter);
                    m_recoveryListLayout->addWidget(row);
                }
                Q_UNUSED(colors);
            }

            void refreshLinkedLoginPill(const Entry* entry)
            {
                m_linkedTargetUuid = QUuid();
                if (!m_linkedLoginPill) {
                    return;
                }
                m_linkedLoginPill->hide();
                m_linkedLoginPill->setText({});
                if (!entry || !entry->database() || !entry->attributes()) {
                    return;
                }
                QUuid targetUuid;
                for (const QString& key : {EntryAttributes::PasswordKey, EntryAttributes::UserNameKey}) {
                    if (entry->attributes()->isReference(key)) {
                        targetUuid = entry->attributes()->referenceUuid(key);
                        if (!targetUuid.isNull()) {
                            break;
                        }
                    }
                }
                if (targetUuid.isNull() || targetUuid == entry->uuid()) {
                    return;
                }
                const Entry* target = entry->database()->rootGroup()->findEntryByUuid(targetUuid);
                if (!target || target->title().isEmpty()) {
                    return;
                }
                m_linkedTargetUuid = targetUuid;
                m_linkedLoginPill->setText(EntryPreviewWidget::tr("Sign in with %1").arg(target->title()));
                m_linkedLoginPill->show();
            }

            void moveDetectedNoteSecret()
            {
                auto* database = databaseWidget(m_preview);
                if (!m_entry || m_entry->isRecycled() || !canEditEntries(database)) {
                    return;
                }
                auto match = SafetySummary::detectNoteSecret(m_entry->notes(), true);
                if (!match.found || match.secretValue.isEmpty() || match.matchStart < 0 || match.matchLength <= 0) {
                    return;
                }
                auto* target = const_cast<Entry*>(m_entry.data());
                QString baseName = match.fieldName.trimmed();
                if (baseName.isEmpty()) {
                    baseName = EntryPreviewWidget::tr("Secret");
                }
                QString attrName = baseName;
                int suffix = 2;
                const auto existingKeys = target->attributes()->keys();
                while (existingKeys.contains(attrName)) {
                    attrName = QStringLiteral("%1 %2").arg(baseName).arg(suffix++);
                }
                QString updatedNotes = target->notes();
                if (match.matchStart + match.matchLength <= updatedNotes.size()) {
                    updatedNotes.replace(
                        match.matchStart, match.matchLength, EntryPreviewWidget::tr("[moved to protected field]"));
                }
                target->beginUpdate();
                target->attributes()->set(attrName, match.secretValue, true);
                target->setNotes(updatedNotes);
                target->endUpdate();
                match.secretValue.fill(QChar());
                match.secretValue.clear();
                m_preview->refresh();
            }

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
            QLabel* m_itemType = nullptr;
            QLabel* m_folderIcon = nullptr;
            ElidedLabel* m_groupPath = nullptr;
            QWidget* m_cardsContainer = nullptr;
            QVBoxLayout* m_cardsBody = nullptr;
            QWidget* m_titleWidget = nullptr;
            QHBoxLayout* m_titleLayout = nullptr;
            QVBoxLayout* m_heroText = nullptr;
            QWidget* m_rotationWrap = nullptr;
            QVBoxLayout* m_rotationLayout = nullptr;
            QPointer<Cockpit::GuidedRotationBar> m_rotationBar;
            TypeCards::VisualHost* m_typeCards = nullptr;
            QPointer<QTableWidget> m_attributesTable;
            bool m_passkeyVisible = false;
            FieldsCard* m_fieldsCard = nullptr;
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
            QLabel* m_noTotpIcon = nullptr;
            QLabel* m_noTotpTitle = nullptr;
            QLabel* m_noTotpSubtitle = nullptr;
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
            QWidget* m_tagsBlock = nullptr;
            QVBoxLayout* m_tagsLayout = nullptr;
            QWidget* m_attentionWrap = nullptr;
            QWidget* m_safetyWrap = nullptr;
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

        PreviewCard* previewCard(const QWidget* preview)
        {
            return static_cast<PreviewCard*>(preview->property(PreviewCardProperty).value<QObject*>());
        }

        class BulkAction final : public QPushButton
        {
        public:
            BulkAction(const char* name, QWidget* parent, bool danger = false)
                : QPushButton(parent)
                , m_danger(danger)
            {
                setObjectName(QLatin1String(name));
                setFixedHeight(40);
                setFocusPolicy(Qt::StrongFocus);
                setAttribute(Qt::WA_Hover);
            }

        protected:
            void keyPressEvent(QKeyEvent* event) override
            {
                if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
                    event->accept();
                    if (!event->isAutoRepeat()) {
                        click();
                    }
                    return;
                }
                QPushButton::keyPressEvent(event);
            }

            void paintEvent(QPaintEvent*) override
            {
                const auto colors = current();
                QStyleOptionButton option;
                initStyleOption(&option);
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                const QRectF outline = QRectF(rect()).adjusted(1, 1, -1, -1);
                if (isEnabled() && (underMouse() || isDown())) {
                    painter.setPen(Qt::NoPen);
                    const auto pressed = isDown() && !isHighContrast();
                    painter.setBrush(QColor(pressed ? colors.borderSubtle : colors.bgControlHover));
                    painter.drawRoundedRect(outline, 8, 8);
                }
                if (option.state.testFlag(QStyle::State_HasFocus)) {
                    const int ringWidth = focusRingWidth();
                    const qreal inset = ringWidth / 2.0;
                    painter.setPen(QPen(QColor(colors.accent), ringWidth));
                    painter.setBrush(Qt::NoBrush);
                    painter.drawRoundedRect(QRectF(rect()).adjusted(inset, inset, -inset, -inset), 8, 8);
                }

                const auto direction = layoutDirection();
                const auto iconRect = QStyle::visualRect(direction, rect(), QRect(12, 11, 18, 18));
                icon().paint(&painter, iconRect, Qt::AlignCenter, isEnabled() ? QIcon::Normal : QIcon::Disabled);
                const auto label = rect().adjusted(40, 0, -12, 0);
                painter.setPen(QColor(!isEnabled() ? colors.textDisabled : m_danger ? colors.danger : colors.textPrimary));
                painter.drawText(QStyle::visualRect(direction, rect(), label),
                                 QStyle::visualAlignment(direction, Qt::AlignLeading | Qt::AlignVCenter),
                                 fontMetrics().elidedText(text(), Qt::ElideRight, label.width()));
            }

        private:
            const bool m_danger;
        };

        class BulkSelection final : public QScrollArea
        {
        public:
            BulkSelection(DatabaseWidget* database, EntryPreviewWidget* preview)
                : QScrollArea(preview)
                , m_database(database)
                , m_view(database->entryView())
                , m_details(preview->findChild<QStackedWidget*>(QStringLiteral("stackedWidget"), Qt::FindDirectChildrenOnly))
            {
                setObjectName(QStringLiteral("qaflBulkSelection"));
                setFrameShape(QFrame::NoFrame);
                setFocusPolicy(Qt::NoFocus);
                setWidgetResizable(true);
                setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
                setColor(viewport(), &Tokens::bgSurface, {QPalette::Base, QPalette::Window});

                auto* body = new QWidget;
                auto* layout = new QVBoxLayout(body);
                layout->setContentsMargins(24, 22, 24, 22);
                layout->setSpacing(0);
                m_heading = new QLabel(body);
                m_heading->setObjectName(QStringLiteral("qaflBulkCount"));
                Type::apply(m_heading, Type::detailTitle);
                m_heading->setTextFormat(Qt::PlainText);
                m_heading->setWordWrap(true);
                layout->addWidget(m_heading);
                layout->addSpacing(14);

                m_tileStack = new QWidget(body);
                m_tileStack->setFixedHeight(32);
                for (int i = 0; i < 5; ++i) {
                    auto* tile = new QLabel(m_tileStack);
                    tile->setObjectName(QStringLiteral("qaflBulkTile"));
                    tile->setFixedSize(32, 32);
                    m_tiles.append(tile);
                }
                m_overflow = new QLabel(m_tileStack);
                m_overflow->setObjectName(QStringLiteral("qaflBulkOverflow"));
                m_overflow->setAlignment(Qt::AlignCenter);
                m_overflow->setMinimumSize(32, 32);
                m_overflow->setAutoFillBackground(true);
                setColor(m_overflow, &Tokens::bgSurfaceAlt, {QPalette::Window});
                setColor(m_overflow, &Tokens::textSecondary, {QPalette::WindowText});
                m_tileStack->installEventFilter(this);
                layout->addWidget(m_tileStack);
                layout->addSpacing(18);

                m_favorite = new BulkAction("qaflBulkFavorite", body);
                m_move = new BulkAction("qaflBulkMove", body);
                m_tag = new BulkAction("qaflBulkTag", body);
                m_delete = new BulkAction("qaflBulkDelete", body, true);
                for (auto* action : actions()) {
                    layout->addWidget(action);
                    action->installEventFilter(this);
                }
                layout->addStretch();
                setWidget(body);
                body->setAutoFillBackground(true);
                setColor(body, &Tokens::bgSurface, {QPalette::Window});
                hide();
                preview->layout()->addWidget(this);

                m_view->installEventFilter(this);
                connect(database, &DatabaseWidget::entrySelectionChanged, this, &BulkSelection::refresh);
                connect(database, &DatabaseWidget::currentModeChanged, this, &BulkSelection::refresh);
                connect(database, &DatabaseWidget::databaseReplaced, this, &BulkSelection::refresh);
                connect(database, &DatabaseWidget::databaseModified, this, &BulkSelection::refresh);
                connect(database, &DatabaseWidget::databaseFilePathChanged, this, &BulkSelection::refresh);
                connect(&Settings::changes(), &Settings::Changes::listStyleChanged, this, &BulkSelection::refresh);
                connect(&Settings::changes(), &Settings::Changes::cardSortChanged, this, &BulkSelection::refresh);
                connect(&Settings::changes(), &Settings::Changes::letterTilesChanged, this, &BulkSelection::refresh);
                IconTheme::watchDatabaseIcons(this, [this] { refresh(); });
                installThemeRefresh(this, [this] {
                    if (!m_delete) {
                        return;
                    }
                    refreshIcons();
                    refresh();
                });

                connect(m_favorite, &QPushButton::clicked, this, [this] {
                    const auto entries = selection();
                    if (canEdit(entries)) {
                        const bool favorite = !allFavorites(entries);
                        {
                            const QScopedValueRollback applying(m_applying, true);
                            for (auto* entry : entries) {
                                setFavorite(entry, favorite);
                            }
                        }
                        refresh();
                    }
                });
                connect(m_move, &QPushButton::clicked, this, &BulkSelection::moveToFolder);
                connect(m_tag, &QPushButton::clicked, this, &BulkSelection::addTag);
                connect(m_delete, &QPushButton::clicked, this, [this] {
                    if (canDelete(selection())) {
                        m_database->deleteSelectedEntries();
                    }
                });
                refreshIcons();
                refresh();
            }

            QList<QWidget*> actions() const
            {
                return {m_favorite, m_move, m_tag, m_delete};
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (watched == m_tileStack) {
                    if (event->type() == QEvent::Resize || event->type() == QEvent::LayoutDirectionChange) {
                        positionTiles();
                    }
                    return false;
                }
                if (!isHidden() && event->type() == QEvent::ShortcutOverride) {
                    auto* key = static_cast<QKeyEvent*>(event);
                    if (key->key() == Qt::Key_Escape && key->modifiers() == Qt::NoModifier) {
                        key->accept();
                        return true;
                    }
                } else if (!isHidden() && event->type() == QEvent::KeyPress) {
                    auto* key = static_cast<QKeyEvent*>(event);
                    if (key->key() == Qt::Key_Escape && key->modifiers() == Qt::NoModifier) {
                        const auto entries = selection();
                        if (entries.size() >= 2) {
                            const auto index = m_view->currentIndex();
                            auto* entry = m_view->selectionModel()->isSelected(index) ? m_view->entryFromIndex(index)
                                                                                    : nullptr;
                            m_view->setCurrentEntry(entry ? entry : entries.first());
                            m_view->setFocus(Qt::OtherFocusReason);
                            return true;
                        }
                    }
                } else if (event->type() == QEvent::FocusIn && watched != m_view) {
                    ensureWidgetVisible(static_cast<QWidget*>(watched), 0, 4);
                }
                return QScrollArea::eventFilter(watched, event);
            }

            void changeEvent(QEvent* event) override
            {
                QScrollArea::changeEvent(event);
                if (!m_delete) {
                    return;
                }
                if (event->type() == QEvent::StyleChange || event->type() == QEvent::ThemeChange) {
                    refreshIcons();
                    refresh();
                } else if (event->type() == QEvent::LanguageChange) {
                    refresh();
                }
            }

        private:
            QList<Entry*> selection() const
            {
                if (!isActive() || !m_database->isEntryViewActive() || m_database->isEntryEditActive()) {
                    return {};
                }
                return m_view->selectedEntries();
            }

            static bool allFavorites(const QList<Entry*>& entries)
            {
                return std::all_of(entries.cbegin(), entries.cend(), isFavorite);
            }

            bool canEdit(const QList<Entry*>& entries) const
            {
                return entries.size() >= 2 && canEditEntries(m_database)
                       && std::none_of(entries.cbegin(), entries.cend(), [](const Entry* entry) {
                              return entry->isRecycled();
                          });
            }

            bool canDelete(const QList<Entry*>& entries) const
            {
                return entries.size() >= 2 && canEditEntries(m_database)
                       && entries.size() == m_view->numberOfSelectedEntries()
                       && std::all_of(entries.cbegin(), entries.cend(), [recycled = entries.first()->isRecycled()](
                                                                         const Entry* entry) {
                              return entry->isRecycled() == recycled;
                          });
            }

            void refreshIcons()
            {
                m_favorite->setIcon(IconTheme::favoriteStar(false));
                m_move->setIcon(icons()->icon("document-open"));
                m_tag->setIcon(icons()->icon("tag"));
                m_delete->setIcon(icons()->icon("entry-delete"));
            }

            void refresh()
            {
                if (m_applying) {
                    return;
                }
                const auto entries = selection();
                const bool bulk = entries.size() >= 2;
                if (bulk != !isHidden()) {
                    m_details->setVisible(!bulk);
                    setVisible(bulk);
                    if (bulk) {
                        verticalScrollBar()->setValue(0);
                    }
                }
                if (!bulk) {
                    return;
                }

                m_heading->setText(EntryPreviewWidget::tr("%n items selected", nullptr, entries.size()));
                for (int i = 0; i < m_tiles.size(); ++i) {
                    auto* tile = m_tiles.at(i);
                    tile->setVisible(i < entries.size());
                    if (i < entries.size()) {
                        setEntryPreviewIcon(tile, entries.at(i));
                    }
                }
                const int extra = entries.size() - m_tiles.size();
                m_overflow->setVisible(extra > 0);
                m_overflow->setText(extra > 0 ? EntryPreviewWidget::tr("+%1").arg(formatNumber(extra)) : QString());
                positionTiles();
                m_favorite->setText(allFavorites(entries) ? EntryPreviewWidget::tr("Remove from favorites")
                                                        : EntryPreviewWidget::tr("Add to favorites"));
                m_move->setText(EntryPreviewWidget::tr("Move to folder…"));
                m_tag->setText(EntryPreviewWidget::tr("Add tag…"));
                m_delete->setText(EntryPreviewWidget::tr("Delete…"));
                const bool editable = canEdit(entries);
                m_favorite->setEnabled(editable);
                m_move->setEnabled(editable);
                m_tag->setEnabled(editable);
                m_delete->setEnabled(canDelete(entries));
                parentWidget()->setVisible(!config()->get(Config::GUI_HidePreviewPanel).toBool());
            }

            void positionTiles()
            {
                constexpr int step = 26;
                const auto bounds = m_tileStack->rect();
                const auto direction = m_tileStack->layoutDirection();
                for (int i = 0; i < m_tiles.size(); ++i) {
                    auto* tile = m_tiles.at(i);
                    tile->setGeometry(QStyle::visualRect(direction, bounds, QRect(i * step, 0, 32, 32)));
                }
                const int width = qMax(32, m_overflow->sizeHint().width() + 12);
                const QRect overflow(m_tiles.size() * step + 10, 0, width, 32);
                m_overflow->setGeometry(QStyle::visualRect(direction, bounds, overflow));
            }

            void closeOnLockOrReload(QDialog& dialog)
            {
                connect(m_database, &DatabaseWidget::databaseLockRequested, &dialog, &QDialog::reject);
                connect(m_database, &DatabaseWidget::databaseReplaced, &dialog, &QDialog::reject);
            }

            void moveToFolder()
            {
                const auto entries = selection();
                if (!canEdit(entries)) {
                    return;
                }
                auto* model = qobject_cast<GroupModel*>(m_database->groupView()->model());
                QDialog dialog(this);
                dialog.setObjectName(QStringLiteral("qaflBulkFolderPicker"));
                dialog.setWindowTitle(m_move->text());
                closeOnLockOrReload(dialog);
                auto* layout = new QVBoxLayout(&dialog);
                auto* folders = new QTreeView(&dialog);
                folders->setObjectName(QStringLiteral("qaflBulkFolders"));
                folders->setModel(model);
                folders->setHeaderHidden(true);
                folders->setEditTriggers(QAbstractItemView::NoEditTriggers);
                folders->setAccessibleName(m_move->text());
                layout->addWidget(folders);

                auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
                layout->addWidget(buttons);
                const auto canMoveTo = [this, model, &entries](const QModelIndex& index) {
                    const auto* group = index.isValid() ? model->groupFromIndex(index) : nullptr;
                    const auto current = selection();
                    return group && !group->isRecycled() && current == entries
                           && std::any_of(current.cbegin(), current.cend(), [group](const Entry* entry) {
                                  return entry->group() != group;
                              });
                };
                auto* accept = buttons->button(QDialogButtonBox::Ok);
                accept->setEnabled(false);
                connect(folders->selectionModel(), &QItemSelectionModel::currentChanged, &dialog,
                        [accept, canMoveTo](const QModelIndex& index) { accept->setEnabled(canMoveTo(index)); });
                connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
                connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
                connect(folders, &QTreeView::activated, &dialog, [&dialog, canMoveTo](const QModelIndex& index) {
                    if (canMoveTo(index)) {
                        dialog.accept();
                    }
                });
                folders->expand(model->index(m_database->database()->rootGroup()));
                folders->setFocus();
                if (dialog.exec() == QDialog::Accepted && selection() == entries && canEdit(entries)
                    && canMoveTo(folders->currentIndex())) {
                    // Use the same MIME payload and group drop as dragging the selected rows onto a folder.
                    const auto rows = m_view->selectionModel()->selectedRows(EntryModel::Title);
                    const std::unique_ptr<QMimeData> data(m_view->model()->mimeData(rows));
                    {
                        const QScopedValueRollback applying(m_applying, true);
                        model->dropMimeData(data.get(), Qt::MoveAction, -1, 0, folders->currentIndex());
                    }
                    refresh();
                }
            }

            void addTag()
            {
                const auto entries = selection();
                if (!canEdit(entries)) {
                    return;
                }
                QDialog popup(this, Qt::Popup);
                popup.setObjectName(QStringLiteral("qaflBulkTagPopup"));
                popup.setWindowTitle(m_tag->text());
                closeOnLockOrReload(popup);
                auto* layout = new QHBoxLayout(&popup);
                auto* field = new QLineEdit(&popup);
                field->setObjectName(QStringLiteral("qaflBulkTagField"));
                field->setPlaceholderText(EntryPreviewWidget::tr("Tag name"));
                field->setAccessibleName(field->placeholderText());
                field->setValidator(new QRegularExpressionValidator(QRegularExpression(QStringLiteral("[^,;\\t]*")), field));
                layout->addWidget(field);
                auto* add = new QPushButton(EntryPreviewWidget::tr("Add"), &popup);
                add->setDefault(true);
                add->setEnabled(false);
                layout->addWidget(add);
                connect(field, &QLineEdit::textChanged, add, [add](const QString& text) {
                    add->setEnabled(!text.trimmed().isEmpty());
                });
                connect(add, &QPushButton::clicked, &popup, &QDialog::accept);
                field->setFocus();
                popup.adjustSize();
                const auto bounds = m_tag->screen()->availableGeometry();
                auto pos = m_tag->mapToGlobal(QPoint(isRightToLeft() ? m_tag->width() - popup.width() : 0, m_tag->height()));
                pos.setX(qBound(bounds.left(), pos.x(), qMax(bounds.left(), bounds.right() - popup.width() + 1)));
                if (pos.y() + popup.height() > bounds.bottom() + 1) {
                    pos.setY(m_tag->mapToGlobal(QPoint()).y() - popup.height());
                }
                popup.move(pos);
                if (popup.exec() != QDialog::Accepted || selection() != entries || !canEdit(entries)) {
                    return;
                }
                const auto tag = field->text().trimmed();
                if (tag.isEmpty() || !field->hasAcceptableInput()) {
                    return;
                }
                {
                    const QScopedValueRollback applying(m_applying, true);
                    for (auto* entry : entries) {
                        if (!entry->tagList().contains(tag)) {
                            entry->beginUpdate();
                            entry->addTag(tag);
                            entry->endUpdate();
                        }
                    }
                }
                refresh();
            }

            DatabaseWidget* const m_database;
            EntryView* const m_view;
            QStackedWidget* const m_details;
            QLabel* m_heading;
            QWidget* m_tileStack;
            QList<QLabel*> m_tiles;
            QLabel* m_overflow;
            BulkAction* m_favorite;
            BulkAction* m_move;
            BulkAction* m_tag;
            BulkAction* m_delete = nullptr;
            bool m_applying = false;
        };

        void applyPreviewLayout(QSplitter* splitter)
        {
            const bool cards = isActive() && Settings::listStyle() == Settings::ListStyle::Cards;
            if (cards == (splitter->orientation() == Qt::Horizontal)) {
                return;
            }

            if (cards) {
                rememberPreviewHeight(splitter);
            }
            splitter->setOrientation(cards ? Qt::Horizontal : Qt::Vertical);
            // A horizontal splitter has a preferred height. Give it the extra space below the banners.
            auto layout = qobject_cast<QVBoxLayout*>(splitter->parentWidget()->layout());
            layout->setStretchFactor(splitter, cards ? 1 : 0);
            splitter->setCollapsible(1, !cards);
            auto preview = splitter->widget(1);
            previewCard(preview)->apply(cards);
            splitter->refresh();
            splitter->setSizes(sizesForPreview(splitter, splitter->orientation()));
        }
    } // namespace

    void polishDatabaseWidget(QSplitter* mainSplitter,
                              QSplitter* groupSplitter,
                              QSplitter* previewSplitter,
                              QTreeView* groupView,
                              QAbstractItemView* tagView,
                              QLabel* tagsTitle,
                              QAbstractItemView* entryView,
                              QVBoxLayout* mainLayout,
                              QHBoxLayout* splitterLayout,
                              QWidget* message)
    {
        IconTheme::watchDatabaseIcons(groupView, [groupView] { groupView->viewport()->update(); });
        IconTheme::watchDatabaseIcons(entryView, [entryView] { entryView->viewport()->update(); });
        QObject::connect(&Settings::changes(), &Settings::Changes::letterTilesChanged, entryView, [entryView] {
            entryView->viewport()->update();
        });
#ifdef KPXC_FEATURE_NETWORK
        SiteLogos::install(databaseWidget(groupSplitter));
#endif
        if (!isActive()) {
            return;
        }

        polishSidebarView(groupView);
        polishSidebarView(tagView);
        groupView->setAccessibleName(QCoreApplication::translate("Qafl::Shell", "Folders"));
        tagView->setAccessibleName(QCoreApplication::translate("MainWindow", "Tags"));
        entryView->setAccessibleName(QCoreApplication::translate("Qafl::QaflCommandPalette", "Items"));
        groupView->header()->setSectionResizeMode(QHeaderView::Stretch);
        groupSplitter->setMinimumWidth(180);
        entryView->setFrameShape(QFrame::NoFrame);

        mainLayout->setContentsMargins(0, 0, 0, 0);
        splitterLayout->setContentsMargins(0, 0, 0, 0);

        // Keep the banner's outer inset local to the banner and reclaim it when hidden.
        mainLayout->removeWidget(message);
        auto bannerLayout = new QHBoxLayout;
        mainLayout->insertLayout(0, bannerLayout);
        bannerLayout->addWidget(message);
        followVisibility(message, [bannerLayout](bool visible) {
            bannerLayout->setContentsMargins(visible ? QMargins(8, 8, 8, 0) : QMargins());
        });

        for (auto splitter : {mainSplitter, groupSplitter, previewSplitter}) {
            splitter->setHandleWidth(HandleWidth);
        }
        polishTagsSection(groupSplitter, tagView, tagsTitle);
        if (auto layout = qobject_cast<QVBoxLayout*>(previewSplitter->parentWidget()->layout())) {
            Cards::addSortControl(qobject_cast<EntryView*>(entryView), layout, previewSplitter);
        }
        restorePreviewOnShow(previewSplitter);
        auto* preview = qobject_cast<EntryPreviewWidget*>(previewSplitter->widget(1));
        new BulkSelection(databaseWidget(preview), preview);
        QObject::connect(&Settings::changes(), &Settings::Changes::listStyleChanged, previewSplitter, [previewSplitter] {
            applyPreviewLayout(previewSplitter);
        });
        applyPreviewLayout(previewSplitter);
    }

    QList<int> previewSplitterSizes(const QSplitter* splitter)
    {
        auto sizes = splitter->sizes();
        if (isActive() && (splitter->orientation() == Qt::Horizontal || sizes.value(1) <= 0)) {
            return sizesForPreview(splitter, Qt::Vertical);
        }
        return sizes;
    }

    void updateSplitterSizes(QHash<Config::ConfigKey, QList<int>>& saved, QHash<Config::ConfigKey, QList<int>> sizes)
    {
        if (isActive()) {
            sizes[Config::GUI_GroupSplitterState] = saved.value(Config::GUI_GroupSplitterState);
        }
        saved = std::move(sizes);
    }

    void prepareSplitterSizes(Config::ConfigKey key,
                              QList<int>& sizes,
                              const QSplitter* mainSplitter,
                              QSplitter* previewSplitter)
    {
        if (!isActive()) {
            return;
        }
        if (key == Config::GUI_PreviewSplitterState) {
            if (sizes.value(1) > 0) {
                previewSplitter->setProperty(PreviewHeightProperty, sizes.at(1));
            }
            sizes = sizesForPreview(previewSplitter, previewSplitter->orientation());
            return;
        }
        if (key == Config::GUI_SplitterState && sizes.size() < 2) {
            const int width = mainSplitter->contentsRect().width() - mainSplitter->handleWidth();
            sizes = {SidebarWidth, qMax(1, width - SidebarWidth)};
        }
    }

    void restoreGroupSplitterSizes(QSplitter* splitter, const QList<int>& sizes)
    {
        if (!isActive()) {
            splitter->setSizes(sizes);
        }
    }

    void insertTagsHeaderInFocusOrder(QList<QWidget*>& sequence, QWidget* tagView)
    {
        if (isActive() && tagView) {
            Shell::insertSidebarInFocusOrder(sequence, sequence.constFirst());
            if (auto header = tagView->parentWidget()->findChild<QWidget*>(QLatin1String(TagsHeaderName),
                                                                         Qt::FindDirectChildrenOnly)) {
                sequence.insert(sequence.indexOf(tagView), header);
            }
            qsizetype position = sequence.indexOf(tagView) + 1;
            for (const auto* name : {"qaflSavedSearches", "qaflClassicSearches"}) {
                if (auto* view = tagView->parentWidget()->findChild<QWidget*>(QLatin1String(name))) {
                    sequence.insert(position++, view);
                }
            }
        }
    }

    void insertSortInFocusOrder(QList<QWidget*>& sequence, QWidget* entryView)
    {
        if (isActive()) {
            Home::insertInFocusOrder(sequence, entryView);
            auto pane = entryView->parentWidget()->parentWidget();
            for (const auto* name : {"qaflCardSort", "qaflTypeFilter"}) {
                const auto index = sequence.indexOf(entryView);
                if (index >= 0) {
                    if (auto* control = pane->findChild<QToolButton*>(QLatin1String(name))) {
                        sequence.insert(index, control);
                    }
                }
            }
            if (auto* chips = pane->findChild<QWidget*>(QStringLiteral("qaflFilterChips"))) {
                for (auto* chip : chips->findChildren<QToolButton*>(QString(), Qt::FindDirectChildrenOnly)) {
                    if (!chip->isHidden() && sequence.contains(entryView)) {
                        sequence.insert(sequence.indexOf(entryView), chip);
                    }
                }
            }
            const auto listIndex = sequence.indexOf(entryView);
            if (auto* clearSearch = entryView->findChild<QPushButton*>("qaflEmptyClearSearch")) {
                if (listIndex >= 0 && clearSearch->isVisible()) {
                    sequence.insert(listIndex + 1, clearSearch);
                }
            }
            for (int i = 0; i < sequence.size(); ++i) {
                if (auto* preview = qobject_cast<EntryPreviewWidget*>(sequence.at(i))) {
                    const auto editorFocus = Edit::focusOrder(databaseWidget(entryView));
                    if (!editorFocus.isEmpty()) {
                        sequence.removeAt(i);
                        for (auto* control : editorFocus) {
                            sequence.insert(i++, control);
                        }
                        break;
                    }
                    auto* bulk = static_cast<BulkSelection*>(preview->findChild<QWidget*>(QStringLiteral("qaflBulkSelection")));
                    if (bulk && !bulk->isHidden()) {
                        sequence.removeAt(i);
                        for (auto* action : bulk->actions()) {
                            sequence.insert(i++, action);
                        }
                        break;
                    }
                    auto* detailsBody = preview->findChild<QWidget*>(QStringLiteral("qaflDetailsBody"));
                    if (detailsBody && !detailsBody->isHidden()) {
                        // Replace EntryPreviewWidget itself (whose hidden tabBar cannot take focus)
                        // with the Cards details controls in Tab order so Tab wraps cleanly back to search.
                        sequence.removeAt(i);
                        int insertAt = i;
                        const char* const order[] = {
                            "qaflClipboardCountdown",
                            "qaflFavoriteButton",
                            "qaflFillButton",
                            "qaflOpenSiteButton",
                            "qaflEditButton",
                            "qaflRestoreButton",
                            "qaflItemMoreButton",
                            "toggleUsernameButton",
                            "qaflCopyUsername",
                            "togglePasswordButton",
                            "qaflLargeTypePassword",
                            "qaflCopyPassword",
                            "entryTotpButton",
                            "qaflCopyTotp",
                            "qaflCopyUrl",
                            "toggleEntryNotesButton",
                            "qaflAttentionAction",
                            "qaflPasswordMeta",
                            "qaflLastEditedToggle",
                            "groupTabWidget",
                        };
                        for (const char* name : order) {
                            if (auto* w = preview->findChild<QWidget*>(QLatin1String(name))) {
                                sequence.insert(insertAt++, w);
                            }
                        }
                    } else if (auto* fill = preview->findChild<QWidget*>(QStringLiteral("qaflFillButton"))) {
                        sequence.insert(i, fill);
                    }
                    break;
                }
            }
        }
    }

    bool moveFocus(const QList<QWidget*>& sequence, bool next)
    {
        qsizetype index = -1;
        for (auto* focused = QApplication::focusWidget(); focused && index < 0; focused = focused->parentWidget()) {
            index = sequence.indexOf(focused);
            if (index < 0) {
                const auto it = std::find_if(sequence.cbegin(), sequence.cend(), [focused](const QWidget* widget) {
                    return widget->focusProxy() == focused;
                });
                if (it != sequence.cend()) {
                    index = std::distance(sequence.cbegin(), it);
                }
            }
        }
        const auto step = next ? 1 : -1;
        auto i = index < 0 ? (next ? 0 : sequence.size() - 1) : index + step;
        for (; i >= 0 && i < sequence.size(); i += step) {
            auto* control = sequence[i];
            if (control->isVisible() && control->isEnabled() && !control->size().isEmpty()) {
                control->setFocus(next ? Qt::TabFocusReason : Qt::BacktabFocusReason);
                if (control->hasFocus()) {
                    return true;
                }
            }
        }
        return false;
    }

    bool isEntrySectionHeader(const QAbstractItemView* view, const QPoint& pos)
    {
        return isActive() && Cards::isSectionHeader(view->indexAt(pos));
    }

    void restoreRecycledEntry(DatabaseWidget* database, Entry* entry)
    {
        if (!isActive() || !database || database->isLocked() || !entry || !entry->isRecycled()
            || entry->database() != database->database().data()) {
            return;
        }
        auto* original = entry->previousParentGroup();
        entry->setGroup(original && !original->isRecycled() ? original : database->database()->rootGroup());
    }

    bool isFavoriteTag(QStringView tag)
    {
        return tag.compare(FavoriteTag, Qt::CaseInsensitive) == 0;
    }

    void preserveFavoriteTag(const Entry* entry, QStringList& tags)
    {
        tags.removeIf([](const QString& tag) { return isFavoriteTag(tag); });
        for (const auto& tag : entry->tagList()) {
            if (isFavoriteTag(tag)) {
                tags.append(tag);
            }
        }
    }

    bool isFavorite(const Entry* entry)
    {
        if (!entry) {
            return false;
        }
        const auto tags = entry->tagList();
        return std::any_of(tags.cbegin(), tags.cend(), [](const QString& tag) { return isFavoriteTag(tag); });
    }

    const QString& favoritesQuery()
    {
        return FavoritesQuery;
    }

    bool isFavoritesQuery(const QString& query)
    {
        return isActive() && query == FavoritesQuery;
    }

    QString typeQuery(const char* typeId)
    {
        return QString(TypeQueryPrefix) + QLatin1String(typeId);
    }

    const NewItem::TypeInfo* typeFromQuery(const QString& query)
    {
        if (!isActive() || !query.startsWith(TypeQueryPrefix)) {
            return nullptr;
        }
        return NewItem::findType(QStringView(query).mid(TypeQueryPrefix.size()));
    }

    bool isSidebarQuery(const QString& query)
    {
        return isActive() && (query == u"*" || isFavoritesQuery(query) || typeFromQuery(query));
    }

    void prependFavoritesSearch(QList<QPair<QString, QString>>& searches)
    {
        if (isActive()) {
            const auto label = DatabaseWidget::tr("Favorites");
            searches.prepend({label, FavoritesQuery});
        }
    }

    QIcon sidebarSearchIcon(bool firstRow, const QString& query)
    {
        return firstRow && isFavoritesQuery(query) ? IconTheme::favoriteStar(false) : icons()->icon("database-search");
    }

    QList<Entry*> searchEntries(EntrySearcher* searcher, const QString& query, Group* searchGroup, Group* root)
    {
        const auto* db = root ? root->database() : nullptr;
        const auto* metadata = db ? db->metadata() : nullptr;
        const auto* recycleBin = metadata ? metadata->recycleBin() : nullptr;
        QList<Entry*> results;
        if (isFavoritesQuery(query)) {
            collectMatchingEntries(root, recycleBin, isFavorite, results);
            return results;
        }
        if (const auto* type = typeFromQuery(query)) {
            const auto* bin = metadata && metadata->recycleBinEnabled() ? recycleBin : nullptr;
            collectMatchingEntries(
                root, bin, [type](const Entry* entry) { return &NewItem::detectType(entry) == type; }, results);
            return results;
        }
        if (Qafl::isActive() && query.trimmed() == u"*") {
            // A bare wildcard has no terms. Preserve the selected scope and each
            // group's search setting without loading every entry's custom fields.
            if (searchGroup && !searchGroup->isRecycled()) {
                collectSearchableEntries(searchGroup, recycleBin, searchGroup->resolveSearchingEnabled(), results);
            }
            return results;
        }
        return searcher->search(query, searchGroup);
    }

    QString emptySearchText(const QString& query, const QString& defaultText)
    {
        if (isFavoritesQuery(query)) {
            return DatabaseWidget::tr("No favorites yet. Use the star in an item's details to add one.");
        }
        if (typeFromQuery(query)) {
            return DatabaseWidget::tr("No items in this category.");
        }
        return defaultText;
    }

    QStringList visibleCustomAttributes(const EntryAttributes* attributes)
    {
        auto keys = attributes->customKeys();
        keys.removeAll(NewItem::TypeAttribute);
        return keys;
    }

    void hideTypeAttribute(QListView* view)
    {
        const auto* model = view->model();
        const auto updateRows = [view, model] {
            for (int row = 0; row < model->rowCount(); ++row) {
                view->setRowHidden(row, isActive() && model->index(row, 0).data().toString() == NewItem::TypeAttribute);
            }
        };
        QObject::connect(model, &QAbstractItemModel::modelReset, view, updateRows);
        QObject::connect(model, &QAbstractItemModel::rowsInserted, view, updateRows);
        QObject::connect(model, &QAbstractItemModel::rowsRemoved, view, updateRows);
        QObject::connect(model, &QAbstractItemModel::rowsMoved, view, updateRows);
        QObject::connect(model, &QAbstractItemModel::dataChanged, view, updateRows);
        updateRows();
    }

    QModelIndex firstVisibleAttribute(const QListView* view)
    {
        const auto* model = view->model();
        for (int row = 0; row < model->rowCount(); ++row) {
            if (!view->isRowHidden(row)) {
                return model->index(row, 0);
            }
        }
        return {};
    }

    void polishEntryPreview(EntryPreviewWidget* preview,
                            Ui::EntryPreviewWidget* ui,
                            const QPointer<Entry>& entry,
                            const QPointer<Group>& group,
                            const bool& locked)
    {
        const auto refreshEntryIcon = [ui, &entry, &locked] {
            if (!locked && entry) {
                setEntryPreviewIcon(ui->entryIcon, entry);
            }
        };
        QObject::connect(&Settings::changes(), &Settings::Changes::letterTilesChanged, preview, refreshEntryIcon);
        IconTheme::watchDatabaseIcons(preview, [ui, &group, &locked, refreshEntryIcon] {
            refreshEntryIcon();
            if (!locked && group && group->iconUuid().isNull()) {
                ui->groupIcon->setPixmap(Icons::groupIconPixmap(group, IconSize::Large));
            }
        });
        if (!isActive()) {
            return;
        }

        setColor(preview, &Tokens::bgSurface, {QPalette::Window});
        preview->setAutoFillBackground(true);
        // The splitter controls the height and the fields scroll in the space it gives them.
        preview->setSizePolicy(preview->sizePolicy().horizontalPolicy(), QSizePolicy::Ignored);
        ui->stackedWidget->setFrameShape(QFrame::NoFrame);
        for (auto page : {ui->pageEntry, ui->pageGroup}) {
            page->layout()->setContentsMargins(16, 16, 16, 16);
            page->layout()->setSpacing(4);
        }
        for (auto layout : {ui->entryHorizontalLayout, ui->groupHorizontalLayout, ui->horizontalLayout_8}) {
            layout->setContentsMargins(0, 0, 0, 0);
        }
        for (auto grid : preview->findChildren<QGridLayout*>()) {
            grid->setHorizontalSpacing(16);
            grid->setVerticalSpacing(8);
        }
        // The scrollable fields only need room for one line at their minimum size.
        auto passwordArea = ui->passwordScrollArea;
        passwordArea->setFrameShape(QFrame::NoFrame);
        passwordArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        passwordArea->viewport()->setAutoFillBackground(false);
        passwordArea->widget()->setAutoFillBackground(false);
        Type::applyMono(ui->entryPasswordLabel);
        Type::applyMono(ui->entryTotpLabel);
        const auto fitPassword = [passwordArea, password = ui->entryPasswordLabel] {
            const auto scrollbarHeight = passwordArea->horizontalScrollBar()->sizeHint().height();
            passwordArea->setMinimumHeight(password->fontMetrics().height() + scrollbarHeight);
            passwordArea->setMaximumHeight(password->sizeHint().height() + scrollbarHeight);
        };
        fitPassword();
        new WidgetObserver(ui->entryPasswordLabel, [passwordArea, fitPassword](QEvent::Type event) {
            if (event == QEvent::FontChange) {
                QMetaObject::invokeMethod(passwordArea, fitPassword, Qt::QueuedConnection);
            }
        });
        for (auto notes : {ui->entryNotesTextEdit, ui->groupNotesTextEdit}) {
            notes->setMinimumHeight(notes->fontMetrics().height());
        }
        for (auto tab : {ui->entryGeneralTab, ui->groupGeneralTab, ui->entryAdvancedTab}) {
            tab->layout()->setContentsMargins(8, 4, 8, 0);
        }
        ui->entryTabWidget->setTabText(ui->entryTabWidget->indexOf(ui->entryAutotypeTab),
                                       QObject::tr("Auto-Type") /* existing translated string */);

        for (auto label : preview->findChildren<QLabel*>()) {
            const bool fieldTitle =
                label->objectName().endsWith(QLatin1String("TitleLabel")) || label == ui->groupShareTypeLabel;
            if (!fieldTitle || label == ui->entryTitleLabel || label == ui->groupTitleLabel) {
                continue;
            }
            label->unsetLayoutDirection();
            label->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
            Type::apply(label, Type::bodyStrong);
            setColor(label, &Tokens::textSecondary, {QPalette::WindowText});
        }

        for (auto button : {ui->entryCloseButton, ui->groupCloseButton}) {
            button->setAutoRaise(true);
            button->setFixedSize(28, 28);
            const auto refreshIcon = [button] { button->setIcon(icons()->icon("dialog-close")); };
            refreshIcon();
            installThemeRefresh(button, refreshIcon);
        }

        polishPreviewHeader(ui->entryTitleLabel, ui->entryIcon);
        new WidgetObserver(ui->entryIcon, [refreshEntryIcon](QEvent::Type event) {
            if (event == QEvent::Resize || event == QEvent::Show || event == QEvent::ApplicationFontChange
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
                || event == QEvent::DevicePixelRatioChange
#endif
            ) {
                refreshEntryIcon();
            }
        });
        polishPreviewHeader(ui->groupTitleLabel, ui->groupIcon);
        polishPreviewAction(ui->togglePasswordButton);
        auto urlRow = new QHBoxLayout;
        int row, column, rowSpan, columnSpan;
        ui->gridLayout->getItemPosition(ui->gridLayout->indexOf(ui->entryUrlLabel), &row, &column, &rowSpan, &columnSpan);
        ui->gridLayout->removeWidget(ui->entryUrlLabel);
        ui->gridLayout->addLayout(urlRow, row, column, rowSpan, columnSpan);
        urlRow->addWidget(ui->entryUrlLabel, 1);
        auto card = new PreviewCard(preview, ui, urlRow, entry, locked);
        preview->setProperty(PreviewCardProperty, QVariant::fromValue(static_cast<QObject*>(card)));
    }

    QStringList previewTags(const Entry* entry)
    {
        auto tags = entry->tagList();
        if (isActive()) {
            tags.removeIf([](const QString& tag) { return isFavoriteTag(tag); });
        }
        return tags;
    }

    QWidget* entryEditorHost(DatabaseWidget* database, Entry* entry, bool create)
    {
        auto* preview = database->findChild<EntryPreviewWidget*>();
        auto* card = preview ? previewCard(preview) : nullptr;
        if (card) {
            if (create) {
                Shell::hideHome(database);
                card->prepareForCreateEditor();
            } else {
                preview->setEntry(entry);
            }
        }
        return card ? card->editorHost() : nullptr;
    }

    void showEntryEditor(DatabaseWidget* database, QWidget* editor)
    {
        if (auto* preview = database->findChild<EntryPreviewWidget*>()) {
            if (auto* card = previewCard(preview)) {
                card->showEditor(editor);
            }
        }
    }

    void clearEntryPreviewSecrets(EntryPreviewWidget* preview, Ui::EntryPreviewWidget* ui)
    {
        if (auto* card = previewCard(preview)) {
            card->clearSecrets();
        }
        ui->entryPasswordLabel->setTextFormat(Qt::PlainText);
        ui->entryPasswordLabel->clear();
        ui->entryTotpLabel->clear();
        ui->entryUsernameLabel->setText({});
        ui->entryNotesTextEdit->setPlainText({});
        ui->entryUrlLabel->setRawText({});
        ui->entryUrlLabel->setUrl({});
        ui->entryAttributesTable->clearContents();
    }

    void refreshEntryDetails(EntryPreviewWidget* preview, Ui::EntryPreviewWidget*, const Entry* entry)
    {
        if (!isActive()) {
            return;
        }
        if (auto card = static_cast<PreviewCard*>(preview->property(PreviewCardProperty).value<QObject*>())) {
            card->setEntry(entry);
        }
    }

    QRect previewTagRect(const QWidget* tags, const QRect& bounds, const QRect& logical)
    {
        if (isActive() && tags->property(CardTagsProperty).toBool() && logical.width() <= bounds.width()) {
            return QStyle::visualRect(Qt::RightToLeft, bounds, logical);
        }
        return logical;
    }

    void setEntryPreviewIcon(QLabel* label, const Entry* entry)
    {
        label->setPixmap(IconTheme::entryIconPixmap(entry, IconSize::Large, label, label->width()));
    }

    void setEntryPreviewTitle(EntryPreviewWidget* preview,
                              ElidedLabel* label,
                              const QString& title,
                              const QString& fullTitle,
                              const Group* group)
    {
        if (auto card = previewCard(preview)) {
            card->setTitle(title, fullTitle, group);
        } else {
            label->setRawText(fullTitle);
        }
    }
} // namespace Qafl::Layout
