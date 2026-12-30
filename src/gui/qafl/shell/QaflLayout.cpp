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

#include "gui/qafl/shell/QaflDetailSheet.h"
#include "gui/qafl/shell/QaflLayout.h"
#include "gui/qafl/shell/QaflLayout_p.h"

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
#include "gui/styles/qafl/QaflRows.h"
#include "gui/styles/qafl/QaflTrace.h"
#include "gui/qafl/entry/QaflQrScanner.h"
#include "gui/qafl/safety/QaflSafetySummary.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/qafl/shell/QaflShell.h"
#include "gui/qafl/entry/QaflSiteLogos.h"
#include "gui/styles/qafl/QaflType.h"
#include "gui/qafl/entry/QaflTypeCards.h"
#include "gui/qafl/safety/QaflWatchtower.h"
#include "gui/qafl/windows/QaflWindowForm.h"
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
#include <QPointer>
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
    using namespace detail;

    namespace
    {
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

                // One column in the middle, no wider than it reads well.
                auto* body = new QWidget;
                auto* sides = new QHBoxLayout(body);
                sides->setContentsMargins(Metrics::margins(22, 22));
                auto* column = new QWidget(body);
                column->setMaximumWidth(Metrics::s(ColumnWidth));
                sides->addStretch(1);
                sides->addWidget(column, 100);
                sides->addStretch(1);
                auto* layout = new QVBoxLayout(column);
                layout->setContentsMargins(0, 0, 0, 0);
                layout->setSpacing(Metrics::s(14));
                layout->addStretch(2);

                m_tileStack = new QWidget(column);
                m_tileStack->setFixedHeight(Metrics::s(TileSide));
                // The first one lies on top of the pile.
                for (int i = 0; i < 5; ++i) {
                    auto* tile = new QLabel(m_tileStack);
                    tile->setObjectName(QStringLiteral("qaflBulkTile"));
                    tile->setFixedSize(Metrics::size(TileSide, TileSide));
                    tile->lower();
                    m_tiles.append(tile);
                }
                m_overflow = new QLabel(m_tileStack);
                m_overflow->setObjectName(QStringLiteral("qaflBulkOverflow"));
                m_overflow->setAlignment(Qt::AlignCenter);
                Type::apply(m_overflow, Type::controlLabel);
                setColor(m_overflow, &Tokens::textSecondary, {QPalette::WindowText});
                m_tileStack->installEventFilter(this);
                layout->addWidget(m_tileStack);

                m_heading = new QLabel(column);
                m_heading->setObjectName(QStringLiteral("qaflBulkCount"));
                Type::apply(m_heading, Type::pageTitle);
                m_heading->setTextFormat(Qt::PlainText);
                m_heading->setAlignment(Qt::AlignHCenter | Qt::AlignVCenter);
                m_heading->setWordWrap(true);
                layout->addWidget(m_heading);

                auto* rows = new RowList(column);
                const auto action = [rows](const char* name, const QString& icon) {
                    auto* row = new ListRow(rows);
                    row->setObjectName(QLatin1String(name));
                    row->setGlyph(icon);
                    rows->addRow(row);
                    return row;
                };
                m_move = action("qaflBulkMove", QStringLiteral("document-open"));
                m_tag = action("qaflBulkTag", QStringLiteral("tag"));
                m_favorite = action("qaflBulkFavorite", QStringLiteral("star"));
                m_delete = action("qaflBulkDelete", QStringLiteral("trash"));
                m_delete->setDanger(true);
                layout->addWidget(rows);
                m_done = new QPushButton(column);
                m_done->setObjectName(QStringLiteral("qaflBulkDone"));
                m_done->setProperty("qaflQuietButton", true);
                m_done->setAutoDefault(false);
                Type::apply(m_done, Type::controlLabel);
                layout->addWidget(m_done, 0, Qt::AlignHCenter);
                layout->addStretch(3);
                for (auto* control : actions()) {
                    control->installEventFilter(this);
                }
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
                    refresh();
                });

                connect(m_done, &QPushButton::clicked, this, &BulkSelection::leave);
                connect(m_favorite, &QAbstractButton::clicked, this, [this] {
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
                connect(m_move, &QAbstractButton::clicked, this, &BulkSelection::moveToFolder);
                connect(m_tag, &QAbstractButton::clicked, this, &BulkSelection::addTag);
                connect(m_delete, &QAbstractButton::clicked, this, [this] {
                    if (canDelete(selection())) {
                        m_database->deleteSelectedEntries();
                    }
                });
                refresh();
            }

            QList<QWidget*> actions() const
            {
                return {m_move, m_tag, m_favorite, m_delete, m_done};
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
                        leave();
                        return true;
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
                if (event->type() == QEvent::StyleChange || event->type() == QEvent::ThemeChange
                    || event->type() == QEvent::LanguageChange) {
                    refresh();
                }
            }

        private:
            static constexpr int ColumnWidth = 360;
            static constexpr int TileSide = 48;

            // Back to one item: the one that was chosen last, or none when nothing was chosen.
            void leave()
            {
                const auto entries = selection();
                const auto index = m_view->currentIndex();
                auto* entry = m_view->selectionModel()->isSelected(index) ? m_view->entryFromIndex(index) : nullptr;
                Cards::setSelecting(m_view, false);
                m_view->setCurrentEntry(entry ? entry : entries.value(0));
                m_view->setFocus(Qt::OtherFocusReason);
            }

            qsizetype least() const
            {
                return Cards::isSelecting(m_view) ? 1 : 2;
            }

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
                return entries.size() >= least() && canEditEntries(m_database)
                       && std::none_of(entries.cbegin(), entries.cend(), [](const Entry* entry) {
                              return entry->isRecycled();
                          });
            }

            bool canDelete(const QList<Entry*>& entries) const
            {
                return entries.size() >= least() && canEditEntries(m_database)
                       && entries.size() == m_view->numberOfSelectedEntries()
                       && std::all_of(entries.cbegin(), entries.cend(), [recycled = entries.first()->isRecycled()](
                                                                         const Entry* entry) {
                              return entry->isRecycled() == recycled;
                          });
            }

            void refresh()
            {
                if (m_applying) {
                    return;
                }
                const auto entries = selection();
                const bool bulk = entries.size() >= 2 || (Cards::isSelecting(m_view) && m_database->isEntryViewActive());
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

                m_heading->setText(entries.isEmpty()
                                       ? EntryPreviewWidget::tr("Choose items in the list")
                                       : EntryPreviewWidget::tr("%n items selected", nullptr, entries.size()));
                m_tileStack->setVisible(!entries.isEmpty());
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
                m_favorite->setWords(!entries.isEmpty() && allFavorites(entries)
                                         ? EntryPreviewWidget::tr("Remove from favorites")
                                         : EntryPreviewWidget::tr("Add to favorites"));
                m_move->setWords(EntryPreviewWidget::tr("Move to folder…"));
                m_tag->setWords(EntryPreviewWidget::tr("Add tag…"));
                m_delete->setWords(EntryPreviewWidget::tr("Delete…"));
                m_done->setText(EntryPreviewWidget::tr("Cancel"));
                const bool editable = canEdit(entries);
                m_favorite->setEnabled(editable);
                m_move->setEnabled(editable);
                m_tag->setEnabled(editable);
                m_delete->setEnabled(canDelete(entries));
                parentWidget()->setVisible(!config()->get(Config::GUI_HidePreviewPanel).toBool());
            }

            // Overlapped like a small pile, in the middle.
            void positionTiles()
            {
                const int side = Metrics::s(TileSide);
                const int step = side - Metrics::s(14);
                const auto bounds = m_tileStack->rect();
                const auto direction = m_tileStack->layoutDirection();
                const int shown = qMin<int>(m_tiles.size(), selection().size());
                const int more = m_overflow->isHidden() ? 0 : m_overflow->sizeHint().width() + Metrics::s(10);
                int left = (bounds.width() - (shown > 0 ? (shown - 1) * step + side : 0) - more) / 2;
                for (int i = 0; i < shown; ++i) {
                    m_tiles.at(i)->setGeometry(QStyle::visualRect(direction, bounds, QRect(left, 0, side, side)));
                    left += step;
                }
                m_overflow->setGeometry(
                    QStyle::visualRect(direction, bounds, QRect(left + side - step + Metrics::s(4), 0, more, side)));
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
                QDialog dialog(window());
                dialog.setObjectName(QStringLiteral("qaflBulkFolderPicker"));
                Windows::Form form(&dialog, EntryPreviewWidget::tr("Move to which folder?"));
                closeOnLockOrReload(dialog);
                auto* folders = new QTreeView(&dialog);
                folders->setObjectName(QStringLiteral("qaflBulkFolders"));
                folders->setModel(model);
                folders->setHeaderHidden(true);
                folders->setEditTriggers(QAbstractItemView::NoEditTriggers);
                folders->setAccessibleName(m_move->text());
                SettingsPages::styleProperty(folders, "qaflFieldFrame", true);
                folders->setFixedHeight(Metrics::s(280));
                form.add(folders);

                auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
                buttons->button(QDialogButtonBox::Ok)->setText(EntryPreviewWidget::tr("Move"));
                form.endWith(buttons);
                dialog.setProperty("qaflSheetRoom", 420);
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
                QDialog popup(window());
                popup.setObjectName(QStringLiteral("qaflBulkTagPopup"));
                Windows::Form form(&popup, EntryPreviewWidget::tr("Add a tag"));
                closeOnLockOrReload(popup);
                auto* field = new QLineEdit(&popup);
                field->setObjectName(QStringLiteral("qaflBulkTagField"));
                field->setPlaceholderText(EntryPreviewWidget::tr("Tag name"));
                field->setAccessibleName(field->placeholderText());
                field->setValidator(new QRegularExpressionValidator(QRegularExpression(QStringLiteral("[^,;\\t]*")), field));
                form.add(field);
                auto* add = new QPushButton(EntryPreviewWidget::tr("Add"), &popup);
                add->setDefault(true);
                add->setEnabled(false);
                auto* leave = new QPushButton(EntryPreviewWidget::tr("Cancel"), &popup);
                connect(leave, &QPushButton::clicked, &popup, &QDialog::reject);
                form.endWith(add, {}, leave);
                popup.setProperty("qaflSheetRoom", 420);
                connect(field, &QLineEdit::textChanged, add, [add](const QString& text) {
                    add->setEnabled(!text.trimmed().isEmpty());
                });
                connect(add, &QPushButton::clicked, &popup, &QDialog::accept);
                field->setFocus();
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
            ListRow* m_favorite;
            ListRow* m_move;
            ListRow* m_tag;
            ListRow* m_delete = nullptr;
            QPushButton* m_done = nullptr;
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
            // Today belongs to the cards; the table has details below it only for an item.
            if (auto* page = qobject_cast<EntryPreviewWidget*>(preview)) {
                if (auto* database = databaseWidget(page); database && !database->currentSelectedEntry()) {
                    page->setGroup(database->currentGroup());
                }
            }
        }
    } // namespace

    KeepFocus::KeepFocus()
        : m_focused(QApplication::focusWidget())
    {
    }

    KeepFocus::~KeepFocus()
    {
        if (m_focused && m_focused != QApplication::focusWidget()) {
            m_focused->setFocus(Qt::OtherFocusReason);
        }
    }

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
        const Qafl::Trace::Scope trace("cold-layout-polish-databasewidget");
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

        // Cold start shows the locked unlock screen first: the main (unlocked) view polish below
        // only matters after the first unlock, so defer it until then for a locked vault. The
        // icon-watch connects above already ran, so theme changes still refresh the hidden views.
        const auto applyActivePolish = [mainSplitter, groupSplitter, previewSplitter, groupView, tagView, tagsTitle, entryView, mainLayout, splitterLayout, message] {
            polishSidebarView(groupView);
            polishSidebarView(tagView);
            groupView->setAccessibleName(QCoreApplication::translate("Qafl::Shell", "Folders"));
            tagView->setAccessibleName(QCoreApplication::translate("MainWindow", "Tags"));
            entryView->setAccessibleName(QCoreApplication::translate("Qafl::QaflCommandPalette", "Items"));
            // With "stretch last section" also on, Qt keeps the only column as wide as its longest
            // name, so a long folder name ran past the sidebar instead of ending in "…".
            groupView->header()->setStretchLastSection(false);
            groupView->header()->setSectionResizeMode(QHeaderView::Stretch);
            groupSplitter->setMinimumWidth(Metrics::s(180));
            entryView->setFrameShape(QFrame::NoFrame);

            mainLayout->setContentsMargins(0, 0, 0, 0);
            splitterLayout->setContentsMargins(0, 0, 0, 0);
            const KeepFocus keep;

            // Keep the banner's outer inset local to the banner and reclaim it when hidden.
            mainLayout->removeWidget(message);
            auto bannerLayout = new QHBoxLayout;
            mainLayout->insertLayout(0, bannerLayout);
            bannerLayout->addWidget(message);
            followVisibility(message, [bannerLayout](bool visible) {
                bannerLayout->setContentsMargins(visible ? QMargins(Metrics::s(Metrics::Space2),
                                                                    Metrics::s(Metrics::Space2),
                                                                    Metrics::s(Metrics::Space2),
                                                                    0)
                                                         : QMargins());
            });

            for (auto splitter : {mainSplitter, groupSplitter, previewSplitter}) {
                splitter->setHandleWidth(HandleWidth);
            }
            {
                const Qafl::Trace::Scope tagsTrace("cold-layout-tagssection");
                polishTagsSection(groupSplitter, tagView, tagsTitle);
            }
            Cards::addHead(qobject_cast<EntryView*>(entryView), previewSplitter);
            restorePreviewOnShow(previewSplitter);
            auto* preview = qobject_cast<EntryPreviewWidget*>(previewSplitter->widget(1));
            new BulkSelection(databaseWidget(preview), preview);
            QObject::connect(&Settings::changes(), &Settings::Changes::listStyleChanged, previewSplitter, [previewSplitter] {
                applyPreviewLayout(previewSplitter);
            });
            applyPreviewLayout(previewSplitter);
            installDetailSheet(previewSplitter, qobject_cast<EntryView*>(entryView));
        };

        auto* vault = databaseWidget(groupSplitter);
        const auto* database = vault ? vault->database().data() : nullptr;
        if (vault && database && !database->key()) {
            const QPointer<DatabaseWidget> vaultPtr(vault);
            const auto done = std::make_shared<bool>(false);
            QObject::connect(vault, &DatabaseWidget::databaseUnlocked, vault, [vaultPtr, done, applyActivePolish] {
                if (vaultPtr && !*done) {
                    *done = true;
                    const Qafl::Trace::Scope deferredTrace("cold-layout-polish-deferred");
                    applyActivePolish();
                }
            });
            return;
        }
        applyActivePolish();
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
            const auto* pane = entryView->parentWidget(); // the list and its head
            if (!pane) {
                return;
            }
            for (const auto* name : {"qaflTypeFilter", "qaflCardSort", "qaflSelectSeveral"}) {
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
                        // with the visible Cards details controls in layout order so Tab hits every
                        // interactive row, chip, link, and action without dead or hidden NoFocus names.
                        sequence.removeAt(i);
                        int insertAt = i;
                        const auto appendFocusable = [&](auto&& self, QWidget* widget) -> void {
                            if (!widget || widget->isHidden() || qobject_cast<QAbstractScrollArea*>(widget)) {
                                return;
                            }
                            if ((widget->focusPolicy() & Qt::TabFocus) != 0 && !sequence.contains(widget)) {
                                sequence.insert(insertAt++, widget);
                            }
                            const auto walkLayout = [&](auto&& walkSelf, QLayout* layout) -> void {
                                if (!layout) {
                                    return;
                                }
                                for (int idx = 0; idx < layout->count(); ++idx) {
                                    auto* item = layout->itemAt(idx);
                                    if (!item) {
                                        continue;
                                    }
                                    if (auto* child = item->widget()) {
                                        self(self, child);
                                    } else if (auto* sub = item->layout()) {
                                        walkSelf(walkSelf, sub);
                                    }
                                }
                            };
                            walkLayout(walkLayout, widget->layout());
                        };
                        // The buttons at the name come first, in reading order; the rest follows in layout order.
                        for (const char* name : {"qaflRestoreButton",
                                                 "qaflOpenSiteButton",
                                                 "qaflFillButton",
                                                 "qaflEditButton",
                                                 "qaflFavoriteButton",
                                                 "qaflItemMoreButton"}) {
                            auto* w = preview->findChild<QWidget*>(QLatin1String(name));
                            if (w && !w->isHidden() && (w->focusPolicy() & Qt::TabFocus) != 0 && !sequence.contains(w)) {
                                sequence.insert(insertAt++, w);
                            }
                        }
                        appendFocusable(appendFocusable, detailsBody);
                        if (auto* groupTabs = preview->findChild<QWidget*>(QStringLiteral("groupTabWidget"));
                            groupTabs && !groupTabs->isHidden() && !sequence.contains(groupTabs)) {
                            sequence.insert(insertAt++, groupTabs);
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
} // namespace Qafl::Layout
