/*
 *  Copyright (C) 2026 Qafl contributors
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 2 or (at your option)
 *  version 3 of the License.
 */

#include "QaflCommandPalette.h"

#include "QaflType.h"

#include "QaflIcons.h"
#include "QaflLayout.h"
#include "QaflMotion.h"
#include "QaflPalette.h"
#include "QaflSettings.h"
#include "core/Entry.h"
#include "core/EntryAttributes.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/Icons.h"
#include "gui/MainWindow.h"
#include "gui/PasswordWidget.h"
#include "gui/entry/EntryView.h"
#include "gui/group/GroupView.h"

#include <QAbstractListModel>
#include <QAction>
#include <QApplication>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QPainter>
#include <QSet>
#include <QShortcut>
#include <QStyledItemDelegate>
#include <QTextLayout>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <vector>

namespace
{
    int rowHeight(bool heading)
    {
        if (heading) {
            return qMax(24, QFontMetrics(Qafl::Type::subtitle()).height() + 4);
        }
        return qMax(44, QFontMetrics(Qafl::Type::bodyStrong()).height()
                            + QFontMetrics(Qafl::Type::caption()).height() + 8);
    }
    constexpr int MaximumVisibleRows = 8;
    constexpr int MaximumRecent = 8;

    enum class Command { None, SwitchStyle, Unlock };

    struct Row
    {
        QString title;
        QString username;
        QString group;
        QStringList keywords;
        QList<int> highlights;
        QPointer<Entry> entry;
        QPointer<QAction> action;
        QIcon icon;
        Command command = Command::None;
        bool heading = false;
    };

    enum Role { UsernameRole = Qt::UserRole, GroupRole, HighlightsRole, ShortcutRole, HeadingRole };

    struct SearchItem
    {
        QPointer<Entry> entry;
        QString title;
        QString username;
        QString group;
        QString titleKey;
        QList<int> titleOffsets;
        QString usernameKey;
        QString hostKey;
        QStringList tagKeys;
        qint64 modified;
        bool favorite;
    };

    // Keep a map back to UTF-16 positions in the original title for the delegate.
    QString normalized(const QString& text, QList<int>* offsets = nullptr)
    {
        QString result;
        result.reserve(text.size());
        for (int i = 0; i < text.size();) {
            const auto character = text.at(i);
            const int length = character.isHighSurrogate() && i + 1 < text.size() && text.at(i + 1).isLowSurrogate()
                ? 2
                : 1;
            if (character.unicode() < 128) {
                result += character.toLower();
                if (offsets) {
                    offsets->append(i);
                }
                ++i;
                continue;
            }

            const auto folded = text.mid(i, length).normalized(QString::NormalizationForm_D).toCaseFolded();
            for (auto part : folded) {
                const auto category = part.category();
                if (category == QChar::Mark_NonSpacing || category == QChar::Mark_SpacingCombining
                    || category == QChar::Mark_Enclosing) {
                    continue;
                }
                switch (part.unicode()) {
                case 0x0629: part = QChar(0x0647); break;
                case 0x0649: part = QChar(0x064A); break;
                case 0x0640: continue; // Tatweel is decorative.
                default: break;
                }
                result += part;
                if (offsets) {
                    offsets->append(i);
                }
            }
            i += length;
        }
        return result;
    }

    constexpr int NoMatch = -1;

    int fuzzyScore(const QString& text, const QString& query, QList<int>* positions = nullptr)
    {
        if (text.size() < query.size()) {
            return NoMatch;
        }
        int previous = -1;
        int bonus = 0;
        for (const auto character : query) {
            const int current = text.indexOf(character, previous + 1);
            if (current < 0) {
                return NoMatch;
            }
            if (current == 0) {
                bonus += 24;
            } else if (!text.at(current - 1).isLetterOrNumber()) {
                bonus += 12;
            }
            if (previous >= 0 && current == previous + 1) {
                bonus += 16;
            }
            bonus -= qMin(8, current - previous - 1);
            if (positions) {
                positions->append(current);
            }
            previous = current;
        }
        // Keep every successful subsequence above NoMatch, including long, sparse matches.
        return qMax(0, 40 + bonus - qMin(16, static_cast<int>(text.size() - query.size())));
    }

