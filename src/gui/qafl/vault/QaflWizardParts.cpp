/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gui/qafl/vault/QaflWizardParts.h"

#include "gui/Icons.h"
#include "gui/qafl/windows/QaflWindowForm.h"
#include "gui/styles/qafl/QaflDoor.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflType.h"

#include <QButtonGroup>
#include <QCoreApplication>
#include <QEvent>
#include <QFontMetrics>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QScreen>
#include <QStyle>
#include <QVBoxLayout>
#include <QWizard>

#include <algorithm>

namespace Qafl::Wizards
{
    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::Wizards)
        };

        constexpr int LineHeight = 64;
        constexpr int PictureSide = 36;
        constexpr int GlyphSide = 18;
        constexpr int TilePadding = 14;
        constexpr int TileGap = 10;
        constexpr int DoorWidth = 260;
        constexpr int DoorNeeds = 480; // what the page keeps beside the door
        constexpr int LeastWidth = 440;
        constexpr int LeastHeight = 420;
        constexpr int WindowHeight = 680;
        constexpr int PageMargin = 24; // what a page keeps at its sides
        constexpr int RulerHeight = 2; // the line that Qt draws, in its own code
        constexpr int TitleBar = 48; // the system's own, and some air under it

        // A short line for each step, filled as far as one has come.
        class Steps final : public QWidget
        {
        public:
            Steps(int step, int steps, QWidget* parent)
                : QWidget(parent)
                , m_step(step)
                , m_steps(steps)
            {
                setFixedSize(steps * Metrics::s(22) + (steps - 1) * Metrics::s(4), Metrics::s(4));
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                const auto colors = current();
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                painter.setPen(Qt::NoPen);
                const qreal gap = Metrics::sf(4);
                const qreal part = (width() - (m_steps - 1) * gap) / m_steps;
                for (int i = 0; i < m_steps; ++i) {
                    const int at = isRightToLeft() ? m_steps - 1 - i : i;
                    painter.setBrush(QColor(i < m_step ? colors.accent : colors.bgControl));
                    painter.drawRoundedRect(QRectF(at * (part + gap), 0, part, height()), height() / 2.0, height() / 2.0);
                }
            }

        private:
            const int m_step;
            const int m_steps;
        };

        // Gives the door its room, or takes it when the window is too narrow for both.
        class Room final : public QObject
        {
        public:
            Room(QWizard* wizard, Door::Side* door, int pageWidth)
                : QObject(wizard)
                , m_wizard(wizard)
                , m_door(door)
            {
                wizard->installEventFilter(this);
                const auto* screen = wizard->parentWidget() ? wizard->parentWidget()->screen() : wizard->screen();
                const QSize there = screen->availableSize() - QSize(Metrics::s(TilePadding), TitleBar);
                const QSize least = Metrics::size(LeastWidth, LeastHeight).boundedTo(there);
                wizard->setMinimumSize(least);
                wizard->resize(Metrics::size(DoorWidth + pageWidth, WindowHeight).boundedTo(there).expandedTo(least));
                share();
            }

        protected:
            bool eventFilter(QObject*, QEvent* event) override
            {
                if (event->type() == QEvent::Resize) {
                    share();
                } else if (event->type() == QEvent::Show || event->type() == QEvent::LayoutRequest) {
                    lineUp();
                }
                return false;
            }

        private:
            // The buttons under the page they belong to, without the line that Qt draws between them. Qt makes
            // both anew now and then.
            void lineUp()
            {
                auto* next = m_wizard->button(QWizard::NextButton);
                auto* place = next->parentWidget();
                auto* lines = place->layout();
                const int side = Metrics::s(PageMargin);
                for (int i = 0; lines && i < lines->count(); ++i) {
                    auto* buttons = lines->itemAt(i)->layout();
                    if (buttons && buttons->indexOf(next) >= 0 && buttons->contentsMargins().left() != side) {
                        buttons->setContentsMargins(side, 0, side, Metrics::s(Metrics::Space2));
                    }
                }
                for (auto* child : place->findChildren<QWidget*>(QString(), Qt::FindDirectChildrenOnly)) {
                    if (child->minimumHeight() == RulerHeight && child->maximumHeight() == RulerHeight && !child->isHidden()) {
                        child->hide();
                    }
                }
            }

            void share()
            {
                const int width = m_wizard->width() >= Metrics::s(DoorWidth + DoorNeeds) ? Metrics::s(DoorWidth) : 0;
                if (width != m_width) {
                    m_width = width;
                    m_door->standIn(m_wizard, width);
                    m_door->setVisible(width > 0);
                }
            }

            QWizard* const m_wizard;
            Door::Side* const m_door;
            int m_width = -1;
        };
    } // namespace

    Header makeHeader(QWidget* parent, int step, int steps, const QString& title, const QString& sentence)
    {
        Header header;
        header.root = new QWidget(parent);
        auto* lines = new QVBoxLayout(header.root);
        lines->setContentsMargins(0, 0, 0, 0);
        lines->setSpacing(Metrics::s(6));
        const auto add = [&](const char* name, const QString& text, Type::Style style, bool quiet) {
            auto* label = new QLabel(text, header.root);
            label->setObjectName(QLatin1String(name));
            label->setTextFormat(Qt::PlainText);
            label->setWordWrap(true);
            Type::startWithLanguage(label, Qt::AlignTop);
            Type::apply(label, style);
            Windows::setQuiet(label, quiet);
            return label;
        };
        auto* first = new QHBoxLayout;
        first->setSpacing(Metrics::s(10));
        header.step = add("qaflStepLabel", Text::tr("Step %1 of %2").arg(step).arg(steps), Type::caption, true);
        header.step->setWordWrap(false);
        first->addWidget(header.step);
        first->addWidget(new Steps(step, steps, header.root), 0, Qt::AlignVCenter);
        first->addStretch(1);
        lines->addLayout(first);
        header.title = add("qaflStepTitle", title, Type::title, false);
        lines->addWidget(header.title);
        header.sentence = add("qaflStepSubtitle", sentence, Type::body, true);
        header.sentence->setVisible(!sentence.isEmpty());
        lines->addWidget(header.sentence);
        return header;
    }

    Tile::Tile(Shape shape, QWidget* parent)
        : QAbstractButton(parent)
        , m_shape(shape)
    {
        setCheckable(true);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
        setAttribute(Qt::WA_Hover, true);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setFixedHeight(tileHeight());
    }

    int Tile::tileHeight() const
    {
        const int words = QFontMetrics(Type::bodyStrong()).height() + QFontMetrics(Type::caption()).height() + Metrics::s(2);
        return m_shape == Shape::Line ? qMax(Metrics::s(LineHeight), words + Metrics::s(20))
                                      : Metrics::s(TilePadding + GlyphSide + TileGap) + words + Metrics::s(12);
    }

    void Tile::setGlyph(const QString& icon)
    {
        m_glyph = icon;
        update();
    }

    void Tile::setPicture(const std::function<QPixmap(int, qreal)>& picture)
    {
        m_picture = picture;
        update();
    }

    void Tile::setWords(const QString& title, const QString& detail)
    {
        m_title = title;
        m_detail = detail;
        setText(title);
        setAccessibleName(title);
        setAccessibleDescription(detail);
        update();
    }

    QSize Tile::sizeHint() const
    {
        return {Metrics::s(m_shape == Shape::Line ? 260 : 160), tileHeight()};
    }

    void Tile::mouseDoubleClickEvent(QMouseEvent* event)
    {
        if (event->button() == Qt::LeftButton && taken) {
            click();
            taken();
            return;
        }
        QAbstractButton::mouseDoubleClickEvent(event);
    }

    void Tile::keyPressEvent(QKeyEvent* event)
    {
        const int key = event->key();
        if ((key == Qt::Key_Return || key == Qt::Key_Enter) && taken) {
            if (!event->isAutoRepeat()) {
                click();
                taken();
            }
            return;
        }
        if (arrow
            && (key == Qt::Key_Left || key == Qt::Key_Right || key == Qt::Key_Up || key == Qt::Key_Down || key == Qt::Key_Home
                || key == Qt::Key_End)) {
            arrow(key);
            return;
        }
        QAbstractButton::keyPressEvent(event);
    }

    void Tile::paintEvent(QPaintEvent*)
    {
        const auto colors = current();
        const bool chosen = isChecked();
        const bool pointedAt = !chosen && underMouse();
        QPainter painter(this);
        painter.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);

        const qreal line = hasFocus() ? focusRingWidth() : chosen ? 2.0 : 1.0;
        const qreal radius = Metrics::sf(Metrics::RadiusJoinedRow) - line / 2;
        painter.setBrush(QColor(chosen ? colors.accentSubtle : pointedAt ? colors.bgControlHover : colors.bgSurface));
        painter.setPen(QPen(QColor(chosen || hasFocus() ? colors.accent : pointedAt ? colors.borderStrong : colors.borderSubtle), line));
        painter.drawRoundedRect(QRectF(rect()).adjusted(line / 2, line / 2, -line / 2, -line / 2), radius, radius);

        const auto visual = [this](const QRect& logical) { return QStyle::visualRect(layoutDirection(), rect(), logical); };
        const int padding = Metrics::s(TilePadding);
        const int picture = Metrics::s(PictureSide);
        const int glyph = Metrics::s(GlyphSide);
        const QColor ink(chosen ? colors.accentSubtleText : colors.textPrimary);
        QRect words;
        if (m_shape == Shape::Line) {
            const QRect place = visual({padding, (height() - picture) / 2, picture, picture});
            if (m_picture) {
                painter.drawPixmap(place, m_picture(picture, devicePixelRatioF()));
            } else {
                painter.setPen(Qt::NoPen);
                painter.setBrush(QColor(chosen ? colors.accentSelected : colors.bgControl));
                painter.drawRoundedRect(QRectF(place), Metrics::sf(9.0), Metrics::sf(9.0));
                QRect inside(0, 0, glyph, glyph);
                inside.moveCenter(place.center());
                icons()->icon(m_glyph, true, ink).paint(&painter, inside);
            }
            const int start = padding + picture + Metrics::s(12);
            words = {start, 0, width() - start - padding, height()};
        } else {
            icons()
                ->icon(m_glyph, true, chosen ? ink : QColor(colors.accent))
                .paint(&painter, visual({padding, padding, glyph, glyph}));
            const int top = padding + glyph;
            words = {padding, top, width() - 2 * padding, height() - top};
        }

        const QFont titleFont = Type::bodyStrong();
        const QFont detailFont = Type::caption();
        const int titleHeight = QFontMetrics(titleFont).height();
        const int detailHeight = QFontMetrics(detailFont).height();
        const int between = Metrics::s(2);
        const int top = words.top() + (words.height() - titleHeight - detailHeight - between) / 2;
        const auto align = QStyle::visualAlignment(layoutDirection(), Qt::AlignLeading | Qt::AlignVCenter) | Qt::TextSingleLine;
        const auto say = [&](const QFont& font, const QColor& color, const QString& text, int y, int tall) {
            painter.setFont(font);
            painter.setPen(color);
            painter.drawText(visual({words.left(), y, words.width(), tall}),
                             align,
                             painter.fontMetrics().elidedText(text, Qt::ElideRight, words.width()));
        };
        say(titleFont, ink, m_title, top, titleHeight);
        say(detailFont,
            QColor(chosen ? colors.textSelectedSecondary : colors.textSecondary),
            m_detail,
            top + titleHeight + between,
            detailHeight);
    }

    TileGrid::TileGrid(int leastWidth, QWidget* parent)
        : QWidget(parent)
        , m_leastWidth(leastWidth)
    {
        QSizePolicy policy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        policy.setHeightForWidth(true);
        setSizePolicy(policy);
    }

    void TileGrid::addTile(Tile* tile)
    {
        tile->setParent(this);
        tile->show();
        m_tiles.append(tile);
        updateGeometry();
        place();
    }

    int TileGrid::columns(int width) const
    {
        const int gap = Metrics::s(TileGap);
        const int fit = qMax(1, (width + gap) / (Metrics::s(m_leastWidth) + gap));
        const int all = static_cast<int>(m_tiles.size());
        // Four are two and two, not three and one.
        return all <= fit ? qMax(1, all) : all == fit + 1 && fit > 2 ? (all + 1) / 2 : fit;
    }

    bool TileGrid::hasHeightForWidth() const
    {
        return true;
    }

    int TileGrid::heightForWidth(int width) const
    {
        if (m_tiles.isEmpty()) {
            return 0;
        }
        const int across = columns(width);
        const int rows = (static_cast<int>(m_tiles.size()) + across - 1) / across;
        return rows * m_tiles.first()->height() + (rows - 1) * Metrics::s(TileGap);
    }

    QSize TileGrid::sizeHint() const
    {
        const int width = 3 * Metrics::s(m_leastWidth) + 2 * Metrics::s(TileGap);
        return {width, heightForWidth(qMax(width, this->width()))};
    }

    QSize TileGrid::minimumSizeHint() const
    {
        return {Metrics::s(m_leastWidth), m_tiles.isEmpty() ? 0 : m_tiles.first()->height()};
    }

    void TileGrid::resizeEvent(QResizeEvent* event)
    {
        QWidget::resizeEvent(event);
        place();
    }

    void TileGrid::changeEvent(QEvent* event)
    {
        QWidget::changeEvent(event);
        if (event->type() == QEvent::LayoutDirectionChange) {
            place();
        }
    }

    void TileGrid::place()
    {
        const int across = columns(width());
        const int gap = Metrics::s(TileGap);
        const int wide = (width() - (across - 1) * gap) / across;
        for (int i = 0; i < m_tiles.size(); ++i) {
            auto* tile = m_tiles[i];
            const QRect logical((i % across) * (wide + gap), (i / across) * (tile->height() + gap), wide, tile->height());
            tile->setGeometry(QStyle::visualRect(layoutDirection(), rect(), logical));
        }
    }

    void dress(QWizard* wizard, Door::Side* door, int pageWidth)
    {
        wizard->setPixmap(QWizard::BackgroundPixmap, QPixmap());
        // The sidebar-and-frame layout of the Mac style wastes a third of the width.
        wizard->setWizardStyle(QWizard::ClassicStyle);
        wizard->setOption(QWizard::NoBackButtonOnStartPage, true);
        wizard->setButtonLayout(
            {QWizard::NextButton, QWizard::FinishButton, QWizard::BackButton, QWizard::Stretch, QWizard::CancelButton});
        wizard->setButtonText(QWizard::NextButton, Text::tr("Next"));
        wizard->setButtonText(QWizard::BackButton, Text::tr("Back"));
        wizard->setButtonText(QWizard::CancelButton, Text::tr("Cancel"));
        const auto look = [wizard](QWizard::WizardButton which, Windows::Look look) {
            if (auto* button = qobject_cast<QPushButton*>(wizard->button(which))) {
                Windows::setLook(button, look);
            }
        };
        look(QWizard::NextButton, Windows::Look::Main);
        look(QWizard::FinishButton, Windows::Look::Main);
        look(QWizard::BackButton, Windows::Look::Other);
        look(QWizard::CancelButton, Windows::Look::Words);
        new Room(wizard, door, pageWidth);
    }
} // namespace Qafl::Wizards
