/*
 * Copyright (C) 2026 Qafl contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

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
    namespace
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

        QString panelIconName(const QWidget* widget)
        {
            return (widget && widget->isRightToLeft()) ? QStringLiteral("panel-right") : QStringLiteral("panel-left");
        }

        QString backArrowIconName(const QWidget* widget)
        {
            return (widget && widget->isRightToLeft()) ? QStringLiteral("arrow-right") : QStringLiteral("arrow-left");
        }

        QString detectCloudFolderLabel(const QString& filePath)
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

        int countEntriesRecursive(const Group* group, const Group* exclude = nullptr)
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

        int countFavoritesRecursive(const Group* group, const Group* exclude = nullptr)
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

        QString tooltip(const QString& label, const QKeySequence& shortcut)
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
                setFixedHeight(ButtonHeight);
                setIconSize({NewItemIconSize, NewItemIconSize});
                setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
                setProperty("qaflShellButton", true);
                setProperty("qaflPrimaryButton", true);
                Type::apply(this, Type::bodyStrong);
                refreshText();
                refreshIcon();
                installThemeRefresh(this, [this] {
                    setIconSize({NewItemIconSize, NewItemIconSize});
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
                return {NewItemHorizontalPadding * 2 + NewItemIconSize + NewItemIconGap + textWidth, ButtonHeight};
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
                    setIconSize({NewItemIconSize, NewItemIconSize});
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
                painter.drawRoundedRect(QRectF(rect()).adjusted(inset, inset, -inset, -inset), 8.0, 8.0);

                const QRect iconRect = visual(QRect(NewItemHorizontalPadding,
                                                    (height() - NewItemIconSize) / 2,
                                                    NewItemIconSize,
                                                    NewItemIconSize));
                icon().paint(&painter, iconRect, Qt::AlignCenter, isEnabled() ? QIcon::Normal : QIcon::Disabled);

                const int textStart = NewItemHorizontalPadding + NewItemIconSize + NewItemIconGap;
                const QRect textRect = visual(QRect(textStart, 0, qMax(0, width() - textStart - NewItemHorizontalPadding), height()));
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

        QToolButton* toolbarButton(QWidget* parent, const char* name, const QString& label)
        {
            auto* button = new QToolButton(parent);
            button->setObjectName(QLatin1String(name));
            button->setText(label);
            button->setAccessibleName(label);
            button->setToolTip(label);
            button->setFocusPolicy(Qt::StrongFocus);
            button->setFixedHeight(ButtonHeight);
            button->setIconSize({18, 18});
            button->setToolButtonStyle(Qt::ToolButtonTextOnly);
            button->setProperty("qaflShellButton", true);
            Type::apply(button, Type::bodyStrong);
            return button;
        }

        void bindButton(QToolButton* button, QAction* command, const QString& label, bool showIcon = false)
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
                painter.drawRoundedRect(frame, 9, 9);

                const int crestSide = Metrics::s(28);
                const QRect crestRect = visual(QRect(6, (height() - crestSide) / 2, crestSide, crestSide));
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
                const auto pill = rect().adjusted(4, 1, -4, -1);
                const auto visual = [this](const QRect& bounds) {
                    return QStyle::visualRect(layoutDirection(), rect(), bounds);
                };
                const bool collapsed = width() <= 72;
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                if (isChecked()) {
                    painter.setPen(hasFocus() ? QPen(QColor(colors.accent), focusRingWidth(1.5)) : QPen(Qt::NoPen));
                    painter.setBrush(QColor(colors.accentSubtle));
                    painter.drawRoundedRect(pill, 8, 8);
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
                        painter.drawRoundedRect(QRectF(pill), 8.0, 8.0);
                        painter.setBrush(tint);
                        painter.drawRoundedRect(QRectF(pill), 8.0, 8.0);
                        QColor stroke(highContrast ? colors.borderStrong : colors.accent);
                        stroke.setAlpha(qRound((highContrast ? 210.0 : (dark ? 55.0 : 48.0)) * h));
                        painter.setPen(QPen(stroke, 1.0));
                        painter.setBrush(Qt::NoBrush);
                        painter.drawRoundedRect(QRectF(pill).adjusted(0.5, 0.5, -0.5, -0.5), 8.0, 8.0);
                    }
                    if (hasFocus()) {
                        painter.setPen(QPen(QColor(colors.accent), focusRingWidth(1.5)));
                        painter.setBrush(Qt::NoBrush);
                        painter.drawRoundedRect(pill, 8, 8);
                    }
                }
                if (isChecked()) {
                    painter.setPen(Qt::NoPen);
                    painter.setBrush(QColor(colors.accent));
                    const int barH = (std::max)(12, height() - 16);
                    painter.drawRoundedRect(visual(QRect(4, (height() - barH) / 2, 3, barH)), 1.5, 1.5);
                }

                const int iconSide = Metrics::iconSizeSmall();
                const QRect iconRect = collapsed
                    ? QRect((width() - iconSide) / 2, (height() - iconSide) / 2, iconSide, iconSide)
                    : visual(QRect(13, (height() - iconSide) / 2, iconSide, iconSide));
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
                painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 7.0, 7.0);

                if (m_pill.isAnimating()) {
                    const QRectF pillRect = m_pill.currentRect();
                    if (pillRect.isValid() && !pillRect.isEmpty()) {
                        painter.setBrush(QColor(colors.bgSurface));
                        painter.setPen(QPen(QColor(isHighContrast() ? colors.accent : colors.borderStrong), 1.0));
                        painter.drawRoundedRect(pillRect.adjusted(0.5, 0.5, -0.5, -0.5), 5.0, 5.0);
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
                setFixedHeight(9);
                setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
                installThemeRefresh(this, [this] { update(); });
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                QPainter painter(this);
                painter.fillRect(QRect(8, height() / 2, qMax(0, width() - 16), 1), QColor(current().borderSubtle));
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
                painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 8.0, 8.0);
            }

        private:
            void applyPalette()
            {
                const bool active = isActive();
                setContentsMargins(active ? QMargins(1, 1, 1, 1) : QMargins());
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
                setContentsMargins(rtl ? 8 : 0, 0, rtl ? 0 : 8, 8);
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
                setFixedHeight(24);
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
                    painter.drawRoundedRect(frame, 5.0, 5.0);
                } else if (!isChecked() && (underMouse() || isDown())) {
                    painter.setBrush(QColor(colors.bgControlHover));
                    painter.setPen(Qt::NoPen);
                    painter.drawRoundedRect(frame, 5.0, 5.0);
                }
                if (hasFocus()) {
                    const qreal ring = focusRingWidth(1.5);
                    const qreal inset = ring / 2.0;
                    painter.setBrush(Qt::NoBrush);
                    painter.setPen(QPen(QColor(colors.accent), ring));
                    painter.drawRoundedRect(QRectF(rect()).adjusted(inset, inset, -inset, -inset), 5.5, 5.5);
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
                setMinimumHeight(28);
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
                size.setHeight(qMax(minimumHeight(), fontMetrics().height() + 8));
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
                const auto pill = rect().adjusted(4, 1, -4, -1);
                painter.setPen(Qt::NoPen);
                painter.setBrush(isEnabled() && underMouse() ? QColor(colors.bgControlHover) : Qt::transparent);
                if (hasFocus()) {
                    painter.setPen(QPen(QColor(colors.accent), 1.5));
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

        FolderBadgeSpec folderBadgeSpec(const QString& title, bool expanded, const Tokens& colors)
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
                const QRectF pill = QRectF(fullRow).adjusted(4.0, 1.0, -4.0, -1.0);
                if (selected || hoverT > 0.005) {
                    painter->save();
                    painter->setClipRect(rect, Qt::IntersectClip);
                    if (selected) {
                        painter->setPen(Qt::NoPen);
                        painter->setBrush(QColor(colors.accentSubtle));
                        painter->drawRoundedRect(pill, 8.0, 8.0);
                        // Depth-0 root rows have no branch column when rootIsDecorated is false, so paint the
                        // single leading accent bar here only when opt.rect contains the row's leading edge.
                        const bool rtl = opt.direction == Qt::RightToLeft;
                        const bool hasLeadingEdge = rtl ? (rect.right() >= viewportW - 8) : (rect.left() <= 7);
                        if (hasLeadingEdge) {
                            const int barX = rtl ? fullRow.right() - 4 - 3 + 1 : fullRow.left() + 4;
                            const int barH = (std::max)(10, fullRow.height() - 16);
                            painter->setBrush(QColor(colors.accent));
                            painter->drawRoundedRect(QRectF(barX, fullRow.top() + (fullRow.height() - barH) / 2.0, 3.0, barH),
                                                     1.5,
                                                     1.5);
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
                        painter->drawRoundedRect(pill, 8.0, 8.0);
                        painter->setBrush(tint);
                        painter->drawRoundedRect(pill, 8.0, 8.0);
                        QColor stroke(highContrast ? colors.borderStrong : colors.accent);
                        stroke.setAlpha(qRound((highContrast ? 210.0 : (dark ? 55.0 : 48.0)) * hoverT));
                        painter->setPen(QPen(stroke, 1.0));
                        painter->setBrush(Qt::NoBrush);
                        painter->drawRoundedRect(pill.adjusted(0.5, 0.5, -0.5, -0.5), 8.0, 8.0);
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
                    painter->drawRoundedRect(QRectF(badgeRect), 6.0, 6.0);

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
                    painter->drawRoundedRect(pill.adjusted(0.75, 0.75, -0.75, -0.75), 8.0, 8.0);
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
                    QLineEdit* searchEdit)
                : m_database(database)
                , m_tabs(tabs)
                , m_searchEdit(searchEdit)
                , m_groups(database->groupView())
                , m_tags(database->findChild<TagView*>(QStringLiteral("tagView")))
                , m_home(new SidebarButton("qaflHome", Text::tr("Home"), IconTheme::homeIcon(), this))
                , m_all(new SidebarButton("qaflAllItems", Text::tr("All items"), icons()->icon("list"), this))
                , m_favorites(new SidebarButton("qaflFavorites", Text::tr("Favorites"), IconTheme::favoriteStar(false), this))
                , m_safety(new SidebarButton("qaflSafetyCheck", Text::tr("Safety Check"), icons()->icon("security-high"), this))
                , m_categoriesHeader(new CategoriesHeader(Text::tr("Categories"), this))
                , m_categoriesContainer(new QWidget(this))
                , m_foldersHeader(new QLabel(Text::tr("Folders"), this))
                , m_emptyNotice(new QLabel(this))
                , m_fillSpacer(new QWidget(this))
                , m_footerDivider(new RailDivider(this))
                , m_recycle(new SidebarButton("qaflRecycleBin", Text::tr("Recycle bin"), icons()->icon("trash"), this))
                , m_browserBtn(new SidebarButton("qaflBrowserPasskeys", Text::tr("Browser & passkeys"), icons()->icon("passkey"), this))
                , m_settingsBtn(new SidebarButton("qaflRailSettings", Text::tr("Settings"), icons()->icon("configure"), this))
            {
                m_safety->setWarningBadge(true);
                auto* splitter = qobject_cast<QSplitter*>(m_groups->parentWidget());
                auto* mainSplitter = splitter ? qobject_cast<QSplitter*>(splitter->parentWidget()) : nullptr;
                m_splitter = splitter;
                m_mainSplitter = mainSplitter;
                if (splitter->count() >= 2) {
                    m_tagsSection = splitter->widget(1);
                }
                splitter->replaceWidget(0, this);
                splitter->setCollapsible(0, false);
                applySplitterBounds();

                // Always-visible Pinned Searches section (between Safety Check and Browse by).
                m_pinnedSection = new QWidget(this);
                m_pinnedSection->setObjectName(QStringLiteral("qaflPinnedSection"));
                auto* pinnedLayout = new QVBoxLayout(m_pinnedSection);
                pinnedLayout->setContentsMargins(0, 6, 0, 2);
                pinnedLayout->setSpacing(0);
                auto* pinnedHeaderRow = new QHBoxLayout;
                pinnedHeaderRow->setContentsMargins(12, 2, 8, 2);
                pinnedHeaderRow->setSpacing(4);
                m_pinnedHeader = new QLabel(Text::tr("Pinned searches"), m_pinnedSection);
                m_pinnedHeader->setObjectName(QStringLiteral("qaflPinnedHeader"));
                m_pinnedHeader->setProperty("qaflSecondary", true);
                m_pinnedHeader->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                Type::apply(m_pinnedHeader, Type::listSection);
                m_pinCurrentBtn = new QToolButton(m_pinnedSection);
                m_pinCurrentBtn->setObjectName(QStringLiteral("qaflPinCurrentSearch"));
                m_pinCurrentBtn->setAutoRaise(true);
                m_pinCurrentBtn->setCursor(Qt::PointingHandCursor);
                m_pinCurrentBtn->setFocusPolicy(Qt::StrongFocus);
                m_pinCurrentBtn->setText(Text::tr("+ Pin"));
                m_pinCurrentBtn->setToolTip(Text::tr("Pin current search to sidebar"));
                m_pinCurrentBtn->setAccessibleName(Text::tr("Pin current search to sidebar"));
                Type::apply(m_pinCurrentBtn, Type::captionStrong);
                m_pinCurrentBtn->hide();
                connect(m_pinCurrentBtn, &QToolButton::clicked, this, [this] {
                    const QString q = m_database ? m_database->getCurrentSearch().trimmed() : QString();
                    if (q.isEmpty() || q == QLatin1String("*")) {
                        return;
                    }
                    auto pinned = Settings::pinnedSearches();
                    if (!pinned.contains(q)) {
                        pinned.append(q);
                        Settings::setPinnedSearches(pinned);
                    }
                });
                pinnedHeaderRow->addWidget(m_pinnedHeader, 1);
                pinnedHeaderRow->addWidget(m_pinCurrentBtn, 0);
                pinnedLayout->addLayout(pinnedHeaderRow);
                m_pinnedListHost = new QWidget(m_pinnedSection);
                m_pinnedListLayout = new QVBoxLayout(m_pinnedListHost);
                m_pinnedListLayout->setContentsMargins(0, 0, 0, 0);
                m_pinnedListLayout->setSpacing(0);
                pinnedLayout->addWidget(m_pinnedListHost);
                m_pinnedSection->hide();

                // Browse by header row with trailing [+] New Folder and sidebar collapse button.
                m_browseHeaderRow = new QWidget(this);
                m_browseHeaderRow->setObjectName(QStringLiteral("qaflBrowseHeaderRow"));
                auto* browseHeaderLayout = new QHBoxLayout(m_browseHeaderRow);
                browseHeaderLayout->setContentsMargins(12, 8, 8, 2);
                browseHeaderLayout->setSpacing(4);
                m_browseHeader = new QLabel(Text::tr("Browse by"), m_browseHeaderRow);
                m_browseHeader->setObjectName(QStringLiteral("qaflBrowseHeader"));
                m_browseHeader->setProperty("qaflSecondary", true);
                m_browseHeader->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                Type::apply(m_browseHeader, Type::listSection);
                m_newFolderBtn = new QToolButton(m_browseHeaderRow);
                m_newFolderBtn->setObjectName(QStringLiteral("qaflNewFolderBtn"));
                m_newFolderBtn->setAutoRaise(true);
                m_newFolderBtn->setCursor(Qt::PointingHandCursor);
                m_newFolderBtn->setFocusPolicy(Qt::StrongFocus);
                m_newFolderBtn->setFixedSize(24, 24);
                m_newFolderBtn->setIconSize({14, 14});
                m_newFolderBtn->setIcon(icons()->icon(QStringLiteral("group-new")));
                m_newFolderBtn->setToolTip(Text::tr("New folder"));
                m_newFolderBtn->setAccessibleName(Text::tr("New folder"));
                connect(m_newFolderBtn, &QToolButton::clicked, this, [this] {
                    if (auto* top = window()) {
                        if (auto* act = top->findChild<QAction*>(QStringLiteral("actionGroupNew"))) {
                            act->trigger();
                        }
                    }
                });

                m_railCollapse = new QToolButton(m_browseHeaderRow);
                m_railCollapse->setObjectName(QStringLiteral("qaflRailCollapse"));
                m_railCollapse->setCheckable(true);
                m_railCollapse->setAutoRaise(true);
                m_railCollapse->setFocusPolicy(Qt::StrongFocus);
                m_railCollapse->setCursor(Qt::PointingHandCursor);
                m_railCollapse->setFixedSize(24, 24);
                m_railCollapse->setIconSize({14, 14});
                m_railCollapse->setIcon(icons()->icon(panelIconName(this)));
                m_railCollapse->setToolTip(tooltip(Text::tr("Collapse sidebar"), QKeySequence(QStringLiteral("Ctrl+\\"))));
                m_railCollapse->setAccessibleName(Text::tr("Collapse sidebar"));

                browseHeaderLayout->addWidget(m_browseHeader, 1);
                browseHeaderLayout->addWidget(m_newFolderBtn, 0);
                browseHeaderLayout->addWidget(m_railCollapse, 0);

                // Full-width unclipped [Folders | Types | Tags] segmented control row.
                m_railRow = new QWidget(this);
                m_railRow->setObjectName(QStringLiteral("qaflRailControls"));
                auto* railRowLayout = new QHBoxLayout(m_railRow);
                railRowLayout->setContentsMargins(8, 2, 8, 4);
                railRowLayout->setSpacing(0);

                m_railTabs = new SegmentedTrack(m_railRow);
                m_railTabs->setObjectName(QStringLiteral("qaflRailTabs"));
                auto* tabsLayout = new QHBoxLayout(m_railTabs);
                tabsLayout->setContentsMargins(2, 2, 2, 2);
                tabsLayout->setSpacing(2);
                m_railTabFolders = new RailTabButton("qaflRailTabFolders", Text::tr("Folders"), m_railTabs);
                m_railTabTypes = new RailTabButton("qaflRailTabTypes", Text::tr("Types"), m_railTabs);
                m_railTabTags = new RailTabButton("qaflRailTabTags", Text::tr("Tags"), m_railTabs);
                tabsLayout->addWidget(m_railTabFolders, 1);
                tabsLayout->addWidget(m_railTabTypes, 1);
                tabsLayout->addWidget(m_railTabTags, 1);
                railRowLayout->addWidget(m_railTabs, 1);

                new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_Backslash), this, [this] {
                    if (m_railCollapse && m_railCollapse->isVisible()) {
                        m_railCollapse->click();
                    }
                });

                auto* railTabGroup = new QButtonGroup(this);
                auto* railTrack = static_cast<SegmentedTrack*>(m_railTabs);
                const auto bindTab = [this, railTabGroup, railTrack](RailTabButton* btn, RailMode mode) {
                    railTabGroup->addButton(btn);
                    connect(btn, &QToolButton::toggled, this, [this, railTrack, btn, mode](bool checked) {
                        if (!checked) {
                            return;
                        }
                        m_railMode = mode;
                        railTrack->setActiveButton(btn, true);
                        if (mode == RailMode::Types) {
                            m_categoriesHeader->setChecked(true);
                        }
                        applyRailState();
                    });
                };
                m_railTabFolders->setChecked(true);
                railTrack->setActiveButton(m_railTabFolders, false);
                bindTab(m_railTabFolders, RailMode::Folders);
                bindTab(m_railTabTypes, RailMode::Types);
                bindTab(m_railTabTags, RailMode::Tags);

                connect(m_railCollapse, &QToolButton::toggled, this, [this](bool collapsed) {
                    setRailCollapsed(collapsed);
                });

                m_emptyNotice->setObjectName(QStringLiteral("qaflRailEmptyNotice"));
                m_emptyNotice->setProperty("qaflSecondary", true);
                m_emptyNotice->setContentsMargins(14, 8, 14, 8);
                m_emptyNotice->setWordWrap(true);
                Type::apply(m_emptyNotice, Type::caption);
                m_emptyNotice->hide();

                m_fillSpacer->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
                m_fillSpacer->hide();

                if (mainSplitter && mainSplitter->count() >= 2) {
                    m_listPane = mainSplitter->widget(1);
                    // Wrap the content stack inside SheetFrame + SheetHost for the Windows 11 framed sheet.
                    auto* sheetHost = new SheetHost;
                    auto* sheetHostLayout = new QVBoxLayout(sheetHost);
                    sheetHostLayout->setContentsMargins(0, 0, 0, 0);
                    sheetHostLayout->setSpacing(0);
                    auto* sheetFrame = new SheetFrame(sheetHost);
                    auto* sheetFrameLayout = new QVBoxLayout(sheetFrame);
                    sheetFrameLayout->setContentsMargins(0, 0, 0, 0);
                    sheetFrameLayout->setSpacing(0);
                    m_contentStack = new QStackedWidget(sheetFrame);
                    m_contentStack->setObjectName(QStringLiteral("qaflContentStack"));
                    sheetFrameLayout->addWidget(m_contentStack, 1);
                    sheetHostLayout->addWidget(sheetFrame, 1);
                    mainSplitter->replaceWidget(1, sheetHost);
                    m_homePage = new Home::Widget(database, m_contentStack);
                    m_safetyPage = new Watchtower::Widget(m_contentStack);
                    if (auto* layout = qobject_cast<QVBoxLayout*>(m_listPane->layout())) {
                        m_returnBar = createSafetyReturnBar(m_listPane, &m_returnContext);
                        layout->insertWidget(0, m_returnBar);
                    }
                    connect(m_safetyPage, &Watchtower::Widget::attentionChanged,
                            this, &Sidebar::setSafetyAttention);
                    m_contentStack->addWidget(m_listPane);
                    m_contentStack->addWidget(m_homePage);
                    m_contentStack->addWidget(m_safetyPage);
                    m_browserPageHost = new QWidget(m_contentStack);
                    m_browserPageHost->setObjectName(QStringLiteral("qaflBrowserHubHost"));
                    auto* browserHostLayout = new QVBoxLayout(m_browserPageHost);
                    browserHostLayout->setContentsMargins(0, 0, 0, 0);
                    browserHostLayout->setSpacing(0);
                    m_browserPlaceholder = createBrowserPlaceholder(m_browserPageHost, settingsAction);
                    browserHostLayout->addWidget(m_browserPlaceholder, 1);
                    m_contentStack->addWidget(m_browserPageHost);
#ifdef KPXC_FEATURE_BROWSER
                    auto* browserHub = new BrowserHub::Widget(database, m_browserPageHost);
                    setBrowserHubWidget(browserHub);
                    connect(browserHub, &BrowserHub::Widget::entryOpenRequested, this, [this](Entry* entry) {
                        if (!entry || !entry->group() || !m_database || m_database->isLocked()) {
                            return;
                        }
                        hideHome();
                        Cards::resetTypeFilter(m_database->entryView());
                        m_database->endSearch();
                        m_groups->setCurrentGroup(entry->group());
                        auto* view = m_database->entryView();
                        view->setCurrentEntry(entry);
                        const auto idx = view->indexFromEntry(entry);
                        if (idx.isValid()) {
                            view->scrollTo(idx);
                        }
                        if (auto* preview = m_database->findChild<EntryPreviewWidget*>(QStringLiteral("previewWidget"))) {
                            if (!config()->get(Config::GUI_HidePreviewPanel).toBool()) {
                                preview->show();
                            }
                        }
                        view->setFocus();
                    });
                    connect(browserHub, &BrowserHub::Widget::browserSettingsRequested, this, [this, settingsAction] {
                        auto* settings = window()->findChild<ApplicationSettingsWidget*>(QStringLiteral("settingsWidget"));
                        if (!settings || !settingsAction || !settingsAction->isEnabled()) {
                            return;
                        }
                        if (!settings->isVisible()) {
                            settingsAction->trigger();
                        }
                        if (settings->isVisible()) {
                            SettingsPages::openSection(settings, QStringLiteral("browser"));
                        }
                    });
#endif
                    connect(m_safetyPage, &Watchtower::Widget::entryActivated, this, &Sidebar::openSafetyEntry);
                    connect(m_safetyPage, &Watchtower::Widget::advancedReportsRequested,
                            database, &DatabaseWidget::switchToDatabaseReports);
                    connect(m_safetyPage, &Watchtower::Widget::backupSettingsRequested,
                            this, [this, settingsAction] { openBackupSettings(settingsAction); });
                    connect(m_safetyPage, &Watchtower::Widget::emergencySheetRequested, this, [this] {
                        if (!m_database->isLocked()) {
                            EmergencySheet::showDialog(window(), EmergencySheet::readFacts(m_database->database().data()));
                        }
                    });
                    m_listPane->show();
                    m_contentStack->setCurrentWidget(m_listPane);
                    mainSplitter->setStretchFactor(1, 100);
                    mainSplitter->setCollapsible(1, false);
                }

                m_categoriesHeader->setChecked(Settings::categoriesExpanded());
                m_categoriesHeader->hide();
                m_categoriesContainer->setObjectName(QStringLiteral("qaflCategoriesList"));
                auto* categoriesLayout = new QVBoxLayout(m_categoriesContainer);
                categoriesLayout->setContentsMargins(0, 0, 0, 0);
                categoriesLayout->setSpacing(0);
                m_categoriesContainer->hide();

                const auto& types = NewItem::itemTypes();
                for (int i = 0; i < NewItem::TypeCount; ++i) {
                    const auto& type = types[i];
                    const QByteArray objName = QByteArrayLiteral("qaflCategory_") + type.id;
                    auto* btn = new SidebarButton(objName.constData(),
                                                  NewItem::typeName(type),
                                                  icons()->icon(QLatin1String(type.icon)),
                                                  m_categoriesContainer);
                    btn->setProperty("qaflCategoryType", QString::fromLatin1(type.id));
                    btn->hide();
                    categoriesLayout->addWidget(btn);
                    m_categoryButtons[i] = btn;
                    btn->setArrowHandler([this, btn](int delta) { moveSidebarFocus(btn, delta); });
                    connect(btn, &QToolButton::clicked, this, [this, id = type.id] {
                        if (!m_database->isEntryViewActive()) {
                            m_database->switchToMainView();
                        }
                        hideHome();
                        Cards::resetTypeFilter(m_database->entryView());
                        activateSearch(Layout::typeQuery(id));
                    });
                }

                connect(m_categoriesHeader, &QAbstractButton::clicked, this, [this](bool expanded) {
                    Settings::setCategoriesExpanded(expanded);
                });
                connect(&Settings::changes(),
                        &Settings::Changes::categoriesExpandedChanged,
                        this,
                        &Sidebar::applyCategoriesExpanded);

                m_foldersHeader->setObjectName(QStringLiteral("qaflFoldersHeader"));
                m_foldersHeader->setProperty("qaflSecondary", true);
                m_foldersHeader->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                m_foldersHeader->setContentsMargins(12, 8, 12, 0);
                m_foldersHeader->setFixedHeight(RowHeight);
                Type::apply(m_foldersHeader, Type::subtitle);
                m_groups->setProperty("qaflShellFolders", true);
                const auto applyFolderTreeStyle = [this](bool active) {
                    m_groups->setRootIsDecorated(!active);
                    m_groups->setIndentation(active ? Metrics::s(16) : 20);
                };
                applyFolderTreeStyle(isActive());
                connect(&Settings::changes(), &Settings::Changes::themeActiveChanged, this, applyFolderTreeStyle);
                auto* folderHover = new FolderHoverAnimator(m_groups);
                m_groups->setItemDelegate(new FolderDelegate(m_groups, folderHover));
                m_groups->installEventFilter(this);
                m_groups->viewport()->installEventFilter(this);

                auto* layout = new QVBoxLayout(this);
                layout->setContentsMargins(0, 4, 0, 0);
                layout->setSpacing(0);
                layout->addWidget(m_home);
                layout->addWidget(m_all);
                layout->addWidget(m_favorites);
                layout->addWidget(m_safety);
                layout->addWidget(m_pinnedSection);
                layout->addWidget(m_browseHeaderRow);
                layout->addWidget(m_railRow);
                layout->addWidget(m_categoriesHeader);
                layout->addWidget(m_categoriesContainer);
                layout->addWidget(m_foldersHeader);
                layout->addWidget(m_groups, 1);
                layout->addWidget(m_emptyNotice);
                layout->addWidget(m_fillSpacer, 1);
                layout->addWidget(m_footerDivider);
                layout->addWidget(m_recycle);
                layout->addWidget(m_browserBtn);
                layout->addWidget(m_settingsBtn);
                if (m_tagsSection) {
                    mountTagsSection(true);
                    m_tagsSection->installEventFilter(this);
                    connect(&Settings::changes(), &Settings::Changes::themeActiveChanged, this, &Sidebar::mountTagsSection);
                }
                connect(m_browserBtn, &QToolButton::clicked, this, [this] { showBrowserHub(); });
                m_settingsBtn->setVisible(settingsAction != nullptr);
                if (settingsAction) {
                    connect(m_settingsBtn, &QToolButton::clicked, settingsAction, &QAction::trigger);
                }
                m_groups->show();

                const auto wireDynamicArrow = [this](auto* button) {
                    button->setArrowHandler([this, button](int delta) { moveSidebarFocus(button, delta); });
                };
                wireDynamicArrow(m_home);
                wireDynamicArrow(m_all);
                wireDynamicArrow(m_favorites);
                wireDynamicArrow(m_safety);
                wireDynamicArrow(m_categoriesHeader);
                wireDynamicArrow(m_recycle);
                wireDynamicArrow(m_browserBtn);
                wireDynamicArrow(m_settingsBtn);

                connect(m_home, &QToolButton::clicked, this, [this] {
                    if (!m_database->isEntryViewActive()) {
                        m_database->switchToMainView();
                    }
                    Cards::resetTypeFilter(m_database->entryView());
                    showHome();
                });
                connect(m_all, &QToolButton::clicked, this, [this] {
                    if (!m_database->isEntryViewActive()) {
                        m_database->switchToMainView();
                    }
                    hideHome();
                    Cards::resetTypeFilter(m_database->entryView());
                    activateSearch(QStringLiteral("*"));
                });
                connect(m_favorites, &QToolButton::clicked, this, [this] {
                    if (!m_database->isEntryViewActive()) {
                        m_database->switchToMainView();
                    }
                    hideHome();
                    Cards::resetTypeFilter(m_database->entryView());
                    activateSearch(Layout::favoritesQuery());
                });
                bindButton(m_safety, safetyCheck, m_safety->text());
                connect(m_recycle, &QToolButton::clicked, this, [this] {
                    if (auto* bin = recycleBin(); bin && Edit::allowLeaving(m_database)) {
                        if (!m_database->isEntryViewActive()) {
                            m_database->switchToMainView();
                        }
                        hideHome();
                        Cards::resetTypeFilter(m_database->entryView());
                        m_database->endSearch();
                        m_groups->setCurrentGroup(bin);
                    }
                });
                connect(m_groups, &QAbstractItemView::clicked, this, [this](const QModelIndex& clicked) {
                    const QPersistentModelIndex prevSelected = m_groupBeforePress;
                    const bool wasSuppressed = m_wasSuppressedBeforePress;
                    m_groupBeforePress = QPersistentModelIndex();
                    m_wasSuppressedBeforePress = false;
                    m_sidebarQuery.clear();
                    if (!m_suppressLeaveHome) {
                        hideHome();
                    }
                    Cards::resetTypeFilter(m_database->entryView());
                    if (clicked == m_groups->currentIndex() && m_database->isSearchActive()
                        && !config()->get(Config::SearchLimitGroup).toBool()) {
                        m_database->endSearch();
                    }
                    // Click-anywhere-on-folder expand/collapse (no left disclosure arrow needed).
                    if (isActive() && m_groups->model() && m_groups->model()->hasChildren(clicked)) {
                        if (!m_groups->isExpanded(clicked)) {
                            m_groups->expand(clicked);
                        } else if (prevSelected == clicked && !wasSuppressed) {
                            m_groups->collapse(clicked);
                        }
                    }
                });
                connect(m_groups, &QAbstractItemView::activated, this, [this](const QModelIndex&) {
                    m_sidebarQuery.clear();
                    if (!m_suppressLeaveHome) {
                        hideHome();
                    }
                    Cards::resetTypeFilter(m_database->entryView());
                });
                for (auto* control : tagNavigation()) {
                    control->installEventFilter(this);
                    if (auto* view = qobject_cast<TagView*>(control)) {
                        const auto enterList = [this](const QModelIndex&) {
                            m_sidebarQuery.clear();
                            if (!m_suppressLeaveHome) {
                                hideHome();
                            }
                            Cards::resetTypeFilter(m_database->entryView());
                        };
                        connect(view, &QAbstractItemView::clicked, this, enterList);
                        connect(view, &QAbstractItemView::activated, this, enterList);
                    }
                }
                if (searchEdit) {
                    connect(searchEdit, &QLineEdit::textEdited, this, [this, tabs](const QString& text) {
                        if (!text.isEmpty() && tabs && tabs->currentDatabaseWidget() == m_database && (isHomeVisible() || isSafetyVisible())) {
                            hideHome();
                        }
                    });
                }
                if (m_homePage) {
                    connect(m_homePage, &Home::Widget::entryOpenRequested, this, [this, searchEdit](Entry* entry) {
                        if (!entry || !entry->group() || entry->isRecycled() || !m_database || m_database->isLocked()) {
                            return;
                        }
                        hideHome();
                        if (searchEdit && searchEdit->hasFocus()) {
                            m_database->entryView()->setFocus();
                        }
                        if (config()->get(Config::SearchLimitGroup).toBool() && m_database->database()) {
                            m_groups->setCurrentGroup(m_database->database()->rootGroup());
                        }
                        activateSearch(QStringLiteral("*"));
                        auto* view = m_database->entryView();
                        if (!view->indexFromEntry(entry).isValid()) {
                            m_database->endSearch();
                            m_groups->setCurrentGroup(entry->group());
                        }
                        view->setCurrentEntry(entry);
                        const auto idx = view->indexFromEntry(entry);
                        if (idx.isValid()) {
                            view->scrollTo(idx);
                        }
                        if (auto* preview = m_database->findChild<EntryPreviewWidget*>(QStringLiteral("previewWidget"))) {
                            if (!config()->get(Config::GUI_HidePreviewPanel).toBool()) {
                                preview->show();
                            }
                        }
                        view->setFocus();
                    });
                    connect(m_homePage, &Home::Widget::entryFillRequested, this, [this, autoTypeAction](Entry* entry) {
                        if (!entry || !entry->group() || entry->isRecycled() || !m_database || m_database->isLocked()) {
                            return;
                        }
                        {
                            const QScopedValueRollback suppress(m_suppressLeaveHome, true);
                            if (m_database->isSearchActive()) {
                                m_database->endSearch();
                            }
                            m_groups->setCurrentGroup(entry->group());
                            auto* view = m_database->entryView();
                            view->clearSelection();
                            view->setCurrentEntry(entry);
                        }
                        if (m_database->currentSelectedEntry() != entry) {
                            return;
                        }
                        if (autoTypeAction && autoTypeAction->isEnabled()) {
                            autoTypeAction->trigger();
                        }
                    });
                    connect(m_homePage, &Home::Widget::safetyCheckRequested, this, &Sidebar::showSafety);
                    connect(m_homePage, &Home::Widget::backupSettingsRequested,
                            this, [this, settingsAction] { openBackupSettings(settingsAction); });
                    connect(m_homePage, &Home::Widget::settingsRequested, this, [settingsAction] {
                        if (settingsAction && settingsAction->isEnabled() && !settingsAction->isChecked()) {
                            settingsAction->trigger();
                        }
                    });
                }

                connect(database, &DatabaseWidget::searchModeActivated, this, [this] {
                    if (!m_suppressLeaveHome) {
                        hideHome();
                    }
                    refresh();
                });
                // listModeActivated is emitted before the current search text is cleared.
                connect(database, &DatabaseWidget::listModeActivated, this, [this] { m_sidebarQuery.clear(); });
                connect(database, &DatabaseWidget::listModeActivated, this, &Sidebar::refresh, Qt::QueuedConnection);
                connect(database, &DatabaseWidget::groupChanged, this, [this] {
                    m_sidebarQuery.clear();
                    if (!m_suppressLeaveHome) {
                        hideHome();
                    }
                    refresh();
                });
                m_categoriesTimer.setSingleShot(true);
                m_categoriesTimer.setInterval(CategoriesDebounceMs);
                connect(&m_categoriesTimer, &QTimer::timeout, this, &Sidebar::refreshCategoriesNow);

                connect(database, &DatabaseWidget::databaseModified, this, &Sidebar::refresh);
                connect(database, &DatabaseWidget::databaseModified, this, &Sidebar::scheduleCategoriesRefresh);
                connect(database, &DatabaseWidget::databaseReplaced, this, [this] {
                    clearSafety();
                    bindSafetyAnalysis();
                    m_sidebarQuery.clear();
                    refresh();
                });
                connect(database, &DatabaseWidget::databaseReplaced, this, &Sidebar::refreshCategoriesNow);
                connect(database, &DatabaseWidget::databaseUnlocked, this, [this, searchEdit] {
                    bindSafetyAnalysis();
                    if (!m_database->isLocked() && !m_database->isSearchActive()) {
                        if (Settings::openTo() == Settings::OpenTo::Home) {
                            showHome();
                        } else {
                            hideHome();
                            if (searchEdit && searchEdit->hasFocus()) {
                                m_database->entryView()->setFocus();
                            }
                            activateSearch(QStringLiteral("*"));
                        }
                    }
                    refreshCategoriesNow();
                    refresh();
                });
                connect(database, &DatabaseWidget::databaseLocked, this, [this] {
                    clearSafety();
                    m_sidebarQuery.clear();
                    if (m_homePage) {
                        m_homePage->clear();
                    }
                    hideHome();
                    refreshCategoriesNow();
                });
                connect(tabs, &DatabaseTabWidget::databaseClosed, this, [this] {
                    if (m_tabs->indexOf(m_database) < 0) {
                        clearSafety();
                    }
                });
                connect(database, &DatabaseWidget::currentModeChanged, this, &Sidebar::refresh);
                connect(database->entryView(), &EntryView::entrySelectionChanged, this, [this](Entry* entry) {
                    if (m_returnEntry != entry) {
                        dismissSafetyReturn();
                    }
                });
                bindSafetyAnalysis();
                connect(m_groups->model(), &QAbstractItemModel::rowsInserted, this, &Sidebar::syncRecycleBinRow);
                connect(m_groups->model(), &QAbstractItemModel::rowsRemoved, this, &Sidebar::syncRecycleBinRow);
                connect(m_groups->model(), &QAbstractItemModel::rowsMoved, this, &Sidebar::syncRecycleBinRow);
                connect(m_groups->model(), &QAbstractItemModel::modelReset, this, &Sidebar::syncRecycleBinRow);
                connect(m_groups->model(), &QAbstractItemModel::rowsInserted, this, &Sidebar::refresh,
                        Qt::QueuedConnection);
                connect(m_groups->model(), &QAbstractItemModel::rowsRemoved, this, &Sidebar::refresh,
                        Qt::QueuedConnection);
                connect(m_groups->model(), &QAbstractItemModel::modelReset, this, &Sidebar::refresh,
                        Qt::QueuedConnection);
                refreshCategoriesNow();
                rebuildPinnedSearches();
                refresh();
                connect(&Settings::changes(), &Settings::Changes::pinnedSearchesChanged, this, &Sidebar::rebuildPinnedSearches);
                connect(&Settings::changes(), &Settings::Changes::folderIconsChanged, this, [this] {
                    m_groups->viewport()->update();
                });
                const auto refreshMetrics = [this] {
                    applySplitterBounds();
                    for (auto* btn : {m_home, m_all, m_favorites, m_safety, m_recycle, m_browserBtn, m_settingsBtn}) {
                        if (btn) {
                            btn->updateMetrics();
                        }
                    }
                    for (auto* btn : m_categoryButtons) {
                        if (btn) {
                            btn->updateMetrics();
                        }
                    }
                    for (auto* btn : m_pinnedButtons) {
                        if (btn) {
                            btn->updateMetrics();
                        }
                    }
                    m_foldersHeader->setFixedHeight(Metrics::sidebarRowHeight());
                    if (isActive()) {
                        m_groups->setIndentation(Metrics::s(16));
                    }
                    m_groups->doItemsLayout();
                    m_groups->viewport()->update();
                    update();
                };
                connect(&Settings::changes(), &Settings::Changes::uiZoomChanged, this, refreshMetrics);
                connect(&Settings::changes(), &Settings::Changes::densityChanged, this, refreshMetrics);
                installThemeRefresh(this, [this] {
                    if (!isActive()) {
                        setPalette(QPalette());
                        return;
                    }
                    m_home->setIcon(IconTheme::homeIcon());
                    m_all->setIcon(icons()->icon(QStringLiteral("list")));
                    m_favorites->setIcon(IconTheme::favoriteStar(false));
                    m_safety->setIcon(icons()->icon(QStringLiteral("security-high")));
                    m_recycle->setIcon(icons()->icon(QStringLiteral("user-trash")));
                    m_browserBtn->setIcon(icons()->icon(QStringLiteral("passkey")));
                    m_settingsBtn->setIcon(icons()->icon(QStringLiteral("configure")));
                    if (m_newFolderBtn) {
                        m_newFolderBtn->setIcon(icons()->icon(QStringLiteral("group-new")));
                    }
                    m_railCollapse->setIcon(icons()->icon(panelIconName(this)));
                    const auto& types = NewItem::itemTypes();
                    for (int i = 0; i < NewItem::TypeCount; ++i) {
                        if (m_categoryButtons[i]) {
                            m_categoryButtons[i]->setIcon(icons()->icon(QLatin1String(types[i].icon)));
                        }
                    }
                    m_groups->viewport()->update();
                    update();
                });
            }

            bool restoreSidebarSearch()
            {
                if (m_sidebarQuery.isEmpty() || !m_database->isEntryViewActive()) {
                    return false;
                }
                if (m_database->getCurrentSearch() != m_sidebarQuery) {
                    m_database->search(m_sidebarQuery);
                }
                return true;
            }

            void refreshCategoriesNow()
            {
                m_categoriesTimer.stop();
                NewItem::TypeCounts counts{};
                if (m_database && !m_database->isLocked() && m_database->database()) {
                    counts = NewItem::countByType(m_database->database().data());
                }
                bool anyVisible = false;
                for (int i = 0; i < NewItem::TypeCount; ++i) {
                    if (counts[i] > 0) {
                        anyVisible = true;
                    }
                    if (!m_categoriesInitialized || m_categoryCounts[i] != counts[i]) {
                        m_categoryCounts[i] = counts[i];
                        updateCategoryButton(i);
                    }
                }
                m_hasAnyCategory = anyVisible;
                m_categoriesInitialized = true;
                refreshCounts();
                applyRailState();
            }

            void refreshCounts()
            {
                if (!m_database || m_database->isLocked() || !m_database->database()) {
                    m_all->setCount(-1);
                    m_favorites->setCount(-1);
                    m_recycle->setCount(-1);
                    return;
                }
                const auto db = m_database->database();
                const auto* root = db->rootGroup();
                const auto* bin = recycleBin();
                m_all->setCount(countEntriesRecursive(root, bin));
                m_favorites->setCount(countFavoritesRecursive(root, bin));
                m_recycle->setCount(bin ? countEntriesRecursive(bin) : -1);
                m_groups->viewport()->update();
            }

            void rebuildPinnedSearches()
            {
                if (!m_pinnedListLayout || !m_pinnedListHost) {
                    return;
                }
                for (auto* btn : m_pinnedButtons) {
                    m_pinnedListLayout->removeWidget(btn);
                    delete btn;
                }
                m_pinnedButtons.clear();
                const QStringList queries = Settings::pinnedSearches();
                for (int i = 0; i < queries.size(); ++i) {
                    const QString query = queries.at(i).trimmed();
                    if (query.isEmpty()) {
                        continue;
                    }
                    QString iconName = QStringLiteral("system-search");
                    if (query.contains(QLatin1String("totp"), Qt::CaseInsensitive)) {
                        iconName = QStringLiteral("totp");
                    } else if (query.contains(QLatin1String("weak"), Qt::CaseInsensitive)) {
                        iconName = QStringLiteral("shield-alert");
                    }
                    const QString label = sidebarSearchTitle(query).isEmpty() ? query : sidebarSearchTitle(query);
                    const QByteArray objName = QByteArrayLiteral("qaflPinnedSearch_") + QByteArray::number(i);
                    auto* btn = new SidebarButton(objName.constData(), label, icons()->icon(iconName), m_pinnedListHost);
                    btn->setProperty("qaflPinnedQuery", query);
                    btn->setContextMenuPolicy(Qt::CustomContextMenu);
                    connect(btn, &QToolButton::clicked, this, [this, query] {
                        if (!m_database->isEntryViewActive()) {
                            m_database->switchToMainView();
                        }
                        hideHome();
                        Cards::resetTypeFilter(m_database->entryView());
                        activateSearch(query);
                    });
                    connect(btn, &QWidget::customContextMenuRequested, this, [this, btn, query](const QPoint& pos) {
                        QMenu ctx(btn);
                        auto* unpin = ctx.addAction(Text::tr("Unpin search"));
                        connect(unpin, &QAction::triggered, this, [query] {
                            auto list = Settings::pinnedSearches();
                            list.removeAll(query);
                            Settings::setPinnedSearches(list);
                        });
                        ctx.exec(btn->mapToGlobal(pos));
                    });
                    m_pinnedListLayout->addWidget(btn);
                    m_pinnedButtons.append(btn);
                }
                applyRailState();
                refresh();
            }

            QWidget* createBrowserPlaceholder(QWidget* parent, QAction* settingsAction)
            {
                auto* page = new QWidget(parent);
                page->setObjectName(QStringLiteral("qaflBrowserHubPlaceholder"));
                auto* layout = new QVBoxLayout(page);
                layout->setContentsMargins(32, 32, 32, 32);
                layout->setSpacing(12);
                auto* title = new QLabel(Text::tr("Browser & passkeys"), page);
                title->setObjectName(QStringLiteral("qaflBrowserHubTitle"));
                Type::apply(title, Type::pageTitle);
                auto* desc = new QLabel(
                    Text::tr("Connect your browser extension to autofill logins, verification codes, and passkeys from this vault."),
                    page);
                desc->setWordWrap(true);
                desc->setProperty("qaflSecondary", true);
                Type::apply(desc, Type::body);
                layout->addWidget(title);
                layout->addWidget(desc);
                if (settingsAction) {
                    auto* btn = new QPushButton(Text::tr("Open browser settings…"), page);
                    btn->setProperty("qaflSecondaryButton", true);
                    btn->setFixedHeight(Metrics::buttonHeight());
                    connect(btn, &QPushButton::clicked, settingsAction, &QAction::trigger);
                    layout->addWidget(btn, 0, Qt::AlignLeading);
                }
                layout->addStretch(1);
                return page;
            }

            void setBrowserHubWidget(QWidget* hubWidget)
            {
                if (!m_browserPageHost || !hubWidget) {
                    return;
                }
                auto* layout = qobject_cast<QVBoxLayout*>(m_browserPageHost->layout());
                if (!layout) {
                    return;
                }
                if (m_browserPlaceholder) {
                    m_browserPlaceholder->hide();
                }
                if (m_browserHubWidget && m_browserHubWidget != hubWidget) {
                    layout->removeWidget(m_browserHubWidget);
                    m_browserHubWidget->deleteLater();
                }
                m_browserHubWidget = hubWidget;
                hubWidget->setParent(m_browserPageHost);
                layout->addWidget(hubWidget, 1);
                hubWidget->show();
            }

            bool isBrowserHubVisible() const
            {
                return m_contentStack && m_browserPageHost && m_contentStack->currentWidget() == m_browserPageHost;
            }

            void showBrowserHub()
            {
                if (!m_contentStack || !m_browserPageHost || m_database->isLocked() || !Edit::allowLeaving(m_database)) {
                    refresh();
                    return;
                }
                if (!m_database->isEntryViewActive()) {
                    m_database->switchToMainView();
                }
                dismissSafetyReturn();
                m_contentStack->setCurrentWidget(m_browserPageHost);
                refresh();
            }

            void setRailCollapsed(bool collapsed)
            {
                if (m_collapsed == collapsed) {
                    return;
                }
                if (collapsed && m_splitter) {
                    m_expandedWidth = qBound(SidebarMinWidth, m_splitter->width(), SidebarMaxWidth);
                }
                m_collapsed = collapsed;
                if (m_railCollapse) {
                    const QString tip = collapsed ? Text::tr("Expand sidebar") : Text::tr("Collapse sidebar");
                    m_railCollapse->setToolTip(tooltip(tip, QKeySequence(QStringLiteral("Ctrl+\\"))));
                    m_railCollapse->setAccessibleName(tip);
                }
                applySplitterBounds();
                if (m_splitter) {
                    if (m_collapsed) {
                        if (m_mainSplitter && m_mainSplitter->count() >= 2) {
                            auto sizes = m_mainSplitter->sizes();
                            const int total = std::accumulate(sizes.cbegin(), sizes.cend(), 0);
                            if (total > SidebarCollapsedWidth && sizes.size() >= 2) {
                                sizes[0] = SidebarCollapsedWidth;
                                sizes[1] = total - SidebarCollapsedWidth;
                                m_mainSplitter->setSizes(sizes);
                            }
                        }
                    } else {
                        if (m_mainSplitter && m_mainSplitter->count() >= 2) {
                            auto sizes = m_mainSplitter->sizes();
                            const int total = std::accumulate(sizes.cbegin(), sizes.cend(), 0);
                            const int restore = qBound(SidebarMinWidth, m_expandedWidth, SidebarMaxWidth);
                            if (total > restore && sizes.size() >= 2) {
                                sizes[0] = restore;
                                sizes[1] = total - restore;
                                m_mainSplitter->setSizes(sizes);
                            }
                        }
                    }
                }
                applyRailState();
            }

            void applySplitterBounds()
            {
                const int minW = m_collapsed ? SidebarCollapsedWidth : Metrics::sidebarMinWidth();
                const int maxW = m_collapsed ? SidebarCollapsedWidth : Metrics::sidebarMaxWidth();
                setMinimumWidth(m_collapsed ? 0 : Metrics::sidebarMinWidth());
                setMaximumWidth(maxW);
                if (m_splitter) {
                    m_splitter->setMinimumWidth(minW);
                    m_splitter->setMaximumWidth(maxW);
                }
            }

            void applyRailState()
            {
                if (!m_railRow) {
                    return;
                }
                m_railTabs->setVisible(!m_collapsed);
                m_railRow->setVisible(!m_collapsed);
                if (m_browseHeaderRow) {
                    m_browseHeader->setVisible(!m_collapsed);
                    m_newFolderBtn->setVisible(!m_collapsed && m_railMode == RailMode::Folders);
                    if (auto* bhLayout = qobject_cast<QHBoxLayout*>(m_browseHeaderRow->layout())) {
                        bhLayout->setContentsMargins(m_collapsed ? 0 : 12, 6, m_collapsed ? 0 : 8, 2);
                        bhLayout->setAlignment(m_railCollapse, m_collapsed ? Qt::AlignCenter : Qt::AlignVCenter);
                    }
                }
                if (m_pinnedSection) {
                    const bool canPin = m_pinCurrentBtn && !m_pinCurrentBtn->isHidden();
                    m_pinnedSection->setVisible(!m_collapsed && (!m_pinnedButtons.isEmpty() || canPin));
                }

                const bool showCategories = !m_collapsed && m_railMode == RailMode::Types;
                const bool showFolders = !m_collapsed && m_railMode == RailMode::Folders;
                m_categoriesHeader->setVisible(showCategories && m_hasAnyCategory);
                m_categoriesContainer->setVisible(showCategories && m_hasAnyCategory && m_categoriesHeader->isChecked());
                m_foldersHeader->setVisible(showFolders);
                m_groups->setVisible(showFolders);

                if (m_tagsSection && m_tagsSection->parentWidget() == this) {
                    const bool showTags = !m_collapsed && m_railMode == RailMode::Tags;
                    // QaflLayout uses these properties to size the tag and saved-search lists.
                    m_splitter->setProperty("qaflRailMode", showTags ? QStringLiteral("tags") : QString());
                    m_tagsSection->setProperty("qaflRailHidden", !showTags);
                    if (!showTags) {
                        // The tags sizing pass pins a fixed height; release it so the
                        // hidden section stops reserving space above the footer.
                        if (m_tagsSection->minimumHeight() != 0
                            || m_tagsSection->maximumHeight() != QWIDGETSIZE_MAX) {
                            m_tagsSection->setMinimumHeight(0);
                            m_tagsSection->setMaximumHeight(QWIDGETSIZE_MAX);
                        }
                    }
                }
                updateEmptyNotice();
                m_fillSpacer->setVisible(!showFolders);
            }

            void updateEmptyNotice()
            {
                QString notice;
                if (!m_collapsed && m_railMode == RailMode::Types && !m_hasAnyCategory) {
                    notice = Text::tr("No categorized items yet");
                } else if (!m_collapsed && m_railMode == RailMode::Tags && (!m_tagsSection || m_tagsSection->isHidden())) {
                    notice = Text::tr("No tags yet");
                }
                m_emptyNotice->setText(notice);
                m_emptyNotice->setVisible(!notice.isEmpty());
            }

            void mountTagsSection(bool active)
            {
                if (!m_splitter || !m_tagsSection) {
                    return;
                }
                if (active) {
                    auto* railLayout = static_cast<QVBoxLayout*>(layout());
                    railLayout->insertWidget(railLayout->indexOf(m_emptyNotice), m_tagsSection);
                    applyRailState();
                } else {
                    m_splitter->setProperty("qaflRailMode", QVariant());
                    m_splitter->insertWidget(1, m_tagsSection);
                    m_splitter->setStretchFactor(1, 0);
                    m_tagsSection->setProperty("qaflRailHidden", QVariant());
                    m_tagsSection->show();
                    m_emptyNotice->hide();
                }
            }

            bool isHomeVisible() const
            {
                return m_contentStack && m_contentStack->currentWidget() == m_homePage;
            }

            bool isSafetyVisible() const
            {
                return m_contentStack && m_contentStack->currentWidget() == m_safetyPage;
            }

            void showSafety()
            {
                if (!m_safetyPage || m_database->isLocked() || !m_database->database()->isInitialized()
                    || !Edit::allowLeaving(m_database) || m_database->isLocked()) {
                    refresh();
                    return;
                }
                if (!m_database->isEntryViewActive()) {
                    m_database->switchToMainView();
                }
                dismissSafetyReturn();
                m_safetyPage->load(m_database->database());
                m_contentStack->setCurrentWidget(m_safetyPage);
                m_safetyPage->restoreDetailFocus();
                refresh();
            }

            void clearSafety()
            {
                dismissSafetyReturn();
                if (m_safetyAnalysis) {
                    disconnect(m_safetyAnalysis, nullptr, this, nullptr);
                    m_safetyAnalysis->clear();
                    m_safetyAnalysis.clear();
                }
                setSafetyAttention(-1);
                if (m_safetyPage) {
                    m_safetyPage->clear();
                    if (isSafetyVisible()) {
                        hideHome();
                    }
                }
            }

            void openSafetyEntry(Entry* entry, bool rotate)
            {
                if (!entry || !entry->group() || m_database->isLocked() || !isSafetyVisible()) {
                    return;
                }
                const auto issue = m_safetyPage->issueContext();
                hideHome();
                Cards::resetTypeFilter(m_database->entryView());
                m_database->endSearch();
                m_groups->setCurrentGroup(entry->group());
                auto* view = m_database->entryView();
                view->setCurrentEntry(entry);
                const auto index = view->indexFromEntry(entry);
                if (!index.isValid()) {
                    return;
                }
                view->scrollTo(index);
                view->setFocus();
                m_returnEntry = entry;
                if (m_returnBar) {
                    m_returnContext->setText(issue);
                    m_returnBar->show();
                }
                if (rotate && m_database->currentSelectedEntry() == entry) {
                    m_database->switchToEntryEdit();
                    auto* editor = m_database->findChild<QWidget*>(QStringLiteral("qaflEditCard"));
                    if (editor && editor->isVisible() && !editor->findChild<QWidget*>(QStringLiteral("qaflGuidedRotation"))) {
                        if (auto* layout = qobject_cast<QVBoxLayout*>(editor->layout())) {
                            QLabel* context = nullptr;
                            m_editReturnBar = createSafetyReturnBar(editor, &context);
                            context->setText(issue);
                            layout->insertWidget(0, m_editReturnBar);
                            m_editReturnBar->show();
                            auto* bar = new Cockpit::GuidedRotationBar(editor, entry, m_database);
                            layout->insertWidget(1, bar);
                            bar->show();
                            auto* cancel = editor->findChild<QPushButton*>(QStringLiteral("qaflEditCancel"));
                            connect(bar, &Cockpit::GuidedRotationBar::finished, editor, [this, cancel](bool) {
                                if (cancel && Edit::isEditing(m_database)) {
                                    cancel->click();
                                }
                            });
                            if (auto* copyNew = bar->findChild<QPushButton*>(QStringLiteral("qaflRotateCopyNew"))) {
                                copyNew->setFocus(Qt::OtherFocusReason);
                            }
                        }
                    }
                }
            }

            void bindSafetyAnalysis()
            {
                if (m_database->isLocked() || !m_database->database()->isInitialized()) {
                    return;
                }
                auto* analysis = Watchtower::Analysis::forDatabase(m_database->database().data());
                if (m_safetyAnalysis != analysis) {
                    m_safetyAnalysis = analysis;
                    connect(analysis, &Watchtower::Analysis::reportChanged, this, [this] {
                        const auto* report = m_safetyAnalysis ? m_safetyAnalysis->latest() : nullptr;
                        setSafetyAttention(report ? report->uniqueAttention : -1);
                    });
                    const auto* report = analysis->latest();
                    setSafetyAttention(report ? report->uniqueAttention : -1);
                }
            }

            void setSafetyAttention(int count)
            {
                m_safety->setCount(count);
                m_database->entryView()->viewport()->update();
                m_safety->setAccessibleDescription(count < 0 ? QString() : Watchtower::attentionText(count));
            }

            QWidget* createSafetyReturnBar(QWidget* parent, QLabel** context)
            {
                auto* bar = new QWidget(parent);
                bar->setObjectName(QStringLiteral("qaflSafetyReturnBar"));
                auto* layout = new QHBoxLayout(bar);
                layout->setContentsMargins(8, 2, 8, 2);
                auto* back = new QPushButton(Text::tr("Back to Safety Check"), bar);
                back->setObjectName(QStringLiteral("qaflSafetyReturn"));
                back->setAutoDefault(false);
                back->setIconSize({14, 14});
                const auto updateBackIcon = [back] {
                    back->setIcon(icons()->icon(backArrowIconName(back)));
                };
                updateBackIcon();
                installThemeRefresh(back, updateBackIcon);
                back->installEventFilter(this);
                layout->addWidget(back);
                *context = new QLabel(bar);
                (*context)->setTextFormat(Qt::PlainText);
                (*context)->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
                Type::apply(*context, Type::caption);
                layout->addWidget(*context, 1);
                auto* dismiss = new QToolButton(bar);
                dismiss->setObjectName(QStringLiteral("qaflSafetyReturnDismiss"));
                dismiss->setText(QStringLiteral("×"));
                dismiss->setAccessibleName(Text::tr("Dismiss Safety Check return"));
                dismiss->setToolTip(dismiss->accessibleName());
                layout->addWidget(dismiss);
                connect(back, &QPushButton::clicked, this, &Sidebar::showSafety);
                connect(dismiss, &QToolButton::clicked, this, &Sidebar::dismissSafetyReturn);
                bar->hide();
                return bar;
            }

            void dismissSafetyReturn()
            {
                m_returnEntry.clear();
                if (m_returnBar) {
                    m_returnBar->hide();
                    m_returnContext->clear();
                }
                if (m_editReturnBar) {
                    m_editReturnBar->hide();
                    m_editReturnBar->deleteLater();
                    m_editReturnBar.clear();
                }
            }

            void openBackupSettings(QAction* settingsAction)
            {
                auto* settings = window()->findChild<ApplicationSettingsWidget*>(QStringLiteral("settingsWidget"));
                if (!settings || !settingsAction || !settingsAction->isEnabled()) {
                    return;
                }
                if (!settings->isVisible()) {
                    settingsAction->trigger();
                }
                if (settings->isVisible()) {
                    SettingsPages::openGeneralBackups(settings);
                }
            }

            void showHome()
            {
                if (!m_contentStack || !m_homePage || !m_database || m_database->isLocked()) {
                    return;
                }
                {
                    const QScopedValueRollback suppress(m_suppressLeaveHome, true);
                    if (m_database->isSearchActive()) {
                        m_database->endSearch();
                    }
                    if (m_database->isRecycleBinSelected() && m_database->database()) {
                        m_groups->setCurrentGroup(m_database->database()->rootGroup());
                    }
                }
                dismissSafetyReturn();
                m_contentStack->setCurrentWidget(m_homePage);
                refresh();
            }

            void hideHome()
            {
                if (!m_contentStack || m_contentStack->currentWidget() == m_listPane) {
                    return;
                }
                m_contentStack->setCurrentWidget(m_listPane);
                refresh();
            }

            void insertFocusOrder(QList<QWidget*>& sequence)
            {
                const int groupIndex = sequence.indexOf(m_groups);
                if (groupIndex < 0) {
                    return;
                }
                int pos = groupIndex;
                sequence.insert(pos++, m_home);
                sequence.insert(pos++, m_all);
                sequence.insert(pos++, m_favorites);
                sequence.insert(pos++, m_safety);
                if (m_railRow && !m_railRow->isHidden()) {
                    for (auto* tab : {m_railTabFolders, m_railTabTypes, m_railTabTags}) {
                        if (tab && !m_railTabs->isHidden()) {
                            sequence.insert(pos++, tab);
                        }
                    }
                    if (m_railCollapse && !m_railCollapse->isHidden()) {
                        sequence.insert(pos++, m_railCollapse);
                    }
                }
                if (!m_categoriesHeader->isHidden()) {
                    sequence.insert(pos++, m_categoriesHeader);
                    if (!m_categoriesContainer->isHidden()) {
                        for (auto* btn : m_categoryButtons) {
                            if (!btn->isHidden()) {
                                sequence.insert(pos++, btn);
                            }
                        }
                    }
                }
                const auto tagsIndex = sequence.indexOf(m_tags);
                const auto footerIndex = qMax(qsizetype(pos), tagsIndex) + 1;
                sequence.insert(footerIndex, m_recycle);
                if (m_settingsBtn && !m_settingsBtn->isHidden()) {
                    sequence.insert(footerIndex + 1, m_settingsBtn);
                }
                if (m_returnBar && m_returnBar->isVisible()) {
                    const auto entryIndex = sequence.indexOf(m_database->entryView());
                    if (entryIndex >= 0) {
                        sequence.insert(entryIndex, m_returnBar->findChild<QPushButton*>("qaflSafetyReturn"));
                        sequence.insert(entryIndex + 1, m_returnBar->findChild<QToolButton*>("qaflSafetyReturnDismiss"));
                    }
                }
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (event->type() == QEvent::LayoutDirectionChange) {
                    if (auto* backBtn = qobject_cast<QPushButton*>(watched);
                        backBtn && backBtn->objectName() == u"qaflSafetyReturn") {
                        backBtn->setIcon(icons()->icon(backArrowIconName(backBtn)));
                    }
                }
                if (watched == m_tagsSection && m_tagsSection->parentWidget() == this
                    && (event->type() == QEvent::ShowToParent || event->type() == QEvent::HideToParent)) {
                    updateEmptyNotice();
                }
                if (watched == m_groups->viewport() && event->type() == QEvent::MouseButtonPress) {
                    const auto* mouseEvent = static_cast<QMouseEvent*>(event);
                    if (mouseEvent->button() == Qt::LeftButton) {
                        m_groupBeforePress = m_groups->currentIndex();
                        m_wasSuppressedBeforePress = m_groups->property("qaflShellSuppressSelection").toBool();
                    }
                }
                if (watched == m_groups && event->type() == QEvent::KeyPress) {
                    const auto* keyEvent = static_cast<QKeyEvent*>(event);
                    if (keyEvent->key() == Qt::Key_Up && keyEvent->modifiers() == Qt::NoModifier) {
                        const auto current = m_groups->currentIndex();
                        if (!current.isValid() || !m_groups->indexAbove(current).isValid()) {
                            moveSidebarFocus(m_groups, -1);
                            return true;
                        }
                    }
                }
                if (event->type() == QEvent::KeyPress) {
                    const auto* key = static_cast<QKeyEvent*>(event);
                    const int delta = key->key() == Qt::Key_Down ? 1 : key->key() == Qt::Key_Up ? -1 : 0;
                    if (delta && key->modifiers() == Qt::NoModifier) {
                        if (auto* list = qobject_cast<TagView*>(watched)) {
                            const auto current = list->currentIndex();
                            if (current.isValid()) {
                                int row = current.row() + delta;
                                while (row >= 0 && row < list->model()->rowCount() && list->isRowHidden(row)) {
                                    row += delta;
                                }
                                if (row < 0 || row >= list->model()->rowCount()) {
                                    moveSidebarFocus(list, delta);
                                    return true;
                                }
                            }
                        } else if (auto* header = qobject_cast<QWidget*>(watched);
                                   header && header->objectName() == u"qaflTagsHeader") {
                            moveSidebarFocus(header, delta);
                            return true;
                        }
                    }
                }
                return QWidget::eventFilter(watched, event);
            }

            void changeEvent(QEvent* event) override
            {
                QWidget::changeEvent(event);
                if (event->type() == QEvent::StyleChange || event->type() == QEvent::ThemeChange
                    || event->type() == QEvent::LayoutDirectionChange) {
                    m_home->setIcon(IconTheme::homeIcon());
                    m_favorites->setIcon(IconTheme::favoriteStar(false));
                    if (m_railCollapse) {
                        m_railCollapse->setIcon(icons()->icon(panelIconName(this)));
                    }
                    const auto& types = NewItem::itemTypes();
                    for (int i = 0; i < NewItem::TypeCount; ++i) {
                        if (m_categoryButtons[i]) { // StyleChange can arrive before the rows are built
                            m_categoryButtons[i]->setIcon(icons()->icon(QLatin1String(types[i].icon)));
                        }
                    }
                } else if (event->type() == QEvent::LanguageChange) {
                    const QString homeLabel = Text::tr("Home");
                    m_home->setText(homeLabel);
                    m_home->setAccessibleName(homeLabel);
                    m_home->setToolTip(homeLabel);
                    if (m_pinnedHeader) {
                        m_pinnedHeader->setText(Text::tr("Pinned searches"));
                    }
                    if (m_pinCurrentBtn) {
                        m_pinCurrentBtn->setText(Text::tr("+ Pin"));
                        m_pinCurrentBtn->setToolTip(Text::tr("Pin current search to sidebar"));
                    }
                    if (m_browseHeader) {
                        m_browseHeader->setText(Text::tr("Browse by"));
                    }
                    if (m_newFolderBtn) {
                        m_newFolderBtn->setToolTip(Text::tr("New folder"));
                        m_newFolderBtn->setAccessibleName(Text::tr("New folder"));
                    }
                    if (m_browserBtn) {
                        const QString browserLabel = Text::tr("Browser & passkeys");
                        m_browserBtn->setText(browserLabel);
                        m_browserBtn->setAccessibleName(browserLabel);
                        m_browserBtn->setToolTip(browserLabel);
                    }
                    const QString catTitle = Text::tr("Categories");
                    if (m_categoriesHeader) {
                        m_categoriesHeader->setText(catTitle);
                        m_categoriesHeader->setAccessibleName(catTitle);
                    }
                    m_foldersHeader->setText(Text::tr("Folders"));
                    if (m_railTabFolders) {
                        m_railTabFolders->setText(Text::tr("Folders"));
                        m_railTabFolders->setAccessibleName(m_railTabFolders->text());
                    }
                    for (int i = 0; i < NewItem::TypeCount; ++i) {
                        updateCategoryButton(i);
                    }
                    if (m_railTabTypes) {
                        m_railTabTypes->setText(Text::tr("Types"));
                        m_railTabTypes->setAccessibleName(m_railTabTypes->text());
                    }
                    if (m_railTabTags) {
                        m_railTabTags->setText(Text::tr("Tags"));
                        m_railTabTags->setAccessibleName(m_railTabTags->text());
                    }
                    if (m_railCollapse) {
                        const QString tip = m_collapsed ? Text::tr("Expand sidebar") : Text::tr("Collapse sidebar");
                        m_railCollapse->setToolTip(tooltip(tip, QKeySequence(QStringLiteral("Ctrl+\\"))));
                        m_railCollapse->setAccessibleName(tip);
                    }
                    if (m_settingsBtn) {
                        const QString lbl = Text::tr("Settings");
                        m_settingsBtn->setText(lbl);
                        m_settingsBtn->setAccessibleName(lbl);
                        m_settingsBtn->setToolTip(lbl);
                    }
                    updateEmptyNotice();
                }
            }

        private:
            QList<QWidget*> tagNavigation() const
            {
                QList<QWidget*> controls;
                for (const auto* name : {"qaflTagsHeader", "tagView", "qaflSavedSearches", "qaflClassicSearches"}) {
                    if (auto* control = m_database->findChild<QWidget*>(QLatin1String(name))) {
                        controls.append(control);
                    }
                }
                return controls;
            }

            QList<QWidget*> sidebarNavList() const
            {
                QList<QWidget*> list;
                list.append(m_home);
                list.append(m_all);
                list.append(m_favorites);
                list.append(m_safety);
                if (!m_collapsed) {
                    if (!m_categoriesHeader->isHidden()) {
                        list.append(m_categoriesHeader);
                        if (!m_categoriesContainer->isHidden()) {
                            for (auto* btn : m_categoryButtons) {
                                if (!btn->isHidden()) {
                                    list.append(btn);
                                }
                            }
                        }
                    }
                    if (!m_groups->isHidden()) {
                        list.append(m_groups);
                    }
                }
                if (m_tagsSection && m_tagsSection->isVisible() && m_tagsSection->parentWidget() == this) {
                    list.append(tagNavigation());
                }
                if (!m_recycle->isHidden()) {
                    list.append(m_recycle);
                }
                if (m_settingsBtn && !m_settingsBtn->isHidden()) {
                    list.append(m_settingsBtn);
                }
                return list;
            }

            void moveSidebarFocus(QWidget* from, int delta)
            {
                const auto list = sidebarNavList();
                const int start = list.indexOf(from);
                if (start < 0) {
                    return;
                }
                for (int idx = start + delta; idx >= 0 && idx < list.size(); idx += delta) {
                    QWidget* target = list.at(idx);
                    if (target && target->isVisible() && target->isEnabled()) {
                        target->setFocus(Qt::OtherFocusReason);
                        return;
                    }
                }
            }

            void scheduleCategoriesRefresh()
            {
                m_categoriesTimer.start();
            }

            void applyCategoriesExpanded(bool expanded)
            {
                m_categoriesHeader->setChecked(expanded);
                applyRailState();
            }

            void updateCategoryButton(int index)
            {
                const auto& type = NewItem::itemTypes()[index];
                auto* button = m_categoryButtons[index];
                if (!button) {
                    return;
                }
                const int count = m_categoryCounts[index];
                const QString name = NewItem::typeName(type);
                button->setText(name);
                button->setCount(count);
                const QString accessible = Text::tr("%1, %n item(s)", nullptr, count).arg(name);
                button->setAccessibleName(accessible);
                button->setToolTip(accessible);
                button->setVisible(count > 0);
            }

            void activateSearch(const QString& query)
            {
                m_database->search(query);
                if (m_database->getCurrentSearch() != query) {
                    return;
                }
                m_sidebarQuery = query;
                if (m_tags && m_tags->selectionModel()) {
                    m_tags->selectionModel()->clearSelection();
                }
                if (m_searchEdit && m_tabs->currentDatabaseWidget() == m_database) {
                    m_searchEdit->clear();
                }
            }

            Group* recycleBin() const
            {
                const auto db = m_database->database();
                auto* metadata = db ? db->metadata() : nullptr;
                return metadata && metadata->recycleBinEnabled() ? metadata->recycleBin() : nullptr;
            }

            void syncRecycleBinRow()
            {
                auto* model = qobject_cast<GroupModel*>(m_groups->model());
                if (!model) {
                    return;
                }
                auto* bin = recycleBin();
                const QModelIndex target = bin ? model->index(bin) : QModelIndex();
                if (m_hiddenRecycleIndex.isValid() && m_hiddenRecycleIndex != target) {
                    m_groups->setRowHidden(m_hiddenRecycleIndex.row(), m_hiddenRecycleIndex.parent(), false);
                    m_hiddenRecycleIndex = QPersistentModelIndex();
                }
                if (target.isValid()) {
                    if (!m_groups->isRowHidden(target.row(), target.parent())) {
                        m_groups->setRowHidden(target.row(), target.parent(), true);
                    }
                    m_hiddenRecycleIndex = target;
                }
            }

            void refresh()
            {
                syncRecycleBinRow();
                const auto search = m_database->getCurrentSearch();
                const bool inReports = m_database->currentMode() == DatabaseWidget::Mode::ReportsMode;
                const bool home = isHomeVisible() && !inReports;
                const bool safety = isSafetyVisible() && !inReports;
                const bool browser = isBrowserHubVisible() && !inReports;
                const bool entries = !home && !safety && !browser && !inReports;
                m_home->setChecked(home);
                m_all->setChecked(entries && search == u"*");
                m_favorites->setChecked(entries && Layout::isFavoritesQuery(search));
                m_safety->setChecked(safety);
                if (m_browserBtn) {
                    m_browserBtn->setChecked(browser);
                }
                const auto* activeType = entries ? Layout::typeFromQuery(search) : nullptr;
                const auto& types = NewItem::itemTypes();
                for (int i = 0; i < NewItem::TypeCount; ++i) {
                    m_categoryButtons[i]->setChecked(activeType == &types[i]);
                }
                bool pinnedActive = false;
                for (auto* btn : m_pinnedButtons) {
                    const bool matched = entries && btn->property("qaflPinnedQuery").toString() == search;
                    btn->setChecked(matched);
                    pinnedActive = pinnedActive || matched;
                }
                if (m_pinCurrentBtn) {
                    const QString trimmed = search.trimmed();
                    const bool customSearch = entries && !trimmed.isEmpty() && trimmed != QLatin1String("*")
                                              && !Layout::isFavoritesQuery(trimmed) && activeType == nullptr
                                              && !Settings::pinnedSearches().contains(trimmed);
                    m_pinCurrentBtn->setVisible(customSearch);
                    if (m_pinnedSection) {
                        m_pinnedSection->setVisible(!m_collapsed && (!m_pinnedButtons.isEmpty() || customSearch));
                    }
                }
                const auto* bin = recycleBin();
                m_recycle->setVisible(bin != nullptr);
                m_recycle->setChecked(entries && bin && search.isEmpty() && m_database->currentGroup() == bin);

                const bool suppressGroupSelection = m_home->isChecked() || m_all->isChecked()
                                                    || m_favorites->isChecked() || m_safety->isChecked() || browser
                                                    || activeType != nullptr || pinnedActive || m_recycle->isChecked();
                if (m_groups->property("qaflShellSuppressSelection").toBool() != suppressGroupSelection) {
                    m_groups->setProperty("qaflShellSuppressSelection", suppressGroupSelection);
                    m_groups->viewport()->update();
                }
            }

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

        Sidebar* sidebarFor(const DatabaseWidget* database)
        {
            if (!database) {
                return nullptr;
            }
            auto* groups = database->findChild<GroupView*>(QStringLiteral("groupView"));
            return groups ? dynamic_cast<Sidebar*>(groups->parentWidget()) : nullptr;
        }

        constexpr int ThemeSwitcherCollapseWidth = 980;

        QString activeThemeMode()
        {
            const auto mode = config()->get(Config::GUI_ApplicationTheme).toString();
            if (mode == QLatin1String("light") || mode == QLatin1String("dark") || mode == QLatin1String("auto")) {
                return mode;
            }
            return QStringLiteral("auto");
        }

        QString themeModeLabel(const QString& mode)
        {
            if (mode == QLatin1String("light")) {
                return Text::tr("Light");
            }
            if (mode == QLatin1String("dark")) {
                return Text::tr("Dark");
            }
            return Text::tr("System");
        }

        QString nextThemeMode(const QString& mode)
        {
            if (mode == QLatin1String("light")) {
                return QStringLiteral("dark");
            }
            if (mode == QLatin1String("dark")) {
                return QStringLiteral("auto");
            }
            return QStringLiteral("light");
        }

        QString themeModeIconName(const QString& mode)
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
                setFixedHeight(ButtonHeight - 6);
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
                return {ButtonHeight - 4, ButtonHeight - 6};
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
                    painter.drawRoundedRect(bounds, 5.0, 5.0);
                } else if (!isChecked() && (underMouse() || isDown())) {
                    painter.setBrush(QColor(colors.bgControlHover));
                    painter.setPen(Qt::NoPen);
                    painter.drawRoundedRect(bounds, 5.0, 5.0);
                }
                if (hasFocus()) {
                    const qreal ring = focusRingWidth(2.0);
                    const qreal inset = ring / 2.0;
                    painter.setBrush(Qt::NoBrush);
                    painter.setPen(QPen(QColor(colors.accent), ring));
                    painter.drawRoundedRect(QRectF(rect()).adjusted(inset, inset, -inset, -inset), 5.0, 5.0);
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
                setFixedHeight(ButtonHeight);
                setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
                m_group->setExclusive(true);

                auto* layout = new QHBoxLayout(this);
                layout->setContentsMargins(3, 3, 3, 3);
                layout->setSpacing(2);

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
                m_cycle->setFixedHeight(ButtonHeight - 6);
                m_cycle->setIconSize({14, 14});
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
                painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 8.0, 8.0);

                const bool sliding = !m_compact && m_pill.isAnimating();
                if (property("qaflPillSliding").toBool() != sliding) {
                    setProperty("qaflPillSliding", sliding);
                }
                if (sliding) {
                    const QRectF pillRect = m_pill.currentRect();
                    if (pillRect.isValid() && !pillRect.isEmpty()) {
                        painter.setBrush(QColor(colors.bgSurface));
                        painter.setPen(QPen(QColor(isHighContrast() ? colors.accent : colors.borderStrong), 1.0));
                        painter.drawRoundedRect(pillRect.adjusted(0.5, 0.5, -0.5, -0.5), 5.0, 5.0);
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

        QWidgetAction* createThemeMenuRow(QMenu* menu)
        {
            auto* action = new QWidgetAction(menu);
            action->setObjectName(QStringLiteral("qaflMoreThemeRow"));

            auto* row = new QWidget(menu);
            row->setObjectName(QStringLiteral("qaflMoreThemeWidget"));
            auto* outer = new QVBoxLayout(row);
            outer->setContentsMargins(10, 6, 10, 6);
            outer->setSpacing(4);

            auto* caption = new QLabel(Text::tr("Appearance"), row);
            caption->setObjectName(QStringLiteral("qaflMoreThemeLabel"));
            caption->setProperty("qaflSecondary", true);
            caption->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
            Type::apply(caption, Type::captionStrong);
            outer->addWidget(caption);

            auto* track = new SegmentedTrack(row);
            track->setObjectName(QStringLiteral("qaflMoreThemeTrack"));
            auto* trackLayout = new QHBoxLayout(track);
            trackLayout->setContentsMargins(2, 2, 2, 2);
            trackLayout->setSpacing(2);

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

        QList<QWidget*> toolbarFocusOrder(const MainWindow* window)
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

        QAction* command(MainWindow* window, const char* name)
        {
            return window->findChild<QAction*>(QLatin1String(name));
        }

        void showDatabasesPage(MainWindow* window)
        {
            for (const auto* name : {"actionSettings", "actionPasswordGenerator"}) {
                if (auto* action = command(window, name); action && action->isChecked()) {
                    action->setChecked(false);
                }
            }
        }

        void addVaultCommand(QMenu* menu, QAction* command, const QString& label)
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

        QString vaultName(const DatabaseWidget* current);

        void installVaultSwitcher(MainWindow* window, DatabaseTabWidget* tabs, VaultSwitcherButton* button)
        {
            auto* menu = new QMenu(button);
            menu->setObjectName(QStringLiteral("qaflVaultMenu"));
            button->setMenu(menu);

            auto saveStates = QSharedPointer<QHash<const DatabaseWidget*, DatabaseWidget::SaveState>>::create();
            const auto refreshLabel = [tabs, button, saveStates] {
                const auto* current = tabs->currentDatabaseWidget();
                auto name = vaultName(current);
                if (name.isEmpty()) {
                    name = current ? Text::tr("Untitled vault") : Text::tr("Vaults");
                }
                QString subtitle;
                auto status = VaultSwitcherButton::StatusKind::None;
                if (current && !current->isLocked()) {
                    const auto db = current->database();
                    const QString cloudSub = current->property("qaflCloudSyncSubtitle").toString();
                    if (!cloudSub.isEmpty()) {
                        const int kind = current->property("qaflCloudSyncKind").toInt();
                        status = static_cast<VaultSwitcherButton::StatusKind>(
                            std::clamp(kind, 0, static_cast<int>(VaultSwitcherButton::StatusKind::Failed)));
                        subtitle = cloudSub;
                    } else {
                        const auto formatMajor = db ? (db->formatVersion() >> 16) : 4;
                        const QString fmt = formatMajor && formatMajor != 4 ? QStringLiteral("KDBX %1").arg(formatMajor)
                                                                            : QStringLiteral("KDBX 4");
                        const QString fmtIso = isolateLtr(fmt);
                        const QString cloudFolder = db ? detectCloudFolderLabel(db->filePath()) : QString();
                        const auto state = saveStates->value(current,
                                                             current->isSaving() ? DatabaseWidget::SaveState::Saving
                                                                                 : DatabaseWidget::SaveState::Saved);
                        if (state == DatabaseWidget::SaveState::Failed || state == DatabaseWidget::SaveState::Conflict) {
                            status = VaultSwitcherButton::StatusKind::Failed;
                            subtitle = Text::tr("Not saved · %1").arg(fmtIso);
                        } else if (state == DatabaseWidget::SaveState::Saving || current->isSaving()) {
                            status = VaultSwitcherButton::StatusKind::Saving;
                            subtitle = Text::tr("Saving… · %1").arg(fmtIso);
                        } else if (db && db->isModified()) {
                            status = VaultSwitcherButton::StatusKind::Unsaved;
                            subtitle = Text::tr("Unsaved · %1").arg(fmtIso);
                        } else if (!cloudFolder.isEmpty()) {
                            status = VaultSwitcherButton::StatusKind::Saved;
                            subtitle = Text::tr("Saved · %1").arg(cloudFolder);
                        } else {
                            status = VaultSwitcherButton::StatusKind::Saved;
                            subtitle = Text::tr("Offline · %1").arg(fmt);
                        }
                    }
                }
                button->setVaultLabel(name, subtitle, status);
                button->setAccessibleName(current ? Text::tr("Switch vault (%1)").arg(name) : name);
                button->setToolTip(current ? Text::tr("Switch vault (%1, Ctrl+1–9)").arg(name)
                                           : Text::tr("Open or create a vault"));
            };
            const auto watchVault = [button, saveStates, refreshLabel](DatabaseWidget* vault) {
                if (!vault || saveStates->contains(vault)) {
                    return;
                }
                (*saveStates)[vault] =
                    vault->isSaving() ? DatabaseWidget::SaveState::Saving : DatabaseWidget::SaveState::Saved;
                QObject::connect(
                    vault,
                    &DatabaseWidget::saveStateChanged,
                    button,
                    [vault, saveStates, refreshLabel](DatabaseWidget::SaveState state) {
                        (*saveStates)[vault] = state;
                        refreshLabel();
                    });
                QObject::connect(vault, &DatabaseWidget::databaseModified, button, refreshLabel);
                QObject::connect(vault, &DatabaseWidget::databaseSaved, button, refreshLabel);
                QObject::connect(vault, &QObject::destroyed, button, [vault, saveStates] {
                    saveStates->remove(vault);
                });
            };
            QObject::connect(tabs, &DatabaseTabWidget::tabNameChanged, button, refreshLabel);
            QObject::connect(tabs,
                             &DatabaseTabWidget::activeDatabaseChanged,
                             button,
                             [watchVault, refreshLabel](DatabaseWidget* vault) {
                                 watchVault(vault);
                                 refreshLabel();
                             });
            QObject::connect(tabs, &DatabaseTabWidget::databaseLocked, button, refreshLabel);
            QObject::connect(tabs,
                             &DatabaseTabWidget::databaseUnlocked,
                             button,
                             [watchVault, refreshLabel](DatabaseWidget* vault) {
                                 watchVault(vault);
                                 refreshLabel();
                             });
            watchVault(tabs->currentDatabaseWidget());
            refreshLabel();

#ifdef KPXC_FEATURE_NETWORK
            const QPointer<DatabaseTabWidget> safeTabs(tabs);
            const QPointer<VaultSwitcherButton> safeButton(button);
            const auto applyCloudStateForPath = [safeTabs, safeButton, refreshLabel](const QString& vaultPath) {
                if (QCoreApplication::closingDown() || !safeTabs || !safeButton) {
                    return;
                }
                const QString normTarget = QDir::fromNativeSeparators(QFileInfo(vaultPath).absoluteFilePath());
                auto* mgr = Qafl::Cloud::CloudSyncManager::instance();
                bool updatedCurrent = false;
                for (int i = 0; i < safeTabs->count(); ++i) {
                    auto* vault = safeTabs->databaseWidgetFromIndex(i);
                    if (!vault || !vault->database() || vault->database()->filePath().isEmpty()) {
                        continue;
                    }
                    const QString normVault =
                        QDir::fromNativeSeparators(QFileInfo(vault->database()->filePath()).absoluteFilePath());
                    if (normVault.compare(normTarget, Qt::CaseInsensitive) != 0) {
                        continue;
                    }
                    if (auto* engine = mgr->engineForVault(vault->database()->filePath())) {
                        int kind = static_cast<int>(VaultSwitcherButton::StatusKind::None);
                        switch (engine->state()) {
                        case Qafl::Cloud::SyncState::Synced:
                            kind = static_cast<int>(VaultSwitcherButton::StatusKind::Saved);
                            break;
                        case Qafl::Cloud::SyncState::Checking:
                        case Qafl::Cloud::SyncState::Uploading:
                        case Qafl::Cloud::SyncState::Downloading:
                        case Qafl::Cloud::SyncState::Merging:
                            kind = static_cast<int>(VaultSwitcherButton::StatusKind::Saving);
                            break;
                        case Qafl::Cloud::SyncState::OfflineQueued:
                            kind = static_cast<int>(VaultSwitcherButton::StatusKind::Unsaved);
                            break;
                        case Qafl::Cloud::SyncState::ConflictNeedsUser:
                        case Qafl::Cloud::SyncState::AuthExpired:
                        case Qafl::Cloud::SyncState::Error:
                            kind = static_cast<int>(VaultSwitcherButton::StatusKind::Failed);
                            break;
                        case Qafl::Cloud::SyncState::Disconnected:
                            kind = static_cast<int>(VaultSwitcherButton::StatusKind::None);
                            break;
                        }
                        const QString sub = engine->state() == Qafl::Cloud::SyncState::Disconnected
                                                ? QString()
                                                : engine->statusSubtitle();
                        vault->setProperty("qaflCloudSyncSubtitle", sub);
                        vault->setProperty("qaflCloudSyncKind", kind);
                    } else {
                        vault->setProperty("qaflCloudSyncSubtitle", QString());
                        vault->setProperty("qaflCloudSyncKind",
                                           static_cast<int>(VaultSwitcherButton::StatusKind::None));
                    }
                    if (safeTabs->currentDatabaseWidget() == vault) {
                        updatedCurrent = true;
                    }
                }
                if (updatedCurrent) {
                    refreshLabel();
                }
            };
            QObject::connect(Qafl::Cloud::CloudSyncManager::instance(),
                             &Qafl::Cloud::CloudSyncManager::vaultSyncStateChanged,
                             button,
                             [applyCloudStateForPath](const QString& vaultPath, Qafl::Cloud::SyncState, const QString&) {
                                 applyCloudStateForPath(vaultPath);
                             },
                             Qt::QueuedConnection);
            QObject::connect(Qafl::Cloud::CloudSyncManager::instance(),
                             &Qafl::Cloud::CloudSyncManager::profileChanged,
                             button,
                             [applyCloudStateForPath](const QString& vaultPath) {
                                 applyCloudStateForPath(vaultPath);
                             },
                             Qt::QueuedConnection);
#endif

            QObject::connect(menu, &QMenu::aboutToShow, menu, [window, tabs, menu] {
                menu->clear();
                // The group owns no persistent state. Its rows are rebuilt in tab order at each opening.
                auto* group = new QActionGroup(menu);
                QObject::connect(menu, &QMenu::aboutToHide, group, &QObject::deleteLater);
                for (int index = 0; index < tabs->count(); ++index) {
                    const QPointer<QWidget> page = tabs->widget(index);
                    auto name = vaultName(tabs->databaseWidgetFromIndex(index));
                    auto* item = menu->addAction(tabs->tabIcon(index),
                                                 Tools::escapeAccelerators(name.isEmpty() ? Text::tr("Untitled vault") : name));
                    item->setCheckable(true);
                    item->setChecked(index == tabs->currentIndex());
                    group->addAction(item);
                    QObject::connect(item, &QAction::triggered, tabs, [window, tabs, page] {
                        if (page) {
                            showDatabasesPage(window);
                            tabs->setCurrentWidget(page);
                        }
                    });
                }
#ifdef KPXC_FEATURE_NETWORK
                if (auto* current = tabs->currentDatabaseWidget();
                    current && !current->isLocked() && current->database() && !current->database()->filePath().isEmpty()) {
                    if (auto* engine = Qafl::Cloud::CloudSyncManager::instance()->engineForVault(
                            current->database()->filePath());
                        engine && engine->state() != Qafl::Cloud::SyncState::Disconnected) {
                        menu->addSeparator();
                        auto* syncNow = menu->addAction(icons()->icon(QStringLiteral("view-refresh")),
                                                        Text::tr("Sync now"));
                        syncNow->setObjectName(QStringLiteral("qaflVaultMenuSyncNow"));
                        QObject::connect(syncNow, &QAction::triggered, engine, [window, engine] {
                            engine->syncNow();
                            Motion::showToast(window, Text::tr("Syncing vault…"));
                        });
                    }
                }
#endif
                if (tabs->count() > 0) {
                    menu->addSeparator();
                }
                addVaultCommand(menu, command(window, "actionDatabaseOpen"), Text::tr("Open vault…"));
#ifdef KPXC_FEATURE_NETWORK
                auto* openCloudItem = menu->addAction(IconTheme::outlineIcon(QStringLiteral("cloud")),
                                                      Text::tr("Open from cloud…"));
                openCloudItem->setObjectName(QStringLiteral("qaflVaultMenuOpenFromCloud"));
                QObject::connect(openCloudItem, &QAction::triggered, window, [window] {
                    const QString path = Qafl::OpenFromCloud::promptAndDownloadVault(window);
                    if (!path.isEmpty()) {
                        showDatabasesPage(window);
                        window->openDatabase(path);
                    }
                });
#endif
                addVaultCommand(menu, command(window, "actionDatabaseNew"), Text::tr("New vault…"));
            });
        }

        QString vaultName(const DatabaseWidget* current)
        {
            if (!current || !current->database()) {
                return {};
            }
            const auto db = current->database();
            if (db->metadata()) {
                const QString name = db->metadata()->name().trimmed();
                if (!name.isEmpty()) {
                    return name;
                }
            }
            if (!db->filePath().isEmpty()) {
#ifdef KPXC_FEATURE_NETWORK
                const QString cloudName =
                    Qafl::Cloud::CloudSyncManager::instance()->displayNameForVaultPath(db->filePath()).trimmed();
                if (!cloudName.isEmpty()) {
                    return cloudName;
                }
#endif
                const QString base = QFileInfo(db->filePath()).completeBaseName().trimmed();
                if (!base.isEmpty()) {
                    return base;
                }
            }
            return {};
        }

        class SearchHintOverlay final : public QWidget
        {
        public:
            SearchHintOverlay(QLineEdit* edit, DatabaseTabWidget* tabs)
                : QWidget(edit)
                , m_edit(edit)
                , m_tabs(tabs)
            {
                setObjectName(QStringLiteral("qaflSearchHint"));
                setAttribute(Qt::WA_Hover, true);
                setCursor(Qt::PointingHandCursor);
                setFocusPolicy(Qt::NoFocus);
                setLayoutDirection(Qt::LeftToRight);
                setToolTip(Text::tr("Open quick command palette (Ctrl+K)"));
                m_edit->installEventFilter(this);
                connect(m_edit, &QLineEdit::textChanged, this, &SearchHintOverlay::sync);
                connect(m_tabs, &DatabaseTabWidget::tabNameChanged, this, &SearchHintOverlay::refreshPlaceholder);
                connect(m_tabs, &DatabaseTabWidget::activeDatabaseChanged, this, &SearchHintOverlay::refreshPlaceholder);
                refreshPlaceholder();
                sync();
                installThemeRefresh(this, [this] {
                    sync();
                    update();
                });
            }

            void refreshPlaceholder()
            {
                const auto* current = m_tabs ? m_tabs->currentDatabaseWidget() : nullptr;
                const QString name = vaultName(current);
                const QString placeholder = name.isEmpty()
                    ? Text::tr("Search")
                    : Text::tr("Search in %1").arg(name);
                m_edit->setPlaceholderText(placeholder);
                m_edit->setAccessibleName(placeholder);
                m_edit->setToolTip(tooltip(Text::tr("Search"), QKeySequence::Find));
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (watched == m_edit) {
                    switch (event->type()) {
                    case QEvent::LanguageChange:
                        refreshPlaceholder();
                        sync();
                        break;
                    case QEvent::Resize:
                    case QEvent::Show:
                    case QEvent::LayoutDirectionChange:
                    case QEvent::FontChange:
                    case QEvent::StyleChange:
                    case QEvent::ThemeChange:
                        sync();
                        break;
                    default:
                        break;
                    }
                }
                return false;
            }

            void changeEvent(QEvent* event) override
            {
                QWidget::changeEvent(event);
                if (event->type() == QEvent::LanguageChange) {
                    refreshPlaceholder();
                    sync();
                } else if (event->type() == QEvent::StyleChange || event->type() == QEvent::ThemeChange) {
                    update();
                }
            }

            void mouseReleaseEvent(QMouseEvent* event) override
            {
                if (event->button() == Qt::LeftButton && rect().contains(event->pos())) {
                    if (auto* mw = qobject_cast<MainWindow*>(window())) {
                        QaflCommandPalette::openFor(mw);
                    }
                    event->accept();
                    return;
                }
                QWidget::mouseReleaseEvent(event);
            }

            void enterEvent(QEnterEvent* event) override
            {
                QWidget::enterEvent(event);
                update();
            }

            void leaveEvent(QEvent* event) override
            {
                QWidget::leaveEvent(event);
                update();
            }

            void paintEvent(QPaintEvent*) override
            {
                const auto colors = current();
                const QString label = Text::tr("Ctrl K");
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                painter.setFont(Type::caption());
                painter.setPen(QPen(QColor(colors.borderSubtle), 1.0));
                painter.setBrush(QColor(underMouse() ? colors.bgControlHover : colors.bgControl));
                painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 4.0, 4.0);
                painter.setPen(QColor(colors.textSecondary));
                painter.drawText(rect(), Qt::AlignCenter, label);
            }

        private:
            void sync()
            {
                const QString label = Text::tr("Ctrl K");
                const QFontMetrics fm(Type::caption());
                const int w = fm.horizontalAdvance(label) + 12;
                const int h = qBound(18, fm.height() + 4, qMax(18, m_edit->height() - 10));
                const bool empty = m_edit->text().isEmpty();
                setVisible(empty);
                if (empty) {
                    // Qt can still be fading out the clear button when the shortcut hint reappears.
                    const auto* style = m_edit->style();
                    const int trailingInset = 8 + (m_edit->isClearButtonEnabled()
                        ? style->pixelMetric(QStyle::PM_LineEditIconSize, nullptr, m_edit)
                            + 2 * style->pixelMetric(QStyle::PM_LineEditIconMargin, nullptr, m_edit)
                        : 0);
                    const QRect logical(m_edit->width() - w - trailingInset, (m_edit->height() - h) / 2, w, h);
                    setGeometry(QStyle::visualRect(m_edit->layoutDirection(), m_edit->rect(), logical));
                    const int reserve = w + trailingInset + 4;
                    if (m_edit->layoutDirection() == Qt::RightToLeft) {
                        m_edit->setTextMargins(reserve, 0, 0, 0);
                    } else {
                        m_edit->setTextMargins(0, 0, reserve, 0);
                    }
                } else {
                    m_edit->setTextMargins(0, 0, 0, 0);
                }
                update();
            }

            QLineEdit* const m_edit;
            QPointer<DatabaseTabWidget> m_tabs;
        };

        void installSearch(DatabaseTabWidget* tabs, SearchWidget* search)
        {
            auto* edit = search->findChild<QLineEdit*>(QStringLiteral("searchEdit"));
            edit->setFixedHeight(SearchHeight);
            search->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

            if (auto* helpAction = search->findChild<QAction*>(QStringLiteral("helpIcon"))) {
                helpAction->setVisible(false);
                for (auto* button : edit->findChildren<QToolButton*>()) {
                    if (button->defaultAction() == helpAction) {
                        button->hide();
                    }
                }
            }

            auto* layout = qobject_cast<QHBoxLayout*>(search->layout());
            layout->removeWidget(edit);
            layout->setContentsMargins(0, 0, 0, 0);
            auto* field = new QWidget(search);
            field->setObjectName(QStringLiteral("qaflSearchField"));
            field->setMaximumWidth(SearchWidth);
            auto* fieldLayout = new QHBoxLayout(field);
            fieldLayout->setContentsMargins(0, 0, 0, 0);
            fieldLayout->setSpacing(0);
            fieldLayout->addWidget(edit, 1);
            // Keep shortcuts and keyboard navigation directed at the reparented search input.
            search->setFocusProxy(edit);

            new SearchHintOverlay(edit, tabs);

            layout->addStretch(1);
            layout->addWidget(field, 100);
            layout->addStretch(1);
        }

        class SearchVisibility final : public QObject
        {
        public:
            SearchVisibility(DatabaseTabWidget* tabs,
                             QToolBar* toolbar,
                             QAction* searchItem,
                             QAction* spacerItem,
                             QWidget* palette)
                : QObject(searchItem)
                , m_tabs(tabs)
                , m_toolbar(toolbar)
                , m_searchItem(searchItem)
                , m_spacerItem(spacerItem)
            {
                if (palette) {
                    palette->installEventFilter(this);
                }
                connect(tabs, &DatabaseTabWidget::activeDatabaseChanged, this, &SearchVisibility::refresh);
                connect(tabs, &DatabaseTabWidget::databaseLocked, this, &SearchVisibility::refresh);
                connect(tabs, &DatabaseTabWidget::databaseUnlocked, this, &SearchVisibility::refresh);
                connect(&Settings::changes(), &Settings::Changes::themeActiveChanged, this, &SearchVisibility::refresh);
                refresh();
            }

        protected:
            bool eventFilter(QObject*, QEvent* event) override
            {
                if (event->type() == QEvent::Show || event->type() == QEvent::Hide) {
                    // The palette uses the toolbar field for input and positioning.
                    m_paletteOpen = event->type() == QEvent::Show;
                    refresh();
                }
                return false;
            }

        private:
            void refresh()
            {
                const auto* vault = m_tabs->currentDatabaseWidget();
                const bool visible = !isActive() || m_paletteOpen || (vault && !vault->isLocked());
                const bool showSpacer = !visible && isActive();
                bool changed = false;
                if (visible != m_searchItem->isVisible()) {
                    m_searchItem->setVisible(visible);
                    changed = true;
                }
                if (m_spacerItem && showSpacer != m_spacerItem->isVisible()) {
                    m_spacerItem->setVisible(showSpacer);
                    changed = true;
                }
                if (changed) {
                    // A shortcut can focus and use the field before the next layout event.
                    m_toolbar->layout()->activate();
                }
            }

            DatabaseTabWidget* const m_tabs;
            QToolBar* const m_toolbar;
            QAction* const m_searchItem;
            QAction* const m_spacerItem;
            bool m_paletteOpen = false;
        };

        int countdownMinutes(int remainingMs)
        {
            return remainingMs < 60000 ? 0 : int((qint64(remainingMs) + 30000) / 60000);
        }

        class MoreMenuSync final : public QObject
        {
        public:
            MoreMenuSync(QMenu* menu, std::function<void()> refreshText, std::function<void()> refreshIcons)
                : QObject(menu)
                , m_refreshText(std::move(refreshText))
                , m_refreshIcons(std::move(refreshIcons))
            {
                menu->installEventFilter(this);
                installThemeRefresh(menu, [this] { m_refreshIcons(); });
            }

        protected:
            bool eventFilter(QObject*, QEvent* event) override
            {
                if (event->type() == QEvent::LanguageChange) {
                    m_refreshText();
                } else if (event->type() == QEvent::StyleChange || event->type() == QEvent::ThemeChange) {
                    m_refreshIcons();
                }
                return false;
            }

        private:
            std::function<void()> m_refreshText;
            std::function<void()> m_refreshIcons;
        };

        void installMore(MainWindow* window, DatabaseTabWidget* tabs, QToolButton* button)
        {
            auto* menu = new QMenu(button);
            menu->setObjectName(QStringLiteral("qaflMoreMenu"));
            button->setMenu(menu);
            button->setPopupMode(QToolButton::InstantPopup);

            const auto findMenu = [window](const char* name) {
                return window->findChild<QMenu*>(QLatin1String(name));
            };
            const auto addIfPresent = [](QMenu* target, QAction* action) {
                if (action) {
                    target->addAction(action);
                }
            };
            const auto addMenuIfPresent = [](QMenu* target, QMenu* submenu, const char* iconName) {
                if (submenu) {
                    if (iconName) {
                        submenu->setIcon(icons()->icon(QLatin1String(iconName)));
                    }
                    target->addMenu(submenu);
                }
            };

            QSet<const QAction*> placed;
            const auto recordAction = [&placed](QAction* action) {
                if (action) {
                    placed.insert(action);
                }
                return action;
            };
            const auto recordMenu = [&placed](QMenu* submenu) {
                if (submenu) {
                    placed.insert(submenu->menuAction());
                }
                return submenu;
            };

            // Appearance row at top of App Menu.
            menu->addAction(createThemeMenuRow(menu));
            menu->addSection(Text::tr("Items"));

            // Group 1 (Items): New item ▸, Password generator, Import ▸, Export ▸
            auto* newItemMenu = new QMenu(Text::tr("New item"), menu);
            newItemMenu->setObjectName(QStringLiteral("qaflMoreNewItemMenu"));
            newItemMenu->setIcon(icons()->icon(QStringLiteral("entry-new")));
            addIfPresent(newItemMenu, recordAction(command(window, "actionEntryNew")));
            addIfPresent(newItemMenu, recordAction(command(window, "actionGroupNew")));
            menu->addMenu(newItemMenu);
            addIfPresent(menu, recordAction(command(window, "actionPasswordGenerator")));
            auto* importMenu = new QMenu(Text::tr("Import"), menu);
            importMenu->setObjectName(QStringLiteral("qaflMoreImportMenu"));
            importMenu->setIcon(icons()->icon(QStringLiteral("document-import")));
            addIfPresent(importMenu, recordAction(command(window, "actionImport")));
            addIfPresent(importMenu, recordAction(command(window, "actionImportPasskey")));
            menu->addMenu(importMenu);
            auto* exportMenu = recordMenu(findMenu("menuExport"));
            addMenuIfPresent(menu, exportMenu, "document-export");

            menu->addSection(Text::tr("Vault"));

            // Group 2 (Vault): New/Open vault, Back up now, Restore backup as copy, Vault settings, Settings
            addIfPresent(menu, recordAction(command(window, "actionDatabaseNew")));
            addIfPresent(menu, recordAction(command(window, "actionDatabaseOpen")));
#ifdef KPXC_FEATURE_NETWORK
            auto* openFromCloud = menu->addAction(IconTheme::outlineIcon(QStringLiteral("cloud")),
                                                  Text::tr("Open from cloud…"));
            openFromCloud->setObjectName(QStringLiteral("qaflOpenFromCloud"));
            QObject::connect(openFromCloud, &QAction::triggered, window, [window] {
                const QString path = Qafl::OpenFromCloud::promptAndDownloadVault(window);
                if (!path.isEmpty()) {
                    showDatabasesPage(window);
                    window->openDatabase(path);
                }
            });
#endif
            addIfPresent(menu, recordAction(command(window, "actionDatabaseSaveBackup")));
            auto* restoreBackupCopy = menu->addAction(icons()->icon(QStringLiteral("entry-restore")),
                                                      Text::tr("Restore a backup as a copy…"));
            restoreBackupCopy->setObjectName(QStringLiteral("qaflRestoreBackupAsCopy"));
            QObject::connect(restoreBackupCopy, &QAction::triggered, window, [window, tabs] {
                QString startDir;
                if (const auto* cur = tabs->currentDatabaseWidget(); cur && cur->database()) {
                    startDir = QFileInfo(cur->database()->filePath()).absolutePath();
                }
                const QString picked = QFileDialog::getOpenFileName(
                    window,
                    Text::tr("Restore a backup as a copy"),
                    startDir,
                    Text::tr("KeePassXC Databases (*.kdbx *.old.kdbx);;All Files (*)"));
                if (!picked.isEmpty()) {
                    tabs->addDatabaseTab(picked);
                }
            });
            addIfPresent(menu, recordAction(command(window, "actionDatabaseSettings")));
            addIfPresent(menu, recordAction(command(window, "actionSettings")));

            menu->addSection(Text::tr("Help"));

            // Group 3 (Help): Keyboard shortcuts, Help & guides
            addIfPresent(menu, recordAction(command(window, "actionKeyboardShortcuts")));
            auto* helpGuide = recordAction(command(window, "actionQaflHelp"));
            if (!helpGuide) {
                helpGuide = recordAction(command(window, "actionUserGuide"));
            }
            addIfPresent(menu, helpGuide);

            menu->addSeparator();

            // Group 4: Power tools ▸ (Everything KeePassXC can do)
            auto* overflowMenu = new QMenu(Text::tr("Power tools"), menu);
            overflowMenu->setObjectName(QStringLiteral("qaflMoreOverflowMenu"));
            overflowMenu->setIcon(icons()->icon(QStringLiteral("hammer-wrench")));
            overflowMenu->setToolTip(Text::tr("Everything KeePassXC can do"));

            addIfPresent(overflowMenu, recordAction(command(window, "actionShowGroupPanel")));
            auto* focusMode = recordAction(command(window, "qaflFocusMode"));
            addIfPresent(overflowMenu, focusMode);
            addIfPresent(overflowMenu, recordAction(command(window, "actionAllowScreenCapture")));
            overflowMenu->addSeparator();

            auto* vaultMenu = new QMenu(Text::tr("Vault"), overflowMenu);
            vaultMenu->setObjectName(QStringLiteral("qaflMoreVaultMenu"));
            vaultMenu->setIcon(icons()->icon(QStringLiteral("database-settings")));
            auto* recentMenu = recordMenu(findMenu("menuRecentDatabases"));
            addMenuIfPresent(vaultMenu, recentMenu, "document-open-recent");
            vaultMenu->addSeparator();
            addIfPresent(vaultMenu, recordAction(command(window, "actionDatabaseSave")));
            addIfPresent(vaultMenu, recordAction(command(window, "actionDatabaseSaveAs")));
            vaultMenu->addSeparator();
            addIfPresent(vaultMenu, recordAction(command(window, "actionDatabaseMerge")));
            auto* remoteSyncMenu = recordMenu(findMenu("menuRemoteSync"));
            addMenuIfPresent(vaultMenu, remoteSyncMenu, "remote-sync");
            vaultMenu->addSeparator();
            addIfPresent(vaultMenu, recordAction(command(window, "actionDatabaseSecurity")));
            addIfPresent(vaultMenu, recordAction(command(window, "actionReports")));
            addIfPresent(vaultMenu, recordAction(command(window, "actionEmergencySheet")));
#ifdef KPXC_FEATURE_NETWORK
            auto* getLogos = vaultMenu->addAction(icons()->icon(QStringLiteral("favicon-download")),
                                                  SiteLogos::backfillTitle());
            getLogos->setObjectName(QStringLiteral("qaflBackfillSiteLogos"));
            QObject::connect(vaultMenu, &QMenu::aboutToShow, getLogos, [tabs, getLogos] {
                getLogos->setText(SiteLogos::backfillTitle());
                getLogos->setEnabled(SiteLogos::canFetchForVault(tabs->currentDatabaseWidget()));
            });
            QObject::connect(getLogos, &QAction::triggered, tabs, [tabs] {
                SiteLogos::backfillVault(tabs->currentDatabaseWidget());
            });
#endif
            overflowMenu->addMenu(vaultMenu);

            addIfPresent(overflowMenu, recordAction(command(window, "actionPasskeys")));

            QMenu* sshMenu = nullptr;
            QList<QAction*> sshActions;
            for (const char* name : {"actionEntryAddToAgent", "actionEntryRemoveFromAgent", "actionClearSSHAgent"}) {
                if (auto* action = recordAction(command(window, name))) {
                    sshActions.append(action);
                }
            }
            if (!sshActions.isEmpty()) {
                sshMenu = new QMenu(Text::tr("SSH agent"), overflowMenu);
                sshMenu->setObjectName(QStringLiteral("qaflMoreSshAgentMenu"));
                sshMenu->setIcon(icons()->icon(QStringLiteral("utilities-terminal")));
                for (auto* action : sshActions) {
                    sshMenu->addAction(action);
                }
                overflowMenu->addMenu(sshMenu);
                const auto syncSshVisibility = [sshMenu, sshActions] {
                    const bool anyVisible = std::any_of(sshActions.cbegin(), sshActions.cend(), [](const QAction* a) {
                        return a && a->isVisible();
                    });
                    sshMenu->menuAction()->setVisible(anyVisible);
                };
                for (auto* action : sshActions) {
                    QObject::connect(action, &QAction::changed, sshMenu, syncSshVisibility);
                }
                syncSshVisibility();
            }

            overflowMenu->addSeparator();
            auto* viewMenu = recordMenu(findMenu("menuView"));
            auto* entriesMenu = recordMenu(findMenu("menuEntries"));
            auto* groupsMenu = recordMenu(findMenu("menuGroups"));
            addMenuIfPresent(overflowMenu, viewMenu, "list");
            addMenuIfPresent(overflowMenu, entriesMenu, "entry-edit");
            addMenuIfPresent(overflowMenu, groupsMenu, "group-edit");
            auto* helpMenu = recordMenu(findMenu("menuHelp"));
            addMenuIfPresent(overflowMenu, helpMenu, "system-help");

            // Safety check is available in Help and the sidebar.
            recordAction(command(window, "actionWatchtower"));
            // Record the top-level actions before collecting unplaced Vault commands.
            auto* lockCurrent = recordAction(command(window, "actionLockDatabase"));
            auto* lockAll = recordAction(command(window, "actionLockAllDatabases"));
            auto* closeVault = recordAction(command(window, "actionDatabaseClose"));
            auto* quit = recordAction(command(window, "actionQuit"));

            if (auto* menuFile = findMenu("menuFile")) {
                for (auto* action : menuFile->actions()) {
                    if (!action->isSeparator() && !placed.contains(action)) {
                        vaultMenu->addAction(action);
                        placed.insert(action);
                    }
                }
            }
            QMenu* toolsMenu = nullptr;
            if (auto* upstreamTools = findMenu("menuTools")) {
                for (auto* action : upstreamTools->actions()) {
                    if (!action->isSeparator() && !placed.contains(action)) {
                        if (!toolsMenu) {
                            toolsMenu = new QMenu(Text::tr("Tools"), overflowMenu);
                            toolsMenu->setObjectName(QStringLiteral("qaflMoreToolsMenu"));
                            toolsMenu->setIcon(icons()->icon(QStringLiteral("hammer-wrench")));
                            overflowMenu->addMenu(toolsMenu);
                        }
                        toolsMenu->addAction(action);
                        placed.insert(action);
                    }
                }
            }

            menu->addMenu(overflowMenu);

            menu->addSeparator();

            addIfPresent(menu, lockCurrent);
            addIfPresent(menu, lockAll);
            addIfPresent(menu, closeVault);
            if (quit) {
                quit->setText(QCoreApplication::translate("MainWindow", "Quit Qafl"));
            }
            addIfPresent(menu, quit);

            new MoreMenuSync(
                menu,
                [newItemMenu = QPointer<QMenu>(newItemMenu), importMenu = QPointer<QMenu>(importMenu), overflowMenu = QPointer<QMenu>(overflowMenu), vaultMenu = QPointer<QMenu>(vaultMenu), sshMenu = QPointer<QMenu>(sshMenu), toolsMenu = QPointer<QMenu>(toolsMenu), focusMode = QPointer<QAction>(focusMode), quit = QPointer<QAction>(quit)
#ifdef KPXC_FEATURE_NETWORK
                 , openFromCloud = QPointer<QAction>(openFromCloud)
#endif
                ] {
                    if (newItemMenu) {
                        newItemMenu->setTitle(Text::tr("New item"));
                    }
                    if (importMenu) {
                        importMenu->setTitle(Text::tr("Import"));
                    }
                    if (overflowMenu) {
                        overflowMenu->setTitle(Text::tr("Power tools"));
                    }
                    if (vaultMenu) {
                        vaultMenu->setTitle(Text::tr("Vault"));
                    }
                    if (sshMenu) {
                        sshMenu->setTitle(Text::tr("SSH agent"));
                    }
                    if (toolsMenu) {
                        toolsMenu->setTitle(Text::tr("Tools"));
                    }
                    if (focusMode) {
                        focusMode->setText(Text::tr("Focus mode"));
                    }
                    if (quit) {
                        quit->setText(QCoreApplication::translate("MainWindow", "Quit Qafl"));
                    }
#ifdef KPXC_FEATURE_NETWORK
                    if (openFromCloud) {
                        openFromCloud->setText(Text::tr("Open from cloud…"));
                    }
#endif
                },
                [newItemMenu = QPointer<QMenu>(newItemMenu), importMenu = QPointer<QMenu>(importMenu), exportMenu = QPointer<QMenu>(exportMenu), helpMenu = QPointer<QMenu>(helpMenu), overflowMenu = QPointer<QMenu>(overflowMenu), vaultMenu = QPointer<QMenu>(vaultMenu), recentMenu = QPointer<QMenu>(recentMenu), remoteSyncMenu = QPointer<QMenu>(remoteSyncMenu), sshMenu = QPointer<QMenu>(sshMenu), viewMenu = QPointer<QMenu>(viewMenu), entriesMenu = QPointer<QMenu>(entriesMenu), groupsMenu = QPointer<QMenu>(groupsMenu), toolsMenu = QPointer<QMenu>(toolsMenu), focusMode = QPointer<QAction>(focusMode), restoreBackupCopy = QPointer<QAction>(restoreBackupCopy)
#ifdef KPXC_FEATURE_NETWORK
                 , getLogos = QPointer<QAction>(getLogos)
                 , openFromCloud = QPointer<QAction>(openFromCloud)
#endif
                ] {
                    if (newItemMenu) {
                        newItemMenu->setIcon(icons()->icon(QStringLiteral("entry-new")));
                    }
                    if (importMenu) {
                        importMenu->setIcon(icons()->icon(QStringLiteral("document-import")));
                    }
                    if (exportMenu) {
                        exportMenu->setIcon(icons()->icon(QStringLiteral("document-export")));
                    }
                    if (restoreBackupCopy) {
                        restoreBackupCopy->setIcon(icons()->icon(QStringLiteral("entry-restore")));
                    }
#ifdef KPXC_FEATURE_NETWORK
                    if (getLogos) {
                        getLogos->setIcon(icons()->icon(QStringLiteral("favicon-download")));
                    }
                    if (openFromCloud) {
                        openFromCloud->setIcon(IconTheme::outlineIcon(QStringLiteral("cloud")));
                    }
#endif
                    if (helpMenu) {
                        helpMenu->setIcon(icons()->icon(QStringLiteral("system-help")));
                    }
                    if (overflowMenu) {
                        overflowMenu->setIcon(icons()->icon(QStringLiteral("hammer-wrench")));
                    }
                    if (focusMode) {
                        focusMode->setIcon(icons()->icon(QStringLiteral("panel-left")));
                    }
                    if (vaultMenu) {
                        vaultMenu->setIcon(icons()->icon(QStringLiteral("database-settings")));
                    }
                    if (recentMenu) {
                        recentMenu->setIcon(icons()->icon(QStringLiteral("document-open-recent")));
                    }
                    if (remoteSyncMenu) {
                        remoteSyncMenu->setIcon(icons()->icon(QStringLiteral("remote-sync")));
                    }
                    if (sshMenu) {
                        sshMenu->setIcon(icons()->icon(QStringLiteral("utilities-terminal")));
                    }
                    if (viewMenu) {
                        viewMenu->setIcon(icons()->icon(QStringLiteral("list")));
                    }
                    if (entriesMenu) {
                        entriesMenu->setIcon(icons()->icon(QStringLiteral("entry-edit")));
                    }
                    if (groupsMenu) {
                        groupsMenu->setIcon(icons()->icon(QStringLiteral("group-edit")));
                    }
                    if (toolsMenu) {
                        toolsMenu->setIcon(icons()->icon(QStringLiteral("hammer-wrench")));
                    }
                });
        }
    } // namespace

    void install(MainWindow* window, DatabaseTabWidget* tabs)
    {
        Menus::install(window, tabs);
        Shortcuts::install(window);
#ifdef KPXC_FEATURE_BROWSER
        EnrollTotp::install(); // QAFL-HOOK: browser TOTP enrollment IPC
#endif
        auto* toolbar = window->findChild<QToolBar*>(QStringLiteral("toolBar"));
        auto* search = toolbar->findChild<SearchWidget*>();
        toolbar->setFixedHeight(TopBarHeight);
        toolbar->setIconSize({TopBarIconSize, TopBarIconSize});
        toolbar->setContentsMargins(14, 1, 14, 1);
        if (auto* toolbarLayout = toolbar->layout()) {
            toolbarLayout->setSpacing(12);
        }

        QAction* searchItem = nullptr;
        for (auto* action : toolbar->actions()) {
            if (toolbar->widgetForAction(action) == search) {
                searchItem = action;
            } else {
                if (!action->isSeparator()) {
                    // Preserve their window shortcut association when removing their toolbar buttons.
                    window->addAction(action);
                }
                toolbar->removeAction(action);
            }
        }

        class ToolbarSpacer final : public QWidget
        {
        public:
            explicit ToolbarSpacer(QWidget* parent)
                : QWidget(parent)
            {
                setObjectName(QStringLiteral("qaflToolbarSpacer"));
                setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
                setAttribute(Qt::WA_TransparentForMouseEvents);
            }

            QSize sizeHint() const override
            {
                return {1, 1};
            }
        };

        auto* switcher = new VaultSwitcherButton(toolbar);
        installVaultSwitcher(window, tabs, switcher);
        toolbar->insertWidget(searchItem, switcher);
        installSearch(tabs, search);
        auto* toolbarSpacer = new ToolbarSpacer(toolbar);
        auto* spacerItem = toolbar->addWidget(toolbarSpacer);
        new SearchVisibility(tabs, toolbar, searchItem, spacerItem, window->findChild<QWidget*>(QStringLiteral("qaflCommandPalette")));

        auto* add = new NewItemButton(toolbar);
        auto* newEntry = command(window, "actionEntryNew");
        add->bind(newEntry);
        auto* addItem = toolbar->addWidget(add);
        add->setIconSize({NewItemIconSize, NewItemIconSize});
        NewItem::install(add, newEntry, command(window, "actionImport"));

        auto* themeSwitcher = new ThemeSwitcher(toolbar);
        toolbar->addWidget(themeSwitcher);

        auto* lock = toolbarButton(toolbar, "qaflLock", Text::tr("Lock"));
        lock->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        lock->setFixedHeight(Metrics::buttonHeight());
        lock->setMinimumWidth(0);
        lock->setMaximumWidth(QWIDGETSIZE_MAX);
        bindButton(lock, command(window, "actionLockDatabase"), Text::tr("Lock"), true);
        auto* lockItem = toolbar->addWidget(lock);
        lock->setIconSize({TopBarIconSize, TopBarIconSize});

        auto* pill = toolbarButton(toolbar, "qaflLockCountdown", Text::tr("Lock vault"));
        pill->setToolButtonStyle(Qt::ToolButtonTextOnly);
        pill->setToolTip(Text::tr("Lock vault now"));
        pill->setFixedHeight(Metrics::buttonHeight());
        auto* pillItem = toolbar->addWidget(pill);
        auto* lockAction = command(window, "actionLockDatabase");
        QObject::connect(pill, &QToolButton::clicked, lockAction, &QAction::trigger);
        auto* inactivity = window->findChild<InactivityTimer*>();
        const QPointer<QTimer> idleTimer = inactivity ? inactivity->findChild<QTimer*>() : nullptr;
        auto* countdownUpdate = new QTimer(pill);
        const auto updateCountdown = [tabs, addItem, lockItem, pill, pillItem, idleTimer, lockAction, countdownUpdate] {
            const auto* vault = tabs->currentDatabaseWidget();
            const bool unlocked = isActive() && vault && !vault->isLocked();
            addItem->setVisible(unlocked);
            lockItem->setVisible(unlocked);
            const int remaining = idleTimer ? idleTimer->remainingTime() : -1;
            const bool idleLockEnabled = config()->get(Config::Security_LockDatabaseIdle).toBool();
            const bool show = unlocked && remaining >= 0 && idleLockEnabled;
            if (show) {
                const int minutes = countdownMinutes(remaining);
                const auto label = minutes ? Text::tr("%1m").arg(minutes) : Text::tr("< 1m");
                const auto description = formatLockCountdown(remaining);
                if (pill->text() != label || pill->accessibleName() != description) {
                    pill->setText(label);
                    pill->setToolTip(description);
                    pill->setAccessibleName(description);
                }
                pill->setEnabled(lockAction->isEnabled());
            }
            pillItem->setVisible(show);
            // State-driven refresh cadence: 0 Hz when locked/disabled, 5s when >=2m left, 1s when <2m.
            if (!unlocked || !idleLockEnabled || !idleTimer) {
                if (countdownUpdate->isActive()) {
                    countdownUpdate->stop();
                }
            } else {
                const int desiredInterval = (remaining >= 0 && remaining < 120000) ? 1000 : 5000;
                if (!countdownUpdate->isActive() || countdownUpdate->interval() != desiredInterval) {
                    countdownUpdate->start(desiredInterval);
                }
            }
        };
        QObject::connect(countdownUpdate, &QTimer::timeout, pill, updateCountdown);
        QObject::connect(tabs, &DatabaseTabWidget::activeDatabaseChanged, pill, updateCountdown);
        QObject::connect(tabs, &DatabaseTabWidget::databaseLocked, pill, updateCountdown);
        QObject::connect(tabs, &DatabaseTabWidget::databaseUnlocked, pill, updateCountdown);
        QObject::connect(config(), &Config::changed, pill, [updateCountdown](Config::ConfigKey key) {
            if (key == Config::Security_LockDatabaseIdle || key == Config::Security_LockDatabaseIdleSeconds) {
                updateCountdown();
            }
        });
        QObject::connect(tabs, &QTabWidget::tabCloseRequested, pill, [pill, updateCountdown](int) {
            QTimer::singleShot(0, pill, updateCountdown);
        });
        QObject::connect(lockAction, &QAction::changed, pill, updateCountdown);
        updateCountdown();

        auto* focusMode = new QAction(Text::tr("Focus mode"), window);
        focusMode->setObjectName(QStringLiteral("qaflFocusMode"));
        focusMode->setCheckable(true);
        focusMode->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_F));
        focusMode->setShortcutContext(Qt::WindowShortcut);
        focusMode->setIcon(icons()->icon(QStringLiteral("panel-left")));
        window->addAction(focusMode);

        auto* scanQrAction = new QAction(Text::tr("Scan 2FA QR code…"), window);
        scanQrAction->setObjectName(QStringLiteral("qaflActionScanQr"));
        scanQrAction->setIcon(icons()->icon(QStringLiteral("qrcode")));
        installThemeRefresh(window, [scanQrAction = QPointer<QAction>(scanQrAction)] {
            if (scanQrAction) {
                scanQrAction->setIcon(icons()->icon(QStringLiteral("qrcode")));
            }
        });
        window->addAction(scanQrAction);
        QObject::connect(scanQrAction, &QAction::triggered, window, [window, tabs, scanQrAction] {
            const QPointer<QLineEdit> otpTarget =
                qobject_cast<QLineEdit*>(scanQrAction->property("qaflOtpTarget").value<QObject*>());
            scanQrAction->setProperty("qaflOtpTarget", QVariant());

            const auto applyPayload = [window, tabs, otpTarget](const QString& payload) {
                if (payload.trimmed().isEmpty()) {
                    return;
                }
                if (otpTarget) {
                    otpTarget->setText(payload);
                    emit otpTarget->textEdited(payload);
                    Motion::showToast(window, Text::tr("2FA QR code scanned"));
                    return;
                }
#ifdef KPXC_FEATURE_BROWSER
                if (auto* current = tabs->currentDatabaseWidget(); current && !current->isLocked()) {
                    if (EnrollTotp::enrollFromUri(window, current, payload)) {
                        Motion::showToast(window, Text::tr("2FA verification code saved"));
                    }
                }
#else
                Q_UNUSED(tabs)
                Motion::showToast(window, Text::tr("2FA QR code decoded"));
#endif
            };

            QMenu qrMenu(window);
            qrMenu.setObjectName(QStringLiteral("qaflQrScanMenu"));
            const bool canDecode = QrScanner::isDecoderAvailable();
            auto* screenAct = qrMenu.addAction(icons()->icon(QStringLiteral("monitor")),
                                               Text::tr("Scan QR from screen"));
            auto* clipAct = qrMenu.addAction(icons()->icon(QStringLiteral("clipboard-text")),
                                             Text::tr("Read QR from clipboard"));
            auto* fileAct = qrMenu.addAction(icons()->icon(QStringLiteral("document-open")),
                                             Text::tr("Import QR image…"));
            screenAct->setEnabled(canDecode);
            clipAct->setEnabled(canDecode);
            fileAct->setEnabled(canDecode);

            QAction* chosen = qrMenu.exec(QCursor::pos());
            if (!chosen) {
                return;
            }
            if (chosen == screenAct) {
                auto* overlay = new QrScanner::ScreenSnipOverlay();
                QObject::connect(overlay, &QrScanner::ScreenSnipOverlay::qrDecoded, window,
                                 [overlay, applyPayload](const QString& payload) {
                                     applyPayload(payload);
                                     overlay->deleteLater();
                                 });
                QObject::connect(overlay, &QrScanner::ScreenSnipOverlay::scanFailed, window,
                                 [window, overlay](const QString& err) {
                                     Motion::showToast(window, err);
                                     overlay->deleteLater();
                                 });
                QObject::connect(overlay, &QrScanner::ScreenSnipOverlay::canceled, overlay, &QObject::deleteLater);
                overlay->startCapture();
            } else if (chosen == clipAct) {
                const auto res = QrScanner::scanFromClipboard();
                if (res.ok) {
                    applyPayload(res.payload);
                } else if (!res.error.isEmpty()) {
                    Motion::showToast(window, res.error);
                }
            } else if (chosen == fileAct) {
                const auto res = QrScanner::scanFromFile(window);
                if (res.ok) {
                    applyPayload(res.payload);
                } else if (!res.error.isEmpty()) {
                    Motion::showToast(window, res.error);
                }
            }
        });
        const auto applyFocusToVault = [focusMode](DatabaseWidget* db) {
            if (!db) {
                return;
            }
            if (auto* sidebar = sidebarFor(db); sidebar && sidebar->parentWidget()) {
                sidebar->parentWidget()->setVisible(!focusMode->isChecked() && !config()->get(Config::GUI_HideGroupPanel).toBool());
            }
        };
        QObject::connect(focusMode, &QAction::toggled, window, [tabs, applyFocusToVault](bool) {
            for (int index = 0; index < tabs->count(); ++index) {
                applyFocusToVault(tabs->databaseWidgetFromIndex(index));
            }
        });
        if (auto* showPanelAction = command(window, "actionShowGroupPanel")) {
            QObject::connect(showPanelAction, &QAction::toggled, focusMode, [focusMode](bool) {
                if (focusMode->isChecked()) {
                    const QSignalBlocker blocker(focusMode);
                    focusMode->setChecked(false);
                }
            });
        }

        auto* more = toolbarButton(toolbar, "qaflMore", Text::tr("More"));
        more->setToolButtonStyle(Qt::ToolButtonIconOnly);
        more->setFixedSize(ButtonHeight, ButtonHeight);
        const auto updateMoreIcon = [more] {
            QIcon icon = icons()->icon(QStringLiteral("ellipsis"));
            more->setIcon(icon.isNull() ? QIcon(new EllipsisIconEngine()) : icon);
        };
        updateMoreIcon();
        installThemeRefresh(more, updateMoreIcon);
        more->setAccessibleName(Text::tr("More"));
        more->setToolTip(Text::tr("More"));
        installMore(window, tabs, more);
        toolbar->addWidget(more);
        more->setIconSize({TopBarIconSize, TopBarIconSize});
        const auto focusOrder = toolbarFocusOrder(window);
        for (qsizetype i = 1; i < focusOrder.size(); ++i) {
            QWidget::setTabOrder(focusOrder[i - 1], focusOrder[i]);
        }

        auto* tabBar = tabs->findChild<QTabBar*>(QString{}, Qt::FindDirectChildrenOnly);
        auto* separator = window->findChild<QWidget*>(QStringLiteral("toolbarSeparator"));
        const auto hideTabBar = [tabs, tabBar, separator] {
            if (tabBar) {
                tabBar->hide();
            }
            tabs->setFocusProxy(nullptr);
            tabs->setFocusPolicy(Qt::NoFocus);
            if (separator && tabs->count() > 0) {
                separator->setVisible(true);
            }
        };
        QObject::connect(tabs, &DatabaseTabWidget::tabVisibilityChanged, tabs, hideTabBar);
        hideTabBar();
        auto* safety = command(window, "actionWatchtower");
        auto* settingsAction = command(window, "actionSettings");
        auto* autoTypeAction = command(window, "actionEntryAutoType");
        auto* searchEdit = search ? search->findChild<QLineEdit*>(QStringLiteral("searchEdit")) : nullptr;
        const auto addSidebar = [tabs, safety, settingsAction, autoTypeAction, searchEdit, applyFocusToVault](DatabaseWidget* database) {
            new Sidebar(database, tabs, safety, settingsAction, autoTypeAction, searchEdit);
            applyFocusToVault(database);
        };
        QObject::connect(tabs, &DatabaseTabWidget::databaseOpened, tabs, addSidebar);
        for (int index = 0; index < tabs->count(); ++index) {
            addSidebar(tabs->databaseWidgetFromIndex(index));
        }

        if (auto* sb = window->statusBar()) {
            sb->setVisible(!isActive());
            installThemeRefresh(sb, [sb] { sb->setVisible(!isActive()); });
        }

#ifndef Q_OS_MACOS
        // Hide the legacy menubar once on first launch without forcing a synchronous config()->sync() disk flush.
        if (!config()->isManaged(Config::GUI_HideMenubar) && !config()->get(Config::GUI_HideMenubar).toBool()) {
            QSettings preferences(config()->getFileName(), QSettings::IniFormat);
            if (!preferences.contains(QStringLiteral("GUI/HideMenubar"))) {
                if (auto* showMenubar = command(window, "actionShowMenubar")) {
                    showMenubar->setChecked(false);
                }
            }
        }
#endif
    }

    bool moveFocus(MainWindow* window, DatabaseWidget* database, bool next)
    {
        const auto order = toolbarFocusOrder(window);
        auto* focused = QApplication::focusWidget();
        const auto index = order.indexOf(focused);
        if (index < 0 && (!focused || !database->isAncestorOf(focused))) {
            return false;
        }

        const int step = next ? 1 : -1;
        const auto reason = next ? Qt::TabFocusReason : Qt::BacktabFocusReason;
        auto i = index >= 0 ? index + step : (next ? 0 : order.size() - 1);
        for (; i >= 0 && i < order.size(); i += step) {
            auto* control = order[i];
            if (control->isVisible() && control->isEnabled()) {
                control->setFocus(reason);
                return true;
            }
        }
        if (index >= 0) {
            database->setFocus(reason);
            return true;
        }
        return false;
    }

    void insertSidebarInFocusOrder(QList<QWidget*>& sequence, QWidget* groupView)
    {
        // Sidebar is a local QWidget subclass with no Qt meta-object of its own.
        if (auto* sidebar = dynamic_cast<Sidebar*>(groupView->parentWidget())) {
            sidebar->insertFocusOrder(sequence);
        }
    }

    bool isHomeVisible(const DatabaseWidget* database)
    {
        const auto* sidebar = sidebarFor(database);
        return sidebar && sidebar->isHomeVisible();
    }

    void hideHome(DatabaseWidget* database)
    {
        if (auto* sidebar = sidebarFor(database)) {
            sidebar->hideHome();
        }
    }

    void showSafety(DatabaseWidget* database)
    {
        if (isActive()) {
            if (auto* sidebar = sidebarFor(database)) {
                sidebar->showSafety();
            }
        }
    }

    bool restoreSidebarSearch(DatabaseWidget* database)
    {
        if (auto* sidebar = sidebarFor(database); sidebar && sidebar->restoreSidebarSearch()) {
            return true;
        }
        return Layout::isSidebarQuery(database->getCurrentSearch());
    }

    QString sidebarSearchTitle(const QString& query)
    {
        if (query == u"*") {
            return Text::tr("All items");
        }
        if (Layout::isFavoritesQuery(query)) {
            return Text::tr("Favorites");
        }
        const auto* type = Layout::typeFromQuery(query);
        return type ? NewItem::typeName(*type) : QString();
    }

    void refreshCategoriesNow(DatabaseWidget* database)
    {
        if (auto* sidebar = sidebarFor(database)) {
            sidebar->refreshCategoriesNow();
        }
    }

    QString formatLockCountdown(int remainingMs)
    {
        const int minutes = countdownMinutes(remainingMs);
        return minutes ? Text::tr("Locks in %n min", nullptr, minutes) : Text::tr("Locks in under a minute");
    }

    void setCloudSyncStatus(DatabaseWidget* database, const QString& subtitle, int statusKind)
    {
        if (!database || QCoreApplication::closingDown()) {
            return;
        }
        database->setProperty("qaflCloudSyncSubtitle", subtitle);
        database->setProperty("qaflCloudSyncKind", statusKind);
        if (auto* top = database->window(); top && top != database) {
            if (auto* switcher = top->findChild<QToolButton*>(QStringLiteral("qaflVaultSwitcher"))) {
                // Trigger a lightweight vault-label refresh if this database is active.
                if (auto* tabs = top->findChild<DatabaseTabWidget*>()) {
                    if (tabs->currentDatabaseWidget() == database) {
                        emit tabs->tabNameChanged();
                    }
                }
                switcher->update();
            }
        }
    }

    void setBrowserHubWidget(DatabaseWidget* database, QWidget* hubWidget)
    {
        if (auto* sidebar = sidebarFor(database)) {
            sidebar->setBrowserHubWidget(hubWidget);
        }
    }

    void showBrowserHub(DatabaseWidget* database)
    {
        if (isActive()) {
            if (auto* sidebar = sidebarFor(database)) {
                sidebar->showBrowserHub();
            }
        }
    }
} // namespace Qafl::Shell