    QString publicAttribute(const Entry* entry, const QString& key, bool vaultProtected)
    {
        // The raw attribute is deliberate. Resolving a reference could read a password or another secret.
        const auto attributes = entry->attributes();
        return vaultProtected || attributes->isProtected(key) ? QString{} : attributes->value(key);
    }

    QString urlHost(const QString& url)
    {
        if (url.isEmpty()) {
            return {};
        }
        if (!url.contains(QStringLiteral("://")) && !url.startsWith(QStringLiteral("//"))) {
            return QUrl(QStringLiteral("//") + url, QUrl::StrictMode).host();
        }
        return QUrl(url, QUrl::StrictMode).host();
    }

    void indexGroup(const Group* group, const Metadata* metadata, std::vector<SearchItem>& items)
    {
        if (group == metadata->recycleBin()) {
            return;
        }
        const auto path = group->hierarchy().join(QStringLiteral(" / "));
        for (auto entry : group->entries()) {
            SearchItem item;
            item.entry = entry;
            item.title = publicAttribute(entry, EntryAttributes::TitleKey, metadata->protectTitle());
            item.username = publicAttribute(entry, EntryAttributes::UserNameKey, metadata->protectUsername());
            item.group = path;
            item.titleKey = normalized(item.title, &item.titleOffsets);
            item.usernameKey = normalized(item.username);
            item.hostKey = normalized(urlHost(publicAttribute(entry, EntryAttributes::URLKey, metadata->protectUrl())));
            item.modified = entry->timeInfo().lastModificationTime().toMSecsSinceEpoch();
            item.favorite = false;
            for (const auto& tag : entry->tagList()) {
                if (Qafl::Layout::isFavoriteTag(tag)) {
                    item.favorite = true;
                } else {
                    item.tagKeys.append(normalized(tag));
                }
            }
            items.push_back(std::move(item));
        }
        for (const auto child : group->children()) {
            indexGroup(child, metadata, items);
        }
    }

    class PaletteDelegate final : public QStyledItemDelegate
    {
    public:
        using QStyledItemDelegate::QStyledItemDelegate;

        QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex& index) const override
        {
            return {0, rowHeight(index.data(HeadingRole).toBool())};
        }

        void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
        {
            painter->save();
            painter->setClipRect(option.rect);
            painter->setRenderHint(QPainter::Antialiasing);
            const auto colors = Qafl::current();
            const auto rect = option.rect.adjusted(4, 1, -4, -1);
            const auto visual = [&option, &rect](const QRect& logical) {
                return QStyle::visualRect(option.direction, rect, logical);
            };
            const auto title = index.data().toString();
            if (index.data(HeadingRole).toBool()) {
                drawText(painter, visual(rect.adjusted(10, 0, -10, 0)), title, Qafl::Type::subtitle(),
                         QColor(colors.textSecondary), option.direction);
                painter->restore();
                return;
            }

            const bool selected = option.state.testFlag(QStyle::State_Selected);
            const QColor secondary(selected ? colors.textSelectedSecondary : colors.textSecondary);
            if (selected || option.state.testFlag(QStyle::State_MouseOver)) {
                painter->setPen(Qt::NoPen);
                painter->setBrush(QColor(selected ? colors.accentSelected : colors.bgControlHover));
                painter->drawRoundedRect(rect, 7, 7);
            }

            constexpr int iconSize = Qafl::IconTheme::CardTileSize;
            const QRect iconRect(rect.left() + 10, rect.center().y() - iconSize / 2, iconSize, iconSize);
            const auto decoration = index.data(Qt::DecorationRole);
            if (decoration.metaType().id() == QMetaType::QPixmap) {
                const auto pixmap = decoration.value<QPixmap>();
                const auto area = visual(iconRect);
                const auto size = pixmap.deviceIndependentSize();
                painter->drawPixmap(QPointF(area.center()) - QPointF(size.width(), size.height()) / 2, pixmap);
            } else {
                const auto area = visual(iconRect).adjusted(3, 3, -3, -3);
                decoration.value<QIcon>().paint(painter, area);
            }

            auto textRect = rect.adjusted(44, 0, -10, 0);
            const auto shortcut = index.data(ShortcutRole).toString();
            if (!shortcut.isEmpty()) {
                const auto shortcutFont = Qafl::Type::caption();
                const int width = QFontMetrics(shortcutFont).horizontalAdvance(shortcut) + 2;
                const auto shortcutRect = QRect(textRect.right() - width + 1, rect.top(), width, rect.height());
                drawText(painter, visual(shortcutRect), shortcut, shortcutFont, secondary, Qt::LeftToRight);
                textRect.adjust(0, 0, -width - 12, 0);
            }

            const auto titleFont = Qafl::Type::bodyStrong();
            const auto username = index.data(UsernameRole).toString();
            const auto group = index.data(GroupRole).toString();
            if (!group.isEmpty()) {
                const auto subtitleFont = Qafl::Type::caption();
                auto subtitle = group;
                if (!username.isEmpty()) {
                    // Keep mixed-direction usernames and group paths in their own bidi runs.
                    subtitle = QStringLiteral("\u2068%1\u2069 · \u2068%2\u2069").arg(username, group);
                }
                const int titleHeight = QFontMetrics(titleFont).height();
                const int captionHeight = QFontMetrics(subtitleFont).height();
                textRect.setTop(textRect.top() + (textRect.height() - titleHeight - captionHeight) / 2);
                textRect.setHeight(titleHeight);
                const QRect subtitleRect(textRect.left(), textRect.bottom() + 1, textRect.width(), captionHeight);
                drawText(painter, visual(subtitleRect), subtitle, subtitleFont, secondary, option.direction);
            }
            drawText(painter, visual(textRect), title, titleFont, QColor(colors.textPrimary), option.direction,
                     index.data(HighlightsRole).value<QList<int>>());
            painter->restore();
        }

