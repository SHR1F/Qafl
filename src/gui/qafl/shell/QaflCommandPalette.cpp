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
            return {0, rowHeight(kind)};
        }

        void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
        {
            painter->save();
            painter->setClipRect(option.rect);
            painter->setRenderHint(QPainter::Antialiasing);
            const auto colors = Qafl::current();
            const auto kind = static_cast<RowKind>(index.data(KindRole).toInt());
            const auto title = index.data().toString();

            if (kind == RowKind::Heading) {
                const QRect rect =
                    option.rect.adjusted(Qafl::Metrics::s(16), Qafl::Metrics::s(2), Qafl::Metrics::s(-16), 0);
                drawText(painter, QStyle::visualRect(option.direction, option.rect, rect), title,
                         Qafl::Type::caption(), QColor(colors.textSecondary), option.direction);
                painter->restore();
                return;
            }

            const bool selected = option.state.testFlag(QStyle::State_Selected);
            const bool hovered = !selected && option.state.testFlag(QStyle::State_MouseOver);

            if (kind == RowKind::FooterAction) {
                painter->setPen(Qt::NoPen);
                painter->setBrush(QColor(colors.borderSubtle));
                painter->drawRect(QRect(option.rect.left() + 1, option.rect.top() + 2, option.rect.width() - 2, 1));

                const QRect rect =
                    option.rect.adjusted(Qafl::Metrics::s(6), Qafl::Metrics::s(5), Qafl::Metrics::s(-6), -1);
                const auto visual = [&option, &rect](const QRect& logical) {
                    return QStyle::visualRect(option.direction, rect, logical);
                };
                if (selected || hovered) {
                    painter->setPen(Qt::NoPen);
                    painter->setBrush(QColor(selected ? colors.accent : colors.bgControlHover));
                    painter->drawRoundedRect(rect, Qafl::Metrics::sf(7), Qafl::Metrics::sf(7));
                }
                const QColor fg(selected ? colors.accentOn : colors.textSecondary);
                const QRect iconRect =
                    visual(QRect(rect.left() + 10, rect.center().y() - 7, Qafl::Metrics::s(14), Qafl::Metrics::s(14)));
                drawTintedIcon(painter, index.data(Qt::DecorationRole).value<QIcon>(), iconRect, fg);

                const auto font = Qafl::Type::caption();
                const auto hint = index.data(HintRole).toString();
                QRect labelRect = rect.adjusted(Qafl::Metrics::s(32), 0, Qafl::Metrics::s(-10), 0);
                if (!hint.isEmpty()) {
                    const int labelNeed = QFontMetrics(font).horizontalAdvance(title) + 12;
                    const int availableForHint = labelRect.width() - labelNeed;
                    if (availableForHint >= 80) {
                        const int hintW = qMin(availableForHint, QFontMetrics(font).horizontalAdvance(hint) + 4);
                        const QRect hintLogical(labelRect.right() - hintW + 1, labelRect.top(), hintW, labelRect.height());
                        drawText(painter, visual(hintLogical), hint, font, fg, option.direction);
                        labelRect.adjust(0, 0, -hintW - 10, 0);
                    }
                }
                drawText(painter, visual(labelRect), title, font, fg, option.direction);
                painter->restore();
                return;
            }

            const QRect rect = option.rect.adjusted(Qafl::Metrics::s(6), 1, Qafl::Metrics::s(-6), -1);
            const auto visual = [&option, &rect](const QRect& logical) {
                return QStyle::visualRect(option.direction, rect, logical);
            };
            if (selected || hovered) {
                painter->setPen(Qt::NoPen);
                painter->setBrush(QColor(selected ? colors.accent : colors.bgControlHover));
                painter->drawRoundedRect(rect, Qafl::Metrics::sf(7), Qafl::Metrics::sf(7));
            }

            const QColor primary(selected ? colors.accentOn : colors.textPrimary);
            const QColor secondary(selected ? colors.accentOn : colors.textSecondary);

            const QRect iconSlot(rect.left() + 10, rect.center().y() - PopoverTileSize / 2,
                                 PopoverTileSize, PopoverTileSize);
            const auto decoration = index.data(Qt::DecorationRole);
            if (decoration.metaType().id() == QMetaType::QPixmap) {
                const auto pixmap = decoration.value<QPixmap>();
                const auto area = visual(iconSlot);
                const auto size = pixmap.deviceIndependentSize();
                if (size.width() <= PopoverTileSize && size.height() <= PopoverTileSize) {
                    painter->drawPixmap(QPointF(area.center()) - QPointF(size.width(), size.height()) / 2.0, pixmap);
                } else {
                    painter->drawPixmap(area, pixmap);
                }
            } else {
                const auto area = visual(iconSlot).adjusted(
                    Qafl::Metrics::s(3), Qafl::Metrics::s(3), Qafl::Metrics::s(-3), Qafl::Metrics::s(-3));
                const auto icon = decoration.value<QIcon>();
                if (selected) {
                    drawTintedIcon(painter, icon, area, QColor(colors.accentOn));
                } else {
                    icon.paint(painter, area);
                }
            }

            QRect textRect = rect.adjusted(Qafl::Metrics::s(42), 0, Qafl::Metrics::s(-10), 0);
            const int capabilities = kind == RowKind::Entry ? index.data(CopyCapabilitiesRole).toInt() : 0;
            if (kind == RowKind::Entry && (selected || hovered)) {
                const auto* view = static_cast<const QListView*>(parent());
                const auto mouse = view->viewport()->mapFromGlobal(QCursor::pos());
                for (const auto& action : quickActions) {
                    if (!(capabilities & action.capability)) {
                        continue;
                    }
                    const auto button = visual(quickActionRect(rect, action.capability, capabilities));
                    painter->setPen(QPen(primary));
                    painter->setBrush(button.contains(mouse) ? QColor(selected ? colors.accentHover : colors.bgSurface)
                                                            : Qt::NoBrush);
                    painter->drawRoundedRect(button.adjusted(0, 0, -1, -1),
                                             Qafl::Metrics::sf(Qafl::Metrics::RadiusControl),
                                             Qafl::Metrics::sf(Qafl::Metrics::RadiusControl));
                    drawTintedIcon(
                        painter,
                        icons()->icon(QLatin1String(action.icon)),
                        button.adjusted(
                            Qafl::Metrics::s(6), Qafl::Metrics::s(6), Qafl::Metrics::s(-6), Qafl::Metrics::s(-6)),
                        primary);
                    textRect.adjust(0, 0, -Qafl::Metrics::s(32), 0);
                }
            }

            // Paint live TOTP code + mini countdown ring directly from Entry* (never stored in model roles).
            if (kind == RowKind::Entry && (capabilities & TotpCopy) && m_entryResolver) {
                if (Entry* entry = m_entryResolver(index); entry && entry->hasValidTotp()) {
                    const QString code = entry->totp();
                    const auto settings = entry->totpSettings();
                    const int step = (settings && settings->step > 0) ? int(settings->step) : 30;
                    const qint64 nowSec = QDateTime::currentSecsSinceEpoch();
                    const int remaining = step - int(nowSec % step);
                    const int codeW = QFontMetrics(Qafl::Type::mono()).horizontalAdvance(formatTotpCode(code));
                    const int chipW = Qafl::Metrics::s(6 + 12 + 5) + codeW + Qafl::Metrics::s(6);
                    if (textRect.width() >= chipW + Qafl::Metrics::s(120)) {
                        const QRect chipLogical(textRect.right() - chipW + 1, rect.top(), chipW, rect.height());
                        drawLiveTotpChip(painter, visual(chipLogical), code, remaining, step, selected, colors);
                        textRect.adjust(0, 0, -chipW - Qafl::Metrics::s(8), 0);
                    }
                }
            }

            const auto shortcut = index.data(ShortcutRole).toString();
            if (!shortcut.isEmpty()) {
                const auto shortcutFont = Qafl::Type::caption();
                const int width = QFontMetrics(shortcutFont).horizontalAdvance(shortcut) + 2;
                const auto shortcutRect = QRect(textRect.right() - width + 1, rect.top(), width, rect.height());
                drawText(painter, visual(shortcutRect), shortcut, shortcutFont, secondary, Qt::LeftToRight);
                textRect.adjust(0, 0, -width - Qafl::Metrics::s(12), 0);
            }

            const auto highlights = index.data(HighlightsRole).value<QList<int>>();
            if (kind == RowKind::Entry) {
                const auto titleFont = Qafl::Type::bodyStrong();
                const auto username = index.data(UsernameRole).toString();
                const auto host = index.data(HostRole).toString();
                QString metadata;
                if (!username.isEmpty() && !host.isEmpty()) {
                    // Keep emails/usernames and domains left-to-right inside RTL text.
                    metadata = QStringLiteral(" — \u2068%1\u2069 · \u2066%2\u2069").arg(username, host);
                } else if (!username.isEmpty()) {
                    metadata = QStringLiteral(" — \u2068%1\u2069").arg(username);
                } else if (!host.isEmpty()) {
                    metadata = QStringLiteral(" — \u2066%1\u2069").arg(host);
                }
                if (metadata.isEmpty()) {
                    drawText(painter, visual(textRect), title, titleFont, primary, option.direction,
                             highlights, selected);
                } else {
                    const auto metaFont = Qafl::Type::caption();
                    const int fullTitleW = QFontMetrics(titleFont).horizontalAdvance(title) + 2;
                    const int metaW = QFontMetrics(metaFont).horizontalAdvance(metadata) + 4;
                    const int maxTitleW = qMax(textRect.width() * 3 / 5, textRect.width() - metaW);
                    const int titleW = qMin(textRect.width(), qMin(fullTitleW, maxTitleW));
                    const QRect titleLogical(textRect.left(), textRect.top(), titleW, textRect.height());
                    const QRect metaLogical(textRect.left() + titleW, textRect.top(),
                                            qMax(0, textRect.width() - titleW), textRect.height());
                    drawText(painter, visual(titleLogical), title, titleFont, primary, option.direction,
                             highlights, selected);
                    drawText(painter, visual(metaLogical), metadata, metaFont, secondary, option.direction);
                }
            } else {
                drawText(painter, visual(textRect), title, Qafl::Type::body(), primary, option.direction,
                         highlights, selected);
            }
            painter->restore();
        }

    private:
        static void drawText(QPainter* painter,
                             const QRect& rect,
                             const QString& text,
                             const QFont& font,
                             const QColor& color,
                             Qt::LayoutDirection direction,
                             const QList<int>& highlights = {},
                             bool selected = false)
        {
            if (rect.width() <= 0 || text.isEmpty()) {
                return;
            }
            const auto visibleText = QFontMetrics(font).elidedText(text, Qt::ElideRight, rect.width());
            QTextLayout layout(visibleText, font);
            QTextOption textOption;
            textOption.setTextDirection(direction);
            textOption.setAlignment(direction == Qt::RightToLeft ? Qt::AlignRight : Qt::AlignLeft);
            layout.setTextOption(textOption);

            QList<QTextLayout::FormatRange> formats;
            for (int position : highlights) {
                if (position >= visibleText.size() || visibleText.at(position) != text.at(position)) {
                    break;
                }
                const int length = text.at(position).isHighSurrogate() ? 2 : 1;
                QTextCharFormat format;
                if (selected) {
                    format.setFontUnderline(true);
                } else {
                    format.setForeground(QColor(Qafl::current().accentSubtleText));
                }
                formats.append({position, length, format});
            }
            layout.setFormats(formats);
            layout.beginLayout();
            auto line = layout.createLine();
            if (line.isValid()) {
                line.setLineWidth(rect.width());
                painter->setPen(color);
                line.draw(painter, QPointF(rect.left(), rect.top() + (rect.height() - line.height()) / 2.0));
            }
            layout.endLayout();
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
        , m_footer(new QLabel(m_card))
        , m_model(new Model(this))
        , m_snapshot(std::make_unique<Snapshot>())
    {
        setObjectName(QStringLiteral("qaflCommandPalette"));
        setAttribute(Qt::WA_ShowWithoutActivating);
        setAttribute(Qt::WA_TranslucentBackground);
        setFocusPolicy(Qt::NoFocus);

        m_card->setObjectName(QStringLiteral("qaflCommandCard"));
        m_results->setObjectName(QStringLiteral("qaflCommandResults"));
        m_hint->setObjectName(QStringLiteral("qaflCommandHint"));
        m_footer->setObjectName(QStringLiteral("qaflCommandFooter"));
        Type::apply(m_hint, Type::caption);
        Type::apply(m_footer, Type::caption);
        m_hint->setWordWrap(true);
        m_footer->setWordWrap(true);
        m_results->setFocusPolicy(Qt::NoFocus);
        m_results->setFrameShape(QFrame::NoFrame);
        m_results->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_results->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        m_results->setMouseTracking(true);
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
        layout->addWidget(m_footer);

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

    void QaflCommandPalette::updateResults()
    {
        const Qafl::Trace::Scope trace("palette-search-apply");
        struct Match
        {
            const SearchItem* item;
            int score;
            size_t order;
        };
        const QString rawQuery = m_search->text().trimmed();
        const bool commandMode = !m_snapshot->pastedTotp && rawQuery.startsWith(QLatin1Char('>'));
        const QString effectiveRaw = commandMode ? rawQuery.mid(1).trimmed() : rawQuery;
        const QString query = normalized(effectiveRaw);
        QList<Row> rows;
        const auto addHeading = [&rows](const QString& name) {
            Row row;
            row.kind = RowKind::Heading;
            row.title = name;
            rows.append(std::move(row));
        };
        const auto addItem = [&](const SearchItem& item) {
            Row row;
            row.kind = RowKind::Entry;
            row.title = item.title.isEmpty() ? QCoreApplication::translate("Qafl::Home", "Untitled") : item.title;
            row.username = item.username;
            row.host = item.host;
            row.entry = item.entry;
            if (!query.isEmpty()) {
                QList<int> positions;
                if (fuzzyScore(item.titleKey, query, &positions) != NoMatch) {
                    // Only the displayed matches need a map back to the original title.
                    QList<int> offsets;
                    offsets.reserve(item.title.size());
                    normalized(item.title, &offsets);
                    for (const int position : positions) {
                        row.highlights.append(offsets.at(position));
                    }
                    row.highlights.erase(std::unique(row.highlights.begin(), row.highlights.end()),
                                         row.highlights.end());
                }
            }
            rows.append(std::move(row));
        };

        const auto& entries = m_snapshot->entries;
        if (m_snapshot->pastedTotp) {
            m_footer->hide();
            if (m_snapshot->choosingTotpTarget) {
                for (const auto& item : entries) {
                    if (query.isEmpty() || fuzzyScore(item.titleKey, query) != NoMatch
                        || fuzzyScore(item.usernameKey, query) != NoMatch || fuzzyScore(item.hostKey, query) != NoMatch) {
                        addItem(item);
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
                m_hint->hide();
            }
            m_hint->setVisible(m_snapshot->choosingTotpTarget);
            m_model->replace(std::move(rows));
            updateGeometryForWindow();
            moveSelection(1);
            return;
        }

        const QUrl website(rawQuery, QUrl::StrictMode);
        const bool websitePaste = website.isValid() && !website.host().isEmpty()
                                  && (website.scheme() == u"https" || website.scheme() == u"http");
        if (auto* create = action("actionEntryNew"); websitePaste && create && create->isEnabled()) {
            Row login;
            login.kind = RowKind::Action;
            login.title = tr("Create login for %1").arg(website.host());
            login.prefillTitle = website.host();
            login.icon = icons()->icon("web");
            login.command = Command::Website;
            rows.append(std::move(login));
        }

        int totalMatches = 0;
        if (!commandMode) {
            if (query.isEmpty()) {
                for (const auto& item : entries) {
                    if (item.favorite) {
                        if (rows.isEmpty()) {
                            addHeading(tr("Favorites"));
                        }
                        addItem(item);
                    }
                }
                int recent = 0;
                for (const auto& item : entries) {
                    if (!item.favorite) {
                        if (recent++ == 0) {
                            addHeading(tr("Recent"));
                        }
                        addItem(item);
                        if (recent == MaximumRecent) {
                            break;
                        }
                    }
                }
            } else {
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
                totalMatches = static_cast<int>(matches.size());
                const size_t shown = std::min<size_t>(matches.size(), MaximumQueryItems);
                std::partial_sort(matches.begin(), matches.begin() + static_cast<std::ptrdiff_t>(shown), matches.end(),
                                  [](const Match& a, const Match& b) {
                                      return a.score != b.score ? a.score > b.score : a.order < b.order;
                                  });
                if (shown > 0) {
                    addHeading(tr("Items"));
                    for (size_t i = 0; i < shown; ++i) {
                        addItem(*matches[i].item);
                    }
                }
            }
        }

        QList<Row> commands;
        bool wordStartOnly = false;
        const auto addAction = [&](const QString& name,
                                   const char* actionName,
                                   const QStringList& keywords = {},
                                   const char* fallbackIcon = nullptr) {
            auto* existing = action(actionName);
            if (existing && existing->isEnabled()) {
                Row row;
                row.kind = RowKind::Action;
                row.title = name;
                row.keywords = keywords;
                row.action = existing;
                row.wordStartOnly = wordStartOnly;
                if (existing->icon().isNull() && fallbackIcon) {
                    row.icon = icons()->icon(QLatin1String(fallbackIcon));
                }
                commands.append(std::move(row));
            }
        };
        addAction(tr("New item"), "actionEntryNew", {QStringLiteral("جديد"), QStringLiteral("عنصر جديد")});
        addAction(tr("Lock vault"), "actionLockDatabase", {QStringLiteral("lock"), QStringLiteral("قفل"), QStringLiteral("قفل الخزنه")});
        addAction(tr("Password generator"), "actionPasswordGenerator",
                  {QStringLiteral("gen"), QStringLiteral("توليد"), QStringLiteral("كلمه مرور")});
        addAction(tr("Settings"), "actionSettings", {QStringLiteral("الاعدادات"), QStringLiteral("اعدادات")});
        addAction(tr("Safety check"), "actionWatchtower",
                  {QStringLiteral("safety"), QStringLiteral("watchtower"), QStringLiteral("الامان"), QStringLiteral("فحص الامان")},
                  "shield-alert");
        addAction(tr("Back up vault"), "actionDatabaseSaveBackup",
                  {QStringLiteral("backup"), QStringLiteral("back up now"), QStringLiteral("نسخ احتياطي"), QStringLiteral("نسخه احتياطيه")});
        addAction(tr("Emergency sheet…"), "actionEmergencySheet",
                  {QStringLiteral("طوارئ"), QStringLiteral("ورقه الطوارئ")}, "document-export");
        addAction(tr("Open vault"), "actionDatabaseOpen", {QStringLiteral("فتح"), QStringLiteral("فتح خزنه")});
        addAction(tr("Import…"), "actionImport", {QStringLiteral("استيراد")}, "document-import");
        addAction(tr("Keyboard shortcuts"), "actionKeyboardShortcuts",
                  {QStringLiteral("shortcuts"), QStringLiteral("اختصارات")},
                  "keyboard-shortcuts");
        addAction(tr("Focus mode"), "qaflFocusMode",
                  {QStringLiteral("focus"), QStringLiteral("zen"), QStringLiteral("hide sidebar"),
                   QStringLiteral("تركيز"), QStringLiteral("وضع التركيز")},
                  "panel-left");
        addAction(tr("Allow screen capture"), "actionAllowScreenCapture",
                  {QStringLiteral("screenshot"), QStringLiteral("capture"), QStringLiteral("privacy"),
                   QStringLiteral("تصوير الشاشه")},
                  "monitor");
        if (commandMode || !query.isEmpty()) {
            // Spec 2.2: every action is reachable from the palette, with its shortcut shown.
            // These stay out of the short list shown before anything is typed.
            wordStartOnly = true;
            addAction(tr("Edit item"), "actionEntryEdit", {QStringLiteral("edit"), QStringLiteral("تعديل")});
            addAction(tr("Duplicate item"), "actionEntryClone", {QStringLiteral("clone"), QStringLiteral("copy item"), QStringLiteral("تكرار")});
            addAction(tr("Delete item"), "actionEntryDelete", {QStringLiteral("remove"), QStringLiteral("حذف")});
            addAction(tr("Restore item"), "actionEntryRestore", {QStringLiteral("undelete"), QStringLiteral("استعاده")});
            addAction(tr("Mark item as expired"), "actionEntryExpire", {QStringLiteral("expire"), QStringLiteral("انتهاء")});
            addAction(tr("Fill with Auto-Type"), "actionEntryAutoType", {QStringLiteral("autotype"), QStringLiteral("auto-type"), QStringLiteral("type"), QStringLiteral("تعبئه")});
            addAction(tr("Open website"), "actionEntryOpenUrl", {QStringLiteral("url"), QStringLiteral("browser"), QStringLiteral("موقع"), QStringLiteral("فتح الموقع")});
            addAction(tr("Copy username"), "actionEntryCopyUsername", {QStringLiteral("user"), QStringLiteral("نسخ اسم المستخدم")});
            addAction(tr("Copy password"), "actionEntryCopyPassword", {QStringLiteral("pass"), QStringLiteral("نسخ كلمه المرور")});
            addAction(tr("Copy one-time code"), "actionEntryCopyTotp", {QStringLiteral("totp"), QStringLiteral("2fa"), QStringLiteral("otp"), QStringLiteral("نسخ الرمز")});
            addAction(tr("Set up one-time code"), "actionEntrySetupTotp", {QStringLiteral("totp"), QStringLiteral("2fa"), QStringLiteral("otp"), QStringLiteral("رمز لمره واحده")});
            addAction(tr("Show one-time code as QR code"), "actionEntryTotpQRCode", {QStringLiteral("qr"), QStringLiteral("رمز QR")});
            addAction(tr("New folder"), "actionGroupNew", {QStringLiteral("group"), QStringLiteral("folder"), QStringLiteral("مجلد جديد")});
            addAction(tr("Edit folder"), "actionGroupEdit", {QStringLiteral("group"), QStringLiteral("rename folder"), QStringLiteral("تعديل المجلد")});
            addAction(tr("Empty Recently deleted"), "actionGroupEmptyRecycleBin", {QStringLiteral("trash"), QStringLiteral("recycle bin"), QStringLiteral("سله المحذوفات"), QStringLiteral("افراغ")});
            addAction(tr("Passkeys"), "actionPasskeys", {QStringLiteral("passkey"), QStringLiteral("webauthn"), QStringLiteral("مفاتيح المرور")});
            addAction(tr("Reports"), "actionReports", {QStringLiteral("health"), QStringLiteral("hibp"), QStringLiteral("تقارير")});
            addAction(tr("New vault"), "actionDatabaseNew", {QStringLiteral("database"), QStringLiteral("create"), QStringLiteral("خزنه جديده")});
            addAction(tr("Save vault"), "actionDatabaseSave", {QStringLiteral("save"), QStringLiteral("حفظ")});
            addAction(tr("Save vault as…"), "actionDatabaseSaveAs", {QStringLiteral("save as"), QStringLiteral("حفظ باسم")});
            addAction(tr("Close vault"), "actionDatabaseClose", {QStringLiteral("close"), QStringLiteral("اغلاق")});
            addAction(tr("Merge from another vault…"), "actionDatabaseMerge", {QStringLiteral("merge"), QStringLiteral("دمج")});
            addAction(tr("Vault settings"), "actionDatabaseSettings", {QStringLiteral("database settings"), QStringLiteral("اعدادات الخزنه")});
            addAction(tr("Vault security"), "actionDatabaseSecurity", {QStringLiteral("master password"), QStringLiteral("key"), QStringLiteral("امان الخزنه")});
            addAction(tr("Export as CSV…"), "actionExportCsv", {QStringLiteral("export"), QStringLiteral("csv"), QStringLiteral("تصدير")});
            addAction(tr("Export as HTML…"), "actionExportHtml", {QStringLiteral("export"), QStringLiteral("html"), QStringLiteral("تصدير")});
            addAction(tr("Export as XML…"), "actionExportXML", {QStringLiteral("export"), QStringLiteral("xml"), QStringLiteral("تصدير")});
            addAction(tr("Lock all vaults"), "actionLockAllDatabases", {QStringLiteral("lock all"), QStringLiteral("قفل الكل")});
            addAction(tr("Keep window on top"), "actionAlwaysOnTop", {QStringLiteral("always on top"), QStringLiteral("pin"), QStringLiteral("فوق النوافذ")});
            addAction(tr("Hide usernames"), "actionHideUsernames", {QStringLiteral("privacy"), QStringLiteral("اخفاء اسماء المستخدمين")});
            addAction(tr("Hide passwords"), "actionHidePasswords", {QStringLiteral("privacy"), QStringLiteral("اخفاء كلمات المرور")});
            addAction(tr("User guide"), "actionUserGuide", {QStringLiteral("help"), QStringLiteral("docs"), QStringLiteral("مساعده"), QStringLiteral("دليل")});
            addAction(tr("About Qafl"), "actionAbout", {QStringLiteral("version"), QStringLiteral("حول")});
            addAction(tr("Quit Qafl"), "actionQuit", {QStringLiteral("exit"), QStringLiteral("خروج")});
            wordStartOnly = false;
        }
        if (commandMode || !query.isEmpty()) {
            const bool dark = kpxcApp->isDarkTheme();
            Row theme;
            theme.kind = RowKind::Action;
            theme.title = dark ? tr("Switch to light theme") : tr("Switch to dark theme");
            // Avoid matching "gh" (from "light") while in light mode.
            theme.keywords = dark ? QStringList{QStringLiteral("theme"), QStringLiteral("light"), QStringLiteral("toggle dark mode"),
                                                QStringLiteral("مظهر"), QStringLiteral("فاتح")}
                                  : QStringList{QStringLiteral("theme"), QStringLiteral("dark"), QStringLiteral("toggle dark mode"),
                                                QStringLiteral("مظهر"), QStringLiteral("داكن"), QStringLiteral("الوضع الليلي")};
            theme.icon = icons()->icon("preferences-desktop-icons");
            theme.command = Command::ToggleTheme;
            commands.append(std::move(theme));

            const int zoomTarget = Settings::uiZoomPercent() == 110 ? 100 : 110;
            Row zoom;
            zoom.kind = RowKind::Action;
            zoom.title = zoomTarget == 110 ? tr("Zoom 110%") : tr("Reset zoom to 100%");
            zoom.keywords = {QStringLiteral("zoom"), QStringLiteral("110"), QStringLiteral("scale"),
                             QStringLiteral("تكبير"), QStringLiteral("حجم")};
            zoom.icon = icons()->icon(QStringLiteral("configure"));
            zoom.command = Command::Zoom;
            zoom.shortcut = zoomTarget == 110 ? QKeySequence(Qt::CTRL | Qt::Key_Equal) : QKeySequence(Qt::CTRL | Qt::Key_0);
            commands.append(std::move(zoom));

            if (auto* railCollapse = m_window->findChild<QToolButton*>(QStringLiteral("qaflRailCollapse"));
                railCollapse && railCollapse->isVisible()) {
                Row sidebar;
                sidebar.kind = RowKind::Action;
                sidebar.title = railCollapse->isChecked() ? tr("Expand sidebar") : tr("Collapse sidebar");
                sidebar.keywords = {QStringLiteral("sidebar"), QStringLiteral("panel"), QStringLiteral("الشريط الجانبي")};
                sidebar.icon = railCollapse->icon();
                sidebar.shortcut = QKeySequence(Qt::CTRL | Qt::Key_Backslash);
                sidebar.command = Command::ToggleSidebar;
                sidebar.wordStartOnly = true;
                commands.append(std::move(sidebar));
            }

            Row language;
            language.kind = RowKind::Action;
            const bool isArabic = Settings::uiLocale().language() == QLocale::Arabic;
            language.title = isArabic ? tr("Switch to English") : tr("Switch to Arabic");
            language.keywords = isArabic ? QStringList{QStringLiteral("english"), QStringLiteral("language"),
                                                       QStringLiteral("انجليزي"), QStringLiteral("لغه")}
                                         : QStringList{QStringLiteral("arabic"), QStringLiteral("language"),
                                                       QStringLiteral("عربي"), QStringLiteral("العربيه"), QStringLiteral("لغه")};
            language.icon = icons()->icon("configure");
            language.command = Command::Language;
            commands.append(std::move(language));
        }
        Row style;
        style.kind = RowKind::Action;
        style.title = Settings::listStyle() == Settings::ListStyle::Cards
            ? tr("Switch list style to Columns")
            : tr("Switch list style to Cards");
        style.keywords = {QStringLiteral("بطاقات"), QStringLiteral("اعمده")};
        style.command = Command::SwitchStyle;
        style.icon = icons()->icon(QStringLiteral("list"));
        commands.append(std::move(style));

        const bool locked = m_database && m_database->isLocked();
        if (locked) {
            Row unlock;
            unlock.kind = RowKind::Action;
            unlock.title = tr("Unlock vault");
            unlock.keywords = {QStringLiteral("فتح القفل")};
            unlock.command = Command::Unlock;
            unlock.icon = icons()->icon(QStringLiteral("lock-open"));
            commands.prepend(std::move(unlock));
        }
        if (!query.isEmpty()) {
            const auto score = [&query, commandMode](const Row& row) {
                const bool strict = row.wordStartOnly && !commandMode;
                const auto scoreText = [&](const QString& text) {
                    const QString folded = normalized(text);
                    return strict && !matchesAtWordStart(folded, query) ? NoMatch : fuzzyScore(folded, query);
                };
                auto best = scoreText(row.title);
                for (const auto& keyword : row.keywords) {
                    best = qMax(best, scoreText(keyword));
                }
                return best;
            };
            commands.removeIf([&score](const Row& row) { return score(row) == NoMatch; });
            std::stable_sort(commands.begin(), commands.end(),
                             [&score](const Row& a, const Row& b) { return score(a) > score(b); });
            if (auto* entryNew = action("actionEntryNew"); !commandMode && !websitePaste && entryNew && entryNew->isEnabled()) {
                Row createNamed;
                createNamed.kind = RowKind::Action;
                createNamed.title = tr("New item named “%1”").arg(rawQuery);
                createNamed.prefillTitle = rawQuery;
                createNamed.command = Command::NewItemNamed;
                createNamed.icon = entryNew->icon();
                commands.append(std::move(createNamed));
            }
        }
        if (!commands.isEmpty()) {
            addHeading(tr("Actions"));
            rows.append(std::move(commands));
        }

        // Ctrl C copies the selected item's password, so only offer it when items are listed.
        const bool listsItems =
            std::any_of(rows.cbegin(), rows.cend(), [](const Row& row) { return row.kind == RowKind::Entry; });
        const QString navHint = m_database && !locked && listsItems
            ? tr("↑↓ to move · Enter to open · Ctrl C to copy password")
            : tr("↑↓ to move · Enter to open");
        const bool showAllRow = !rawQuery.isEmpty() && totalMatches > 0;
        if (showAllRow) {
            Row footerRow;
            footerRow.kind = RowKind::FooterAction;
            footerRow.title = tr("Show all %n matching items", nullptr, totalMatches);
            footerRow.hint = navHint;
            footerRow.command = Command::ShowAll;
            footerRow.icon = icons()->icon(QStringLiteral("system-search"));
            rows.append(std::move(footerRow));
            m_footer->hide();
        } else {
            m_footer->setText(navHint);
            m_footer->show();
        }

        QString hint;
        if (locked) {
            hint = tr("Unlock this vault to search its items.");
        } else if (!m_database) {
            hint = tr("Open a vault to search its items.");
        } else if (rows.isEmpty()) {
            hint = tr("No matching items or actions.");
        }
        m_hint->setText(hint);
        m_hint->setVisible(!hint.isEmpty());

        m_model->replace(std::move(rows));
        if (m_snapshot->totpTimer) {
            if (m_model->hasAnyTotpEntry()) {
                if (!m_snapshot->totpTimer->isActive()) {
                    m_snapshot->totpTimer->start();
                }
            } else {
                m_snapshot->totpTimer->stop();
            }
        }
        updateGeometryForWindow();
        moveSelection(1);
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
                     && m_model->row(m_model->index(position)).kind == RowKind::Heading);
            if (position < 0 || position >= m_model->rowCount()) {
                break;
            }
            index = m_model->index(position);
        }
        if (index.isValid()) {
            m_results->setCurrentIndex(index);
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
                const auto* quick = hitQuickAction(m_results, idx, point);
                const int quickCap = quick ? int(quick->capability) : 0;
                if (idx != m_snapshot->hoveredIndex || quickCap != m_snapshot->hoveredQuickCap) {
                    if (m_snapshot->hoveredIndex.isValid()) {
                        m_results->viewport()->update(m_results->visualRect(m_snapshot->hoveredIndex));
                    }
                    if (idx.isValid()) {
                        m_results->viewport()->update(m_results->visualRect(idx));
                    }
                    m_snapshot->hoveredIndex = idx;
                    m_snapshot->hoveredQuickCap = quickCap;
                }
            } else if (type == QEvent::Leave) {
                if (m_snapshot->hoveredIndex.isValid()) {
                    m_results->viewport()->update(m_results->visualRect(m_snapshot->hoveredIndex));
                    m_snapshot->hoveredIndex = QPersistentModelIndex();
                    m_snapshot->hoveredQuickCap = 0;
                }
            } else if (type == QEvent::ToolTip) {
                const auto* help = static_cast<QHelpEvent*>(event);
                if (const auto* quick = hitQuickAction(m_results, m_results->indexAt(help->pos()), help->pos())) {
                    QToolTip::showText(help->globalPos(), tr(quick->label), m_results);
                    return true;
                }
            } else if (type == QEvent::MouseButtonPress || type == QEvent::MouseButtonRelease
                       || type == QEvent::MouseButtonDblClick) {
                const auto* mouse = static_cast<QMouseEvent*>(event);
                if (mouse->button() == Qt::LeftButton) {
                    const auto point = mouse->position().toPoint();
                    const auto index = m_results->indexAt(point);
                    const auto* quick = hitQuickAction(m_results, index, point);
                    if (type != QEvent::MouseButtonRelease) {
                        m_pressedQuickAction = quick ? int(quick->capability) : 0;
                        m_pressedQuickIndex = quick ? index : QModelIndex();
                        return quick != nullptr;
                    }
                    if (const int pressed = std::exchange(m_pressedQuickAction, 0)) {
                        if (quick && std::exchange(m_pressedQuickIndex, QPersistentModelIndex()) == index
                            && int(quick->capability) == pressed) {
                            activateResult(index, quick->capability == PasswordCopy ? Operation::CopyPassword
                                                                                  : Operation::CopyTotp);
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
                dismissWith(DismissReason::KeepWindowActive);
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

    void QaflCommandPalette::activateResult(const QModelIndex& index, Operation operation)
    {
        if (!index.isValid() || !isActive()) {
            return;
        }
        const auto row = m_model->row(index);
        if (row.kind == RowKind::Heading) {
            return;
        }
        const auto database = m_database;
        if (!row.entry) {
            if (operation != Operation::Select) {
                return;
            }
            if (row.command == Command::ShowAll) {
                applyListSearch(m_search->text());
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
            if (row.command == Command::Website) {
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
                if (auto* entryNew = action("actionEntryNew"); entryNew && entryNew->isEnabled()) {
                    entryNew->trigger();
                    if (database && database->isEntryEditActive()) {
                        auto* titleEdit = database->findChild<QLineEdit*>(QStringLiteral("qaflEditTitle"));
                        if (!titleEdit) {
                            titleEdit = database->currentWidget()->findChild<QLineEdit*>(QStringLiteral("titleEdit"));
                        }
                        if (titleEdit) {
                            const QSignalBlocker blocker(titleEdit);
                            titleEdit->setText(title);
                            titleEdit->setCursorPosition(title.size());
                        }
                    }
                }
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
        if (!database || database->isLocked() || !row.entry) {
            return;
        }
        if (database->isEntryEditActive() || database->isGroupEditActive()) {
            // Use the editor's Cancel path, including its Save/Discard/Cancel prompt for unsaved changes.
            QMetaObject::invokeMethod(database->currentWidget(), "cancel", Qt::DirectConnection);
            if (!database || !database->isEntryViewActive() || !row.entry || !row.entry->group()) {
                return;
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
        database->groupView()->setCurrentGroup(row.entry->group());
        auto* view = database->entryView();
        Cards::resetTypeFilter(view);
        view->setCurrentEntry(row.entry);
        if (database->currentSelectedEntry() != row.entry) {
            return;
        }
        view->scrollTo(view->indexFromEntry(row.entry));
        view->setFocus(Qt::ShortcutFocusReason);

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
