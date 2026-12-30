/*
 *  Copyright (C) 2026 Qafl contributors
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 2 or (at your option)
 *  version 3 of the License.
 */

#include "gui/qafl/shell/QaflCommandPalette.h"
#include "gui/qafl/shell/QaflCommandPalette_p.h"
#include "gui/qafl/shell/QaflKeyboardLayout.h"
#include "gui/styles/qafl/QaflMetrics.h"

#include "gui/styles/qafl/QaflCards.h"
#include "gui/qafl/home/QaflHome.h"
#include "gui/styles/qafl/QaflIcons.h"
#include "gui/qafl/shell/QaflLayout.h"
#include "gui/styles/qafl/QaflMotion.h"
#include "gui/qafl/home/QaflNewItem.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflTrace.h"
#include "gui/qafl/entry/QaflEdit.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/qafl/shell/QaflShell.h"
#include "gui/styles/qafl/QaflType.h"
#include "core/Entry.h"
#include "core/EntryAttributes.h"
#include "core/Totp.h"
#include "gui/Application.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/Icons.h"
#include "gui/MainWindow.h"
#include "gui/MessageBox.h"
#include "gui/PasswordWidget.h"
#include "gui/SearchWidget.h"
#include "gui/entry/EntryView.h"
#include "gui/group/GroupView.h"

#include <QAbstractListModel>
#include <QAction>
#include <QApplication>
#include <QCursor>
#include <QDateTime>
#include <QHash>
#include <QHelpEvent>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmapCache>
#include <QScopedValueRollback>
#include <QSet>
#include <QShortcut>
#include <QSignalBlocker>
#include <QToolButton>
#include <QStyledItemDelegate>
#include <QTextLayout>
#include <QTextOption>
#include <QTimer>
#include <QToolBar>
#include <QToolTip>
#include <QUrl>
#include <QVBoxLayout>
#include <QWindow>

#include <algorithm>
#include <cstddef>
#include <functional>
#include <utility>
#include <vector>

using namespace Qafl::detail;

namespace
{
    struct QaflKeys
    {
        Q_DECLARE_TR_FUNCTIONS(Qafl::QaflCommandPalette)
    };

    class PaletteDelegate final : public QStyledItemDelegate
    {
    public:
        explicit PaletteDelegate(QObject* parent, std::function<Entry*(const QModelIndex&)> entryResolver)
            : QStyledItemDelegate(parent)
            , m_entryResolver(std::move(entryResolver))
        {
        }

        QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex& index) const override
        {
            const auto kind = static_cast<RowKind>(index.data(KindRole).toInt());
            return {0, rowHeight(kind, index.data().toString(), index.data(DetailRole).toString(), view()->viewport()->width())};
        }

        void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
        {
            painter->save();
            painter->setClipRect(option.rect);
            painter->setRenderHint(QPainter::Antialiasing);
            const auto kind = static_cast<RowKind>(index.data(KindRole).toInt());
            switch (kind) {
            case RowKind::Heading: paintHeading(painter, option, index); break;
            case RowKind::Note: drawNote(painter, option.rect, index.data().toString(), option.direction); break;
            case RowKind::Nothing: paintNothing(painter, option, index); break;
            case RowKind::Entry:
            case RowKind::Action: paintRow(painter, option, index, kind); break;
            }
            painter->restore();
        }

    private:
        const QListView* view() const
        {
            return static_cast<const QListView*>(parent());
        }