    private:
        static void drawText(QPainter* painter,
                             const QRect& rect,
                             const QString& text,
                             const QFont& font,
                             const QColor& color,
                             Qt::LayoutDirection direction,
                             const QList<int>& highlights = {})
        {
            if (rect.width() <= 0) {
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
                format.setForeground(QColor(Qafl::current().accentSubtleText));
                formats.append({position, length, format});
            }
            layout.setFormats(formats);
            layout.beginLayout();
            auto line = layout.createLine();
            if (line.isValid()) {
                line.setLineWidth(rect.width());
                painter->setPen(color);
                line.draw(painter, QPointF(rect.left(), rect.top() + (rect.height() - line.height()) / 2));
            }
            layout.endLayout();
        }
    };
} // namespace

namespace Qafl
{
    struct QaflCommandPalette::Snapshot
    {
        std::vector<SearchItem> entries;
    };

    class QaflCommandPalette::Model final : public QAbstractListModel
    {
    public:
        explicit Model(QaflCommandPalette* palette)
            : QAbstractListModel(palette)
            , m_palette(palette)
        {
        }

        int rowCount(const QModelIndex& parent = {}) const override
        {
            return parent.isValid() ? 0 : m_rows.size();
        }

        Qt::ItemFlags flags(const QModelIndex& index) const override
        {
            if (!index.isValid()) {
                return Qt::NoItemFlags;
            }
            return row(index).heading ? Qt::ItemIsEnabled : Qt::ItemIsEnabled | Qt::ItemIsSelectable;
        }

        QVariant data(const QModelIndex& index, int role) const override
        {
            if (!index.isValid()) {
                return {};
            }
            const auto& item = row(index);
            switch (role) {
            case Qt::DisplayRole: return item.title;
            case Qt::AccessibleTextRole:
                return item.entry ? QaflCommandPalette::tr("%1, %2, %3").arg(item.title, item.username, item.group)
                                  : item.title;
            case Qt::DecorationRole:
                if (item.entry) {
                    const auto database = item.entry->database();
                    if (!database || database->metadata()->protectTitle()
                        || item.entry->attributes()->isProtected(EntryAttributes::TitleKey)) {
                        // The regular resolver reads the title for its letter tile.
                        return Icons::entryIconPixmap(item.entry, IconSize::Medium);
                    }
                    return IconTheme::entryIconPixmap(item.entry, IconSize::Medium, m_palette, IconTheme::CardTileSize);
                }
                return item.action ? item.action->icon() : item.icon;
            case UsernameRole: return item.username;
            case GroupRole: return item.group;
            case HighlightsRole: return QVariant::fromValue(item.highlights);
            case ShortcutRole:
                return item.action ? item.action->shortcut().toString(QKeySequence::NativeText) : QString{};
            case HeadingRole: return item.heading;
            default: return {};
            }
        }

