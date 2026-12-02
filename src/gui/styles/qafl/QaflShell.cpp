/*
 * Copyright (C) 2026 Qafl contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "QaflShell.h"
#include "QaflMenus.h"

#include "QaflIcons.h"
#include "QaflLayout.h"
#include "QaflPalette.h"
#include "QaflType.h"
#include "core/Config.h"
#include "core/Database.h"
#include "core/InactivityTimer.h"
#include "core/Metadata.h"
#include "core/Tools.h"
#include "gui/ApplicationSettingsWidget.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/Icons.h"
#include "gui/MainWindow.h"
#include "gui/SearchWidget.h"
#include "gui/group/GroupModel.h"
#include "gui/group/GroupView.h"
#include "gui/tag/TagModel.h"
#include "gui/tag/TagView.h"

#include <QActionGroup>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEvent>
#include <QFocusEvent>
#include <QHBoxLayout>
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
#include <QSettings>
#include <QShortcut>
#include <QSplitter>
#include <QStyledItemDelegate>
#include <QTabBar>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>

namespace Qafl::Shell
{
    namespace
    {
        constexpr int SidebarWidth = 220;
        constexpr int RowHeight = 36;
        constexpr int SearchWidth = 480;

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

        QToolButton* toolbarButton(QWidget* parent, const char* name, const QString& label)
        {
            auto* button = new QToolButton(parent);
            button->setObjectName(QLatin1String(name));
            button->setText(label);
            button->setAccessibleName(label);
            button->setToolTip(label);
            button->setFocusPolicy(Qt::StrongFocus);
            button->setFixedHeight(RowHeight);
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
                    if (auto* bin = recycleBin()) {
                        m_database->endSearch();
                        m_groups->setCurrentGroup(bin);
                    }
                });
                connect(m_groups, &QAbstractItemView::clicked, this, [this](const QModelIndex&) {
                    if (m_database->isSearchActive() && !config()->get(Config::SearchLimitGroup).toBool()) {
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

        void installSearch(MainWindow* window, SearchWidget* search)
        {
            auto* edit = search->findChild<QLineEdit*>(QStringLiteral("searchEdit"));
            edit->setPlaceholderText(Text::tr("Search or type a command"));
            edit->setAccessibleName(Text::tr("Search or type a command"));
            edit->setToolTip(tooltip(Text::tr("Search"), QKeySequence::Find));
            edit->setFixedHeight(RowHeight);
            search->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

            auto* layout = qobject_cast<QHBoxLayout*>(search->layout());
            layout->removeWidget(edit);
            layout->setContentsMargins(0, 0, 0, 0);
            auto* field = new QWidget(search);
            field->setObjectName(QStringLiteral("qaflSearchField"));
            field->setMaximumWidth(SearchWidth);
            auto* fieldLayout = new QHBoxLayout(field);
            fieldLayout->setContentsMargins(0, 0, 0, 0);
            fieldLayout->setSpacing(6);
            fieldLayout->addWidget(edit, 1);
            // Reparenting searchEdit into qaflSearchField clears SearchWidget's focus proxy; restore it
            // so MainWindow::focusNextPrevChild recognizes focus in search and advances to the sidebar.
            search->setFocusProxy(edit);

            auto* shortcut = window->findChild<QShortcut*>(QStringLiteral("qaflCommandPaletteShortcut"));
            auto* chip = toolbarButton(field, "qaflCommandChip", Text::tr("Ctrl K"));
            chip->setLayoutDirection(Qt::LeftToRight);
            chip->setAccessibleName(Text::tr("Open command palette"));
            chip->setToolTip(tooltip(chip->accessibleName(), shortcut ? shortcut->key() : QKeySequence(Qt::CTRL | Qt::Key_K)));
            chip->setFixedHeight(26);
            Type::apply(chip, Type::caption);
            if (shortcut) {
                QObject::connect(chip, &QToolButton::clicked, shortcut, &QShortcut::activated);
            }
            fieldLayout->addWidget(chip);
            layout->addStretch(1);
            layout->addWidget(field, 100);
            layout->addStretch(1);
        }

        class LockCountdown final : public QLabel
        {
        public:
            LockCountdown(MainWindow* window, DatabaseTabWidget* tabs, QToolBar* toolbar)
                : QLabel(toolbar)
                , m_tabs(tabs)
            {
                setObjectName(QStringLiteral("qaflLockCountdown"));
                setProperty("qaflSecondary", true);
                setTextFormat(Qt::PlainText);
                setFocusPolicy(Qt::NoFocus);
                setAlignment(Qt::AlignVCenter | Qt::AlignLeading);
                setContentsMargins(6, 0, 6, 0);
                Type::apply(this, Type::caption);

                if (auto* inactivity = window->findChild<InactivityTimer*>(QString{}, Qt::FindDirectChildrenOnly)) {
                    for (auto* child : inactivity->findChildren<QTimer*>(QString{}, Qt::FindDirectChildrenOnly)) {
                        if (!child->isSingleShot()) {
                            m_inactivityTimer = child;
                            break;
                        }
                    }
                    connect(inactivity, &InactivityTimer::inactivityDetected, this, &LockCountdown::scheduleRefresh);
                }

                m_action = toolbar->addWidget(this);

                m_refreshTimer.setSingleShot(false);
                m_refreshTimer.setInterval(15000);
                connect(&m_refreshTimer, &QTimer::timeout, this, &LockCountdown::refresh);
                m_activityRefresh.setSingleShot(true);
                connect(&m_activityRefresh, &QTimer::timeout, this, [this] {
                    m_lastActivityRefresh.start();
                    refresh();
                });

                connect(tabs, &DatabaseTabWidget::databaseOpened, this, &LockCountdown::scheduleRefresh);
                connect(tabs, &DatabaseTabWidget::databaseClosed, this, &LockCountdown::refresh);
                connect(tabs, &DatabaseTabWidget::databaseUnlocked, this, &LockCountdown::refresh);
                connect(tabs, &DatabaseTabWidget::databaseLocked, this, &LockCountdown::refresh);
                connect(tabs, &DatabaseTabWidget::activeDatabaseChanged, this, &LockCountdown::refresh);
                connect(config(), &Config::changed, this, [this](Config::ConfigKey key) {
                    if (key == Config::Security_LockDatabaseIdle || key == Config::Security_LockDatabaseIdleSeconds) {
                        scheduleRefresh();
                    }
                });
                if (auto* settings = window->findChild<ApplicationSettingsWidget*>(QStringLiteral("settingsWidget"))) {
                    connect(settings, &ApplicationSettingsWidget::accepted, this, &LockCountdown::scheduleRefresh);
                    connect(settings, &ApplicationSettingsWidget::settingsReset, this, &LockCountdown::scheduleRefresh);
                }
                refresh();
            }

            ~LockCountdown() override
            {
                m_refreshTimer.stop();
                if (m_filterInstalled && qApp) {
                    qApp->removeEventFilter(this);
                }
            }

            void refresh()
            {
                m_refreshQueued = false;
                const bool autoLock = config()->get(Config::Security_LockDatabaseIdle).toBool();
                const bool unlocked = m_tabs && m_tabs->hasLockableDatabases();
                const int remainingMs = (autoLock && unlocked && m_inactivityTimer && m_inactivityTimer->isActive())
                    ? m_inactivityTimer->remainingTime()
                    : -1;
                const bool show = remainingMs >= 0;
                if (show) {
                    const QString label = formatLockCountdown(remainingMs);
                    if (text() != label) {
                        setText(label);
                    }
                    if (!m_refreshTimer.isActive()) {
                        m_refreshTimer.start();
                    }
                    if (!m_filterInstalled && qApp) {
                        qApp->installEventFilter(this);
                        m_filterInstalled = true;
                    }
                } else {
                    m_activityRefresh.stop();
                    if (m_refreshTimer.isActive()) {
                        m_refreshTimer.stop();
                    }
                    if (m_filterInstalled && qApp) {
                        qApp->removeEventFilter(this);
                        m_filterInstalled = false;
                    }
                }
                if (m_action) {
                    m_action->setVisible(show);
                }
            }

        protected:
            bool eventFilter(QObject*, QEvent* event) override
            {
                const auto type = event->type();
                if ((type == QEvent::MouseButtonPress || type == QEvent::KeyPress || type == QEvent::Wheel)
                    && !m_activityRefresh.isActive()) {
                    // Read after the inactivity filter has handled the input, at most once a second.
                    const auto delay = m_lastActivityRefresh.isValid()
                        ? qMax<qint64>(0, 1000 - m_lastActivityRefresh.elapsed()) : 0;
                    m_activityRefresh.start(static_cast<int>(delay));
                }
                return false;
            }

            void changeEvent(QEvent* event) override
            {
                QLabel::changeEvent(event);
                if (event->type() == QEvent::LanguageChange) {
                    refresh();
                }
            }

        private:
            void scheduleRefresh()
            {
                if (m_refreshQueued) {
                    return;
                }
                m_refreshQueued = true;
                QMetaObject::invokeMethod(this, &LockCountdown::refresh, Qt::QueuedConnection);
            }

            QPointer<DatabaseTabWidget> m_tabs;
            QPointer<const QTimer> m_inactivityTimer;
            QPointer<QAction> m_action;
            QTimer m_refreshTimer;
            QTimer m_activityRefresh;
            QElapsedTimer m_lastActivityRefresh;
            bool m_filterInstalled = false;
            bool m_refreshQueued = false;
        };

        void installMore(MainWindow* window, QToolButton* button)
        {
            auto* menu = new QMenu(button);
            menu->setObjectName(QStringLiteral("qaflMoreMenu"));
            button->setMenu(menu);
            button->setPopupMode(QToolButton::InstantPopup);
            const std::pair<const char*, const char*> sections[]{
                {"menuFile", "database-settings"},
                {"menuEntries", "entry-edit"},
                {"menuGroups", "group-edit"},
                {"menuTools", "configure"},
                {"menuView", "list"},
                {"menuHelp", "system-help"},
            };
            for (const auto& section : sections) {
                if (auto* upstream = window->findChild<QMenu*>(QLatin1String(section.first))) {
                    upstream->setIcon(icons()->icon(QLatin1String(section.second)));
                    menu->addMenu(upstream);
                }
            }
            menu->addSeparator();
            if (auto* settings = command(window, "actionSettings")) {
                menu->addAction(settings);
            }
        }
    } // namespace

    void install(MainWindow* window, DatabaseTabWidget* tabs)
    {
        Menus::install(window, tabs);
        auto* toolbar = window->findChild<QToolBar*>(QStringLiteral("toolBar"));
        auto* search = toolbar->findChild<SearchWidget*>();
        toolbar->setContentsMargins(4, 4, 4, 4);
        if (auto* toolbarLayout = toolbar->layout()) {
            toolbarLayout->setSpacing(6);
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
        installSearch(window, search);

        auto* add = toolbarButton(toolbar, "qaflNewItem", Text::tr("+ New item"));
        add->setProperty("qaflSoftButton", true);
        bindButton(add, command(window, "actionEntryNew"), add->text());
        toolbar->addWidget(add);

        auto* save = toolbarButton(toolbar, "qaflSave", Text::tr("Save"));
        save->setProperty("qaflSoftButton", true);
        auto* saveCommand = command(window, "actionDatabaseSave");
        bindButton(save, saveCommand, save->text());
        auto* saveItem = toolbar->addWidget(save);
        const auto updateSave = [saveItem, saveCommand, tabs] {
            saveItem->setVisible(saveCommand && saveCommand->isEnabled() && tabs->currentWidget() && tabs->isModified());
        };
        if (saveCommand) {
            QObject::connect(saveCommand, &QAction::changed, saveItem, updateSave);
        }
        QObject::connect(tabs, &DatabaseTabWidget::tabNameChanged, saveItem, updateSave);
        QObject::connect(tabs, &DatabaseTabWidget::activeDatabaseChanged, saveItem, updateSave);
        updateSave();

        new LockCountdown(window, tabs, toolbar);

        auto* lock = toolbarButton(toolbar, "qaflLock", Text::tr("Lock vault"));
        lock->setToolButtonStyle(Qt::ToolButtonIconOnly);
        lock->setFixedWidth(RowHeight);
        bindButton(lock, command(window, "actionLockDatabase"), lock->text(), true);
        toolbar->addWidget(lock);

        auto* more = toolbarButton(toolbar, "qaflMore", Text::tr("⋯ More"));
        more->setAccessibleName(Text::tr("More"));
        more->setToolTip(Text::tr("More"));
        installMore(window, more);
        toolbar->addWidget(more);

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
