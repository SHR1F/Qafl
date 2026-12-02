/*
 * Copyright (C) 2026 Qafl contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "QaflShell.h"
#include "QaflMenus.h"

#include "QaflIcons.h"
#include "QaflLayout.h"
#include "QaflNewItem.h"
#include "QaflEdit.h"
#include "QaflPalette.h"
#include "QaflType.h"
#include "core/Config.h"
#include "core/Database.h"
#include "core/Metadata.h"
#include "core/Tools.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/Icons.h"
#include "gui/MainWindow.h"
#include "gui/SearchWidget.h"
#include "gui/group/GroupModel.h"
#include "gui/group/GroupView.h"
#include "gui/tag/TagModel.h"
#include "gui/tag/TagView.h"

#include <QAction>
#include <QActionGroup>
#include <QCoreApplication>
#include <QEvent>
#include <QFileInfo>
#include <QFocusEvent>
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
#include <QPointer>
#include <QSet>
#include <QSettings>
#include <QSplitter>
#include <QStyledItemDelegate>
#include <QTabBar>
#include <QToolBar>
#include <QToolButton>

#include <algorithm>
#include <functional>

namespace Qafl::Shell
{
    namespace
    {
        constexpr int SidebarWidth = 220;
        constexpr int RowHeight = 36;
        constexpr int TopBarHeight = 52;
        constexpr int SearchHeight = 34;
        constexpr int SearchWidth = 620;
        constexpr int ButtonHeight = 32;
        constexpr int TopBarIconSize = 18;
        constexpr int NewItemIconSize = 14;
        constexpr int NewItemIconGap = 6;
        constexpr int NewItemHorizontalPadding = 12;

        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::Shell)
        };

        enum class BuiltInSearch { AllItems, Favorites };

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
                    painter.setPen(QPen(QColor(colors.accentOn), 2.0));
                } else if (!isEnabled()) {
                    painter.setPen(QPen(QColor(colors.borderSubtle), 1.0));
                } else {
                    painter.setPen(Qt::NoPen);
                }
                painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 8.0, 8.0);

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
            explicit VaultSwitcherButton(QWidget* parent)
                : QToolButton(parent)
            {
                setObjectName(QStringLiteral("qaflVaultSwitcher"));
                setFocusPolicy(Qt::StrongFocus);
                setFixedSize(SidebarWidth, RowHeight);
                setIconSize({28, 28});
                setPopupMode(QToolButton::InstantPopup);
                setIcon(icons()->applicationIcon());
                Type::apply(this, Type::bodyStrong);
            }

            void setVaultLabel(const QString& name)
            {
                m_vaultLabel = name;
                setText(name);
                update();
            }

        protected:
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

                const QRectF frame = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
                const bool active = isDown() || (menu() && menu()->isVisible());
                painter.setBrush(active || underMouse() ? QColor(colors.bgControlHover) : Qt::transparent);
                painter.setPen(hasFocus() ? QPen(QColor(colors.accent), 1.5) : QPen(Qt::NoPen));
                painter.drawRoundedRect(frame, 9, 9);

                const QRect crestRect = visual(QRect(6, (height() - 28) / 2, 28, 28));
                icon().paint(&painter, crestRect, Qt::AlignCenter, isEnabled() ? QIcon::Normal : QIcon::Disabled);

                constexpr int TextStart = 42;
                constexpr int ChevronGap = 8;
                constexpr int ChevronWidth = 8;
                constexpr int TrailingPad = 6;
                const int maxTextWidth = qMax(0, width() - TextStart - ChevronGap - ChevronWidth - TrailingPad);
                painter.setFont(Type::bodyStrong());
                const QString elided = painter.fontMetrics().elidedText(m_vaultLabel, Qt::ElideRight, maxTextWidth);
                const int textWidth = qMin(maxTextWidth, painter.fontMetrics().horizontalAdvance(elided));
                const QRect textRect = visual(QRect(TextStart, 0, maxTextWidth, height()));
                painter.setPen(QColor(isEnabled() ? colors.textPrimary : colors.textDisabled));
                painter.drawText(textRect,
                                 QStyle::visualAlignment(layoutDirection(), Qt::AlignLeading | Qt::AlignVCenter),
                                 elided);

                const QPointF chevronCenter =
                    QRectF(visual(QRect(TextStart + textWidth + ChevronGap, 0, ChevronWidth, height()))).center();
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
                setFixedHeight(RowHeight);
                setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
                Type::apply(this, Type::body);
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
                QToolButton::keyPressEvent(event);
            }

            void paintEvent(QPaintEvent*) override
            {
                const auto colors = current();
                const auto pill = rect().adjusted(4, 1, -4, -1);
                const auto visual = [this](const QRect& bounds) {
                    return QStyle::visualRect(layoutDirection(), rect(), bounds);
                };
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                painter.setPen(hasFocus() ? QPen(QColor(colors.accent), 1.5) : QPen(Qt::NoPen));
                painter.setBrush(isChecked() ? QColor(colors.accentSubtle)
                                             : underMouse() ? QColor(colors.bgControlHover) : Qt::transparent);
                painter.drawRoundedRect(pill, 8, 8);
                if (isChecked()) {
                    painter.setPen(Qt::NoPen);
                    painter.setBrush(QColor(colors.accent));
                    painter.drawRoundedRect(visual(QRect(4, 9, 3, 18)), 1.5, 1.5);
                }

                const QRect iconRect = visual(QRect(13, 9, 18, 18));
                if (isEnabled() && isChecked()) {
                    QPixmap pm = icon().pixmap(QSize(18, 18), devicePixelRatioF(), QIcon::Normal);
                    if (!pm.isNull()) {
                        QImage tinted = pm.toImage().convertToFormat(QImage::Format_ARGB32_Premultiplied);
                        {
                            QPainter tp(&tinted);
                            tp.setCompositionMode(QPainter::CompositionMode_SourceIn);
                            tp.fillRect(tinted.rect(), QColor(colors.accentSubtleText));
                        }
                        QPixmap colored = QPixmap::fromImage(tinted);
                        colored.setDevicePixelRatio(pm.devicePixelRatio());
                        painter.drawPixmap(iconRect, colored);
                    }
                } else {
                    icon().paint(&painter, iconRect, Qt::AlignCenter, isEnabled() ? QIcon::Normal : QIcon::Disabled);
                }

                painter.setFont(isChecked() ? Type::bodyStrong() : Type::body());
                painter.setPen(QColor(!isEnabled() ? colors.textDisabled
                                                   : isChecked() ? colors.accentSubtleText : colors.textPrimary));
                const auto label = visual(rect().adjusted(40, 0, -12, 0));
                painter.drawText(label,
                                 QStyle::visualAlignment(layoutDirection(), Qt::AlignLeading | Qt::AlignVCenter),
                                 painter.fontMetrics().elidedText(text(), Qt::ElideRight, label.width()));
            }
        };

        class FolderDelegate final : public QStyledItemDelegate
        {
        public:
            using QStyledItemDelegate::QStyledItemDelegate;

            QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
            {
                auto size = QStyledItemDelegate::sizeHint(option, index);
                size.setHeight(RowHeight);
                return size;
            }

        protected:
            void initStyleOption(QStyleOptionViewItem* option, const QModelIndex& index) const override
            {
                QStyledItemDelegate::initStyleOption(option, index);
                if (option->widget && option->widget->property("qaflShellSuppressSelection").toBool()) {
                    option->state &= ~QStyle::State_Selected;
                }
                if (option->state & QStyle::State_Selected) {
                    option->font = Type::bodyStrong();
                    const QColor text(current().accentSubtleText);
                    option->palette.setColor(QPalette::All, QPalette::HighlightedText, text);
                    option->palette.setColor(QPalette::All, QPalette::Text, text);
                } else {
                    option->font = Type::body();
                }
            }
        };

        class Sidebar final : public QWidget
        {
        public:
            Sidebar(DatabaseWidget* database, QAction* safetyCheck)
                : m_database(database)
                , m_groups(database->groupView())
                , m_tags(database->findChild<TagView*>(QStringLiteral("tagView")))
                , m_tagsHeader(database->findChild<QAbstractButton*>(QStringLiteral("qaflTagsHeader")))
                , m_all(new SidebarButton("qaflAllItems", Text::tr("All items"), icons()->icon("list"), this))
                , m_favorites(new SidebarButton("qaflFavorites", Text::tr("Favorites"), IconTheme::favoriteStar(false), this))
                , m_safety(new SidebarButton("qaflSafetyCheck", Text::tr("Safety check"), icons()->icon("shield-alert"), this))
                , m_recycle(new SidebarButton("qaflRecycleBin", Text::tr("Recycle bin"), icons()->icon("trash"), this))
            {
                auto* splitter = qobject_cast<QSplitter*>(m_groups->parentWidget());
                splitter->replaceWidget(0, this);
                splitter->setFixedWidth(SidebarWidth);
                splitter->setCollapsible(0, false);

                auto* folders = new QLabel(Text::tr("Folders"), this);
                folders->setObjectName(QStringLiteral("qaflFoldersHeader"));
                folders->setProperty("qaflSecondary", true);
                folders->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                folders->setContentsMargins(12, 8, 12, 0);
                folders->setFixedHeight(RowHeight);
                Type::apply(folders, Type::subtitle);
                m_groups->setProperty("qaflShellFolders", true);
                m_groups->setIndentation(24);
                m_groups->setItemDelegate(new FolderDelegate(m_groups));
                if (m_tagsHeader) {
                    const QString tagsTitle = Text::tr("Tags and searches");
                    m_tagsHeader->setText(tagsTitle);
                    m_tagsHeader->setAccessibleName(tagsTitle);
                }

                auto* layout = new QVBoxLayout(this);
                layout->setContentsMargins(0, 4, 0, 0);
                layout->setSpacing(0);
                layout->addWidget(m_all);
                layout->addWidget(m_favorites);
                layout->addWidget(m_safety);
                layout->addWidget(folders);
                layout->addWidget(m_groups, 1);
                layout->addWidget(m_recycle);
                m_groups->show();

                connect(m_all, &QToolButton::clicked, this, [this] { activateSearch(BuiltInSearch::AllItems); });
                connect(m_favorites, &QToolButton::clicked, this, [this] { activateSearch(BuiltInSearch::Favorites); });
                bindButton(m_safety, safetyCheck, m_safety->text());
                connect(m_recycle, &QToolButton::clicked, this, [this] {
                    if (auto* bin = recycleBin(); bin && Edit::allowLeaving(m_database)) {
                        m_database->endSearch();
                        m_groups->setCurrentGroup(bin);
                    }
                });
                connect(m_groups, &QAbstractItemView::clicked, this, [this](const QModelIndex& clicked) {
                    if (clicked == m_groups->currentIndex() && m_database->isSearchActive()
                        && !config()->get(Config::SearchLimitGroup).toBool()) {
                        m_database->endSearch();
                    }
                });

                connect(database, &DatabaseWidget::searchModeActivated, this, &Sidebar::refresh);
                // listModeActivated is emitted before the current search text is cleared.
                connect(database, &DatabaseWidget::listModeActivated, this, &Sidebar::refresh, Qt::QueuedConnection);
                connect(database, &DatabaseWidget::groupChanged, this, &Sidebar::refresh);
                connect(database, &DatabaseWidget::databaseModified, this, &Sidebar::refresh);
                connect(database, &DatabaseWidget::databaseReplaced, this, &Sidebar::refresh);
                connect(database, &DatabaseWidget::databaseUnlocked, this, &Sidebar::refresh);
                connect(database, &DatabaseWidget::currentModeChanged, this, &Sidebar::refresh);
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
                if (m_tags && m_tags->model()) {
                    connect(m_tags->model(), &QAbstractItemModel::modelReset, this, &Sidebar::syncHiddenTagRows);
                    connect(m_tags->model(), &QAbstractItemModel::rowsInserted, this, &Sidebar::syncHiddenTagRows);
                    connect(m_tags->model(), &QAbstractItemModel::rowsRemoved, this, &Sidebar::syncHiddenTagRows);
                }
                refresh();
            }

            void insertFocusOrder(QList<QWidget*>& sequence)
            {
                const int groupIndex = sequence.indexOf(m_groups);
                if (groupIndex < 0) {
                    return;
                }
                sequence.insert(groupIndex, m_all);
                sequence.insert(groupIndex + 1, m_favorites);
                sequence.insert(groupIndex + 2, m_safety);
                sequence.insert(groupIndex + 4, m_recycle);
            }

        protected:
            void changeEvent(QEvent* event) override
            {
                QWidget::changeEvent(event);
                if (event->type() == QEvent::StyleChange || event->type() == QEvent::ThemeChange) {
                    m_favorites->setIcon(IconTheme::favoriteStar(false));
                }
            }

        private:
            void activateSearch(BuiltInSearch search)
            {
                if (!m_tags || !m_tags->model()) {
                    return;
                }
                const auto* model = m_tags->model();
                for (int row = 0; row < model->rowCount(); ++row) {
                    const auto index = model->index(row, 0);
                    const auto query = index.data(Qt::UserRole).toString();
                    if (search == BuiltInSearch::Favorites ? Layout::isFavoritesQuery(query) : query == u"*") {
                        m_tags->selectionModel()->setCurrentIndex(index, QItemSelectionModel::ClearAndSelect);
                        emit m_tags->activated(index);
                        return;
                    }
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

            void syncHiddenTagRows()
            {
                if (!m_tags) {
                    return;
                }
                auto* model = qobject_cast<TagModel*>(m_tags->model());
                if (!model) {
                    return;
                }
                bool changed = false;
                for (int row = 0; row < model->rowCount(); ++row) {
                    const auto index = model->index(row, 0);
                    const auto query = index.data(Qt::UserRole).toString();
                    const bool hide = model->itemType(index) == TagModel::DEFAULT_SEARCH
                                      && (Layout::isFavoritesQuery(query) || query == u"*");
                    if (m_tags->isRowHidden(row) != hide) {
                        m_tags->setRowHidden(row, hide);
                        changed = true;
                    }
                }
                if (changed && m_tagsHeader) {
                    Layout::refreshTagsSection(m_tagsHeader);
                }
            }

            void refresh()
            {
                syncRecycleBinRow();
                syncHiddenTagRows();
                const auto search = m_database->getCurrentSearch();
                const bool inReports = m_database->currentMode() == DatabaseWidget::Mode::ReportsMode;
                m_all->setChecked(!inReports && search == u"*");
                m_favorites->setChecked(!inReports && Layout::isFavoritesQuery(search));
                m_safety->setChecked(inReports);
                const auto* bin = recycleBin();
                m_recycle->setVisible(bin != nullptr);
                m_recycle->setChecked(!inReports && bin && search.isEmpty() && m_database->currentGroup() == bin);

                const bool suppressGroupSelection =
                    m_all->isChecked() || m_favorites->isChecked() || m_safety->isChecked() || m_recycle->isChecked();
                if (m_groups->property("qaflShellSuppressSelection").toBool() != suppressGroupSelection) {
                    m_groups->setProperty("qaflShellSuppressSelection", suppressGroupSelection);
                    m_groups->viewport()->update();
                }
            }

            DatabaseWidget* const m_database;
            GroupView* const m_groups;
            TagView* const m_tags;
            QAbstractButton* const m_tagsHeader;
            SidebarButton* const m_all;
            SidebarButton* const m_favorites;
            SidebarButton* const m_safety;
            SidebarButton* const m_recycle;
            QPersistentModelIndex m_hiddenRecycleIndex;
        };

        class TabFocus final : public QObject
        {
        public:
            TabFocus(DatabaseTabWidget* tabs, SearchWidget* search)
                : QObject(tabs)
                , m_tabs(tabs)
                , m_search(search)
            {
                tabs->installEventFilter(this);
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                // MainWindow routes keyboard focus via the tabs when there is more than one.
                // Forward it past the hidden tab bar to the next visible region.
                if (watched == m_tabs && event->type() == QEvent::FocusIn) {
                    const auto reason = static_cast<QFocusEvent*>(event)->reason();
                    auto* database = m_tabs->currentDatabaseWidget();
                    if (database && database->isEntryViewActive()) {
                        if (reason == Qt::BacktabFocusReason) {
                            m_search->focusSearch();
                        } else {
                            database->setFocus(Qt::TabFocusReason);
                        }
                    }
                }
                return false;
            }

        private:
            DatabaseTabWidget* const m_tabs;
            SearchWidget* const m_search;
        };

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

        void installVaultSwitcher(MainWindow* window, DatabaseTabWidget* tabs, VaultSwitcherButton* button)
        {
            auto* menu = new QMenu(button);
            menu->setObjectName(QStringLiteral("qaflVaultMenu"));
            button->setMenu(menu);

            const auto refreshLabel = [tabs, button] {
                const auto* current = tabs->currentDatabaseWidget();
                const auto name = current ? current->displayName() : Text::tr("Vaults");
                button->setVaultLabel(name);
                button->setAccessibleName(current ? Text::tr("Switch vault (%1)").arg(name) : name);
                button->setToolTip(current ? Text::tr("Switch vault (%1, Ctrl+1–9)").arg(name)
                                           : Text::tr("Open or create a vault"));
            };
            QObject::connect(tabs, &DatabaseTabWidget::tabNameChanged, button, refreshLabel);
            QObject::connect(tabs, &DatabaseTabWidget::activeDatabaseChanged, button, refreshLabel);
            refreshLabel();

            QObject::connect(menu, &QMenu::aboutToShow, menu, [window, tabs, menu] {
                menu->clear();
                // The group owns no persistent state. Its rows are rebuilt in tab order at each opening.
                auto* group = new QActionGroup(menu);
                QObject::connect(menu, &QMenu::aboutToHide, group, &QObject::deleteLater);
                for (int index = 0; index < tabs->count(); ++index) {
                    const QPointer<QWidget> page = tabs->widget(index);
                    auto* item = menu->addAction(tabs->tabIcon(index), Tools::escapeAccelerators(tabs->tabName(index)));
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
                if (tabs->count() > 0) {
                    menu->addSeparator();
                }
                addVaultCommand(menu, command(window, "actionDatabaseOpen"), Text::tr("Open vault…"));
                addVaultCommand(menu, command(window, "actionDatabaseNew"), Text::tr("New vault…"));
                addVaultCommand(menu, command(window, "actionDatabaseClose"), Text::tr("Close vault"));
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
                setAttribute(Qt::WA_TransparentForMouseEvents, true);
                setFocusPolicy(Qt::NoFocus);
                setLayoutDirection(Qt::LeftToRight);
                m_edit->installEventFilter(this);
                connect(m_edit, &QLineEdit::textChanged, this, &SearchHintOverlay::sync);
                connect(m_tabs, &DatabaseTabWidget::tabNameChanged, this, &SearchHintOverlay::refreshPlaceholder);
                connect(m_tabs, &DatabaseTabWidget::activeDatabaseChanged, this, &SearchHintOverlay::refreshPlaceholder);
                refreshPlaceholder();
                sync();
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

            void paintEvent(QPaintEvent*) override
            {
                const auto colors = current();
                const QString label = Text::tr("Ctrl F");
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                painter.setFont(Type::caption());
                painter.setPen(QPen(QColor(colors.borderSubtle), 1.0));
                painter.setBrush(Qt::NoBrush);
                painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 4.0, 4.0);
                painter.setPen(QColor(colors.textPlaceholder));
                painter.drawText(rect(), Qt::AlignCenter, label);
            }

        private:
            void sync()
            {
                const QString label = Text::tr("Ctrl F");
                const QFontMetrics fm(Type::caption());
                const int w = fm.horizontalAdvance(label) + 12;
                const int h = qBound(18, fm.height() + 4, qMax(18, m_edit->height() - 10));
                const bool empty = m_edit->text().isEmpty();
                setVisible(empty);
                if (empty) {
                    const QRect logical(m_edit->width() - w - 8, (m_edit->height() - h) / 2, w, h);
                    setGeometry(QStyle::visualRect(m_edit->layoutDirection(), m_edit->rect(), logical));
                    const int reserve = w + 12;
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
            // Reparenting searchEdit into qaflSearchField clears SearchWidget's focus proxy; restore it
            // so MainWindow::focusNextPrevChild recognizes focus in search and advances to the sidebar.
            search->setFocusProxy(edit);

            new SearchHintOverlay(edit, tabs);

            layout->addStretch(1);
            layout->addWidget(field, 100);
            layout->addStretch(1);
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

        void installMore(MainWindow* window, QToolButton* button)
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

            // Group 1: New item ▸, New vault…, Open vault…
            auto* newItemMenu = new QMenu(Text::tr("New item"), menu);
            newItemMenu->setObjectName(QStringLiteral("qaflMoreNewItemMenu"));
            newItemMenu->setIcon(icons()->icon(QStringLiteral("entry-new")));
            addIfPresent(newItemMenu, recordAction(command(window, "actionEntryNew")));
            addIfPresent(newItemMenu, recordAction(command(window, "actionGroupNew")));
            menu->addMenu(newItemMenu);
            addIfPresent(menu, recordAction(command(window, "actionDatabaseNew")));
            addIfPresent(menu, recordAction(command(window, "actionDatabaseOpen")));

            menu->addSeparator();

            // Group 2: Import ▸, Export ▸
            auto* importMenu = new QMenu(Text::tr("Import"), menu);
            importMenu->setObjectName(QStringLiteral("qaflMoreImportMenu"));
            importMenu->setIcon(icons()->icon(QStringLiteral("document-import")));
            addIfPresent(importMenu, recordAction(command(window, "actionImport")));
            addIfPresent(importMenu, recordAction(command(window, "actionImportPasskey")));
            menu->addMenu(importMenu);
            auto* exportMenu = recordMenu(findMenu("menuExport"));
            addMenuIfPresent(menu, exportMenu, "document-export");

            menu->addSeparator();

            // Group 3: Settings…, Hide/Show sidebar, Help ▸, More ▸
            // (MainWindow has no zoom actions, so Zoom is intentionally omitted.)
            addIfPresent(menu, recordAction(command(window, "actionSettings")));
            addIfPresent(menu, recordAction(command(window, "actionShowGroupPanel")));
            auto* helpMenu = recordMenu(findMenu("menuHelp"));
            addMenuIfPresent(menu, helpMenu, "system-help");

            auto* overflowMenu = new QMenu(Text::tr("More"), menu);
            overflowMenu->setObjectName(QStringLiteral("qaflMoreOverflowMenu"));
            overflowMenu->setIcon(QIcon(new EllipsisIconEngine()));

            auto* vaultMenu = new QMenu(Text::tr("Vault"), overflowMenu);
            vaultMenu->setObjectName(QStringLiteral("qaflMoreVaultMenu"));
            vaultMenu->setIcon(icons()->icon(QStringLiteral("database-settings")));
            auto* recentMenu = recordMenu(findMenu("menuRecentDatabases"));
            addMenuIfPresent(vaultMenu, recentMenu, "document-open-recent");
            vaultMenu->addSeparator();
            addIfPresent(vaultMenu, recordAction(command(window, "actionDatabaseSave")));
            addIfPresent(vaultMenu, recordAction(command(window, "actionDatabaseSaveAs")));
            addIfPresent(vaultMenu, recordAction(command(window, "actionDatabaseSaveBackup")));
            vaultMenu->addSeparator();
            addIfPresent(vaultMenu, recordAction(command(window, "actionDatabaseMerge")));
            auto* remoteSyncMenu = recordMenu(findMenu("menuRemoteSync"));
            addMenuIfPresent(vaultMenu, remoteSyncMenu, "remote-sync");
            vaultMenu->addSeparator();
            addIfPresent(vaultMenu, recordAction(command(window, "actionDatabaseSettings")));
            addIfPresent(vaultMenu, recordAction(command(window, "actionDatabaseSecurity")));
            addIfPresent(vaultMenu, recordAction(command(window, "actionReports")));
            addIfPresent(vaultMenu, recordAction(command(window, "actionEmergencySheet")));
            vaultMenu->addSeparator();
            addIfPresent(vaultMenu, recordAction(command(window, "actionLockDatabase")));
            addIfPresent(vaultMenu, recordAction(command(window, "actionDatabaseClose")));
            overflowMenu->addMenu(vaultMenu);

            addIfPresent(overflowMenu, recordAction(command(window, "actionWatchtower")));
            addIfPresent(overflowMenu, recordAction(command(window, "actionPasskeys")));
            addIfPresent(overflowMenu, recordAction(command(window, "actionPasswordGenerator")));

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

            // Group 4 actions (recorded before scanning leftovers so they are not duplicated into Vault).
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

            // Group 4: Lock Qafl, Close vault, Quit
            addIfPresent(menu, lockAll);
            addIfPresent(menu, closeVault);
            addIfPresent(menu, quit);

            new MoreMenuSync(
                menu,
                [newItemMenu = QPointer<QMenu>(newItemMenu), importMenu = QPointer<QMenu>(importMenu), overflowMenu = QPointer<QMenu>(overflowMenu), vaultMenu = QPointer<QMenu>(vaultMenu), sshMenu = QPointer<QMenu>(sshMenu), toolsMenu = QPointer<QMenu>(toolsMenu)] {
                    if (newItemMenu) {
                        newItemMenu->setTitle(Text::tr("New item"));
                    }
                    if (importMenu) {
                        importMenu->setTitle(Text::tr("Import"));
                    }
                    if (overflowMenu) {
                        overflowMenu->setTitle(Text::tr("More"));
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
                },
                [newItemMenu = QPointer<QMenu>(newItemMenu), importMenu = QPointer<QMenu>(importMenu), exportMenu = QPointer<QMenu>(exportMenu), helpMenu = QPointer<QMenu>(helpMenu), vaultMenu = QPointer<QMenu>(vaultMenu), recentMenu = QPointer<QMenu>(recentMenu), remoteSyncMenu = QPointer<QMenu>(remoteSyncMenu), sshMenu = QPointer<QMenu>(sshMenu), viewMenu = QPointer<QMenu>(viewMenu), entriesMenu = QPointer<QMenu>(entriesMenu), groupsMenu = QPointer<QMenu>(groupsMenu), toolsMenu = QPointer<QMenu>(toolsMenu)] {
                    if (newItemMenu) {
                        newItemMenu->setIcon(icons()->icon(QStringLiteral("entry-new")));
                    }
                    if (importMenu) {
                        importMenu->setIcon(icons()->icon(QStringLiteral("document-import")));
                    }
                    if (exportMenu) {
                        exportMenu->setIcon(icons()->icon(QStringLiteral("document-export")));
                    }
                    if (helpMenu) {
                        helpMenu->setIcon(icons()->icon(QStringLiteral("system-help")));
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

        auto* switcher = new VaultSwitcherButton(toolbar);
        installVaultSwitcher(window, tabs, switcher);
        toolbar->insertWidget(searchItem, switcher);
        installSearch(tabs, search);

        auto* add = new NewItemButton(toolbar);
        auto* newEntry = command(window, "actionEntryNew");
        add->bind(newEntry);
        toolbar->addWidget(add);
        add->setIconSize({NewItemIconSize, NewItemIconSize});
        NewItem::install(add, newEntry, command(window, "actionImport"));

        auto* lock = toolbarButton(toolbar, "qaflLock", Text::tr("Lock vault"));
        lock->setToolButtonStyle(Qt::ToolButtonIconOnly);
        lock->setFixedSize(ButtonHeight, ButtonHeight);
        bindButton(lock, command(window, "actionLockDatabase"), lock->text(), true);
        toolbar->addWidget(lock);
        lock->setIconSize({TopBarIconSize, TopBarIconSize});

        auto* more = toolbarButton(toolbar, "qaflMore", Text::tr("More"));
        more->setToolButtonStyle(Qt::ToolButtonIconOnly);
        more->setFixedSize(ButtonHeight, ButtonHeight);
        more->setIcon(QIcon(new EllipsisIconEngine()));
        more->setAccessibleName(Text::tr("More"));
        more->setToolTip(Text::tr("More"));
        installMore(window, more);
        toolbar->addWidget(more);
        more->setIconSize({TopBarIconSize, TopBarIconSize});

        auto* tabBar = tabs->findChild<QTabBar*>(QString{}, Qt::FindDirectChildrenOnly);
        auto* separator = window->findChild<QWidget*>(QStringLiteral("toolbarSeparator"));
        const auto hideTabBar = [tabs, tabBar, separator] {
            if (tabBar) {
                tabBar->hide();
            }
            // Clear QTabWidget's focus proxy (the hidden tabBar) and keep TabFocus when multiple
            // vaults are open so MainWindow::focusNextPrevChild's handoff through tabWidget
            // triggers TabFocus::eventFilter instead of being dropped by the hidden tabBar.
            tabs->setFocusProxy(nullptr);
            tabs->setFocusPolicy(tabs->count() > 1 ? Qt::TabFocus : Qt::NoFocus);
            if (separator && tabs->count() > 0) {
                separator->setVisible(true);
            }
        };
        QObject::connect(tabs, &DatabaseTabWidget::tabVisibilityChanged, tabs, hideTabBar);
        hideTabBar();
        new TabFocus(tabs, search);

        auto* safety = command(window, "actionWatchtower");
        const auto addSidebar = [safety](DatabaseWidget* database) {
            new Sidebar(database, safety);
        };
        QObject::connect(tabs, &DatabaseTabWidget::databaseOpened, tabs, addSidebar);
        for (int index = 0; index < tabs->count(); ++index) {
            addSidebar(tabs->databaseWidgetFromIndex(index));
        }

#ifndef Q_OS_MACOS
        // Seed the existing preference once when the user has never picked a setting.
        // Toggling the real action also applies MainWindow's height and Alt behavior.
        config()->sync();
        QSettings preferences(config()->getFileName(), QSettings::IniFormat);
        if (!config()->isManaged(Config::GUI_HideMenubar) && !preferences.contains(QStringLiteral("GUI/HideMenubar"))) {
            if (auto* showMenubar = command(window, "actionShowMenubar")) {
                showMenubar->setChecked(false);
            }
        }
#endif
    }

    void insertSidebarInFocusOrder(QList<QWidget*>& sequence, QWidget* groupView)
    {
        // Sidebar is a local QWidget subclass with no Qt meta-object of its own.
        if (auto* sidebar = dynamic_cast<Sidebar*>(groupView->parentWidget())) {
            sidebar->insertFocusOrder(sequence);
        }
    }

    QString formatLockCountdown(int remainingMs)
    {
        if (remainingMs < 60000) {
            return Text::tr("Locks in under a minute");
        }
        const int minutes = qMax(1, (remainingMs + 30000) / 60000);
        return Text::tr("Locks in %n min", nullptr, minutes);
    }
} // namespace Qafl::Shell