        const Row& row(const QModelIndex& index) const
        {
            return m_rows.at(index.row());
        }

        void replace(QList<Row> rows)
        {
            beginResetModel();
            m_rows = std::move(rows);
            endResetModel();
        }

    private:
        QaflCommandPalette* const m_palette;
        QList<Row> m_rows;
    };

    void QaflCommandPalette::install(MainWindow* window, DatabaseTabWidget* tabs)
    {
        const auto key = QKeySequence(Qt::CTRL | Qt::Key_K);
        auto shortcut = new QShortcut(key, window);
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

        connect(shortcut, &QShortcut::activated, window, [window, tabs] {
            if (!isActive() || !window->isActiveWindow() || QApplication::activePopupWidget()
                || QApplication::activeModalWidget()) {
                return;
            }
            auto palette = window->findChild<QaflCommandPalette*>(QString{}, Qt::FindDirectChildrenOnly);
            if (!palette) {
                palette = new QaflCommandPalette(window, tabs);
            }
            palette->open();
        });
    }

    QaflCommandPalette::QaflCommandPalette(MainWindow* window, DatabaseTabWidget* tabs)
        : QWidget(window, Qt::Tool | Qt::FramelessWindowHint)
        , m_window(window)
        , m_tabs(tabs)
        , m_card(new QFrame(this))
        , m_search(new QLineEdit(m_card))
        , m_hint(new QLabel(m_card))
        , m_results(new QListView(m_card))
        , m_footer(new QLabel(m_card))
        , m_model(new Model(this))
        , m_snapshot(std::make_unique<Snapshot>())
    {
        setObjectName(QStringLiteral("qaflCommandPalette"));
        setAttribute(Qt::WA_TranslucentBackground);
        m_card->setObjectName(QStringLiteral("qaflCommandCard"));
        m_search->setObjectName(QStringLiteral("qaflCommandSearch"));
        m_results->setObjectName(QStringLiteral("qaflCommandResults"));
        m_hint->setObjectName(QStringLiteral("qaflCommandHint"));
        m_footer->setObjectName(QStringLiteral("qaflCommandFooter"));
        Type::apply(m_footer, Type::caption);
        setFocusPolicy(Qt::NoFocus);
        m_hint->setWordWrap(true);
        m_footer->setWordWrap(true);
        m_search->setMinimumHeight(40);
        m_search->setFrame(false);
        m_search->addAction(icons()->icon(QStringLiteral("system-search")), QLineEdit::LeadingPosition);
        m_results->setFrameShape(QFrame::NoFrame);
        m_results->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_results->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        m_results->setMouseTracking(true);
        m_results->setModel(m_model);
        m_results->setItemDelegate(new PaletteDelegate(m_results));

        auto layout = new QVBoxLayout(m_card);
        layout->setContentsMargins(8, 5, 8, 8);
        layout->setSpacing(4);
        layout->addWidget(m_search);
        layout->addWidget(m_hint);
        layout->addWidget(m_results);
        layout->addWidget(m_footer);

        hide();

        connect(m_search, &QLineEdit::textChanged, this, &QaflCommandPalette::updateResults);
        connect(m_results, &QListView::doubleClicked, this, [this](const QModelIndex& index) {
            activateResult(index, Operation::Select);
        });
        connect(m_tabs, &DatabaseTabWidget::currentChanged, this, &QaflCommandPalette::dismiss);
        connect(qApp, &QApplication::focusChanged, this, [this](QWidget*, QWidget* focused) {
            if (isVisible() && focused && focused->window() != this && focused->window() != m_window) {
                dismiss();
            }
        });
    }

    QaflCommandPalette::~QaflCommandPalette() = default;

    QAction* QaflCommandPalette::action(const char* name) const
    {
        return m_window->findChild<QAction*>(QLatin1String(name));
    }

