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
#include "config-keepassx.h"
#include "core/Config.h"
#include "core/Database.h"
#include "core/Tools.h"
#include "gui/AboutDialog.h"
#include "gui/Application.h"
#include "gui/ApplicationSettingsWidget.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/EditWidget.h"
#include "gui/Icons.h"
#include "gui/MainWindow.h"
#include "quickunlock/QuickUnlockInterface.h"
#ifdef KPXC_FEATURE_NETWORK
#include "gui/qafl/vault/QaflOpenFromCloud.h"
#include "gui/qafl/updater/QaflUpdater.h"
#include "cloud/CloudSyncManager.h"
#include "cloud/DropboxProvider.h"
#include "cloud/GoogleDriveProvider.h"
#include "cloud/OAuthLoopback.h"
#include "cloud/SyncedFolderProvider.h"
#include "cloud/WebDavProvider.h"
#endif

#include <QAbstractButton>
#include <QAction>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QFutureWatcher>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHash>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QMetaObject>
#include <QMouseEvent>
#ifdef KPXC_FEATURE_NETWORK
#include <QNetworkAccessManager>
#endif
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QPushButton>
#include <QResizeEvent>
#include <QScopeGuard>
#include <QScrollArea>
#include <QSet>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpacerItem>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStringList>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QSvgRenderer>
#include <QTabWidget>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QUuid>
#include <QVBoxLayout>
#include <QVariantAnimation>
#include <QVector>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>
#include <array>
#include <functional>
#include <memory>
#include <utility>