        void paintHeading(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const
        {
            const auto rect =
                option.rect.adjusted(Qafl::Metrics::s(16), Qafl::Metrics::s(6), Qafl::Metrics::s(-16), 0);
            drawRowText(painter, QStyle::visualRect(option.direction, option.rect, rect), index.data().toString(),
                     Qafl::Type::captionStrong(), QColor(Qafl::current().textSecondary), option.direction);
        }

        void paintNothing(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const
        {
            const auto colors = Qafl::current();
            const auto title = index.data().toString();
            auto rect = option.rect.adjusted(noteSide(), Qafl::Metrics::s(18), -noteSide(), 0);
            painter->setFont(Qafl::Type::subtitle());
            painter->setPen(QColor(colors.textPrimary));
            painter->drawText(rect, Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap, title);
            rect.adjust(0, wrappedHeight(Qafl::Type::subtitle(), title, rect.width()) + Qafl::Metrics::s(6), 0, 0);
            painter->setFont(Qafl::Type::caption());
            painter->setPen(QColor(colors.textSecondary));
            painter->drawText(rect, Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap, index.data(DetailRole).toString());
        }

        void paintRow(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index, RowKind kind) const
        {
            const auto colors = Qafl::current();
            const auto title = index.data().toString();
            const bool selected = option.state.testFlag(QStyle::State_Selected);
            const bool hovered = !selected && option.state.testFlag(QStyle::State_MouseOver);
            const auto rect = rowBody(option.rect);
            const auto visual = [&option, &rect](const QRect& logical) {
                return QStyle::visualRect(option.direction, rect, logical);
            };
            drawRowGround(painter, rect, selected, hovered);
            const QColor primary(colors.textPrimary);
            const QColor secondary(selected ? colors.accentSubtleText : colors.textSecondary);

            // The picture stands where the list's own pictures do; a command's icon in the middle of the same place.
            const int tile = kind == RowKind::Entry ? Qafl::Metrics::listIconTileSize() : Qafl::Metrics::s(18);
            const int place = Qafl::Metrics::listIconTileSize();
            const int start = rect.left() + Qafl::Metrics::s(10);
            const QRect icon(start + (place - tile) / 2, rect.center().y() - tile / 2, tile, tile);
            drawRowPicture(painter, visual(icon), index.data(Qt::DecorationRole), secondary);

            QRect text = rect;
            text.setLeft(start + place + Qafl::Metrics::s(10));
            text.setRight(rect.right() - Qafl::Metrics::s(12));
            const auto highlights = index.data(HighlightsRole).value<QList<int>>();
            if (kind == RowKind::Entry) {
                const auto* entry = m_entryResolver(index);
                const int capabilities = entry && (selected || hovered) ? index.data(CopyCapabilitiesRole).toInt() : 0;
                if (capabilities) {
                    const auto ends = rowEnds(rect, capabilities, entry);
                    text.setRight(ends.textRight);
                    paintEnds(painter, ends, visual, entry, selected);
                } else if (selected) {
                    text.setRight(paintKeys(painter, rect, visual, QaflKeys::tr("Enter"), true));
                }
                drawItemText(painter, visual(text), option.direction, title, index.data(UsernameRole).toString(),
                             index.data(HostRole).toString(), highlights, primary, secondary);
                return;
            }
            const auto keys = index.data(ShortcutRole).toString();
            if (!keys.isEmpty() || selected) {
                text.setRight(paintKeys(painter, rect, visual, keys.isEmpty() ? QaflKeys::tr("Enter") : keys, selected));
            }
            drawRowText(painter, visual(text), title, Qafl::Type::body(), primary, option.direction, highlights);
        }

        // The keys at the end of a row. Answers where the text has to stop.
        template <typename Visual>
        static int paintKeys(QPainter* painter, const QRect& rect, const Visual& visual, const QString& keys, bool selected)
        {
            const int width = keycapWidth(keys);
            const QRect cap(rect.right() - Qafl::Metrics::s(10) - width + 1, rect.top(), width, rect.height());
            drawKeycap(painter, visual(cap), keys, selected);
            return cap.left() - Qafl::Metrics::s(10);
        }

        template <typename Visual>
        void paintEnds(QPainter* painter, const RowEnds& ends, const Visual& visual, const Entry* entry, bool selected) const
        {
            const auto colors = Qafl::current();
            const auto mouse = view()->viewport()->mapFromGlobal(QCursor::pos());
            const bool listHeld = view()->viewport()->underMouse();
            const auto held = [&](const QRect& logical) { return listHeld && visual(logical).contains(mouse); };
            if (!ends.code.isNull()) {
                const auto settings = entry->totpSettings();
                const int step = settings && settings->step > 0 ? int(settings->step) : 30;
                drawLiveCode(painter, visual(ends.code), entry->totp(),
                             step - int(QDateTime::currentSecsSinceEpoch() % step), step, held(ends.code));
            }
            if (ends.copy.isNull()) {
                return;
            }
            const QColor words(selected ? colors.accentSubtleText : colors.textSecondary);
            if (held(ends.copy)) {
                painter->setPen(Qt::NoPen);
                painter->setBrush(QColor(selected ? colors.bgSurface : colors.bgControlHover));
                painter->drawRoundedRect(visual(ends.copy), Qafl::Metrics::sf(8), Qafl::Metrics::sf(8));
            }
            const auto copy = ends.copy.adjusted(Qafl::Metrics::s(8), 0, 0, 0);
            if (!ends.words) {
                const int side = Qafl::Metrics::s(16);
                drawTintedIcon(painter, icons()->icon(QStringLiteral("password-copy")),
                               visual(QRect(copy.left(), copy.center().y() - side / 2, side, side)), words);
                return;
            }
            const int cap = keycapWidth(copyPasswordKeys());
            const QRect keys(ends.copy.right() - Qafl::Metrics::s(4) - cap + 1, copy.top(), cap, copy.height());
            painter->setFont(Qafl::Type::caption());
            painter->setPen(words);
            const QRect label(copy.left(), copy.top(), keys.left() - copy.left() - Qafl::Metrics::s(8) + 1, copy.height());
            painter->drawText(visual(label), Qt::AlignCenter, QaflKeys::tr("Copy password"));
            drawKeycap(painter, visual(keys), copyPasswordKeys(), selected);
        }

        std::function<Entry*(const QModelIndex&)> m_entryResolver;
    };
} // namespace

namespace Qafl
{
    using namespace detail;

    void QaflCommandPalette::install(MainWindow* window, DatabaseTabWidget* tabs)
    {
        const Qafl::Trace::Scope trace("cold-palette-install-impl");
        auto* searchWidget = window->findChild<SearchWidget*>();
        auto* searchEdit = searchWidget ? searchWidget->findChild<QLineEdit*>(QStringLiteral("searchEdit")) : nullptr;
        if (!searchWidget || !searchEdit) {
            return;
        }
        auto* palette = new QaflCommandPalette(window, tabs, searchWidget, searchEdit);

        const auto key = QKeySequence(Qt::CTRL | Qt::Key_K);
        auto* shortcut = new QShortcut(key, window);
        shortcut->setObjectName(QStringLiteral("qaflCommandPaletteShortcut"));
        shortcut->setContext(Qt::ApplicationShortcut);
        shortcut->setAutoRepeat(false);

        const auto actions = window->findChildren<QAction*>();
        const auto conflicts = std::make_shared<QSet<const QAction*>>();
        for (const auto other : actions) {
            const auto updateShortcut = [other, shortcut, key, conflicts] {
                const auto assigned = other->shortcuts();
                const bool conflictsWithPalette = std::any_of(assigned.cbegin(), assigned.cend(), [&key](const auto& sequence) {
                    return key.matches(sequence) != QKeySequence::NoMatch;
                });
                if (conflictsWithPalette) {
                    conflicts->insert(other);
                } else {
                    conflicts->remove(other);
                }
                shortcut->setEnabled(conflicts->isEmpty());
            };
            connect(other, &QAction::changed, shortcut, updateShortcut);
            connect(other, &QObject::destroyed, shortcut, [other, shortcut, conflicts] {
                if (conflicts->remove(other)) {
                    shortcut->setEnabled(conflicts->isEmpty());
                }
            });
            updateShortcut();
        }

        connect(shortcut, &QShortcut::activated, window, [window, palette] {
            if (!isActive() || !window->isActiveWindow() || QApplication::activePopupWidget()
                || QApplication::activeModalWidget()) {
                return;
            }
            palette->toggleFromShortcut();
        });
    }

