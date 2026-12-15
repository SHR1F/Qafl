/*
 * Copyright (C) 2026 Qafl contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */


#ifndef QAFL_SHELL_P_H
#define QAFL_SHELL_P_H

#include "gui/qafl/shell/QaflShell.h"
#include "config-keepassx.h"
#ifdef KPXC_FEATURE_BROWSER
#include "browser/BrowserService.h"
#include "browser/BrowserSettings.h"
#include "gui/qafl/settings/QaflBrowserHub.h"
#include "gui/qafl/entry/QaflEnrollTotp.h"
#endif
#include "gui/qafl/entry/QaflQrScanner.h"
#ifdef KPXC_FEATURE_NETWORK
#include "gui/qafl/vault/QaflOpenFromCloud.h"
#include "cloud/CloudSyncManager.h"
#endif
#include "gui/qafl/home/QaflHome.h"
#include "gui/styles/qafl/QaflMenus.h"
#include "gui/qafl/shell/QaflShortcuts.h"

#include "gui/styles/qafl/QaflCards.h"
#include "gui/qafl/shell/QaflCockpit.h"
#include "gui/qafl/shell/QaflCommandPalette.h"
#include "gui/qafl/entry/QaflEmergencySheet.h"
#include "gui/styles/qafl/QaflIcons.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/qafl/shell/QaflLayout.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflMotion.h"
#include "gui/qafl/home/QaflNewItem.h"
#include "gui/qafl/entry/QaflEdit.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/qafl/entry/QaflSiteLogos.h"
#include "gui/qafl/settings/QaflSettingsPages.h"
#include "gui/qafl/safety/QaflWatchtower.h"
#include "gui/styles/qafl/QaflType.h"
#include "core/Config.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/InactivityTimer.h"
#include "core/Metadata.h"
#include "core/Tools.h"
#include "gui/ApplicationSettingsWidget.h"
#include "gui/Clipboard.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/EntryPreviewWidget.h"
#include "gui/Icons.h"
#include "gui/MainWindow.h"
#include "gui/SearchWidget.h"
#include "gui/entry/EntryView.h"
#include "gui/group/GroupModel.h"
#include "gui/group/GroupView.h"
#include "gui/tag/TagView.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QButtonGroup>
#include <QCoreApplication>
#include <QCursor>
#include <QDir>
#include <QEasingCurve>
#include <QElapsedTimer>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFocusEvent>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIconEngine>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QPainter>
#include <QPainterPath>
#include <QPersistentModelIndex>
#include <QPixmapCache>
#include <QPushButton>
#include <QPointer>
#include <QScrollArea>
#include <QScopedValueRollback>
#include <QSet>
#include <QSettings>
#include <QShortcut>
#include <QSplitter>
#include <QStackedWidget>
#include <QStatusBar>
#include <QStyleOption>
#include <QStyledItemDelegate>
#include <QTabBar>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QWidgetAction>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <chrono>
#include <functional>
#include <memory>
#include <numeric>

namespace Qafl::Shell
{
    namespace detail
    {
        constexpr int SidebarWidth = Metrics::SidebarWidthBase;
        constexpr int SidebarMinWidth = Metrics::SidebarMinWidthBase;
        constexpr int SidebarMaxWidth = Metrics::SidebarMaxWidthBase;
        constexpr int SidebarCollapsedWidth = 60;
        constexpr int RowHeight = Metrics::SidebarRowComfortable;

