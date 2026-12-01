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

#include "QaflLayout.h"

#include "QaflCards.h"
#include "QaflIcons.h"
#include "QaflPainter.h"
#include "QaflPalette.h"
#include "QaflSafetySummary.h"
#include "QaflSettings.h"
#include "QaflType.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/EntrySearcher.h"
#include "core/Group.h"
#include "gui/DatabaseWidget.h"
#include "gui/EntryPreviewWidget.h"
#include "gui/Icons.h"
#include "gui/entry/EntryView.h"
#include "ui_EntryPreviewWidget.h"

#include <QAbstractItemModel>
#include <QAbstractItemView>
#include <QAction>
#include <QEvent>
#include <QFileInfo>
#include <QHash>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListView>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QStyleOption>
#include <QTabWidget>
#include <QTextEdit>
#include <QSplitter>
#include <QToolButton>
#include <QTreeView>

#include <algorithm>
#include <functional>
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
        constexpr int CardMargin = 8;
        const auto FavoriteTag = QStringLiteral("Favorite");
        const auto FavoritesQuery = QStringLiteral("tag:\"Favorite\"");

        DatabaseWidget* databaseWidget(QWidget* widget)
        {
            for (auto parent = widget->parentWidget(); parent; parent = parent->parentWidget()) {
                if (auto database = qobject_cast<DatabaseWidget*>(parent)) {
                    return database;
                }
            }
            return nullptr;
        }

        bool canFavorite(EntryPreviewWidget* preview, const Entry* entry)
        {
            const auto widget = databaseWidget(preview);
            if (!entry || !entry->group() || !widget || widget->isLocked() || entry->isRecycled()
                || entry->group()->database() != widget->database().data()) {
                return false;
            }
            const auto path = widget->database()->filePath();
            if (path.isEmpty()) {
                return true;
            }
            const QFileInfo file(path);
            return !file.exists() || file.isWritable();
        }

        void refreshFavoriteButton(EntryPreviewWidget* preview, QToolButton* button, const Entry* entry, bool restyle = false)
        {
            const bool favorite = isFavorite(entry);
            button->setEnabled(canFavorite(preview, entry));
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
            const int extent = horizontal ? Settings::cardWidth() : (rememberedHeight > 0 ? rememberedHeight : PreviewHeight);
            const int available = (horizontal ? rect.width() : rect.height()) - splitter->handleWidth();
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
        }

        void setColor(QWidget* widget, QRgb Tokens::*color, std::initializer_list<QPalette::ColorRole> roles)
        {
            auto apply = [widget, color, roles = QList<QPalette::ColorRole>(roles)] {
                auto palette = widget->palette();
                const QColor value(current().*color);
                for (auto role : roles) {
                    palette.setColor(QPalette::All, role, value);
                }
                widget->setPalette(palette);
            };
            apply();
            new WidgetObserver(widget, [apply](QEvent::Type event) {
                if (event == QEvent::StyleChange) {
                    apply();
                }
            });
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

            void setRefreshHeight(std::function<void()> refresh)
            {
                m_refreshHeight = std::move(refresh);
            }

            void refreshHeight() const
            {
                if (m_refreshHeight) {
                    m_refreshHeight();
                }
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
                const auto pill = rect().adjusted(4, 1, -4, -1);
                painter.setPen(Qt::NoPen);
                painter.setBrush(isEnabled() && underMouse() ? QColor(colors.bgControlHover) : Qt::transparent);
                if (hasFocus()) {
                    painter.setPen(QPen(QColor(colors.accent), 1));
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
            std::function<void()> m_refreshHeight;
        };

        void polishTagsSection(QSplitter* splitter, QAbstractItemView* view, QLabel* title)
        {
            auto section = title->parentWidget();
            auto header = new TagsHeader(title->text(), section);
            delete section->layout()->replaceWidget(title, header);
            delete title;
            section->layout()->setSpacing(0);
            view->setSizePolicy(view->sizePolicy().horizontalPolicy(), QSizePolicy::Ignored);
            view->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
            splitter->setCollapsible(1, false);
            splitter->handle(1)->setEnabled(false);

            const auto updateHeight = [splitter, section, header, view] {
                if (!isActive()) {
                    return;
                }
                const int headerHeight = header->height();
                const int sidebarHeight = splitter->contentsRect().height();
                const int maxRowsHeight = sidebarHeight * 2 / 5;
                int rowsHeight = 0;
                if (header->isChecked()) {
                    const auto* listView = qobject_cast<QListView*>(view);
                    for (int row = 0; row < view->model()->rowCount() && rowsHeight < maxRowsHeight; ++row) {
                        if (listView && listView->isRowHidden(row)) {
                            continue;
                        }
                        rowsHeight += qMax(0, view->sizeHintForRow(row));
                    }
                }
                const int height = headerHeight + qMin(rowsHeight, maxRowsHeight);
                if (section->minimumHeight() != height) {
                    section->setFixedHeight(height);
                }
                const QList<int> sizes{qMax(1, sidebarHeight - splitter->handleWidth() - height), height};
                if (splitter->sizes() != sizes) {
                    splitter->setSizes(sizes);
                }
            };
            header->setRefreshHeight(updateHeight);
            const auto applyExpanded = [header, view, updateHeight](bool expanded) {
                if (!isActive()) {
                    return;
                }
                header->setChecked(expanded);
                view->setVisible(expanded);
                updateHeight();
            };
            QObject::connect(header, &QAbstractButton::clicked, header, &Settings::setTagsExpanded);
            QObject::connect(&Settings::changes(), &Settings::Changes::tagsExpandedChanged, header, applyExpanded);
            QObject::connect(view->model(), &QAbstractItemModel::modelReset, header, updateHeight);
            new WidgetObserver(splitter, [updateHeight](QEvent::Type event) {
                if (event == QEvent::Resize || event == QEvent::Show) {
                    updateHeight();
                }
            });
            new WidgetObserver(view, [header, view, updateHeight](QEvent::Type event) {
                if (event == QEvent::StyleChange || event == QEvent::FontChange) {
                    updateHeight();
                } else if (event == QEvent::EnabledChange) {
                    header->setEnabled(view->isEnabled());
                }
            });
            applyExpanded(Settings::tagsExpanded());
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
            auto button = new QToolButton(row->parentWidget());
            button->setObjectName(QLatin1String(objectName));
            polishPreviewAction(button);
            const auto refreshIcon = [button] {
                button->setIcon(icons()->icon("attributes-copy", true, QColor(current().textSecondary)));
            };
            refreshIcon();
            new WidgetObserver(button, [refreshIcon](QEvent::Type event) {
                if (event == QEvent::StyleChange || event == QEvent::ThemeChange) {
                    refreshIcon();
                }
            });
            button->setToolTip(name);
            button->setAccessibleName(name);
            row->addWidget(button);
            followVisibility(value, [button](bool visible) {
                button->setVisible(visible && button->property(CopyHasValueProperty).toBool());
            });

            QObject::connect(button, &QToolButton::clicked, button, [button, copy] {
                if (!isActive()) {
                    return;
                }
                if (auto database = databaseWidget(button)) {
                    (database->*copy)();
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
                setFocusPolicy(Qt::StrongFocus);
                setFixedHeight(32);
                setIconSize({16, 16});
                setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
                Type::apply(this, Type::bodyStrong);
                refreshText();
                refreshIcon();
                connect(this, &QPushButton::clicked, this, [this] {
                    if (isActive() && m_action && m_action->isEnabled()) {
                        m_action->trigger();
                    }
                });
                sync();
            }

            void sync()
            {
                bindAction();
                const bool available = isActive() && m_action && m_action->isVisible() && m_action->isEnabled();
                setEnabled(available);
                setVisible(available);
                refreshTooltip();
            }

            QSize sizeHint() const override
            {
                constexpr int HorizontalPadding = 12;
                constexpr int IconGap = 6;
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
                setIcon(icons()->icon(QStringLiteral("auto-type"), true, QColor(current().accentOn)));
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
            new WidgetObserver(button, [preview, button, &entry, refresh](QEvent::Type event) {
                if (event == QEvent::StyleChange || event == QEvent::ThemeChange || event == QEvent::LanguageChange) {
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
                if (isActive() && canFavorite(preview, entry)) {
                    auto selected = entry.data();
                    auto tags = selected->tagList();
                    const auto removed = tags.removeIf([](const QString& tag) { return isFavoriteTag(tag); });
                    if (!removed) {
                        tags.append(FavoriteTag);
                    }
                    selected->beginUpdate();
                    selected->setTags(tags.join(QLatin1Char(';')));
                    selected->endUpdate();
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
                , m_fill(addFillButton(preview, ui))
                , m_favorite(addFavoriteButton(preview, ui, entry))
                , m_copyUsername(addCopyButton(ui->horizontalLayout_6, ui->entryUsernameLabel, "qaflCopyUsername",
                                               EntryPreviewWidget::tr("Copy username"), &DatabaseWidget::copyUsername))
                , m_copyPassword(addCopyButton(ui->horizontalLayout_7, ui->entryPasswordLabel, "qaflCopyPassword",
                                               EntryPreviewWidget::tr("Copy password"), &DatabaseWidget::copyPassword))
                , m_copyUrl(addCopyButton(urlRow, ui->entryUrlLabel, "qaflCopyUrl",
                                         EntryPreviewWidget::tr("Copy URL"), &DatabaseWidget::copyURL))
                , m_totp(new Cards::TotpPreview(preview,
                                               {ui->entryHorizontalLayout,
                                                ui->verticalLayout_2,
                                                ui->entryTotpLabel,
                                                ui->entryTotpProgress,
                                                ui->entryTotpButton},
                                               locked))
                , m_entryFields(ui->gridLayout,
                                {{ui->entryUsernameTitleLabel, nullptr, ui->horizontalLayout_6},
                                 {ui->entryPasswordTitleLabel, nullptr, ui->horizontalLayout_7},
                                 {ui->entryUrlTitleLabel, ui->entryUrlLabel, urlRow},
                                 {ui->entryTagsTitleLabel, ui->entryTagsList},
                                 {ui->entryExpirationTitleLabel, ui->entryExpirationLabel},
                                 {ui->entryNotesTitleLabel, nullptr, ui->horizontalLayout_3}})
                , m_groupFields(ui->gridLayout_2,
                                {{ui->groupSearchingTitleLabel, ui->groupSearchingLabel},
                                 {ui->groupAutotypeTitleLabel, ui->groupAutotypeLabel},
                                 {ui->groupExpirationTitleLabel, ui->groupExpirationLabel},
                                 {ui->groupNotesTitleLabel, nullptr, ui->horizontalLayout_4}})
                , m_advancedFields(ui->gridLayout_1,
                                   {{ui->attributesTitleLabel, ui->entryAttributesTable},
                                    {ui->attachmentsTitleLabel, ui->entryAttachmentsWidget}})
                , m_autoTypeFields(ui->gridLayout_3, {{ui->entrySequenceTitleLabel, ui->entrySequenceLabel}})
                , m_usernameAlignment(ui->entryUsernameLabel->alignment())
            {
                for (auto fields : {&m_entryFields, &m_groupFields, &m_advancedFields, &m_autoTypeFields}) {
                    fields->rememberLabelAlignments(m_labelAlignments);
                }
                m_safety = new SafetySummary::Section(ui->entryGeneralWidget, ui->horizontalLayout_7);
                m_entryFields.insertBefore(ui->entryNotesTitleLabel, m_safety);
                m_entryFields.prepend(m_safety->attention());
                connect(ui->entryNotesTextEdit, &QTextEdit::textChanged, this, &PreviewCard::updateEntryNotesHeight);
                for (QLabel* label : QList<QLabel*>{ui->entryTitleLabel, ui->groupTitleLabel, ui->entryPasswordLabel}) {
                    m_labelAlignments.insert(label, label->alignment());
                }
                preview->installEventFilter(this);
            }

            void setEntry(const Entry* entry)
            {
                m_fill->sync();
                refreshFavoriteButton(m_preview, m_favorite, entry);
                refreshCopyButton(m_copyUsername, m_ui->entryUsernameLabel, !entry->username().isEmpty());
                refreshCopyButton(m_copyPassword, m_ui->entryPasswordLabel, !entry->password().isEmpty());
                refreshCopyButton(m_copyUrl, m_ui->entryUrlLabel, !entry->url().isEmpty());
                m_totp->setEntry(entry);
                m_safety->setEntry(entry);
            }

            void apply(bool cards)
            {
                if (cards == m_active) {
                    return;
                }
                m_active = cards;
                m_totp->setActive(cards);
                if (!cards) {
                    m_safety->setAvailable(false);
                }
                m_preview->setMinimumWidth(cards ? Settings::MinimumCardWidth : 0);
                m_preview->setAutoFillBackground(!cards);
                m_ui->verticalLayout_7->setContentsMargins(cards ? QMargins(CardMargin, CardMargin, CardMargin, CardMargin)
                                                               : QMargins());
                for (auto tabs : {m_ui->entryTabWidget, m_ui->groupTabWidget}) {
                    tabs->setDocumentMode(cards);
                }
                for (auto icon : {m_ui->entryIcon, m_ui->groupIcon}) {
                    const int size = cards ? 32 : 24;
                    icon->setFixedSize(size, size);
                }

                repositionValue(m_ui->horizontalLayout_6, m_ui->entryUsernameLabel, cards);
                repositionValue(m_ui->horizontalLayout_7, m_ui->passwordScrollArea, cards);
                repositionValue(m_ui->horizontalLayout_3, m_ui->entryNotesTextEdit, cards);
                repositionValue(m_ui->horizontalLayout_4, m_ui->groupNotesTextEdit, cards);

                for (auto fields : {&m_entryFields, &m_groupFields, &m_advancedFields, &m_autoTypeFields}) {
                    if (cards) {
                        fields->stack();
                    } else {
                        fields->unstack();
                    }
                }
                if (cards) {
                    m_safety->setAvailable(true);
                }
                setScrollable(m_ui->verticalLayout_5, m_ui->entryGeneralWidget, m_entryScroll, cards);
                setScrollable(m_ui->verticalLayout_8, m_ui->groupGeneralWidget, m_groupScroll, cards);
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
                m_path = group && !title.isEmpty() ? group->hierarchy().join(QStringLiteral(" / ")) : QString();
                updateHeading();
            }

        protected:
            bool eventFilter(QObject*, QEvent* event) override
            {
                if (m_active && event->type() == QEvent::Paint) {
                    QPainter painter(m_preview);
                    painter.setRenderHint(QPainter::Antialiasing);
                    const auto colors = current();
                    painter.setPen(QColor(colors.borderSubtle));
                    painter.setBrush(QColor(colors.bgSurface));
                    constexpr qreal inset = CardMargin + 0.5;
                    painter.drawRoundedRect(QRectF(m_preview->rect()).adjusted(inset, inset, -inset, -inset), 8, 8);
                } else if (m_active && event->type() == QEvent::LayoutDirectionChange) {
                    alignText();
                }
                return false;
            }

        private:
            void updateEntryNotesHeight()
            {
                constexpr int MaxNotesHeight = 128;
                const auto notes = m_ui->entryNotesTextEdit;
                // An empty editor needs one line. Extra blank space can make the whole card scroll.
                const int cardHeight = notes->document()->isEmpty() ? notes->minimumHeight() : MaxNotesHeight;
                notes->setMaximumHeight(m_active ? cardHeight : QWIDGETSIZE_MAX);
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
                    m_groupPath->setAlignment(Qt::AlignVCenter | leading);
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
                auto row = m_ui->horizontalLayout;
                auto title = m_ui->entryTitleLabel;
                if (m_active && !m_heading) {
                    if (!m_groupPath) {
                        m_groupPath = new ElidedLabel(m_ui->pageEntry);
                        m_groupPath->setObjectName(QStringLiteral("qaflEntryGroupPath"));
                        m_groupPath->setTextFormat(Qt::PlainText);
                        m_groupPath->setElideMode(Qt::ElideRight);
                        m_groupPath->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
                        setColor(m_groupPath, &Tokens::textSecondary, {QPalette::WindowText});
                    }
                    m_heading = new QVBoxLayout;
                    m_heading->setSpacing(0);
                    m_heading->addItem(row->takeAt(row->indexOf(title)));
                    m_heading->addWidget(m_groupPath);
                    row->addLayout(m_heading, 1);
                } else if (!m_active && m_heading) {
                    auto titleItem = m_heading->takeAt(0);
                    m_heading->removeWidget(m_groupPath);
                    m_groupPath->hide();
                    row->removeItem(m_heading);
                    delete m_heading;
                    m_heading = nullptr;
                    row->addItem(titleItem);
                }

                title->setRawText(m_active ? m_title : m_fullTitle);
                if (m_active) {
                    m_groupPath->setRawText(m_path);
                    m_groupPath->setVisible(!m_groupPath->rawText().isEmpty());
                }
            }

            EntryPreviewWidget* const m_preview;
            Ui::EntryPreviewWidget* const m_ui;
            FillButton* const m_fill;
            QToolButton* const m_favorite;
            QToolButton* const m_copyUsername;
            QToolButton* const m_copyPassword;
            QToolButton* const m_copyUrl;
            Cards::TotpPreview* const m_totp;
            FieldStack m_entryFields;
            FieldStack m_groupFields;
            FieldStack m_advancedFields;
            FieldStack m_autoTypeFields;
            QScrollArea* m_entryScroll = nullptr;
            QScrollArea* m_groupScroll = nullptr;
            QVBoxLayout* m_heading = nullptr;
            ElidedLabel* m_groupPath = nullptr;
            SafetySummary::Section* m_safety = nullptr;
            const Qt::Alignment m_usernameAlignment;
            QHash<QLabel*, Qt::Alignment> m_labelAlignments;
            QString m_title;
            QString m_fullTitle;
            QString m_path;
            bool m_active = false;
        };

        PreviewCard* previewCard(const QWidget* preview)
        {
            return static_cast<PreviewCard*>(preview->property(PreviewCardProperty).value<QObject*>());
        }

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
        if (!isActive()) {
            return;
        }

        polishSidebarView(groupView);
        polishSidebarView(tagView);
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
        }
    }

    void refreshTagsSection(QWidget* tagsHeader)
    {
        if (auto* header = dynamic_cast<TagsHeader*>(tagsHeader)) {
            header->refreshHeight();
        }
    }

    void insertSortInFocusOrder(QList<QWidget*>& sequence, QWidget* entryView)
    {
        if (isActive()) {
            auto pane = entryView->parentWidget()->parentWidget();
            if (auto sort = pane->findChild<QToolButton*>(QStringLiteral("qaflCardSort"))) {
                sequence.insert(sequence.indexOf(entryView), sort);
            }
            for (int i = 0; i < sequence.size(); ++i) {
                if (auto* preview = qobject_cast<EntryPreviewWidget*>(sequence.at(i))) {
                    if (auto* fill = preview->findChild<QWidget*>(QStringLiteral("qaflFillButton"))) {
                        sequence.insert(i, fill);
                    }
                    break;
                }
            }
        }
    }

    bool isEntrySectionHeader(const QAbstractItemView* view, const QPoint& pos)
    {
        return isActive() && Cards::isSectionHeader(view->indexAt(pos));
    }

    bool isFavoriteTag(QStringView tag)
    {
        return tag.compare(FavoriteTag, Qt::CaseInsensitive) == 0;
    }

    bool isFavorite(const Entry* entry)
    {
        if (!entry) {
            return false;
        }
        const auto tags = entry->tagList();
        return std::any_of(tags.cbegin(), tags.cend(), [](const QString& tag) { return isFavoriteTag(tag); });
    }

    bool isFavoritesQuery(const QString& query)
    {
        return isActive() && query == FavoritesQuery;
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
        if (!isFavoritesQuery(query)) {
            return searcher->search(query, searchGroup);
        }
        auto entries = root->entriesRecursive();
        entries.removeIf([](const Entry* entry) { return entry->isRecycled() || !isFavorite(entry); });
        return entries;
    }

    QString emptySearchText(const QString& query, const QString& defaultText)
    {
        if (!isFavoritesQuery(query)) {
            return defaultText;
        }
        return DatabaseWidget::tr("No favorites yet. Use the star in an item's details to add one.");
    }

    void polishEntryPreview(EntryPreviewWidget* preview,
                            Ui::EntryPreviewWidget* ui,
                            const QPointer<Entry>& entry,
                            const QPointer<Group>& group,
                            const bool& locked)
    {
        const auto refreshEntryIcon = [ui, &entry, &locked] {
            if (!locked && entry && entry->iconUuid().isNull()) {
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
        setColor(passwordArea, &Tokens::bgSurface, {QPalette::Window, QPalette::Base});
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
            new WidgetObserver(button, [refreshIcon](QEvent::Type event) {
                if (event == QEvent::StyleChange || event == QEvent::ThemeChange) {
                    refreshIcon();
                }
            });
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