    void QaflCommandPalette::openFor(MainWindow* window)
    {
        if (!window || !isActive() || QApplication::activeModalWidget()) {
            return;
        }
        if (auto* palette = window->findChild<QaflCommandPalette*>(QStringLiteral("qaflCommandPalette"))) {
            if (!palette->isVisible()) {
                palette->toggleFromShortcut();
            }
        }
    }

    void QaflCommandPalette::dismissFor(MainWindow* window)
    {
        if (!window) {
            return;
        }
        if (auto* palette = window->findChild<QaflCommandPalette*>(QStringLiteral("qaflCommandPalette"))) {
            palette->dismiss();
        }
    }

    void QaflCommandPalette::openCommands(MainWindow* window)
    {
        auto* palette = window ? window->findChild<QaflCommandPalette*>(QStringLiteral("qaflCommandPalette")) : nullptr;
        if (!palette || !isActive() || QApplication::activeModalWidget()) {
            return;
        }
        // The press that lands here closed the list on its way: it was meant to.
        const bool justClosed = palette->m_snapshot->pressedAway.isValid() && palette->m_snapshot->pressedAway.elapsed() < 400;
        palette->m_snapshot->pressedAway.invalidate();
        if (justClosed) {
            return;
        }
        const bool open = palette->isVisible() && palette->m_snapshot->browsing;
        palette->dismiss();
        if (open) {
            return;
        }
        palette->clearSearchSilently();
        palette->m_snapshot->browsing = true;
        palette->toggleFromShortcut();
    }

    QaflCommandPalette::QaflCommandPalette(MainWindow* window,
                                           DatabaseTabWidget* tabs,
                                           SearchWidget* searchWidget,
                                           QLineEdit* searchEdit)
        : QWidget(window, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus | Qt::NoDropShadowWindowHint)
        , m_window(window)
        , m_tabs(tabs)
        , m_searchWidget(searchWidget)
        , m_search(searchEdit)
        , m_card(new QFrame(this))
        , m_hint(new QLabel(m_card))
        , m_results(new QListView(m_card))
        , m_model(new Model(this))
        , m_snapshot(std::make_unique<Snapshot>())
    {
        setObjectName(QStringLiteral("qaflCommandPalette"));
        keepTextAtStart(m_search);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setAttribute(Qt::WA_TranslucentBackground);
        setFocusPolicy(Qt::NoFocus);

        m_card->setObjectName(QStringLiteral("qaflCommandCard"));
        m_results->setObjectName(QStringLiteral("qaflCommandResults"));
        m_hint->setObjectName(QStringLiteral("qaflCommandHint"));
        Type::apply(m_hint, Type::caption);
        m_hint->setWordWrap(true);
        m_hint->setContentsMargins(Metrics::s(16), Metrics::s(8), Metrics::s(16), Metrics::s(2));
        m_results->setFocusPolicy(Qt::NoFocus);
        m_results->setFrameShape(QFrame::NoFrame);
        m_results->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_results->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        m_results->setMouseTracking(true);
        m_results->setResizeMode(QListView::Adjust);
        m_results->viewport()->setAutoFillBackground(false);
        m_results->setModel(m_model);
        m_results->setItemDelegate(new PaletteDelegate(m_results, [this](const QModelIndex& idx) {
            return m_model->entryForIndex(idx);
        }));

        auto* debounce = new QTimer(this);
        debounce->setSingleShot(true);
        debounce->setInterval(35);
        connect(debounce, &QTimer::timeout, this, [this] {
            if (isVisible()) {
                updateResults();
            }
        });
        m_snapshot->debounceTimer = debounce;

        auto* totpTimer = new QTimer(this);
        totpTimer->setInterval(1000);
        connect(totpTimer, &QTimer::timeout, this, [this] {
            if (!isVisible()) {
                return;
            }
            for (int r = 0; r < m_model->rowCount(); ++r) {
                const QModelIndex idx = m_model->index(r);
                if (Entry* e = m_model->entryForIndex(idx); e && e->hasValidTotp()) {
                    m_results->viewport()->update(m_results->visualRect(idx));
                }
            }
        });
        m_snapshot->totpTimer = totpTimer;

        auto* layout = new QVBoxLayout(m_card);
        layout->setContentsMargins(Qafl::Metrics::margins(1, 7));
        layout->setSpacing(Qafl::Metrics::s(2));
        layout->addWidget(m_hint);
        layout->addWidget(m_results);

        hide();

        connect(m_search, &QLineEdit::textEdited, this, [this] {
            m_snapshot->userEditedInput = true;
            if (isActive() && !m_suppressInput && !isVisible() && !m_search->text().isEmpty()) {
                open();
            }
        });
        connect(m_search, &QLineEdit::textChanged, this, &QaflCommandPalette::handleSearchInput);
        connect(m_results, &QListView::clicked, this, [this](const QModelIndex& index) {
            activateResult(index, Operation::Select);
        });
        if (auto* save = m_searchWidget->findChild<QAction*>(QStringLiteral("saveIcon"))) {
            connect(save, &QAction::changed, this, &QaflCommandPalette::offerToKeepSearch);
            connect(m_search, &QLineEdit::textChanged, this, &QaflCommandPalette::offerToKeepSearch);
        }
        connect(m_tabs, &DatabaseTabWidget::currentChanged, this, &QaflCommandPalette::dismiss);
        connect(m_tabs, &DatabaseTabWidget::activeDatabaseChanged, this, &QaflCommandPalette::dismiss);
        connect(qApp, &QApplication::focusChanged, this, [this](QWidget*, QWidget* focused) {
            if (!isVisible() || !m_search) {
                return;
            }
            if (focused && focused != m_search && !m_search->isAncestorOf(focused)
                && focused != this && !isAncestorOf(focused)) {
                // The palette popover is a Tool window that does not accept focus; the
                // search field keeps focus while it is open. A change to another widget
                // inside the main window (e.g. the Safety page taking focus) must not
                // dismiss it — only a change outside the main window should.
                if (m_window && focused->window() == m_window) {
                    if (m_search->isVisible() && m_search->isEnabled()) {
                        m_search->setFocus(Qt::OtherFocusReason);
                    }
                    return;
                }
                dismissWith(DismissReason::KeepWindowActive);
            }
        });
        connect(qApp, &QGuiApplication::focusWindowChanged, this, [this](QWindow* focused) {
            if (!isVisible() || !m_window || !m_search) {
                return;
            }
            if (focused && focused == windowHandle()) {
                m_window->activateWindow();
                m_search->setFocus(Qt::OtherFocusReason);
            }
        });
        new ReturnFilter(this, m_search);
    }