namespace Qafl::SettingsPages
{
    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::SettingsPages)
        };

        enum PageIndex
        {
            GeneralPage = 0,
            AppearancePage = 1,
            SecurityPage = 2,
            SiteLogosPage = 3,
            BrowserPage = 4,
            BackupsPage = 5,
            ImportExportPage = 6,
            LanguagePage = 7,
            AccessibilityPage = 8,
            AdvancedPage = 9,
            PageCount = 10
        };

        struct BackupEntry
        {
            QString fileName;
            QString absolutePath;
            QDateTime lastModified;
            qint64 sizeBytes = 0;
        };

        QString stripMnemonic(const QString& text)
        {
            QString out;
            out.reserve(text.size());
            for (int i = 0; i < text.size(); ++i) {
                if (text.at(i) == QLatin1Char('&')) {
                    if (i + 1 < text.size() && text.at(i + 1) == QLatin1Char('&')) {
                        out.append(QLatin1Char('&'));
                        ++i;
                    }
                    continue;
                }
                out.append(text.at(i));
            }
            return out;
        }

        QString formatBytes(qint64 bytes)
        {
            if (bytes < 1024) {
                return Text::tr("%1 B").arg(Qafl::formatNumber(static_cast<int>(bytes)));
            }
            if (bytes < 1024 * 1024) {
                return Text::tr("%1 KB").arg(Qafl::formatNumber(static_cast<int>((bytes + 512) / 1024)));
            }
            const double mb = static_cast<double>(bytes) / (1024.0 * 1024.0);
            return Text::tr("%1 MB").arg(Qafl::isolateLtr(QString::number(mb, 'f', 1)));
        }

        bool layoutContainsWidget(QLayout* layout)
        {
            if (!layout) {
                return false;
            }
            for (int i = 0; i < layout->count(); ++i) {
                QLayoutItem* item = layout->itemAt(i);
                if (item->widget()) {
                    return true;
                }
                if (item->layout() && layoutContainsWidget(item->layout())) {
                    return true;
                }
            }
            return false;
        }

        // Centered responsive column host: fills the scroll viewport and keeps column
        // optically centered in both LTR and RTL without ever creating a one-sided void.
        class CenteredPageHost final : public QWidget
        {
        public:
            CenteredPageHost(int maxColumnWidth, int minPadding, QWidget* parent)
                : QWidget(parent)
                , m_maxColumnWidth(maxColumnWidth)
                , m_minPadding(minPadding)
            {
                setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
            }

            void updateHorizontalMargins()
            {
                if (auto* lay = layout()) {
                    const int avail = width();
                    const int target = qMin(m_maxColumnWidth, qMax(0, avail - m_minPadding * 2));
                    const int side = qMax(m_minPadding, (avail - target) / 2);
                    const auto m = lay->contentsMargins();
                    if (m.left() != side || m.right() != side) {
                        lay->setContentsMargins(side, m.top(), side, m.bottom());
                    }
                }
            }

        protected:
            void resizeEvent(QResizeEvent* event) override
            {
                QWidget::resizeEvent(event);
                updateHorizontalMargins();
            }

            void showEvent(QShowEvent* event) override
            {
                QWidget::showEvent(event);
                updateHorizontalMargins();
            }

        private:
            int m_maxColumnWidth;
            int m_minPadding;
        };

        class CategoryRows final : public QStyledItemDelegate
        {
        public:
            explicit CategoryRows(QListWidget* list)
                : QStyledItemDelegate(list)
                , m_list(list)
            {
            }

            QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override
            {
                return {m_list->viewport()->width(), Metrics::d(36, 30)};
            }

            void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
            {
                QStyleOptionViewItem item(option);
                initStyleOption(&item, index);
                Painter::drawPrimitive(QStyle::PE_PanelItemViewItem, &item, painter, m_list);

                const auto t = current();
                const bool enabled = item.state & QStyle::State_Enabled;
                const bool selected = item.state & QStyle::State_Selected;
                const int iconSide = Metrics::iconSizeSmall();
                const auto iconRect = QStyle::visualRect(
                    item.direction,
                    item.rect,
                    QRect(item.rect.left() + 14, item.rect.center().y() - iconSide / 2, iconSide, iconSide));
                const auto textRect = QStyle::visualRect(
                    item.direction, item.rect, item.rect.adjusted(14 + iconSide + 10, 0, -12, 0));
                painter->save();
                painter->setFont(selected ? Type::sidebarLabelStrong() : Type::sidebarLabel());
                painter->setPen(QColor(enabled ? t.textPrimary : t.textDisabled));
                const auto mode = enabled ? QIcon::Normal : QIcon::Disabled;
                const QRgb iconColor = !enabled ? t.iconDisabled : (selected ? t.accentSubtleText : t.textSecondary);
                if (item.icon.isMask()) {
                    auto icon = item.icon.pixmap(iconRect.size(), painter->device()->devicePixelRatioF(), mode);
                    QPainter tint(&icon);
                    tint.setCompositionMode(QPainter::CompositionMode_SourceIn);
                    tint.fillRect(icon.rect(), QColor(iconColor));
                    tint.end();
                    painter->drawPixmap(iconRect, icon);
                } else {
                    item.icon.paint(painter, iconRect, Qt::AlignCenter, mode);
                }
                painter->drawText(textRect,
                                  QStyle::visualAlignment(item.direction, Qt::AlignLeading | Qt::AlignVCenter),
                                  item.fontMetrics.elidedText(item.text, Qt::ElideRight, textRect.width()));

                const bool showFocus = (item.state & QStyle::State_HasFocus)
                                       && ((item.state & QStyle::State_KeyboardFocusChange)
                                           || Settings::alwaysShowFocusRings());
                if (showFocus) {
                    painter->setRenderHint(QPainter::Antialiasing);
                    painter->setPen(QPen(QColor(t.accent), focusRingWidth(1.0)));
                    painter->setBrush(Qt::NoBrush);
                    const int extraInset = isHighContrast() ? 1 : 0;
                    painter->drawRoundedRect(item.rect.adjusted(4, 1 + extraInset, -5, -2 - extraInset), 6, 6);
                }
                painter->restore();
            }

        private:
            QListWidget* const m_list;
        };

        class PageColumnLayout final : public QVBoxLayout
        {
        public:
            using QVBoxLayout::QVBoxLayout;

            int heightForWidth(int width) const override
            {
                return heightsForWidth(width).preferred;
            }

            int minimumHeightForWidth(int width) const override
            {
                return heightsForWidth(width).minimum;
            }

            void invalidate() override
            {
                m_heights.clear();
                QVBoxLayout::invalidate();
            }

        private:
            struct Heights
            {
                int preferred;
                int minimum;
            };

            Heights heightsForWidth(int width) const
            {
                const auto cached = m_heights.constFind(width);
                if (cached != m_heights.cend()) {
                    return *cached;
                }
                if (m_heights.size() == 8) {
                    m_heights.clear();
                }
                const int preferred = QVBoxLayout::heightForWidth(width);
                auto heights = m_heights.insert(width, {preferred, -1});
                heights->minimum = QVBoxLayout::minimumHeightForWidth(width);
                return *heights;
            }

            mutable QHash<int, Heights> m_heights;
        };

        class ToggleSwitchAnimator final : public QObject
        {
        public:
            explicit ToggleSwitchAnimator(QCheckBox* check, bool pillOnly)
                : QObject(check)
                , m_check(check)
                , m_pillOnly(pillOnly)
            {
                m_check->setProperty("qaflToggleSwitch", true);
                if (m_pillOnly) {
                    m_check->setProperty("qaflToggleOnly", true);
                    m_check->setAttribute(Qt::WA_Hover, true);
                    m_check->setFixedSize(44, 28);
                    m_check->installEventFilter(this);
                }
                m_check->setProperty("qaflToggleProgress", m_check->isChecked() ? 1.0 : 0.0);
                m_check->setCursor(Qt::PointingHandCursor);
                connect(m_check, &QCheckBox::toggled, this, [this](bool checked) {
                    const qreal target = checked ? 1.0 : 0.0;
                    if (m_anim) {
                        m_anim->stop();
                        m_anim->deleteLater();
                        m_anim = nullptr;
                    }
                    if (!Motion::enabled() || !m_check->isVisible()) {
                        m_check->setProperty("qaflToggleProgress", target);
                        m_check->update();
                        return;
                    }
                    const qreal start = m_check->property("qaflToggleProgress").toReal();
                    auto* anim = new QVariantAnimation(this);
                    m_anim = anim;
                    anim->setDuration(130);
                    anim->setEasingCurve(QEasingCurve::OutCubic);
                    anim->setStartValue(start);
                    anim->setEndValue(target);
                    connect(anim, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
                        m_check->setProperty("qaflToggleProgress", value.toReal());
                        m_check->update();
                    });
                    anim->start(QAbstractAnimation::DeleteWhenStopped);
                });
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (watched == m_check && m_pillOnly && event->type() == QEvent::Paint && Qafl::isActive()) {
                    QStyleOptionButton opt;
                    opt.initFrom(m_check);
                    opt.state |= m_check->isChecked() ? QStyle::State_On : QStyle::State_Off;
                    if (m_check->isDown()) {
                        opt.state |= QStyle::State_Sunken;
                    }
                    QPainter p(m_check);
                    Qafl::Painter::drawControl(QStyle::CE_CheckBox, &opt, &p, m_check);
                    return true;
                }
                return false;
            }

        private:
            QCheckBox* const m_check;
            bool m_pillOnly = false;
            QPointer<QVariantAnimation> m_anim;
        };

        void enableToggleSwitch(QAbstractButton* control, bool pillOnly)
        {
            if (auto* check = qobject_cast<QCheckBox*>(control)) {
                if (!check->property("qaflToggleSwitch").toBool()) {
                    new ToggleSwitchAnimator(check, pillOnly);
                } else if (pillOnly) {
                    check->setProperty("qaflToggleOnly", true);
                    check->setFixedSize(44, 28);
                }
                if (pillOnly) {
                    check->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
                }
                repolish(check);
            }
        }

        // Click anywhere on a toggle SettingsRow to toggle its trailing switch, and mirror enabled state.
        class ToggleRowBinder final : public QObject
        {
        public:
            ToggleRowBinder(QWidget* row, QLabel* titleLabel, QLabel* descLabel, QAbstractButton* toggle)
                : QObject(row)
                , m_row(row)
                , m_title(titleLabel)
                , m_desc(descLabel)
                , m_toggle(toggle)
            {
                row->installEventFilter(this);
                toggle->installEventFilter(this);
                syncEnabled();
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (watched == m_toggle && event->type() == QEvent::EnabledChange) {
                    syncEnabled();
                } else if (watched == m_row && event->type() == QEvent::MouseButtonRelease) {
                    auto* me = static_cast<QMouseEvent*>(event);
                    if (me->button() == Qt::LeftButton && m_toggle && m_toggle->isEnabled()) {
                        const QPoint posInToggle = m_toggle->mapFrom(m_row, me->position().toPoint());
                        if (!m_toggle->rect().contains(posInToggle)) {
                            m_toggle->click();
                            return true;
                        }
                    }
                }
                return false;
            }

        private:
            void syncEnabled()
            {
                const bool enabled = m_toggle && m_toggle->isEnabled();
                if (m_title) {
                    m_title->setEnabled(enabled);
                }
                if (m_desc) {
                    m_desc->setEnabled(enabled);
                }
                m_row->setCursor(enabled ? Qt::PointingHandCursor : Qt::ArrowCursor);
            }

            QWidget* const m_row;
            QPointer<QLabel> m_title;
            QPointer<QLabel> m_desc;
            QPointer<QAbstractButton> m_toggle;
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
                m_layout->setContentsMargins(3, 3, 3, 3);
                m_layout->setSpacing(2);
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
                p.drawRoundedRect(r, 7.0, 7.0);

                for (auto* btn : m_buttons) {
                    if (btn->isChecked() && btn->isVisible()) {
                        const QRectF pill = QRectF(btn->geometry()).adjusted(0.5, 0.5, -0.5, -0.5);
                        p.setBrush(QColor(t.bgSurface));
                        p.setPen(QPen(QColor(t.borderStrong), 1.0));
                        p.drawRoundedRect(pill, 5.0, 5.0);
                        break;
                    }
                }
            }

        private:
            QButtonGroup* const m_group;
            QHBoxLayout* const m_layout;
            QVector<QToolButton*> m_buttons;
        };

        class ThemePreviewCard final : public QAbstractButton
        {
        public:
            ThemePreviewCard(const char* objectName, const QString& mode, const QString& label, QWidget* parent)
                : QAbstractButton(parent)
                , m_mode(mode)
            {
                setObjectName(QLatin1String(objectName));
                setText(label);
                setAccessibleName(label);
                setCheckable(true);
                setFocusPolicy(Qt::StrongFocus);
                setCursor(Qt::PointingHandCursor);
                setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
                setMinimumHeight(Metrics::s(98));
                Type::apply(this, Type::captionStrong);
                installThemeRefresh(this, [this] { update(); });
                connect(&Settings::changes(), &Settings::Changes::accentChanged, this, [this] { update(); });
                connect(&Settings::changes(), &Settings::Changes::uiZoomChanged, this, [this] {
                    setMinimumHeight(Metrics::s(98));
                    updateGeometry();
                });
            }

            const QString& mode() const
            {
                return m_mode;
            }

            QSize sizeHint() const override
            {
                return {Metrics::s(164), Metrics::s(98)};
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                const auto colors = current();
                const bool active = isChecked();
                const bool hover = isEnabled() && underMouse();
                const bool rtl = isRightToLeft();

                QPainter p(this);
                p.setRenderHint(QPainter::Antialiasing);

                const QRectF outer = QRectF(rect()).adjusted(1.0, 1.0, -1.0, -1.0);
                p.setBrush(QColor(active ? colors.accentSubtle : (hover ? colors.bgSurface2 : colors.bgSurface)));
                p.setPen(QPen(QColor(active ? colors.accent : (hover ? colors.borderStrong : colors.borderSubtle)),
                              active ? 2.0 : 1.0));
                p.drawRoundedRect(outer, 9.0, 9.0);

                const qreal miniH = outer.height() - 36.0;
                const QRectF mini(outer.left() + 8.0, outer.top() + 8.0, outer.width() - 16.0, qMax<qreal>(44.0, miniH));
                QPainterPath clip;
                clip.addRoundedRect(mini, 6.0, 6.0);
                p.save();
                p.setClipPath(clip);

                const Tokens lightT = tokens(false);
                const Tokens darkT = tokens(true);

                auto drawMiniHalf = [&](const QRectF& area, const Tokens& tk) {
                    p.save();
                    p.setClipRect(area, Qt::IntersectClip);
                    const qreal railW = mini.width() * 0.28;
                    const qreal railX = rtl ? (mini.right() - railW) : mini.left();
                    const qreal divX = rtl ? railX : (mini.left() + railW);
                    p.fillRect(mini, QColor(tk.bgSurface));
                    p.fillRect(QRectF(railX, mini.top(), railW, mini.height()), QColor(tk.bgWindow));
                    p.fillRect(QRectF(divX, mini.top(), 1.0, mini.height()), QColor(tk.borderSubtle));

                    p.setPen(Qt::NoPen);
                    p.setBrush(QColor(tk.accent));
                    p.drawRoundedRect(QRectF(railX + 6.0, mini.top() + 9.0, railW - 12.0, 6.0), 3.0, 3.0);
                    p.setBrush(QColor(tk.borderStrong));
                    p.drawRoundedRect(QRectF(railX + 6.0, mini.top() + 20.0, railW - 14.0, 5.0), 2.5, 2.5);
                    p.drawRoundedRect(QRectF(railX + 6.0, mini.top() + 30.0, railW - 16.0, 5.0), 2.5, 2.5);

                    const qreal cw = mini.width() - railW - 18.0;
                    const qreal contentLeft = rtl ? (mini.left() + 9.0) : (mini.left() + railW + 9.0);
                    auto lineRect = [&](qreal y, qreal frac, qreal h) {
                        const qreal w = cw * frac;
                        const qreal x = rtl ? (contentLeft + cw - w) : contentLeft;
                        return QRectF(x, mini.top() + y, w, h);
                    };
                    p.setBrush(QColor(tk.borderStrong));
                    p.drawRoundedRect(lineRect(10.0, 0.68, 6.0), 3.0, 3.0);
                    p.setBrush(QColor(tk.borderSubtle));
                    p.drawRoundedRect(lineRect(22.0, 0.48, 5.0), 2.5, 2.5);
                    p.setBrush(QColor(tk.accent));
                    p.drawRoundedRect(lineRect(34.0, 0.34, 8.0), 4.0, 4.0);
                    p.restore();
                };

                if (m_mode == QLatin1String("light")) {
                    drawMiniHalf(mini, lightT);
                } else if (m_mode == QLatin1String("dark")) {
                    drawMiniHalf(mini, darkT);
                } else {
                    const QRectF leftHalf(mini.left(), mini.top(), mini.width() * 0.5, mini.height());
                    const QRectF rightHalf(mini.left() + mini.width() * 0.5, mini.top(), mini.width() * 0.5, mini.height());
                    drawMiniHalf(rtl ? rightHalf : leftHalf, lightT);
                    drawMiniHalf(rtl ? leftHalf : rightHalf, darkT);
                    p.setPen(QPen(QColor(colors.borderStrong), 1.0));
                    p.drawLine(QPointF(mini.center().x(), mini.top()), QPointF(mini.center().x(), mini.bottom()));
                }
                p.restore();

                p.setPen(QPen(QColor(colors.borderSubtle), 1.0));
                p.setBrush(Qt::NoBrush);
                p.drawRoundedRect(mini, 6.0, 6.0);

                if (active) {
                    const qreal badge = 16.0;
                    const qreal bx = rtl ? (mini.left() + 5.0) : (mini.right() - badge - 5.0);
                    const QRectF badgeRect(bx, mini.top() + 5.0, badge, badge);
                    p.setPen(Qt::NoPen);
                    p.setBrush(QColor(colors.accent));
                    p.drawEllipse(badgeRect);
                    QPainterPath check;
                    check.moveTo(badgeRect.left() + 4.2, badgeRect.top() + 8.3);
                    check.lineTo(badgeRect.left() + 7.0, badgeRect.top() + 11.0);
                    check.lineTo(badgeRect.left() + 12.0, badgeRect.top() + 5.4);
                    p.setPen(QPen(QColor(colors.accentOn), 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                    p.setBrush(Qt::NoBrush);
                    p.drawPath(check);
                }

                const QRectF labelRect(outer.left() + 6.0, mini.bottom() + 4.0, outer.width() - 12.0, outer.bottom() - mini.bottom() - 6.0);
                p.setFont(font());
                p.setPen(QColor(active ? colors.accentSubtleText : colors.textPrimary));
                p.drawText(labelRect, Qt::AlignCenter | Qt::TextSingleLine, text());

                if (hasFocus() && (Settings::alwaysShowFocusRings() || focusPolicy() != Qt::NoFocus)) {
                    const qreal ring = focusRingWidth(2.0);
                    p.setPen(QPen(QColor(colors.accent), ring));
                    p.setBrush(Qt::NoBrush);
                    p.drawRoundedRect(QRectF(rect()).adjusted(ring / 2.0, ring / 2.0, -ring / 2.0, -ring / 2.0), 9.0, 9.0);
                }
            }

        private:
            QString m_mode;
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
                setFixedSize(32, 32);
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

                const QRectF outer = QRectF(rect()).adjusted(2.0, 2.0, -2.0, -2.0);
                if (active || hasFocus()) {
                    p.setPen(QPen(QColor(hasFocus() ? colors.accent : colors.textPrimary), focusRingWidth(2.0)));
                    p.setBrush(Qt::NoBrush);
                    p.drawEllipse(outer);
                }

                const QRectF dot = outer.adjusted(3.0, 3.0, -3.0, -3.0);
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
                row->setSpacing(6);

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
                m_slider->setMinimumWidth(132);
                m_slider->setMaximumWidth(168);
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
                m_value->setMinimumWidth(44);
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

        // Power tool tile button on the Advanced overview grid.
        class PowerTileButton final : public QAbstractButton
        {
        public:
            PowerTileButton(const QString& objectName,
                            const QString& iconName,
                            const QString& title,
                            const QString& subtitle,
                            QWidget* parent)
                : QAbstractButton(parent)
                , m_iconName(iconName)
                , m_subtitle(subtitle)
            {
                setObjectName(objectName);
                setText(title);
                setAccessibleName(title);
                setAccessibleDescription(subtitle);
                setFocusPolicy(Qt::StrongFocus);
                setCursor(Qt::PointingHandCursor);
                setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
                setMinimumHeight(Metrics::s(68));
                installThemeRefresh(this, [this] { update(); });
                connect(&Settings::changes(), &Settings::Changes::uiZoomChanged, this, [this] {
                    setMinimumHeight(Metrics::s(68));
                    updateGeometry();
                });
            }

            QSize sizeHint() const override
            {
                return {Metrics::s(260), Metrics::s(68)};
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                const auto t = current();
                const bool enabled = isEnabled();
                const bool hover = enabled && underMouse();
                const bool rtl = isRightToLeft();

                QPainter p(this);
                p.setRenderHint(QPainter::Antialiasing);

                const QRectF outer = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
                p.setBrush(QColor(hover ? t.bgControl : t.bgSurface));
                p.setPen(QPen(QColor(hover ? t.borderStrong : t.borderSubtle), 1.0));
                p.drawRoundedRect(outer, 8.0, 8.0);

                const int iconSide = Metrics::s(20);
                const QRect iconRect = QStyle::visualRect(
                    layoutDirection(),
                    rect(),
                    QRect(14, 14, iconSide, iconSide));
                const QIcon ic = icons()->icon(m_iconName);
                const auto mode = enabled ? QIcon::Normal : QIcon::Disabled;
                if (ic.isMask()) {
                    auto pm = ic.pixmap(iconRect.size(), devicePixelRatioF(), mode);
                    QPainter tint(&pm);
                    tint.setCompositionMode(QPainter::CompositionMode_SourceIn);
                    tint.fillRect(pm.rect(), QColor(enabled ? t.textSecondary : t.iconDisabled));
                    tint.end();
                    p.drawPixmap(iconRect, pm);
                } else {
                    ic.paint(&p, iconRect, Qt::AlignCenter, mode);
                }

                const QRect textArea = QStyle::visualRect(
                    layoutDirection(),
                    rect(),
                    rect().adjusted(14 + iconSide + 10, 10, -12, -10));
                const Qt::Alignment align = QStyle::visualAlignment(layoutDirection(), Qt::AlignLeading | Qt::AlignTop);

                const QFont titleFont = Type::bodyStrong();
                const QFontMetrics titleFm(titleFont);
                p.setFont(titleFont);
                p.setPen(QColor(enabled ? t.textPrimary : t.textDisabled));
                const QRect titleRect(textArea.left(), textArea.top(), textArea.width(), titleFm.height() + 2);
                p.drawText(titleRect, align, titleFm.elidedText(text(), Qt::ElideRight, titleRect.width()));

                const QFont subFont = Type::caption();
                p.setFont(subFont);
                p.setPen(QColor(enabled ? t.textSecondary : t.textDisabled));
                const QRect subRect(textArea.left(), titleRect.bottom() + 2, textArea.width(), qMax(0, textArea.bottom() - titleRect.bottom() - 2));
                p.drawText(subRect, align | Qt::TextWordWrap, m_subtitle);

                if (hasFocus()) {
                    const qreal ring = focusRingWidth(2.0);
                    p.setPen(QPen(QColor(t.accent), ring));
                    p.setBrush(Qt::NoBrush);
                    p.drawRoundedRect(QRectF(rect()).adjusted(ring / 2.0, ring / 2.0, -ring / 2.0, -ring / 2.0), 8.0, 8.0);
                }
                Q_UNUSED(rtl);
            }

        private:
            QString m_iconName;
            QString m_subtitle;
        };

        // 100% offline Site Logo resolution lab (mirrors QaflIcons/SiteLogos rules, zero network calls).
        class OfflineLogoLab final : public QWidget
        {
        public:
            explicit OfflineLogoLab(QWidget* parent)
                : QWidget(parent)
            {
                setObjectName(QStringLiteral("qaflOfflineLogoLab"));
                auto* root = new QVBoxLayout(this);
                root->setContentsMargins(0, 0, 0, 0);
                root->setSpacing(10);

                auto* inputRow = new QHBoxLayout();
                inputRow->setContentsMargins(0, 0, 0, 0);
                inputRow->setSpacing(12);

                m_preview = new QLabel(this);
                m_preview->setObjectName(QStringLiteral("qaflLogoLabPreview"));
                m_preview->setFixedSize(40, 40);
                m_preview->setAlignment(Qt::AlignCenter);
                inputRow->addWidget(m_preview, 0, Qt::AlignTop);

                auto* inputCol = new QVBoxLayout();
                inputCol->setContentsMargins(0, 0, 0, 0);
                inputCol->setSpacing(6);

                m_input = new QLineEdit(this);
                m_input->setObjectName(QStringLiteral("qaflLogoLabInput"));
                m_input->setText(QStringLiteral("https://gist.github.com/alex"));
                m_input->setPlaceholderText(QStringLiteral("https://example.com"));
                m_input->setAccessibleName(Text::tr("Try a website address"));
                m_input->setAccessibleDescription(
                    Text::tr("Test how Qafl matches a website address to a built-in logo offline without contacting any server."));
                Qafl::setLtrText(m_input);
                m_input->setLayoutDirection(Qt::LeftToRight);
                inputCol->addWidget(m_input);

                auto* chipsRow = new QHBoxLayout();
                chipsRow->setContentsMargins(0, 0, 0, 0);
                chipsRow->setSpacing(6);
                const std::array<const char*, 5> examples{
                    "https://gist.github.com/alex",
                    "https://mail.google.com",
                    "https://github-login.example",
                    "https://payroll.corp.internal",
                    "http://192.168.1.1",
                };
                for (const char* urlStr : examples) {
                    const QString fullUrl = QString::fromLatin1(urlStr);
                    const QString host = QUrl(fullUrl).host();
                    auto* chip = new QPushButton(Qafl::isolateLtr(host), this);
                    chip->setProperty("qaflDialogAction", QStringLiteral("ghost"));
                    chip->setAccessibleName(host);
                    chip->setAccessibleDescription(Text::tr("Test %1 in the offline logo lab.").arg(host));
                    Type::apply(chip, Type::caption);
                    connect(chip, &QPushButton::clicked, this, [this, fullUrl] {
                        m_input->setText(fullUrl);
                    });
                    chipsRow->addWidget(chip);
                    m_tabControls.append(chip);
                }
                chipsRow->addStretch(1);
                inputCol->addLayout(chipsRow);

                m_trace = new QLabel(this);
                m_trace->setObjectName(QStringLiteral("qaflLogoLabTrace"));
                m_trace->setWordWrap(true);
                m_trace->setAlignment(Qt::AlignLeading | Qt::AlignTop);
                m_trace->setProperty("qaflSecondary", true);
                Type::apply(m_trace, Type::caption);
                inputCol->addWidget(m_trace);

                inputRow->addLayout(inputCol, 1);
                root->addLayout(inputRow);

                connect(m_input, &QLineEdit::textChanged, this, &OfflineLogoLab::evaluate);
                installThemeRefresh(this, [this] { evaluate(); });
                evaluate();
            }

            void appendToTabOrder(QVector<QWidget*>& order) const
            {
                order.append(m_input);
                for (auto* btn : m_tabControls) {
                    order.append(btn);
                }
            }

            QLineEdit* input() const
            {
                return m_input;
            }

        private:
            static const QJsonObject& catalogDomains()
            {
                static const auto domains = [] {
                    IconTheme::name();
                    QFile f(QStringLiteral(":/qafl/brands/brands/brands.json"));
                    if (!f.open(QIODevice::ReadOnly)) {
                        return QJsonObject{};
                    }
                    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
                    if (!doc.isObject()) {
                        return QJsonObject{};
                    }
                    return doc.object().value(QStringLiteral("domains")).toObject();
                }();
                return domains;
            }

            static bool isPrivateHost(const QString& host)
            {
                if (host.isEmpty() || host == QLatin1String("localhost") || !host.contains(QLatin1Char('.'))) {
                    return true;
                }
                for (const auto suffix : {QLatin1String(".local"),
                                          QLatin1String(".lan"),
                                          QLatin1String(".internal"),
                                          QLatin1String(".corp"),
                                          QLatin1String(".intranet"),
                                          QLatin1String(".home.arpa")}) {
                    if (host.endsWith(suffix)) {
                        return true;
                    }
                }
                QHostAddress addr;
                if (addr.setAddress(host)) {
                    if (addr.isLoopback() || addr.isLinkLocal() || addr.isMulticast() || addr.isBroadcast()) {
                        return true;
                    }
                    if (addr.protocol() == QAbstractSocket::IPv4Protocol) {
                        const quint32 ip = addr.toIPv4Address();
                        if (ip == 0 || (ip >> 24) == 10 || ((ip >> 20) == (172U << 4 | 1U))
                            || ((ip >> 16) == 0xC0A8U) || ((ip >> 22) == (100U << 2 | 1U))) {
                            return true;
                        }
                    }
                }
                return false;
            }

            static QPixmap renderBrandPreview(const QString& slug, int side, qreal dpr)
            {
                const QString svgPath = QStringLiteral(":/qafl/brands/brands/%1.svg").arg(slug);
                QSvgRenderer renderer(svgPath);
                if (!renderer.isValid()) {
                    return {};
                }
                const auto t = current();
                const int px = qRound(side * dpr);
                QPixmap out(px, px);
                out.setDevicePixelRatio(dpr);
                out.fill(Qt::transparent);
                QPainter p(&out);
                p.setRenderHint(QPainter::Antialiasing);
                p.setBrush(QColor(t.logoPlate));
                p.setPen(QPen(QColor(t.logoPlateBorder), 1.0));
                p.drawRoundedRect(QRectF(0.5, 0.5, side - 1.0, side - 1.0), side * 0.25, side * 0.25);
                const qreal inset = side * 0.2;
                renderer.render(&p, QRectF(inset, inset, side - inset * 2.0, side - inset * 2.0));
                return out;
            }

            void evaluate()
            {
                const QString raw = m_input->text().trimmed();
                QUrl url = QUrl::fromUserInput(raw);
                QString host = url.host().toLower();
                if (host.startsWith(QLatin1String("www."))) {
                    host.remove(0, 4);
                }

                QStringList steps;
                QString matchedSlug;
                if (host.isEmpty()) {
                    steps.append(Text::tr("Enter a website address to trace logo resolution."));
                } else if (isPrivateHost(host)) {
                    steps.append(Text::tr("Private or intranet address — skipped (never fetched)."));
                    steps.append(Text::tr("Fallback: letter tile."));
                } else {
                    const auto& domains = catalogDomains();
                    if (const auto exact = domains.value(host).toString(); !exact.isEmpty()) {
                        matchedSlug = exact;
                        steps.append(Text::tr("Exact catalog match: %1").arg(Qafl::isolateLtr(exact)));
                    } else {
                        int dot = host.indexOf(QLatin1Char('.'));
                        while (dot > 0) {
                            const QString parent = host.mid(dot + 1);
                            if (!parent.contains(QLatin1Char('.'))) {
                                break;
                            }
                            if (const auto found = domains.value(parent).toString(); !found.isEmpty()) {
                                matchedSlug = found;
                                steps.append(Text::tr("Parent domain match (%1): %2")
                                                 .arg(Qafl::isolateLtr(parent), Qafl::isolateLtr(found)));
                                break;
                            }
                            dot = host.indexOf(QLatin1Char('.'), dot + 1);
                        }
                        if (matchedSlug.isEmpty()) {
                            steps.append(Text::tr("No built-in catalog match (look-alike and unknown domains are not guessed)."));
                            steps.append(Text::tr("Fallback: letter tile."));
                        }
                    }
                }

                m_trace->setText(steps.join(QLatin1Char('\n')));
                const qreal dpr = devicePixelRatioF();
                QPixmap pm;
                if (!matchedSlug.isEmpty()) {
                    pm = renderBrandPreview(matchedSlug, 40, dpr);
                }
                if (pm.isNull()) {
                    const QString label = host.isEmpty() ? QStringLiteral("?") : host;
                    pm = IconTheme::letterTile(IconTheme::letters(label), IconTheme::letterTileHue(label), 40, dpr);
                }
                m_preview->setPixmap(pm);
            }

            QLabel* m_preview = nullptr;
            QLineEdit* m_input = nullptr;
            QLabel* m_trace = nullptr;
            QVector<QPushButton*> m_tabControls;
        };

        void addOptionRow(Section& section, QWidget* row, bool indented, bool initiallyHidden = false)
        {
            row->setProperty("qaflSettingsRow", true);
            row->setProperty("qaflBaseHidden", initiallyHidden);
            if (!indented && section.optionsLayout->count() > 0) {
                auto* divider = new QFrame(section.card ? static_cast<QWidget*>(section.card) : section.widget);
                divider->setProperty("qaflSettingsDivider", true);
                divider->setProperty("qaflDividerForRow", QVariant::fromValue<QObject*>(row));
                divider->setFixedHeight(1);
                if (initiallyHidden) {
                    divider->hide();
                }
                section.optionsLayout->addWidget(divider);
            }
            if (!indented) {
                section.optionsLayout->addWidget(row);
                return;
            }
            auto* leading = new QHBoxLayout;
            leading->setContentsMargins(0, 0, 0, 0);
            leading->setSpacing(0);
            leading->addSpacing(SubOptionIndent);
            leading->addWidget(row, 1);
            section.optionsLayout->addLayout(leading);
        }

        void addBackupPathOption(CalmPage& page,
                                 Section& section,
                                 QLabel* label,
                                 QLineEdit* pathEdit,
                                 QPushButton* browseButton,
                                 const QString& description)
        {
            if (!pathEdit || !browseButton) {
                return;
            }
            auto* row = new QWidget(section.card ? static_cast<QWidget*>(section.card) : section.widget);
            auto* rowLayout = new QVBoxLayout(row);
            rowLayout->setContentsMargins(0, 4, 0, 4);
            rowLayout->setSpacing(4);

            if (label) {
                label->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                label->setBuddy(pathEdit);
                Type::apply(label, Type::bodyStrong);
                rowLayout->addWidget(label);
            }
            auto* inputRow = new QHBoxLayout();
            inputRow->setContentsMargins(0, 0, 0, 0);
            inputRow->setSpacing(8);
            pathEdit->setLayoutDirection(Qt::LeftToRight);
            pathEdit->setAccessibleDescription(description);
            browseButton->setAccessibleDescription(description);
            inputRow->addWidget(pathEdit, 1);
            inputRow->addWidget(browseButton, 0);
            rowLayout->addLayout(inputRow);
            rowLayout->addWidget(makeCaption(row, description));

            addOptionRow(section, row, true);
            ++section.visibleOptions;
            page.tabOrder.append(pathEdit);
            page.tabOrder.append(browseButton);
        }

        QLabel* makePageTitle(CalmPage& page, const QString& title)
        {
            auto* label = new QLabel(title, page.column);
            label->setObjectName(QStringLiteral("qaflSettingsPageTitle"));
            label->setTextFormat(Qt::PlainText);
            label->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
            label->setWordWrap(true);
            Type::apply(label, Type::pageTitle);
            page.layout->addWidget(label);
            return label;
        }

        class SettingsController final : public QObject
        {
        public:
            explicit SettingsController(ApplicationSettingsWidget* dialog)
                : QObject(dialog)
                , m_dialog(dialog)
                , m_categories(dialog->findChild<QListWidget*>(QStringLiteral("categoryList")))
                , m_stack(dialog->findChild<QStackedWidget*>(QStringLiteral("stackedWidget")))
            {
                m_dialog->installEventFilter(this);
                m_stack->installEventFilter(this);

                configureCategoryList(m_categories);
                m_categories->setAccessibleName(QCoreApplication::translate("MainWindow", "Settings"));
                if (m_categories->parentWidget()) {
                    styleProperty(m_categories->parentWidget(), "qaflSettingsNav", true);
                }

                // Hide the legacy headline and Save/Cancel modal bar on ApplicationSettingsWidget in Qafl mode.
                if (auto* headline = m_dialog->headlineLabel()) {
                    headline->hide();
                }
                if (auto* buttons = m_dialog->findChild<QDialogButtonBox*>(QStringLiteral("buttonBox"))) {
                    buttons->hide();
                }

                installSearchAndDoneChrome();
                buildPages();
                buildSearchIndex();
                updateSidebarWidth(m_categories);
                refreshRichText();

                connect(m_dialog, &ApplicationSettingsWidget::settingsLoaded, this, [this] {
                    syncDynamicControls();
                    m_backupsDirty = true;
                    if (m_stack && m_stack->currentIndex() == BackupsPage && m_dialog->isVisible()) {
                        m_backupsDirty = false;
                        refreshBackupsAsync();
                    }
                    if (m_languageRestartBanner) {
                        m_languageRestartBanner->hide();
                    }
                });
                connect(m_stack, &QStackedWidget::currentChanged, this, [this](int index) {
                    if (index == BackupsPage && m_backupsDirty) {
                        m_backupsDirty = false;
                        refreshBackupsAsync();
                    }
                });
                connect(m_dialog, &ApplicationSettingsWidget::languageChangePending, this, [this](const QString& lang) {
                    if (m_languageRestartBanner) {
                        m_languageRestartBanner->setVisible(!lang.isEmpty());
                    }
                });
                connect(&Settings::changes(), &Settings::Changes::densityChanged, this, [this] {
                    refreshRowDensities();
                    if (m_categories) {
                        m_categories->doItemsLayout();
                    }
                });
                connect(&Settings::changes(), &Settings::Changes::uiZoomChanged, this, [this] {
                    refreshRowDensities();
                    updateSidebarWidth(m_categories);
                    if (m_categories) {
                        m_categories->doItemsLayout();
                    }
                });
                connect(&Settings::changes(), &Settings::Changes::themeChanged, this, [this] {
                    refreshRichText();
                    syncAccentState();
                });
                connect(&Settings::changes(), &Settings::Changes::accentChanged, this, [this] {
                    syncAccentState();
                });
            }

            void openBackups()
            {
                clearSearchIfActive();
                m_categories->setCurrentRow(BackupsPage);
                m_stack->setCurrentIndex(BackupsPage);
                if (m_backupsScroll) {
                    if (auto* target = m_backupsScroll->findChild<QCheckBox*>(QStringLiteral("backupBeforeSaveCheckBox"))) {
                        m_backupsScroll->ensureWidgetVisible(target, 20, 40);
                        target->setFocus(Qt::OtherFocusReason);
                    }
                }
            }

            void openSectionById(const QString& sectionId)
            {
                static const QHash<QString, int> map{
                    {QStringLiteral("general"), GeneralPage},
                    {QStringLiteral("appearance"), AppearancePage},
                    {QStringLiteral("security"), SecurityPage},
                    {QStringLiteral("logos"), SiteLogosPage},
                    {QStringLiteral("browser"), BrowserPage},
                    {QStringLiteral("backups"), BackupsPage},
                    {QStringLiteral("import"), ImportExportPage},
                    {QStringLiteral("language"), LanguagePage},
                    {QStringLiteral("accessibility"), AccessibilityPage},
                    {QStringLiteral("access"), AccessibilityPage},
                    {QStringLiteral("advanced"), AdvancedPage},
                };
                const int idx = map.value(sectionId.toLower(), -1);
                if (idx >= 0 && idx < PageCount) {
                    clearSearchIfActive();
                    m_categories->setCurrentRow(idx);
                    m_stack->setCurrentIndex(idx);
                }
            }

            QFrame* cloudSyncSlotFrame() const
            {
                return m_cloudSyncSlot;
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (watched == m_stack) {
                    if (event->type() == QEvent::ChildAdded && !m_absorbQueued) {
                        m_absorbQueued = true;
                        QMetaObject::invokeMethod(
                            this,
                            [this] {
                                m_absorbQueued = false;
                                absorbExtraPages();
                            },
                            Qt::QueuedConnection);
                    }
                    return false;
                }
                if (watched == m_dialog) {
                    switch (event->type()) {
                    case QEvent::Show:
                        absorbExtraPages();
                        if (m_stack && m_stack->currentIndex() == BackupsPage && m_backupsDirty) {
                            m_backupsDirty = false;
                            refreshBackupsAsync();
                        }
                        refreshDoneButtonDirection();
                        break;
                    case QEvent::Hide:
                        m_backupsDirty = true;
                        break;
                    case QEvent::FontChange:
                        updateSidebarWidth(m_categories);
                        refreshGroupBoxMargins();
                        break;
                    case QEvent::PaletteChange:
                    case QEvent::LayoutDirectionChange:
                        refreshRichText();
                        refreshDoneButtonDirection();
                        m_categories->viewport()->update();
                        break;
                    default:
                        break;
                    }
                }
                return QObject::eventFilter(watched, event);
            }

        private:
            struct DetachedPage
            {
                QString title;
                QWidget* widget = nullptr;
            };

            struct SearchEntry
            {
                int pageIndex = 0;
                QPointer<QWidget> section;
                QPointer<QWidget> row;
                QString foldedText;
            };

            void clearSearchIfActive()
            {
                if (m_search && !m_search->text().isEmpty()) {
                    m_search->clear();
                    applySearchFilter(QString());
                }
            }

            void buildPages()
            {
                const QSignalBlocker stackBlocker(m_stack);
                const QSignalBlocker listBlocker(m_categories);

                QWidget* generalWidget = nullptr;
                QWidget* securityWidget = nullptr;
                QWidget* browserWidget = nullptr;
                QVector<DetachedPage> initialExtras;

                const int initialCount = m_stack->count();
                for (int i = 0; i < initialCount; ++i) {
                    QWidget* stacked = m_stack->widget(0);
                    QString title;
                    if (m_categories->count() > 0) {
                        std::unique_ptr<QListWidgetItem> item(m_categories->takeItem(0));
                        title = item->text();
                    }
                    m_stack->removeWidget(stacked);

                    QWidget* content = stacked;
                    auto* wrapper = qobject_cast<QScrollArea*>(stacked);
                    if (wrapper && wrapper->widget()) {
                        content = wrapper->takeWidget();
                    }
                    content->setParent(m_dialog);

                    if (i == 0) {
                        generalWidget = content;
                    } else if (i == 1) {
                        securityWidget = content;
                    } else if (content->objectName() == QLatin1String("BrowserSettingsWidget")) {
                        browserWidget = content;
                    } else {
                        initialExtras.append({title, content});
                    }

                    if (wrapper && wrapper != content) {
                        delete wrapper;
                    }
                }
                m_categories->clear();

                QWidget* generalContents = nullptr;
                if (generalWidget) {
                    if (auto* innerScroll = generalWidget->findChild<QScrollArea*>(QStringLiteral("scrollArea"))) {
                        generalContents = innerScroll->takeWidget();
                    }
                    if (!generalContents) {
                        generalContents = generalWidget->findChild<QWidget*>(QStringLiteral("scrollAreaWidgetContents"));
                    }
                }

                // Extract Reset/Import/Export buttons for Import & export page before Advanced consumes generalContents.
                QPushButton* resetButton =
                    generalContents ? generalContents->findChild<QPushButton*>(QStringLiteral("resetSettingsButton")) : nullptr;
                QPushButton* importButton =
                    generalContents ? generalContents->findChild<QPushButton*>(QStringLiteral("importSettingsButton")) : nullptr;
                QPushButton* exportButton =
                    generalContents ? generalContents->findChild<QPushButton*>(QStringLiteral("exportSettingsButton")) : nullptr;

                // Build the 10 Opus settings sections in exact order.
                buildGeneralPage(generalWidget, generalContents);
                buildAppearancePage(generalContents);
                buildSecurityPage(securityWidget);
                buildSiteLogosPage(generalContents);
                buildBrowserPage(browserWidget);
                buildBackupsPage(generalWidget, generalContents);
                buildImportExportPage(importButton, exportButton, resetButton);
                buildLanguagePage(generalWidget, generalContents);
                buildAccessibilityPage();
                buildAdvancedPage(generalWidget, generalContents, securityWidget, initialExtras);
                reapplyTabOrders();

                m_categories->setCurrentRow(GeneralPage);
                m_stack->setCurrentIndex(GeneralPage);
            }

            void recordTabOrder(const QVector<QWidget*>& order)
            {
                QVector<QPointer<QWidget>> tracked;
                tracked.reserve(order.size());
                for (QWidget* w : order) {
                    if (w) {
                        tracked.append(w);
                    }
                }
                if (!tracked.isEmpty()) {
                    m_pageTabOrders.append(std::move(tracked));
                }
                applyTabOrder(order, true);
            }

            void reapplyTabOrders()
            {
                for (const auto& tracked : std::as_const(m_pageTabOrders)) {
                    QVector<QWidget*> live;
                    live.reserve(tracked.size());
                    for (const auto& w : tracked) {
                        if (w) {
                            live.append(w.data());
                        }
                    }
                    applyTabOrder(live, true);
                }
            }

            void registerPage(const QString& title, const char* iconName, QScrollArea* page)
            {
                m_stack->addWidget(page);
                auto* item = new QListWidgetItem(icons()->icon(QLatin1String(iconName)), title);
                m_categories->addItem(item);
            }

            void buildGeneralPage(QWidget* generalWidget, QWidget* generalContents)
            {
                auto page = createScrollPage(m_stack, "qaflSettingsGeneralScroll", "qaflSettingsGeneralPage");
                m_generalScroll = page.scroll;
                makePageTitle(page, Text::tr("General"));

                auto startup = addSection(page, Text::tr("Startup and tray"), "qaflSectionStartup");
                if (auto* openToCombo = findWidget<QComboBox>(generalContents, "qaflOpenTo")) {
                    connect(openToCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [openToCombo](int idx) {
                        if (idx >= 0) {
                            Settings::setOpenTo(static_cast<Settings::OpenTo>(openToCombo->itemData(idx).toInt()));
                        }
                    });
                    addLabeledOption(page,
                                     startup,
                                     findWidget<QLabel>(generalContents, "qaflOpenToLabel"),
                                     openToCombo,
                                     Text::tr("Choose what you see after you unlock a vault."));
                }
                addCheckOption(
                    page,
                    startup,
                    findWidget<QCheckBox>(generalContents, "launchAtStartup", generalWidget),
                    Text::tr("Open Qafl automatically when you sign in to your computer."));
                addCheckOption(
                    page,
                    startup,
                    findWidget<QCheckBox>(generalContents, "systrayShowCheckBox", generalWidget),
                    Text::tr("Keep Qafl in the notification area so you can open or lock your vault quickly."));
                addCheckOption(
                    page,
                    startup,
                    findWidget<QCheckBox>(generalContents, "systrayMinimizeToTrayCheckBox", generalWidget),
                    Text::tr("Hide the window to the notification area instead of the taskbar when minimized."),
                    true);
                addCheckOption(
                    page,
                    startup,
                    findWidget<QCheckBox>(generalContents, "minimizeOnCloseCheckBox", generalWidget),
                    Text::tr("Hide Qafl to the system tray when you close the window so browser autofill and cloud "
                             "sync stay active. Choose Quit Qafl from the tray or menu to exit."),
                    true);
                addCheckOption(
                    page,
                    startup,
                    findWidget<QCheckBox>(generalContents, "systrayMinimizeOnStartup", generalWidget),
                    Text::tr("Start Qafl minimized in the background."));
                finalizeSection(startup);

                auto vaults = addSection(page, Text::tr("Vaults and saving"), "qaflSectionVaults");
                addCheckOption(
                    page,
                    vaults,
                    findWidget<QCheckBox>(generalContents, "ConfirmMoveEntryToRecycleBinCheckBox", generalWidget),
                    Text::tr("Ask before moving an item to Recently deleted."));
                addCheckOption(
                    page,
                    vaults,
                    findWidget<QCheckBox>(generalContents, "autoSaveAfterEveryChangeCheckBox", generalWidget),
                    Text::tr("Write changes to your vault file right away so edits are never lost."));
                addCheckOption(
                    page,
                    vaults,
                    findWidget<QCheckBox>(generalContents, "autoSaveOnExitCheckBox", generalWidget),
                    Text::tr("Save pending changes before locking or closing a vault."));
                addCheckSpinOption(
                    page,
                    vaults,
                    findWidget<QCheckBox>(generalContents, "rememberLastDatabasesCheckBox", generalWidget),
                    findWidget<QSpinBox>(generalContents, "rememberLastDatabasesSpinbox", generalWidget),
                    Text::tr("Keep a list of recently opened vaults on the welcome screen and in the menu."));
                addCheckOption(
                    page,
                    vaults,
                    findWidget<QCheckBox>(generalContents, "openPreviousDatabasesOnStartupCheckBox", generalWidget),
                    Text::tr("Reopen the vaults that were open the last time you closed Qafl."),
                    true);
                addCheckOption(
                    page,
                    vaults,
                    findWidget<QCheckBox>(generalContents, "rememberLastKeyFilesCheckBox", generalWidget),
                    Text::tr("Pre-fill the last key file or hardware key used to unlock each vault."),
                    true);
                finalizeSection(vaults);

                recordTabOrder(page.tabOrder);
                registerPage(Text::tr("General"), "preferences-other", page.scroll);
            }

            void buildAppearancePage(QWidget* generalContents)
            {
                auto page = createScrollPage(m_stack, "qaflSettingsAppearanceScroll", "qaflSettingsAppearancePage");
                makePageTitle(page, Text::tr("Appearance"));

                // Section 1: Theme & personalization
                auto themeSection = addSection(page, Text::tr("Theme and personalization"), "qaflSectionTheme");

                auto* previewRow = new QWidget(themeSection.card);
                previewRow->setObjectName(QStringLiteral("qaflThemePreviewCards"));
                auto* previewLayout = new QHBoxLayout(previewRow);
                previewLayout->setContentsMargins(0, 4, 0, 4);
                previewLayout->setSpacing(10);
                auto* cardLight = new ThemePreviewCard("qaflThemeCardLight", QStringLiteral("light"), MainWindow::tr("Light"), previewRow);
                cardLight->setAccessibleDescription(Text::tr("Use the light appearance."));
                auto* cardDark = new ThemePreviewCard("qaflThemeCardDark", QStringLiteral("dark"), MainWindow::tr("Dark"), previewRow);
                cardDark->setAccessibleDescription(Text::tr("Use the dark appearance."));
                auto* cardAuto = new ThemePreviewCard("qaflThemeCardAuto", QStringLiteral("auto"), Text::tr("System"), previewRow);
                cardAuto->setAccessibleDescription(Text::tr("Follow your system appearance."));
                const std::array<ThemePreviewCard*, 3> themeCards{cardLight, cardDark, cardAuto};
                for (auto* card : themeCards) {
                    previewLayout->addWidget(card, 1);
                    connect(card, &QAbstractButton::clicked, this, [mode = card->mode()] {
                        Qafl::applyThemeMode(mode);
                    });
                    page.tabOrder.append(card);
                }
                auto syncThemeCards = [themeCards] {
                    const auto mode = config()->get(Config::GUI_ApplicationTheme).toString();
                    const bool noOverride = Settings::themeOverride() == Settings::ThemeOverride::None;
                    for (auto* card : themeCards) {
                        const QSignalBlocker blocker(card);
                        card->setChecked(noOverride && card->mode() == mode);
                        card->update();
                    }
                };
                syncThemeCards();
                connect(&Settings::changes(), &Settings::Changes::themeChanged, previewRow, syncThemeCards);
                connect(&Settings::changes(), &Settings::Changes::themeOverrideChanged, previewRow, syncThemeCards);
                connect(config(), &Config::changed, previewRow, [syncThemeCards](Config::ConfigKey key) {
                    if (key == Config::GUI_ApplicationTheme) {
                        syncThemeCards();
                    }
                });
                addOptionRow(themeSection, previewRow, false);
                ++themeSection.visibleOptions;

                // Theme dropdown (keeps System/Light/Dark/High-contrast/Classic contract intact).
                auto* themeCombo = new QComboBox(themeSection.card);
                themeCombo->setObjectName(QStringLiteral("qaflTheme"));
                auto* themeLabel = new QLabel(ApplicationSettingsWidget::tr("Theme:"), themeSection.card);
                themeLabel->setObjectName(QStringLiteral("qaflThemeLabel"));
                themeCombo->addItem(Text::tr("System"), QStringLiteral("auto"));
                themeCombo->addItem(MainWindow::tr("Light"), QStringLiteral("light"));
                themeCombo->addItem(MainWindow::tr("Dark"), QStringLiteral("dark"));
                themeCombo->addItem(Text::tr("High contrast light"), QStringLiteral("high-contrast-light"));
                themeCombo->addItem(Text::tr("High contrast dark"), QStringLiteral("high-contrast-dark"));
                if (qobject_cast<MainWindow*>(m_dialog->window())) {
                    themeCombo->addItem(MainWindow::tr("Classic (Platform-native)"), QStringLiteral("classic"));
                }
                auto loadTheme = [themeCombo] {
                    const QSignalBlocker blocker(themeCombo);
                    auto value = config()->get(Config::GUI_ApplicationTheme).toString();
                    if (value != QLatin1String("classic")) {
                        switch (Settings::themeOverride()) {
                        case Settings::ThemeOverride::HighContrastLight:
                            value = QStringLiteral("high-contrast-light");
                            break;
                        case Settings::ThemeOverride::HighContrastDark:
                            value = QStringLiteral("high-contrast-dark");
                            break;
                        case Settings::ThemeOverride::None:
                            break;
                        }
                    }
                    themeCombo->setCurrentIndex(themeCombo->findData(value));
                };
                loadTheme();
                connect(&Settings::changes(), &Settings::Changes::themeOverrideChanged, themeCombo, loadTheme);
                connect(config(), &Config::changed, themeCombo, [loadTheme](Config::ConfigKey key) {
                    if (key == Config::GUI_ApplicationTheme) {
                        loadTheme();
                    }
                });
                connect(themeCombo, &QComboBox::activated, this, [this, themeCombo](int index) {
                    const auto value = themeCombo->itemData(index);
                    if (value == QStringLiteral("high-contrast-light") || value == QStringLiteral("high-contrast-dark")) {
                        Settings::setThemeOverride(value == QStringLiteral("high-contrast-light")
                                                       ? Settings::ThemeOverride::HighContrastLight
                                                       : Settings::ThemeOverride::HighContrastDark);
                        if (auto* app = kpxcApp) {
                            app->applyTheme();
                        }
                        return;
                    }
                    Settings::setThemeOverride(Settings::ThemeOverride::None);
                    if (auto* menu = m_dialog->window()->findChild<QMenu*>(QStringLiteral("menuTheme"))) {
                        for (auto* action : menu->actions()) {
                            if (action->data() == value) {
                                action->trigger();
                                return;
                            }
                        }
                    }
                    if (value != QStringLiteral("classic") && kpxcApp) {
                        config()->set(Config::GUI_ApplicationTheme, value);
                        kpxcApp->applyTheme();
                    }
                });
                addLabeledOption(
                    page,
                    themeSection,
                    themeLabel,
                    themeCombo,
                    Text::tr("Follow your system appearance, including high contrast, or choose a theme."));

                // Accent color swatches (Teal, Blue, Indigo, Slate — WCAG 2.1 AA verified).
                auto* swatchWrap = new QWidget(themeSection.card);
                swatchWrap->setObjectName(QStringLiteral("qaflAccentSwatches"));
                auto* swatchLayout = new QHBoxLayout(swatchWrap);
                swatchLayout->setContentsMargins(0, 0, 0, 0);
                swatchLayout->setSpacing(6);
                auto* swatchGroup = new QButtonGroup(swatchWrap);
                swatchGroup->setExclusive(true);
                struct SwatchSpec
                {
                    const char* objectName;
                    Settings::Accent accent;
                    QString label;
                };
                const std::array<SwatchSpec, 4> specs{{
                    {"qaflAccentTeal", Settings::Accent::Teal, Text::tr("Teal")},
                    {"qaflAccentBlue", Settings::Accent::Blue, Text::tr("Blue")},
                    {"qaflAccentIndigo", Settings::Accent::Indigo, Text::tr("Indigo")},
                    {"qaflAccentSlate", Settings::Accent::Slate, Text::tr("Slate")},
                }};
                for (const auto& spec : specs) {
                    auto* btn = new AccentSwatchButton(
                        spec.objectName,
                        spec.accent,
                        spec.label,
                        Text::tr("Use %1 as the Qafl accent color.").arg(spec.label),
                        swatchWrap);
                    swatchGroup->addButton(btn);
                    swatchLayout->addWidget(btn);
                    m_accentButtons.append(btn);
                    connect(btn, &QAbstractButton::clicked, this, [accent = spec.accent] {
                        Settings::setAccent(accent);
                    });
                    page.tabOrder.append(btn);
                }
                auto* accentRow = addSettingsRow(
                    page,
                    themeSection,
                    Text::tr("Accent color"),
                    Text::tr("Teal is Qafl's identity; all presets pass WCAG contrast checks in Light and Dark themes."),
                    swatchWrap);
                m_accentCaption = accentRow ? accentRow->findChild<QLabel*>(QStringLiteral("qaflRowDescription")) : nullptr;
                syncAccentState();

                // Neutrals (Warm sand / Night teal vs Cool grey / Charcoal).
                m_neutrals = new QComboBox(themeSection.card);
                m_neutrals->setObjectName(QStringLiteral("qaflNeutrals"));
                auto* neutralsLabel = new QLabel(ApplicationSettingsWidget::tr("Neutrals:"), themeSection.card);
                neutralsLabel->setObjectName(QStringLiteral("qaflNeutralsLabel"));
                m_neutrals->addItem(ApplicationSettingsWidget::tr("Warm sand / Night teal"),
                                    int(Settings::Neutrals::Warm));
                m_neutrals->addItem(ApplicationSettingsWidget::tr("Cool grey / Charcoal"),
                                    int(Settings::Neutrals::Cool));
                m_neutrals->setCurrentIndex(m_neutrals->findData(int(Settings::neutrals())));
                connect(m_neutrals, &QComboBox::currentIndexChanged, this, [this](int index) {
                    Settings::setNeutrals(static_cast<Settings::Neutrals>(m_neutrals->itemData(index).toInt()));
                });
                addLabeledOption(
                    page,
                    themeSection,
                    neutralsLabel,
                    m_neutrals,
                    Text::tr("Switch between warm sand and night teal or cool grey and charcoal surfaces."));

                // Density segmented pill (Comfortable | Compact).
                m_densitySeg = new SettingsSegmented(themeSection.card);
                m_densitySeg->setObjectName(QStringLiteral("qaflDensitySegmented"));
                auto* comfBtn = m_densitySeg->addSegment(
                    QStringLiteral("qaflDensityComfortable"),
                    Text::tr("Comfortable"),
                    int(Settings::Density::Comfortable),
                    Text::tr("Use two-line item rows with generous spacing."));
                auto* compBtn = m_densitySeg->addSegment(
                    QStringLiteral("qaflDensityCompact"),
                    Text::tr("Compact"),
                    int(Settings::Density::Compact),
                    Text::tr("Show more items on screen with tighter spacing."));
                connect(comfBtn, &QToolButton::clicked, this, [] {
                    Settings::setDensity(Settings::Density::Comfortable);
                });
                connect(compBtn, &QToolButton::clicked, this, [] {
                    Settings::setDensity(Settings::Density::Compact);
                });
                connect(&Settings::changes(), &Settings::Changes::densityChanged, m_densitySeg, [this] {
                    m_densitySeg->setCurrentValue(int(Settings::density()));
                });
                m_densitySeg->setCurrentValue(int(Settings::density()));
                addSettingsRow(page,
                               themeSection,
                               Text::tr("Density"),
                               Text::tr("Choose comfortable two-line rows or a tighter compact layout."),
                               m_densitySeg);
                page.tabOrder.append(comfBtn);
                page.tabOrder.append(compBtn);

                // Interface Zoom / Text Size (85%..150% live slider + -/+ + Reset).
                m_appearanceZoom = new ZoomControl(QStringLiteral("qaflZoom"), themeSection.card);
                addSettingsRow(page,
                               themeSection,
                               Text::tr("Interface zoom"),
                               Text::tr("Scale text and controls across Qafl. Shortcuts: Ctrl++ / Ctrl+- / Ctrl+0."),
                               m_appearanceZoom);
                m_appearanceZoom->appendToTabOrder(page.tabOrder);
                finalizeSection(themeSection);

                // Section 2: List, icons & typography
                auto listSection = addSection(page, Text::tr("List, icons and typography"), "qaflSectionList");
                if (auto* fontMode = findWidget<QComboBox>(generalContents, "qaflFontMode")) {
                    connect(fontMode, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [fontMode](int idx) {
                        if (idx >= 0) {
                            Settings::setFontMode(static_cast<Settings::FontMode>(fontMode->itemData(idx).toInt()));
                        }
                    });
                    addLabeledOption(
                        page,
                        listSection,
                        findWidget<QLabel>(generalContents, "qaflFontModeLabel"),
                        fontMode,
                        Text::tr("Use the bundled IBM Plex font family or fall back to your system font."));
                }
                addLabeledOption(
                    page,
                    listSection,
                    findWidget<QLabel>(generalContents, "fontSizeLabel"),
                    findWidget<QComboBox>(generalContents, "fontSizeComboBox"),
                    Text::tr("Base text size offset combined with Interface zoom."));
                if (auto* listStyle = findWidget<QComboBox>(generalContents, "qaflListStyle")) {
                    connect(listStyle, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [listStyle](int idx) {
                        if (idx >= 0) {
                            Settings::setListStyle(static_cast<Settings::ListStyle>(listStyle->itemData(idx).toInt()));
                        }
                    });
                    addLabeledOption(
                        page,
                        listSection,
                        findWidget<QLabel>(generalContents, "qaflListStyleLabel"),
                        listStyle,
                        Text::tr("Display items as two-line cards with a side details panel, or as classic columns."));
                }
                if (auto* iconStyle = findWidget<QComboBox>(generalContents, "qaflIconStyle")) {
                    connect(iconStyle, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [iconStyle](int idx) {
                        if (idx >= 0) {
                            Settings::setIconStyle(static_cast<Settings::IconStyle>(iconStyle->itemData(idx).toInt()));
                        }
                    });
                    addLabeledOption(
                        page,
                        listSection,
                        findWidget<QLabel>(generalContents, "qaflIconStyleLabel"),
                        iconStyle,
                        Text::tr("Use Qafl's monochrome outline icons or KeePassXC's classic colored icons."));
                }
                if (auto* letterTiles = findWidget<QComboBox>(generalContents, "qaflLetterTiles")) {
                    connect(letterTiles, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [letterTiles](int idx) {
                        if (idx >= 0) {
                            Settings::setLetterTiles(static_cast<Settings::LetterTiles>(letterTiles->itemData(idx).toInt()));
                        }
                    });
                    addLabeledOption(
                        page,
                        listSection,
                        findWidget<QLabel>(generalContents, "qaflLetterTilesLabel"),
                        letterTiles,
                        Text::tr("Show colored monogram tiles for items that do not have a custom icon."));
                }
                auto* customFolderIcons = new QCheckBox(Text::tr("Show custom folder icons"), listSection.card);
                customFolderIcons->setObjectName(QStringLiteral("qaflShowCustomFolderIcons"));
                customFolderIcons->setChecked(Settings::showCustomFolderIcons());
                connect(customFolderIcons, &QCheckBox::toggled, this, &Settings::setShowCustomFolderIcons);
                connect(&Settings::changes(), &Settings::Changes::folderIconsChanged, customFolderIcons, [customFolderIcons] {
                    const QSignalBlocker blocker(customFolderIcons);
                    customFolderIcons->setChecked(Settings::showCustomFolderIcons());
                });
                addCheckOption(
                    page,
                    listSection,
                    customFolderIcons,
                    Text::tr("Use imported or custom folder icons in the sidebar instead of Qafl's clean outline folders."));
                addCheckOption(
                    page,
                    listSection,
                    findWidget<QCheckBox>(generalContents, "colorPasswordsCheckBox"),
                    Text::tr("Highlight letters, digits, and symbols in different colors so passwords are easier to read."));
                addCheckOption(
                    page,
                    listSection,
                    findWidget<QCheckBox>(generalContents, "monospaceNotesCheckBox"),
                    Text::tr("Display item notes in a fixed-width font for aligned text and recovery codes."));
                auto* classicSearches = new QCheckBox(Text::tr("Built-in searches (classic)"), listSection.card);
                classicSearches->setObjectName(QStringLiteral("qaflClassicSidebarSearches"));
                classicSearches->setChecked(Settings::classicSidebarSearches());
                connect(classicSearches, &QCheckBox::toggled, this, &Settings::setClassicSidebarSearches);
                addCheckOption(
                    page,
                    listSection,
                    classicSearches,
                    Text::tr("Show built-in saved searches such as Expired and Weak in the sidebar."));
                finalizeSection(listSection);

                recordTabOrder(page.tabOrder);
                registerPage(Text::tr("Appearance"), "preferences-desktop-icons", page.scroll);
            }

            void buildSecurityPage(QWidget* securityWidget)
            {
                auto page = createScrollPage(m_stack, "qaflSettingsSecurityScroll", "qaflSettingsSecurityPage");
                makePageTitle(page, Text::tr("Security & privacy"));

                auto unlockSec = addSection(page, Text::tr("Unlock and Windows Hello"), "qaflSectionUnlock");
                m_unlockPresetSeg = new SettingsSegmented(unlockSec.card);
                m_unlockPresetSeg->setObjectName(QStringLiteral("qaflUnlockPresetSegmented"));
                auto* convenientBtn = m_unlockPresetSeg->addSegment(
                    QStringLiteral("qaflUnlockPresetConvenient"),
                    Text::tr("Convenient"),
                    int(Settings::UnlockPreset::Convenient),
                    unlockPresetDescription(Settings::UnlockPreset::Convenient));
                auto* balancedBtn = m_unlockPresetSeg->addSegment(
                    QStringLiteral("qaflUnlockPresetBalanced"),
                    Text::tr("Balanced"),
                    int(Settings::UnlockPreset::Balanced),
                    unlockPresetDescription(Settings::UnlockPreset::Balanced));
                auto* strictBtn = m_unlockPresetSeg->addSegment(
                    QStringLiteral("qaflUnlockPresetStrict"),
                    Text::tr("Strict"),
                    int(Settings::UnlockPreset::Strict),
                    unlockPresetDescription(Settings::UnlockPreset::Strict));

                m_quickUnlockCheck = findWidget<QCheckBox>(securityWidget, "quickUnlockCheckBox");
                const auto applyPresetChoice = [this](Settings::UnlockPreset preset) {
                    if (preset != Settings::UnlockPreset::Strict) {
                        m_lastBiometricPreset = preset;
                    }
                    Settings::setUnlockPreset(preset);
                    if (m_quickUnlockCheck && !config()->isManaged(Config::Security_QuickUnlock)
                        && getQuickUnlock()->isAvailable()) {
                        const bool wantQuick = preset != Settings::UnlockPreset::Strict;
                        if (m_quickUnlockCheck->isChecked() != wantQuick) {
                            const QSignalBlocker blocker(m_quickUnlockCheck);
                            m_quickUnlockCheck->setChecked(wantQuick);
                        }
                        config()->set(Config::Security_QuickUnlock, wantQuick);
                    }
                    syncUnlockPresetState();
                };
                connect(convenientBtn, &QToolButton::clicked, this, [applyPresetChoice] {
                    applyPresetChoice(Settings::UnlockPreset::Convenient);
                });
                connect(balancedBtn, &QToolButton::clicked, this, [applyPresetChoice] {
                    applyPresetChoice(Settings::UnlockPreset::Balanced);
                });
                connect(strictBtn, &QToolButton::clicked, this, [applyPresetChoice] {
                    applyPresetChoice(Settings::UnlockPreset::Strict);
                });
                connect(&Settings::changes(), &Settings::Changes::unlockPresetChanged, m_unlockPresetSeg, [this] {
                    syncUnlockPresetState();
                });

                auto* presetRow = addSettingsRow(
                    page,
                    unlockSec,
                    Text::tr("Unlock policy"),
                    unlockPresetDescription(Settings::unlockPreset()),
                    m_unlockPresetSeg);
                m_unlockPresetCaption = presetRow->findChild<QLabel*>(QStringLiteral("qaflRowDescription"));
                page.tabOrder.append(convenientBtn);
                page.tabOrder.append(balancedBtn);
                page.tabOrder.append(strictBtn);

                if (m_quickUnlockCheck) {
                    connect(m_quickUnlockCheck, &QCheckBox::toggled, this, [this](bool checked) {
                        if (!checked) {
                            if (Settings::unlockPreset() != Settings::UnlockPreset::Strict) {
                                Settings::setUnlockPreset(Settings::UnlockPreset::Strict);
                            }
                        } else if (Settings::unlockPreset() == Settings::UnlockPreset::Strict) {
                            Settings::setUnlockPreset(m_lastBiometricPreset);
                        }
                        syncUnlockPresetState();
                    });
                }
                addCheckOption(
                    page,
                    unlockSec,
                    m_quickUnlockCheck,
                    Text::tr("Unlock an already-opened vault with Windows Hello or Touch ID instead of retyping your master password."));
                syncUnlockPresetState();
                finalizeSection(unlockSec);

                auto locking = addSection(page, Text::tr("Clipboard and locking"), "qaflSectionLocking");
                addCheckSpinOption(
                    page,
                    locking,
                    findWidget<QCheckBox>(securityWidget, "clearClipboardCheckBox"),
                    findWidget<QSpinBox>(securityWidget, "clearClipboardSpinBox"),
                    Text::tr("Erase copied usernames and passwords from the clipboard after this many seconds."));
                addCheckSpinOption(
                    page,
                    locking,
                    findWidget<QCheckBox>(securityWidget, "lockDatabaseIdleCheckBox"),
                    findWidget<QSpinBox>(securityWidget, "lockDatabaseIdleSpinBox"),
                    Text::tr("Lock all open vaults after you stop using your computer for this long."));
                addCheckOption(
                    page,
                    locking,
                    findWidget<QCheckBox>(securityWidget, "lockDatabaseOnScreenLockCheckBox"),
                    Text::tr("Lock your vaults immediately when your computer locks, sleeps, or you close the lid."));
                addCheckOption(
                    page,
                    locking,
                    findWidget<QCheckBox>(securityWidget, "lockDatabasesOnUserSwitchCheckBox"),
                    Text::tr("Lock your vaults when switching to another user account."));
                addCheckOption(
                    page,
                    locking,
                    findWidget<QCheckBox>(securityWidget, "lockDatabaseMinimizeCheckBox"),
                    Text::tr("Lock open vaults whenever you minimize Qafl."));
                finalizeSection(locking);

                auto privacy = addSection(page, Text::tr("Privacy and masking"), "qaflSectionPrivacy");
                addCheckOption(
                    page,
                    privacy,
                    findWidget<QCheckBox>(securityWidget, "passwordsHiddenCheckBox"),
                    Text::tr("Keep passwords masked by default while creating or editing an item."));
                addCheckOption(
                    page,
                    privacy,
                    findWidget<QCheckBox>(securityWidget, "passwordPreviewCleartextCheckBox"),
                    Text::tr("Hide passwords in the details card until you reveal them."));
                addCheckOption(
                    page,
                    privacy,
                    findWidget<QCheckBox>(securityWidget, "hideTotpCheckBox"),
                    Text::tr("Hide one-time verification codes in the details card until you reveal them."));
                addCheckOption(
                    page,
                    privacy,
                    findWidget<QCheckBox>(securityWidget, "hideNotesCheckBox"),
                    Text::tr("Hide item notes in the details card until you choose to view them."));
                finalizeSection(privacy);

                // Post-quantum reassurance callout.
                auto* pqCard = new QFrame(page.column);
                pqCard->setObjectName(QStringLiteral("qaflQuantumCallout"));
                pqCard->setProperty("qaflSettingsCallout", QStringLiteral("info"));
                auto* pqLayout = new QVBoxLayout(pqCard);
                pqLayout->setContentsMargins(16, 14, 16, 14);
                pqLayout->setSpacing(4);
                auto* pqTitle = new QLabel(Text::tr("About quantum computers"), pqCard);
                pqTitle->setTextFormat(Qt::PlainText);
                pqTitle->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                Type::apply(pqTitle, Type::bodyStrong);
                pqLayout->addWidget(pqTitle);
                pqLayout->addWidget(makeCaption(
                    pqCard,
                    Text::tr("Your vault file uses symmetric encryption (AES-256 or ChaCha20 with Argon2id). "
                             "Known quantum attacks do not break these at this key size, so there is nothing to change.")));
                page.layout->addWidget(pqCard);

                recordTabOrder(page.tabOrder);
                registerPage(Text::tr("Security & privacy"), "security-high", page.scroll);
            }

            void buildSiteLogosPage(QWidget* generalContents)
            {
                auto page = createScrollPage(m_stack, "qaflSettingsLogosScroll", "qaflSettingsLogosPage");
                makePageTitle(page, Text::tr("Site logos"));

                auto logos = addSection(page, Text::tr("Logo sources"), "qaflSectionLogos");
                auto* catalogBadge = new QLabel(Text::tr("Always on (offline)"), logos.card);
                catalogBadge->setProperty("qaflSecondary", true);
                Type::apply(catalogBadge, Type::captionStrong);
                addSettingsRow(
                    page,
                    logos,
                    Text::tr("Show logos from Qafl's built-in catalog"),
                    Text::tr("Offline. Matches website addresses on this device without contacting any server."),
                    catalogBadge);

#ifdef KPXC_FEATURE_NETWORK
                if (auto* fetchCheck = findWidget<QCheckBox>(generalContents, "qaflFetchSiteLogos")) {
                    connect(fetchCheck, &QCheckBox::toggled, this, &Settings::setFetchSiteLogos);
                    addCheckOption(page, logos, fetchCheck, Settings::fetchSiteLogosDescription());
                }
                auto* getLogos = new QPushButton(SiteLogos::backfillTitle(), logos.card);
                getLogos->setObjectName(QStringLiteral("qaflBackfillSiteLogosButton"));
                getLogos->setAccessibleName(SiteLogos::backfillTitle());
                getLogos->setAccessibleDescription(
                    Text::tr("Download missing website logos for items in the current vault."));
                addSettingsRow(page,
                               logos,
                               Text::tr("Download missing logos"),
                               Text::tr("Fetch logos for items in the active vault that have no built-in match."),
                               getLogos);
                page.tabOrder.append(getLogos);

                auto* window = qobject_cast<MainWindow*>(m_dialog->window());
                auto* tabs = window ? window->findChild<DatabaseTabWidget*>(QStringLiteral("tabWidget")) : nullptr;
                const auto refreshBackfill = [tabs, getLogos] {
                    getLogos->setEnabled(tabs && SiteLogos::canFetchForVault(tabs->currentDatabaseWidget()));
                };
                if (tabs) {
                    connect(tabs, &DatabaseTabWidget::activeDatabaseChanged, getLogos, refreshBackfill);
                    connect(tabs, &DatabaseTabWidget::databaseLocked, getLogos, refreshBackfill);
                    connect(tabs, &DatabaseTabWidget::databaseUnlocked, getLogos, refreshBackfill);
                    connect(getLogos, &QPushButton::clicked, tabs, [tabs] {
                        SiteLogos::backfillVault(tabs->currentDatabaseWidget());
                    });
                }
                refreshBackfill();

                auto* clearCache = new QPushButton(Text::tr("Clear cached logos"), logos.card);
                clearCache->setObjectName(QStringLiteral("qaflClearLogoCacheButton"));
                clearCache->setProperty("qaflDialogAction", QStringLiteral("secondary"));
                clearCache->setAccessibleName(Text::tr("Clear cached logos"));
                clearCache->setAccessibleDescription(
                    Text::tr("Remove website logos stored locally in the 30-day cache."));
                connect(clearCache, &QPushButton::clicked, clearCache, [clearCache] {
                    SiteLogos::clearLogoCache();
                    clearCache->setText(Text::tr("Cleared cached logos"));
                });
                addSettingsRow(page,
                               logos,
                               Text::tr("Cached website logos"),
                               Text::tr("Fetched logos are stored locally for 30 days, then checked again."),
                               clearCache);
                page.tabOrder.append(clearCache);
#else
                Q_UNUSED(generalContents);
#endif
                finalizeSection(logos);

                auto labSection = addSection(page, Text::tr("Try a website address"), "qaflSectionLogoLab");
                auto* lab = new OfflineLogoLab(labSection.card);
                addOptionRow(labSection, lab, false);
                ++labSection.visibleOptions;
                lab->appendToTabOrder(page.tabOrder);
                finalizeSection(labSection);

                recordTabOrder(page.tabOrder);
                registerPage(Text::tr("Site logos"), "favicon-download", page.scroll);
            }

            void buildBrowserPage(QWidget* browserWidget)
            {
                auto page = createScrollPage(m_stack, "qaflSettingsBrowserScroll", "qaflSettingsBrowserPage");
                makePageTitle(page, Text::tr("Browser & passkeys"));
                m_browserColumn = page.column;
                m_browserLayout = page.layout;

                if (browserWidget) {
                    attachBrowserWidget(browserWidget);
                } else {
                    m_browserUnavailableLabel =
                        makeCaption(page.column, Text::tr("Browser integration is not included in this build."));
                    page.layout->addWidget(m_browserUnavailableLabel);
                }
                registerPage(Text::tr("Browser & passkeys"), "passkey", page.scroll);
            }

            void attachBrowserWidget(QWidget* browserWidget)
            {
                if (!browserWidget || !m_browserLayout) {
                    return;
                }
                if (m_browserUnavailableLabel) {
                    m_browserUnavailableLabel->hide();
                }
                m_browserWidget = browserWidget;
                browserWidget->setParent(m_browserColumn);
                browserWidget->show();
                polishUpstreamWidgets(browserWidget);
                m_browserLayout->addWidget(browserWidget);
            }

            void buildBackupsPage(QWidget* generalWidget, QWidget* generalContents)
            {
                auto page = createScrollPage(m_stack, "qaflSettingsBackupsScroll", "qaflSettingsBackupsPage");
                m_backupsScroll = page.scroll;
                makePageTitle(page, Text::tr("Backups & sync"));

                auto autoBackups = addSection(page, Text::tr("Automatic backups"), "qaflSectionBackups");
                addCheckOption(
                    page,
                    autoBackups,
                    findWidget<QCheckBox>(generalContents, "backupBeforeSaveCheckBox", generalWidget),
                    Text::tr("Create a backup copy of your vault file before every save."));
                addBackupPathOption(
                    page,
                    autoBackups,
                    findWidget<QLabel>(generalContents, "label", generalWidget),
                    findWidget<QLineEdit>(generalContents, "backupFilePath", generalWidget),
                    findWidget<QPushButton>(generalContents, "backupFilePathPicker", generalWidget),
                    Text::tr("Folder and filename pattern for automatic backups. Use {DB_FILENAME} for the vault name."));
                addCheckOption(
                    page,
                    autoBackups,
                    findWidget<QCheckBox>(generalContents, "autoReloadOnChangeCheckBox", generalWidget),
                    Text::tr("Reload your vault automatically when it changes on disk from another device."));
                finalizeSection(autoBackups);

                // Recent backups list (scanned asynchronously off the GUI thread).
                auto history = addSection(page, Text::tr("Recent backups"), "qaflSectionBackupHistory");
                m_backupList = new QListWidget(history.card);
                m_backupList->setObjectName(QStringLiteral("qaflSettingsBackupList"));
                m_backupList->setAccessibleName(Text::tr("Recent backups"));
                m_backupList->setAccessibleDescription(Text::tr("Local backup files found for the current vault."));
                m_backupList->setMinimumHeight(84);
                m_backupList->setMaximumHeight(164);
                addOptionRow(history, m_backupList, false);
                ++history.visibleOptions;
                page.tabOrder.append(m_backupList);

                m_restoreBackupButton = new QPushButton(Text::tr("Restore as a copy…"), history.card);
                m_restoreBackupButton->setObjectName(QStringLiteral("qaflSettingsRestoreBackupButton"));
                m_restoreBackupButton->setProperty("qaflDialogAction", QStringLiteral("secondary"));
                m_restoreBackupButton->setAccessibleName(Text::tr("Restore as a copy"));
                m_restoreBackupButton->setAccessibleDescription(
                    Text::tr("Open the selected backup as a separate copy without modifying your current vault."));
                m_restoreBackupButton->setEnabled(false);
                connect(m_restoreBackupButton, &QPushButton::clicked, this, [this] {
                    const auto* item = m_backupList ? m_backupList->currentItem() : nullptr;
                    const QString srcPath = item ? item->data(Qt::UserRole).toString() : QString();
                    if (srcPath.isEmpty() || !QFileInfo::exists(srcPath)) {
                        return;
                    }
                    const QFileInfo srcInfo(srcPath);
                    const QString stamp = QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyyMMdd-HHmmss"));
                    const QString copyPath = srcInfo.dir().filePath(
                        QStringLiteral("%1-restored-copy-%2.kdbx").arg(srcInfo.completeBaseName(), stamp));
                    if (QFile::copy(srcPath, copyPath)) {
                        if (auto* mw = qobject_cast<MainWindow*>(m_dialog->window())) {
                            if (auto* tabs = mw->findChild<DatabaseTabWidget*>(QStringLiteral("tabWidget"))) {
                                tabs->addDatabaseTab(copyPath);
                            }
                        }
                    }
                });
                addSettingsRow(
                    page,
                    history,
                    Text::tr("Non-destructive restore"),
                    Text::tr("Opens the chosen backup next to your current vault so nothing is overwritten."),
                    m_restoreBackupButton);
                page.tabOrder.append(m_restoreBackupButton);
                finalizeSection(history);

                // Cloud sync & synced-folder slot wired to CloudSyncManager.
                auto syncSection = addSection(page, Text::tr("Cloud sync and synced folders"), "qaflSectionCloudSync");
                m_cloudSyncSlot = syncSection.card;
                m_cloudSyncSlot->setObjectName(QStringLiteral("qaflCloudSyncSlot"));
#ifdef KPXC_FEATURE_NETWORK
                auto* cloudHost = new QWidget(syncSection.card);
                cloudHost->setObjectName(QStringLiteral("qaflCloudSyncPanel"));
                auto* cloudLayout = new QVBoxLayout(cloudHost);
                cloudLayout->setContentsMargins(0, 0, 0, 0);
                cloudLayout->setSpacing(12);

                const QString privacyNoteText =
                    Text::tr("Zero-knowledge sync: only your encrypted KDBX 4 vault file is uploaded. Cloud "
                             "providers cannot read your passwords, and KeePassDX or Strongbox on mobile can open "
                             "the same vault.");

                // 1) Top Storage Mode 3-segment selector: Local only | Cloud + Local | Cloud only
                auto* modeRow = new QHBoxLayout();
                modeRow->setContentsMargins(0, 0, 0, 0);
                modeRow->setSpacing(10);
                auto* modeLabel = new QLabel(Text::tr("Storage mode"), cloudHost);
                modeLabel->setTextFormat(Qt::PlainText);
                Type::apply(modeLabel, Type::bodyStrong);
                auto* storageModeSeg = new SettingsSegmented(cloudHost);
                storageModeSeg->setObjectName(QStringLiteral("qaflCloudStorageModeSeg"));
                storageModeSeg->addSegment(
                    QStringLiteral("qaflCloudModeLocal"),
                    Text::tr("Local only"),
                    static_cast<int>(Qafl::Cloud::StorageMode::LocalOnly),
                    Text::tr("Keep this vault strictly on this PC with no cloud sync."));
                storageModeSeg->addSegment(
                    QStringLiteral("qaflCloudModeCloudLocal"),
                    Text::tr("Cloud + Local"),
                    static_cast<int>(Qafl::Cloud::StorageMode::CloudAndLocal),
                    Text::tr("Recommended: instant local vault plus automatic zero-knowledge cloud sync."));
                storageModeSeg->addSegment(
                    QStringLiteral("qaflCloudModeCloudOnly"),
                    Text::tr("Cloud only"),
                    static_cast<int>(Qafl::Cloud::StorageMode::CloudOnly),
                    Text::tr("Keep this vault in your cloud provider and wipe temporary local cache on lock."));
                modeRow->addWidget(modeLabel);
                modeRow->addStretch(1);
                modeRow->addWidget(storageModeSeg);
                cloudLayout->addLayout(modeRow);

                auto* modeCaption = makeCaption(cloudHost, {});
                modeCaption->setObjectName(QStringLiteral("qaflCloudModeCaption"));
                cloudLayout->addWidget(modeCaption);

                // 2) Active vault status row
                auto* statusRow = new QHBoxLayout();
                statusRow->setContentsMargins(0, 0, 0, 0);
                statusRow->setSpacing(10);
                auto* statusCol = new QVBoxLayout();
                statusCol->setContentsMargins(0, 0, 0, 0);
                statusCol->setSpacing(2);
                auto* statusTitle = new QLabel(cloudHost);
                statusTitle->setObjectName(QStringLiteral("qaflCloudStatusTitle"));
                statusTitle->setTextFormat(Qt::PlainText);
                statusTitle->setWordWrap(true);
                Type::apply(statusTitle, Type::bodyStrong);
                auto* statusDetail = makeCaption(cloudHost, {});
                statusDetail->setObjectName(QStringLiteral("qaflCloudStatusDetail"));
                statusCol->addWidget(statusTitle);
                statusCol->addWidget(statusDetail);

                auto* statusPill = new QLabel(cloudHost);
                statusPill->setObjectName(QStringLiteral("qaflCloudStatusPill"));
                statusPill->setTextFormat(Qt::PlainText);
                statusPill->setAlignment(Qt::AlignCenter);
                statusPill->setContentsMargins(8, 2, 8, 2);
                Type::apply(statusPill, Type::badge);

                auto* syncNowBtn = new QPushButton(Text::tr("Sync now"), cloudHost);
                syncNowBtn->setObjectName(QStringLiteral("qaflCloudSyncNowButton"));
                syncNowBtn->setProperty("qaflDialogAction", QStringLiteral("primary"));
                syncNowBtn->setAutoDefault(false);
                syncNowBtn->setAccessibleDescription(privacyNoteText);
                auto* disconnectBtn = new QPushButton(Text::tr("Disconnect"), cloudHost);
                disconnectBtn->setObjectName(QStringLiteral("qaflCloudDisconnectButton"));
                disconnectBtn->setProperty("qaflSecondaryButton", true);
                disconnectBtn->setAutoDefault(false);
                disconnectBtn->setAccessibleDescription(privacyNoteText);

                statusRow->addLayout(statusCol, 1);
                statusRow->addWidget(statusPill, 0, Qt::AlignVCenter);
                statusRow->addWidget(syncNowBtn, 0, Qt::AlignVCenter);
                statusRow->addWidget(disconnectBtn, 0, Qt::AlignVCenter);
                cloudLayout->addLayout(statusRow);

                // 3) 1-Click Instant Detected Synced Folder Banner (zero OAuth setup!)
                auto* quickFolderBanner = new QWidget(cloudHost);
                quickFolderBanner->setObjectName(QStringLiteral("qaflCloudQuickFolderBanner"));
                auto* quickFolderRow = new QHBoxLayout(quickFolderBanner);
                quickFolderRow->setContentsMargins(0, 0, 0, 0);
                quickFolderRow->setSpacing(8);
                auto* quickFolderLabel = makeCaption(quickFolderBanner, {});
                quickFolderLabel->setObjectName(QStringLiteral("qaflCloudQuickFolderLabel"));
                auto* quickFolderBtn = new QPushButton(quickFolderBanner);
                quickFolderBtn->setObjectName(QStringLiteral("qaflCloudQuickFolderButton"));
                quickFolderBtn->setProperty("qaflDialogAction", QStringLiteral("primary"));
                quickFolderBtn->setAutoDefault(false);
                quickFolderBtn->setAccessibleDescription(
                    Text::tr("Detected on this PC — instant sync with no sign-in setup required."));
                quickFolderRow->addWidget(quickFolderLabel, 1);
                quickFolderRow->addWidget(quickFolderBtn, 0, Qt::AlignVCenter);
                quickFolderBanner->hide();
                cloudLayout->addWidget(quickFolderBanner);

                // 4) Provider selector + setup stack
                auto* providerWrap = new QWidget(cloudHost);
                providerWrap->setObjectName(QStringLiteral("qaflCloudProviderWrap"));
                auto* providerWrapLayout = new QVBoxLayout(providerWrap);
                providerWrapLayout->setContentsMargins(0, 0, 0, 0);
                providerWrapLayout->setSpacing(10);

                auto* pickerRow = new QHBoxLayout();
                pickerRow->setContentsMargins(0, 0, 0, 0);
                pickerRow->setSpacing(8);
                auto* pickerLabel = new QLabel(Text::tr("Sync provider"), providerWrap);
                pickerLabel->setTextFormat(Qt::PlainText);
                Type::apply(pickerLabel, Type::bodyStrong);
                auto* providerCombo = new QComboBox(providerWrap);
                providerCombo->setObjectName(QStringLiteral("qaflCloudProviderCombo"));
                providerCombo->setAccessibleName(pickerLabel->text());
                providerCombo->setAccessibleDescription(privacyNoteText);
                providerCombo->addItem(Text::tr("Synced folder (OneDrive, Dropbox, Google Drive)"),
                                       static_cast<int>(Qafl::Cloud::ProviderType::SyncedFolder));
                providerCombo->addItem(Text::tr("Google Drive"),
                                       static_cast<int>(Qafl::Cloud::ProviderType::GoogleDrive));
                providerCombo->addItem(Text::tr("Dropbox"), static_cast<int>(Qafl::Cloud::ProviderType::Dropbox));
                providerCombo->addItem(Text::tr("WebDAV / Nextcloud"),
                                       static_cast<int>(Qafl::Cloud::ProviderType::WebDav));
                pickerLabel->setBuddy(providerCombo);
                pickerRow->addWidget(pickerLabel);
                pickerRow->addWidget(providerCombo, 1);
                providerWrapLayout->addLayout(pickerRow);

                auto* providerStack = new QStackedWidget(providerWrap);
                providerStack->setObjectName(QStringLiteral("qaflCloudProviderStack"));

                // Page 0: Synced Folder (zero-OAuth)
                auto* folderPage = new QWidget(providerStack);
                auto* folderLayout = new QVBoxLayout(folderPage);
                folderLayout->setContentsMargins(0, 0, 0, 0);
                folderLayout->setSpacing(8);
                auto* folderCombo = new QComboBox(folderPage);
                folderCombo->setObjectName(QStringLiteral("qaflCloudSyncedFolderCombo"));
                folderCombo->setAccessibleName(Text::tr("Synced folder (OneDrive, Dropbox, Google Drive)"));
                folderCombo->setAccessibleDescription(privacyNoteText);
                auto* folderPinNote = makeCaption(folderPage, {});
                folderPinNote->setObjectName(QStringLiteral("qaflCloudFolderPinNote"));
                auto* connectFolderBtn = new QPushButton(Text::tr("Use synced folder"), folderPage);
                connectFolderBtn->setObjectName(QStringLiteral("qaflCloudConnectFolderButton"));
                connectFolderBtn->setProperty("qaflSecondaryButton", true);
                connectFolderBtn->setAutoDefault(false);
                connectFolderBtn->setAccessibleDescription(privacyNoteText);
                auto* folderActionRow = new QHBoxLayout();
                folderActionRow->setContentsMargins(0, 0, 0, 0);
                folderActionRow->addWidget(folderCombo, 1);
                folderActionRow->addWidget(connectFolderBtn);
                folderLayout->addLayout(folderActionRow);
                folderLayout->addWidget(folderPinNote);
                providerStack->addWidget(folderPage);

                // Page 1: OAuth 2.0 PKCE (Google Drive / Dropbox / OneDrive)
                auto* oauthPage = new QWidget(providerStack);
                auto* oauthLayout = new QVBoxLayout(oauthPage);
                oauthLayout->setContentsMargins(0, 0, 0, 0);
                oauthLayout->setSpacing(8);
                auto* oauthInfo = makeCaption(
                    oauthPage,
                    Text::tr("Signs in through your default browser using OAuth 2.0 + PKCE. Tokens are stored "
                             "encrypted with your OS keychain (Windows DPAPI)."));

                auto* oauthActionRow = new QHBoxLayout();
                oauthActionRow->setContentsMargins(0, 0, 0, 0);
                oauthActionRow->setSpacing(8);
                auto* oauthSignInBtn = new QPushButton(Text::tr("Sign in with browser…"), oauthPage);
                oauthSignInBtn->setObjectName(QStringLiteral("qaflCloudOAuthSignInButton"));
                oauthSignInBtn->setProperty("qaflDialogAction", QStringLiteral("primary"));
                oauthSignInBtn->setAutoDefault(false);
                oauthSignInBtn->setAccessibleDescription(oauthInfo->text());

                auto* oauthCancelBtn = new QPushButton(Text::tr("Cancel sign-in"), oauthPage);
                oauthCancelBtn->setObjectName(QStringLiteral("qaflCloudOAuthCancelButton"));
                oauthCancelBtn->setProperty("qaflSecondaryButton", true);
                oauthCancelBtn->setAutoDefault(false);
                oauthCancelBtn->setAccessibleDescription(Text::tr("Cancel the in-progress browser sign-in."));
                oauthCancelBtn->hide();

                auto* oauthCredsToggle = new QPushButton(Text::tr("Use custom OAuth app"), oauthPage);
                oauthCredsToggle->setObjectName(QStringLiteral("qaflCloudOAuthCredsToggle"));
                oauthCredsToggle->setProperty("qaflLinkButton", true);
                oauthCredsToggle->setCheckable(true);
                oauthCredsToggle->setAutoDefault(false);
                oauthCredsToggle->setCursor(Qt::PointingHandCursor);
                oauthCredsToggle->setAccessibleDescription(
                    Text::tr("Configure a custom OAuth Desktop Client ID and Client Secret for this provider."));

                oauthActionRow->addWidget(oauthSignInBtn);
                oauthActionRow->addWidget(oauthCancelBtn);
                oauthActionRow->addStretch(1);
                oauthActionRow->addWidget(oauthCredsToggle);

                auto* oauthCredsWrap = new QWidget(oauthPage);
                oauthCredsWrap->setObjectName(QStringLiteral("qaflCloudOAuthCredsWrap"));
                auto* oauthCredsLayout = new QVBoxLayout(oauthCredsWrap);
                oauthCredsLayout->setContentsMargins(0, 4, 0, 0);
                oauthCredsLayout->setSpacing(6);
                auto* clientIdEdit = new QLineEdit(oauthCredsWrap);
                clientIdEdit->setObjectName(QStringLiteral("qaflCloudOAuthClientId"));
                clientIdEdit->setPlaceholderText(Text::tr("Custom OAuth Desktop Client ID (optional if built in)"));
                clientIdEdit->setAccessibleName(clientIdEdit->placeholderText());
                clientIdEdit->setAccessibleDescription(oauthInfo->text());
                Qafl::setLtrText(clientIdEdit);
                auto* clientSecretEdit = new QLineEdit(oauthCredsWrap);
                clientSecretEdit->setObjectName(QStringLiteral("qaflCloudOAuthClientSecret"));
                clientSecretEdit->setEchoMode(QLineEdit::Password);
                clientSecretEdit->setPlaceholderText(
                    Text::tr("OAuth Desktop Client Secret (required by Google Desktop OAuth)"));
                clientSecretEdit->setAccessibleName(clientSecretEdit->placeholderText());
                clientSecretEdit->setAccessibleDescription(
                    Text::tr("Stored encrypted with Windows DPAPI and never saved in plaintext configuration files."));
                Qafl::setLtrText(clientSecretEdit);
                auto* oauthCredsHint = makeCaption(
                    oauthCredsWrap,
                    Text::tr("Google Desktop OAuth requires both Client ID and Client Secret. Credentials are "
                             "stored encrypted with Windows DPAPI and never written to qafl.ini."));
                oauthCredsLayout->addWidget(clientIdEdit);
                oauthCredsLayout->addWidget(clientSecretEdit);
                oauthCredsLayout->addWidget(oauthCredsHint);
                oauthCredsWrap->hide();

                connect(oauthCredsToggle, &QPushButton::toggled, oauthCredsWrap, &QWidget::setVisible);

                oauthLayout->addWidget(oauthInfo);
                oauthLayout->addLayout(oauthActionRow);
                oauthLayout->addWidget(oauthCredsWrap);
                providerStack->addWidget(oauthPage);

                // Page 2: WebDAV / Nextcloud
                auto* webdavPage = new QWidget(providerStack);
                auto* webdavLayout = new QVBoxLayout(webdavPage);
                webdavLayout->setContentsMargins(0, 0, 0, 0);
                webdavLayout->setSpacing(8);
                auto* webdavUrlEdit = new QLineEdit(webdavPage);
                webdavUrlEdit->setObjectName(QStringLiteral("qaflCloudWebDavUrl"));
                webdavUrlEdit->setPlaceholderText(QStringLiteral("https://cloud.example.com/remote.php/dav/files/user/Qafl/"));
                webdavUrlEdit->setAccessibleName(Text::tr("WebDAV / Nextcloud"));
                webdavUrlEdit->setAccessibleDescription(privacyNoteText);
                Qafl::setLtrText(webdavUrlEdit);
                auto* webdavUserEdit = new QLineEdit(webdavPage);
                webdavUserEdit->setObjectName(QStringLiteral("qaflCloudWebDavUser"));
                webdavUserEdit->setPlaceholderText(Text::tr("Username"));
                webdavUserEdit->setAccessibleName(webdavUserEdit->placeholderText());
                webdavUserEdit->setAccessibleDescription(privacyNoteText);
                Qafl::setLtrText(webdavUserEdit);
                auto* webdavPassEdit = new QLineEdit(webdavPage);
                webdavPassEdit->setObjectName(QStringLiteral("qaflCloudWebDavPass"));
                webdavPassEdit->setEchoMode(QLineEdit::Password);
                webdavPassEdit->setPlaceholderText(Text::tr("App password"));
                webdavPassEdit->setAccessibleName(webdavPassEdit->placeholderText());
                webdavPassEdit->setAccessibleDescription(privacyNoteText);
                Qafl::setLtrText(webdavPassEdit);
                auto* connectWebDavBtn = new QPushButton(Text::tr("Connect WebDAV"), webdavPage);
                connectWebDavBtn->setObjectName(QStringLiteral("qaflCloudConnectWebDavButton"));
                connectWebDavBtn->setProperty("qaflDialogAction", QStringLiteral("primary"));
                connectWebDavBtn->setAutoDefault(false);
                connectWebDavBtn->setAccessibleDescription(privacyNoteText);
                auto* webdavCredRow = new QHBoxLayout();
                webdavCredRow->setContentsMargins(0, 0, 0, 0);
                webdavCredRow->setSpacing(8);
                webdavCredRow->addWidget(webdavUserEdit, 1);
                webdavCredRow->addWidget(webdavPassEdit, 1);
                webdavCredRow->addWidget(connectWebDavBtn);
                webdavLayout->addWidget(webdavUrlEdit);
                webdavLayout->addLayout(webdavCredRow);
                providerStack->addWidget(webdavPage);

                providerWrapLayout->addWidget(providerStack);
                cloudLayout->addWidget(providerWrap);

                auto* cloudFeedback = makeCaption(cloudHost, {});
                cloudFeedback->setObjectName(QStringLiteral("qaflCloudFeedback"));
                cloudFeedback->hide();
                cloudLayout->addWidget(cloudFeedback);

                auto* privacyNote = makeCaption(cloudHost, privacyNoteText);
                privacyNote->setObjectName(QStringLiteral("qaflCloudSyncPrivacyNote"));
                cloudLayout->addWidget(privacyNote);

                // Keep active OAuthLoopback owned by CloudSyncManager (app-lifetime) so closing or switching
                // Settings while signing in in the browser never aborts the loopback listener!
                auto activeOAuth = std::make_shared<QPointer<Qafl::Cloud::OAuthLoopback>>();
                auto desiredMode = std::make_shared<Qafl::Cloud::StorageMode>(Qafl::Cloud::StorageMode::CloudAndLocal);
                auto* syncMgrForNet = Qafl::Cloud::CloudSyncManager::instance();
                auto* oauthNetMgr = syncMgrForNet->findChild<QNetworkAccessManager*>(QStringLiteral("qaflCloudOAuthNetMgr"));
                if (!oauthNetMgr) {
                    oauthNetMgr = new QNetworkAccessManager(syncMgrForNet);
                    oauthNetMgr->setObjectName(QStringLiteral("qaflCloudOAuthNetMgr"));
                }

                const auto activeVaultWidget = [this]() -> DatabaseWidget* {
                    if (auto* mw = qobject_cast<MainWindow*>(m_dialog->window())) {
                        if (auto* tabs = mw->findChild<DatabaseTabWidget*>(QStringLiteral("tabWidget"))) {
                            if (auto* dw = tabs->currentDatabaseWidget();
                                dw && !dw->isLocked() && dw->database() && !dw->database()->filePath().isEmpty()) {
                                return dw;
                            }
                        }
                    }
                    return nullptr;
                };

                const auto activeVaultPath = [activeVaultWidget]() -> QString {
                    if (auto* dw = activeVaultWidget()) {
                        return dw->database()->filePath();
                    }
                    return {};
                };

                const auto modeDescription = [](Qafl::Cloud::StorageMode mode) -> QString {
                    switch (mode) {
                    case Qafl::Cloud::StorageMode::LocalOnly:
                        return Text::tr("Local only: your vault stays strictly on this PC with no cloud sync.");
                    case Qafl::Cloud::StorageMode::CloudAndLocal:
                        return Text::tr("Cloud + Local (Recommended): instant offline local copy plus automatic "
                                        "zero-knowledge cloud sync.");
                    case Qafl::Cloud::StorageMode::CloudOnly:
                        return Text::tr("Cloud only: vault stays in your cloud provider; temporary local cache is "
                                        "securely wiped whenever you lock or close the vault.");
                    }
                    return {};
                };

                const auto updateProviderStack = [providerCombo,
                                                  providerStack,
                                                  oauthSignInBtn,
                                                  oauthCredsToggle,
                                                  oauthCredsWrap,
                                                  clientSecretEdit]() {
                    const auto kind = static_cast<Qafl::Cloud::ProviderType>(providerCombo->currentData().toInt());
                    if (kind == Qafl::Cloud::ProviderType::SyncedFolder) {
                        providerStack->setCurrentIndex(0);
                    } else if (kind == Qafl::Cloud::ProviderType::WebDav) {
                        providerStack->setCurrentIndex(2);
                    } else {
                        providerStack->setCurrentIndex(1);
                        oauthSignInBtn->setText(
                            Text::tr("Sign in to %1…").arg(Qafl::Cloud::providerDisplayName(kind)));
                        bool hasBundledId = false;
                        if (kind == Qafl::Cloud::ProviderType::GoogleDrive) {
                            hasBundledId = !Qafl::Cloud::GoogleDriveProvider::effectiveClientId().isEmpty();
                        } else if (kind == Qafl::Cloud::ProviderType::Dropbox) {
                            hasBundledId = !Qafl::Cloud::DropboxProvider::effectiveClientId().isEmpty();
                        }
                        clientSecretEdit->setVisible(kind == Qafl::Cloud::ProviderType::GoogleDrive
                                                     || oauthCredsToggle->isChecked());
                        const QSignalBlocker b(oauthCredsToggle);
                        oauthCredsToggle->setChecked(!hasBundledId);
                        oauthCredsWrap->setVisible(!hasBundledId);
                    }
                };
                connect(providerCombo, &QComboBox::currentIndexChanged, cloudHost, updateProviderStack);
                updateProviderStack();

                const auto refreshCloudPanel = [activeVaultPath,
                                                storageModeSeg,
                                                modeCaption,
                                                statusTitle,
                                                statusDetail,
                                                statusPill,
                                                syncNowBtn,
                                                disconnectBtn,
                                                quickFolderBanner,
                                                quickFolderLabel,
                                                quickFolderBtn,
                                                folderCombo,
                                                folderPinNote,
                                                connectFolderBtn,
                                                oauthSignInBtn,
                                                oauthCancelBtn,
                                                connectWebDavBtn,
                                                activeOAuth,
                                                desiredMode,
                                                modeDescription]() {
                    const QString vaultPath = activeVaultPath();
                    const bool hasVault = !vaultPath.isEmpty();
                    const bool oauthBusy = (*activeOAuth != nullptr);
                    oauthCancelBtn->setVisible(oauthBusy);

                    // Populate detected folders
                    const auto folders = Qafl::Cloud::CloudSyncManager::detectCloudFolders();
                    {
                        const QSignalBlocker b(folderCombo);
                        folderCombo->clear();
                        for (const auto& f : folders) {
                            folderCombo->addItem(
                                QStringLiteral("%1 — %2")
                                    .arg(f.providerName, Qafl::isolateLtr(QDir::toNativeSeparators(f.rootPath))),
                                f.rootPath);
                        }
                        if (folders.isEmpty()) {
                            folderCombo->addItem(Text::tr("No synced folder detected on this PC"), QString());
                        }
                    }

                    if (!hasVault) {
                        storageModeSeg->setCurrentValue(static_cast<int>(Qafl::Cloud::StorageMode::LocalOnly));
                        modeCaption->setText(modeDescription(Qafl::Cloud::StorageMode::LocalOnly));
                        statusTitle->setText(Text::tr("No unlocked vault"));
                        statusDetail->setText(Text::tr("Open and unlock a saved vault to configure cloud sync."));
                        statusPill->clear();
                        statusPill->setToolTip({});
                        statusPill->hide();
                        syncNowBtn->setVisible(false);
                        disconnectBtn->setVisible(false);
                        quickFolderBanner->setVisible(false);
                        connectFolderBtn->setEnabled(false);
                        oauthSignInBtn->setEnabled(false);
                        connectWebDavBtn->setEnabled(false);
                        folderPinNote->setText({});
                        return;
                    }

                    const auto pinStatus = Qafl::Cloud::SyncedFolderProvider::inspectWindowsCloudFileStatus(vaultPath);
                    if (pinStatus.checked && pinStatus.isCloudPlaceholder) {
                        folderPinNote->setText(
                            Text::tr("Warning: Windows reports this vault is cloud-only. Right-click it in File "
                                     "Explorer and choose Always keep on this device."));
                    } else if (pinStatus.checked && pinStatus.isPinnedLocally) {
                        folderPinNote->setText(Text::tr("Local copy is pinned on this device."));
                    } else {
                        folderPinNote->setText(
                            Text::tr("Keep your vault folder marked Always keep on this device for offline access."));
                    }

                    connectFolderBtn->setEnabled(!folderCombo->currentData().toString().isEmpty());
                    oauthSignInBtn->setEnabled(!oauthBusy);
                    connectWebDavBtn->setEnabled(true);

                    auto* mgr = Qafl::Cloud::CloudSyncManager::instance();
                    const auto profile = mgr->profileForVault(vaultPath);
                    const auto* engine = mgr->engineForVault(vaultPath);
                    const QString displayName = mgr->displayNameForVaultPath(vaultPath);

                    if (profile.has_value() && profile->enabled && profile->provider != Qafl::Cloud::ProviderType::None) {
                        *desiredMode = profile->storageMode;
                        storageModeSeg->setCurrentValue(static_cast<int>(profile->storageMode));
                        modeCaption->setText(modeDescription(profile->storageMode));
                        const QString locationLabel = mgr->displayLocationForVaultPath(vaultPath);
                        const QString providerLabel = !locationLabel.isEmpty()
                                                          ? locationLabel
                                                          : (!profile->displayProvider.isEmpty()
                                                                 ? profile->displayProvider
                                                                 : Qafl::Cloud::providerDisplayName(profile->provider));
                        statusTitle->setText(Text::tr("%1 · %2").arg(Qafl::isolateLtr(displayName), providerLabel));
                        const QString lastSyncStr = profile->lastSyncedAtUtc.isValid()
                                                        ? Text::tr("Last synced %1")
                                                              .arg(Qafl::formatDateTime(profile->lastSyncedAtUtc.toLocalTime()))
                                                        : Text::tr("Ready to sync");
                        const QString syncErr = engine ? engine->lastError().trimmed() : QString();
                        statusDetail->setText(!syncErr.isEmpty() ? syncErr : lastSyncStr);
                        statusPill->setText(engine ? engine->statusSubtitle() : Text::tr("Connected"));
                        statusPill->setToolTip(!syncErr.isEmpty() ? syncErr : lastSyncStr);
                        statusPill->setVisible(true);
                        syncNowBtn->setVisible(true);
                        syncNowBtn->setEnabled(engine != nullptr);
                        disconnectBtn->setVisible(true);
                        quickFolderBanner->setVisible(false);
                    } else {
                        storageModeSeg->setCurrentValue(static_cast<int>(Qafl::Cloud::StorageMode::LocalOnly));
                        modeCaption->setText(modeDescription(Qafl::Cloud::StorageMode::LocalOnly));
                        const QString autoFolder = Qafl::Cloud::SyncedFolderProvider::detectProviderForPath(vaultPath);
                        statusTitle->setText(Qafl::isolateLtr(displayName));
                        statusDetail->setText(
                            autoFolder.isEmpty()
                                ? Text::tr("Stored locally on this PC. Choose a provider below to enable sync.")
                                : Text::tr("Detected inside your %1 folder. Connect below to enable conflict-safe "
                                           "cloud sync monitoring.")
                                      .arg(autoFolder));
                        statusPill->setText(autoFolder.isEmpty() ? Text::tr("Local only") : autoFolder);
                        statusPill->setToolTip({});
                        statusPill->setVisible(true);
                        syncNowBtn->setVisible(false);
                        disconnectBtn->setVisible(false);
                        if (!folders.isEmpty()) {
                            const auto& first = folders.constFirst();
                            quickFolderLabel->setText(
                                Text::tr("Detected %1 on this PC — instant sync with no sign-in setup needed.")
                                    .arg(first.providerName));
                            quickFolderBtn->setText(Text::tr("Connect %1").arg(first.providerName));
                            quickFolderBtn->setProperty("qaflQuickFolderPath", first.rootPath);
                            quickFolderBtn->setProperty("qaflQuickFolderName", first.providerName);
                            quickFolderBanner->setVisible(true);
                        } else {
                            quickFolderBanner->setVisible(false);
                        }
                    }
                };

                // Handle Storage Mode 3-segment switching cleanly without ever losing data or leaving stale paths.
                const auto recordMigratedVault = [](const QString& oldPath, const QString& newPath) {
                    if (newPath.isEmpty()) {
                        return;
                    }
                    Qafl::Cloud::CloudSyncManager::migrateConfigVaultPath(oldPath, newPath);
                };

                connect(storageModeSeg->buttonGroup(), &QButtonGroup::buttonClicked, cloudHost,
                        [cloudHost,
                         activeVaultWidget,
                         cloudFeedback,
                         modeCaption,
                         desiredMode,
                         modeDescription,
                         recordMigratedVault,
                         refreshCloudPanel](QAbstractButton* btn) {
                            if (!btn) {
                                return;
                            }
                            const auto target =
                                static_cast<Qafl::Cloud::StorageMode>(btn->property("qaflSegmentValue").toInt());
                            *desiredMode = target;
                            modeCaption->setText(modeDescription(target));

                            auto* dw = activeVaultWidget();
                            if (!dw) {
                                refreshCloudPanel();
                                return;
                            }
                            const QString vaultPath = dw->database()->filePath();
                            auto* mgr = Qafl::Cloud::CloudSyncManager::instance();
                            const auto existing = mgr->profileForVault(vaultPath);
                            const QString suggestedFileName =
                                mgr->displayNameForVaultPath(vaultPath) + QStringLiteral(".kdbx");

                            if (target == Qafl::Cloud::StorageMode::LocalOnly) {
                                if (!existing.has_value() || !existing->enabled) {
                                    refreshCloudPanel();
                                    return;
                                }
                                QString destPath;
                                if (mgr->isCloudCachePath(vaultPath)) {
                                    destPath = QFileDialog::getSaveFileName(
                                        cloudHost,
                                        Text::tr("Save permanent local copy of your vault"),
                                        QDir::home().filePath(suggestedFileName),
                                        Text::tr("KeePass 2 Database (*.kdbx)"));
                                    if (destPath.isEmpty()) {
                                        refreshCloudPanel();
                                        return;
                                    }
                                }
                                QString err;
                                const QString newPath = mgr->switchStorageMode(vaultPath, target, destPath, &err);
                                if (newPath.isEmpty()) {
                                    cloudFeedback->setText(err);
                                } else {
                                    if (newPath != vaultPath) {
                                        dw->database()->setFilePath(newPath);
                                        recordMigratedVault(vaultPath, newPath);
                                    }
                                    cloudFeedback->setText(
                                        Text::tr("Switched to Local only. Your vault stays safely on this PC."));
                                }
                                cloudFeedback->show();
                                refreshCloudPanel();
                                return;
                            }

                            if (!existing.has_value() || !existing->enabled) {
                                cloudFeedback->setText(
                                    Text::tr("Connect a cloud provider below to enable %1.")
                                        .arg(target == Qafl::Cloud::StorageMode::CloudOnly ? Text::tr("Cloud only")
                                                                                           : Text::tr("Cloud + Local")));
                                cloudFeedback->show();
                                return;
                            }

                            if (target == Qafl::Cloud::StorageMode::CloudAndLocal) {
                                QString destPath;
                                if (mgr->isCloudCachePath(vaultPath)) {
                                    destPath = QFileDialog::getSaveFileName(
                                        cloudHost,
                                        Text::tr("Choose where to keep your local vault copy"),
                                        QDir::home().filePath(suggestedFileName),
                                        Text::tr("KeePass 2 Database (*.kdbx)"));
                                    if (destPath.isEmpty()) {
                                        refreshCloudPanel();
                                        return;
                                    }
                                }
                                QString err;
                                const QString newPath = mgr->switchStorageMode(vaultPath, target, destPath, &err);
                                if (newPath.isEmpty()) {
                                    cloudFeedback->setText(err);
                                } else {
                                    if (newPath != vaultPath) {
                                        dw->database()->setFilePath(newPath);
                                        recordMigratedVault(vaultPath, newPath);
                                    }
                                    cloudFeedback->setText(
                                        Text::tr("Switched to Cloud + Local. Offline access is enabled."));
                                }
                                cloudFeedback->show();
                                refreshCloudPanel();
                                return;
                            }

                            // CloudOnly: verify remote sync exists and ask confirmation before detaching permanent local copy.
                            const auto answer = QMessageBox::question(
                                cloudHost,
                                Text::tr("Switch to Cloud only?"),
                                Text::tr("In Cloud only mode, Qafl uses a temporary encrypted cache while the vault "
                                         "is open and securely wipes that cache when you lock or close the vault. "
                                         "You will need internet access to unlock next time.\n\n"
                                         "Your existing file at %1 will not be deleted automatically until you remove "
                                         "it yourself. Continue?")
                                    .arg(Qafl::isolateLtr(QDir::toNativeSeparators(vaultPath))),
                                QMessageBox::Yes | QMessageBox::Cancel,
                                QMessageBox::Cancel);
                            if (answer != QMessageBox::Yes) {
                                refreshCloudPanel();
                                return;
                            }
                            QString err;
                            const QString cachePath = mgr->switchStorageMode(vaultPath, target, {}, &err);
                            if (cachePath.isEmpty()) {
                                cloudFeedback->setText(err);
                            } else {
                                if (cachePath != vaultPath) {
                                    dw->database()->setFilePath(cachePath);
                                    recordMigratedVault(vaultPath, cachePath);
                                }
                                cloudFeedback->setText(
                                    Text::tr("Switched to Cloud only. Temporary local cache will be wiped on lock."));
                            }
                            cloudFeedback->show();
                            refreshCloudPanel();
                        });

                connect(quickFolderBtn, &QPushButton::clicked, cloudHost,
                        [activeVaultPath, quickFolderBtn, desiredMode, cloudFeedback, refreshCloudPanel]() {
                            const QString vaultPath = activeVaultPath();
                            const QString folderPath = quickFolderBtn->property("qaflQuickFolderPath").toString();
                            const QString folderName = quickFolderBtn->property("qaflQuickFolderName").toString();
                            if (vaultPath.isEmpty() || folderPath.isEmpty()) {
                                return;
                            }
                            Qafl::Cloud::SyncProfile profile;
                            profile.profileId = QUuid::createUuid().toString(QUuid::WithoutBraces);
                            profile.localFilePath = vaultPath;
                            profile.provider = Qafl::Cloud::ProviderType::SyncedFolder;
                            profile.storageMode = (*desiredMode == Qafl::Cloud::StorageMode::LocalOnly)
                                                      ? Qafl::Cloud::StorageMode::CloudAndLocal
                                                      : *desiredMode;
                            profile.displayProvider = folderName.isEmpty() ? Text::tr("Synced Folder") : folderName;
                            profile.remotePath = QDir(folderPath).filePath(QFileInfo(vaultPath).fileName());
                            profile.enabled = true;
                            QString err;
                            if (Qafl::Cloud::CloudSyncManager::instance()->upsertProfile(profile, &err)) {
                                cloudFeedback->setText(Text::tr("Connected to %1.").arg(profile.displayProvider));
                            } else {
                                cloudFeedback->setText(err);
                            }
                            cloudFeedback->show();
                            refreshCloudPanel();
                        });

                connect(syncNowBtn, &QPushButton::clicked, cloudHost, [activeVaultPath, cloudFeedback]() {
                    const QString vaultPath = activeVaultPath();
                    if (auto* engine = Qafl::Cloud::CloudSyncManager::instance()->engineForVault(vaultPath)) {
                        cloudFeedback->setText(Text::tr("Sync started…"));
                        cloudFeedback->show();
                        engine->syncNow();
                    }
                });

                connect(disconnectBtn, &QPushButton::clicked, cloudHost, [activeVaultPath, cloudFeedback, refreshCloudPanel]() {
                    const QString vaultPath = activeVaultPath();
                    auto* mgr = Qafl::Cloud::CloudSyncManager::instance();
                    if (const auto profile = mgr->profileForVault(vaultPath)) {
                        QString err;
                        if (mgr->removeProfile(profile->profileId, true, &err)) {
                            cloudFeedback->setText(Text::tr("Cloud sync disconnected. Your local vault file was kept."));
                        } else {
                            cloudFeedback->setText(err);
                        }
                        cloudFeedback->show();
                    }
                    refreshCloudPanel();
                });

                connect(connectFolderBtn, &QPushButton::clicked, cloudHost,
                        [activeVaultPath, folderCombo, desiredMode, cloudFeedback, refreshCloudPanel]() {
                            const QString vaultPath = activeVaultPath();
                            const QString folderPath = folderCombo->currentData().toString();
                            if (vaultPath.isEmpty() || folderPath.isEmpty()) {
                                return;
                            }
                            Qafl::Cloud::SyncProfile profile;
                            profile.profileId = QUuid::createUuid().toString(QUuid::WithoutBraces);
                            profile.localFilePath = vaultPath;
                            profile.provider = Qafl::Cloud::ProviderType::SyncedFolder;
                            profile.storageMode = (*desiredMode == Qafl::Cloud::StorageMode::LocalOnly)
                                                      ? Qafl::Cloud::StorageMode::CloudAndLocal
                                                      : *desiredMode;
                            const QString detected = Qafl::Cloud::SyncedFolderProvider::detectProviderForPath(folderPath);
                            profile.displayProvider = detected.isEmpty() ? Text::tr("Synced Folder") : detected;
                            profile.remotePath = QDir(folderPath).filePath(QFileInfo(vaultPath).fileName());
                            profile.enabled = true;
                            QString err;
                            if (Qafl::Cloud::CloudSyncManager::instance()->upsertProfile(profile, &err)) {
                                cloudFeedback->setText(Text::tr("Synced folder connected."));
                            } else {
                                cloudFeedback->setText(err);
                            }
                            cloudFeedback->show();
                            refreshCloudPanel();
                        });

                connect(connectWebDavBtn, &QPushButton::clicked, cloudHost,
                        [activeVaultPath, webdavUrlEdit, webdavUserEdit, webdavPassEdit, desiredMode, cloudFeedback, refreshCloudPanel]() {
                            const QString vaultPath = activeVaultPath();
                            const QUrl url(webdavUrlEdit->text().trimmed());
                            if (vaultPath.isEmpty() || !url.isValid()
                                || url.scheme().compare(QLatin1String("https"), Qt::CaseInsensitive) != 0) {
                                cloudFeedback->setText(Text::tr("Enter a valid https:// WebDAV URL."));
                                cloudFeedback->show();
                                return;
                            }
                            Qafl::Cloud::SyncProfile profile;
                            profile.profileId = QUuid::createUuid().toString(QUuid::WithoutBraces);
                            profile.localFilePath = vaultPath;
                            profile.provider = Qafl::Cloud::ProviderType::WebDav;
                            profile.storageMode = (*desiredMode == Qafl::Cloud::StorageMode::LocalOnly)
                                                      ? Qafl::Cloud::StorageMode::CloudAndLocal
                                                      : *desiredMode;
                            profile.displayProvider = QStringLiteral("WebDAV");
                            profile.remoteUrl = url.toString();
                            profile.remotePath = QFileInfo(vaultPath).fileName();
                            profile.username = webdavUserEdit->text().trimmed();
                            profile.enabled = true;

                            Qafl::Cloud::OAuthTokenSet tokens;
                            tokens.password = webdavPassEdit->text().toUtf8();
                            webdavPassEdit->clear();

                            auto* mgr = Qafl::Cloud::CloudSyncManager::instance();
                            QString err;
                            if (!mgr->tokenStore()->saveTokens(profile.profileId, tokens, &err)
                                || !mgr->upsertProfile(profile, &err)) {
                                cloudFeedback->setText(err);
                            } else {
                                cloudFeedback->setText(Text::tr("WebDAV connected. Credentials encrypted with OS keychain."));
                            }
                            cloudFeedback->show();
                            refreshCloudPanel();
                        });

                connect(oauthCancelBtn, &QPushButton::clicked, cloudHost,
                        [activeOAuth, cloudFeedback, refreshCloudPanel]() {
                            if (*activeOAuth) {
                                (*activeOAuth)->cancel();
                                (*activeOAuth)->deleteLater();
                                activeOAuth->clear();
                            }
                            cloudFeedback->setText(Text::tr("Browser sign-in canceled."));
                            cloudFeedback->show();
                            refreshCloudPanel();
                        });

                connect(oauthSignInBtn, &QPushButton::clicked, cloudHost,
                        [activeVaultPath,
                         providerCombo,
                         clientIdEdit,
                         clientSecretEdit,
                         oauthCredsToggle,
                         cloudFeedback,
                         cloudHost,
                         oauthNetMgr,
                         activeOAuth,
                         desiredMode,
                         refreshCloudPanel]() {
                            const QString vaultPath = activeVaultPath();
                            if (vaultPath.isEmpty()) {
                                return;
                            }
                            const auto kind =
                                static_cast<Qafl::Cloud::ProviderType>(providerCombo->currentData().toInt());
                            const QString customId = clientIdEdit->text().trimmed();
                            QByteArray customSecret = clientSecretEdit->text().trimmed().toUtf8();
                            const auto wipeCustomSecret = qScopeGuard([&customSecret] { Qafl::Cloud::scrubBytes(customSecret); });

                            Qafl::Cloud::OAuthEndpointConfig cfg;
                            if (kind == Qafl::Cloud::ProviderType::GoogleDrive) {
                                cfg = Qafl::Cloud::GoogleDriveProvider::oauthConfig(customId, customSecret);
                            } else if (kind == Qafl::Cloud::ProviderType::Dropbox) {
                                cfg = Qafl::Cloud::DropboxProvider::oauthConfig(customId, customSecret);
                            }
                            if (cfg.clientId.trimmed().isEmpty()) {
                                oauthCredsToggle->setChecked(true);
                                cloudFeedback->setText(
                                    Text::tr("This build does not bundle a %1 Client ID. Enter a custom OAuth "
                                             "Desktop Client ID above, or use Synced folder / WebDAV.")
                                        .arg(Qafl::Cloud::providerDisplayName(kind)));
                                cloudFeedback->show();
                                return;
                            }
                            if (kind == Qafl::Cloud::ProviderType::GoogleDrive && cfg.clientSecret.isEmpty()) {
                                oauthCredsToggle->setChecked(true);
                                cloudFeedback->setText(
                                    Text::tr("Google Desktop OAuth requires a Client Secret alongside the Client ID. "
                                             "Paste it under OAuth app credentials above."));
                                cloudFeedback->show();
                                return;
                            }

                            if (*activeOAuth) {
                                (*activeOAuth)->cancel();
                                (*activeOAuth)->deleteLater();
                                activeOAuth->clear();
                            }

                            auto* mgr = Qafl::Cloud::CloudSyncManager::instance();
                            auto* flow = new Qafl::Cloud::OAuthLoopback(oauthNetMgr, mgr);
                            *activeOAuth = flow;
                            const auto chosenMode = (*desiredMode == Qafl::Cloud::StorageMode::LocalOnly)
                                                        ? Qafl::Cloud::StorageMode::CloudAndLocal
                                                        : *desiredMode;

                            connect(flow, &Qafl::Cloud::OAuthLoopback::completed, mgr,
                                    [vaultPath,
                                     kind,
                                     customId,
                                     chosenMode,
                                     flow,
                                     activeOAuth,
                                     feedbackPtr = QPointer<QLabel>(cloudFeedback),
                                     secretEditPtr = QPointer<QLineEdit>(clientSecretEdit),
                                     hostPtr = QPointer<QWidget>(cloudHost),
                                     refreshCloudPanel](const Qafl::Cloud::OAuthTokenSet& tokens) {
                                        if (*activeOAuth == flow) {
                                            activeOAuth->clear();
                                        }
                                        if (secretEditPtr) {
                                            secretEditPtr->clear();
                                        }
                                        Qafl::Cloud::SyncProfile profile;
                                        profile.profileId = QUuid::createUuid().toString(QUuid::WithoutBraces);
                                        profile.localFilePath = vaultPath;
                                        profile.provider = kind;
                                        profile.storageMode = chosenMode;
                                        profile.displayProvider = Qafl::Cloud::providerDisplayName(kind);
                                        profile.remotePath = QStringLiteral("Qafl/") + QFileInfo(vaultPath).fileName();
                                        profile.customClientId = customId;
                                        profile.enabled = true;
                                        auto* syncMgr = Qafl::Cloud::CloudSyncManager::instance();
                                        QString err;
                                        const bool saved = syncMgr->tokenStore()->saveTokens(profile.profileId, tokens, &err)
                                                           && syncMgr->upsertProfile(profile, &err);
                                        if (feedbackPtr) {
                                            feedbackPtr->setText(
                                                saved ? Text::tr("Connected to %1.").arg(profile.displayProvider) : err);
                                            feedbackPtr->show();
                                        }
                                        if (hostPtr) {
                                            refreshCloudPanel();
                                        }
                                        flow->deleteLater();
                                    });
                            connect(flow, &Qafl::Cloud::OAuthLoopback::failed, mgr,
                                    [flow,
                                     activeOAuth,
                                     feedbackPtr = QPointer<QLabel>(cloudFeedback),
                                     hostPtr = QPointer<QWidget>(cloudHost),
                                     refreshCloudPanel](const QString& err) {
                                        if (*activeOAuth == flow) {
                                            activeOAuth->clear();
                                        }
                                        if (feedbackPtr) {
                                            feedbackPtr->setText(err);
                                            feedbackPtr->show();
                                        }
                                        if (hostPtr) {
                                            refreshCloudPanel();
                                        }
                                        flow->deleteLater();
                                    });
                            QString startErr;
                            if (!flow->startAuthorization(cfg, &startErr)) {
                                activeOAuth->clear();
                                cloudFeedback->setText(startErr);
                                cloudFeedback->show();
                                flow->deleteLater();
                            } else {
                                cloudFeedback->setText(
                                    Text::tr("Waiting for browser sign-in… complete authorization in your browser."));
                                cloudFeedback->show();
                            }
                            refreshCloudPanel();
                        });

                connect(Qafl::Cloud::CloudSyncManager::instance(),
                        &Qafl::Cloud::CloudSyncManager::vaultSyncStateChanged,
                        cloudHost,
                        [refreshCloudPanel](const QString&, Qafl::Cloud::SyncState, const QString&) {
                            refreshCloudPanel();
                        });
                connect(Qafl::Cloud::CloudSyncManager::instance(),
                        &Qafl::Cloud::CloudSyncManager::profileChanged,
                        cloudHost,
                        [refreshCloudPanel](const QString&) { refreshCloudPanel(); });
                connect(m_dialog, &ApplicationSettingsWidget::settingsLoaded, cloudHost, refreshCloudPanel);
                refreshCloudPanel();

                addOptionRow(syncSection, cloudHost, false);
                ++syncSection.visibleOptions;

                auto* openFromCloudBtn = new QPushButton(Text::tr("Open vault from cloud…"), syncSection.card);
                openFromCloudBtn->setObjectName(QStringLiteral("qaflSettingsOpenFromCloudButton"));
                openFromCloudBtn->setProperty("qaflSecondaryButton", true);
                openFromCloudBtn->setAutoDefault(false);
                openFromCloudBtn->setAccessibleName(Text::tr("Open vault from cloud"));
                openFromCloudBtn->setAccessibleDescription(
                    Text::tr("Sign in to Google Drive, Dropbox, WebDAV, or a synced folder and open an existing .kdbx vault."));
                connect(openFromCloudBtn, &QPushButton::clicked, this, [this] {
                    const QString path = Qafl::OpenFromCloud::promptAndDownloadVault(m_dialog);
                    if (path.isEmpty()) {
                        return;
                    }
                    if (auto* mw = qobject_cast<MainWindow*>(m_dialog->window())) {
                        m_dialog->flushExtraPages();
                        emit m_dialog->rejected();
                        mw->openDatabase(path);
                    }
                });
                addSettingsRow(
                    page,
                    syncSection,
                    Text::tr("Open an existing cloud vault"),
                    Text::tr("Download and open an encrypted .kdbx vault already stored in your cloud provider."),
                    openFromCloudBtn);
                page.tabOrder.append(openFromCloudBtn);
#endif
                auto* syncNote = makeCaption(
                    syncSection.card,
                    Text::tr("• Let one device finish saving before editing on another.\n"
                             "• If both change, Qafl offers to merge instead of overwriting silently.\n"
                             "• Keep your vault folder marked Always keep on this device."));
                syncNote->setObjectName(QStringLiteral("qaflCloudSyncGuidance"));
                addOptionRow(syncSection, syncNote, false);
                ++syncSection.visibleOptions;
                finalizeSection(syncSection);

                recordTabOrder(page.tabOrder);
                registerPage(Text::tr("Backups & sync"), "document-save", page.scroll);
            }

            void buildImportExportPage(QPushButton* importSettingsBtn,
                                       QPushButton* exportSettingsBtn,
                                       QPushButton* resetSettingsBtn)
            {
                auto page = createScrollPage(m_stack, "qaflSettingsImportScroll", "qaflSettingsImportPage");
                makePageTitle(page, Text::tr("Import & export"));

                auto vaultSection = addSection(page, Text::tr("Vault data"), "qaflSectionVaultTransfer");
                auto* mw = qobject_cast<MainWindow*>(m_dialog->window());
                auto makeActionTrigger = [mw](const char* actionName) {
                    return [mw, actionName] {
                        if (mw) {
                            if (auto* act = mw->findChild<QAction*>(QLatin1String(actionName)); act && act->isEnabled()) {
                                act->trigger();
                            }
                        }
                    };
                };

                auto* importVaultBtn = new QPushButton(Text::tr("Import…"), vaultSection.card);
                importVaultBtn->setObjectName(QStringLiteral("qaflSettingsImportVaultButton"));
                importVaultBtn->setProperty("qaflDialogAction", QStringLiteral("primary"));
                importVaultBtn->setAccessibleName(Text::tr("Import from another app"));
                importVaultBtn->setAccessibleDescription(
                    Text::tr("Import passwords from 1Password, Bitwarden, Proton Pass, Chrome, Edge, Firefox, or CSV."));
                connect(importVaultBtn, &QPushButton::clicked, this, makeActionTrigger("actionImport"));
                addSettingsRow(
                    page,
                    vaultSection,
                    Text::tr("Import from another app"),
                    Text::tr("Bring in items from 1Password, Bitwarden, Proton Pass, browsers, or KeePass."),
                    importVaultBtn);
                page.tabOrder.append(importVaultBtn);

                auto* backupCopyBtn = new QPushButton(Text::tr("Save copy…"), vaultSection.card);
                backupCopyBtn->setObjectName(QStringLiteral("qaflSettingsExportKdbxButton"));
                backupCopyBtn->setAccessibleName(Text::tr("Save encrypted vault copy"));
                backupCopyBtn->setAccessibleDescription(Text::tr("Save a full encrypted .kdbx backup copy of your open vault."));
                connect(backupCopyBtn, &QPushButton::clicked, this, makeActionTrigger("actionDatabaseSaveBackup"));
                addSettingsRow(
                    page,
                    vaultSection,
                    Text::tr("Encrypted vault copy (.kdbx)"),
                    Text::tr("Recommended for moving your vault or archiving an encrypted backup."),
                    backupCopyBtn);
                page.tabOrder.append(backupCopyBtn);

                auto* exportCsvBtn = new QPushButton(Text::tr("Export CSV…"), vaultSection.card);
                exportCsvBtn->setObjectName(QStringLiteral("qaflSettingsExportCsvButton"));
                exportCsvBtn->setAccessibleName(Text::tr("Export unencrypted CSV"));
                exportCsvBtn->setAccessibleDescription(
                    Text::tr("CSV exports are not encrypted. Anyone with the file can read every password."));
                connect(exportCsvBtn, &QPushButton::clicked, this, makeActionTrigger("actionExportCsv"));
                addSettingsRow(
                    page,
                    vaultSection,
                    Text::tr("Unencrypted CSV export"),
                    Text::tr("CSV files are not encrypted. Delete the file as soon as you finish using it."),
                    exportCsvBtn);
                page.tabOrder.append(exportCsvBtn);
                finalizeSection(vaultSection);

                auto fileSection = addSection(page, Text::tr("Application settings file"), "qaflSectionSettingsFile");
                if (importSettingsBtn) {
                    importSettingsBtn->setAccessibleDescription(
                        Text::tr("Load Qafl application preferences from an exported .ini file."));
                    addSettingsRow(page,
                                   fileSection,
                                   Text::tr("Import settings"),
                                   Text::tr("Restore application preferences from a saved .ini file."),
                                   importSettingsBtn);
                    page.tabOrder.append(importSettingsBtn);
                }
                if (exportSettingsBtn) {
                    exportSettingsBtn->setAccessibleDescription(
                        Text::tr("Save current Qafl application preferences to an .ini file."));
                    addSettingsRow(page,
                                   fileSection,
                                   Text::tr("Export settings"),
                                   Text::tr("Save your application preferences to an .ini file."),
                                   exportSettingsBtn);
                    page.tabOrder.append(exportSettingsBtn);
                }
                if (resetSettingsBtn) {
                    resetSettingsBtn->setAccessibleDescription(
                        Text::tr("Reset all Qafl application preferences back to their defaults."));
                    addSettingsRow(page,
                                   fileSection,
                                   Text::tr("Reset all settings"),
                                   Text::tr("Restore all application preferences to default values. Your vaults are untouched."),
                                   resetSettingsBtn);
                    page.tabOrder.append(resetSettingsBtn);
                }
                finalizeSection(fileSection);

                recordTabOrder(page.tabOrder);
                registerPage(Text::tr("Import & export"), "document-import", page.scroll);
            }

            void buildLanguagePage(QWidget* generalWidget, QWidget* generalContents)
            {
                auto page = createScrollPage(m_stack, "qaflSettingsLanguageScroll", "qaflSettingsLanguagePage");
                makePageTitle(page, Text::tr("Language"));

                auto language = addSection(page, Text::tr("Display language"), "qaflSectionLanguage");
                if (auto* restartHint = findWidget<QLabel>(generalContents, "languageLabel_3", generalWidget)) {
                    restartHint->hide();
                }

                m_languageCombo = findWidget<QComboBox>(generalContents, "languageComboBox", generalWidget);
                m_languageQuickSeg = new SettingsSegmented(language.card);
                m_languageQuickSeg->setObjectName(QStringLiteral("qaflLanguageQuickSegmented"));
                auto* enBtn = m_languageQuickSeg->addSegment(
                    QStringLiteral("qaflLangQuickEn"),
                    QStringLiteral("English"),
                    QStringLiteral("en"),
                    Text::tr("Switch Qafl display language to English."));
                auto* arBtn = m_languageQuickSeg->addSegment(
                    QStringLiteral("qaflLangQuickAr"),
                    QString::fromUtf8("\xD8\xA7\xD9\x84\xD8\xB9\xD8\xB1\xD8\xA8\xD9\x8A\xD8\xA9"),
                    QStringLiteral("ar"),
                    Text::tr("Switch Qafl display language to Arabic."));
                const auto pickQuickLang = [this](const QString& code) {
                    if (!m_languageCombo) {
                        return;
                    }
                    int idx = m_languageCombo->findData(code);
                    if (idx < 0) {
                        for (int i = 0; i < m_languageCombo->count(); ++i) {
                            if (m_languageCombo->itemData(i).toString().startsWith(code + QLatin1Char('_'))) {
                                idx = i;
                                break;
                            }
                        }
                    }
                    if (idx >= 0) {
                        m_languageCombo->setCurrentIndex(idx);
                    }
                };
                connect(enBtn, &QToolButton::clicked, this, [pickQuickLang] { pickQuickLang(QStringLiteral("en")); });
                connect(arBtn, &QToolButton::clicked, this, [pickQuickLang] { pickQuickLang(QStringLiteral("ar")); });
                addSettingsRow(
                    page,
                    language,
                    Text::tr("Quick switch"),
                    Text::tr("Qafl is designed natively for English (LTR) and Arabic (RTL)."),
                    m_languageQuickSeg);
                page.tabOrder.append(enBtn);
                page.tabOrder.append(arBtn);

                if (m_languageCombo) {
                    connect(m_languageCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this] {
                        syncLanguageQuickSegment();
                    });
                }
                addLabeledOption(
                    page,
                    language,
                    findWidget<QLabel>(generalContents, "languageLabel_2", generalWidget),
                    m_languageCombo,
                    Text::tr("Choose any supported display language. Restart Qafl to apply a language change."));
                finalizeSection(language);

                // Non-modal inline restart banner (shown only when a language change is pending).
                m_languageRestartBanner = new QFrame(page.column);
                m_languageRestartBanner->setObjectName(QStringLiteral("qaflLanguageRestartBanner"));
                m_languageRestartBanner->setProperty("qaflSettingsCallout", QStringLiteral("warning"));
                auto* bannerLayout = new QHBoxLayout(m_languageRestartBanner);
                bannerLayout->setContentsMargins(14, 10, 14, 10);
                bannerLayout->setSpacing(12);
                auto* bannerLabel = new QLabel(Text::tr("Restart Qafl to apply the new display language."), m_languageRestartBanner);
                bannerLabel->setWordWrap(true);
                bannerLabel->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                Type::apply(bannerLabel, Type::bodyStrong);
                auto* restartBtn = new QPushButton(Text::tr("Restart now"), m_languageRestartBanner);
                restartBtn->setObjectName(QStringLiteral("qaflLanguageRestartButton"));
                restartBtn->setProperty("qaflDialogAction", QStringLiteral("primary"));
                restartBtn->setAccessibleName(Text::tr("Restart now"));
                restartBtn->setAccessibleDescription(Text::tr("Restart Qafl immediately to switch display language."));
                connect(restartBtn, &QPushButton::clicked, this, [this] {
                    if (auto* mw = qobject_cast<MainWindow*>(m_dialog->window())) {
                        mw->restartApp(Text::tr("Restart Qafl now to apply the new language?"));
                    }
                });
                bannerLayout->addWidget(bannerLabel, 1);
                bannerLayout->addWidget(restartBtn, 0);
                m_languageRestartBanner->hide();
                page.layout->addWidget(m_languageRestartBanner);
                page.tabOrder.append(restartBtn);

                recordTabOrder(page.tabOrder);
                registerPage(Text::tr("Language"), "web", page.scroll);
            }

            void buildAccessibilityPage()
            {
                auto page = createScrollPage(m_stack, "qaflSettingsAccessScroll", "qaflSettingsAccessPage");
                makePageTitle(page, Text::tr("Accessibility"));

                auto motionSec = addSection(page, Text::tr("Motion and focus"), "qaflSectionAccessMotion");
                m_reduceMotionCheck = new QCheckBox(Text::tr("Reduce motion"), motionSec.card);
                m_reduceMotionCheck->setObjectName(QStringLiteral("qaflReduceMotionCheckBox"));
                m_reduceMotionCheck->setChecked(Settings::reduceMotion());
                connect(m_reduceMotionCheck, &QCheckBox::toggled, this, &Settings::setReduceMotion);
                connect(&Settings::changes(), &Settings::Changes::reduceMotionChanged, m_reduceMotionCheck, [this] {
                    const QSignalBlocker blocker(m_reduceMotionCheck);
                    m_reduceMotionCheck->setChecked(Settings::reduceMotion());
                });
                addCheckOption(
                    page,
                    motionSec,
                    m_reduceMotionCheck,
                    Text::tr("Turn off toggle animations, fades, and the unlock shake. Also follows Windows animation settings."));

                m_focusRingsCheck = new QCheckBox(Text::tr("Always show focus rings"), motionSec.card);
                m_focusRingsCheck->setObjectName(QStringLiteral("qaflAlwaysShowFocusRingsCheckBox"));
                m_focusRingsCheck->setChecked(Settings::alwaysShowFocusRings());
                connect(m_focusRingsCheck, &QCheckBox::toggled, this, &Settings::setAlwaysShowFocusRings);
                connect(&Settings::changes(), &Settings::Changes::accessibilityChanged, m_focusRingsCheck, [this] {
                    const QSignalBlocker blocker(m_focusRingsCheck);
                    m_focusRingsCheck->setChecked(Settings::alwaysShowFocusRings());
                });
                addCheckOption(
                    page,
                    motionSec,
                    m_focusRingsCheck,
                    Text::tr("Keep keyboard focus outlines visible on controls even after clicking with a mouse."));
                finalizeSection(motionSec);

                auto displaySec = addSection(page, Text::tr("Contrast and text size"), "qaflSectionAccessDisplay");
                m_highContrastSeg = new SettingsSegmented(displaySec.card);
                m_highContrastSeg->setObjectName(QStringLiteral("qaflHighContrastSegmented"));
                auto* hcAuto = m_highContrastSeg->addSegment(
                    QStringLiteral("qaflHighContrastAuto"),
                    Text::tr("System"),
                    int(Settings::ThemeOverride::None),
                    Text::tr("Follow system high-contrast settings automatically."));
                auto* hcLight = m_highContrastSeg->addSegment(
                    QStringLiteral("qaflHighContrastLight"),
                    MainWindow::tr("Light"),
                    int(Settings::ThemeOverride::HighContrastLight),
                    Text::tr("Use Qafl's AAA high-contrast light palette."));
                auto* hcDark = m_highContrastSeg->addSegment(
                    QStringLiteral("qaflHighContrastDark"),
                    MainWindow::tr("Dark"),
                    int(Settings::ThemeOverride::HighContrastDark),
                    Text::tr("Use Qafl's AAA high-contrast dark palette."));
                const auto applyHc = [](Settings::ThemeOverride ov) {
                    Settings::setThemeOverride(ov);
                    if (auto* app = kpxcApp) {
                        app->applyTheme();
                    }
                };
                connect(hcAuto, &QToolButton::clicked, this, [applyHc] { applyHc(Settings::ThemeOverride::None); });
                connect(hcLight, &QToolButton::clicked, this, [applyHc] { applyHc(Settings::ThemeOverride::HighContrastLight); });
                connect(hcDark, &QToolButton::clicked, this, [applyHc] { applyHc(Settings::ThemeOverride::HighContrastDark); });
                connect(&Settings::changes(), &Settings::Changes::themeOverrideChanged, m_highContrastSeg, [this] {
                    m_highContrastSeg->setCurrentValue(int(Settings::themeOverride()));
                });
                m_highContrastSeg->setCurrentValue(int(Settings::themeOverride()));
                addSettingsRow(
                    page,
                    displaySec,
                    Text::tr("High contrast"),
                    Text::tr("Windows contrast themes switch Qafl automatically, or override high contrast here."),
                    m_highContrastSeg);
                page.tabOrder.append(hcAuto);
                page.tabOrder.append(hcLight);
                page.tabOrder.append(hcDark);

                m_accessZoom = new ZoomControl(QStringLiteral("qaflAccessZoom"), displaySec.card);
                addSettingsRow(
                    page,
                    displaySec,
                    Text::tr("Text size and zoom"),
                    Text::tr("Adjust overall interface scale between 85% and 150%."),
                    m_accessZoom);
                m_accessZoom->appendToTabOrder(page.tabOrder);
                finalizeSection(displaySec);

                recordTabOrder(page.tabOrder);
                registerPage(Text::tr("Accessibility"), "password-show-on", page.scroll);
            }

            void buildAdvancedPage(QWidget* generalWidget,
                                   QWidget* generalContents,
                                   QWidget* securityWidget,
                                   const QVector<DetachedPage>& initialExtras)
            {
                auto page = createScrollPage(m_stack, "qaflSettingsAdvancedScroll", "qaflSettingsAdvancedPage");
                m_advancedHost = page.host;

                // Header with optional in-place breadcrumb back button.
                auto* headerRow = new QHBoxLayout();
                headerRow->setContentsMargins(0, 0, 0, 0);
                headerRow->setSpacing(8);
                m_advancedBackBtn = new QPushButton(Text::tr("Back to Advanced"), page.column);
                m_advancedBackBtn->setObjectName(QStringLiteral("qaflAdvancedBackButton"));
                m_advancedBackBtn->setProperty("qaflSettingsBack", true);
                m_advancedBackBtn->setAccessibleName(Text::tr("Back to Advanced"));
                m_advancedBackBtn->setAccessibleDescription(Text::tr("Return to the Advanced power tools overview."));
                Type::apply(m_advancedBackBtn, Type::captionStrong);
                m_advancedBackBtn->hide();
                connect(m_advancedBackBtn, &QPushButton::clicked, this, [this] {
                    showAdvancedSubPage(0, Text::tr("Advanced"));
                });
                m_advancedTitle = new QLabel(Text::tr("Advanced"), page.column);
                m_advancedTitle->setObjectName(QStringLiteral("qaflSettingsPageTitle"));
                m_advancedTitle->setTextFormat(Qt::PlainText);
                m_advancedTitle->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                Type::apply(m_advancedTitle, Type::pageTitle);
                headerRow->addWidget(m_advancedBackBtn, 0);
                headerRow->addWidget(m_advancedTitle, 1);
                page.layout->addLayout(headerRow);

                m_advancedStack = new QStackedWidget(page.column);
                m_advancedStack->setObjectName(QStringLiteral("qaflAdvancedStack"));
                page.layout->addWidget(m_advancedStack);

                // Sub-page 0: Power tools overview grid.
                auto* overview = new QWidget(m_advancedStack);
                overview->setObjectName(QStringLiteral("qaflAdvancedOverview"));
                auto* ovLayout = new QVBoxLayout(overview);
                ovLayout->setContentsMargins(0, 0, 0, 0);
                ovLayout->setSpacing(16);

                auto* intro = new QLabel(
                    Text::tr("Specialist KeePassXC features. Nothing here is needed for everyday use."),
                    overview);
                intro->setObjectName(QStringLiteral("qaflAdvancedIntro"));
                intro->setTextFormat(Qt::PlainText);
                intro->setWordWrap(true);
                intro->setAlignment(Qt::AlignLeading | Qt::AlignTop);
                intro->setProperty("qaflSecondary", true);
                Type::apply(intro, Type::body);
                ovLayout->addWidget(intro);

                auto* gridHost = new QWidget(overview);
                gridHost->setObjectName(QStringLiteral("qaflPowerGrid"));
                m_powerGrid = new QGridLayout(gridHost);
                m_powerGrid->setContentsMargins(0, 0, 0, 0);
                m_powerGrid->setHorizontalSpacing(10);
                m_powerGrid->setVerticalSpacing(10);
                ovLayout->addWidget(gridHost);
                ovLayout->addStretch(1);
                m_advancedStack->addWidget(overview);

                // Sub-page 1: Auto-Type settings (calm structured sections).
                auto* autoTypeSub = buildAutoTypeSubPage(generalWidget, m_advancedStack);
                m_advancedStack->addWidget(autoTypeSub);

                // Sub-page 2: Legacy KeePassXC power tabs (General leftovers, Security leftovers, Shortcuts, SSH Agent, KeeShare, FDO).
                auto* tabsHost = new QWidget(m_advancedStack);
                tabsHost->setObjectName(QStringLiteral("qaflAdvancedTabsHost"));
                auto* tabsHostLayout = new QVBoxLayout(tabsHost);
                tabsHostLayout->setContentsMargins(0, 0, 0, 0);
                tabsHostLayout->setSpacing(0);
                m_advancedTabs = new QTabWidget(tabsHost);
                m_advancedTabs->setObjectName(QStringLiteral("qaflAdvancedTabs"));
                styleProperty(m_advancedTabs, "qaflSettingsTabs", true);
                tabsHostLayout->addWidget(m_advancedTabs);
                m_advancedStack->addWidget(tabsHost);

                if (generalContents) {
                    if (auto* generalGroup = generalContents->findChild<QGroupBox*>(QStringLiteral("generalGroup"))) {
                        // Keep gridLayout_3 alive for load/saveAppearanceControls, while Classic toolbar/tray remain accessible.
                        pruneEmptySubLayouts(generalGroup->layout());
                    }
                    for (const auto* groupName : {"startupGroup", "saveGroup", "entryGroup"}) {
                        if (auto* group = generalContents->findChild<QGroupBox*>(QLatin1String(groupName))) {
                            pruneEmptySubLayouts(group->layout());
                        }
                    }
                    if (auto* contentsLayout = generalContents->layout()) {
                        pruneEmptySubLayouts(contentsLayout);
                        contentsLayout->setContentsMargins(0, 12, 0, 12);
                        contentsLayout->setSpacing(SectionSpacing);
                    }
                    addAdvancedTab(Text::tr("General"), generalContents);
                }

                if (generalWidget) {
                    generalWidget->setParent(m_advancedHost);
                    generalWidget->hide();
                }

                if (securityWidget) {
                    if (auto* lockGroup = securityWidget->findChild<QGroupBox*>(QStringLiteral("lockOptionsGroup"))) {
                        lockGroup->hide();
                    }
                    if (auto* timeoutsGrid = securityWidget->findChild<QGridLayout*>(QStringLiteral("gridLayout"))) {
                        for (int i = 0; i < timeoutsGrid->count(); ++i) {
                            if (auto* spacer = timeoutsGrid->itemAt(i)->spacerItem()) {
                                spacer->changeSize(40, 0, QSizePolicy::Expanding, QSizePolicy::Fixed);
                            }
                        }
                    }
                    if (auto* secLayout = securityWidget->layout()) {
                        secLayout->setContentsMargins(0, 12, 0, 12);
                        secLayout->setSpacing(SectionSpacing);
                    }
                    addAdvancedTab(Text::tr("Security"), securityWidget);
                }

                for (const auto& extra : initialExtras) {
                    addAdvancedTab(extra.title, extra.widget);
                }

                // Sub-page 3: About Qafl & credits.
                auto* aboutSub = buildAboutSubPage(m_advancedStack);
                m_advancedStack->addWidget(aboutSub);

                // Populate the 2-column Power tools tile grid.
                addPowerTile(QStringLiteral("qaflPowerAutoType"),
                             QStringLiteral("auto-type"),
                             Text::tr("Auto-Type"),
                             Text::tr("Global shortcut, window matching, and keystroke timing."),
                             [this] { showAdvancedSubPage(1, Text::tr("Auto-Type")); });
                addPowerTile(QStringLiteral("qaflPowerVaultSettings"),
                             QStringLiteral("database-settings"),
                             Text::tr("Vault settings & encryption"),
                             Text::tr("Cipher, Argon2id rounds, key files, and vault maintenance."),
                             [this] {
                                 if (auto* mw = qobject_cast<MainWindow*>(m_dialog->window())) {
                                     if (auto* act = mw->findChild<QAction*>(QStringLiteral("actionDatabaseSettings"));
                                         act && act->isEnabled()) {
                                         act->trigger();
                                     }
                                 }
                             });
                addPowerTile(QStringLiteral("qaflPowerClassicGeneral"),
                             QStringLiteral("configure"),
                             Text::tr("Classic UI & file mechanics"),
                             Text::tr("Atomic saves, updates, double-click actions, and classic toolbars."),
                             [this] { openAdvancedTabByTitle(Text::tr("General")); });
                addPowerTile(QStringLiteral("qaflPowerSecurityAdvanced"),
                             QStringLiteral("security-high"),
                             Text::tr("Search timeout & advanced security"),
                             Text::tr("Auto-clear search, empty placeholders, and favicon fallback."),
                             [this] { openAdvancedTabByTitle(Text::tr("Security")); });
                addPowerTile(QStringLiteral("qaflPowerExtras"),
                             QStringLiteral("keyboard-shortcuts"),
                             Text::tr("Shortcuts, SSH Agent & KeeShare"),
                             Text::tr("Custom shortcuts, SSH keys, KeeShare groups, and Secret Service."),
                             [this] {
                                 if (m_advancedTabs && m_advancedTabs->count() > 2) {
                                     m_advancedTabs->setCurrentIndex(2);
                                 }
                                 showAdvancedSubPage(2, Text::tr("Power settings"));
                             });
                addPowerTile(QStringLiteral("qaflPowerAbout"),
                             QStringLiteral("help-about"),
                             Text::tr("About Qafl & credits"),
                             Text::tr("Version, KeePassXC attribution, safety notes, and GPL license."),
                             [this] { showAdvancedSubPage(3, Text::tr("About Qafl")); });

                m_advancedStack->setCurrentIndex(0);
                registerPage(Text::tr("Advanced"), "database-settings", page.scroll);
            }

            void addPowerTile(const QString& objectName,
                              const QString& iconName,
                              const QString& title,
                              const QString& subtitle,
                              std::function<void()> onClick)
            {
                auto* tile = new PowerTileButton(objectName, iconName, title, subtitle, m_powerGrid->parentWidget());
                connect(tile, &QAbstractButton::clicked, this, std::move(onClick));
                const int idx = m_powerTileCount++;
                m_powerGrid->addWidget(tile, idx / 2, idx % 2);
            }

            void showAdvancedSubPage(int subIndex, const QString& heading)
            {
                if (!m_advancedStack) {
                    return;
                }
                m_advancedStack->setCurrentIndex(subIndex);
                if (m_advancedBackBtn) {
                    m_advancedBackBtn->setVisible(subIndex != 0);
                }
                if (m_advancedTitle) {
                    m_advancedTitle->setText(heading);
                }
            }

            void openAdvancedTabByTitle(const QString& title)
            {
                if (m_advancedTabs) {
                    for (int i = 0; i < m_advancedTabs->count(); ++i) {
                        if (m_advancedTabs->tabText(i) == title) {
                            m_advancedTabs->setCurrentIndex(i);
                            break;
                        }
                    }
                }
                showAdvancedSubPage(2, title);
            }

            QWidget* buildAutoTypeSubPage(QWidget* generalWidget, QWidget* parent)
            {
                auto* container = new QWidget(parent);
                container->setObjectName(QStringLiteral("qaflAdvancedAutoTypePage"));
                CalmPage subPage;
                subPage.column = container;
                subPage.layout = new QVBoxLayout(container);
                subPage.layout->setContentsMargins(0, 0, 0, 0);
                subPage.layout->setSpacing(SectionSpacing);

                const bool available = autoType()->isAvailable();
                if (!available) {
                    auto* unavailable =
                        makeCaption(container, Text::tr("Auto-Type is not available on this platform."));
                    unavailable->setObjectName(QStringLiteral("qaflAutoTypeUnavailable"));
                    subPage.layout->addWidget(unavailable);
                }

                // Global shortcut card
                auto shortcuts = addSection(subPage, Text::tr("Keyboard shortcut"), "qaflSectionShortcuts");
                auto* shortcutLabel = findWidget<QLabel>(generalWidget, "autoTypeShortcutLabel");
                m_shortcutWidget = findWidget<QLineEdit>(generalWidget, "autoTypeShortcutWidget");
                auto* configureWidget = findWidget<QWidget>(generalWidget, "autoTypeShortcutConfigureWidget");
                auto* configureLabel = findWidget<QLabel>(generalWidget, "autoTypeShortcutConfigureLabel");
                m_shortcutConfigureButton = findWidget<QPushButton>(generalWidget, "autoTypeShortcutConfigureButton");

                const QString shortcutDesc =
                    Text::tr("Fill in the last window from anywhere on your computer using global Auto-Type.");
                auto* shortcutRow = new QWidget(shortcuts.card);
                auto* shortcutRowLayout = new QVBoxLayout(shortcutRow);
                shortcutRowLayout->setContentsMargins(0, 4, 0, 4);
                shortcutRowLayout->setSpacing(4);

                auto* top = new QHBoxLayout();
                top->setContentsMargins(0, 0, 0, 0);
                top->setSpacing(12);
                if (shortcutLabel) {
                    shortcutLabel->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                    Type::apply(shortcutLabel, Type::bodyStrong);
                    if (m_shortcutWidget) {
                        shortcutLabel->setBuddy(m_shortcutWidget);
                    }
                    top->addWidget(shortcutLabel, 1);
                }
                if (m_shortcutWidget) {
                    m_shortcutWidget->setLayoutDirection(Qt::LeftToRight);
                    m_shortcutWidget->setMinimumWidth(qMax(m_shortcutWidget->minimumWidth(), ComboMinWidth));
                    m_shortcutWidget->setAccessibleDescription(shortcutDesc);
                    top->addWidget(m_shortcutWidget, 0);
                    subPage.tabOrder.append(m_shortcutWidget);
                }
                if (configureWidget) {
                    if (configureLabel) {
                        configureLabel->setLayoutDirection(Qt::LeftToRight);
                    }
                    if (m_shortcutConfigureButton) {
                        m_shortcutConfigureButton->setAccessibleDescription(shortcutDesc);
                        subPage.tabOrder.append(m_shortcutConfigureButton);
                    }
                    top->addWidget(configureWidget, 0);
                }
                shortcutRowLayout->addLayout(top);
                shortcutRowLayout->addWidget(makeCaption(shortcutRow, shortcutDesc));
                addOptionRow(shortcuts, shortcutRow, false, !available);
                if (available) {
                    ++shortcuts.visibleOptions;
                } else {
                    shortcutRow->hide();
                }
                finalizeSection(shortcuts);

                auto matching = addSection(subPage, Text::tr("Confirmation and matching"), "qaflSectionAutoTypeMatching");
                addCheckOption(
                    subPage,
                    matching,
                    findWidget<QCheckBox>(generalWidget, "autoTypeAskCheckBox"),
                    Text::tr("Show a confirmation dialog before typing credentials into another window."));
                addCheckOption(
                    subPage,
                    matching,
                    findWidget<QCheckBox>(generalWidget, "autoTypeSkipMainWindowConfirmationCheckBox"),
                    Text::tr("Type right away when you trigger Auto-Type directly from the Qafl window."),
                    true);
                addCheckOption(
                    subPage,
                    matching,
                    findWidget<QCheckBox>(generalWidget, "autoTypeEntryTitleMatchCheckBox"),
                    Text::tr("Match items whose title appears in the target window's title bar."));
                addCheckOption(
                    subPage,
                    matching,
                    findWidget<QCheckBox>(generalWidget, "autoTypeEntryURLMatchCheckBox"),
                    Text::tr("Match items whose website address appears in the target window's title."));
                addCheckOption(
                    subPage,
                    matching,
                    findWidget<QCheckBox>(generalWidget, "autoTypeHideExpiredEntryCheckBox"),
                    Text::tr("Exclude expired items when picking a match for Auto-Type."));
                addCheckOption(
                    subPage,
                    matching,
                    findWidget<QCheckBox>(generalWidget, "autoTypeRelockDatabaseCheckBox"),
                    Text::tr("Lock the vault again automatically if it was unlocked only to complete Auto-Type."));
                if (!available) {
                    matching.widget->hide();
                } else {
                    finalizeSection(matching);
                }

                auto timing = addSection(subPage, Text::tr("Timing"), "qaflSectionAutoTypeTiming");
                addLabeledOption(
                    subPage,
                    timing,
                    findWidget<QLabel>(generalWidget, "autoTypeStartDelayLabel"),
                    findWidget<QSpinBox>(generalWidget, "autoTypeStartDelaySpinBox"),
                    Text::tr("Wait this many milliseconds after switching windows before typing begins."),
                    true);
                addLabeledOption(
                    subPage,
                    timing,
                    findWidget<QLabel>(generalWidget, "autoTypeDelayLabel"),
                    findWidget<QSpinBox>(generalWidget, "autoTypeDelaySpinBox"),
                    Text::tr("Pause this many milliseconds between each typed keystroke."),
                    true);
                addLabeledOption(
                    subPage,
                    timing,
                    findWidget<QLabel>(generalWidget, "autoTypeRetypeLabel"),
                    findWidget<QSpinBox>(generalWidget, "autoTypeRetypeTimeSpinBox"),
                    Text::tr("Allow repeating the last Auto-Type item within this many seconds."),
                    true);
                if (!available) {
                    timing.widget->hide();
                } else {
                    finalizeSection(timing);
                }

                auto portals = addSection(subPage, Text::tr("Desktop portals"), "qaflSectionAutoTypePortals");
                addCheckOption(
                    subPage,
                    portals,
                    findWidget<QCheckBox>(generalWidget, "autoTypePreferDesktopPortalsCheckBox"),
                    Text::tr("Use the Wayland desktop portal backend instead of X11 for Auto-Type."));
                addCheckOption(
                    subPage,
                    portals,
                    findWidget<QCheckBox>(generalWidget, "autoTypeDesktopPortalPersistConnectionCheckBox"),
                    Text::tr("Keep the remote desktop portal session open after Auto-Type finishes."));
                addCheckOption(
                    subPage,
                    portals,
                    findWidget<QCheckBox>(generalWidget, "autoTypeDesktopPortalUseClipboardCheckBox"),
                    Text::tr("Use the remote desktop portal when accessing the clipboard during Auto-Type."));
                addLabeledOption(
                    subPage,
                    portals,
                    findWidget<QLabel>(generalWidget, "autoTypeDesktopPortalPersistModeLabel"),
                    findWidget<QComboBox>(generalWidget, "autoTypeDesktopPortalPersistModeComboBox"),
                    Text::tr("Choose how long the desktop remembers your remote desktop permission."));
                if (!available) {
                    portals.widget->hide();
                } else {
                    finalizeSection(portals);
                }

                subPage.layout->addStretch(1);
                recordTabOrder(subPage.tabOrder);
                return container;
            }

            QWidget* buildAboutSubPage(QWidget* parent)
            {
                auto* container = new QWidget(parent);
                container->setObjectName(QStringLiteral("qaflAdvancedAboutPage"));
                auto* layout = new QVBoxLayout(container);
                layout->setContentsMargins(0, 0, 0, 0);
                layout->setSpacing(16);

                auto* headerRow = new QHBoxLayout();
                headerRow->setContentsMargins(0, 0, 0, 0);
                headerRow->setSpacing(16);
                headerRow->addWidget(Dialogs::createAboutCrest(container), 0, Qt::AlignTop);

                auto* identityCol = new QVBoxLayout();
                identityCol->setContentsMargins(0, 4, 0, 0);
                identityCol->setSpacing(4);

                m_aboutTitle = new QLabel(container);
                m_aboutTitle->setObjectName(QStringLiteral("qaflSettingsAboutTitle"));
                m_aboutTitle->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                Type::apply(m_aboutTitle, Type::title);
                identityCol->addWidget(m_aboutTitle);

                auto* versionLabel = new QLabel(
                    Text::tr("Version %1").arg(ltrIsolate(QStringLiteral(QAFL_VERSION_DISPLAY))),
                    container);
                versionLabel->setObjectName(QStringLiteral("qaflSettingsAboutVersion"));
                versionLabel->setTextFormat(Qt::PlainText);
                versionLabel->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                Type::apply(versionLabel, Type::bodyStrong);
                identityCol->addWidget(versionLabel);

                auto* baseLabel = new QLabel(
                    Text::tr("Based on KeePassXC %1").arg(ltrIsolate(QStringLiteral(KEEPASSXC_VERSION))),
                    container);
                baseLabel->setObjectName(QStringLiteral("qaflSettingsAboutBase"));
                baseLabel->setTextFormat(Qt::PlainText);
                baseLabel->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                baseLabel->setProperty("qaflSecondary", true);
                Type::apply(baseLabel, Type::caption);
                identityCol->addWidget(baseLabel);
                identityCol->addStretch(1);

                headerRow->addLayout(identityCol, 1);
                layout->addLayout(headerRow);

                auto* summary = new QLabel(
                    Text::tr("Open your encrypted KeePassXC-compatible vault offline, without a Qafl account."),
                    container);
                summary->setObjectName(QStringLiteral("qaflSettingsAboutSummary"));
                summary->setTextFormat(Qt::PlainText);
                summary->setWordWrap(true);
                summary->setAlignment(Qt::AlignLeading | Qt::AlignTop);
                Type::apply(summary, Type::body);
                layout->addWidget(summary);

                auto* safetyHeading = new QLabel(Text::tr("How Qafl keeps you safe"), container);
                safetyHeading->setTextFormat(Qt::PlainText);
                safetyHeading->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                Type::apply(safetyHeading, Type::subtitle);
                layout->addWidget(safetyHeading);

                const auto addSafetyNote = [container, layout](const char* name, const QString& text) {
                    auto* label = new QLabel(text, container);
                    label->setObjectName(QString::fromLatin1(name));
                    label->setTextFormat(Qt::PlainText);
                    label->setWordWrap(true);
                    label->setAlignment(Qt::AlignLeading | Qt::AlignTop);
                    Type::apply(label, Type::body);
                    layout->addWidget(label);
                };
                addSafetyNote("qaflAboutNetworkNote",
                              Text::tr("Fetching site logos can contact websites. Turn off Fetch site logos in "
                                       "Site logos if you do not want those requests. Browser integration shares "
                                       "approved entries with the connected extension."));
                addSafetyNote("qaflAboutBetaNote",
                              Text::tr("Windows beta: keep a separate backup of your vault. Start with sample entries."));

                auto* divider = new QFrame(container);
                divider->setProperty("qaflSettingsDivider", true);
                divider->setFrameShape(QFrame::NoFrame);
                layout->addWidget(divider);

                auto* linksHeading = new QLabel(Text::tr("Links"), container);
                linksHeading->setTextFormat(Qt::PlainText);
                linksHeading->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                Type::apply(linksHeading, Type::subtitle);
                layout->addWidget(linksHeading);

                m_aboutLinks = new QLabel(container);
                m_aboutLinks->setObjectName(QStringLiteral("qaflSettingsAboutLinks"));
                m_aboutLinks->setWordWrap(true);
                m_aboutLinks->setAlignment(Qt::AlignLeading | Qt::AlignTop);
                m_aboutLinks->setTextInteractionFlags(Qt::LinksAccessibleByMouse | Qt::LinksAccessibleByKeyboard);
                m_aboutLinks->setOpenExternalLinks(true);
                Type::apply(m_aboutLinks, Type::body);
                layout->addWidget(m_aboutLinks);

                auto* creditsRow = new QHBoxLayout();
                creditsRow->setContentsMargins(0, 8, 0, 0);
                creditsRow->setSpacing(10);
#ifdef KPXC_FEATURE_NETWORK
                auto* checkUpdatesButton = new QPushButton(Text::tr("Check for updates"), container);
                checkUpdatesButton->setObjectName(QStringLiteral("qaflSettingsCheckUpdates"));
                checkUpdatesButton->setAccessibleName(Text::tr("Check for updates"));
                checkUpdatesButton->setAccessibleDescription(
                    Text::tr("Check GitHub Releases for a newer SHA-256 verified version of Qafl."));
                connect(checkUpdatesButton, &QPushButton::clicked, this, [this] {
                    Updater::UpdateDialog::openForCheck(m_dialog->window());
                });
                creditsRow->addWidget(checkUpdatesButton, 0);
#endif
                auto* creditsButton = new QPushButton(Text::tr("Credits and license…"), container);
                creditsButton->setObjectName(QStringLiteral("qaflSettingsAboutDialogButton"));
                creditsButton->setAccessibleName(Text::tr("Credits and license"));
                creditsButton->setAccessibleDescription(
                    Text::tr("Open the full About dialog with contributors, license, and debug information."));
                connect(creditsButton, &QPushButton::clicked, this, [this] {
                    if (auto* mainWindow = qobject_cast<MainWindow*>(m_dialog->window())) {
                        if (auto* action = mainWindow->findChild<QAction*>(QStringLiteral("actionAbout"))) {
                            action->trigger();
                            return;
                        }
                    }
                    auto* about = new AboutDialog(m_dialog);
                    about->open();
                });
                creditsRow->addWidget(creditsButton, 0);
                creditsRow->addStretch(1);
                layout->addLayout(creditsRow);
                layout->addStretch(1);
                return container;
            }

            void addAdvancedTab(const QString& title, QWidget* content)
            {
                if (!content || !m_advancedTabs) {
                    return;
                }
                content->setParent(m_advancedTabs);
                content->show();
                polishUpstreamWidgets(content);
                if (auto* layout = content->layout()) {
                    const auto margins = layout->contentsMargins();
                    layout->setContentsMargins(0, qMax(margins.top(), 12), 0, margins.bottom());
                }
                m_advancedTabs->addTab(content, title);
            }

            void absorbExtraPages()
            {
                if (m_absorbing || m_stack->count() <= PageCount) {
                    return;
                }
                m_absorbing = true;
                const int previousRow = m_categories->currentRow();
                const QSignalBlocker stackBlocker(m_stack);
                const QSignalBlocker listBlocker(m_categories);

                while (m_stack->count() > PageCount) {
                    QWidget* stacked = m_stack->widget(PageCount);
                    QString title;
                    if (m_categories->count() > PageCount) {
                        std::unique_ptr<QListWidgetItem> item(m_categories->takeItem(PageCount));
                        title = item->text();
                    }
                    m_stack->removeWidget(stacked);

                    QWidget* content = stacked;
                    auto* wrapper = qobject_cast<QScrollArea*>(stacked);
                    if (wrapper && wrapper->widget()) {
                        content = wrapper->takeWidget();
                    }
                    if (title.isEmpty()) {
                        title = content->windowTitle();
                    }
                    if (title.isEmpty()) {
                        title = Text::tr("Extra");
                    }

                    if (content->objectName() == QLatin1String("BrowserSettingsWidget") && !m_browserWidget) {
                        attachBrowserWidget(content);
                    } else {
                        addAdvancedTab(title, content);
                    }

                    if (wrapper && wrapper != content) {
                        wrapper->deleteLater();
                    }
                }
                while (m_categories->count() > PageCount) {
                    delete m_categories->takeItem(PageCount);
                }

                const int targetRow = (previousRow >= 0 && previousRow < PageCount) ? previousRow : GeneralPage;
                m_categories->setCurrentRow(targetRow);
                m_stack->setCurrentIndex(targetRow);
                m_absorbing = false;
                reapplyTabOrders();
                buildSearchIndex();
            }

            void syncDynamicControls()
            {
                if (m_neutrals) {
                    const QSignalBlocker blocker(m_neutrals);
                    m_neutrals->setCurrentIndex(m_neutrals->findData(int(Settings::neutrals())));
                }
                if (m_densitySeg) {
                    m_densitySeg->setCurrentValue(int(Settings::density()));
                }
                if (m_appearanceZoom) {
                    m_appearanceZoom->syncFromSettings();
                }
                if (m_accessZoom) {
                    m_accessZoom->syncFromSettings();
                }
                if (m_reduceMotionCheck) {
                    const QSignalBlocker blocker(m_reduceMotionCheck);
                    m_reduceMotionCheck->setChecked(Settings::reduceMotion());
                }
                if (m_focusRingsCheck) {
                    const QSignalBlocker blocker(m_focusRingsCheck);
                    m_focusRingsCheck->setChecked(Settings::alwaysShowFocusRings());
                }
                if (m_highContrastSeg) {
                    m_highContrastSeg->setCurrentValue(int(Settings::themeOverride()));
                }
                syncAccentState();
                syncLanguageQuickSegment();
                syncUnlockPresetState();
            }

            static QString unlockPresetDescription(Settings::UnlockPreset preset)
            {
                switch (preset) {
                case Settings::UnlockPreset::Convenient:
                    return Text::tr("Unlock with Windows Hello after closing or locking Qafl. Master password "
                                    "required only after PC reboot or Windows sign-out.");
                case Settings::UnlockPreset::Balanced:
                    return Text::tr("Unlock with Windows Hello for quick access, and confirm your master password "
                                    "every 24 hours or after PC reboot.");
                case Settings::UnlockPreset::Strict:
                    return Text::tr("Always require your master password whenever a vault is locked or Qafl is reopened.");
                }
                return {};
            }

            void syncUnlockPresetState()
            {
                if (!m_unlockPresetSeg) {
                    return;
                }
                const bool bioAvailable = getQuickUnlock()->isAvailable();
                const bool managed = config()->isManaged(Config::Security_QuickUnlock);
                const bool managedOff = managed && !config()->get(Config::Security_QuickUnlock).toBool();
                const bool allowBiometric = bioAvailable && !managedOff;
                const Settings::UnlockPreset preset = allowBiometric ? Settings::unlockPreset() : Settings::UnlockPreset::Strict;
                if (preset != Settings::UnlockPreset::Strict) {
                    m_lastBiometricPreset = preset;
                }
                m_unlockPresetSeg->setCurrentValue(int(preset));
                for (auto* btn : m_unlockPresetSeg->buttons()) {
                    if (!btn) {
                        continue;
                    }
                    const auto val = static_cast<Settings::UnlockPreset>(btn->property("qaflSegmentValue").toInt());
                    if (val == Settings::UnlockPreset::Strict) {
                        btn->setEnabled(!managed || managedOff);
                    } else {
                        btn->setEnabled(allowBiometric && !managed);
                    }
                }
                if (m_unlockPresetCaption) {
                    m_unlockPresetCaption->setText(
                        bioAvailable
                            ? unlockPresetDescription(preset)
                            : Text::tr("Windows Hello is not set up on this PC. Set up a PIN or fingerprint in "
                                       "Windows Settings to use Convenient or Balanced unlock."));
                }
            }

            void syncAccentState()
            {
                const bool hc = isHighContrast();
                const auto currentAccent = Settings::accent();
                for (const auto& btn : std::as_const(m_accentButtons)) {
                    if (!btn) {
                        continue;
                    }
                    const QSignalBlocker blocker(btn.data());
                    btn->setChecked(btn->accent() == currentAccent);
                    btn->setEnabled(!hc);
                    btn->update();
                }
                if (m_accentCaption) {
                    m_accentCaption->setText(
                        hc ? Text::tr("High contrast themes use their own accessible accent color.")
                           : Text::tr("Teal is Qafl's identity; all presets pass WCAG contrast checks in Light and Dark themes."));
                }
            }

            void syncLanguageQuickSegment()
            {
                if (!m_languageQuickSeg || !m_languageCombo) {
                    return;
                }
                const QString code = m_languageCombo->currentData().toString();
                if (code == QLatin1String("ar") || code.startsWith(QLatin1String("ar_"))) {
                    m_languageQuickSeg->setCurrentValue(QStringLiteral("ar"));
                } else if (code == QLatin1String("en") || code.startsWith(QLatin1String("en_"))) {
                    m_languageQuickSeg->setCurrentValue(QStringLiteral("en"));
                } else {
                    m_languageQuickSeg->setCurrentValue(QVariant());
                }
            }

            void refreshRowDensities()
            {
                const int minH = Metrics::settingsRowMinHeight();
                for (auto* w : m_dialog->findChildren<QWidget*>()) {
                    if (w->property("qaflSettingsRow").toBool()) {
                        w->setMinimumHeight(minH);
                    }
                }
            }

            void refreshBackupsAsync()
            {
                if (!m_backupList || !m_restoreBackupButton) {
                    return;
                }
                QString vaultPath;
                if (auto* mw = qobject_cast<MainWindow*>(m_dialog->window())) {
                    if (auto* tabs = mw->findChild<DatabaseTabWidget*>(QStringLiteral("tabWidget"))) {
                        if (auto* dbw = tabs->currentDatabaseWidget(); dbw && dbw->database()) {
                            vaultPath = dbw->database()->filePath();
                        }
                    }
                }
                const QString pattern = config()->get(Config::BackupFilePathPattern).toString();
                if (vaultPath.isEmpty()) {
                    m_backupList->clear();
                    auto* empty = new QListWidgetItem(Text::tr("Open a vault to see its local backup history."), m_backupList);
                    empty->setFlags(Qt::NoItemFlags);
                    m_restoreBackupButton->setEnabled(false);
                    return;
                }

                const quint64 generation = ++m_backupScanGen;
                auto* watcher = new QFutureWatcher<QVector<BackupEntry>>(this);
                connect(watcher, &QFutureWatcher<QVector<BackupEntry>>::finished, this, [this, watcher, generation] {
                    const QVector<BackupEntry> found = watcher->result();
                    watcher->deleteLater();
                    if (generation != m_backupScanGen || !m_backupList || !m_restoreBackupButton) {
                        return;
                    }
                    m_backupList->clear();
                    const int limit = qMin<int>(5, found.size());
                    for (int i = 0; i < limit; ++i) {
                        const auto& b = found.at(i);
                        auto* item = new QListWidgetItem(
                            QStringLiteral("%1  ·  %2  ·  %3")
                                .arg(Qafl::isolateLtr(b.fileName),
                                     Qafl::formatDateTime(b.lastModified),
                                     formatBytes(b.sizeBytes)),
                            m_backupList);
                        item->setData(Qt::UserRole, b.absolutePath);
                    }
                    if (limit == 0) {
                        auto* empty = new QListWidgetItem(
                            Text::tr("No local backup files found next to this vault yet."), m_backupList);
                        empty->setFlags(Qt::NoItemFlags);
                        m_restoreBackupButton->setEnabled(false);
                    } else {
                        m_backupList->setCurrentRow(0);
                        m_restoreBackupButton->setEnabled(true);
                    }
                });

                watcher->setFuture(QtConcurrent::run([vaultPath, pattern]() -> QVector<BackupEntry> {
                    QVector<BackupEntry> results;
                    const QFileInfo vaultInfo(vaultPath);
                    const QString vaultAbs = vaultInfo.absoluteFilePath();
                    QSet<QString> seenPaths;
                    const QString resolvedPattern = Tools::substituteBackupFilePath(pattern, vaultPath);
                    const QString resolvedPatternAbs =
                        resolvedPattern.isEmpty() ? QString() : QFileInfo(resolvedPattern).absoluteFilePath();

                    QList<QPair<QDir, bool>> dirs;
                    const QDir rollingDir(vaultInfo.dir().filePath(QStringLiteral(".qafl-backups")));
                    if (rollingDir.exists()) {
                        dirs.append({rollingDir, true});
                    }
                    dirs.append({vaultInfo.dir(), false});
                    if (!resolvedPattern.isEmpty()) {
                        const QFileInfo patternInfo(resolvedPattern);
                        if (patternInfo.dir().exists() && patternInfo.dir() != vaultInfo.dir()
                            && patternInfo.dir() != rollingDir) {
                            dirs.append({patternInfo.dir(), false});
                        }
                    }

                    const QString basePrefix = vaultInfo.completeBaseName();
                    const auto isGenuineBackup = [&basePrefix, &resolvedPatternAbs](const QFileInfo& candidate,
                                                                                    bool inRollingDir) -> bool {
                        const QString abs = candidate.absoluteFilePath();
                        if (!resolvedPatternAbs.isEmpty() && abs.compare(resolvedPatternAbs, Qt::CaseInsensitive) == 0) {
                            return true;
                        }
                        const QString name = candidate.fileName();
                        if (!name.endsWith(QLatin1String(".kdbx"), Qt::CaseInsensitive)) {
                            return false;
                        }
                        if (name.compare(basePrefix + QStringLiteral(".kdbx"), Qt::CaseInsensitive) == 0) {
                            return false;
                        }
                        if (inRollingDir) {
                            return name.startsWith(basePrefix + QLatin1Char('_'), Qt::CaseInsensitive);
                        }
                        if (name.compare(basePrefix + QStringLiteral(".old.kdbx"), Qt::CaseInsensitive) == 0) {
                            return true;
                        }
                        return name.startsWith(basePrefix + QLatin1Char('_'), Qt::CaseInsensitive)
                               || name.startsWith(basePrefix + QLatin1Char('.'), Qt::CaseInsensitive)
                               || name.startsWith(basePrefix + QStringLiteral("-backup"), Qt::CaseInsensitive)
                               || name.startsWith(basePrefix + QStringLiteral("-restored-copy-"), Qt::CaseInsensitive);
                    };

                    for (const auto& [dir, inRollingDir] : dirs) {
                        for (const QFileInfo& candidate :
                             dir.entryInfoList({QStringLiteral("*.kdbx")},
                                               QDir::Files | QDir::Readable,
                                               QDir::Time)) {
                            const QString abs = candidate.absoluteFilePath();
                            if (abs != vaultAbs && !seenPaths.contains(abs) && isGenuineBackup(candidate, inRollingDir)) {
                                seenPaths.insert(abs);
                                results.append({candidate.fileName(), abs, candidate.lastModified(), candidate.size()});
                            }
                        }
                    }
                    std::sort(results.begin(), results.end(), [](const BackupEntry& a, const BackupEntry& b) {
                        return a.lastModified > b.lastModified;
                    });
                    return results;
                }));
            }

            void refreshGroupBoxMargins()
            {
                if (m_browserWidget) {
                    for (auto* group : m_browserWidget->findChildren<QGroupBox*>()) {
                        updateGroupBoxLayoutMargin(group);
                    }
                }
                if (m_advancedTabs) {
                    for (auto* group : m_advancedTabs->findChildren<QGroupBox*>()) {
                        updateGroupBoxLayoutMargin(group);
                    }
                }
            }

            void refreshDoneButtonDirection()
            {
                const bool rtl = m_dialog->layoutDirection() == Qt::RightToLeft;
                const auto arrowIcon = icons()->icon(rtl ? QStringLiteral("arrow-right") : QStringLiteral("arrow-left"));
                if (m_doneBtn) {
                    m_doneBtn->setIcon(arrowIcon);
                }
                if (m_advancedBackBtn) {
                    m_advancedBackBtn->setIcon(arrowIcon);
                }
            }

            void refreshRichText()
            {
                const auto t = current();
                const bool rtl = m_dialog->layoutDirection() == Qt::RightToLeft;
                const QString dir = rtl ? QStringLiteral("rtl") : QStringLiteral("ltr");
                const QString accent = QColor(t.accent).name();
                const QString secondary = QColor(t.textSecondary).name();

                if (m_aboutTitle) {
                    QString titleText = Text::tr("Qafl · قفل").toHtmlEscaped();
                    titleText.replace(QStringLiteral("·"),
                                      QStringLiteral("<span style=\"color:%1\">·</span>").arg(secondary));
                    m_aboutTitle->setTextFormat(Qt::RichText);
                    m_aboutTitle->setText(QStringLiteral("<div dir=\"%1\">%2</div>").arg(dir, titleText));
                }

                if (m_aboutLinks) {
                    const auto link = [&accent](const char* url, const QString& label) {
                        return QStringLiteral("<a style=\"color:%1;\" href=\"%2\">%3</a>")
                            .arg(accent, QString::fromLatin1(url), label.toHtmlEscaped());
                    };
                    const QStringList destinations{
                        link(qaflRepo, Text::tr("Qafl on GitHub")),
                        link(qaflIssues, Text::tr("Report a problem")),
                        link("https://keepassxc.org/donate", Text::tr("Support KeePassXC (upstream)")),
                    };
                    m_aboutLinks->setTextFormat(Qt::RichText);
                    m_aboutLinks->setText(
                        QStringLiteral("<div dir=\"%1\">%2</div>")
                            .arg(dir, destinations.join(QStringLiteral("&nbsp; · &nbsp;"))));
                }
            }

            void installSearchAndDoneChrome()
            {
                if (!m_categories || !m_categories->parentWidget()) {
                    return;
                }
                auto* railLayout = qobject_cast<QVBoxLayout*>(m_categories->parentWidget()->layout());
                if (!railLayout) {
                    return;
                }

                // Top "Back to vault" / Done button on nav rail.
                m_doneBtn = new QPushButton(Text::tr("Back to vault"), m_categories->parentWidget());
                m_doneBtn->setObjectName(QStringLiteral("qaflSettingsDoneButton"));
                m_doneBtn->setProperty("qaflSettingsBack", true);
                m_doneBtn->setAccessibleName(Text::tr("Back to vault"));
                m_doneBtn->setAccessibleDescription(Text::tr("Close settings and return to your vault."));
                m_doneBtn->setCursor(Qt::PointingHandCursor);
                Type::apply(m_doneBtn, Type::captionStrong);
                connect(m_doneBtn, &QPushButton::clicked, this, [this] {
                    m_dialog->flushExtraPages();
                    emit m_dialog->rejected();
                });

                auto* headerWrap = new QWidget(m_categories->parentWidget());
                auto* headerLayout = new QVBoxLayout(headerWrap);
                headerLayout->setContentsMargins(4, 4, 4, 4);
                headerLayout->setSpacing(6);
                headerLayout->addWidget(m_doneBtn, 0, Qt::AlignLeading);

                m_search = new QLineEdit(headerWrap);
                m_search->setObjectName(QStringLiteral("qaflSettingsSearch"));
                const auto placeholder = Text::tr("Find a setting");
                m_search->setPlaceholderText(placeholder);
                m_search->setAccessibleName(placeholder);
                m_search->setAccessibleDescription(Text::tr("Filter settings across all categories."));
                m_search->setClearButtonEnabled(true);
                m_search->setMinimumHeight(Metrics::buttonHeight());
                Type::apply(m_search, Type::caption);
                headerLayout->addWidget(m_search);
                railLayout->insertWidget(0, headerWrap);

                // Empty-search label shown inside nav rail when zero categories match.
                m_searchEmptyLabel = new QLabel(Text::tr("No matching settings"), m_categories->parentWidget());
                m_searchEmptyLabel->setObjectName(QStringLiteral("qaflSettingsSearchEmpty"));
                m_searchEmptyLabel->setProperty("qaflSecondary", true);
                m_searchEmptyLabel->setAlignment(Qt::AlignCenter);
                m_searchEmptyLabel->setWordWrap(true);
                m_searchEmptyLabel->setContentsMargins(8, 16, 8, 16);
                Type::apply(m_searchEmptyLabel, Type::caption);
                m_searchEmptyLabel->hide();
                railLayout->addWidget(m_searchEmptyLabel);

                m_searchTimer = new QTimer(this);
                m_searchTimer->setSingleShot(true);
                m_searchTimer->setInterval(80);
                connect(m_searchTimer, &QTimer::timeout, this, [this] {
                    applySearchFilter(m_search ? m_search->text() : QString());
                });
                connect(m_search, &QLineEdit::textChanged, this, [this](const QString& text) {
                    if (text.isEmpty()) {
                        m_searchTimer->stop();
                        applySearchFilter(QString());
                    } else {
                        m_searchTimer->start();
                    }
                });
                connect(m_search, &QLineEdit::returnPressed, this, [this] {
                    m_searchTimer->stop();
                    applySearchFilter(m_search ? m_search->text() : QString());
                });
                refreshDoneButtonDirection();
            }

            void buildSearchIndex()
            {
                m_searchIndex.clear();
                for (int pageIdx = 0; pageIdx < m_stack->count() && pageIdx < m_categories->count(); ++pageIdx) {
                    auto* pageWidget = m_stack->widget(pageIdx);
                    for (auto* sec : pageWidget->findChildren<QWidget*>()) {
                        if (!sec->property("qaflSettingsSectionContainer").toBool()) {
                            continue;
                        }
                        QString heading;
                        if (auto* h = sec->findChild<QLabel*>(QStringLiteral("qaflSettingsSectionHeading"),
                                                              Qt::FindDirectChildrenOnly)) {
                            heading = h->text();
                        }
                        for (auto* row : sec->findChildren<QWidget*>()) {
                            if (!row->property("qaflSettingsRow").toBool()) {
                                continue;
                            }
                            QStringList tokens{heading};
                            for (auto* btn : row->findChildren<QAbstractButton*>()) {
                                tokens.append(btn->text());
                                tokens.append(btn->accessibleName());
                            }
                            for (auto* lbl : row->findChildren<QLabel*>()) {
                                tokens.append(lbl->text());
                            }
                            m_searchIndex.append({pageIdx, sec, row, tokens.join(QLatin1Char(' ')).toCaseFolded()});
                        }
                    }
                }
            }

            void applySearchFilter(const QString& rawQuery)
            {
                const QString query = rawQuery.trimmed().toCaseFolded();
                const bool filtering = !query.isEmpty();

                int firstMatchedPage = -1;
                const int currentRow = m_categories->currentRow();
                bool currentStillMatches = false;
                QSet<int> matchedPages;

                // Track per-section visibility cleanly.
                QHash<QWidget*, bool> sectionHasVisibleRow;
                for (const auto& entry : m_searchIndex) {
                    if (!entry.section || !entry.row) {
                        continue;
                    }
                    if (entry.section->property("qaflBaseHidden").toBool()) {
                        continue;
                    }
                    if (!filtering) {
                        const bool baseHidden = entry.row->property("qaflBaseHidden").toBool();
                        entry.row->setVisible(!baseHidden);
                        if (!baseHidden) {
                            sectionHasVisibleRow[entry.section] = true;
                        }
                        continue;
                    }
                    if (entry.row->property("qaflBaseHidden").toBool()) {
                        entry.row->setVisible(false);
                        continue;
                    }
                    auto* item = m_categories->item(entry.pageIndex);
                    const bool catMatch = item && item->text().toCaseFolded().contains(query);
                    const bool rowMatch = catMatch || entry.foldedText.contains(query);
                    entry.row->setVisible(rowMatch);
                    if (rowMatch) {
                        sectionHasVisibleRow[entry.section] = true;
                        matchedPages.insert(entry.pageIndex);
                    }
                }

                for (int pageIdx = 0; pageIdx < m_stack->count() && pageIdx < m_categories->count(); ++pageIdx) {
                    auto* pageWidget = m_stack->widget(pageIdx);
                    auto* item = m_categories->item(pageIdx);
                    bool pageMatches = !filtering || matchedPages.contains(pageIdx);
                    if (filtering && !pageMatches && item && item->text().toCaseFolded().contains(query)) {
                        pageMatches = true;
                    }

                    bool hasStructuredSections = false;
                    for (auto* sec : pageWidget->findChildren<QWidget*>()) {
                        if (!sec->property("qaflSettingsSectionContainer").toBool()) {
                            continue;
                        }
                        hasStructuredSections = true;
                        if (sec->property("qaflBaseHidden").toBool()) {
                            continue;
                        }
                        const bool secVisible = !filtering || sectionHasVisibleRow.value(sec, false);
                        sec->setVisible(secVisible);

                        // Single clean divider pass: never show a divider above the first visible row.
                        if (auto* card = sec->findChild<QFrame*>(QString(), Qt::FindDirectChildrenOnly)) {
                            bool seenRow = false;
                            if (auto* lay = card->layout()) {
                                for (int i = 0; i < lay->count(); ++i) {
                                    auto* w = lay->itemAt(i)->widget();
                                    if (!w) {
                                        if (auto* sub = lay->itemAt(i)->layout()) {
                                            for (int j = 0; j < sub->count(); ++j) {
                                                if (auto* sw = sub->itemAt(j)->widget(); sw && !sw->isHidden()) {
                                                    seenRow = true;
                                                }
                                            }
                                        }
                                        continue;
                                    }
                                    if (w->property("qaflSettingsDivider").toBool()) {
                                        auto* target =
                                            qobject_cast<QWidget*>(w->property("qaflDividerForRow").value<QObject*>());
                                        w->setVisible(seenRow && target && !target->isHidden());
                                    } else if (!w->isHidden()) {
                                        seenRow = true;
                                    }
                                }
                            }
                        }
                    }

                    // Fallback text search for upstream/power pages (Browser, Advanced tabs).
                    if (filtering && !pageMatches && (!hasStructuredSections || pageIdx == AdvancedPage || pageIdx == BrowserPage)) {
                        for (auto* lbl : pageWidget->findChildren<QLabel*>()) {
                            if (lbl->text().toCaseFolded().contains(query)) {
                                pageMatches = true;
                                break;
                            }
                        }
                        if (!pageMatches) {
                            for (auto* btn : pageWidget->findChildren<QAbstractButton*>()) {
                                if (btn->text().toCaseFolded().contains(query)) {
                                    pageMatches = true;
                                    break;
                                }
                            }
                        }
                    }

                    if (item) {
                        item->setHidden(filtering && !pageMatches);
                    }
                    if (pageMatches) {
                        if (firstMatchedPage < 0) {
                            firstMatchedPage = pageIdx;
                        }
                        if (pageIdx == currentRow) {
                            currentStillMatches = true;
                        }
                    }
                }

                if (m_searchEmptyLabel) {
                    m_searchEmptyLabel->setVisible(filtering && firstMatchedPage < 0);
                }
                if (filtering && !currentStillMatches && firstMatchedPage >= 0) {
                    m_categories->setCurrentRow(firstMatchedPage);
                    m_stack->setCurrentIndex(firstMatchedPage);
                }
            }

            ApplicationSettingsWidget* const m_dialog;
            QListWidget* const m_categories;
            QStackedWidget* const m_stack;
            QPushButton* m_doneBtn = nullptr;
            QLineEdit* m_search = nullptr;
            QLabel* m_searchEmptyLabel = nullptr;
            QTimer* m_searchTimer = nullptr;
            QVector<SearchEntry> m_searchIndex;
            QVector<QVector<QPointer<QWidget>>> m_pageTabOrders;
            QScrollArea* m_generalScroll = nullptr;
            QScrollArea* m_backupsScroll = nullptr;
            QComboBox* m_neutrals = nullptr;
            QVector<QPointer<AccentSwatchButton>> m_accentButtons;
            QPointer<QLabel> m_accentCaption;
            QPointer<SettingsSegmented> m_densitySeg;
            QPointer<ZoomControl> m_appearanceZoom;
            QPointer<ZoomControl> m_accessZoom;
            QPointer<QComboBox> m_languageCombo;
            QPointer<SettingsSegmented> m_languageQuickSeg;
            QPointer<QFrame> m_languageRestartBanner;
            QPointer<QCheckBox> m_reduceMotionCheck;
            QPointer<QCheckBox> m_focusRingsCheck;
            QPointer<SettingsSegmented> m_highContrastSeg;
            QPointer<SettingsSegmented> m_unlockPresetSeg;
            QPointer<QLabel> m_unlockPresetCaption;
            QPointer<QCheckBox> m_quickUnlockCheck;
            Settings::UnlockPreset m_lastBiometricPreset = Settings::UnlockPreset::Balanced;
            QPointer<QListWidget> m_backupList;
            QPointer<QPushButton> m_restoreBackupButton;
            QPointer<QFrame> m_cloudSyncSlot;
            quint64 m_backupScanGen = 0;
            bool m_backupsDirty = true;
            QPointer<QLineEdit> m_shortcutWidget;
            QPointer<QPushButton> m_shortcutConfigureButton;
            QWidget* m_browserColumn = nullptr;
            QVBoxLayout* m_browserLayout = nullptr;
            QPointer<QLabel> m_browserUnavailableLabel;
            QPointer<QWidget> m_browserWidget;
            QWidget* m_advancedHost = nullptr;
            QStackedWidget* m_advancedStack = nullptr;
            QGridLayout* m_powerGrid = nullptr;
            int m_powerTileCount = 0;
            QPointer<QPushButton> m_advancedBackBtn;
            QPointer<QLabel> m_advancedTitle;
            QTabWidget* m_advancedTabs = nullptr;
            QPointer<QLabel> m_aboutTitle;
            QPointer<QLabel> m_aboutLinks;
            bool m_absorbQueued = false;
            bool m_absorbing = false;
        };
    } // namespace

    QString ltrIsolate(const QString& text)
    {
        return QChar(0x2066) + text + QChar(0x2069);
    }

    void repolish(QWidget* widget)
    {
        widget->style()->unpolish(widget);
        widget->style()->polish(widget);
        widget->update();
    }

    void styleProperty(QWidget* widget, const char* name, const QVariant& value)
    {
        widget->setProperty(name, value);
        repolish(widget);
    }

    QLabel* makeCaption(QWidget* parent, const QString& text)
    {
        auto* label = new QLabel(text, parent);
        label->setObjectName(QStringLiteral("qaflRowDescription"));
        label->setTextFormat(Qt::PlainText);
        label->setWordWrap(true);
        label->setAlignment(Qt::AlignLeading | Qt::AlignTop);
        label->setProperty("qaflSecondary", true);
        Type::apply(label, Type::caption);
        auto policy = label->sizePolicy();
        policy.setVerticalPolicy(QSizePolicy::Minimum);
        label->setSizePolicy(policy);
        return label;
    }

    void pruneEmptySubLayouts(QLayout* layout)
    {
        if (!layout) {
            return;
        }
        for (int i = layout->count() - 1; i >= 0; --i) {
            QLayoutItem* item = layout->itemAt(i);
            if (QLayout* child = item->layout()) {
                pruneEmptySubLayouts(child);
                if (!layoutContainsWidget(child)) {
                    QLayoutItem* removed = layout->takeAt(i);
                    while (QLayoutItem* sub = child->takeAt(0)) {
                        delete sub;
                    }
                    delete removed;
                }
            }
        }
    }

    void updateGroupBoxLayoutMargin(QGroupBox* group)
    {
        if (auto* layout = group->layout()) {
            const int titleHeight = group->title().isEmpty() ? 0 : group->fontMetrics().height();
            const int indicatorHeight = group->isCheckable()
                ? group->style()->pixelMetric(QStyle::PM_IndicatorHeight, nullptr, group)
                : 0;
            const int headingHeight = qMax(titleHeight, indicatorHeight);
            layout->setContentsMargins(0, headingHeight > 0 ? headingHeight + 8 : 0, 0, 0);
        }
    }

    void polishUpstreamWidgets(QWidget* root)
    {
        if (!root) {
            return;
        }
        for (auto* tabs : root->findChildren<QTabWidget*>()) {
            styleProperty(tabs, "qaflSettingsTabs", true);
            for (int i = 0; i < tabs->count(); ++i) {
                if (auto* layout = tabs->widget(i)->layout()) {
                    const auto margins = layout->contentsMargins();
                    layout->setContentsMargins(0, margins.top(), 0, margins.bottom());
                }
            }
        }
        for (auto* group : root->findChildren<QGroupBox*>()) {
            group->setAlignment(Qt::AlignLeading);
            styleProperty(group, "qaflSettingsSection", true);
            Type::apply(group, Type::subtitle);
            updateGroupBoxLayoutMargin(group);
        }
        for (auto* label : root->findChildren<QLabel*>()) {
            if (label->wordWrap() && !label->buddy() && !label->property("qaflSecondary").isValid()) {
                styleProperty(label, "qaflSecondary", true);
            }
        }
        for (auto* spin : root->findChildren<QSpinBox*>()) {
            spin->setLayoutDirection(Qt::LeftToRight);
        }
    }

    void configureDialogChrome(EditWidget* dialog)
    {
        if (!dialog) {
            return;
        }
        if (auto* layout = dialog->layout()) {
            layout->setContentsMargins(16, 12, 16, 12);
            layout->setSpacing(10);
        }
        if (auto* columns = dialog->findChild<QHBoxLayout*>(QStringLiteral("horizontalLayout"))) {
            columns->setSpacing(12);
            columns->setStretch(1, 1);
        }
        auto* headline = dialog->headlineLabel();
        Type::apply(headline, Type::title);
        headline->setWordWrap(true);
        headline->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        if (auto* buttons = dialog->findChild<QDialogButtonBox*>(QStringLiteral("buttonBox"))) {
            if (auto* ok = buttons->button(QDialogButtonBox::Ok)) {
                ok->setText(QCoreApplication::translate("Qafl::Edit::Card", "Save"));
                styleProperty(ok, "qaflDialogAction", "primary");
            }
            if (auto* cancel = buttons->button(QDialogButtonBox::Cancel)) {
                cancel->setText(QCoreApplication::translate("Qafl::Edit::Card", "Cancel"));
            }
            if (auto* close = buttons->button(QDialogButtonBox::Close)) {
                close->setText(QCoreApplication::translate("Qafl::Dialogs", "Close"));
            }
        }
    }

    void configureCategoryList(QListWidget* list)
    {
        if (!list) {
            return;
        }
        list->setProperty("qaflSettingsCategories", true);
        list->setViewMode(QListView::ListMode);
        list->setWordWrap(false);
        list->setVerticalScrollMode(QAbstractItemView::ScrollPerItem);
        // CategoryListWidget reinstalls its default delegate on resize. The column
        // delegate takes precedence while the list's selection and scroll paths stay native.
        list->setItemDelegateForColumn(0, new CategoryRows(list));
    }

    void updateSidebarWidth(QListWidget* list)
    {
        if (!list || !list->parentWidget()) {
            return;
        }
        int sidebarWidth = Metrics::s(204);
        const QFontMetrics fm(Type::sidebarLabelStrong());
        for (int i = 0; i < list->count(); ++i) {
            sidebarWidth = qMax(sidebarWidth, fm.horizontalAdvance(list->item(i)->text()) + 58);
        }
        list->parentWidget()->setFixedWidth(qMin(sidebarWidth, Metrics::s(244)));
        list->viewport()->update();
    }

    CalmPage createScrollPage(QStackedWidget* stack, const char* scrollName, const char* columnName)
    {
        CalmPage page;
        page.scroll = new QScrollArea(stack);
        page.scroll->setObjectName(QLatin1String(scrollName));
        page.scroll->setProperty("qaflSettingsPage", true);
        page.scroll->setFrameShape(QFrame::NoFrame);
        page.scroll->setFrameShadow(QFrame::Plain);
        page.scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        page.scroll->setWidgetResizable(true);

        auto* centeredHost = new CenteredPageHost(ColumnMaxWidth, HorizontalPadding, page.scroll);
        page.host = centeredHost;
        auto* hostLayout = new QVBoxLayout(page.host);
        hostLayout->setContentsMargins(HorizontalPadding, 16, HorizontalPadding, 40);
        hostLayout->setSpacing(0);

        page.column = new QWidget(page.host);
        page.column->setObjectName(QLatin1String(columnName));
        page.column->setMinimumWidth(ColumnMinWidth);
        page.column->setMaximumWidth(ColumnMaxWidth);
        page.column->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        page.layout = new PageColumnLayout(page.column);
        page.layout->setContentsMargins(0, 0, 0, 0);
        page.layout->setSpacing(SectionSpacing);

        hostLayout->addWidget(page.column);
        hostLayout->addStretch(1);
        page.scroll->setWidget(page.host);
        return page;
    }

    Section addSection(CalmPage& page, const QString& title, const char* objectName)
    {
        Section section;
        section.widget = new QWidget(page.column);
        section.widget->setProperty("qaflSettingsSectionContainer", true);
        if (objectName) {
            section.widget->setObjectName(QLatin1String(objectName));
        }
        auto* outer = new QVBoxLayout(section.widget);
        outer->setContentsMargins(0, 0, 0, 0);
        outer->setSpacing(8);

        auto* heading = new QLabel(title, section.widget);
        heading->setObjectName(QStringLiteral("qaflSettingsSectionHeading"));
        heading->setTextFormat(Qt::PlainText);
        heading->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
        heading->setWordWrap(true);
        Type::apply(heading, Type::subtitle);
        outer->addWidget(heading);

        section.card = new QFrame(section.widget);
        section.card->setProperty("qaflSettingsCard", true);
        section.optionsLayout = new QVBoxLayout(section.card);
        section.optionsLayout->setContentsMargins(16, 8, 16, 8);
        section.optionsLayout->setSpacing(0);
        outer->addWidget(section.card);

        page.layout->addWidget(section.widget);
        return section;
    }

    void finalizeSection(Section& section)
    {
        if (section.visibleOptions == 0) {
            section.widget->setProperty("qaflBaseHidden", true);
            section.widget->hide();
        }
    }

    QWidget* addSettingsRow(CalmPage&,
                            Section& section,
                            const QString& title,
                            const QString& description,
                            QWidget* trailingControl,
                            bool indented,
                            bool initiallyHidden)
    {
        auto* row = new QWidget(section.card ? static_cast<QWidget*>(section.card) : section.widget);
        row->setMinimumHeight(Metrics::settingsRowMinHeight());
        auto* hLayout = new QHBoxLayout(row);
        const int vPad = Metrics::d(8, 5);
        hLayout->setContentsMargins(0, vPad, 0, vPad);
        hLayout->setSpacing(16);

        auto* textCol = new QVBoxLayout();
        textCol->setContentsMargins(0, 0, 0, 0);
        textCol->setSpacing(2);

        auto* titleLabel = new QLabel(title, row);
        titleLabel->setObjectName(QStringLiteral("qaflRowTitle"));
        titleLabel->setTextFormat(Qt::PlainText);
        titleLabel->setWordWrap(true);
        titleLabel->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
        Type::apply(titleLabel, Type::bodyStrong);
        textCol->addWidget(titleLabel);

        if (!description.isEmpty()) {
            textCol->addWidget(makeCaption(row, description));
        }
        hLayout->addLayout(textCol, 1);

        if (trailingControl) {
            hLayout->addWidget(trailingControl, 0, Qt::AlignVCenter);
        }

        addOptionRow(section, row, indented, initiallyHidden);
        if (initiallyHidden) {
            row->hide();
        } else {
            ++section.visibleOptions;
        }
        return row;
    }

    void addCheckOption(CalmPage& page,
                        Section& section,
                        QAbstractButton* control,
                        const QString& description,
                        bool indented)
    {
        if (!control) {
            return;
        }
        const bool hidden = control->isHidden();
        const QString cleanTitle = stripMnemonic(control->text());
        control->setAccessibleName(cleanTitle);
        control->setAccessibleDescription(description);

        const bool isCheckBox = qobject_cast<QCheckBox*>(control) != nullptr;
        if (isCheckBox) {
            enableToggleSwitch(control, true);
            auto* row = addSettingsRow(page, section, cleanTitle, description, control, indented, hidden);
            auto* titleLabel = row->findChild<QLabel*>(QStringLiteral("qaflRowTitle"));
            auto* descLabel = row->findChild<QLabel*>(QStringLiteral("qaflRowDescription"));
            if (titleLabel) {
                titleLabel->setBuddy(control);
            }
            new ToggleRowBinder(row, titleLabel, descLabel, control);
        } else {
            auto* row = new QWidget(section.card ? static_cast<QWidget*>(section.card) : section.widget);
            auto* rowLayout = new QVBoxLayout(row);
            rowLayout->setContentsMargins(0, 6, 0, 6);
            rowLayout->setSpacing(4);
            rowLayout->addWidget(control);
            if (!description.isEmpty()) {
                auto* captionRow = new QHBoxLayout();
                captionRow->setContentsMargins(0, 0, 0, 0);
                captionRow->setSpacing(0);
                captionRow->addSpacing(CheckboxTextIndent);
                captionRow->addWidget(makeCaption(row, description));
                rowLayout->addLayout(captionRow);
            }
            addOptionRow(section, row, indented, hidden);
            if (hidden) {
                row->hide();
            } else {
                ++section.visibleOptions;
            }
        }
        page.tabOrder.append(control);
    }

    void addCheckSpinOption(CalmPage& page,
                            Section& section,
                            QCheckBox* check,
                            QSpinBox* spin,
                            const QString& description,
                            bool indented)
    {
        if (!check || !spin) {
            return;
        }
        const bool hidden = check->isHidden() && spin->isHidden();
        const QString cleanTitle = stripMnemonic(check->text());
        enableToggleSwitch(check, true);

        spin->setLayoutDirection(Qt::LeftToRight);
        if (spin->accessibleName().isEmpty()) {
            spin->setAccessibleName(cleanTitle);
        }
        check->setAccessibleName(cleanTitle);
        check->setAccessibleDescription(description);
        spin->setAccessibleDescription(description);

        auto* trailing = new QWidget(section.card ? static_cast<QWidget*>(section.card) : section.widget);
        auto* trailingLayout = new QHBoxLayout(trailing);
        trailingLayout->setContentsMargins(0, 0, 0, 0);
        trailingLayout->setSpacing(10);
        trailingLayout->addWidget(check, 0, Qt::AlignVCenter);
        trailingLayout->addWidget(spin, 0, Qt::AlignVCenter);

        auto* row = addSettingsRow(page, section, cleanTitle, description, trailing, indented, hidden);
        auto* titleLabel = row->findChild<QLabel*>(QStringLiteral("qaflRowTitle"));
        auto* descLabel = row->findChild<QLabel*>(QStringLiteral("qaflRowDescription"));
        if (titleLabel) {
            titleLabel->setBuddy(check);
        }
        new ToggleRowBinder(row, titleLabel, descLabel, check);

        page.tabOrder.append(check);
        page.tabOrder.append(spin);
    }

    void addLabeledOption(CalmPage& page,
                          Section& section,
                          QLabel* label,
                          QWidget* control,
                          const QString& description,
                          bool forceLtr,
                          bool indented)
    {
        if (!control) {
            return;
        }
        const bool hidden = control->isHidden();
        auto* row = new QWidget(section.card ? static_cast<QWidget*>(section.card) : section.widget);
        row->setMinimumHeight(Metrics::settingsRowMinHeight());
        auto* hLayout = new QHBoxLayout(row);
        const int vPad = Metrics::d(8, 5);
        hLayout->setContentsMargins(0, vPad, 0, vPad);
        hLayout->setSpacing(16);

        auto* textCol = new QVBoxLayout();
        textCol->setContentsMargins(0, 0, 0, 0);
        textCol->setSpacing(2);
        if (label) {
            label->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
            label->setWordWrap(true);
            label->setBuddy(control);
            Type::apply(label, Type::bodyStrong);
            textCol->addWidget(label);
            if (control->accessibleName().isEmpty()) {
                control->setAccessibleName(stripMnemonic(label->text()));
            }
        }
        if (!description.isEmpty()) {
            textCol->addWidget(makeCaption(row, description));
        }
        hLayout->addLayout(textCol, 1);

        if (auto* combo = qobject_cast<QComboBox*>(control)) {
            combo->setMinimumWidth(qMax(combo->minimumWidth(), ComboMinWidth));
        }
        if (forceLtr) {
            control->setLayoutDirection(Qt::LeftToRight);
        }
        control->setAccessibleDescription(description);
        hLayout->addWidget(control, 0, Qt::AlignVCenter);

        addOptionRow(section, row, indented, hidden);
        if (hidden) {
            row->hide();
        } else {
            ++section.visibleOptions;
        }
        page.tabOrder.append(control);
    }

    void applyTabOrder(const QVector<QWidget*>& order, bool includeHidden)
    {
        QWidget* previous = nullptr;
        for (QWidget* widget : order) {
            if (!widget || (!includeHidden && widget->isHidden())) {
                continue;
            }
            if (previous) {
                QWidget::setTabOrder(previous, widget);
            }
            previous = widget;
        }
    }

    void install(ApplicationSettingsWidget* settings)
    {
        if (!settings
            || settings->findChild<QObject*>(QStringLiteral("qaflSettingsController"), Qt::FindDirectChildrenOnly)) {
            return;
        }
        configureDialogChrome(settings);
        auto* controller = new SettingsController(settings);
        controller->setObjectName(QStringLiteral("qaflSettingsController"));
    }

    void openGeneralBackups(ApplicationSettingsWidget* settings)
    {
        if (settings) {
            auto* controller = settings->findChild<QObject*>(QStringLiteral("qaflSettingsController"),
                                                             Qt::FindDirectChildrenOnly);
            if (auto* pages = dynamic_cast<SettingsController*>(controller)) {
                pages->openBackups();
            }
        }
    }

    void openSection(ApplicationSettingsWidget* settings, const QString& sectionId)
    {
        if (settings) {
            auto* controller = settings->findChild<QObject*>(QStringLiteral("qaflSettingsController"),
                                                             Qt::FindDirectChildrenOnly);
            if (auto* pages = dynamic_cast<SettingsController*>(controller)) {
                pages->openSectionById(sectionId);
            }
        }
    }

    QFrame* cloudSyncSlot(ApplicationSettingsWidget* settings)
    {
        if (settings) {
            auto* controller = settings->findChild<QObject*>(QStringLiteral("qaflSettingsController"),
                                                             Qt::FindDirectChildrenOnly);
            if (auto* pages = dynamic_cast<SettingsController*>(controller)) {
                return pages->cloudSyncSlotFrame();
            }
        }
        return nullptr;
    }
} // namespace Qafl::SettingsPages
