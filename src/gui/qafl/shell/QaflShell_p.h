/*
 * Copyright (C) 2026 Qafl contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */


#ifndef QAFL_SHELL_P_H
#define QAFL_SHELL_P_H

#include "gui/qafl/shell/QaflShell.h"
#include "config-keepassx.h"
#ifdef KPXC_FEATURE_BROWSER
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
        constexpr int TopBarHeight = Metrics::TopBarHeightBase;
        constexpr int SearchHeight = 34;
        constexpr int SearchWidth = 620;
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

        inline QString detectCloudFolderLabel(const QString& filePath)
        {
            if (filePath.isEmpty()) {
                return {};
            }
            const QString lower = QDir::fromNativeSeparators(filePath).toLower();
            if (lower.contains(QLatin1String("/onedrive")) || lower.contains(QLatin1String("onedrive -"))) {
                return Text::tr("OneDrive folder");
            }
            if (lower.contains(QLatin1String("/dropbox/"))) {
                return Text::tr("Dropbox folder");
            }
            if (lower.contains(QLatin1String("/google drive/")) || lower.contains(QLatin1String("/my drive/"))) {
                return Text::tr("Google Drive folder");
            }
            if (lower.contains(QLatin1String("/icloud drive/")) || lower.contains(QLatin1String("/icloud~"))) {
                return Text::tr("iCloud Drive");
            }
            if (lower.contains(QLatin1String("/syncthing/"))) {
                return Text::tr("Syncthing folder");
            }
            return {};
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

        class NewItemButton final : public QToolButton
        {
        public:
            explicit NewItemButton(QWidget* parent)
                : QToolButton(parent)
            {
                setObjectName(QStringLiteral("qaflNewItem"));
                setFocusPolicy(Qt::StrongFocus);
                setFixedHeight(Metrics::s(ButtonHeight));
                setIconSize(Metrics::size(NewItemIconSize, NewItemIconSize));
                setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
                setProperty("qaflShellButton", true);
                setProperty("qaflPrimaryButton", true);
                Type::apply(this, Type::bodyStrong);
                refreshText();
                refreshIcon();
                installThemeRefresh(this, [this] {
                    setIconSize(Metrics::size(NewItemIconSize, NewItemIconSize));
                    refreshIcon();
                    updateGeometry();
                    update();
                });
            }

            void bind(QAction* command)
            {
                m_command = command;
                if (!command) {
                    return;
                }
                connect(command, &QAction::changed, this, &NewItemButton::refreshCommand);
                refreshCommand();
            }

            QSize sizeHint() const override
            {
                const int textWidth = QFontMetrics(Type::bodyStrong()).horizontalAdvance(text());
                return {Metrics::s(NewItemHorizontalPadding) * 2 + Metrics::s(NewItemIconSize)
                            + Metrics::s(NewItemIconGap) + textWidth,
                        Metrics::s(ButtonHeight)};
            }

            QSize minimumSizeHint() const override
            {
                return sizeHint();
            }

        protected:
            void changeEvent(QEvent* event) override
            {
                QToolButton::changeEvent(event);
                switch (event->type()) {
                case QEvent::StyleChange:
                case QEvent::ThemeChange:
                case QEvent::EnabledChange:
                    setIconSize(Metrics::size(NewItemIconSize, NewItemIconSize));
                    refreshIcon();
                    updateGeometry();
                    update();
                    break;
                case QEvent::LanguageChange:
                    refreshText();
                    refreshCommand();
                    updateGeometry();
                    update();
                    break;
                default:
                    break;
                }
            }

            void paintEvent(QPaintEvent*) override
            {
                const auto colors = current();
                const auto visual = [this](const QRect& bounds) {
                    return QStyle::visualRect(layoutDirection(), rect(), bounds);
                };

                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);

                const QColor bg = !isEnabled()
                    ? QColor(colors.bgControl)
                    : (isDown() || underMouse() ? QColor(colors.accentHover) : QColor(colors.accent));
                painter.setBrush(bg);
                if (hasFocus()) {
                    painter.setPen(QPen(QColor(colors.accentOn), focusRingWidth()));
                } else if (!isEnabled()) {
                    painter.setPen(QPen(QColor(colors.borderSubtle), 1.0));
                } else {
                    painter.setPen(Qt::NoPen);
                }
                const qreal inset = isHighContrast() && hasFocus() ? focusRingWidth() / 2.0 : 0.5;
                painter.drawRoundedRect(QRectF(rect()).adjusted(inset, inset, -inset, -inset),
                                        Metrics::sf(Metrics::RadiusContainer),
                                        Metrics::sf(Metrics::RadiusContainer));

                const QRect iconRect = visual(QRect(NewItemHorizontalPadding,
                                                    (height() - NewItemIconSize) / 2,
                                                    NewItemIconSize,
                                                    NewItemIconSize));
                icon().paint(&painter, iconRect, Qt::AlignCenter, isEnabled() ? QIcon::Normal : QIcon::Disabled);

                const int textStart = NewItemHorizontalPadding + NewItemIconSize + NewItemIconGap;
                const QRect textRect =
                    visual(QRect(textStart, 0, qMax(0, width() - textStart - NewItemHorizontalPadding), height()));
                painter.setFont(Type::bodyStrong());
                painter.setPen(QColor(isEnabled() ? colors.accentOn : colors.textDisabled));
                painter.drawText(textRect,
                                 QStyle::visualAlignment(layoutDirection(), Qt::AlignLeading | Qt::AlignVCenter),
                                 text());
            }

        private:
            void refreshText()
            {
                const QString label = Text::tr("New item");
                setText(label);
                setAccessibleName(label);
            }

            void refreshIcon()
            {
                const auto colors = current();
                setIcon(icons()->icon(QStringLiteral("entry-new"),
                                      true,
                                      QColor(isEnabled() ? colors.accentOn : colors.iconDisabled)));
            }

            void refreshCommand()
            {
                const QString label = text();
                if (m_command) {
                    setEnabled(m_command->isEnabled());
                    setToolTip(tooltip(label, m_command->shortcut()));
                } else {
                    setToolTip(label);
                }
                refreshIcon();
            }

            QPointer<QAction> m_command;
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
                const int crest = Metrics::s(28);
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

                const int crestSide = Metrics::s(28);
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
                    const QString elidedSub = painter.fontMetrics().elidedText(m_subtitle, Qt::ElideRight, subAvail);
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
                setText(label);
                setAccessibleName(label);
                setToolTip(label);
                setIcon(icon);
                setCheckable(true);
                setFocusPolicy(Qt::StrongFocus);
                setFixedHeight(Metrics::sidebarRowHeight());
                setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
                Type::apply(this, Type::sidebarLabel);
            }

            void updateMetrics()
            {
                setFixedHeight(Metrics::sidebarRowHeight());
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

            void setArrowHandler(std::function<void(int)> handler)
            {
                m_onArrow = std::move(handler);
            }

            void setCount(int count)
            {
                if (m_count != count) {
                    m_count = count;
                    update();
                }
            }

            int count() const
            {
                return m_count;
            }

            QSize minimumSizeHint() const override
            {
                return {40, Metrics::sidebarRowHeight()};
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
                        const bool highContrast = Settings::themeOverride() != Settings::ThemeOverride::None;
                        const QColor lift = dark ? QColor(255, 255, 255, qRound(12.0 * h))
                                                 : QColor(0, 0, 0, qRound(8.0 * h));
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
                if (m_count >= 0) {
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
                        const QFont countFont = Type::caption();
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
        };

        class SegmentedTrack final : public QWidget
        {
        public:
            explicit SegmentedTrack(QWidget* parent)
                : QWidget(parent)
                , m_pill(this)
            {
                installThemeRefresh(this, [this] { update(); });
            }

            void setActiveButton(QAbstractButton* button, bool animate = true)
            {
                m_active = button;
                syncPill(animate);
            }

            bool isSliding() const
            {
                return m_pill.isAnimating();
            }

        protected:
            void resizeEvent(QResizeEvent* event) override
            {
                QWidget::resizeEvent(event);
                syncPill(false);
            }

            void showEvent(QShowEvent* event) override
            {
                QWidget::showEvent(event);
                syncPill(false);
            }

            void changeEvent(QEvent* event) override
            {
                QWidget::changeEvent(event);
                if (event->type() == QEvent::LayoutDirectionChange) {
                    QTimer::singleShot(0, this, [this] { syncPill(false); });
                }
            }

            void paintEvent(QPaintEvent*) override
            {
                const auto colors = current();
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                painter.setBrush(QColor(colors.bgControl));
                painter.setPen(QPen(QColor(colors.borderSubtle), 1.0));
                painter.drawRoundedRect(
                    QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), Metrics::sf(7.0), Metrics::sf(7.0));

                if (m_pill.isAnimating()) {
                    const QRectF pillRect = m_pill.currentRect();
                    if (pillRect.isValid() && !pillRect.isEmpty()) {
                        painter.setBrush(QColor(colors.bgSurface));
                        painter.setPen(QPen(QColor(isHighContrast() ? colors.accent : colors.borderStrong), 1.0));
                        painter.drawRoundedRect(
                            pillRect.adjusted(0.5, 0.5, -0.5, -0.5), Metrics::sf(5.0), Metrics::sf(5.0));
                    }
                }
            }

        private:
            void syncPill(bool animate)
            {
                if (!m_active || !m_active->isVisible()) {
                    return;
                }
                if (layout()) {
                    layout()->activate();
                }
                const QRect geo = m_active->geometry();
                if (geo.isValid() && !geo.isEmpty()) {
                    m_pill.moveTo(QRectF(geo), animate);
                }
            }

            QPointer<QAbstractButton> m_active;
            Motion::SlidingPill m_pill;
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

        class RailTabButton final : public QToolButton
        {
        public:
            RailTabButton(const char* name, const QString& label, QWidget* parent)
                : QToolButton(parent)
            {
                setObjectName(QLatin1String(name));
                setText(label);
                setAccessibleName(label);
                setToolTip(label);
                setCheckable(true);
                setAutoRaise(true);
                setFocusPolicy(Qt::StrongFocus);
                setCursor(Qt::PointingHandCursor);
                setFixedHeight(Metrics::s(24));
                setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
                Type::apply(this, Type::captionStrong);
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                const auto colors = current();
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                const QRectF frame = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
                const auto* track = dynamic_cast<const SegmentedTrack*>(parentWidget());
                const bool sliding = track && track->isSliding();
                if (isChecked() && !sliding) {
                    painter.setBrush(QColor(colors.bgSurface));
                    painter.setPen(QPen(QColor(isHighContrast() ? colors.accent : colors.borderStrong), 1.0));
                    painter.drawRoundedRect(frame, Metrics::sf(5.0), Metrics::sf(5.0));
                } else if (!isChecked() && (underMouse() || isDown())) {
                    painter.setBrush(QColor(colors.bgControlHover));
                    painter.setPen(Qt::NoPen);
                    painter.drawRoundedRect(frame, Metrics::sf(5.0), Metrics::sf(5.0));
                }
                if (hasFocus()) {
                    const qreal ring = focusRingWidth(1.5);
                    const qreal inset = ring / 2.0;
                    painter.setBrush(Qt::NoBrush);
                    painter.setPen(QPen(QColor(colors.accent), ring));
                    painter.drawRoundedRect(
                        QRectF(rect()).adjusted(inset, inset, -inset, -inset), Metrics::sf(5.5), Metrics::sf(5.5));
                }
                painter.setFont(font());
                painter.setPen(QColor(isChecked() ? colors.textPrimary : colors.textSecondary));
                painter.drawText(rect(), Qt::AlignCenter | Qt::TextSingleLine,
                                 painter.fontMetrics().elidedText(text(), Qt::ElideRight, qMax(8, width() - 8)));
            }
        };

        class CategoriesHeader final : public QToolButton
        {
        public:
            explicit CategoriesHeader(const QString& title, QWidget* parent)
                : QToolButton(parent)
            {
                setObjectName(QStringLiteral("qaflCategoriesHeader"));
                setText(title);
                setAccessibleName(title);
                setCheckable(true);
                setFocusPolicy(Qt::StrongFocus);
                setMinimumHeight(Metrics::s(28));
                setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
                Type::apply(this, Type::subtitle);
            }

            void setArrowHandler(std::function<void(int)> handler)
            {
                m_onArrow = std::move(handler);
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

            void paintEvent(QPaintEvent*) override
            {
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                const auto colors = current();
                const auto pill = rect().adjusted(Metrics::s(4), 1, Metrics::s(-4), -1);
                painter.setPen(Qt::NoPen);
                painter.setBrush(isEnabled() && underMouse() ? QColor(colors.bgControlHover) : Qt::transparent);
                if (hasFocus()) {
                    painter.setPen(QPen(QColor(colors.accent), 1.5));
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

        private:
            std::function<void(int)> m_onArrow;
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

        struct FolderBadgeSpec
        {
            QString iconName;
            QColor accent;
            QColor bg;
        };

        inline FolderBadgeSpec folderBadgeSpec(const QString& title, bool expanded, const Tokens& colors)
        {
            const bool dark = isDark();
            const QString lower = title.toLower();
            const auto makeSoft = [dark](QRgb lightFg, QRgb darkFg, const char* icon) -> FolderBadgeSpec {
                const QColor fg(dark ? darkFg : lightFg);
                QColor bg = fg;
                bg.setAlphaF(dark ? 0.22 : 0.14);
                return {QLatin1String(icon), fg, bg};
            };
            if (lower.contains(QLatin1String("personal")) || lower.contains(QLatin1String("private"))
                || lower.contains(QStringLiteral("شخصي"))) {
                return makeSoft(0x0B8769, 0x3FBF94, "user-round");
            }
            if (lower.contains(QLatin1String("home")) || lower.contains(QLatin1String("family"))
                || lower.contains(QStringLiteral("المنزل")) || lower.contains(QStringLiteral("العائلة"))) {
                return makeSoft(0x0D9488, 0x2DD4BF, "house");
            }
            if (lower.contains(QLatin1String("financ")) || lower.contains(QLatin1String("bank"))
                || lower.contains(QLatin1String("money")) || lower.contains(QLatin1String("payment"))
                || lower.contains(QLatin1String("card")) || lower.contains(QStringLiteral("المالية"))
                || lower.contains(QStringLiteral("بنك"))) {
                return makeSoft(0xB47B09, 0xEAB308, "banknote");
            }
            if (lower.contains(QLatin1String("social")) || lower.contains(QLatin1String("media"))
                || lower.contains(QLatin1String("communit")) || lower.contains(QStringLiteral("تواصل"))) {
                return makeSoft(0x0284C7, 0x38BDF8, "globe");
            }
            if (lower.contains(QLatin1String("subscrip")) || lower.contains(QLatin1String("bill"))
                || lower.contains(QLatin1String("shop")) || lower.contains(QStringLiteral("اشتراكات"))) {
                return makeSoft(0xC2620A, 0xFB923C, "bookmark");
            }
            if (lower.contains(QLatin1String("work")) || lower.contains(QLatin1String("dev"))
                || lower.contains(QLatin1String("code")) || lower.contains(QLatin1String("server"))
                || lower.contains(QLatin1String("tech")) || lower.contains(QStringLiteral("العمل"))
                || lower.contains(QStringLiteral("برمجة"))) {
                return makeSoft(0x4F46E5, 0x818CF8, "terminal");
            }
            if (lower.contains(QLatin1String("mail")) || lower.contains(QStringLiteral("بريد"))) {
                return makeSoft(0x7C3AED, 0xA78BFA, "mail-open");
            }
            if (lower.contains(QLatin1String("import")) || lower.contains(QLatin1String("1password"))
                || lower.contains(QLatin1String("archive")) || lower.contains(QLatin1String("backup"))
                || lower.contains(QStringLiteral("استيراد")) || lower.contains(QStringLiteral("أرشيف"))) {
                return makeSoft(0x475569, 0x94A3B8, "folder-archive");
            }
            if (lower.contains(QLatin1String("login")) || lower.contains(QLatin1String("key"))
                || lower.contains(QLatin1String("secret")) || lower.contains(QStringLiteral("مفاتيح"))) {
                return makeSoft(0x0E7490, 0x22D3EE, "key-round");
            }
            const auto& tile = colors.letterTiles[IconTheme::letterTileHue(title)];
            return {expanded ? QStringLiteral("folder-open") : QStringLiteral("folder"),
                    QColor(tile.foreground),
                    QColor(tile.background)};
        }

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
                size.setHeight(Metrics::sidebarRowHeight());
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
                const bool expanded = m_view && m_view->isExpanded(index);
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
                        const bool highContrast = Settings::themeOverride() != Settings::ThemeOverride::None;
                        const QColor lift = dark ? QColor(255, 255, 255, qRound(12.0 * hoverT))
                                                 : QColor(0, 0, 0, qRound(8.0 * hoverT));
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

                // Distinctive 22x22 semantic tinted folder badge aligned flush with top nav icons.
                const int badgeSide = Metrics::s(22);
                const int glyphSide = Metrics::s(13);
                const int iconLeading = rect.left() + 11;
                const QRect badgeRect =
                    visual(QRect(iconLeading, rect.top() + (rect.height() - badgeSide) / 2, badgeSide, badgeSide));
                const bool useCleanLucide =
                    Settings::iconStyle() == Settings::IconStyle::Outline && !Settings::showCustomFolderIcons();
                if (useCleanLucide) {
                    const FolderBadgeSpec badge = folderBadgeSpec(opt.text, expanded, colors);
                    painter->setPen(Qt::NoPen);
                    painter->setBrush(badge.bg);
                    painter->drawRoundedRect(
                        QRectF(badgeRect), Metrics::sf(Metrics::RadiusControl), Metrics::sf(Metrics::RadiusControl));

                    const qreal dpr = painter->device() ? painter->device()->devicePixelRatioF() : 1.0;
                    const QString cacheKey = QStringLiteral("qafl_fb_%1_%2_%3_%4")
                                                 .arg(badge.iconName)
                                                 .arg(glyphSide)
                                                 .arg(qRound(dpr * 100.0))
                                                 .arg(static_cast<quint32>(badge.accent.rgba()), 8, 16, QLatin1Char('0'));
                    QPixmap tinted;
                    if (!QPixmapCache::find(cacheKey, &tinted)) {
                        const QIcon baseIcon = IconTheme::outlineIcon(badge.iconName);
                        QPixmap pm = baseIcon.pixmap(QSize(glyphSide, glyphSide), dpr, QIcon::Normal);
                        if (!pm.isNull()) {
                            QImage img = pm.toImage().convertToFormat(QImage::Format_ARGB32_Premultiplied);
                            {
                                QPainter tp(&img);
                                tp.setCompositionMode(QPainter::CompositionMode_SourceIn);
                                tp.fillRect(img.rect(), badge.accent);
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
                    opt.icon.paint(painter, iconRect, Qt::AlignCenter, opt.state & QStyle::State_Enabled ? QIcon::Normal : QIcon::Disabled);
                }

                // Right-aligned tabular folder item count.
                int trailingReserve = 10;
                if (entryCount >= 0) {
                    const QString countText = QString::number(entryCount);
                    const QFont countFont = Type::caption();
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

            void applySplitterBounds();

            void applyRailState();

            void updateEmptyNotice();

            void mountTagsSection(bool active);

            bool isHomeVisible() const;

            bool isSafetyVisible() const;

            void showSafety();

            void clearSafety();

            void openSafetyEntry(Entry* entry, bool rotate);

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

            void applyCategoriesExpanded(bool expanded);

            void updateCategoryButton(int index);

            void activateSearch(const QString& query);

            Group* recycleBin() const;

            void syncRecycleBinRow();

            void refresh();

            enum class RailMode
            {
                Folders,
                Types,
                Tags,
            };

            DatabaseWidget* const m_database;
            DatabaseTabWidget* const m_tabs;
            const QPointer<QLineEdit> m_searchEdit;
            GroupView* const m_groups;
            TagView* const m_tags;
            SidebarButton* const m_home;
            SidebarButton* const m_all;
            SidebarButton* const m_favorites;
            SidebarButton* const m_safety;
            CategoriesHeader* const m_categoriesHeader;
            QWidget* const m_categoriesContainer;
            QLabel* const m_foldersHeader;
            QLabel* const m_emptyNotice;
            QWidget* const m_fillSpacer;
            RailDivider* const m_footerDivider;
            SidebarButton* const m_recycle;
            SidebarButton* const m_browserBtn;
            SidebarButton* const m_settingsBtn;
            QPointer<QSplitter> m_splitter;
            QPointer<QSplitter> m_mainSplitter;
            QPointer<QWidget> m_tagsSection;
            QWidget* m_pinnedSection = nullptr;
            QLabel* m_pinnedHeader = nullptr;
            QToolButton* m_pinCurrentBtn = nullptr;
            QWidget* m_pinnedListHost = nullptr;
            QVBoxLayout* m_pinnedListLayout = nullptr;
            QList<SidebarButton*> m_pinnedButtons;
            QWidget* m_browseHeaderRow = nullptr;
            QLabel* m_browseHeader = nullptr;
            QToolButton* m_newFolderBtn = nullptr;
            QWidget* m_railRow = nullptr;
            QWidget* m_railTabs = nullptr;
            RailTabButton* m_railTabFolders = nullptr;
            RailTabButton* m_railTabTypes = nullptr;
            RailTabButton* m_railTabTags = nullptr;
            QToolButton* m_railCollapse = nullptr;
            RailMode m_railMode = RailMode::Folders;
            bool m_collapsed = false;
            int m_expandedWidth = SidebarWidth;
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
            return groups ? dynamic_cast<Sidebar*>(groups->parentWidget()) : nullptr;
        }

        constexpr int ThemeSwitcherCollapseWidth = 980;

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
            return Text::tr("System");
        }

        inline QString nextThemeMode(const QString& mode)
        {
            if (mode == QLatin1String("light")) {
                return QStringLiteral("dark");
            }
            if (mode == QLatin1String("dark")) {
                return QStringLiteral("auto");
            }
            return QStringLiteral("light");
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

        class ThemeSegmentButton final : public QToolButton
        {
        public:
            ThemeSegmentButton(const char* name, const QString& mode, QWidget* parent)
                : QToolButton(parent)
                , m_mode(mode)
            {
                setObjectName(QLatin1String(name));
                setCheckable(true);
                setAutoRaise(true);
                setFocusPolicy(Qt::StrongFocus);
                setCursor(Qt::PointingHandCursor);
                setFixedHeight(Metrics::s(ButtonHeight) - Metrics::s(6));
                setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
                Type::apply(this, Type::captionStrong);
                refreshText();
                installThemeRefresh(this, [this] { update(); });
            }

            const QString& mode() const
            {
                return m_mode;
            }

            void refreshText()
            {
                const auto label = themeModeLabel(m_mode);
                setText(label);
                setAccessibleName(label);
                if (m_mode == QLatin1String("light")) {
                    setToolTip(Text::tr("Light theme"));
                } else if (m_mode == QLatin1String("dark")) {
                    setToolTip(Text::tr("Dark theme"));
                } else {
                    setToolTip(Text::tr("Follow system theme"));
                }
                updateGeometry();
            }

            QSize sizeHint() const override
            {
                return {Metrics::s(ButtonHeight) - Metrics::s(4), Metrics::s(ButtonHeight) - Metrics::s(6)};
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
                const QRectF bounds = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
                const bool sliding = parentWidget() && parentWidget()->property("qaflPillSliding").toBool();
                if (isChecked() && !sliding) {
                    painter.setBrush(QColor(colors.bgSurface));
                    painter.setPen(QPen(QColor(isHighContrast() ? colors.accent : colors.borderStrong), 1.0));
                    painter.drawRoundedRect(bounds, Metrics::sf(5.0), Metrics::sf(5.0));
                } else if (!isChecked() && (underMouse() || isDown())) {
                    painter.setBrush(QColor(colors.bgControlHover));
                    painter.setPen(Qt::NoPen);
                    painter.drawRoundedRect(bounds, Metrics::sf(5.0), Metrics::sf(5.0));
                }
                if (hasFocus()) {
                    const qreal ring = focusRingWidth(2.0);
                    const qreal inset = ring / 2.0;
                    painter.setBrush(Qt::NoBrush);
                    painter.setPen(QPen(QColor(colors.accent), ring));
                    painter.drawRoundedRect(
                        QRectF(rect()).adjusted(inset, inset, -inset, -inset), Metrics::sf(5.0), Metrics::sf(5.0));
                }
                const QColor fg(isChecked() ? colors.textPrimary : colors.textSecondary);
                constexpr int IconSize = 15;
                const QRect iconRect((width() - IconSize) / 2, (height() - IconSize) / 2, IconSize, IconSize);
                const qreal dpr = devicePixelRatioF();
                const int dprKey = qRound(dpr * 100.0);
                const quint64 generation = themeGeneration();
                if (m_cachedIcon.isNull() || m_cachedIconGen != generation || m_cachedIconFg != fg.rgba()
                    || m_cachedIconDpr != dprKey) {
                    QPixmap pm = icons()->icon(themeModeIconName(m_mode)).pixmap(QSize(IconSize, IconSize), dpr);
                    if (!pm.isNull()) {
                        QImage tinted = pm.toImage().convertToFormat(QImage::Format_ARGB32_Premultiplied);
                        {
                            QPainter tp(&tinted);
                            tp.setCompositionMode(QPainter::CompositionMode_SourceIn);
                            tp.fillRect(tinted.rect(), fg);
                        }
                        m_cachedIcon = QPixmap::fromImage(tinted);
                        m_cachedIcon.setDevicePixelRatio(pm.devicePixelRatio());
                        m_cachedIconGen = generation;
                        m_cachedIconFg = fg.rgba();
                        m_cachedIconDpr = dprKey;
                    }
                }
                if (!m_cachedIcon.isNull()) {
                    painter.drawPixmap(iconRect, m_cachedIcon);
                }
            }

        private:
            QString m_mode;
            QPixmap m_cachedIcon;
            quint64 m_cachedIconGen = 0;
            QRgb m_cachedIconFg = 0;
            int m_cachedIconDpr = 0;
        };

        class ThemeSwitcher final : public QWidget
        {
        public:
            explicit ThemeSwitcher(QToolBar* toolbar)
                : QWidget(toolbar)
                , m_toolbar(toolbar)
                , m_group(new QButtonGroup(this))
            {
                setObjectName(QStringLiteral("qaflThemeSwitcher"));
                setAccessibleName(Text::tr("Appearance"));
                setFixedHeight(Metrics::s(ButtonHeight));
                setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
                m_group->setExclusive(true);

                auto* layout = new QHBoxLayout(this);
                layout->setContentsMargins(Metrics::margins(3, 3));
                layout->setSpacing(Metrics::s(2));

                const std::array<std::pair<const char*, QString>, 3> specs{{
                    {"qaflThemeLight", QStringLiteral("light")},
                    {"qaflThemeDark", QStringLiteral("dark")},
                    {"qaflThemeAuto", QStringLiteral("auto")},
                }};
                for (std::size_t i = 0; i < specs.size(); ++i) {
                    auto* button = new ThemeSegmentButton(specs[i].first, specs[i].second, this);
                    m_segments[i] = button;
                    m_group->addButton(button, static_cast<int>(i));
                    layout->addWidget(button);
                    connect(button, &QToolButton::clicked, this, [mode = specs[i].second] {
                        applyThemeMode(mode);
                    });
                }

                m_cycle = new QToolButton(this);
                m_cycle->setObjectName(QStringLiteral("qaflThemeCycle"));
                m_cycle->setAutoRaise(true);
                m_cycle->setFocusPolicy(Qt::StrongFocus);
                m_cycle->setCursor(Qt::PointingHandCursor);
                m_cycle->setFixedHeight(Metrics::s(ButtonHeight) - Metrics::s(6));
                m_cycle->setIconSize(Metrics::size(14, 14));
                m_cycle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
                Type::apply(m_cycle, Type::captionStrong);
                connect(m_cycle, &QToolButton::clicked, this, [] {
                    applyThemeMode(nextThemeMode(activeThemeMode()));
                });
                layout->addWidget(m_cycle);

                if (m_toolbar) {
                    m_toolbar->installEventFilter(this);
                }
                connect(config(), &Config::changed, this, [this](Config::ConfigKey key) {
                    if (key == Config::GUI_ApplicationTheme) {
                        sync();
                    }
                });
                installThemeRefresh(this, [this] {
                    sync();
                    update();
                });
                sync();
                updateCollapse();
            }

            void sync()
            {
                const auto mode = activeThemeMode();
                ThemeSegmentButton* active = nullptr;
                for (auto* button : m_segments) {
                    const bool checked = button->mode() == mode;
                    button->setChecked(checked);
                    button->update();
                    if (checked) {
                        active = button;
                    }
                }
                if (active && !m_compact) {
                    if (layout()) {
                        layout()->activate();
                    }
                    const QRect geo = active->geometry();
                    if (geo.isValid() && !geo.isEmpty()) {
                        m_pill.moveTo(QRectF(geo), m_initialized);
                    }
                }
                const auto label = themeModeLabel(mode);
                m_cycle->setText(label);
                m_cycle->setIcon(icons()->icon(themeModeIconName(mode)));
                m_cycle->setAccessibleName(Text::tr("Appearance: %1").arg(label));
                m_cycle->setToolTip(Text::tr("Switch appearance"));
                updateGeometry();
            }

        protected:
            void resizeEvent(QResizeEvent* event) override
            {
                QWidget::resizeEvent(event);
                snapActivePill();
            }

            void showEvent(QShowEvent* event) override
            {
                QWidget::showEvent(event);
                snapActivePill();
            }

            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (watched == m_toolbar && (event->type() == QEvent::Resize || event->type() == QEvent::Show)) {
                    updateCollapse();
                }
                return QWidget::eventFilter(watched, event);
            }

            void changeEvent(QEvent* event) override
            {
                QWidget::changeEvent(event);
                if (event->type() == QEvent::LanguageChange) {
                    setAccessibleName(Text::tr("Appearance"));
                    for (auto* button : m_segments) {
                        button->refreshText();
                    }
                    sync();
                } else if (event->type() == QEvent::LayoutDirectionChange) {
                    QTimer::singleShot(0, this, [this] { snapActivePill(); });
                }
            }

            void paintEvent(QPaintEvent*) override
            {
                if (!isActive()) {
                    return;
                }
                const auto colors = current();
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                painter.setBrush(QColor(colors.bgControl));
                painter.setPen(QPen(QColor(colors.borderSubtle), 1.0));
                painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5),
                                        Metrics::sf(Metrics::RadiusContainer),
                                        Metrics::sf(Metrics::RadiusContainer));

                const bool sliding = !m_compact && m_pill.isAnimating();
                if (property("qaflPillSliding").toBool() != sliding) {
                    setProperty("qaflPillSliding", sliding);
                }
                if (sliding) {
                    const QRectF pillRect = m_pill.currentRect();
                    if (pillRect.isValid() && !pillRect.isEmpty()) {
                        painter.setBrush(QColor(colors.bgSurface));
                        painter.setPen(QPen(QColor(isHighContrast() ? colors.accent : colors.borderStrong), 1.0));
                        painter.drawRoundedRect(
                            pillRect.adjusted(0.5, 0.5, -0.5, -0.5), Metrics::sf(5.0), Metrics::sf(5.0));
                    }
                }
            }

        private:
            void snapActivePill()
            {
                if (m_compact) {
                    m_pill.reset();
                    return;
                }
                if (layout()) {
                    layout()->activate();
                }
                for (auto* button : m_segments) {
                    if (button && button->isChecked() && button->isVisible()) {
                        m_pill.snapTo(QRectF(button->geometry()));
                        return;
                    }
                }
            }

            void updateCollapse()
            {
                const bool compact = m_toolbar && m_toolbar->width() > 0 && m_toolbar->width() < ThemeSwitcherCollapseWidth;
                if (m_compact == compact && m_initialized) {
                    return;
                }
                m_compact = compact;
                m_initialized = true;
                for (auto* button : m_segments) {
                    button->setVisible(!compact);
                }
                m_cycle->setVisible(compact);
                updateGeometry();
                snapActivePill();
                update();
            }

            Motion::SlidingPill m_pill{this};

            QPointer<QToolBar> m_toolbar;
            QButtonGroup* m_group;
            std::array<ThemeSegmentButton*, 3> m_segments{};
            QToolButton* m_cycle = nullptr;
            bool m_compact = false;
            bool m_initialized = false;
        };

        inline QWidgetAction* createThemeMenuRow(QMenu* menu)
        {
            auto* action = new QWidgetAction(menu);
            action->setObjectName(QStringLiteral("qaflMoreThemeRow"));

            auto* row = new QWidget(menu);
            row->setObjectName(QStringLiteral("qaflMoreThemeWidget"));
            auto* outer = new QVBoxLayout(row);
            outer->setContentsMargins(Metrics::margins(10, 6));
            outer->setSpacing(Metrics::s(Metrics::Space1));

            auto* caption = new QLabel(Text::tr("Appearance"), row);
            caption->setObjectName(QStringLiteral("qaflMoreThemeLabel"));
            caption->setProperty("qaflSecondary", true);
            caption->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
            Type::apply(caption, Type::captionStrong);
            outer->addWidget(caption);

            auto* track = new SegmentedTrack(row);
            track->setObjectName(QStringLiteral("qaflMoreThemeTrack"));
            auto* trackLayout = new QHBoxLayout(track);
            trackLayout->setContentsMargins(Metrics::margins(2, 2));
            trackLayout->setSpacing(Metrics::s(2));

            auto* group = new QButtonGroup(row);
            group->setExclusive(true);
            QList<RailTabButton*> buttons;
            const std::array<std::pair<const char*, QString>, 3> specs{{
                {"qaflMoreThemeLight", QStringLiteral("light")},
                {"qaflMoreThemeDark", QStringLiteral("dark")},
                {"qaflMoreThemeAuto", QStringLiteral("auto")},
            }};
            for (const auto& [name, mode] : specs) {
                auto* button = new RailTabButton(name, themeModeLabel(mode), track);
                button->setProperty("qaflThemeMode", mode);
                group->addButton(button);
                buttons.append(button);
                trackLayout->addWidget(button, 1);
                QObject::connect(button, &QToolButton::clicked, row, [mode, track, button] {
                    track->setActiveButton(button, true);
                    applyThemeMode(mode);
                });
            }
            outer->addWidget(track);

            const auto syncRow = [caption, track, buttons] {
                caption->setText(Text::tr("Appearance"));
                const auto mode = activeThemeMode();
                for (auto* button : buttons) {
                    const QString m = button->property("qaflThemeMode").toString();
                    button->setText(themeModeLabel(m));
                    button->setAccessibleName(themeModeLabel(m));
                    const bool checked = (m == mode);
                    button->setChecked(checked);
                    if (checked) {
                        track->setActiveButton(button, false);
                    }
                    button->update();
                }
            };
            syncRow();
            QObject::connect(menu, &QMenu::aboutToShow, row, syncRow);
            QObject::connect(config(), &Config::changed, row, [syncRow](Config::ConfigKey key) {
                if (key == Config::GUI_ApplicationTheme) {
                    syncRow();
                }
            });
            installThemeRefresh(row, syncRow);

            action->setDefaultWidget(row);
            return action;
        }

        inline QList<QWidget*> toolbarFocusOrder(const MainWindow* window)
        {
            QList<QWidget*> order;
            for (const auto* name : {"qaflVaultSwitcher",
                                     "searchEdit",
                                     "qaflNewItem",
                                     "qaflThemeLight",
                                     "qaflThemeDark",
                                     "qaflThemeAuto",
                                     "qaflThemeCycle",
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