    QaflCommandPalette::~QaflCommandPalette()
    {
        if (qApp) {
            qApp->removeEventFilter(this);
        }
        for (const auto& connection : m_databaseConnections) {
            disconnect(connection);
        }
        if (m_snapshot) {
            m_snapshot->clearCacheConnections();
        }
    }

    QAction* QaflCommandPalette::action(const char* name) const
    {
        if (!m_window || !name) {
            return nullptr;
        }
        const QByteArray key(name);
        auto it = m_snapshot->actionCache.constFind(key);
        if (it != m_snapshot->actionCache.constEnd()) {
            if (!it.value().isNull()) {
                return it.value().data();
            }
        }
        auto* found = m_window->findChild<QAction*>(QLatin1String(name));
        if (found) {
            m_snapshot->actionCache.insert(key, found);
        }
        return found;
    }

    void QaflCommandPalette::addHeading(QList<Row>& rows, const QString& title)
    {
        Row row;
        row.kind = RowKind::Heading;
        row.title = title;
        rows.append(std::move(row));
    }

    void QaflCommandPalette::addItem(QList<Row>& rows, const SearchItem& item, const QString& query)
    {
        Row row;
        row.kind = RowKind::Entry;
        row.title = item.title.isEmpty() ? QCoreApplication::translate("Qafl::Home", "Untitled") : item.title;
        row.username = item.username;
        row.host = item.host;
        row.entry = item.entry;
        QList<int> positions;
        if (!query.isEmpty() && fuzzyScore(item.titleKey, query, &positions) != NoMatch) {
            // Only the displayed matches need a map back to the original title.
            QList<int> offsets;
            offsets.reserve(item.title.size());
            normalized(item.title, &offsets);
            for (const int position : positions) {
                row.highlights.append(offsets.at(position));
            }
            row.highlights.erase(std::unique(row.highlights.begin(), row.highlights.end()), row.highlights.end());
        }
        rows.append(std::move(row));
    }

    // The best items for the text, and how many there are in all.
    int QaflCommandPalette::addMatchingItems(QList<Row>& rows, const QString& query) const
    {
        struct Match
        {
            const SearchItem* item;
            int score;
            size_t order;
        };
        const auto& entries = m_snapshot->entries;
        std::vector<Match> matches;
        matches.reserve(entries.size());
        for (size_t i = 0; i < entries.size(); ++i) {
            const auto& item = entries[i];
            const int title = fuzzyScore(item.titleKey, query);
            int other = qMax(fuzzyScore(item.usernameKey, query), fuzzyScore(item.hostKey, query));
            for (const auto& tag : item.tagKeys) {
                other = qMax(other, fuzzyScore(tag, query));
            }
            if (title != NoMatch || other != NoMatch) {
                matches.push_back({&item, qMax(title == NoMatch ? NoMatch : title + 12, other), i});
            }
        }
        const size_t shown = std::min<size_t>(matches.size(), MaximumQueryItems);
        std::partial_sort(matches.begin(), matches.begin() + static_cast<std::ptrdiff_t>(shown), matches.end(),
                          [](const Match& a, const Match& b) {
                              return a.score != b.score ? a.score > b.score : a.order < b.order;
                          });
        for (size_t i = 0; i < shown; ++i) {
            addItem(rows, *matches[i].item, query);
        }
        return static_cast<int>(matches.size());
    }

    // Before anything is typed: the favorites, then what changed last.
    void QaflCommandPalette::addOftenUsed(QList<Row>& rows) const
    {
        const auto& entries = m_snapshot->entries;
        int shown = 0;
        for (const auto& item : entries) {
            if (item.favorite && shown < MaximumOftenFavorites) {
                if (shown++ == 0) {
                    addHeading(rows, tr("Favorites"));
                }
                addItem(rows, item, {});
            }
        }
        bool headed = false;
        for (const auto& item : entries) {
            if (item.favorite || shown >= MaximumOften) {
                continue;
            }
            if (!std::exchange(headed, true)) {
                addHeading(rows, tr("Recent"));
            }
            addItem(rows, item, {});
            ++shown;
        }
        addHeading(rows, tr("Commands"));
        Row all;
        all.kind = RowKind::Action;
        all.title = tr("Look through the commands");
        all.icon = icons()->icon(QStringLiteral("list"));
        all.command = Command::AllCommands;
        all.hint = QStringLiteral(">");
        rows.append(std::move(all));
    }

