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

#ifndef QAFL_LAYOUT_P_H
#define QAFL_LAYOUT_P_H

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
#include "gui/styles/qafl/QaflCode.h"
#include "gui/styles/qafl/QaflFieldRow.h"
#include "gui/styles/qafl/QaflRows.h"
#include "gui/qafl/entry/QaflQrScanner.h"
#include "gui/qafl/safety/QaflSafetySummary.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/qafl/shell/QaflShell.h"
#include "gui/qafl/entry/QaflSiteLogos.h"
#include "gui/styles/qafl/QaflType.h"
#include "gui/qafl/entry/QaflTypeCards.h"
#include "gui/qafl/safety/QaflWatchtower.h"
#include "core/Config.h"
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
#include <QCryptographicHash>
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
#include <QLayout>
#include <QLineEdit>
#include <QListView>
#include <QLocale>
#include <QMenu>
#include <QMouseEvent>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSettings>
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
    namespace detail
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

        inline void collectSearchableEntries(const Group* group, const Group* recycleBin, bool inherited, QList<Entry*>& out)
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

        inline bool hasRtl(QStringView text)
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

        inline DatabaseWidget* databaseWidget(QWidget* widget)
        {
            for (auto parent = widget->parentWidget(); parent; parent = parent->parentWidget()) {
                if (auto database = qobject_cast<DatabaseWidget*>(parent)) {
                    return database;
                }
            }
            return nullptr;
        }

        inline bool canEditEntries(const DatabaseWidget* widget)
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

        inline bool canEditEntry(EntryPreviewWidget* preview, const Entry* entry)
        {
            const auto widget = databaseWidget(preview);
            return entry && canEditEntries(widget) && entry->database() == widget->database().data()
                   && !entry->isRecycled();
        }

        inline void setFavorite(Entry* entry, bool favorite)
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

        inline void refreshFavoriteButton(EntryPreviewWidget* preview, QToolButton* button, const Entry* entry, bool restyle = false)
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

        inline void followVisibility(QWidget* widget, std::function<void(bool)> update)
        {
            update(widget->isVisible());
            new WidgetObserver(widget, [widget, update = std::move(update)](QEvent::Type event) {
                if (event == QEvent::Show || event == QEvent::Hide) {
                    update(widget->isVisible());
                }
            });
        }

        inline void rememberPreviewHeight(QSplitter* splitter)
        {
            const int height = splitter->sizes().value(1);
            if (height > 0) {
                splitter->setProperty(PreviewHeightProperty, height);
            }
        }

        inline QList<int> sizesForPreview(const QSplitter* splitter, Qt::Orientation orientation)
        {
            const auto rect = splitter->contentsRect();
            const bool horizontal = orientation == Qt::Horizontal;
            const int rememberedHeight = splitter->property(PreviewHeightProperty).toInt();
            const int available = (horizontal ? rect.width() : rect.height()) - splitter->handleWidth();
            // Spec 2.1: the list column defaults to 320-400 px and the item pane takes the rest
            // (its content is centred and capped, polish guide D). Keep manually dragged widths.
            const int defaultListWidth = qBound(Metrics::s(320), qRound(available * 0.34), Metrics::s(400));
            const int defaultWidth = qMax(Settings::MinimumCardWidth, available - defaultListWidth);
            constexpr int MinimumReadableListWidth = 240;
            const int maxCardWidth = qMax(Settings::MinimumCardWidth, available - MinimumReadableListWidth);
            const int extent = horizontal ? qMin(Settings::cardWidth(defaultWidth), maxCardWidth)
                                          : (rememberedHeight > 0 ? rememberedHeight : PreviewHeight);
            return {qMax(1, available - extent), extent};
        }

        inline void restorePreviewOnShow(QSplitter* splitter)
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

        inline void setColor(QWidget* widget, QRgb Tokens::*color, std::initializer_list<QPalette::ColorRole> roles)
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

        class SubtitleLinkLabel final : public ElidedLabel
        {
        public:
            explicit SubtitleLinkLabel(QWidget* parent)
                : ElidedLabel(parent)
            {
                setTextFormat(Qt::PlainText);
                setTextInteractionFlags(Qt::NoTextInteraction);
                setCursor(Qt::PointingHandCursor);
                setFocusPolicy(Qt::TabFocus);
                setAttribute(Qt::WA_Hover, true);
                setElideMode(Qt::ElideRight);
                setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
                alignWithLayoutDirection();
            }

            void setActivateCallback(std::function<void()> callback)
            {
                m_activate = std::move(callback);
            }

            QSize sizeHint() const override
            {
                const auto margins = contentsMargins();
                // ElidedLabel elides to width() - 2; ask for that slack (plus rounding) so a fitting text never elides.
                const int textWidth = fontMetrics().horizontalAdvance(rawText()) + 3;
                const int height = ElidedLabel::sizeHint().height();
                return {textWidth + margins.left() + margins.right(), height};
            }

            QSize minimumSizeHint() const override
            {
                return {0, ElidedLabel::minimumSizeHint().height()};
            }

        protected:
            // The text is a web address wrapped in an LTR isolate. QLabel aligns non-absolute
            // flags by the text's own direction, so Qt::AlignLeading put the address on the left
            // in Arabic. Align by the widget's direction instead, like every other field value.
            void alignWithLayoutDirection()
            {
                setAlignment(Qt::AlignAbsolute | (isRightToLeft() ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter);
            }

            bool event(QEvent* event) override
            {
                if (event->type() == QEvent::LayoutDirectionChange) {
                    alignWithLayoutDirection();
                } else if (event->type() == QEvent::HoverEnter) {
                    m_hovered = true;
                    update();
                } else if (event->type() == QEvent::HoverLeave) {
                    m_hovered = false;
                    update();
                }
                return ElidedLabel::event(event);
            }

            void focusInEvent(QFocusEvent* event) override
            {
                QLabel::focusInEvent(event);
                update();
            }

            void focusOutEvent(QFocusEvent* event) override
            {
                QLabel::focusOutEvent(event);
                update();
            }

            void mousePressEvent(QMouseEvent* event) override
            {
                // Mouse activation deliberately does not take focus: hiding a
                // focused subtitle link during the next entry's refresh proved
                // fragile. Keyboard users Tab to the link and press Enter/Space.
                if (event->button() == Qt::LeftButton) {
                    event->accept();
                    return;
                }
                QLabel::mousePressEvent(event);
            }

            void mouseReleaseEvent(QMouseEvent* event) override
            {
                if (event->button() == Qt::LeftButton && rect().contains(event->pos())) {
                    activate();
                    event->accept();
                    return;
                }
                QLabel::mouseReleaseEvent(event);
            }

            void keyPressEvent(QKeyEvent* event) override
            {
                if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter || event->key() == Qt::Key_Space)
                    && !event->isAutoRepeat()) {
                    activate();
                    event->accept();
                    return;
                }
                QLabel::keyPressEvent(event);
            }

            void paintEvent(QPaintEvent* event) override
            {
                ElidedLabel::paintEvent(event);
                if (!isEnabled()) {
                    return;
                }
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing, true);
                const auto colors = current();
                if (hasFocus()) {
                    painter.setPen(QPen(QColor(colors.accent), 1.0));
                    painter.setBrush(Qt::NoBrush);
                    painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5),
                                            Metrics::sf(Metrics::RadiusControl),
                                            Metrics::sf(Metrics::RadiusControl));
                }
                if (m_hovered || hasFocus()) {
                    const QFontMetrics metrics(font());
                    const int textWidth = metrics.horizontalAdvance(text());
                    if (textWidth > 0) {
                        const int x = isRightToLeft() ? width() - textWidth : 0;
                        const int y = (height() - metrics.height()) / 2 + metrics.ascent() + Metrics::s(2);
                        painter.setPen(QPen(palette().color(QPalette::WindowText), 1.0));
                        painter.drawLine(x, y, x + textWidth, y);
                    }
                }
            }

        private:
            void activate()
            {
                if (m_activate) {
                    m_activate();
                }
            }

            std::function<void()> m_activate;
            bool m_hovered = false;
        };

        inline void applyTileMask(QLabel* label)
        {
            if (!label || label->width() <= 0 || label->height() <= 0) {
                return;
            }
            const qreal radius =
                qMin(Metrics::sf(Metrics::RadiusContainer), qMin(label->width(), label->height()) / 2.0);
            QPainterPath path;
            path.addRoundedRect(QRectF(label->rect()), radius, radius);
            label->setMask(QRegion(path.toFillPolygon().toPolygon()));
        }

        inline QString leafFolderName(const Entry* entry)
        {
            const auto* group = entry ? entry->group() : nullptr;
            if (!group || !group->parentGroup()) {
                return {};
            }
            if (entry->database() && entry->database()->rootGroup() == group) {
                return {};
            }
            return group->name();
        }

        inline QString subtitleDomain(const Entry* entry)
        {
            QString host = IconTheme::normalizedOrigin(entry).host();
            if (host.startsWith(QStringLiteral("www."), Qt::CaseInsensitive)) {
                host = host.mid(4);
            }
            return host;
        }

        inline void polishSidebarView(QAbstractItemView* view)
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
                setMinimumHeight(Metrics::s(28));
                setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
                Type::apply(this, Type::captionStrong);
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
                const auto pill = QRectF(rect()).adjusted(Metrics::sf(4), 1 + inset, Metrics::sf(-4), -1 - inset);
                painter.setPen(Qt::NoPen);
                painter.setBrush(isEnabled() && underMouse() ? QColor(colors.bgControlHover) : Qt::transparent);
                if (hasFocus()) {
                    painter.setPen(QPen(QColor(colors.accent), focusRingWidth(1.0)));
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

        // D1 Tags disclosure state is remembered per vault in the Qafl UI-state
        // store (qafl.ini next to the config), collapsed by default. The global
        // MainWindow/TagsExpanded key kept for the standalone layout is no longer
        // written by the sidebar.
        inline QString tagsExpandedKeyFor(const DatabaseWidget* databaseWidget)
        {
            QString identity;
            const auto db = databaseWidget ? databaseWidget->database() : QSharedPointer<Database>();
            if (db && !db->filePath().isEmpty()) {
                identity = QFileInfo(db->filePath()).absoluteFilePath();
            } else if (db) {
                identity = QStringLiteral("uuid:%1").arg(db->uuid().toString());
            }
            if (identity.isEmpty()) {
                return {};
            }
            const QString hash =
                QString::fromLatin1(QCryptographicHash::hash(identity.toUtf8(), QCryptographicHash::Sha256).toHex().left(16));
            return QStringLiteral("Sidebar/TagsExpanded/%1").arg(hash);
        }

        inline bool tagsExpandedForVault(const DatabaseWidget* databaseWidget)
        {
            const QString key = tagsExpandedKeyFor(databaseWidget);
            if (key.isEmpty()) {
                return false;
            }
            const auto fileName =
                QFileInfo(config()->getFileName()).absoluteDir().filePath(QStringLiteral("qafl.ini"));
            return QSettings(fileName, QSettings::IniFormat).value(key, false).toBool();
        }

        inline void setTagsExpandedForVault(const DatabaseWidget* databaseWidget, bool expanded)
        {
            const QString key = tagsExpandedKeyFor(databaseWidget);
            if (key.isEmpty()) {
                return;
            }
            const auto fileName =
                QFileInfo(config()->getFileName()).absoluteDir().filePath(QStringLiteral("qafl.ini"));
            QSettings settings(fileName, QSettings::IniFormat);
            settings.setValue(key, expanded);
            settings.sync();
        }

        inline void polishTagsSection(QSplitter* splitter, QAbstractItemView* view, QLabel* title)
        {
            auto* section = title->parentWidget();
            auto* database = databaseWidget(splitter);
            auto* tags = qobject_cast<TagView*>(view);
            auto* header = new TagsHeader(QCoreApplication::translate("Qafl::Shell", "Tags"), section);
            delete section->layout()->replaceWidget(title, header);
            delete title;
            section->layout()->setContentsMargins(0, 0, 0, Metrics::s(Metrics::Space1));
            section->layout()->setSpacing(0);
            splitter->setCollapsible(1, false);
            splitter->handle(1)->setEnabled(false);

            const auto addSearches = [section, database, tags](const char* name, const char* label) {
                auto* heading = new QLabel(QCoreApplication::translate("Qafl::Shell", label), section);
                heading->setContentsMargins(Metrics::margins(12, 0));
                heading->setFixedHeight(Metrics::s(28));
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

                if (section->property("qaflInSidebar").toBool()) {
                    // D1 scrolling column: lists size naturally to their rows and the
                    // outer sidebar scroll area handles overflow (no splitter budget).
                    int height = headingHeight;
                    for (size_t i = 0; i < views.size(); ++i) {
                        views[i]->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
                        views[i]->setVisible(counts[i] > 0);
                        if (counts[i] > 0) {
                            views[i]->setFixedHeight(counts[i] * Metrics::s(RowHeight));
                            height += counts[i] * Metrics::s(RowHeight);
                        }
                    }
                    section->setVisible(height > 0);
                    if (section->minimumHeight() != 0 || section->maximumHeight() != QWIDGETSIZE_MAX) {
                        section->setMinimumHeight(0);
                        section->setMaximumHeight(QWIDGETSIZE_MAX);
                    }
                    return;
                }
                for (auto* list : views) {
                    list->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
                }

                // Allocate scrolling lists in whole rows so the lower edge never bisects a row.
                // (Only used outside the D1 sidebar, where the section stays in the splitter.)
                const int budgetHeight = sidebarHeight * 2 / 5;
                int available = qMax(0, (budgetHeight - headingHeight - Metrics::s(4)) / Metrics::s(RowHeight));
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
                        views[i]->setFixedHeight(static_cast<int>(visibleRows[i]) * Metrics::s(RowHeight));
                        height += static_cast<int>(visibleRows[i]) * Metrics::s(RowHeight);
                    }
                }
                section->setVisible(height > 0);
                if (height > 0) {
                    const int target = height + Metrics::s(4);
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
                list->setIconSize(Metrics::size(16, 16));
                list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
                list->setVerticalScrollMode(QAbstractItemView::ScrollPerItem);
                QObject::connect(list->model(), &QAbstractItemModel::modelReset, section, updateHeight);
            }
            QObject::connect(header, &QAbstractButton::clicked, header, [database, updateHeight](bool expanded) {
                setTagsExpandedForVault(database, expanded);
                updateHeight();
            });
            QObject::connect(database, &DatabaseWidget::databaseReplaced, header, [database, header, updateHeight] {
                const QSignalBlocker blocker(header);
                header->setChecked(tagsExpandedForVault(database));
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
            header->setChecked(tagsExpandedForVault(database));
            updateHeight();
            new WidgetObserver(section, [updateHeight](QEvent::Type event) {
                if (event == QEvent::DynamicPropertyChange) {
                    updateHeight();
                }
            });
        }

        inline void polishPreviewHeader(QLabel* title, QLabel* icon)
        {
            // ElidedLabel can shrink below the width of its current text.
            title->setSizePolicy(QSizePolicy::Ignored, title->sizePolicy().verticalPolicy());
            if (auto* elided = qobject_cast<ElidedLabel*>(title)) {
                elided->setElideMode(Qt::ElideRight);
            }
            Type::apply(title, Type::title);
            // The preview sets the entry or group pixmap on each refresh. Scale the display only.
            icon->setFixedSize(Metrics::s(24), Metrics::s(24));
            icon->setScaledContents(true);
        }

        inline void polishPreviewAction(QToolButton* button)
        {
            button->setAutoRaise(true);
            button->setFixedSize(Metrics::s(24), Metrics::s(24));
            button->setIconSize(Metrics::size(16, 16));
        }

        inline FieldRow* fieldRowFor(QWidget* widget)
        {
            for (auto* parent = widget ? widget->parentWidget() : nullptr; parent; parent = parent->parentWidget()) {
                if (auto* row = qobject_cast<FieldRow*>(parent)) {
                    return row;
                }
            }
            return nullptr;
        }

        // The word that copies one of the original page's own values. In the item page it belongs to a FieldRow,
        // in the list layout it stands beside the value as an icon.
        inline CopyWord* addCopyButton(QHBoxLayout* row,
                                       QWidget* value,
                                       const char* objectName,
                                       const QString& name,
                                       void (DatabaseWidget::*copy)())
        {
            auto* button = new CopyWord(row->parentWidget());
            button->setObjectName(QLatin1String(objectName));
            button->setIconOnly(true);
            button->setToolTip(name);
            button->setAccessibleName(name);
            row->addWidget(button);
            followVisibility(value, [button](bool visible) {
                button->setProperty("qaflValueVisible", visible);
                if (auto* fieldRow = fieldRowFor(button)) {
                    fieldRow->syncCopyVisibility();
                } else {
                    button->setVisible(visible && button->property(CopyHasValueProperty).toBool());
                }
            });
            QObject::connect(button, &QToolButton::clicked, button, [button, copy] {
                if (auto* database = isActive() ? databaseWidget(button) : nullptr) {
                    (database->*copy)();
                    button->showCopied();
                }
            });
            return button;
        }

        inline void refreshCopyButton(CopyWord* button, const QWidget* field, bool hasValue)
        {
            button->setProperty(CopyHasValueProperty, hasValue);
            if (auto* fieldRow = fieldRowFor(button)) {
                fieldRow->syncCopyVisibility();
            } else {
                button->setVisible(hasValue && field->isVisible());
            }
        }

        // A button at the item's name: the one main step in words, the others as icons.
        class HeaderButton final : public QPushButton
        {
        public:
            static constexpr int Side = 36;

            HeaderButton(QWidget* parent, const char* name, const char* iconName, bool main)
                : QPushButton(parent)
                , m_iconName(iconName)
                , m_main(main)
            {
                setObjectName(QLatin1String(name));
                setProperty("qaflPrimaryButton", main);
                setFlat(!main);
                setAutoDefault(false);
                setDefault(false);
                setFocusPolicy(Qt::TabFocus);
                setFixedHeight(Metrics::s(Side));
                setIconSize(main ? Metrics::size(16, 16) : Metrics::size(18, 18));
                setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
                Type::apply(this, Type::controlLabel);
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
                setText(m_main ? label : QString());
                setAccessibleName(label);
                const auto keys = shortcut.toString(QKeySequence::NativeText);
                setToolTip(keys.isEmpty() ? label : QStringLiteral("%1 (%2)").arg(label, keys));
                updateGeometry();
            }

            QSize sizeHint() const override
            {
                if (!m_main) {
                    return {height(), height()};
                }
                constexpr int HorizontalPadding = 14;
                constexpr int IconGap = 6;
                return {Metrics::s(HorizontalPadding) * 2 + iconSize().width() + Metrics::s(IconGap)
                            + fontMetrics().horizontalAdvance(text()),
                        height()};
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
                const auto colors = current();
                setIcon(icons()->icon(
                    QLatin1String(m_iconName), true, QColor(m_main ? colors.accentOn : colors.textSecondary)));
            }

            const char* const m_iconName;
            const bool m_main;
        };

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
                setFixedHeight(Metrics::s(32));
                setIconSize(Metrics::size(16, 16));
                setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
                Type::apply(this, Type::controlLabel); // Same size as Open site and Edit beside it.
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
                m_cardsMode = cards;
                setFixedHeight(cards ? Metrics::s(HeaderButton::Side) : Metrics::s(32));
                sync();
            }

            void setEntry(const Entry* entry)
            {
                m_recycled = entry && entry->isRecycled();
                m_login = entry && QLatin1String(NewItem::detectType(entry).id) == QLatin1String("login");
                m_opensSite = entry && !entry->url().isEmpty();
                sync();
            }

            void sync()
            {
                bindAction();
                const bool available = isActive() && m_action && m_action->isVisible() && m_action->isEnabled()
                                       && !m_recycled && (!m_cardsMode || m_login);
                setEnabled(available);
                setVisible(available);
                // One filled button per page: opening the website is the main step where there is one.
                const bool iconOnly = m_cardsMode && m_opensSite;
                if (m_iconOnly != iconOnly) {
                    m_iconOnly = iconOnly;
                    setProperty("qaflPrimaryButton", !iconOnly);
                    setFlat(iconOnly);
                    refreshText();
                    refreshIcon();
                    updateGeometry();
                    update();
                }
                refreshTooltip();
            }

            QSize sizeHint() const override
            {
                if (m_iconOnly) {
                    return {height(), height()};
                }
                constexpr int HorizontalPadding = 14;
                constexpr int IconGap = 5;
                const int textWidth = fontMetrics().horizontalAdvance(text());
                const int iconWidth = icon().isNull() ? 0 : iconSize().width() + Metrics::s(IconGap);
                return {Metrics::s(HorizontalPadding) * 2 + iconWidth + textWidth, height()};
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
                setText(m_iconOnly ? QString() : label);
                setAccessibleName(label);
            }

            void refreshIcon()
            {
                const auto colors = current();
                setIcon(icons()->icon(
                    QStringLiteral("auto-type"), true, QColor(m_iconOnly ? colors.textSecondary : colors.accentOn)));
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
            bool m_opensSite = false;
            bool m_iconOnly = false;
        };

        inline FillButton* addFillButton(EntryPreviewWidget* preview, Ui::EntryPreviewWidget* ui)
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

        inline QToolButton* addFavoriteButton(EntryPreviewWidget* preview, Ui::EntryPreviewWidget* ui, const QPointer<Entry>& entry)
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
                m_body->setSpacing(Metrics::s(Metrics::Space3));
                m_grid->addLayout(m_body, 0, 0, 1, m_grid->columnCount());
                if (m_top) {
                    m_body->addWidget(m_top);
                }
                for (const auto& field : m_fields) {
                    if (field.label == m_beforeField) {
                        m_body->addWidget(m_section);
                    }
                    auto pair = new QVBoxLayout;
                    pair->setSpacing(Metrics::s(Metrics::Space1));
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

        // The open item: its name and what it is for, one thing worth looking at, the values a press copies, and
        // the quieter facts under them. It borrows the original page's widgets for the username, the password and
        // the notes, so hiding, revealing and locking keep working as they always did.
        class PreviewCard : public QObject
        {
        public:
            PreviewCard(EntryPreviewWidget* preview,
                        Ui::EntryPreviewWidget* ui,
                        QHBoxLayout* urlRow,
                        const QPointer<Entry>& entry,
                        const bool& locked);

            QWidget* editorHost() const;
            void prepareForCreateEditor();
            void showEditor(QWidget* editor);
            void clearSecrets();
            void setEntry(const Entry* entry);
            void apply(bool cards);
            void setTitle(const QString& title, const QString& fullTitle, const Group* group);
            void refreshBreadcrumb();

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override;

        private:
            // Building
            void buildHeader();
            void connectHeader();
            void buildNotices();
            void buildFields(const bool& locked);
            void buildRecoveryCodes();
            void buildFacts();
            void buildMenuActions();
            FieldRow* addFieldRow(const char* objectName, QVBoxLayout*& words, QHBoxLayout*& name, QHBoxLayout*& end);
            ListRow* addFact(const char* objectName, const QString& glyph);

            // The header
            void syncHeaderActions(const Entry* entry);
            void arrangeHeaderActions();
            static constexpr int PageWidth = 680;
            static constexpr int NarrowPage = 460;
            int steadyWidth() const;
            bool isNarrow() const;
            int pageSide() const;
            void updateHeading();
            void refreshSiteLine(const Entry* entry);

            // The values
            void refreshSections(const Entry* entry);
            void refreshPasskey(const Entry* entry);
            void refreshTypeRows(const Entry* entry);
            void refreshCustomRows(const Entry* entry);
            void clearDynamicRows();
            void updateNotesHeight();
            void maskPassword();
            void refreshPassword();
            void showPasswordLargeType();

            // The facts
            void refreshFacts(const Entry* entry);
            void refreshFiles(const Entry* entry);
            void refreshLinkedLogin(const Entry* entry);
            void refreshDates(const Entry* entry);
            void openFile(const QString& name);
            void saveFile(const QString& name);
            void openEditor(EditEntryWidget::Page page);
            void useHttps();
            void addOneTimeCode();
            void moveDetectedNoteSecret();

            // Recovery codes
            void refreshRecoveryCodes(const Entry* entry);
            void rebuildRecoveryRows();
            void clearRecoveryState();

            void startGuidedRotation();
            void closeGuidedRotation();

            void applyTypography(bool cards);
            void applyColors();
            void refreshStaticText();
            void alignText();
            static void repositionValue(QHBoxLayout* row, QWidget* value, bool cards);
            static void setScrollable(QVBoxLayout* layout, QWidget* contents, QScrollArea*& scroll, bool cards);

            QMenu* findEntryContextMenu();
            void augmentEntryContextMenu(QMenu* menu);
            void unaugmentEntryContextMenu(QMenu* menu);

            EntryPreviewWidget* const m_preview;
            Ui::EntryPreviewWidget* const m_ui;
            QHBoxLayout* const m_urlRow;
            const QPointer<Entry>& m_entry;
            FillButton* const m_fill;
            HeaderButton* const m_openSite;
            HeaderButton* const m_edit;
            QToolButton* const m_favorite;
            QToolButton* const m_more;
            QPushButton* m_restore = nullptr;
            CopyWord* const m_copyUsername;
            CopyWord* const m_copyPassword;
            CopyWord* const m_copyUrl;
            QPointer<Cards::TotpPreview> m_totp;
            SavedGrid m_entryGrid;
            SavedGrid m_advancedGrid;
            SavedGrid m_autotypeGrid;
            FieldStack m_groupFields;
            QScrollArea* m_entryScroll = nullptr;
            QScrollArea* m_groupScroll = nullptr;
            QPointer<QWidget> m_editor;
            bool m_previewWasHidden = false;

            QWidget* m_page = nullptr;
            QVBoxLayout* m_pageLayout = nullptr;
            // The original page's widgets that this one shows in its own way.
            QWidget* m_parking = nullptr;
            QVBoxLayout* m_parkingLayout = nullptr;

            QWidget* m_header = nullptr;
            QVBoxLayout* m_headerLayout = nullptr;
            QHBoxLayout* m_identity = nullptr;
            QVBoxLayout* m_nameLayout = nullptr;
            SubtitleLinkLabel* m_siteLink = nullptr;
            QLabel* m_kind = nullptr;
            QWidget* m_actionsHost = nullptr;
            QHBoxLayout* m_actions = nullptr;
            bool m_actionsBelow = false;

            SafetySummary::Section* m_safety = nullptr;
            QWidget* m_rotationWrap = nullptr;
            QVBoxLayout* m_rotationLayout = nullptr;
            QPointer<Cockpit::GuidedRotationBar> m_rotationBar;

            RowList* m_fields = nullptr;
            FieldRow* m_usernameRow = nullptr;
            QVBoxLayout* m_usernameWords = nullptr;
            QHBoxLayout* m_usernameName = nullptr;
            QHBoxLayout* m_usernameEnd = nullptr;
            FieldRow* m_passwordRow = nullptr;
            QVBoxLayout* m_passwordWords = nullptr;
            QHBoxLayout* m_passwordName = nullptr;
            QHBoxLayout* m_passwordEnd = nullptr;
            ValueText* m_passwordText = nullptr;
            FieldRow* m_totpRow = nullptr;
            QLabel* m_totpTitle = nullptr;
            ListRow* m_passkeyRow = nullptr;
            FieldRow* m_notesRow = nullptr;
            QVBoxLayout* m_notesWords = nullptr;
            QHBoxLayout* m_notesName = nullptr;
            QHBoxLayout* m_notesEnd = nullptr;
            CopyWord* m_copyNotes = nullptr;
            QPushButton* m_notesMore = nullptr;
            bool m_notesExpanded = false;
            bool m_notesLong = false;
            ListRow* m_wifiRow = nullptr;
            QList<QPointer<ValueRow>> m_typeRows;
            QList<QPointer<ValueRow>> m_laterTypeRows;
            QList<QPointer<ValueRow>> m_customRows;

            RowList* m_facts = nullptr;
            ListRow* m_websiteRow = nullptr;
            CopyWord* m_copyWebsite = nullptr;
            ListRow* m_httpsRow = nullptr;
            ListRow* m_linkedRow = nullptr;
            ListRow* m_folderRow = nullptr;
            ListRow* m_expiryRow = nullptr;
            ListRow* m_historyRow = nullptr;
            ListRow* m_addPasswordRow = nullptr;
            ListRow* m_addTotpRow = nullptr;
            QList<QPointer<QWidget>> m_addressRows;
            QList<QPointer<QWidget>> m_fileRows;

            RowList* m_recovery = nullptr;
            QLabel* m_recoveryTitle = nullptr;
            QLabel* m_recoveryCount = nullptr;
            QToolButton* m_recoveryReveal = nullptr;
            CopyWord* m_recoveryCopyNext = nullptr;
            QList<QPointer<QWidget>> m_recoveryRows;
            QList<Watchtower::RecoveryCodeItem> m_recoveryItems;

            QAction* m_moreAttachAction = nullptr;
            QAction* m_moreAutoTypeAction = nullptr;
            QAction* m_moreAdvancedAction = nullptr;
            QAction* m_moreLargeTypeAction = nullptr;
            QPointer<QMenu> m_augmentedMenu;

            const Qt::Alignment m_usernameAlignment;
            const QString m_originalUrlTitle;
            QHash<QLabel*, Qt::Alignment> m_labelAlignments;
            QString m_title;
            QString m_fullTitle;
            QStringList m_pathParts;
            QString m_path;
            QUuid m_linkedTargetUuid;
            bool m_active = false;
        };

        inline PreviewCard* previewCard(const QWidget* preview)
        {
            return static_cast<PreviewCard*>(preview->property(PreviewCardProperty).value<QObject*>());
        }
    } // namespace detail
} // namespace Qafl::Layout

#endif // QAFL_LAYOUT_P_H
