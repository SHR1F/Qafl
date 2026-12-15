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
#include "gui/styles/qafl/QaflTrace.h"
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
        class BulkAction final : public QPushButton
        {
        public:
            BulkAction(const char* name, QWidget* parent, bool danger = false)
                : QPushButton(parent)
                , m_danger(danger)
            {
                setObjectName(QLatin1String(name));
                setFixedHeight(Metrics::s(40));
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
                    painter.drawRoundedRect(
                        outline, Metrics::sf(Metrics::RadiusContainer), Metrics::sf(Metrics::RadiusContainer));
                }
                if (option.state.testFlag(QStyle::State_HasFocus)) {
                    const int ringWidth = focusRingWidth();
                    const qreal inset = ringWidth / 2.0;
                    painter.setPen(QPen(QColor(colors.accent), ringWidth));
                    painter.setBrush(Qt::NoBrush);
                    painter.drawRoundedRect(QRectF(rect()).adjusted(inset, inset, -inset, -inset),
                                            Metrics::sf(Metrics::RadiusContainer),
                                            Metrics::sf(Metrics::RadiusContainer));
                }

                const auto direction = layoutDirection();
                const auto iconRect = QStyle::visualRect(
                    direction, rect(), QRect(Metrics::s(12), Metrics::s(11), Metrics::s(18), Metrics::s(18)));
                icon().paint(&painter, iconRect, Qt::AlignCenter, isEnabled() ? QIcon::Normal : QIcon::Disabled);
                const auto label = rect().adjusted(Metrics::s(40), 0, Metrics::s(-12), 0);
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
                layout->setContentsMargins(Metrics::margins(24, 22));
                layout->setSpacing(0);
                m_heading = new QLabel(body);
                m_heading->setObjectName(QStringLiteral("qaflBulkCount"));
                Type::apply(m_heading, Type::detailTitle);
                m_heading->setTextFormat(Qt::PlainText);
                m_heading->setWordWrap(true);
                layout->addWidget(m_heading);
                layout->addSpacing(14);

                m_tileStack = new QWidget(body);
                m_tileStack->setFixedHeight(Metrics::s(32));
                for (int i = 0; i < 5; ++i) {
                    auto* tile = new QLabel(m_tileStack);
                    tile->setObjectName(QStringLiteral("qaflBulkTile"));
                    tile->setFixedSize(Metrics::s(32), Metrics::s(32));
                    m_tiles.append(tile);
                }
                m_overflow = new QLabel(m_tileStack);
                m_overflow->setObjectName(QStringLiteral("qaflBulkOverflow"));
                m_overflow->setAlignment(Qt::AlignCenter);
                m_overflow->setMinimumSize(Metrics::s(32), Metrics::s(32));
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
                    tile->setGeometry(QStyle::visualRect(
                        direction, bounds, QRect(i * Metrics::s(step), 0, Metrics::s(32), Metrics::s(32))));
                }
                const int width = qMax(Metrics::s(32), m_overflow->sizeHint().width() + Metrics::s(12));
                const QRect overflow(
                    static_cast<int>(m_tiles.size()) * Metrics::s(step) + Metrics::s(10), 0, width, Metrics::s(32));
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
            auto pane = entryView->parentWidget()->parentWidget();
            for (const auto* name : {"qaflCardSort", "qaflTypeFilter", "qaflListNewItem"}) {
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
                        // The header actions keep their established order (Favorite, then Fill and the
                        // other actions); every other visible control follows in layout order.
                        for (const char* name : {"qaflClipboardCountdown",
                                                 "qaflFavoriteButton",
                                                 "qaflFillButton",
                                                 "qaflOpenSiteButton",
                                                 "qaflEditButton",
                                                 "qaflRestoreButton",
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