    // The commands under what they are about: the ones people look for, or every one of them.
    void QaflCommandPalette::addCommandList(QList<Row>& rows, bool everything) const
    {
        const auto& commands = m_snapshot->commands;
        int area = -1;
        bool left = false;
        for (const auto& command : commands) {
            if (!everything && !command.common) {
                left = true;
                continue;
            }
            if (area != static_cast<int>(command.area)) {
                area = static_cast<int>(command.area);
                addHeading(rows, areaTitle(area));
            }
            rows.append(command);
        }
        if (left) {
            Row all;
            all.kind = RowKind::Action;
            all.title = tr("Every command");
            all.icon = icons()->icon(QStringLiteral("ellipsis"));
            all.command = Command::AllCommands;
            rows.append(std::move(all));
        }
    }

    void QaflCommandPalette::addNothingFound(QList<Row>& rows, const QString& typed, bool commandsOnly) const
    {
        Row nothing;
        nothing.kind = RowKind::Nothing;
        // The text keeps its own direction inside the sentence.
        nothing.title = tr("Nothing matches “%1”").arg(quoted(typed));
        nothing.detail = commandsOnly ? tr("Try another word for it. Backspace brings all the commands back.")
                                      : tr("Qafl looked in titles, usernames, websites and tags.");
        rows.append(std::move(nothing));
    }

    // A pasted one-time code looks for the item it belongs to.
    void QaflCommandPalette::showCodeTargets()
    {
        const QString query = normalized(m_search->text().trimmed());
        QList<Row> rows;
        if (m_snapshot->choosingTotpTarget) {
            for (const auto& item : m_snapshot->entries) {
                if (query.isEmpty() || fuzzyScore(item.titleKey, query) != NoMatch
                    || fuzzyScore(item.usernameKey, query) != NoMatch || fuzzyScore(item.hostKey, query) != NoMatch) {
                    addItem(rows, item, query);
                }
            }
            m_hint->setText(rows.isEmpty() ? tr("No matching items.") : tr("Choose an item for the one-time code."));
        } else {
            Row attach;
            attach.kind = RowKind::Action;
            attach.title = tr("Attach one-time code to an item…");
            attach.icon = icons()->icon("totp");
            attach.command = Command::Choose2fa;
            rows.append(std::move(attach));
        }
        m_hint->setVisible(m_snapshot->choosingTotpTarget);
        present(std::move(rows));
    }

    void QaflCommandPalette::updateResults()
    {
        const Qafl::Trace::Scope trace("palette-search-apply");
        m_snapshot->reading.clear();
        if (m_snapshot->pastedTotp) {
            showCodeTargets();
            return;
        }
        const QString typed = m_search->text().trimmed();
        const bool marked = typed.startsWith(QLatin1Char('>'));
        const bool commandsOnly = marked || m_snapshot->browsing;
        const QString words = marked ? typed.mid(1).trimmed() : typed;
        const bool vaultOpen = m_database && !m_database->isLocked();
        auto* newItem = action("actionEntryNew");
        const bool canAdd = !commandsOnly && newItem && newItem->isEnabled();
        QList<Row> rows;

        if (words.isEmpty()) {
            if (commandsOnly || !vaultOpen) {
                addCommandList(rows, m_snapshot->everything);
            } else {
                addOftenUsed(rows);
            }
        } else {
            const QUrl website(typed, QUrl::StrictMode);
            const bool websitePaste = canAdd && website.isValid() && !website.host().isEmpty()
                                      && (website.scheme() == u"https" || website.scheme() == u"http");
            if (websitePaste) {
                Row login;
                login.kind = RowKind::Action;
                login.title = tr("Create login for %1").arg(website.host());
                login.prefillTitle = website.host();
                login.icon = icons()->icon("web");
                login.command = Command::Website;
                rows.append(std::move(login));
            }

            QList<Row> items;
            QList<Row> commands;
            int matches = 0;
            const auto look = [&](const QString& text) {
                const auto query = normalized(text);
                matches = commandsOnly ? 0 : addMatchingItems(items, query);
                commands = matchingCommands(query, commandsOnly);
                return matches > 0 || !commands.isEmpty();
            };
            bool found = look(words);
            if (!found && !websitePaste && words.size() > 1) {
                // Only now: the same keys may have been meant for the keyboard of the other language.
                for (const auto& reading : otherLayout(words)) {
                    if (look(reading)) {
                        found = true;
                        m_snapshot->reading = reading;
                        Row note;
                        note.kind = RowKind::Note;
                        note.title = tr("Nothing for “%1”. Showing “%2”, the same keys in the other language.")
                                         .arg(quoted(typed), quoted(reading));
                        rows.append(std::move(note));
                        break;
                    }
                }
            }
            if (!found && !websitePaste) {
                addNothingFound(rows, typed, commandsOnly);
            }
            if (!items.isEmpty()) {
                addHeading(rows, tr("Items"));
                rows.append(std::move(items));
                if (matches > MaximumQueryItems) {
                    Row all;
                    all.kind = RowKind::Action;
                    all.title = tr("Show all %n matching items", nullptr, matches);
                    all.command = Command::ShowAll;
                    all.icon = icons()->icon(QStringLiteral("system-search"));
                    rows.append(std::move(all));
                }
            }
            if (!commandsOnly && commands.size() > MaximumQueryCommands) {
                commands.resize(MaximumQueryCommands);
            }
            if (canAdd && !websitePaste) {
                Row create;
                create.kind = RowKind::Action;
                create.title = tr("New item “%1”").arg(typed);
                create.prefillTitle = typed;
                create.command = Command::NewItemNamed;
                create.icon = newItem->icon();
                commands.append(std::move(create));
            }
            if (!found && vaultOpen && !commandsOnly && !websitePaste) {
                // The list's own search reads more than this one, which never opens the notes.
                Row deeper;
                deeper.kind = RowKind::Action;
                deeper.title = tr("Look in notes and other fields too");
                deeper.command = Command::ShowAll;
                deeper.icon = icons()->icon(QStringLiteral("system-search"));
                commands.append(std::move(deeper));
            }
            if (!commands.isEmpty()) {
                if (found || websitePaste) {
                    addHeading(rows, tr("Commands"));
                }
                rows.append(std::move(commands));
            }
        }

        const bool locked = m_database && m_database->isLocked();
        m_hint->setText(locked        ? tr("Unlock this vault to search its items.")
                        : !m_database ? tr("Open a vault to search its items.")
                                      : QString());
        m_hint->setVisible(!m_hint->text().isEmpty());
        present(std::move(rows));
    }