    void QaflCommandPalette::open()
    {
        if (isVisible()) {
            dismiss();
            return;
        }
        m_previousFocus = QApplication::focusWidget();
        m_database = m_tabs->currentDatabaseWidget();
        if (m_database) {
            auto database = m_database.data();
            m_databaseConnections = {
                connect(database, &DatabaseWidget::databaseLockRequested, this, &QaflCommandPalette::dismiss),
                connect(database, &DatabaseWidget::databaseLocked, this, &QaflCommandPalette::dismiss),
                connect(database, &DatabaseWidget::databaseReplaced, this, &QaflCommandPalette::dismiss),
                connect(database, &DatabaseWidget::databaseModified, this, &QaflCommandPalette::dismiss),
                connect(database, &DatabaseWidget::currentModeChanged, this, &QaflCommandPalette::dismiss)
            };
            if (!database->isLocked()) {
                const auto db = database->database();
                indexGroup(db->rootGroup(), db->metadata(), m_snapshot->entries);
                std::stable_sort(m_snapshot->entries.begin(), m_snapshot->entries.end(),
                                 [](const SearchItem& a, const SearchItem& b) { return a.modified > b.modified; });
            }
        }

        m_search->setAccessibleName(tr("Quick search"));
        m_search->setPlaceholderText(tr("Search items and actions"));
        m_results->setAccessibleName(tr("Quick search results"));
        setLayoutDirection(m_window->layoutDirection());
        updateResults();
        qApp->installEventFilter(this);
        Motion::showPalette(this);
        activateWindow();
        m_search->setFocus(Qt::ShortcutFocusReason);
    }

    void QaflCommandPalette::dismiss()
    {
        if (isHidden()) {
            return;
        }
        qApp->removeEventFilter(this);
        const bool restoreActivation = isActiveWindow() && m_window->isVisible();
        hide();
        if (restoreActivation) {
            m_window->activateWindow();
        }
        for (const auto& connection : m_databaseConnections) {
            disconnect(connection);
        }
        m_databaseConnections.clear();
        m_database.clear();
        m_snapshot->entries.clear();
        m_model->replace({});
        const QSignalBlocker blocker(m_search);
        m_search->clear();
        if (m_previousFocus && m_previousFocus->isVisible()) {
            m_previousFocus->setFocus(Qt::ShortcutFocusReason);
        }
        m_previousFocus.clear();
    }

    void QaflCommandPalette::updateGeometryForWindow()
    {
        const int cardWidth = qMin(560, m_window->width() * 4 / 5);
        const int cardTop = m_window->height() * 15 / 100;
        m_card->resize(cardWidth, m_card->height());

        int bodyHeight = 0;
        int items = 0;
        for (int row = 0; row < m_model->rowCount() && items < MaximumVisibleRows; ++row) {
            if (m_model->row(m_model->index(row)).heading) {
                bodyHeight += rowHeight(true);
            } else {
                bodyHeight += rowHeight(false);
                ++items;
            }
        }
        const int contentWidth = qMax(0, cardWidth - 16);
        auto layout = m_card->layout();
        const int footerHeight = m_footer->heightForWidth(contentWidth);
        const int hintHeight = m_hint->isHidden() ? 0 : m_hint->heightForWidth(contentWidth) + layout->spacing();
        const int chrome = layout->contentsMargins().top() + layout->contentsMargins().bottom()
            + m_search->height() + footerHeight + hintHeight + 2 * layout->spacing();
        m_results->setFixedHeight(qMin(bodyHeight, qMax(0, m_window->height() - cardTop - chrome - 12)));
        const QSize size(cardWidth, chrome + m_results->height());
        const auto origin = m_window->mapToGlobal(QPoint((m_window->width() - cardWidth) / 2, cardTop));
        m_card->setGeometry(QRect(QPoint(), size));
        setGeometry(QRect(origin, size));
    }

    void QaflCommandPalette::updateResults()
    {
        struct Match
        {
            const SearchItem* item;
            int score;
        };
        const auto query = normalized(m_search->text().trimmed());
        QList<Row> rows;
        const auto addHeading = [&rows](const QString& name) {
            Row row;
            row.title = name;
            row.heading = true;
            rows.append(std::move(row));
        };
        const auto addItem = [&](const SearchItem& item) {
            Row row;
            row.title = item.title.isEmpty() ? tr("(Untitled)") : item.title;
            row.username = item.username;
            row.group = item.group;
            row.entry = item.entry;
            if (!query.isEmpty()) {
                QList<int> positions;
                if (fuzzyScore(item.titleKey, query, &positions) != NoMatch) {
                    for (const int position : positions) {
                        row.highlights.append(item.titleOffsets.at(position));
                    }
                    row.highlights.erase(std::unique(row.highlights.begin(), row.highlights.end()),
                                         row.highlights.end());
                }
            }
            rows.append(std::move(row));
        };

        const auto& entries = m_snapshot->entries;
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
            for (const auto& item : entries) {
                const int title = fuzzyScore(item.titleKey, query);
                int other = qMax(fuzzyScore(item.usernameKey, query), fuzzyScore(item.hostKey, query));
                for (const auto& tag : item.tagKeys) {
                    other = qMax(other, fuzzyScore(tag, query));
                }
                if (title != NoMatch || other != NoMatch) {
                    matches.push_back({&item, qMax(title == NoMatch ? NoMatch : title + 12, other)});
                }
            }
            std::stable_sort(matches.begin(), matches.end(),
                             [](const Match& a, const Match& b) { return a.score > b.score; });
            if (!matches.empty()) {
                addHeading(tr("Items"));
                for (const auto& match : matches) {
                    addItem(*match.item);
                }
            }
        }

