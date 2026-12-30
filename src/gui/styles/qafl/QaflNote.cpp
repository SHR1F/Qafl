/*
 *  Copyright (C) 2026 Qafl contributors
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 2 or (at your option)
 *  version 3 of the License.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "gui/styles/qafl/QaflNote.h"

#include "gui/Icons.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflType.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QVBoxLayout>

namespace Qafl
{
    namespace
    {
        constexpr int IconSide = 20;
        // Narrower than this, the buttons stand under the words instead of beside them.
        constexpr int SideBySide = 440;
        constexpr int LeastWords = 250;

        void paint(QLabel* label, const QColor& color)
        {
            auto palette = label->palette();
            palette.setColor(QPalette::All, QPalette::WindowText, color);
            label->setPalette(palette);
        }

        class NoteButton final : public QPushButton
        {
        public:
            using QPushButton::QPushButton;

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
        };
    } // namespace

    Note::Note(QWidget* parent)
        : QFrame(parent)
        , m_line(new QBoxLayout(QBoxLayout::LeftToRight, this))
        , m_buttons(new QHBoxLayout)
        , m_icon(new QLabel(this))
        , m_title(new QLabel(this))
        , m_detail(new QLabel(this))
        , m_main(new NoteButton(this))
        , m_other(new NoteButton(this))
    {
        setFrameShape(QFrame::NoFrame);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        m_line->setContentsMargins(Metrics::margins(14, 12));
        m_line->setSpacing(Metrics::s(Metrics::Space3));

        auto* words = new QHBoxLayout;
        words->setSpacing(Metrics::s(Metrics::Space3));
        m_icon->setFixedSize(Metrics::size(IconSide, IconSide));
        words->addWidget(m_icon, 0, Qt::AlignTop);
        auto* text = new QVBoxLayout;
        text->setSpacing(Metrics::s(2));
        for (auto* label : {m_title, m_detail}) {
            label->setTextFormat(Qt::PlainText);
            label->setWordWrap(true);
            label->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
            label->setMinimumWidth(0);
            text->addWidget(label);
        }
        Type::apply(m_title, Type::controlLabel);
        Type::apply(m_detail, Type::listSecondary);
        m_title->setObjectName(QStringLiteral("qaflNoteTitle"));
        m_detail->setObjectName(QStringLiteral("qaflNoteDetail"));
        words->addLayout(text, 1);
        m_line->addLayout(words, 1);

        m_buttons->setSpacing(Metrics::s(Metrics::Space2));
        m_main->setObjectName(QStringLiteral("qaflNoteMain"));
        m_other->setObjectName(QStringLiteral("qaflNoteOther"));
        m_other->setProperty("qaflSecondaryButton", true);
        for (auto* button : {m_main, m_other}) {
            Type::apply(button, Type::controlLabel);
            button->setAutoDefault(false);
            button->setFocusPolicy(Qt::StrongFocus);
            button->setFixedHeight(Metrics::buttonHeight());
            button->hide();
            m_buttons->addWidget(button, 0, Qt::AlignVCenter);
        }
        m_line->addLayout(m_buttons);
        setMainButtonFilled(true);
        installThemeRefresh(this, [this] { refresh(); });
    }

    void Note::set(Kind kind, const QString& iconName, const QString& title, const QString& detail)
    {
        m_kind = kind;
        m_iconName = iconName;
        m_title->setText(title);
        m_detail->setText(detail);
        m_detail->setVisible(!detail.isEmpty());
        setAccessibleName(title);
        setAccessibleDescription(detail);
        refresh();
    }

    Note::Kind Note::kind() const
    {
        return m_kind;
    }

    QString Note::title() const
    {
        return m_title->text();
    }

    QString Note::detail() const
    {
        return m_detail->text();
    }

    QPushButton* Note::mainButton() const
    {
        return m_main;
    }

    QPushButton* Note::otherButton() const
    {
        return m_other;
    }

    void Note::setMainButton(const QString& text)
    {
        m_main->setText(text);
        m_main->setAccessibleName(text);
        m_main->setAccessibleDescription(m_title->text());
        m_main->setVisible(!text.isEmpty());
        arrange();
    }

    void Note::setOtherButton(const QString& text)
    {
        m_other->setText(text);
        m_other->setAccessibleName(text);
        m_other->setAccessibleDescription(m_title->text());
        m_other->setVisible(!text.isEmpty());
        arrange();
    }

    void Note::setMainButtonFilled(bool filled)
    {
        m_main->setProperty("qaflPrimaryButton", filled);
        m_main->setProperty("qaflSecondaryButton", !filled);
        repolish(m_main);
    }

    void Note::refresh()
    {
        const auto colors = current();
        QColor sign(colors.textSecondary);
        QColor title(colors.textPrimary);
        switch (m_kind) {
        case Kind::Quiet:
            break;
        case Kind::Good:
            sign = QColor(colors.accentSubtleText);
            break;
        case Kind::Info:
            sign = QColor(colors.info);
            break;
        case Kind::Warning:
            sign = title = QColor(colors.warning);
            break;
        case Kind::Danger:
            sign = title = QColor(colors.danger);
            break;
        }
        for (auto* button : {m_main, m_other}) {
            button->setProperty("qaflOnTint", m_kind != Kind::Quiet);
            button->update();
        }
        const int side = Metrics::s(IconSide);
        m_icon->setPixmap(icons()->icon(m_iconName, true, sign).pixmap(QSize(side, side), devicePixelRatioF()));
        paint(m_title, title);
        paint(m_detail,
              QColor(m_kind == Kind::Quiet || m_kind == Kind::Info ? colors.textSecondary : colors.textPrimary));
        update();
    }

    void Note::arrange()
    {
        const bool buttons = !m_main->isHidden() || !m_other->isHidden();
        // Two long buttons beside them would leave the words one narrow column.
        const int words = width() - m_buttons->sizeHint().width() - Metrics::s(IconSide + 4 * Metrics::Space4);
        const bool stacked = buttons && (width() < Metrics::s(SideBySide) || words < Metrics::s(LeastWords));
        const auto direction = stacked ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight;
        if (m_line->direction() != direction) {
            m_line->setDirection(direction);
            m_buttons->setAlignment(stacked ? Qt::AlignLeading : Qt::Alignment());
            // Under the words, not under the icon.
            m_buttons->setContentsMargins(stacked && !isRightToLeft() ? Metrics::s(IconSide + Metrics::Space3) : 0,
                                          0,
                                          stacked && isRightToLeft() ? Metrics::s(IconSide + Metrics::Space3) : 0,
                                          0);
        }
    }

    void Note::resizeEvent(QResizeEvent* event)
    {
        QFrame::resizeEvent(event);
        arrange();
    }

    void Note::paintEvent(QPaintEvent*)
    {
        if (!isActive()) {
            return;
        }
        const auto colors = current();
        QColor fill(colors.bgSurfaceAlt);
        switch (m_kind) {
        case Kind::Quiet:
            break;
        case Kind::Good:
            fill = QColor(colors.accentSubtle);
            break;
        case Kind::Info:
            fill = QColor(colors.bannerInfo);
            break;
        case Kind::Warning:
            fill = QColor(colors.bannerWarning);
            break;
        case Kind::Danger:
            fill = QColor(colors.bannerDanger);
            break;
        }
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(isHighContrast() ? QPen(QColor(colors.borderStrong), 1.0) : QPen(Qt::NoPen));
        painter.setBrush(fill);
        const qreal inset = isHighContrast() ? 0.5 : 0.0;
        painter.drawRoundedRect(QRectF(rect()).adjusted(inset, inset, -inset, -inset),
                                Metrics::sf(Metrics::RadiusContainer),
                                Metrics::sf(Metrics::RadiusContainer));
    }
} // namespace Qafl
