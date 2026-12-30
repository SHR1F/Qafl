/*
 * Copyright (C) 2026 Qafl contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gui/qafl/home/QaflNewItem.h"
#include "gui/styles/qafl/QaflMetrics.h"

#include "gui/styles/qafl/QaflMotion.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflType.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/EntryAttributes.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "gui/Icons.h"

#include <QAbstractButton>
#include <QAction>
#include <QCoreApplication>
#include <QGridLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QRegularExpression>
#include <QScopedValueRollback>
#include <QSignalBlocker>
#include <QToolButton>
#include <QUrl>

#include <algorithm>
#include <initializer_list>
#include <iterator>
#include <utility>

namespace Qafl::NewItem
{
    namespace
    {
        constexpr int CardWidth = 420;
        constexpr int TileSize = 40;
        constexpr int Columns = 3;

        struct Field
        {
            const char* name;
            bool protect = false;
        };

        struct ItemType
        {
            TypeInfo info;
            std::initializer_list<Field> fields;
        };

        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::NewItem)
        };

        const ItemType types[] = {
            {{"login", QT_TRANSLATE_NOOP("Qafl::NewItem", "Login"), "lock", 0, false}, {}},
            {{"secure-note", QT_TRANSLATE_NOOP("Qafl::NewItem", "Secure note"), "clipboard-text", 3, false}, {}},
            {{"card", QT_TRANSLATE_NOOP("Qafl::NewItem", "Card"), "credit-card", 1, false},
             {{"Cardholder name"}, {"Card number", true}, {"Expiry date"}, {"Security code", true}, {"PIN", true}}},
            {{"identity", QT_TRANSLATE_NOOP("Qafl::NewItem", "Identity"), "username-copy", 6, false},
             {{"First name"}, {"Last name"}, {"Email"}, {"Phone"}, {"Address"}, {"Date of birth"}}},
            {{"api-key", QT_TRANSLATE_NOOP("Qafl::NewItem", "API key"), "database-change-key", 4, false}, {{"Key ID"}}},
            {{"wifi", QT_TRANSLATE_NOOP("Qafl::NewItem", "Wi-Fi"), "wifi", 7, false},
             {{"Network name"}, {"Security type"}}},
            {{"bank-account", QT_TRANSLATE_NOOP("Qafl::NewItem", "Bank account"), "csv", 1, true},
             {{"Account holder"}, {"Account number", true}, {"IBAN"}, {"SWIFT/BIC"}, {"PIN", true}}},
            {{"passport", QT_TRANSLATE_NOOP("Qafl::NewItem", "Passport"), "user-guide", 6, true},
             {{"Full name"}, {"Passport number", true}, {"Country"}, {"Issue date"}, {"Expiry date"}}},
            {{"server", QT_TRANSLATE_NOOP("Qafl::NewItem", "Server"), "utilities-terminal", 3, true},
             {{"Hostname"}, {"Port"}}},
            {{"software-licence", QT_TRANSLATE_NOOP("Qafl::NewItem", "Software licence"), "passkey", 7, true},
             {{"Licensed to"}, {"Licence key", true}, {"Version"}}},
        };
        static_assert(std::size(types) == TypeCount);

        void accumulateGroup(const Group* group, const Group* recycleBin, TypeCounts& counts)
        {
            if (!group || group == recycleBin) {
                return;
            }
            for (const auto* entry : group->entries()) {
                if (entry) {
                    ++counts[detectTypeIndex(entry)];
                }
            }
            for (const auto* child : group->children()) {
                accumulateGroup(child, recycleBin, counts);
            }
        }

        struct PendingTemplate
        {
            const ItemType* type = nullptr;
            QString title;
            QString url;
        };

        // The create action dispatches synchronously. The scope also clears the template if
        // createEntry exits before reaching its hook (for example, if the group is unavailable).
        PendingTemplate pending;

        QString searchKey(const QString& text)
        {
            static const QRegularExpression marks(QStringLiteral("\\p{M}"));
            return text.toCaseFolded().normalized(QString::NormalizationForm_D).remove(marks);
        }

        class Choice final : public QAbstractButton
        {
        public:
            Choice(const char* name, const char* icon, int hue, bool tile, QWidget* parent)
                : QAbstractButton(parent)
                , m_icon(QString::fromLatin1(icon))
                , m_hue(hue)
                , m_tile(tile)
            {
                setObjectName(QString::fromLatin1(name));
                setFocusPolicy(Qt::TabFocus);
                setCursor(Qt::PointingHandCursor);
                Type::apply(this, tile ? Type::captionStrong : Type::body);
                setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
                setFixedHeight(m_tile ? Metrics::s(TileSize) + Metrics::s(20) + fontMetrics().height()
                                      : qMax(Metrics::s(32), fontMetrics().height() + Metrics::s(12)));
            }

            void setSelected(bool selected)
            {
                m_selected = selected;
                update();
            }

            void setLinkStyle()
            {
                m_link = true;
                Type::apply(this, Type::caption);
            }

        protected:
            void enterEvent(QEnterEvent* event) override
            {
                m_hover.setHovered(true);
                QAbstractButton::enterEvent(event);
            }

            void leaveEvent(QEvent* event) override
            {
                m_hover.setHovered(false);
                QAbstractButton::leaveEvent(event);
            }

            void paintEvent(QPaintEvent*) override
            {
                const auto colors = current();
                const auto tileColors = colors.letterTiles[m_hue];
                const auto visual = [this](const QRect& bounds) {
                    return QStyle::visualRect(layoutDirection(), rect(), bounds);
                };

                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                painter.setLayoutDirection(layoutDirection());
                const bool selected = m_selected || hasFocus();
                const qreal hoverAlpha = qMax(m_hover.value(), (underMouse() && !Motion::enabled()) ? 1.0 : 0.0);
                if (selected) {
                    const qreal width = hasFocus() ? focusRingWidth(1.0) : 1.0;
                    const qreal inset = width / 2.0;
                    painter.setPen(QPen(QColor(colors.accent), width));
                    painter.setBrush(QColor(colors.accentSubtle));
                    painter.drawRoundedRect(QRectF(rect()).adjusted(inset, inset, -inset, -inset),
                                            Metrics::sf(Metrics::RadiusContainer),
                                            Metrics::sf(Metrics::RadiusContainer));
                } else if (isDown() || isChecked() || hoverAlpha > 0.001) {
                    painter.setPen(Qt::NoPen);
                    QColor bg(colors.bgControl);
                    if (!isDown() && !isChecked()) {
                        bg.setAlphaF(bg.alphaF() * hoverAlpha);
                    }
                    painter.setBrush(bg);
                    painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5),
                                            Metrics::sf(Metrics::RadiusContainer),
                                            Metrics::sf(Metrics::RadiusContainer));
                }

                QRect textRect;
                QRect iconRect;
                if (m_tile) {
                    const QRect tileRect((width() - TileSize) / 2, 7, TileSize, TileSize);
                    painter.setPen(Qt::NoPen);
                    painter.setBrush(QColor(tileColors.background));
                    painter.drawRoundedRect(tileRect, Metrics::sf(9), Metrics::sf(9));
                    iconRect = tileRect.adjusted(Metrics::s(10), Metrics::s(10), Metrics::s(-10), Metrics::s(-10));
                    textRect = rect().adjusted(Metrics::s(3), TileSize + 11, Metrics::s(-3), Metrics::s(-4));
                } else {
                    iconRect = visual(QRect(Metrics::s(9), (height() - 16) / 2, Metrics::s(16), Metrics::s(16)));
                    textRect = visual(rect().adjusted(Metrics::s(34), 0, Metrics::s(-8), 0));
                }

                const auto foreground = m_tile ? tileColors.foreground
                                               : (m_link ? colors.accentSubtleText : colors.textSecondary);
                const qreal dpr = devicePixelRatioF();
                const int dprKey = qRound(dpr * 100.0);
                const quint64 generation = themeGeneration();
                if (m_cachedIcon.isNull() || m_cachedIconGen != generation || m_cachedIconFg != foreground
                    || m_cachedIconSize != iconRect.size() || m_cachedIconDpr != dprKey) {
                    m_cachedIcon = icons()->icon(m_icon, true, QColor(foreground)).pixmap(iconRect.size(), dpr);
                    m_cachedIconGen = generation;
                    m_cachedIconFg = foreground;
                    m_cachedIconSize = iconRect.size();
                    m_cachedIconDpr = dprKey;
                }
                painter.drawPixmap(iconRect, m_cachedIcon);
                painter.setFont(font());
                painter.setPen(QColor(m_link ? colors.accentSubtleText : colors.textPrimary));
                const auto alignment = m_tile ? Qt::AlignHCenter : Qt::AlignLeading;
                painter.drawText(textRect,
                                 alignment | Qt::AlignVCenter | Qt::TextSingleLine,
                                 fontMetrics().elidedText(text(), Qt::ElideRight, textRect.width()));
            }

        private:
            const QString m_icon;
            const int m_hue;
            const bool m_tile;
            bool m_link = false;
            bool m_selected = false;
            Motion::HoverFader m_hover{this};
            QPixmap m_cachedIcon;
            quint64 m_cachedIconGen = 0;
            QRgb m_cachedIconFg = 0;
            QSize m_cachedIconSize;
            int m_cachedIconDpr = 0;
        };

        class Picker final : public QWidget
        {
        public:
            Picker(QToolButton* anchor, QAction* newEntry, QAction* import)
                : QWidget(anchor, Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint)
                , m_anchor(anchor)
                , m_newEntry(newEntry)
                , m_import(import)
                , m_card(new QWidget(this))
                , m_heading(new QLabel(m_card))
                , m_search(new QLineEdit(m_card))
                , m_website(new Choice("qaflNewItemWebsite", "web", 0, false, m_card))
                , m_grid(new QGridLayout)
                , m_more(new Choice("qaflNewItemMore", "list", 2, true, m_card))
                , m_empty(new QLabel(m_card))
                , m_importRow(new Choice("qaflNewItemImport", "document-import", 0, false, m_card))
            {
                setObjectName(QStringLiteral("qaflNewItemPicker"));
                setAttribute(Qt::WA_TranslucentBackground);
                m_card->setObjectName(QStringLiteral("qaflNewItemCard"));
                m_card->setFixedWidth(Metrics::s(CardWidth));
                m_heading->setObjectName(QStringLiteral("qaflNewItemHeading"));
                Type::apply(m_heading, Type::subtitle);
                m_search->setObjectName(QStringLiteral("qaflNewItemSearch"));
                m_search->setMinimumHeight(Metrics::s(34));
                Type::apply(m_search, Type::body);
                Type::apply(m_empty, Type::body);
                m_more->setCheckable(true);
                m_importRow->setLinkStyle();

                auto* layout = new QVBoxLayout(m_card);
                layout->setContentsMargins(Metrics::s(Metrics::Space4),
                                           Metrics::s(Metrics::Space4),
                                           Metrics::s(Metrics::Space4),
                                           Metrics::s(10));
                layout->setSpacing(Metrics::s(Metrics::Space2));
                layout->addWidget(m_heading);
                layout->addWidget(m_search);
                layout->addWidget(m_website);
                layout->addLayout(m_grid);
                m_grid->setSpacing(Metrics::s(Metrics::Space1));
                for (int col = 0; col < Columns; ++col) {
                    m_grid->setColumnStretch(col, 1);
                }
                for (const auto& type : types) {
                    auto* choice = new Choice(type.info.id, type.info.icon, type.info.hue, !type.info.additional, m_card);
                    m_choices.append(choice);
                    if (type.info.additional) {
                        layout->addWidget(choice);
                    }
                    connect(choice, &Choice::clicked, this, [this, type = &type] { create({type, {}, {}}); });
                }
                layout->addWidget(m_empty);
                layout->addWidget(m_importRow);

                m_anchor->installEventFilter(this);
                m_anchor->window()->installEventFilter(this);
                m_search->installEventFilter(this);
                for (auto* choice : m_card->findChildren<QAbstractButton*>()) {
                    choice->installEventFilter(this);
                }
                connect(m_search, &QLineEdit::textChanged, this, &Picker::refreshChoices);
                connect(m_more, &Choice::clicked, this, [this] {
                    refreshChoices();
                    select(m_more);
                });
                connect(m_website, &Choice::clicked, this, [this] {
                    if (!m_host.isEmpty()) {
                        QString title = m_host.section(QLatin1Char('.'), 0, 0);
                        title.replace(0, 1, title.left(1).toUpper());
                        create({&types[0], title, m_url});
                    }
                });
                connect(m_importRow, &Choice::clicked, this, [this] {
                    dismissToWindow();
                    m_import->trigger();
                });
                connect(m_import, &QAction::changed, this, [this] {
                    m_importRow->setEnabled(m_import->isEnabled());
                    if (isVisible()) {
                        refreshChoices();
                    }
                });
                connect(m_newEntry, &QAction::changed, this, [this] {
                    if (!m_newEntry->isEnabled()) {
                        hide();
                    }
                });
                connect(m_anchor, &QToolButton::clicked, this, &Picker::open);
                translate();
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                QPainter painter(this);
                Painter::drawPopoverCard(painter, m_card->geometry());
                const auto footer = m_importRow->geometry().translated(m_card->pos());
                painter.setPen(QColor(current().borderSubtle));
                painter.drawLine(footer.left(), footer.top() - 4, footer.right(), footer.top() - 4);
            }

            void changeEvent(QEvent* event) override
            {
                QWidget::changeEvent(event);
                if (event->type() == QEvent::LanguageChange) {
                    translate();
                } else if (event->type() == QEvent::StyleChange && !isActive()) {
                    hide();
                }
            }

            bool eventFilter(QObject* object, QEvent* event) override
            {
                if (object == m_anchor || object == m_anchor->window()) {
                    if (event->type() == QEvent::Hide) {
                        hide();
                    }
                    if (isVisible() && (event->type() == QEvent::Move || event->type() == QEvent::Resize)) {
                        place();
                    }
                    return false;
                }
                if (event->type() == QEvent::FocusIn && object != m_search) {
                    select(static_cast<Choice*>(object));
                }
                if (event->type() == QEvent::KeyPress && isVisible()) {
                    return handleKey(static_cast<QKeyEvent*>(event));
                }
                return false;
            }

        private:
            void open()
            {
                if (!isActive() || !m_newEntry->isEnabled()) {
                    return;
                }
                if (layoutDirection() != m_anchor->layoutDirection()) {
                    setLayoutDirection(m_anchor->layoutDirection());
                }
                if (m_more->isChecked()) {
                    m_more->setChecked(false);
                }
                if (!m_search->text().isEmpty()) {
                    const QSignalBlocker blocker(m_search);
                    m_search->clear();
                }
                m_importRow->setEnabled(m_import->isEnabled());
                refreshChoices();
                place();
                m_search->setFocus(Qt::PopupFocusReason);
                Motion::showPalette(this);
                m_search->setFocus(Qt::PopupFocusReason);
            }

            void place()
            {
                const int x = isRightToLeft() ? 0 : m_anchor->width() - CardWidth;
                auto cardOrigin = m_anchor->mapToGlobal(QPoint(x, m_anchor->height() + 4));
                auto* layout = m_card->layout();
                if (layout) {
                    layout->activate();
                }
                const int cardHeight = layout ? layout->sizeHint().height() : m_card->sizeHint().height();
                if (const auto* screen = m_anchor->screen()) {
                    const QRect bounds = screen->availableGeometry().adjusted(
                        Metrics::s(8), Metrics::s(8), Metrics::s(-8), Metrics::s(-8));
                    // Only clamp when the anchor itself lies inside the available area.
                    // On the offscreen test platform the virtual screen is smaller than
                    // the window, so clamping would detach the card from its anchor.
                    const QRect anchorRect(m_anchor->mapToGlobal(QPoint(0, 0)), m_anchor->size());
                    if (bounds.contains(anchorRect)) {
                        cardOrigin.setX(qBound(bounds.left(), cardOrigin.x(),
                                                qMax(bounds.left(), bounds.right() - CardWidth + 1)));
                        if (cardOrigin.y() + cardHeight > bounds.bottom() + 1) {
                            const int aboveY = m_anchor->mapToGlobal(QPoint(0, -4)).y() - cardHeight;
                            cardOrigin.setY(aboveY >= bounds.top()
                                                ? aboveY
                                                : qMax(bounds.top(), bounds.bottom() - cardHeight + 1));
                        }
                        cardOrigin.setY(qMax(bounds.top(), cardOrigin.y()));
                    }
                }
                const QRect cardRect(cardOrigin, QSize(CardWidth, cardHeight));
                const auto popupRect = cardRect.marginsAdded(Painter::popoverShadowMargins);
                m_card->setGeometry(cardRect.translated(-popupRect.topLeft()));
                setGeometry(popupRect);
            }

            void translate()
            {
                m_heading->setText(Text::tr("What would you like to add?"));
                const auto placeholder = Text::tr("Search for a website or a type");
                m_search->setPlaceholderText(placeholder);
                m_search->setAccessibleName(placeholder);
                m_more->setText(Text::tr("More types"));
                m_empty->setText(Text::tr("No matching types"));
                m_importRow->setText(Text::tr("Import from 1Password, Bitwarden, Chrome or a CSV file"));
                for (int i = 0; i < m_choices.size(); ++i) {
                    m_choices[i]->setText(Text::tr(types[i].info.name));
                }
                refreshChoices();
            }

            void updateWebsite(const QString& query)
            {
                static const QRegularExpression scheme(QStringLiteral("^[a-zA-Z][a-zA-Z0-9+.-]*://"));
                m_host.clear();
                m_url.clear();
                if (query.contains(QLatin1Char('.')) && std::none_of(query.cbegin(), query.cend(), [](QChar ch) {
                        return ch.isSpace();
                    })) {
                    const auto url = scheme.match(query).hasMatch() ? query : QStringLiteral("https://") + query;
                    const QUrl parsed(url, QUrl::StrictMode);
                    if (parsed.isValid() && parsed.host().contains(QLatin1Char('.'))) {
                        m_url = url;
                        m_host = parsed.host();
                    }
                }
                m_website->setVisible(!m_host.isEmpty());
                m_search->setLayoutDirection(m_host.isEmpty() ? layoutDirection() : Qt::LeftToRight);
                m_search->setAlignment(Qt::AlignAbsolute | (m_search->isRightToLeft() ? Qt::AlignRight : Qt::AlignLeft));
                if (!m_host.isEmpty()) {
                    m_website->setText(Text::tr("Login for %1").arg(QStringLiteral("\u2066%1\u2069").arg(m_host)));
                }
            }

            void refreshChoices()
            {
                const auto query = m_search->text().trimmed();
                updateWebsite(query);
                const auto key = searchKey(query);
                const bool moreMatches = searchKey(m_more->text()).contains(key)
                    || searchKey(QStringLiteral("More types")).contains(key);

                QList<Choice*> tiles;
                QList<Choice*> additional;
                for (int i = 0; i < m_choices.size(); ++i) {
                    auto* choice = m_choices[i];
                    const auto& type = types[i];
                    const bool matches = searchKey(choice->text()).contains(key)
                        || searchKey(QString::fromLatin1(type.info.name)).contains(key);
                    const bool visible = type.info.additional
                        ? (m_more->isChecked() && moreMatches) || (!key.isEmpty() && matches)
                        : matches;
                    choice->setVisible(visible);
                    if (visible) {
                        (type.info.additional ? additional : tiles).append(choice);
                    }
                }
                m_more->setVisible(moreMatches);
                if (moreMatches) {
                    tiles.append(m_more);
                }

                const bool importEnabled = m_importRow->isEnabled();
                const bool layoutChanged = !m_layoutReady || tiles != m_lastTiles || additional != m_lastAdditional
                                           || m_host.isEmpty() != m_lastHostEmpty
                                           || importEnabled != m_lastImportEnabled;
                if (layoutChanged) {
                    // Repack the visible tiles so filtered results have no holes.
                    while (auto* item = m_grid->takeAt(0)) {
                        delete item;
                    }
                    m_rows.clear();
                    if (!m_host.isEmpty()) {
                        m_rows.append(QList<Choice*>{m_website});
                    }
                    for (int i = 0; i < tiles.size(); ++i) {
                        m_grid->addWidget(tiles[i], i / Columns, i % Columns);
                        if (i % Columns == 0) {
                            m_rows.append(QList<Choice*>{});
                        }
                        m_rows.last().append(tiles[i]);
                    }
                    for (auto* choice : additional) {
                        m_rows.append(QList<Choice*>{choice});
                    }
                    m_empty->setVisible(m_rows.isEmpty());
                    if (importEnabled) {
                        m_rows.append(QList<Choice*>{m_importRow});
                    }
                    QWidget* previous = m_search;
                    for (const auto& row : std::as_const(m_rows)) {
                        for (auto* choice : row) {
                            QWidget::setTabOrder(previous, choice);
                            previous = choice;
                        }
                    }
                    m_lastTiles = tiles;
                    m_lastAdditional = additional;
                    m_lastHostEmpty = m_host.isEmpty();
                    m_lastImportEnabled = importEnabled;
                    m_layoutReady = true;
                }
                const bool hasSelectable = !m_rows.isEmpty()
                                           && !(m_rows.size() == 1 && m_rows.first().size() == 1
                                                && m_rows.first().first() == m_importRow && m_empty->isVisible());
                select(hasSelectable ? m_rows.first().first() : nullptr);
                if (isVisible() && layoutChanged) {
                    place();
                }
            }

            void select(Choice* choice)
            {
                if (m_selected) {
                    m_selected->setSelected(false);
                }
                m_selected = choice;
                if (m_selected) {
                    m_selected->setSelected(true);
                }
            }

            bool handleKey(QKeyEvent* event)
            {
                if (event->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) {
                    return false;
                }
                switch (event->key()) {
                case Qt::Key_Escape:
                    dismissToWindow();
                    m_anchor->setFocus(Qt::PopupFocusReason);
                    return true;
                case Qt::Key_Return:
                case Qt::Key_Enter:
                    if (m_selected) {
                        m_selected->click();
                    }
                    return true;
                case Qt::Key_Left:
                case Qt::Key_Right:
                case Qt::Key_Up:
                case Qt::Key_Down:
                    moveSelection(event->key());
                    return true;
                default:
                    return false;
                }
            }

            void moveSelection(int key)
            {
                for (int row = 0; row < m_rows.size(); ++row) {
                    int col = m_rows[row].indexOf(m_selected);
                    if (col < 0) {
                        continue;
                    }
                    if (key == Qt::Key_Up || key == Qt::Key_Down) {
                        row = qBound(0, row + (key == Qt::Key_Up ? -1 : 1), m_rows.size() - 1);
                        col = qMin(col, m_rows[row].size() - 1);
                    } else {
                        col += (key == Qt::Key_Right) != isRightToLeft() ? 1 : -1;
                        if (col < 0 && row > 0) {
                            col = m_rows[--row].size() - 1;
                        } else if (col >= m_rows[row].size() && row + 1 < m_rows.size()) {
                            ++row;
                            col = 0;
                        }
                        col = qBound(0, col, m_rows[row].size() - 1);
                    }
                    m_search->setFocus(Qt::OtherFocusReason);
                    select(m_rows[row][col]);
                    return;
                }
                if (!m_rows.isEmpty()) {
                    select(m_rows.first().first());
                }
            }

            void dismissToWindow()
            {
                hide();
                // A queued activation from opening the popup can arrive after it is hidden.
                // Request activation for the main window before handing off to an action.
                m_anchor->window()->activateWindow();
            }

            void create(PendingTemplate item)
            {
                dismissToWindow();
                if (isActive() && m_newEntry->isEnabled()) {
                    const QScopedValueRollback scoped(pending, std::move(item));
                    m_newEntry->trigger();
                }
            }

            QToolButton* const m_anchor;
            QAction* const m_newEntry;
            QAction* const m_import;
            QWidget* const m_card;
            QLabel* const m_heading;
            QLineEdit* const m_search;
            Choice* const m_website;
            QGridLayout* const m_grid;
            Choice* const m_more;
            QLabel* const m_empty;
            Choice* const m_importRow;
            QList<Choice*> m_choices;
            QList<QList<Choice*>> m_rows;
            Choice* m_selected = nullptr;
            QString m_host;
            QString m_url;
            QList<Choice*> m_lastTiles;
            QList<Choice*> m_lastAdditional;
            bool m_lastHostEmpty = true;
            bool m_lastImportEnabled = true;
            bool m_layoutReady = false;
        };
    } // namespace

    void install(QToolButton* anchor, QAction* newEntry, QAction* import)
    {
        if (isActive() && newEntry && import) {
            new Picker(anchor, newEntry, import);
        }
    }

    namespace
    {
        class NewButton final : public QToolButton
        {
        public:
            explicit NewButton(QWidget* parent)
                : QToolButton(parent)
            {
                setObjectName(QStringLiteral("qaflListNewItem"));
                setFocusPolicy(Qt::StrongFocus);
                setAttribute(Qt::WA_Hover);
                refreshMetrics();
                connect(&Settings::changes(), &Settings::Changes::uiZoomChanged, this, &NewButton::refreshMetrics);
                connect(&Settings::changes(), &Settings::Changes::densityChanged, this, &NewButton::refreshMetrics);
                installThemeRefresh(this, [this] { update(); });
            }

            // Follows what paintEvent draws, so the word is whole in every language.
            QSize sizeHint() const override
            {
                return {2 * Metrics::s(Metrics::Space3) + Metrics::s(16) + Metrics::s(6)
                            + QFontMetrics(Type::controlLabel()).horizontalAdvance(text()) + Metrics::s(4),
                        Metrics::buttonHeight()};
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
                const bool rtl = isRightToLeft();
                const QColor ink(isEnabled() ? colors.textPrimary : colors.textDisabled);
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                QRectF body(rect());
                if (Painter::shouldDrawFocusRing(this)) {
                    const qreal ring = focusRingWidth();
                    painter.strokePath(Painter::boltPath(body.adjusted(ring / 2, ring / 2, -ring / 2, -ring / 2), rtl),
                                       QPen(QColor(colors.accent), ring));
                    const qreal inset = ring + Metrics::FocusRingOffset;
                    body.adjust(inset, inset, -inset, -inset);
                }
                const bool lit = isEnabled() && (underMouse() || isDown());
                painter.fillPath(Painter::boltPath(body, rtl), QColor(lit ? colors.bgControlHover : colors.bgControl));
                if (isHighContrast()) {
                    painter.strokePath(Painter::boltPath(body.adjusted(0.75, 0.75, -0.75, -0.75), rtl),
                                       QPen(QColor(colors.borderStrong), 1.5));
                }
                const int padding = Metrics::s(Metrics::Space3);
                const int side = Metrics::s(16);
                const auto visual = [this](const QRect& logical) {
                    return QStyle::visualRect(layoutDirection(), rect(), logical);
                };
                icons()
                    ->icon(QStringLiteral("entry-new"), true, ink)
                    .paint(&painter, visual({padding, (height() - side) / 2, side, side}));
                const int start = padding + side + Metrics::s(6);
                painter.setFont(Type::controlLabel());
                painter.setPen(ink);
                painter.drawText(visual({start, 0, width() - start - padding / 2, height()}),
                                 QStyle::visualAlignment(layoutDirection(), Qt::AlignLeading | Qt::AlignVCenter)
                                     | Qt::TextSingleLine,
                                 text());
            }

        private:
            void refreshMetrics()
            {
                setFixedHeight(Metrics::buttonHeight());
                updateGeometry();
            }
        };
    } // namespace

    QToolButton* createButton(QWidget* parent, QAction* newEntry, QAction* import)
    {
        auto* button = new NewButton(parent);
        const auto sync = [button, action = QPointer<QAction>(newEntry)] {
            const QString label = Text::tr("New item");
            button->setText(Text::tr("New"));
            button->setAccessibleName(label);
            button->setEnabled(action && action->isEnabled());
            const QString shortcut = action ? action->shortcut().toString(QKeySequence::NativeText) : QString();
            button->setToolTip(shortcut.isEmpty() ? label : QStringLiteral("%1 (%2)").arg(label, shortcut));
            button->updateGeometry();
        };
        sync();
        if (newEntry) {
            QObject::connect(newEntry, &QAction::changed, button, sync);
            if (import) {
                install(button, newEntry, import);
            } else {
                QObject::connect(button, &QToolButton::clicked, newEntry, &QAction::trigger);
            }
        }
        installThemeRefresh(button, sync); // also after a change of language
        return button;
    }

    void createLoginForWebsite(QAction* newEntry, const QString& title, const QString& url)
    {
        if (isActive() && newEntry && newEntry->isEnabled()) {
            const QScopedValueRollback scoped(pending, PendingTemplate{&types[0], title, url});
            newEntry->trigger();
        }
    }

    void createNamedLogin(QAction* newEntry, const QString& title)
    {
        createLoginForWebsite(newEntry, title, {});
    }

    void applyPending(Entry* entry)
    {
        if (!isActive() || !pending.type) {
            return;
        }
        const auto item = std::exchange(pending, {});
        if (item.type != &types[0]) {
            auto* attributes = entry->attributes();
            attributes->set(TypeAttribute, QString::fromLatin1(item.type->info.id));
            for (const auto& field : item.type->fields) {
                attributes->set(QString::fromLatin1(field.name), QString(), field.protect);
            }
        }
        if (!item.title.isEmpty()) {
            entry->setTitle(item.title);
        }
        if (!item.url.isEmpty()) {
            entry->setUrl(item.url);
        }
    }

    const std::array<TypeInfo, TypeCount>& itemTypes()
    {
        static const std::array<TypeInfo, TypeCount> infos = [] {
            std::array<TypeInfo, TypeCount> out{};
            for (int i = 0; i < TypeCount; ++i) {
                out[i] = types[i].info;
            }
            return out;
        }();
        return infos;
    }

    QString typeName(const TypeInfo& type)
    {
        return Text::tr(type.name);
    }

    int typeIndex(QStringView id)
    {
        const auto trimmed = id.trimmed();
        if (trimmed.isEmpty()) {
            return -1;
        }
        for (int i = 0; i < TypeCount; ++i) {
            if (trimmed.compare(QLatin1String(types[i].info.id), Qt::CaseInsensitive) == 0) {
                return i;
            }
        }
        return -1;
    }

    const TypeInfo* findType(QStringView id)
    {
        const int index = typeIndex(id);
        return index >= 0 ? &itemTypes()[index] : nullptr;
    }

    int detectTypeIndex(const Entry* entry)
    {
        constexpr int LoginIndex = 0;
        constexpr int SecureNoteIndex = 1;
        if (!entry) {
            return LoginIndex;
        }
        const auto* attributes = entry->attributes();
        if (!attributes) {
            return LoginIndex;
        }
        if (attributes->contains(TypeAttribute) && !attributes->isProtected(TypeAttribute)) {
            const int index = typeIndex(attributes->value(TypeAttribute));
            if (index >= 0) {
                return index;
            }
        }
        if (entry->hasTotp() || !attributes->value(EntryAttributes::URLKey).isEmpty()) {
            return LoginIndex;
        }
        const bool hasUsername = !attributes->value(EntryAttributes::UserNameKey).isEmpty();
        const bool hasPassword = !attributes->value(EntryAttributes::PasswordKey).isEmpty();
        if (hasUsername && hasPassword) {
            return LoginIndex;
        }
        if (!hasUsername && !hasPassword && !attributes->value(EntryAttributes::NotesKey).isEmpty()) {
            return SecureNoteIndex;
        }
        return LoginIndex;
    }

    const TypeInfo& detectType(const Entry* entry)
    {
        return itemTypes()[detectTypeIndex(entry)];
    }

    TypeCounts countGroupByType(const Group* group, const Group* recycleBin)
    {
        TypeCounts counts{};
        accumulateGroup(group, recycleBin, counts);
        return counts;
    }
} // namespace Qafl::NewItem