        QList<Row> commands;
        const auto addAction = [&](const QString& name, const char* actionName, const QStringList& keywords = {}) {
            auto existing = action(actionName);
            if (existing && existing->isEnabled()) {
                Row row;
                row.title = name;
                row.keywords = keywords;
                row.action = existing;
                commands.append(std::move(row));
            }
        };
        addAction(tr("New item"), "actionEntryNew");
        addAction(tr("Lock database"), "actionLockDatabase");
        addAction(tr("Password generator"), "actionPasswordGenerator");
        addAction(tr("Settings"), "actionSettings");
        addAction(tr("Safety check"), "actionWatchtower", {QStringLiteral("watchtower")});
        addAction(tr("Emergency sheet…"), "actionEmergencySheet");
        addAction(tr("Open database"), "actionDatabaseOpen");
        Row style;
        style.title = Settings::listStyle() == Settings::ListStyle::Cards
            ? tr("Switch list style to Columns")
            : tr("Switch list style to Cards");
        style.command = Command::SwitchStyle;
        style.icon = icons()->icon(QStringLiteral("list"));
        commands.append(std::move(style));

        const bool locked = m_database && m_database->isLocked();
        if (locked) {
            Row unlock;
            unlock.title = tr("Unlock database");
            unlock.command = Command::Unlock;
            unlock.icon = icons()->icon(QStringLiteral("lock-open"));
            commands.prepend(std::move(unlock));
        }
        if (!query.isEmpty()) {
            const auto score = [&query](const Row& row) {
                auto best = fuzzyScore(normalized(row.title), query);
                for (const auto& keyword : row.keywords) {
                    best = qMax(best, fuzzyScore(keyword, query));
                }
                return best;
            };
            commands.removeIf([&score](const Row& row) { return score(row) == NoMatch; });
            std::stable_sort(commands.begin(), commands.end(),
                             [&score](const Row& a, const Row& b) { return score(a) > score(b); });
        }
        if (!commands.isEmpty()) {
            addHeading(tr("Actions"));
            rows.append(std::move(commands));
        }
        QString hint;
        if (locked) {
            hint = tr("Unlock this database to search its items.");
        } else if (!m_database) {
            hint = tr("Open a database to search its items.");
        } else if (rows.isEmpty()) {
            hint = tr("No matching items or actions.");
        }
        m_hint->setText(hint);
        m_hint->setVisible(!hint.isEmpty());