    void QaflCommandPalette::present(QList<Row> rows)
    {
        m_model->replace(std::move(rows));
        if (m_model->hasAnyTotpEntry()) {
            if (!m_snapshot->totpTimer->isActive()) {
                m_snapshot->totpTimer->start();
            }
        } else {
            m_snapshot->totpTimer->stop();
        }
        updateGeometryForWindow();
        moveSelection(1);
        m_results->scrollToTop();
    }

    void QaflCommandPalette::moveSelection(int offset)
    {
        const int step = offset > 0 ? 1 : -1;
        auto index = m_results->currentIndex();
        int position = index.isValid() ? index.row() : (step > 0 ? -1 : m_model->rowCount());
        for (int remaining = qAbs(offset); remaining > 0; --remaining) {
            do {
                position += step;
            } while (position >= 0 && position < m_model->rowCount()
                     && !isPickable(m_model->row(m_model->index(position)).kind));
            if (position < 0 || position >= m_model->rowCount()) {
                break;
            }
            index = m_model->index(position);
        }
        if (index.isValid()) {
            m_results->setCurrentIndex(index);
            // The heading over the first row of a group comes into view with it.
            const int above = index.row() - 1;
            if (above >= 0 && m_model->row(m_model->index(above)).kind == RowKind::Heading) {
                m_results->scrollTo(m_model->index(above));
            }
            m_results->scrollTo(index);
        }
    }

    bool QaflCommandPalette::eventFilter(QObject* object, QEvent* event)
    {
        if (!isVisible() || !m_window || !m_search) {
            return false;
        }
        const auto type = event->type();
        if (object == m_results->viewport()) {
            if (type == QEvent::MouseMove) {
                const auto* mouse = static_cast<QMouseEvent*>(event);
                const QPoint point = mouse->position().toPoint();
                const QModelIndex idx = m_results->indexAt(point);
                const int quickCap = copyUnder(m_results, idx, m_model->entryForIndex(idx), point);
                if (idx != m_snapshot->hoveredIndex || quickCap != m_snapshot->hoveredQuickCap) {
                    if (m_snapshot->hoveredIndex.isValid()) {
                        m_results->viewport()->update(m_results->visualRect(m_snapshot->hoveredIndex));
                    }
                    if (idx.isValid()) {
                        m_results->viewport()->update(m_results->visualRect(idx));
                    }
                    m_snapshot->hoveredIndex = idx;
                    m_snapshot->hoveredQuickCap = quickCap;
                    m_results->viewport()->setCursor(quickCap ? Qt::PointingHandCursor : Qt::ArrowCursor);
                }
            } else if (type == QEvent::Leave) {
                if (m_snapshot->hoveredIndex.isValid()) {
                    m_results->viewport()->update(m_results->visualRect(m_snapshot->hoveredIndex));
                    m_snapshot->hoveredIndex = QPersistentModelIndex();
                    m_snapshot->hoveredQuickCap = 0;
                }
            } else if (type == QEvent::ToolTip) {
                const auto* help = static_cast<QHelpEvent*>(event);
                const auto index = m_results->indexAt(help->pos());
                if (const int quick = copyUnder(m_results, index, m_model->entryForIndex(index), help->pos())) {
                    QToolTip::showText(help->globalPos(),
                                       quick == PasswordCopy ? tr("Copy password") : tr("Copy one-time code"),
                                       m_results);
                    return true;
                }
            } else if (type == QEvent::MouseButtonPress || type == QEvent::MouseButtonRelease
                       || type == QEvent::MouseButtonDblClick) {
                const auto* mouse = static_cast<QMouseEvent*>(event);
                if (mouse->button() == Qt::LeftButton) {
                    const auto point = mouse->position().toPoint();
                    const auto index = m_results->indexAt(point);
                    const int quick = copyUnder(m_results, index, m_model->entryForIndex(index), point);
                    if (type != QEvent::MouseButtonRelease) {
                        m_pressedQuickAction = quick;
                        m_pressedQuickIndex = quick ? index : QModelIndex();
                        return quick != 0;
                    }
                    if (const int pressed = std::exchange(m_pressedQuickAction, 0)) {
                        if (std::exchange(m_pressedQuickIndex, QPersistentModelIndex()) == index && quick == pressed) {
                            activateResult(index, quick == PasswordCopy ? Operation::CopyPassword : Operation::CopyTotp);
                        }
                        return true;
                    }
                }
            }
        }
        if (object == m_window) {
            switch (type) {
            case QEvent::Move:
            case QEvent::Resize:
                updateGeometryForWindow();
                return false;
            case QEvent::Hide:
            case QEvent::StyleChange:
                dismissWith(DismissReason::External);
                return false;
            case QEvent::WindowDeactivate:
                if (QGuiApplication::focusWindow() == windowHandle() || QApplication::activeWindow() == this) {
                    m_window->activateWindow();
                    m_search->setFocus(Qt::OtherFocusReason);
                } else {
                    dismissWith(DismissReason::External);
                }
                return false;
            default: break;
            }
        }
        if (object == m_search) {
            switch (type) {
            case QEvent::Move:
            case QEvent::Resize:
                updateGeometryForWindow();
                return false;
            case QEvent::ShortcutOverride: {
                auto* keyEvent = static_cast<QKeyEvent*>(event);
                if (isPopoverShortcut(keyEvent)) {
                    event->accept();
                    return true;
                }
                return false;
            }
            case QEvent::KeyPress:
                return handleKey(static_cast<QKeyEvent*>(event));
            default: break;
            }
        }
        if (object == this) {
            if (type == QEvent::Close) {
                dismissWith(DismissReason::External);
                return false;
            }
            if (type == QEvent::WindowActivate || type == QEvent::FocusIn) {
                m_window->activateWindow();
                m_search->setFocus(Qt::OtherFocusReason);
                return false;
            }
        }
        if (type != QEvent::ShortcutOverride && type != QEvent::KeyPress && type != QEvent::MouseButtonPress) {
            return false;
        }
        if (const auto* widget = qobject_cast<QWidget*>(object)) {
            if (widget == this || isAncestorOf(widget)) {
                if (type == QEvent::ShortcutOverride) {
                    auto* keyEvent = static_cast<QKeyEvent*>(event);
                    if (isPopoverShortcut(keyEvent)) {
                        event->accept();
                        return true;
                    }
                    return false;
                }
                return type == QEvent::KeyPress && handleKey(static_cast<QKeyEvent*>(event));
            }
            if (type == QEvent::MouseButtonPress && widget != m_search && !m_search->isAncestorOf(widget)
                && widget->window() == m_window) {
                const bool sameButton = m_snapshot->browsing && widget->objectName() == QLatin1String("qaflMore");
                dismissWith(DismissReason::KeepWindowActive);
                if (sameButton) {
                    m_snapshot->pressedAway.start();
                }
                return false;
            }
        }
        return false;
    }

