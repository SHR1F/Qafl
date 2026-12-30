/*
 * Copyright (C) 2026 Qafl contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

// The window under "New": pick a type, name a website, or paste a message and see where each part of it goes.

#include "gui/qafl/home/QaflNewItem_p.h"

#include "gui/Icons.h"
#include "gui/qafl/windows/QaflWindowForm.h"
#include "gui/styles/qafl/QaflFieldRow.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflMotion.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflRows.h"
#include "gui/styles/qafl/QaflType.h"

#include <QAction>
#include <QCoreApplication>
#include <QGridLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QRegularExpression>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QToolButton>
#include <QUrl>

#include <algorithm>

namespace Qafl::NewItem
{
    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::NewItem)
        };

        constexpr int CardWidth = 420;
        constexpr int CardPadding = 18;
        constexpr int Columns = 3;
        constexpr int MoreColumns = 2;
        constexpr int TileHeight = 74;
        constexpr int TilePadding = 12;
        constexpr int LineHeight = 40;
        constexpr int GlyphSide = 20;
        constexpr int SmallGlyphSide = 18;
        constexpr int FieldHeight = 42;
        constexpr int AnchorGap = 4;
        constexpr int ScreenGap = 8;

        QString searchKey(const QString& text)
        {
            static const QRegularExpression marks(QStringLiteral("\\p{M}"));
            return text.toCaseFolded().normalized(QString::NormalizationForm_D).remove(marks);
        }

        // One thing to choose. The keyboard stays in the field above, so the chosen one is lit, not focused.
        class Choice final : public QAbstractButton
        {
        public:
            enum class Shape
            {
                Tile, // the usual types: a glyph over a word
                Small, // the rarer ones: a glyph beside a word
                Line, // across the whole width, without a ground of its own
            };

            Choice(const char* name, const char* icon, Shape shape, QWidget* parent)
                : QAbstractButton(parent)
                , m_icon(QString::fromLatin1(icon))
                , m_shape(shape)
            {
                setObjectName(QString::fromLatin1(name));
                setFocusPolicy(Qt::TabFocus);
                setCursor(Qt::PointingHandCursor);
                setAttribute(Qt::WA_Hover);
                Painter::followKeys(this);
                Type::apply(this, shape == Shape::Tile ? Type::bodyMedium : Type::body);
                setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
                refreshMetrics();
            }

            void refreshMetrics()
            {
                setFixedHeight(m_shape == Shape::Tile
                                   ? std::max(Metrics::s(TileHeight),
                                              Metrics::s(TilePadding) + Metrics::s(GlyphSide)
                                                  + Metrics::s(Metrics::Space2) + fontMetrics().height()
                                                                     + Metrics::s(TilePadding))
                                   : std::max(Metrics::s(LineHeight), fontMetrics().height() + Metrics::s(12)));
            }

            void setSelected(bool selected)
            {
                m_selected = selected;
                update();
            }

            void setUnfolds(bool unfolds)
            {
                m_unfolds = unfolds;
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                const auto colors = current();
                const bool selected = m_selected && isEnabled();
                const bool lit = isEnabled() && (underMouse() || isDown());
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                const qreal radius = Metrics::sf(Metrics::RadiusJoinedRow);
                QRectF body(rect());
                if (Painter::shouldDrawFocusRing(this)) {
                    const qreal ring = focusRingWidth();
                    painter.setPen(QPen(QColor(colors.accent), ring));
                    painter.setBrush(Qt::NoBrush);
                    painter.drawRoundedRect(body.adjusted(ring / 2, ring / 2, -ring / 2, -ring / 2), radius, radius);
                    const qreal inset = ring + Metrics::FocusRingOffset;
                    body.adjust(inset, inset, -inset, -inset);
                }
                const bool ground = m_shape != Shape::Line;
                if (ground || selected || lit) {
                    painter.setPen(Qt::NoPen);
                    painter.setBrush(QColor(selected ? colors.accentSubtle
                                            : lit    ? colors.bgControlHover
                                                     : colors.bgSurfaceAlt));
                    painter.drawRoundedRect(body, radius, radius);
                }
                if (isHighContrast() && (ground || selected)) {
                    const qreal line = selected ? 2.0 : 1.0;
                    painter.setPen(QPen(QColor(selected ? colors.accent : colors.borderStrong), line));
                    painter.setBrush(Qt::NoBrush);
                    painter.drawRoundedRect(body.adjusted(line / 2, line / 2, -line / 2, -line / 2), radius, radius);
                }

                const auto visual = [this](const QRect& logical) {
                    return QStyle::visualRect(layoutDirection(), rect(), logical);
                };
                const QColor ink(!isEnabled() ? colors.textDisabled
                                 : selected   ? colors.accentSubtleText
                                              : colors.textPrimary);
                const QColor quiet(!isEnabled()             ? colors.textDisabled
                                   : selected               ? colors.accentSubtleText
                                   : m_shape == Shape::Tile ? colors.accent
                                                            : colors.textSecondary);
                const int padding = Metrics::s(TilePadding);
                const int side = Metrics::s(m_shape == Shape::Tile ? GlyphSide : SmallGlyphSide);
                QRect words;
                if (m_shape == Shape::Tile) {
                    icons()->icon(m_icon, true, quiet).paint(&painter, visual({padding, padding, side, side}));
                    const int height = fontMetrics().height();
                    words = {padding, this->height() - padding - height, width() - padding - Metrics::s(6), height};
                } else {
                    icons()
                        ->icon(m_icon, true, quiet)
                        .paint(&painter, visual({padding, (height() - side) / 2, side, side}));
                    const int start = padding + side + Metrics::s(10);
                    const int end = padding + (m_unfolds ? side : 0);
                    words = {start, 0, width() - start - end, height()};
                }
                if (m_unfolds) {
                    const QRect at = visual({width() - padding - side, (height() - side) / 2, side, side});
                    painter.save();
                    if (isChecked()) {
                        painter.translate(0, 2 * QRectF(at).center().y());
                        painter.scale(1, -1);
                    }
                    icons()->icon(QStringLiteral("chevron-down"), true, quiet).paint(&painter, at);
                    painter.restore();
                }
                painter.setFont(font());
                painter.setPen(ink);
                painter.drawText(visual(words),
                                 QStyle::visualAlignment(layoutDirection(), Qt::AlignLeading | Qt::AlignVCenter)
                                     | Qt::TextSingleLine,
                                 fontMetrics().elidedText(text(), Qt::ElideRight, words.width()));
            }

        private:
            const QString m_icon;
            const Shape m_shape;
            bool m_selected = false;
            bool m_unfolds = false;
        };

        // Where each part of a pasted message goes, before anything is made of it.
        class Found final : public QWidget
        {
        public:
            explicit Found(QWidget* parent)
                : QWidget(parent)
                , m_scroll(new QScrollArea(this))
                , m_rows(new RowList)
                , m_note(new QLabel(this))
                , m_make(new QPushButton(this))
                , m_again(new QPushButton(this))
            {
                setObjectName(QStringLiteral("qaflNewItemFound"));
                m_make->setObjectName(QStringLiteral("qaflNewItemMake"));
                m_again->setObjectName(QStringLiteral("qaflNewItemAgain"));
                m_rows->setObjectName(QStringLiteral("qaflNewItemParts"));
                m_scroll->setFrameShape(QFrame::NoFrame);
                m_scroll->setWidgetResizable(true);
                m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
                m_scroll->setFocusPolicy(Qt::NoFocus);
                m_scroll->setWidget(m_rows);
                m_scroll->viewport()->setAutoFillBackground(false);
                m_rows->setAutoFillBackground(false);
                m_note->setWordWrap(true);
                Type::apply(m_note, Type::listSecondary);
                Windows::setQuiet(m_note);
                Windows::setLook(m_make, Windows::Look::Main);
                Windows::setLook(m_again, Windows::Look::Words);

                auto* layout = new QVBoxLayout(this);
                layout->setContentsMargins(0, 0, 0, 0);
                layout->setSpacing(Metrics::s(Metrics::Space3));
                layout->addWidget(m_scroll);
                layout->addWidget(m_note);
                auto* end = new QHBoxLayout;
                end->setSpacing(Metrics::s(Metrics::Space2));
                end->addWidget(m_make);
                end->addWidget(m_again);
                end->addStretch(1);
                layout->addLayout(end);
            }

            QPushButton* make() const
            {
                return m_make;
            }

            QPushButton* again() const
            {
                return m_again;
            }

            void show(const Paste::Sorted& found, int width, int mostHeight)
            {
                m_rows->clearRows();
                const bool note = found.kind == Paste::Kind::Note;
                add(Text::tr("Name"), found.kind == Paste::Kind::Login ? found.title : QString());
                add(Text::tr("Website"), QUrl(found.url).toDisplayString(), false, true);
                add(Text::tr("Network name"), found.network);
                add(Text::tr("Username"), found.username, false, true);
                add(Text::tr("Cardholder name"), found.cardHolder);
                add(Text::tr("Card number"), found.cardNumber, true, true);
                add(Text::tr("Expiry date"), found.expiry, false, true);
                add(Text::tr("Security code"), found.securityCode, true, true);
                add(Text::tr("Password"), found.password, true, true);
                add(Text::tr("One-time code"),
                    found.code.isEmpty() ? QString() : Text::tr("The key that makes the codes"));
                add(note ? Text::tr("Your text") : Text::tr("The rest, kept as a note"), found.rest);
                m_note->setText(note ? Text::tr("There is no login in it, so it can be kept as a secure note.")
                                     : Text::tr("You can change all of it on the next page, before it is saved."));
                m_make->setText(note ? Text::tr("Keep it as a note") : Text::tr("Make the item"));
                m_again->setText(Text::tr("Start over"));
                m_rows->setFixedWidth(width);
                m_rows->layout()->activate();
                const int wanted = m_rows->layout()->hasHeightForWidth() ? m_rows->layout()->heightForWidth(width)
                                                                         : m_rows->sizeHint().height();
                const int height = std::min(wanted, mostHeight);
                m_rows->setMinimumWidth(0);
                m_rows->setMaximumWidth(QWIDGETSIZE_MAX);
                m_scroll->setVerticalScrollBarPolicy(wanted > mostHeight ? Qt::ScrollBarAsNeeded
                                                                         : Qt::ScrollBarAlwaysOff);
                m_scroll->setFixedHeight(height);
                m_scroll->verticalScrollBar()->setValue(0);
            }

            void wipe()
            {
                for (auto* row : m_rows->rows()) {
                    if (auto* value = qobject_cast<ValueRow*>(row)) {
                        value->wipe();
                    }
                }
                m_rows->clearRows();
            }

        private:
            void add(const QString& name, const QString& text, bool secret = false, bool leftToRight = false)
            {
                if (text.isEmpty()) {
                    return;
                }
                auto* row = new ValueRow(m_rows);
                row->setCopyOnClick(false);
                ValueRow::Value value;
                value.name = name;
                value.text = text;
                value.secret = secret;
                value.mono = secret;
                value.leftToRight = leftToRight;
                value.objectName = QStringLiteral("qaflNewItem");
                row->setValue(value);
                if (auto* copy = row->copyButton()) {
                    row->setCopyButton(nullptr);
                    copy->hide();
                }
                m_rows->addRow(row);
                row->show(); // a row that was never shown has no height to measure
            }

            QScrollArea* const m_scroll;
            RowList* const m_rows;
            QLabel* const m_note;
            QPushButton* const m_make;
            QPushButton* const m_again;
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
                , m_start(new QWidget(m_card))
                , m_search(new QLineEdit(m_start))
                , m_website(new Choice("qaflNewItemWebsite", "web", Choice::Shape::Small, m_start))
                , m_grid(new QGridLayout)
                , m_more(new Choice("qaflNewItemMore", "list", Choice::Shape::Line, m_start))
                , m_moreGrid(new QGridLayout)
                , m_empty(new QLabel(m_start))
                , m_importRow(new Choice("qaflNewItemImport", "document-import", Choice::Shape::Line, m_start))
                , m_found(new Found(m_card))
            {
                setObjectName(QStringLiteral("qaflNewItemPicker"));
                setAttribute(Qt::WA_TranslucentBackground);
                m_card->setObjectName(QStringLiteral("qaflNewItemCard"));
                m_heading->setObjectName(QStringLiteral("qaflNewItemHeading"));
                Type::apply(m_heading, Type::sectionHeading);
                m_search->setObjectName(QStringLiteral("qaflNewItemSearch"));
                Type::apply(m_search, Type::body);
                Type::apply(m_empty, Type::body);
                Windows::setQuiet(m_empty);
                m_more->setCheckable(true);
                m_more->setUnfolds(true);
                buildLayout();
                m_found->hide();

                m_anchor->installEventFilter(this);
                m_anchor->window()->installEventFilter(this);
                m_search->installEventFilter(this);
                for (auto* choice : m_start->findChildren<QAbstractButton*>()) {
                    choice->installEventFilter(this);
                }
                connect(m_search, &QLineEdit::textChanged, this, &Picker::readField);
                connect(m_more, &Choice::clicked, this, [this] {
                    refreshChoices();
                    select(m_more);
                });
                connect(m_website, &Choice::clicked, this, [this] {
                    if (!m_url.isEmpty()) {
                        Draft draft;
                        draft.title = Paste::siteName(m_url);
                        draft.url = m_url;
                        create(draft);
                    }
                });
                connect(m_importRow, &Choice::clicked, this, [this] {
                    dismissToWindow();
                    m_import->trigger();
                });
                connect(m_found->make(), &QPushButton::clicked, this, [this] { create(draftOf(m_sorted)); });
                connect(m_found->again(), &QPushButton::clicked, this, [this] {
                    m_search->clear();
                    m_search->setFocus(Qt::OtherFocusReason);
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
                refreshMetrics();
                translate();
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                QPainter painter(this);
                Painter::drawPopoverCard(painter, m_card->geometry(), true);
                if (m_start->isVisible() && m_importRow->isVisible()) {
                    const auto footer = QRect(m_importRow->mapTo(this, QPoint()), m_importRow->size());
                    const int y = footer.top() - Metrics::s(Metrics::Space1);
                    painter.setPen(QColor(current().borderSubtle));
                    painter.drawLine(footer.left(), y, footer.right(), y);
                }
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

            void hideEvent(QHideEvent* event) override
            {
                QWidget::hideEvent(event);
                // A pasted message stays nowhere once the window is gone.
                m_sorted = {};
                m_found->wipe();
                const QSignalBlocker blocker(m_search);
                m_search->clear();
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

            void keyPressEvent(QKeyEvent* event) override
            {
                if (event->key() == Qt::Key_Escape) {
                    leave();
                    return;
                }
                // Outside a dialog a button does not listen to Enter by itself.
                if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
                    if (auto* button = qobject_cast<QPushButton*>(focusWidget()); button && !event->isAutoRepeat()) {
                        button->click();
                        return;
                    }
                }
                QWidget::keyPressEvent(event);
            }

        private:
            void buildLayout()
            {
                auto* card = new QVBoxLayout(m_card);
                card->addWidget(m_heading);
                card->addWidget(m_start);
                card->addWidget(m_found);

                auto* start = new QVBoxLayout(m_start);
                start->setContentsMargins(0, 0, 0, 0);
                start->addWidget(m_search);
                start->addWidget(m_website);
                start->addLayout(m_grid);
                start->addWidget(m_more);
                start->addLayout(m_moreGrid);
                start->addWidget(m_empty);
                start->addWidget(m_importRow);
                for (int column = 0; column < Columns; ++column) {
                    m_grid->setColumnStretch(column, 1);
                }
                for (int column = 0; column < MoreColumns; ++column) {
                    m_moreGrid->setColumnStretch(column, 1);
                }
                for (int i = 0; i < TypeCount; ++i) {
                    const auto& type = itemTypes().at(size_t(i));
                    auto* choice = new Choice(
                        type.id, type.icon, type.additional ? Choice::Shape::Small : Choice::Shape::Tile, m_start);
                    m_choices.append(choice);
                    connect(choice, &Choice::clicked, this, [this, i] {
                        Draft draft;
                        draft.type = i;
                        create(draft);
                    });
                }
            }

            void refreshMetrics()
            {
                m_card->setFixedWidth(Metrics::s(CardWidth));
                const int padding = Metrics::s(CardPadding);
                m_card->layout()->setContentsMargins(padding, padding, padding, Metrics::s(Metrics::Space3));
                m_card->layout()->setSpacing(Metrics::s(Metrics::Space3));
                m_start->layout()->setSpacing(Metrics::s(Metrics::Space2));
                m_grid->setSpacing(Metrics::s(Metrics::Space2));
                m_moreGrid->setSpacing(Metrics::s(Metrics::Space2));
                m_search->setMinimumHeight(Metrics::s(FieldHeight));
                for (auto* button : m_start->findChildren<QAbstractButton*>()) {
                    if (auto* choice = dynamic_cast<Choice*>(button)) {
                        choice->refreshMetrics();
                    }
                }
            }

            void open()
            {
                if (!isActive() || !m_newEntry->isEnabled()) {
                    return;
                }
                if (layoutDirection() != m_anchor->layoutDirection()) {
                    setLayoutDirection(m_anchor->layoutDirection());
                }
                m_more->setChecked(false);
                m_importRow->setEnabled(m_import->isEnabled());
                refreshMetrics();
                readField();
                place();
                m_search->setFocus(Qt::PopupFocusReason);
                Motion::showPalette(this);
                m_search->setFocus(Qt::PopupFocusReason);
            }

            QRect room() const
            {
                const auto* screen = m_anchor->screen();
                const int gap = Metrics::s(ScreenGap);
                return screen ? screen->availableGeometry().adjusted(gap, gap, -gap, -gap) : QRect();
            }

            void place()
            {
                const int width = Metrics::s(CardWidth);
                const int gap = Metrics::s(AnchorGap);
                const int x = isRightToLeft() ? 0 : m_anchor->width() - width;
                auto origin = m_anchor->mapToGlobal(QPoint(x, m_anchor->height() + gap));
                for (auto* part : {static_cast<QWidget*>(m_found), m_start, m_card}) {
                    part->layout()->invalidate();
                    part->layout()->activate();
                }
                auto* layout = m_card->layout();
                const int height =
                    layout->hasHeightForWidth() ? layout->totalHeightForWidth(width) : layout->totalSizeHint().height();
                const auto bounds = room();
                // Only when the button itself is on the screen: a window half outside keeps its picker beside it.
                if (bounds.contains(QRect(m_anchor->mapToGlobal(QPoint()), m_anchor->size()))) {
                    origin.setX(
                        std::clamp(origin.x(), bounds.left(), std::max(bounds.left(), bounds.right() - width + 1)));
                    if (origin.y() + height > bounds.bottom() + 1) {
                        const int above = m_anchor->mapToGlobal(QPoint(0, -gap)).y() - height;
                        origin.setY(above >= bounds.top() ? above
                                                          : std::max(bounds.top(), bounds.bottom() - height + 1));
                    }
                }
                const QRect card(origin, QSize(width, height));
                const auto popup = card.marginsAdded(Painter::popoverShadowMargins);
                m_card->setGeometry(card.translated(-popup.topLeft()));
                setGeometry(popup);
                update();
            }

            void translate()
            {
                const auto placeholder = Text::tr("Name a website, or paste a message with a login");
                m_search->setPlaceholderText(placeholder);
                m_search->setAccessibleName(placeholder);
                m_more->setText(Text::tr("More types"));
                m_empty->setText(Text::tr("No matching types"));
                m_importRow->setText(Text::tr("Bring in passwords from another app"));
                for (int i = 0; i < m_choices.size(); ++i) {
                    m_choices[i]->setText(typeName(itemTypes().at(size_t(i))));
                }
                readField();
            }

            // A word is looked for among the types, an address offers a login for it, and a message is sorted.
            void readField()
            {
                m_sorted = Paste::sort(m_search->text());
                const bool found = m_sorted.kind != Paste::Kind::Nothing;
                m_heading->setText(!found                               ? Text::tr("What are you adding?")
                                   : m_sorted.kind == Paste::Kind::Note ? Text::tr("Keep this text?")
                                                                        : Text::tr("Qafl found this in your message"));
                if (found) {
                    const int width = Metrics::s(CardWidth) - 2 * Metrics::s(CardPadding);
                    const int others = Metrics::s(220); // the heading, the sentence and the buttons
                    m_found->show(m_sorted, width, std::max(Metrics::s(120), room().height() - others));
                }
                const bool changed = m_start->isHidden() != found;
                m_start->setVisible(!found);
                m_found->setVisible(found);
                if (found && changed && isVisible()) {
                    m_found->make()->setFocus(Qt::OtherFocusReason);
                }
                if (!found) {
                    refreshChoices();
                }
                if (isVisible()) {
                    place();
                }
            }

            void updateWebsite(const QString& query)
            {
                static const QRegularExpression scheme(QStringLiteral("^[a-zA-Z][a-zA-Z0-9+.-]*://"));
                static const QRegularExpression space(QStringLiteral("\\s"));
                m_host.clear();
                m_url.clear();
                if (query.contains(QLatin1Char('.')) && !query.contains(QLatin1Char('@')) && !query.contains(space)) {
                    const auto url = scheme.match(query).hasMatch() ? query : QStringLiteral("https://") + query;
                    const QUrl parsed(url, QUrl::StrictMode);
                    if (parsed.isValid() && parsed.host().contains(QLatin1Char('.'))) {
                        m_url = url;
                        m_host = parsed.host();
                    }
                }
                m_website->setVisible(!m_host.isEmpty());
                m_search->setLayoutDirection(m_host.isEmpty() ? layoutDirection() : Qt::LeftToRight);
                m_search->setAlignment(Qt::AlignAbsolute
                                       | (m_search->isRightToLeft() ? Qt::AlignRight : Qt::AlignLeft));
                if (!m_host.isEmpty()) {
                    m_website->setText(Text::tr("Login for %1").arg(QStringLiteral("\u2066%1\u2069").arg(m_host)));
                }
            }

            void refreshChoices()
            {
                const auto query = m_search->text().trimmed();
                updateWebsite(query);
                const auto key = searchKey(query);
                const auto fits = [&key](const QString& shown, const char* english) {
                    return searchKey(shown).contains(key) || searchKey(QString::fromLatin1(english)).contains(key);
                };
                const bool moreFits = fits(m_more->text(), "More types");

                QList<Choice*> tiles;
                QList<Choice*> small;
                for (int i = 0; i < m_choices.size(); ++i) {
                    auto* choice = m_choices[i];
                    const auto& type = itemTypes().at(size_t(i));
                    const bool matches = fits(choice->text(), type.name);
                    const bool visible =
                        type.additional ? (m_more->isChecked() && moreFits) || (!key.isEmpty() && matches) : matches;
                    choice->setVisible(visible);
                    if (visible) {
                        (type.additional ? small : tiles).append(choice);
                    }
                }
                m_more->setVisible(moreFits);
                layOutChoices(tiles, small);
                const bool any = !m_host.isEmpty() || !tiles.isEmpty() || !small.isEmpty() || moreFits;
                m_empty->setVisible(!any);
                m_importRow->setVisible(m_importRow->isEnabled());
                select(any ? m_rows.first().first() : nullptr);
                if (isVisible()) {
                    place();
                }
            }

            // Packed anew, so a search leaves no holes; the arrow keys go by the same rows.
            void layOutChoices(const QList<Choice*>& tiles, const QList<Choice*>& small)
            {
                for (auto* grid : {m_grid, m_moreGrid}) {
                    while (auto* item = grid->takeAt(0)) {
                        delete item;
                    }
                }
                m_rows.clear();
                if (!m_host.isEmpty()) {
                    m_rows.append(QList<Choice*>{m_website});
                }
                const auto fill = [this](QGridLayout* grid, const QList<Choice*>& choices, int columns) {
                    for (int i = 0; i < choices.size(); ++i) {
                        grid->addWidget(choices[i], i / columns, i % columns);
                        if (i % columns == 0) {
                            m_rows.append(QList<Choice*>{});
                        }
                        m_rows.last().append(choices[i]);
                    }
                };
                fill(m_grid, tiles, Columns);
                if (!m_more->isHidden()) {
                    m_rows.append(QList<Choice*>{m_more});
                }
                fill(m_moreGrid, small, MoreColumns);
                if (m_importRow->isEnabled()) {
                    m_rows.append(QList<Choice*>{m_importRow});
                }
                QWidget* previous = m_search;
                for (const auto& row : std::as_const(m_rows)) {
                    for (auto* choice : row) {
                        QWidget::setTabOrder(previous, choice);
                        previous = choice;
                    }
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
                if (event->modifiers()
                    & (Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) {
                    return false;
                }
                switch (event->key()) {
                case Qt::Key_Escape:
                    leave();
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
                    int column = int(m_rows[row].indexOf(m_selected));
                    if (column < 0) {
                        continue;
                    }
                    if (key == Qt::Key_Up || key == Qt::Key_Down) {
                        row = std::clamp(row + (key == Qt::Key_Up ? -1 : 1), 0, int(m_rows.size()) - 1);
                        column = std::min(column, int(m_rows[row].size()) - 1);
                    } else {
                        column += (key == Qt::Key_Right) != isRightToLeft() ? 1 : -1;
                        if (column < 0 && row > 0) {
                            column = int(m_rows[--row].size()) - 1;
                        } else if (column >= m_rows[row].size() && row + 1 < m_rows.size()) {
                            ++row;
                            column = 0;
                        }
                        column = std::clamp(column, 0, int(m_rows[row].size()) - 1);
                    }
                    m_search->setFocus(Qt::OtherFocusReason);
                    select(m_rows[row][column]);
                    return;
                }
                if (!m_rows.isEmpty()) {
                    select(m_rows.first().first());
                }
            }

            void leave()
            {
                dismissToWindow();
                m_anchor->setFocus(Qt::PopupFocusReason);
            }

            void dismissToWindow()
            {
                hide();
                // A queued activation from opening the popup can arrive after it is hidden.
                // Request activation for the main window before handing off to an action.
                m_anchor->window()->activateWindow();
            }

            void create(const Draft& draft)
            {
                // The draft is a copy: hiding the window forgets the message.
                const auto copy = draft;
                dismissToWindow();
                start(m_newEntry, copy);
            }

            QToolButton* const m_anchor;
            QAction* const m_newEntry;
            QAction* const m_import;
            QWidget* const m_card;
            QLabel* const m_heading;
            QWidget* const m_start;
            QLineEdit* const m_search;
            Choice* const m_website;
            QGridLayout* const m_grid;
            Choice* const m_more;
            QGridLayout* const m_moreGrid;
            QLabel* const m_empty;
            Choice* const m_importRow;
            Found* const m_found;
            QList<Choice*> m_choices;
            QList<QList<Choice*>> m_rows;
            Choice* m_selected = nullptr;
            Paste::Sorted m_sorted;
            QString m_host;
            QString m_url;
        };
    } // namespace

    void installPicker(QToolButton* anchor, QAction* newEntry, QAction* import)
    {
        new Picker(anchor, newEntry, import);
    }
} // namespace Qafl::NewItem