        QString footer = tr("↑/↓ Move   Enter Select   Esc Close");
        if (m_database && !locked) {
            footer += QLatin1Char('\n');
            footer += tr("Ctrl+B Username   Ctrl+C Password   Ctrl+U URL   Ctrl+T TOTP   Shift+Enter Open URL");
        }
        m_footer->setText(footer);
        m_model->replace(std::move(rows));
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
            } while (position >= 0 && position < m_model->rowCount() && m_model->row(m_model->index(position)).heading);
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
        const auto type = event->type();
        if (object == m_window) {
            switch (type) {
            case QEvent::Move:
            case QEvent::Resize:
                updateGeometryForWindow();
                return false;
            case QEvent::Hide:
            case QEvent::StyleChange:
                dismiss();
                return false;
            default: break;
            }
        }
        if (object == this && type == QEvent::Close) {
            dismiss();
            return false;
        }
        if (object == this && type == QEvent::WindowDeactivate) {
            QMetaObject::invokeMethod(this, [this] {
                auto active = QApplication::activeWindow();
                if (active != this && active != m_window) {
                    dismiss();
                }
            }, Qt::QueuedConnection);
            return false;
        }
        if (type != QEvent::ShortcutOverride && type != QEvent::KeyPress && type != QEvent::MouseButtonPress) {
            return false;
        }
        if (const auto widget = qobject_cast<QWidget*>(object)) {
            if (widget == this || isAncestorOf(widget)) {
                if (type == QEvent::ShortcutOverride) {
                    event->accept();
                    return true;
                }
                return type == QEvent::KeyPress && handleKey(static_cast<QKeyEvent*>(event));
            } else if (type == QEvent::MouseButtonPress && widget->window() == m_window) {
                dismiss();
                return true;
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
                dismiss();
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
            (m_search->hasFocus() && m_results->currentIndex().isValid()
                 ? static_cast<QWidget*>(m_results) : static_cast<QWidget*>(m_search))->setFocus(Qt::TabFocusReason);
            return true;
        }
        if (modifiers != Qt::NoModifier) {
            return false;
        }
        switch (key) {
        case Qt::Key_Escape: dismiss(); return true;
        case Qt::Key_Up: moveSelection(-1); return true;
        case Qt::Key_Down: moveSelection(1); return true;
        case Qt::Key_PageUp:
        case Qt::Key_PageDown: {
            const int page = qBound(1, m_results->viewport()->height() / rowHeight(false), MaximumVisibleRows);
            moveSelection(key == Qt::Key_PageUp ? -page : page);
            return true;
        }
        case Qt::Key_Home: moveSelection(-m_model->rowCount() - 1); return true;
        case Qt::Key_End: moveSelection(m_model->rowCount() + 1); return true;
        case Qt::Key_Return:
        case Qt::Key_Enter:
            activateResult(m_results->currentIndex(), Operation::Select);
            return true;
        default: return false;
        }
    }

    void QaflCommandPalette::showDatabasePage()
    {
        for (const auto name : {"actionSettings", "actionPasswordGenerator"}) {
            if (auto existing = action(name); existing && existing->isChecked()) {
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
        if (row.heading) {
            return;
        }
        const auto database = m_database;
        if (!row.entry) {
            if (operation != Operation::Select) {
                return;
            }
            dismiss();
            if (row.action && row.action->isEnabled()) {
                row.action->trigger();
            } else if (row.command == Command::SwitchStyle) {
                using Settings::ListStyle;
                Settings::setListStyle(Settings::listStyle() == ListStyle::Cards ? ListStyle::Columns
                                                                                 : ListStyle::Cards);
            } else if (row.command == Command::Unlock && database && database->isLocked()) {
                showDatabasePage();
                auto page = database->currentWidget();
                auto field = page->findChild<PasswordWidget*>(QStringLiteral("editPassword"));
                if (field && field->isVisible()) {
                    field->setFocus(Qt::ShortcutFocusReason);
                } else if (auto quickUnlock = page->findChild<QWidget*>(QStringLiteral("quickUnlockButton"))) {
                    quickUnlock->setFocus(Qt::ShortcutFocusReason);
                }
            }
            return;
        }

        if (!database || database != m_tabs->currentDatabaseWidget() || database->isLocked()
            || !row.entry->group() || row.entry->isRecycled()
            || (operation == Operation::CopyTotp && !row.entry->hasValidTotp())) {
            return;
        }
        dismiss();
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
        database->endSearch();
        database->groupView()->setCurrentGroup(row.entry->group());
        auto view = database->entryView();
        view->setCurrentEntry(row.entry);
        if (database->currentSelectedEntry() != row.entry) {
            return;
        }
        view->scrollTo(view->indexFromEntry(row.entry));
        view->setFocus(Qt::ShortcutFocusReason);

        switch (operation) {
        case Operation::CopyUsername: database->copyUsername(); break;
        case Operation::CopyPassword: database->copyPassword(); break;
        case Operation::CopyUrl: database->copyURL(); break;
        case Operation::CopyTotp: database->copyTotp(); break;
        case Operation::OpenUrl:
            if (auto existing = action("actionEntryOpenUrl"); existing && existing->isEnabled()) {
                existing->trigger();
            }
            return;
        case Operation::Select: return;
        }
        Motion::showToast(m_window, tr("Copied to clipboard"));
    }
} // namespace Qafl