    bool QaflCommandPalette::handleKey(QKeyEvent* event)
    {
        const auto key = event->key();
        const auto modifiers = event->modifiers() & ~Qt::KeypadModifier;
        if (modifiers == Qt::ControlModifier) {
            if (key == Qt::Key_K) {
                dismissWith(DismissReason::RestoreSearchFocus);
                return true;
            }
            const auto copy = [this, event](Operation operation) {
                if (!event->isAutoRepeat()) {
                    activateResult(m_results->currentIndex(), operation);
                }
                return true;
            };
            switch (key) {
            case Qt::Key_B: return copy(Operation::CopyUsername);
            case Qt::Key_C: return copy(Operation::CopyPassword);
            case Qt::Key_U: return copy(Operation::CopyUrl);
            case Qt::Key_T: return copy(Operation::CopyTotp);
            default: return false;
            }
        }
        if (modifiers == Qt::ShiftModifier && (key == Qt::Key_Return || key == Qt::Key_Enter)) {
            activateResult(m_results->currentIndex(), Operation::OpenUrl);
            return true;
        }
        if (key == Qt::Key_Tab || key == Qt::Key_Backtab) {
            dismissWith(DismissReason::KeepWindowActive);
            return false;
        }
        if (modifiers != Qt::NoModifier) {
            return false;
        }
        switch (key) {
        case Qt::Key_Escape: dismissWith(DismissReason::RestoreSearchFocus); return true;
        case Qt::Key_Up: moveSelection(-1); return true;
        case Qt::Key_Down: moveSelection(1); return true;
        case Qt::Key_PageUp:
        case Qt::Key_PageDown: {
            const int page = qBound(1, m_results->viewport()->height() / rowHeight(RowKind::Entry), MaximumVisibleRows);
            moveSelection(key == Qt::Key_PageUp ? -page : page);
            return true;
        }
        case Qt::Key_Home: moveSelection(-m_model->rowCount() - 1); return true;
        case Qt::Key_End: moveSelection(m_model->rowCount() + 1); return true;
        case Qt::Key_Return:
        case Qt::Key_Enter:
            if (!m_results->currentIndex().isValid()) {
                if (!m_search->text().trimmed().isEmpty()) {
                    applyListSearch(m_search->text());
                    return true;
                }
                return false;
            }
            activateResult(m_results->currentIndex(), Operation::Select);
            return true;
        default: return false;
        }
    }

    void QaflCommandPalette::showDatabasePage()
    {
        for (const auto* name : {"actionSettings", "actionPasswordGenerator"}) {
            if (auto* existing = action(name); existing && existing->isChecked()) {
                existing->trigger();
                break;
            }
        }
    }

    // Opens the item in the window, leaving an open editor through its own question.
    bool QaflCommandPalette::goTo(DatabaseWidget* widget, Entry* item)
    {
        const QPointer<DatabaseWidget> database(widget);
        const QPointer<Entry> entry(item);
        if (!database || database->isLocked()) {
            return false;
        }
        if (database->isEntryEditActive() || database->isGroupEditActive()) {
            // Use the editor's Cancel path, including its Save/Discard/Cancel prompt for unsaved changes.
            QMetaObject::invokeMethod(database->currentWidget(), "cancel", Qt::DirectConnection);
            if (!database || !database->isEntryViewActive() || !entry || !entry->group()) {
                return false;
            }
        }
        if (!database->isEntryViewActive()) {
            database->switchToMainView();
        }
        Shell::showList(database);
        {
            const QScopedValueRollback suppress(m_suppressInput, true);
            database->endSearch();
        }
        database->groupView()->setCurrentGroup(entry->group());
        auto* view = database->entryView();
        Cards::resetTypeFilter(view);
        view->setCurrentEntry(entry);
        if (database->currentSelectedEntry() != entry) {
            return false;
        }
        view->scrollTo(view->indexFromEntry(entry));
        view->setFocus(Qt::ShortcutFocusReason);
        return true;
    }