        // D1 nav rows are s(36) tall in comfortable density, compact otherwise.
        inline int navRowHeight()
        {
            return Metrics::s(Metrics::isCompact() ? Metrics::SidebarRowCompact : 36);
        }
        constexpr int TopBarHeight = Metrics::TopBarHeightBase;
        constexpr int SearchHeight = 36;
        constexpr int SearchWidth = 640;
        constexpr int ButtonHeight = Metrics::ButtonHeightBase;
        constexpr int TopBarIconSize = 18;
        constexpr int NewItemIconSize = 14;
        constexpr int NewItemIconGap = 6;
        constexpr int NewItemHorizontalPadding = 12;
        constexpr int CategoriesDebounceMs = 120;

        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::Shell)
        };

        inline QString panelIconName(const QWidget* widget)
        {
            return (widget && widget->isRightToLeft()) ? QStringLiteral("panel-right") : QStringLiteral("panel-left");
        }

        inline QString backArrowIconName(const QWidget* widget)
        {
            return (widget && widget->isRightToLeft()) ? QStringLiteral("arrow-right") : QStringLiteral("arrow-left");
        }

        inline int countEntriesRecursive(const Group* group, const Group* exclude = nullptr)
        {
            if (!group || group == exclude) {
                return 0;
            }
            int total = group->entries().size();
            for (const auto* child : group->children()) {
                total += countEntriesRecursive(child, exclude);
            }
            return total;
        }

        inline int countFavoritesRecursive(const Group* group, const Group* exclude = nullptr)
        {
            if (!group || group == exclude) {
                return 0;
            }
            int total = 0;
            for (const auto* entry : group->entries()) {
                if (Layout::isFavorite(entry)) {
                    ++total;
                }
            }
            for (const auto* child : group->children()) {
                total += countFavoritesRecursive(child, exclude);
            }
            return total;
        }

        template <typename Matches>
        inline int countMatchingRecursive(const Group* group, const Group* exclude, const Matches& matches)
        {
            if (!group || group == exclude) {
                return 0;
            }
            int total = 0;
            for (const auto* entry : group->entries()) {
                if (matches(entry)) {
                    ++total;
                }
            }
            for (const auto* child : group->children()) {
                total += countMatchingRecursive(child, exclude, matches);
            }
            return total;
        }

        inline QFont tabularCaptionFont()
        {
            auto font = Type::caption();
#if QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)
            font.setFeature(QFont::Tag("tnum"), 1);
#endif
            return font;
        }

        inline QString tooltip(const QString& label, const QKeySequence& shortcut)
        {
            if (shortcut.isEmpty()) {
                return label;
            }
            return QStringLiteral("%1 (%2)").arg(label, shortcut.toString(QKeySequence::NativeText));
        }

        class EllipsisIconEngine final : public QIconEngine
        {
        public:
            void paint(QPainter* painter, const QRect& rect, QIcon::Mode mode, QIcon::State) override
            {
                const auto colors = current();
                const QColor color(mode == QIcon::Disabled ? colors.iconDisabled : colors.textPrimary);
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
                return new EllipsisIconEngine();
            }
        };

        class BrowserStatusButton final : public QToolButton
        {
        public:
            explicit BrowserStatusButton(QWidget* parent)
                : QToolButton(parent)
            {
                setObjectName(QStringLiteral("qaflBrowserStatus"));
                setCheckable(true);
                setFocusPolicy(Qt::StrongFocus);
                setFixedHeight(navRowHeight());
                setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
                setProperty("qaflBrowserStatus", true);
                Type::apply(this, Type::sidebarLabel);
            }

            void updateMetrics()
            {
                setFixedHeight(navRowHeight());
                updateGeometry();
                update();
            }

            void setStatus(const BrowserStatusInfo& info)
            {
                m_dotKind = info.dotKind;
                setText(info.text);
                setAccessibleName(info.text);
                setToolTip(info.text);
                update();
            }

            void setArrowHandler(std::function<void(int)> handler)
            {
                m_onArrow = std::move(handler);
            }

            QSize minimumSizeHint() const override
            {
                return {40, navRowHeight()};
            }

        protected:
            void nextCheckState() override
            {
            }

            void keyPressEvent(QKeyEvent* event) override
            {
                if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && !event->isAutoRepeat()) {
                    click();
                    event->accept();
                    return;
                }
                if (m_onArrow && (event->key() == Qt::Key_Up || event->key() == Qt::Key_Down)) {
                    m_onArrow(event->key() == Qt::Key_Up ? -1 : 1);
                    event->accept();
                    return;
                }
                QToolButton::keyPressEvent(event);
            }

            void enterEvent(QEnterEvent* event) override
            {
                m_hover.setHovered(true);
                QToolButton::enterEvent(event);
            }

            void leaveEvent(QEvent* event) override
            {
                m_hover.setHovered(false);
                QToolButton::leaveEvent(event);
            }

            void paintEvent(QPaintEvent*) override
            {
                const auto colors = current();
                const auto pill = rect().adjusted(Metrics::s(4), 1, Metrics::s(-4), -1);
                const auto visual = [this](const QRect& bounds) {
                    return QStyle::visualRect(layoutDirection(), rect(), bounds);
                };
                const bool collapsed = width() <= 72;
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                if (isChecked()) {
                    painter.setPen(hasFocus() ? QPen(QColor(colors.accent), focusRingWidth(1.5)) : QPen(Qt::NoPen));
                    painter.setBrush(QColor(colors.accentSubtle));
                    painter.drawRoundedRect(
                        pill, Metrics::sf(Metrics::RadiusContainer), Metrics::sf(Metrics::RadiusContainer));
                } else {
                    const qreal h = (std::max)(m_hover.value(), underMouse() && !Motion::enabled() ? 1.0 : 0.0);
                    if (h > 0.005) {
                        painter.setPen(Qt::NoPen);
                        painter.setBrush(QColor(colors.bgControlHover));
                        painter.drawRoundedRect(
                            QRectF(pill), Metrics::sf(Metrics::RadiusContainer), Metrics::sf(Metrics::RadiusContainer));
                    }
                    if (hasFocus()) {
                        painter.setPen(QPen(QColor(colors.accent), focusRingWidth(1.5)));
                        painter.setBrush(Qt::NoBrush);
                        painter.drawRoundedRect(
                            pill, Metrics::sf(Metrics::RadiusContainer), Metrics::sf(Metrics::RadiusContainer));
                    }
                }
                QColor dotColor(colors.textSecondary);
                if (m_dotKind == 2) {
                    dotColor = QColor(colors.success);
                } else if (m_dotKind == 1) {
                    dotColor = QColor(colors.accent);
                }
                const int dotSide = Metrics::s(8);
                const QRect dotRect = collapsed
                                          ? QRect((width() - dotSide) / 2, (height() - dotSide) / 2, dotSide, dotSide)
                                          : visual(QRect(Metrics::s(17), (height() - dotSide) / 2, dotSide, dotSide));
                painter.setPen(Qt::NoPen);
                painter.setBrush(dotColor);
                painter.drawEllipse(QRectF(dotRect));
                if (collapsed) {
                    return;
                }
                painter.setFont(Type::sidebarLabel());
                const QColor textColor = !isEnabled()
                                              ? QColor(colors.textDisabled)
                                              : isChecked()
                                                    ? QColor(colors.accentSubtleText)
                                                    : (m_dotKind == 0 ? QColor(colors.textSecondary)
                                                                    : QColor(colors.textPrimary));
                painter.setPen(textColor);
                const int textStart = Metrics::s(17) + dotSide + Metrics::s(8);
                const auto label = visual(rect().adjusted(textStart, 0, Metrics::s(-12), 0));
                painter.drawText(label,
                                 QStyle::visualAlignment(layoutDirection(), Qt::AlignLeading | Qt::AlignVCenter),
                                 painter.fontMetrics().elidedText(text(), Qt::ElideRight, label.width()));
            }

        private:
            Motion::HoverFader m_hover{this};
            std::function<void(int)> m_onArrow;
            int m_dotKind = 0;
        };

        class SyncChipButton final : public QToolButton
        {
        public:
            explicit SyncChipButton(QWidget* parent)
                : QToolButton(parent)
            {
                setObjectName(QStringLiteral("qaflSyncChip"));
                setFocusPolicy(Qt::StrongFocus);
                setFixedHeight(Metrics::s(28));
                setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
                setProperty("qaflSyncChip", true);
                Type::apply(this, Type::caption);
                setAccessibleName(Text::tr("Sync settings"));
                setToolTip(Text::tr("Sync settings"));
                hide();
            }

            void setInfo(const SyncChipInfo& info)
            {
                m_kind = info.kind;
                setText(info.text);
                if (!info.text.isEmpty()) {
                    setAccessibleName(info.text);
                }
                setToolTip(info.toolTip.isEmpty() ? info.text : info.toolTip);
                setVisible(info.visible);
                updateGeometry();
                update();
            }

            int kind() const
            {
                return m_kind;
            }

            QSize sizeHint() const override
            {
                const int textWidth = fontMetrics().horizontalAdvance(text());
                const int dot = Metrics::s(6);
                return {Metrics::s(8) + dot + Metrics::s(6) + textWidth + Metrics::s(8), Metrics::s(28)};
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
                const auto colors = current();
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                if (underMouse()) {
                    painter.setPen(Qt::NoPen);
                    painter.setBrush(QColor(colors.bgControlHover));
                    painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5),
                                            Metrics::sf(Metrics::RadiusControl),
                                            Metrics::sf(Metrics::RadiusControl));
                }
                if (hasFocus()) {
                    painter.setPen(QPen(QColor(colors.accent), focusRingWidth(1.5)));
                    painter.setBrush(Qt::NoBrush);
                    painter.drawRoundedRect(QRectF(rect()).adjusted(0.75, 0.75, -0.75, -0.75),
                                            Metrics::sf(Metrics::RadiusControl),
                                            Metrics::sf(Metrics::RadiusControl));
                }
                const auto visual = [this](const QRect& bounds) {
                    return QStyle::visualRect(layoutDirection(), rect(), bounds);
                };
                QColor dotColor(colors.textSecondary);
                if (m_kind == 0) {
                    dotColor = QColor(colors.success);
                } else if (m_kind == 1) {
                    dotColor = QColor(colors.accent);
                } else if (m_kind == 3) {
                    dotColor = QColor(colors.danger);
                }
                const int dotSide = Metrics::s(6);
                const QRect dotRect(visual(QRect(Metrics::s(8), (height() - dotSide) / 2, dotSide, dotSide)));
                painter.setPen(Qt::NoPen);
                painter.setBrush(dotColor);
                painter.drawEllipse(QRectF(dotRect));
                painter.setFont(Type::caption());
                painter.setPen(QColor(m_kind == 3 ? colors.danger : colors.textSecondary));
                const int textStart = Metrics::s(8) + dotSide + Metrics::s(6);
                const auto label = visual(rect().adjusted(textStart, 0, Metrics::s(-8), 0));
                painter.drawText(label,
                                 QStyle::visualAlignment(layoutDirection(), Qt::AlignLeading | Qt::AlignVCenter),
                                 painter.fontMetrics().elidedText(text(), Qt::ElideRight, label.width()));
            }

        private:
            int m_kind = 2;
        };

        inline QToolButton* toolbarButton(QWidget* parent, const char* name, const QString& label)
        {
            auto* button = new QToolButton(parent);
            button->setObjectName(QLatin1String(name));
            button->setText(label);
            button->setAccessibleName(label);
            button->setToolTip(label);
            button->setFocusPolicy(Qt::StrongFocus);
            button->setFixedHeight(Metrics::s(ButtonHeight));
            button->setIconSize(Metrics::size(18, 18));
            button->setToolButtonStyle(Qt::ToolButtonTextOnly);
            button->setProperty("qaflShellButton", true);
            Type::apply(button, Type::bodyStrong);
            return button;
        }

        inline void bindButton(QToolButton* button, QAction* command, const QString& label, bool showIcon = false)
        {
            if (!command) {
                return;
            }
            const auto refresh = [button, command, label, showIcon] {
                button->setEnabled(command->isEnabled());
                button->setToolTip(tooltip(label, command->shortcut()));
                if (showIcon) {
                    button->setIcon(command->icon());
                }
            };
            QObject::connect(command, &QAction::changed, button, refresh);
            QObject::connect(button, &QToolButton::clicked, command, &QAction::trigger);
            refresh();
        }

        class VaultSwitcherButton final : public QToolButton
        {
        public:
            enum class StatusKind
            {
                None,
                Saved,
                Saving,
                Unsaved,
                Failed
            };

            explicit VaultSwitcherButton(QWidget* parent)
                : QToolButton(parent)
            {
                setObjectName(QStringLiteral("qaflVaultSwitcher"));
                setFocusPolicy(Qt::StrongFocus);
                updateMetrics();
                setPopupMode(QToolButton::InstantPopup);
                setIcon(icons()->applicationIcon());
                Type::apply(this, Type::sidebarLabelStrong);
                installThemeRefresh(this, [this] { update(); });
                connect(&Settings::changes(), &Settings::Changes::uiZoomChanged, this, [this] { updateMetrics(); });
            }

            void updateMetrics()
            {
                setFixedSize(Metrics::sidebarWidth(), Metrics::vaultSwitcherHeight());
                const int crest = Metrics::s(24); // spec 2.1: the real logo at 24 px
                setIconSize({crest, crest});
                update();
            }

            void setVaultLabel(const QString& name, const QString& subtitle, StatusKind statusKind = StatusKind::None)
            {
                m_vaultLabel = name;
                m_subtitle = subtitle;
                m_statusKind = statusKind;
                setText(name);
                setAccessibleDescription(m_subtitle);
                update();
            }

        protected:
            void focusInEvent(QFocusEvent* event) override
            {
                const auto reason = event->reason();
                m_keyboardFocus = reason == Qt::TabFocusReason || reason == Qt::BacktabFocusReason
                                  || reason == Qt::ShortcutFocusReason;
                QToolButton::focusInEvent(event);
            }

            void focusOutEvent(QFocusEvent* event) override
            {
                m_keyboardFocus = false;
                QToolButton::focusOutEvent(event);
            }

            void keyPressEvent(QKeyEvent* event) override
            {
                if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && !event->isAutoRepeat()) {
                    showMenu();
                    event->accept();
                    return;
                }
                QToolButton::keyPressEvent(event);
            }

            void paintEvent(QPaintEvent*) override
            {
                const auto colors = current();
                const auto visual = [this](const QRect& bounds) {
                    return QStyle::visualRect(layoutDirection(), rect(), bounds);
                };

                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);

                const bool showFocus = hasFocus() && (Settings::alwaysShowFocusRings() || m_keyboardFocus);
                const qreal inset = isHighContrast() && showFocus ? focusRingWidth() / 2.0 : 0.5;
                const QRectF frame = QRectF(rect()).adjusted(inset, inset, -inset, -inset);
                const bool active = isDown() || (menu() && menu()->isVisible());
                painter.setBrush(active || underMouse() ? QColor(colors.bgControlHover) : Qt::transparent);
                painter.setPen(showFocus ? QPen(QColor(colors.accent), focusRingWidth(1.5)) : QPen(Qt::NoPen));
                painter.drawRoundedRect(frame, Metrics::sf(9), Metrics::sf(9));

                const int crestSide = Metrics::s(24);
                const QRect crestRect = visual(QRect(Metrics::s(6), (height() - crestSide) / 2, crestSide, crestSide));
                icon().paint(&painter, crestRect, Qt::AlignCenter, isEnabled() ? QIcon::Normal : QIcon::Disabled);

                const int textStart = 6 + crestSide + 8;
                constexpr int ChevronGap = 8;
                constexpr int ChevronWidth = 8;
                constexpr int TrailingPad = 6;
                const int maxTextWidth = (std::max)(0, width() - textStart - ChevronGap - ChevronWidth - TrailingPad);
                painter.setFont(Type::sidebarLabelStrong());
                const QString elided = painter.fontMetrics().elidedText(m_vaultLabel, Qt::ElideRight, maxTextWidth);
                const int textWidth = (std::min)(maxTextWidth, painter.fontMetrics().horizontalAdvance(elided));
                const int titleHeight = painter.fontMetrics().height();
                const int subtitleHeight = m_subtitle.isEmpty() ? 0 : QFontMetrics(Type::caption()).height();
                const int top = (height() - titleHeight - subtitleHeight) / 2;
                const QRect textRect = visual(QRect(textStart, top, maxTextWidth, titleHeight));
                painter.setPen(QColor(isEnabled() ? colors.textPrimary : colors.textDisabled));
                painter.drawText(textRect,
                                 QStyle::visualAlignment(layoutDirection(), Qt::AlignLeading | Qt::AlignVCenter),
                                 elided);
                if (subtitleHeight) {
                    int subStart = textStart;
                    if (m_statusKind != StatusKind::None) {
                        constexpr int DotSize = 6;
                        const QRect dotRect = visual(
                            QRect(textStart, top + titleHeight + (subtitleHeight - DotSize) / 2, DotSize, DotSize));
                        QColor dotColor(colors.success);
                        if (m_statusKind == StatusKind::Saving) {
                            dotColor = QColor(colors.info);
                        } else if (m_statusKind == StatusKind::Unsaved) {
                            dotColor = QColor(colors.warningIcon);
                        } else if (m_statusKind == StatusKind::Failed) {
                            dotColor = QColor(colors.danger);
                        }
                        painter.save();
                        painter.setPen(Qt::NoPen);
                        painter.setBrush(dotColor);
                        painter.drawEllipse(QRectF(dotRect));
                        painter.restore();
                        subStart += DotSize + 5;
                    }
                    painter.setFont(Type::caption());
                    painter.setPen(QColor(m_statusKind == StatusKind::Failed ? colors.danger : colors.textSecondary));
                    const int subAvail = (std::max)(0, width() - subStart - TrailingPad);
                    const QString elidedSub = Shell::compactStatus(m_subtitle, painter.fontMetrics(), subAvail);
                    painter.drawText(visual(QRect(subStart, top + titleHeight, subAvail, subtitleHeight)),
                                     QStyle::visualAlignment(layoutDirection(), Qt::AlignLeading | Qt::AlignVCenter),
                                     elidedSub);
                }

                const QPointF chevronCenter =
                    QRectF(visual(QRect(textStart + textWidth + ChevronGap, top, ChevronWidth, titleHeight))).center();
                QPainterPath chevron;
                chevron.moveTo(chevronCenter + QPointF(-4.0, -2.0));
                chevron.lineTo(chevronCenter + QPointF(0.0, 2.0));
                chevron.lineTo(chevronCenter + QPointF(4.0, -2.0));
                painter.setPen(QPen(QColor(colors.textSecondary), 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                painter.setBrush(Qt::NoBrush);
                painter.drawPath(chevron);
            }

        private:
            QString m_vaultLabel;
            QString m_subtitle;
            StatusKind m_statusKind = StatusKind::None;
            bool m_keyboardFocus = false;
        };

        class SidebarButton final : public QToolButton
        {
        public:
            SidebarButton(const char* name, const QString& label, const QIcon& icon, QWidget* parent)
                : QToolButton(parent)
            {
                setObjectName(QLatin1String(name));
                setProperty("qaflCount", -1);
                setText(label);
                setAccessibleName(label);
                setToolTip(label);
                setIcon(icon);
                setCheckable(true);
                setFocusPolicy(Qt::StrongFocus);
                setFixedHeight(navRowHeight());
                setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
                Type::apply(this, Type::sidebarLabel);
            }

            void updateMetrics()
            {
                setFixedHeight(navRowHeight());
                updateGeometry();
                update();
            }

            void setWarningBadge(bool warning)
            {
                if (m_warningBadge != warning) {
                    m_warningBadge = warning;
                    update();
                }
            }

            void setCountRevealOnHover(bool reveal)
            {
                m_countOnHoverOnly = reveal;
            }

            void setArrowHandler(std::function<void(int)> handler)
            {
                m_onArrow = std::move(handler);
            }

            void setCount(int count)
            {
                if (m_count != count) {
                    m_count = count;
                    setProperty("qaflCount", count);
                    update();
                }
            }

            int count() const
            {
                return m_count;
            }

            QSize minimumSizeHint() const override
            {
                return {40, navRowHeight()};
            }

        protected:
            void nextCheckState() override
            {
                // Navigation state is derived from the existing search, report, or group selection.
            }

            void keyPressEvent(QKeyEvent* event) override
            {
                if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && !event->isAutoRepeat()) {
                    click();
                    event->accept();
                    return;
                }
                if (m_onArrow && (event->key() == Qt::Key_Up || event->key() == Qt::Key_Down)) {
                    m_onArrow(event->key() == Qt::Key_Up ? -1 : 1);
                    event->accept();
                    return;
                }
                QToolButton::keyPressEvent(event);
            }

            void enterEvent(QEnterEvent* event) override
            {
                m_hover.setHovered(true);
                QToolButton::enterEvent(event);
            }

            void leaveEvent(QEvent* event) override
            {
                m_hover.setHovered(false);
                QToolButton::leaveEvent(event);
            }

            void paintEvent(QPaintEvent*) override
            {
                const auto colors = current();
                const auto pill = rect().adjusted(Metrics::s(4), 1, Metrics::s(-4), -1);
                const auto visual = [this](const QRect& bounds) {
                    return QStyle::visualRect(layoutDirection(), rect(), bounds);
                };
                const bool collapsed = width() <= 72;
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                if (isChecked()) {
                    painter.setPen(hasFocus() ? QPen(QColor(colors.accent), focusRingWidth(1.5)) : QPen(Qt::NoPen));
                    painter.setBrush(QColor(colors.accentSubtle));
                    painter.drawRoundedRect(
                        pill, Metrics::sf(Metrics::RadiusContainer), Metrics::sf(Metrics::RadiusContainer));
                } else {
                    const qreal h = (std::max)(m_hover.value(), underMouse() && !Motion::enabled() ? 1.0 : 0.0);
                    if (h > 0.005) {
                        const bool dark = isDark();
                        const bool highContrast = isHighContrast();
                        QColor lift(colors.textPrimary);
                        lift.setAlpha(qRound((dark ? 12.0 : 8.0) * h));
                        QColor tint(colors.accent);
                        tint.setAlpha(qRound((dark ? 26.0 : 20.0) * h));
                        painter.setPen(Qt::NoPen);
                        painter.setBrush(lift);
                        painter.drawRoundedRect(
                            QRectF(pill), Metrics::sf(Metrics::RadiusContainer), Metrics::sf(Metrics::RadiusContainer));
                        painter.setBrush(tint);
                        painter.drawRoundedRect(
                            QRectF(pill), Metrics::sf(Metrics::RadiusContainer), Metrics::sf(Metrics::RadiusContainer));
                        QColor stroke(highContrast ? colors.borderStrong : colors.accent);
                        stroke.setAlpha(qRound((highContrast ? 210.0 : (dark ? 55.0 : 48.0)) * h));
                        painter.setPen(QPen(stroke, 1.0));
                        painter.setBrush(Qt::NoBrush);
                        painter.drawRoundedRect(QRectF(pill).adjusted(0.5, 0.5, -0.5, -0.5),
                                                Metrics::sf(Metrics::RadiusContainer),
                                                Metrics::sf(Metrics::RadiusContainer));
                    }
                    if (hasFocus()) {
                        painter.setPen(QPen(QColor(colors.accent), focusRingWidth(1.5)));
                        painter.setBrush(Qt::NoBrush);
                        painter.drawRoundedRect(
                            pill, Metrics::sf(Metrics::RadiusContainer), Metrics::sf(Metrics::RadiusContainer));
                    }
                }
                if (isChecked()) {
                    painter.setPen(Qt::NoPen);
                    painter.setBrush(QColor(colors.accent));
                    const int barH = (std::max)(12, height() - 16);
                    painter.drawRoundedRect(
                        visual(QRect(4, (height() - barH) / 2, 3, barH)), Metrics::sf(1.5), Metrics::sf(1.5));
                }

                const int iconSide = Metrics::iconSizeSmall();
                const QRect iconRect =
                    collapsed ? QRect((width() - iconSide) / 2, (height() - iconSide) / 2, iconSide, iconSide)
                              : visual(QRect(Metrics::s(13), (height() - iconSide) / 2, iconSide, iconSide));
                if (isEnabled() && isChecked()) {
                    const QColor tintColor(colors.accentSubtleText);
                    const qreal dpr = devicePixelRatioF();
                    const QString cacheKey = QStringLiteral("qafl_sb_%1_%2_%3_%4")
                                                 .arg(icon().cacheKey())
                                                 .arg(iconSide)
                                                 .arg(qRound(dpr * 100.0))
                                                 .arg(static_cast<quint32>(tintColor.rgba()), 8, 16, QLatin1Char('0'));
                    QPixmap colored;
                    if (!QPixmapCache::find(cacheKey, &colored)) {
                        QPixmap pm = icon().pixmap(QSize(iconSide, iconSide), dpr, QIcon::Normal);
                        if (!pm.isNull()) {
                            QImage tinted = pm.toImage().convertToFormat(QImage::Format_ARGB32_Premultiplied);
                            {
                                QPainter tp(&tinted);
                                tp.setCompositionMode(QPainter::CompositionMode_SourceIn);
                                tp.fillRect(tinted.rect(), tintColor);
                            }
                            colored = QPixmap::fromImage(tinted);
                            colored.setDevicePixelRatio(pm.devicePixelRatio());
                            QPixmapCache::insert(cacheKey, colored);
                        }
                    }
                    if (!colored.isNull()) {
                        painter.drawPixmap(iconRect, colored);
                    }
                } else {
                    icon().paint(&painter, iconRect, Qt::AlignCenter, isEnabled() ? QIcon::Normal : QIcon::Disabled);
                }

                if (collapsed) {
                    if (m_count > 0) {
                        const QRect dotLogical(iconRect.right() - 4, iconRect.top() - 2, 7, 7);
                        painter.setPen(QPen(QColor(colors.bgSurface), 1.0));
                        painter.setBrush(QColor(m_warningBadge ? colors.warningIcon : colors.accent));
                        painter.drawEllipse(QRectF(visual(dotLogical)));
                    }
                    return;
                }

                int trailingReserve = 12;
                const bool showCount = m_count > 0
                                       && (!m_countOnHoverOnly || isChecked() || hasFocus() || underMouse()
                                           || m_hover.value() > 0.005);
                if (showCount) {
                    const QString countText = QString::number(m_count);
                    if (m_warningBadge && m_count > 0) {
                        const QFont badgeFont = Type::badge();
                        const int textW = QFontMetrics(badgeFont).horizontalAdvance(countText);
                        const int pillH = Metrics::s(18);
                        const int pillW = (std::max)(pillH, textW + Metrics::s(12));
                        const QRect badgeRect =
                            visual(QRect(width() - 10 - pillW, (height() - pillH) / 2, pillW, pillH));
                        painter.save();
                        painter.setPen(Qt::NoPen);
                        painter.setBrush(QColor(colors.bannerWarning));
                        painter.drawRoundedRect(QRectF(badgeRect), pillH / 2.0, pillH / 2.0);
                        painter.setFont(badgeFont);
                        painter.setPen(QColor(colors.warning));
                        painter.drawText(badgeRect, Qt::AlignCenter | Qt::TextSingleLine, countText);
                        painter.restore();
                        trailingReserve = 10 + pillW + 8;
                    } else {
                        const QFont countFont = tabularCaptionFont();
                        const int countWidth = QFontMetrics(countFont).horizontalAdvance(countText);
                        const QRect countRect = visual(QRect(width() - 12 - countWidth, 0, countWidth, height()));
                        painter.setFont(countFont);
                        painter.setPen(QColor(!isEnabled() ? colors.textDisabled : colors.textSecondary));
                        painter.drawText(countRect, Qt::AlignCenter | Qt::TextSingleLine, countText);
                        trailingReserve = 12 + countWidth + 8;
                    }
                }

                painter.setFont(isChecked() ? Type::sidebarLabelStrong() : Type::sidebarLabel());
                painter.setPen(QColor(!isEnabled() ? colors.textDisabled
                                                   : isChecked() ? colors.accentSubtleText : colors.textPrimary));
                const int textStart = 13 + iconSide + 10;
                const auto label = visual(rect().adjusted(textStart, 0, -trailingReserve, 0));
                painter.drawText(label,
                                 QStyle::visualAlignment(layoutDirection(), Qt::AlignLeading | Qt::AlignVCenter),
                                 painter.fontMetrics().elidedText(text(), Qt::ElideRight, label.width()));
            }

        private:
            Motion::HoverFader m_hover{this};
            std::function<void(int)> m_onArrow;
            int m_count = -1;
            bool m_warningBadge = false;
            bool m_countOnHoverOnly = false;
        };

        class RailDivider final : public QWidget
        {
        public:
            explicit RailDivider(QWidget* parent)
                : QWidget(parent)
            {
                setFixedHeight(Metrics::s(9));
                setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
                installThemeRefresh(this, [this] { update(); });
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                QPainter painter(this);
                painter.fillRect(QRect(Metrics::s(8), height() / 2, qMax(0, width() - 16), 1),
                                 QColor(current().borderSubtle));
            }
        };

        class SheetFrame final : public QFrame
        {
        public:
            explicit SheetFrame(QWidget* parent)
                : QFrame(parent)
            {
                setObjectName(QStringLiteral("qaflSheet"));
                setFrameShape(QFrame::NoFrame);
                installThemeRefresh(this, [this] {
                    applyPalette();
                    update();
                });
                applyPalette();
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                if (!isActive()) {
                    return;
                }
                const auto colors = current();
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                painter.setBrush(QColor(colors.bgSurface));
                painter.setPen(QPen(QColor(colors.borderSubtle), 1.0));
                painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5),
                                        Metrics::sf(Metrics::RadiusContainer),
                                        Metrics::sf(Metrics::RadiusContainer));
            }

        private:
            void applyPalette()
            {
                const bool active = isActive();
                setContentsMargins(active ? Metrics::margins(1, 1) : QMargins());
                const auto colors = current();
                QPalette pal = palette();
                pal.setColor(QPalette::Window, QColor(colors.bgSurface));
                pal.setColor(QPalette::Base, QColor(colors.bgSurface));
                setPalette(pal);
            }
        };

        class SheetHost final : public QWidget
        {
        public:
            explicit SheetHost(QWidget* parent = nullptr)
                : QWidget(parent)
            {
                setObjectName(QStringLiteral("qaflSheetHost"));
                setAutoFillBackground(true);
                installThemeRefresh(this, [this] {
                    applyColors();
                    syncMargins();
                    update();
                });
                applyColors();
                syncMargins();
            }

        protected:
            void changeEvent(QEvent* event) override
            {
                QWidget::changeEvent(event);
                if (event->type() == QEvent::LayoutDirectionChange || event->type() == QEvent::ApplicationLayoutDirectionChange) {
                    syncMargins();
                }
            }

        private:
            void syncMargins()
            {
                if (!isActive()) {
                    setContentsMargins(0, 0, 0, 0);
                    return;
                }
                const bool rtl = layoutDirection() == Qt::RightToLeft;
                setContentsMargins(rtl ? Metrics::s(Metrics::Space2) : 0,
                                   0,
                                   rtl ? 0 : Metrics::s(Metrics::Space2),
                                   Metrics::s(Metrics::Space2));
            }

            void applyColors()
            {
                const auto colors = current();
                QPalette pal = palette();
                pal.setColor(QPalette::Window, QColor(colors.bgWindow));
                setPalette(pal);
            }
        };

        class SectionHeading final : public QLabel
        {
        public:
            SectionHeading(const char* name, const QString& title, QWidget* parent, int topMargin = 0)
                : QLabel(parent)
            {
                setObjectName(QLatin1String(name));
                setText(title);
                setFixedHeight(Metrics::s(28) + Metrics::s(topMargin));
                setContentsMargins(Metrics::s(Metrics::Space3), Metrics::s(topMargin), Metrics::s(Metrics::Space2), 0);
                setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
                Type::apply(this, Type::captionStrong);
                const auto applyMuted = [this] {
                    auto pal = palette();
                    pal.setColor(QPalette::All, QPalette::WindowText,
                                 isActive() ? QColor(current().textSecondary) : QPalette().color(QPalette::WindowText));
                    setPalette(pal);
                };
                applyMuted();
                installThemeRefresh(this, applyMuted);
            }
        };

        // A sidebar section label that collapses its section (polish guide D: "Categories ⌄").
        // 12 px secondary semibold text, a chevron, a 6 px hover fill and the shared keyboard focus ring.
        class CollapsibleHeading final : public QToolButton
        {
        public:
            CollapsibleHeading(const char* name, const QString& title, QWidget* parent, int topMargin = 0)
                : QToolButton(parent)
                , m_topMargin(topMargin)
            {
                setObjectName(QLatin1String(name));
                setText(title);
                setAccessibleName(title);
                setCheckable(true);
                setChecked(true);
                setFocusPolicy(Qt::StrongFocus);
                setAttribute(Qt::WA_Hover, true);
                setCursor(Qt::PointingHandCursor);
                setFixedHeight(Metrics::s(28) + Metrics::s(topMargin));
                setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
                Type::apply(this, Type::captionStrong);
                connect(this, &QToolButton::toggled, this, [this](bool expanded) {
                    setAccessibleDescription(expanded ? Text::tr("Expanded") : Text::tr("Collapsed"));
                    update();
                });
                setAccessibleDescription(Text::tr("Expanded"));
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
                const QRect body = rect().adjusted(0, Metrics::s(m_topMargin), 0, 0);
                const QRectF pill = QRectF(body).adjusted(Metrics::sf(4), 1, Metrics::sf(-4), -1);
                if (isEnabled() && underMouse()) {
                    painter.setPen(Qt::NoPen);
                    painter.setBrush(QColor(colors.bgControlHover));
                    painter.drawRoundedRect(pill, Metrics::sf(Metrics::RadiusControl), Metrics::sf(Metrics::RadiusControl));
                }
                if (Painter::shouldDrawFocusRing(this)) {
                    Painter::drawFocusRing(painter, pill, Metrics::sf(Metrics::RadiusControl));
                }
                const int side = Metrics::s(Metrics::Space3);
                const int chevron = Metrics::s(12);
                const QRect labelRect = QStyle::visualRect(
                    layoutDirection(), body, body.adjusted(side, 0, -(side + chevron + Metrics::s(4)), 0));
                painter.setPen(QColor(isEnabled() ? colors.textSecondary : colors.textDisabled));
                painter.setFont(font());
                painter.drawText(labelRect,
                                 QStyle::visualAlignment(layoutDirection(), Qt::AlignLeading | Qt::AlignVCenter),
                                 painter.fontMetrics().elidedText(text(), Qt::ElideRight, labelRect.width()));
                // Chevron after the label: down when open, toward the reading direction when closed.
                const int textWidth = qMin(labelRect.width(), painter.fontMetrics().horizontalAdvance(text()));
                const QPointF center = QStyle::visualRect(layoutDirection(),
                                                          body,
                                                          QRect(side + textWidth + Metrics::s(4),
                                                                body.top() + (body.height() - chevron) / 2,
                                                                chevron,
                                                                chevron))
                                           .center();
                const qreal a = Metrics::sf(3.0);
                const qreal dir = isRightToLeft() ? -1.0 : 1.0;
                const QPolygonF arrow = isChecked()
                                            ? QPolygonF{center + QPointF(-a, -a / 2), center + QPointF(0, a / 2),
                                                        center + QPointF(a, -a / 2)}
                                            : QPolygonF{center + QPointF(-a / 2 * dir, -a), center + QPointF(a / 2 * dir, 0),
                                                        center + QPointF(-a / 2 * dir, a)};
                painter.setPen(QPen(QColor(colors.textSecondary), Metrics::sf(1.4), Qt::SolidLine, Qt::RoundCap,
                                    Qt::RoundJoin));
                painter.setBrush(Qt::NoBrush);
                painter.drawPolyline(arrow);
            }

        private:
            const int m_topMargin;
        };

        class FolderHoverAnimator final : public QObject
        {
        public:
            explicit FolderHoverAnimator(GroupView* view)
                : QObject(view)
                , m_view(view)
            {
                m_view->setProperty("qaflHoverAnim", true);
                m_view->setProperty("qaflHoverY", -1);
                m_view->setProperty("qaflHoverT", 0.0);
                m_view->setProperty("qaflFadeY", -1);
                m_view->setProperty("qaflFadeT", 0.0);
                m_view->viewport()->setMouseTracking(true);
                m_view->viewport()->installEventFilter(this);
                m_timer.setInterval(std::chrono::milliseconds(16));
                connect(&m_timer, &QTimer::timeout, this, &FolderHoverAnimator::step);
            }

            qreal progress(const QModelIndex& index, bool stateHovered) const
            {
                if (!Motion::enabled()) {
                    return stateHovered ? 1.0 : 0.0;
                }
                if (m_active.index.isValid() && m_active.index == index) {
                    return m_active.t;
                }
                if (m_fading.index.isValid() && m_fading.index == index) {
                    return m_fading.t;
                }
                return stateHovered ? 1.0 : 0.0;
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (watched == m_view->viewport()) {
                    if (event->type() == QEvent::MouseMove) {
                        const auto* me = static_cast<QMouseEvent*>(event);
                        setHovered(m_view->indexAt(me->pos()));
                    } else if (event->type() == QEvent::Leave) {
                        setHovered({});
                    }
                }
                return false;
            }

        private:
            struct Slot
            {
                QPersistentModelIndex index;
                qreal t = 0.0;
                qreal startT = 0.0;
                qreal target = 0.0;
                qint64 startMs = 0;
            };

            static constexpr qreal DurationMs = 110.0;

            void setHovered(const QModelIndex& next)
            {
                if (m_active.index == next) {
                    return;
                }
                if (!m_clock.isValid()) {
                    m_clock.start();
                }
                const qint64 now = m_clock.elapsed();
                if (!Motion::enabled()) {
                    const QPersistentModelIndex prev = m_active.index;
                    m_fading = {};
                    m_active = {};
                    if (next.isValid()) {
                        m_active.index = next;
                        m_active.t = 1.0;
                        m_active.target = 1.0;
                    }
                    syncProperties();
                    repaintRow(prev);
                    repaintRow(next);
                    return;
                }
                const QPersistentModelIndex oldFade = m_fading.index;
                if (m_active.index.isValid()) {
                    m_fading = m_active;
                    m_fading.startT = m_fading.t;
                    m_fading.target = 0.0;
                    m_fading.startMs = now;
                }
                if (next.isValid()) {
                    const qreal resumeT = (oldFade == next) ? m_fading.t : 0.0;
                    if (oldFade == next) {
                        m_fading = {};
                    }
                    m_active.index = next;
                    m_active.t = resumeT;
                    m_active.startT = resumeT;
                    m_active.target = 1.0;
                    m_active.startMs = now;
                } else {
                    m_active = {};
                }
                syncProperties();
                repaintRow(oldFade);
                repaintRow(m_fading.index);
                repaintRow(m_active.index);
                if (!m_timer.isActive()) {
                    m_timer.start();
                }
            }

            static bool advanceSlot(Slot& slot, qint64 now)
            {
                if (!slot.index.isValid()) {
                    slot.t = 0.0;
                    return false;
                }
                const qreal elapsed = static_cast<qreal>(now - slot.startMs);
                const qreal raw = std::clamp(elapsed / DurationMs, 0.0, 1.0);
                const qreal eased = QEasingCurve(QEasingCurve::OutCubic).valueForProgress(raw);
                slot.t = slot.startT + (slot.target - slot.startT) * eased;
                return raw < 1.0;
            }

            void step()
            {
                if (!m_view || !m_view->viewport()) {
                    m_timer.stop();
                    return;
                }
                const qint64 now = m_clock.elapsed();
                const bool aMoving = advanceSlot(m_active, now);
                const bool fMoving = advanceSlot(m_fading, now);
                const QPersistentModelIndex fadedIdx = m_fading.index;
                if (!fMoving && m_fading.target <= 0.0) {
                    m_fading = {};
                }
                syncProperties();
                repaintRow(m_active.index);
                repaintRow(fadedIdx);
                if (!aMoving && !fMoving) {
                    m_timer.stop();
                }
            }

            void syncProperties()
            {
                if (!m_view) {
                    return;
                }
                const int activeY = m_active.index.isValid() ? m_view->visualRect(m_active.index).y() : -1;
                const int fadeY = m_fading.index.isValid() ? m_view->visualRect(m_fading.index).y() : -1;
                m_view->setProperty("qaflHoverY", activeY);
                m_view->setProperty("qaflHoverT", activeY >= 0 ? m_active.t : 0.0);
                m_view->setProperty("qaflFadeY", fadeY);
                m_view->setProperty("qaflFadeT", fadeY >= 0 ? m_fading.t : 0.0);
            }

            void repaintRow(const QModelIndex& index) const
            {
                if (!m_view || !m_view->viewport() || !index.isValid()) {
                    return;
                }
                const QRect r = m_view->visualRect(index);
                if (r.isValid()) {
                    m_view->viewport()->update(QRect(0, r.y(), m_view->viewport()->width(), r.height()));
                }
            }

            GroupView* const m_view;
            QTimer m_timer;
            QElapsedTimer m_clock;
            Slot m_active;
            Slot m_fading;
        };

        class FolderDelegate final : public QStyledItemDelegate
        {
        public:
            explicit FolderDelegate(GroupView* view, FolderHoverAnimator* animator)
                : QStyledItemDelegate(view)
                , m_view(view)
                , m_animator(animator)
            {
            }

            QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
            {
                auto size = QStyledItemDelegate::sizeHint(option, index);
                size.setHeight(Metrics::s(32));
                return size;
            }

            void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
            {
                if (!isActive()) {
                    QStyledItemDelegate::paint(painter, option, index);
                    return;
                }
                QStyleOptionViewItem opt = option;
                initStyleOption(&opt, index);

                const auto colors = current();
                const QRect& rect = opt.rect;
                const auto visual = [&opt, &rect](const QRect& logical) {
                    return QStyle::visualRect(opt.direction, rect, logical);
                };
                const bool selected = opt.state.testFlag(QStyle::State_Selected);
                const bool stateHovered = !selected && opt.state.testFlag(QStyle::State_MouseOver);
                const qreal hoverT =
                    selected ? 0.0 : (m_animator ? m_animator->progress(index, stateHovered) : (stateHovered ? 1.0 : 0.0));
                const Group* group = nullptr;
                if (const auto* model = qobject_cast<const GroupModel*>(index.model())) {
                    group = model->groupFromIndex(index);
                }
                const Group* recycleBin =
                    (group && group->database() && group->database()->metadata()
                     && group->database()->metadata()->recycleBinEnabled())
                        ? group->database()->metadata()->recycleBin()
                        : nullptr;
                const int entryCount = group ? countEntriesRecursive(group, recycleBin) : -1;

                painter->save();
                painter->setRenderHint(QPainter::Antialiasing, true);

                // Unified full-row selection/hover pill clipped to opt.rect so it joins seamlessly with QaflPainter's branch pass.
                const int viewportW = (m_view && m_view->viewport()) ? m_view->viewport()->width() : rect.right() + 1;
                const QRect fullRow(0, rect.top(), viewportW, rect.height());
                const QRectF pill = QRectF(fullRow).adjusted(Metrics::sf(4.0), 1.0, Metrics::sf(-4.0), -1.0);
                if (selected || hoverT > 0.005) {
                    painter->save();
                    painter->setClipRect(rect, Qt::IntersectClip);
                    if (selected) {
                        painter->setPen(Qt::NoPen);
                        painter->setBrush(QColor(colors.accentSubtle));
                        painter->drawRoundedRect(
                            pill, Metrics::sf(Metrics::RadiusContainer), Metrics::sf(Metrics::RadiusContainer));
                        // Depth-0 root rows have no branch column when rootIsDecorated is false, so paint the
                        // single leading accent bar here only when opt.rect contains the row's leading edge.
                        const bool rtl = opt.direction == Qt::RightToLeft;
                        const bool hasLeadingEdge = rtl ? (rect.right() >= viewportW - 8) : (rect.left() <= 7);
                        if (hasLeadingEdge) {
                            const int barX = rtl ? fullRow.right() - 4 - 3 + 1 : fullRow.left() + 4;
                            const int barH = (std::max)(10, fullRow.height() - 16);
                            painter->setBrush(QColor(colors.accent));
                            painter->drawRoundedRect(
                                QRectF(barX, fullRow.top() + (fullRow.height() - barH) / 2.0, 3.0, barH),
                                Metrics::sf(1.5),
                                Metrics::sf(1.5));
                        }
                    } else {
                        const bool dark = isDark();
                        const bool highContrast = isHighContrast();
                        QColor lift(colors.textPrimary);
                        lift.setAlpha(qRound((dark ? 12.0 : 8.0) * hoverT));
                        QColor tint(colors.accent);
                        tint.setAlpha(qRound((dark ? 26.0 : 20.0) * hoverT));
                        painter->setPen(Qt::NoPen);
                        painter->setBrush(lift);
                        painter->drawRoundedRect(
                            pill, Metrics::sf(Metrics::RadiusContainer), Metrics::sf(Metrics::RadiusContainer));
                        painter->setBrush(tint);
                        painter->drawRoundedRect(
                            pill, Metrics::sf(Metrics::RadiusContainer), Metrics::sf(Metrics::RadiusContainer));
                        QColor stroke(highContrast ? colors.borderStrong : colors.accent);
                        stroke.setAlpha(qRound((highContrast ? 210.0 : (dark ? 55.0 : 48.0)) * hoverT));
                        painter->setPen(QPen(stroke, 1.0));
                        painter->setBrush(Qt::NoBrush);
                        painter->drawRoundedRect(pill.adjusted(0.5, 0.5, -0.5, -0.5),
                                                 Metrics::sf(Metrics::RadiusContainer),
                                                 Metrics::sf(Metrics::RadiusContainer));
                    }
                    painter->restore();
                }

                const int badgeSide = Metrics::s(22);
                const int iconLeading = rect.left() + 11;
                const QRect badgeRect =
                    visual(QRect(iconLeading, rect.top() + (rect.height() - badgeSide) / 2, badgeSide, badgeSide));
                const bool useMonochromeFolder = Settings::iconStyle() == Settings::IconStyle::Outline
                                                 && !Settings::showCustomFolderIcons();
                if (useMonochromeFolder) {
                    const QColor folderColor(selected ? colors.accentSubtleText : colors.textSecondary);
                    const int glyphSide = Metrics::s(18);
                    const qreal dpr = painter->device() ? painter->device()->devicePixelRatioF() : 1.0;
                    const QString cacheKey = QStringLiteral("qafl_fb_%1_%2_%3_%4")
                                                 .arg(QStringLiteral("folder"))
                                                 .arg(glyphSide)
                                                 .arg(qRound(dpr * 100.0))
                                                 .arg(static_cast<quint32>(folderColor.rgba()), 8, 16, QLatin1Char('0'));
                    QPixmap tinted;
                    if (!QPixmapCache::find(cacheKey, &tinted)) {
                        const QPixmap pm = IconTheme::outlineIcon(QStringLiteral("folder"))
                                               .pixmap(QSize(glyphSide, glyphSide), dpr, QIcon::Normal);
                        if (!pm.isNull()) {
                            QImage img = pm.toImage().convertToFormat(QImage::Format_ARGB32_Premultiplied);
                            {
                                QPainter tp(&img);
                                tp.setCompositionMode(QPainter::CompositionMode_SourceIn);
                                tp.fillRect(img.rect(), folderColor);
                            }
                            tinted = QPixmap::fromImage(img);
                            tinted.setDevicePixelRatio(pm.devicePixelRatio());
                            QPixmapCache::insert(cacheKey, tinted);
                        }
                    }
                    if (!tinted.isNull()) {
                        const QRect glyphRect(badgeRect.left() + (badgeSide - glyphSide) / 2,
                                              badgeRect.top() + (badgeSide - glyphSide) / 2,
                                              glyphSide,
                                              glyphSide);
                        painter->drawPixmap(glyphRect, tinted);
                    }
                } else if (!opt.icon.isNull()) {
                    const int iconSide = Metrics::iconSizeSmall();
                    const QRect iconRect(badgeRect.left() + (badgeSide - iconSide) / 2,
                                         badgeRect.top() + (badgeSide - iconSide) / 2,
                                         iconSide,
                                         iconSide);
                    opt.icon.paint(painter,
                                   iconRect,
                                   Qt::AlignCenter,
                                   opt.state & QStyle::State_Enabled ? QIcon::Normal : QIcon::Disabled);
                }

                // Right-aligned tabular folder item count, revealed on hover, selection or focus.
                int trailingReserve = 10;
                const bool showCount = entryCount > 0
                                       && (selected || hoverT > 0.005 || stateHovered
                                           || opt.state.testFlag(QStyle::State_HasFocus));
                if (showCount) {
                    const QString countText = QString::number(entryCount);
                    const QFont countFont = tabularCaptionFont();
                    const int countWidth = QFontMetrics(countFont).horizontalAdvance(countText);
                    const QRect countRect =
                        visual(QRect(rect.right() + 1 - 12 - countWidth, rect.top(), countWidth, rect.height()));
                    painter->setFont(countFont);
                    painter->setPen(QColor(selected ? colors.accentSubtleText : colors.textSecondary));
                    painter->drawText(countRect, Qt::AlignCenter | Qt::TextSingleLine, countText);
                    trailingReserve = 12 + countWidth + 8;
                }

                const int textStart = iconLeading + badgeSide + 8;
                const int textWidth = (std::max)(0, rect.right() + 1 - textStart - trailingReserve);
                const QRect textRect = visual(QRect(textStart, rect.top(), textWidth, rect.height()));
                painter->setFont(selected ? Type::sidebarLabelStrong() : Type::sidebarLabel());
                painter->setPen(QColor(selected ? colors.accentSubtleText : colors.textPrimary));
                painter->drawText(textRect,
                                  QStyle::visualAlignment(opt.direction, Qt::AlignLeading | Qt::AlignVCenter)
                                      | Qt::TextSingleLine,
                                  painter->fontMetrics().elidedText(opt.text, Qt::ElideRight, textWidth));

                const bool focusRing = (opt.state & QStyle::State_HasFocus)
                                       && (Settings::alwaysShowFocusRings()
                                           || (opt.state & QStyle::State_KeyboardFocusChange));
                if (focusRing) {
                    painter->save();
                    painter->setClipRect(rect, Qt::IntersectClip);
                    painter->setPen(QPen(QColor(colors.accent), focusRingWidth(1.5)));
                    painter->setBrush(Qt::NoBrush);
                    painter->drawRoundedRect(pill.adjusted(0.75, 0.75, -0.75, -0.75),
                                             Metrics::sf(Metrics::RadiusContainer),
                                             Metrics::sf(Metrics::RadiusContainer));
                    painter->restore();
                }
                painter->restore();
            }

        protected:
            void initStyleOption(QStyleOptionViewItem* option, const QModelIndex& index) const override
            {
                QStyledItemDelegate::initStyleOption(option, index);
                if (option->widget && option->widget->property("qaflShellSuppressSelection").toBool()) {
                    option->state &= ~QStyle::State_Selected;
                }
                if (option->state & QStyle::State_Selected) {
                    option->font = Type::sidebarLabelStrong();
                    const QColor text(current().accentSubtleText);
                    option->palette.setColor(QPalette::All, QPalette::HighlightedText, text);
                    option->palette.setColor(QPalette::All, QPalette::Text, text);
                } else {
                    option->font = Type::sidebarLabel();
                }
            }

        private:
            GroupView* const m_view;
            FolderHoverAnimator* const m_animator;
        };

        class Sidebar final : public QWidget
        {
        public:
            Sidebar(DatabaseWidget* database,
                    DatabaseTabWidget* tabs,
                    QAction* safetyCheck,
                    QAction* settingsAction,
                    QAction* autoTypeAction,
                    QLineEdit* searchEdit);

            bool restoreSidebarSearch();

            void refreshCategoriesNow();

            void refreshCounts();

            void rebuildPinnedSearches();

            QWidget* createBrowserPlaceholder(QWidget* parent, QAction* settingsAction);

            void setBrowserHubWidget(QWidget* hubWidget);

            bool isBrowserHubVisible() const;

            void showBrowserHub();

            void setRailCollapsed(bool collapsed);
            void applyResponsiveCollapse();

            void applySplitterBounds();

            void applyRailState();

            void refreshBrowserStatus();

            void updateFolderRootIndex();

            void updateGroupHeight();

            void mountTagsSection(bool active);

            bool isHomeVisible() const;

            bool isSafetyVisible() const;

            void showSafety();

            void clearSafety();

            void openSafetyEntry(Entry* entry, bool rotate);
            void openSafetyList(Watchtower::Category category);

            void bindSafetyAnalysis();

            void onDatabaseUnlocked();

            void setSafetyAttention(int count);

            QWidget* createSafetyReturnBar(QWidget* parent, QLabel** context);

            void dismissSafetyReturn();

            void openBackupSettings(QAction* settingsAction);

            void showHome();

            void hideHome();

            void insertFocusOrder(QList<QWidget*>& sequence);

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override;

            void changeEvent(QEvent* event) override;

        private:

            QList<QWidget*> tagNavigation() const;

            QList<QWidget*> sidebarNavList() const;

            void moveSidebarFocus(QWidget* from, int delta);

            void scheduleCategoriesRefresh();

            void updateCategoryButton(int index);

            void refreshCategoryIcon(int index);

            void activateSearch(const QString& query);

            Group* recycleBin() const;

            void syncRecycleBinRow();

            void refresh();

            void updateNewFolderReveal();

            DatabaseWidget* const m_database;
            DatabaseTabWidget* const m_tabs;
            const QPointer<QLineEdit> m_searchEdit;
            GroupView* const m_groups;
            TagView* const m_tags;
            SidebarButton* const m_home;
            SidebarButton* const m_all;
            SidebarButton* const m_favorites;
            SidebarButton* const m_codes;
            SidebarButton* const m_passkeysBtn;
            SidebarButton* const m_safety;
            CollapsibleHeading* const m_categoriesHeader;
            QWidget* const m_categoriesContainer;
            QLabel* const m_foldersHeader;
            RailDivider* const m_footerDivider;
            SidebarButton* const m_recycle;
            BrowserStatusButton* const m_browserBtn;
            SidebarButton* const m_settingsBtn;
            QScrollArea* m_scroll = nullptr;
            QWidget* m_scrollContent = nullptr;
            QPointer<QSplitter> m_splitter;
            QPointer<QSplitter> m_mainSplitter;
            QPointer<QWidget> m_tagsSection;
            QWidget* m_pinnedSection = nullptr;
            QLabel* m_pinnedHeader = nullptr;
            QToolButton* m_pinCurrentBtn = nullptr;
            QWidget* m_pinnedListHost = nullptr;
            QVBoxLayout* m_pinnedListLayout = nullptr;
            QList<SidebarButton*> m_pinnedButtons;
            QWidget* m_foldersHeaderRow = nullptr;
            QToolButton* m_newFolderBtn = nullptr;
            bool m_sidebarHovered = false;
            QWidget* m_railRow = nullptr;
            QBoxLayout* m_footerRowLayout = nullptr;
            QToolButton* m_railCollapse = nullptr;
            bool m_collapsed = false;
            int m_expandedWidth = SidebarWidth;
            // Responsive rail (spec 2.1): below AutoCollapseWidth the sidebar collapses to icons on
            // its own and expands again when the window grows, unless the user chose otherwise.
            static constexpr int AutoCollapseWidth = 1100;
            QPointer<QWidget> m_responsiveWindow;
            bool m_autoCollapsed = false;
            bool m_userOverrodeAuto = false;
            bool m_applyingAutoCollapse = false;
            std::array<SidebarButton*, NewItem::TypeCount> m_categoryButtons{};
            NewItem::TypeCounts m_categoryCounts{};
            QTimer m_categoriesTimer;
            bool m_categoriesInitialized = false;
            bool m_hasAnyCategory = false;
            QStackedWidget* m_contentStack = nullptr;
            QWidget* m_listPane = nullptr;
            Home::Widget* m_homePage = nullptr;
            Watchtower::Widget* m_safetyPage = nullptr;
            QWidget* m_browserPageHost = nullptr;
            QWidget* m_browserPlaceholder = nullptr;
            QPointer<QWidget> m_browserHubWidget;
            QPointer<Watchtower::Analysis> m_safetyAnalysis;
            QWidget* m_returnBar = nullptr;
            QLabel* m_returnContext = nullptr;
            QPointer<QWidget> m_editReturnBar;
            QPointer<Entry> m_returnEntry;
            bool m_suppressLeaveHome = false;
            QString m_sidebarQuery;
            QPersistentModelIndex m_hiddenRecycleIndex;
            QPersistentModelIndex m_groupBeforePress;
            bool m_wasSuppressedBeforePress = false;
        };

        inline Sidebar* sidebarFor(const DatabaseWidget* database)
        {
            if (!database) {
                return nullptr;
            }
            auto* groups = database->findChild<GroupView*>(QStringLiteral("groupView"));
            for (auto* parent = groups ? groups->parentWidget() : nullptr; parent; parent = parent->parentWidget()) {
                if (auto* sidebar = dynamic_cast<Sidebar*>(parent)) {
                    return sidebar;
                }
            }
            return nullptr;
        }

        inline QString activeThemeMode()
        {
            const auto mode = config()->get(Config::GUI_ApplicationTheme).toString();
            if (mode == QLatin1String("light") || mode == QLatin1String("dark") || mode == QLatin1String("auto")) {
                return mode;
            }
            return QStringLiteral("auto");
        }

        inline QString themeModeLabel(const QString& mode)
        {
            if (mode == QLatin1String("light")) {
                return Text::tr("Light");
            }
            if (mode == QLatin1String("dark")) {
                return Text::tr("Dark");
            }
            return Text::tr("Match Windows");
        }

        inline QString themeModeIconName(const QString& mode)
        {
            if (mode == QLatin1String("light")) {
                return QStringLiteral("sun");
            }
            if (mode == QLatin1String("dark")) {
                return QStringLiteral("moon");
            }
            return QStringLiteral("monitor");
        }

        inline QMenu* createThemeSubmenu(QMenu* parent)
        {
            auto* submenu = new QMenu(Text::tr("Theme"), parent);
            submenu->setObjectName(QStringLiteral("qaflMoreThemeMenu"));
            submenu->setIcon(icons()->icon(themeModeIconName(activeThemeMode())));

            auto* group = new QActionGroup(submenu);
            group->setExclusive(true);
            QList<QAction*> actions;
            auto syncHolder = std::make_shared<std::function<void()>>();
            const std::array<std::pair<const char*, QString>, 3> specs{{
                {"qaflMoreThemeLight", QStringLiteral("light")},
                {"qaflMoreThemeDark", QStringLiteral("dark")},
                {"qaflMoreThemeAuto", QStringLiteral("auto")},
            }};
            for (const auto& [name, mode] : specs) {
                auto* item = submenu->addAction(icons()->icon(themeModeIconName(mode)), themeModeLabel(mode));
                item->setObjectName(QLatin1String(name));
                item->setCheckable(true);
                item->setProperty("qaflThemeMode", mode);
                group->addAction(item);
                actions.append(item);
            }

            *syncHolder = [submenu, actions] {
                submenu->setTitle(Text::tr("Theme"));
                submenu->setIcon(icons()->icon(themeModeIconName(activeThemeMode())));
                const auto mode = activeThemeMode();
                for (auto* item : actions) {
                    const QString itemMode = item->property("qaflThemeMode").toString();
                    item->setText(themeModeLabel(itemMode));
                    item->setIcon(icons()->icon(themeModeIconName(itemMode)));
                    const QSignalBlocker blocker(item);
                    item->setChecked(itemMode == mode);
                }
            };
            for (auto* item : actions) {
                const QString mode = item->property("qaflThemeMode").toString();
                QObject::connect(item, &QAction::triggered, submenu, [mode, submenu, syncHolder] {
                    applyThemeMode(mode);
                    // QAction toggles its checked state around the triggered emission;
                    // re-sync once activation has settled so the check mark sticks.
                    QTimer::singleShot(0, submenu, [syncHolder] {
                        if (*syncHolder) {
                            (*syncHolder)();
                        }
                    });
                });
            }
            (*syncHolder)();
            QObject::connect(submenu, &QMenu::aboutToShow, submenu, [syncHolder] { (*syncHolder)(); });
            QObject::connect(config(), &Config::changed, submenu, [syncHolder](Config::ConfigKey key) {
                if (key == Config::GUI_ApplicationTheme && *syncHolder) {
                    (*syncHolder)();
                }
            });
            installThemeRefresh(submenu, [syncHolder] {
                if (*syncHolder) {
                    (*syncHolder)();
                }
            });
            return submenu;
        }

        inline QList<QWidget*> toolbarFocusOrder(const MainWindow* window)
        {
            QList<QWidget*> order;
            for (const auto* name : {"qaflVaultSwitcher",
                                     "searchEdit",
                                     "qaflSyncChip",
                                     "qaflLock",
                                     "qaflLockCountdown",
                                     "qaflMore"}) {
                if (auto* widget = window->findChild<QWidget*>(QLatin1String(name))) {
                    order.append(widget);
                }
            }
            return order;
        }

        inline QAction* command(MainWindow* window, const char* name)
        {
            return window->findChild<QAction*>(QLatin1String(name));
        }

        inline void showDatabasesPage(MainWindow* window)
        {
            for (const auto* name : {"actionSettings", "actionPasswordGenerator"}) {
                if (auto* action = command(window, name); action && action->isChecked()) {
                    action->setChecked(false);
                }
            }
        }

        inline void addVaultCommand(QMenu* menu, QAction* command, const QString& label)
        {
            if (!command) {
                return;
            }
            auto* item = menu->addAction(command->icon(), label);
            const auto update = [command, item, label] {
                const auto shortcut = command->shortcut().toString(QKeySequence::NativeText);
                item->setText(shortcut.isEmpty() ? label : label + QLatin1Char('\t') + shortcut);
                item->setEnabled(command->isEnabled());
            };
            QObject::connect(command, &QAction::changed, item, update);
            QObject::connect(item, &QAction::triggered, command, &QAction::trigger);
            update();
        }

        inline int countdownMinutes(int remainingMs)
        {
            return remainingMs < 60000 ? 0 : int((qint64(remainingMs) + 30000) / 60000);
        }

        QString vaultName(const DatabaseWidget* current);
        void installVaultSwitcher(MainWindow* window, DatabaseTabWidget* tabs, VaultSwitcherButton* button);
        void installSearch(DatabaseTabWidget* tabs, SearchWidget* search);
        void installMore(MainWindow* window, DatabaseTabWidget* tabs, QToolButton* button);
    } // namespace detail
} // namespace Qafl::Shell

#endif // QAFL_SHELL_P_H