    void QaflCommandPalette::showItem(MainWindow* window, DatabaseWidget* database, Entry* entry)
    {
        auto* palette = window ? window->findChild<QaflCommandPalette*>(QStringLiteral("qaflCommandPalette")) : nullptr;
        if (!palette || !database || !entry || !palette->m_tabs) {
            return;
        }
        palette->dismiss();
        palette->clearSearchSilently();
        palette->m_tabs->setCurrentWidget(database);
        palette->showDatabasePage();
        palette->goTo(database, entry);
    }

    void QaflCommandPalette::activateResult(const QModelIndex& index, Operation operation)
    {
        if (!index.isValid() || !isActive()) {
            return;
        }
        const auto row = m_model->row(index);
        if (!isPickable(row.kind)) {
            return;
        }
        const auto database = m_database;
        if (!row.entry) {
            if (operation != Operation::Select) {
                return;
            }
            if (row.command == Command::ShowAll) {
                applyListSearch(m_snapshot->reading.isEmpty() ? m_search->text() : m_snapshot->reading);
                return;
            }
            if (row.command == Command::AllCommands) {
                m_snapshot->everything = row.hint.isEmpty(); // the row with a hint opens the short list
                browse();
                updateResults();
                return;
            }
            if (row.command == Command::Choose2fa) {
                m_snapshot->choosingTotpTarget = true;
                updateResults();
                return;
            }
            const auto query = m_search->text().trimmed();
            dismiss();
            clearSearchSilently();
            if (row.command == Command::OpenMenu) {
                if (row.menu) {
                    row.menu->popup(m_search->mapToGlobal(QPoint(0, m_search->height() + Metrics::s(4))));
                }
            } else if (row.command == Command::Website) {
                showDatabasePage();
                NewItem::createLoginForWebsite(action("actionEntryNew"), row.prefillTitle, query);
            } else if (row.command == Command::ToggleTheme) {
                if (auto* theme = action(kpxcApp->isDarkTheme() ? "actionThemeLight" : "actionThemeDark")) {
                    theme->trigger();
                }
            } else if (row.command == Command::ToggleSidebar) {
                if (auto* railCollapse = m_window->findChild<QToolButton*>(QStringLiteral("qaflRailCollapse"))) {
                    railCollapse->click();
                }
            } else if (row.command == Command::Zoom) {
                const int target = Settings::uiZoomPercent() == 110 ? 100 : 110;
                Settings::setUiZoomPercent(target);
                Application::applyFontSize();
            } else if (row.command == Command::Language) {
                const bool arabic = Settings::uiLocale().language() == QLocale::Arabic;
                config()->set(Config::GUI_Language, arabic ? QStringLiteral("en_US") : QStringLiteral("ar"));
                m_window->restartApp(tr("Restart Qafl to apply the new language?"));
            } else if (row.command == Command::NewItemNamed) {
                const QString title = row.prefillTitle;
                showDatabasePage();
                NewItem::createNamedLogin(action("actionEntryNew"), title);
            } else if (row.action && row.action->isEnabled()) {
                row.action->trigger();
            } else if (row.command == Command::SwitchStyle) {
                using Settings::ListStyle;
                Settings::setListStyle(Settings::listStyle() == ListStyle::Cards ? ListStyle::Columns
                                                                                 : ListStyle::Cards);
            } else if (row.command == Command::Unlock && database && database->isLocked()) {
                showDatabasePage();
                auto* page = database->currentWidget();
                auto* field = page->findChild<PasswordWidget*>(QStringLiteral("editPassword"));
                if (field && field->isVisible()) {
                    field->setFocus(Qt::ShortcutFocusReason);
                } else if (auto* quickUnlock = page->findChild<QWidget*>(QStringLiteral("quickUnlockButton"))) {
                    quickUnlock->setFocus(Qt::ShortcutFocusReason);
                }
            }
            return;
        }

        if (!database || database != m_tabs->currentDatabaseWidget() || database->isLocked()
            || !row.entry->group() || row.entry->isRecycled()
            || (operation == Operation::CopyPassword && row.entry->password().isEmpty())
            || (operation == Operation::CopyTotp && !row.entry->hasValidTotp())) {
            return;
        }
        if (m_snapshot->choosingTotpTarget) {
            if (operation != Operation::Select) {
                return;
            }
            const auto settings = m_snapshot->pastedTotp;
            dismiss();
            clearSearchSilently();
            if (row.entry->hasTotp()
                && MessageBox::question(m_window, tr("Replace one-time code?"), tr("This item already has a one-time code."),
                                        MessageBox::Yes | MessageBox::Cancel, MessageBox::Cancel) != MessageBox::Yes) {
                return;
            }
            if (database && database == m_tabs->currentDatabaseWidget() && !database->isLocked()
                && row.entry && !row.entry->isRecycled()) {
                row.entry->setTotp(settings);
                Motion::showToast(m_window, tr("One-time code attached"));
            }
            return;
        }
        dismiss();
        clearSearchSilently();
        showDatabasePage();
        if (!database || !row.entry || !goTo(database, row.entry)) {
            return;
        }

        Motion::CopiedField copied = Motion::CopiedField::Value;
        switch (operation) {
        case Operation::CopyUsername: database->copyUsername(); copied = Motion::CopiedField::Username; break;
        case Operation::CopyPassword: database->copyPassword(); copied = Motion::CopiedField::Password; break;
        case Operation::CopyUrl: database->copyURL(); copied = Motion::CopiedField::Website; break;
        case Operation::CopyTotp: database->copyTotp(); copied = Motion::CopiedField::OneTimeCode; break;
        case Operation::OpenUrl:
            if (auto* existing = action("actionEntryOpenUrl"); existing && existing->isEnabled()) {
                existing->trigger();
            }
            return;
        case Operation::Select: return;
        }
        Motion::showCopiedToast(m_window, copied);
    }
} // namespace Qafl
