/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "QaflWindowForm.h"

#include "gui/Icons.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflMotion.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflRows.h"
#include "gui/styles/qafl/QaflSheet.h"
#include "gui/styles/qafl/QaflType.h"

#include <QAbstractItemView>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QListView>
#include <QPainter>
#include <QProgressBar>
#include <QPushButton>
#include <QTableView>
#include <QTextLayout>
#include <QTreeView>
#include <QVariantAnimation>

#include <utility>

namespace Qafl::Windows
{
    using namespace SettingsPages;

    namespace
    {
        constexpr int RowPadding = 14;
        constexpr int RowHeight = 44;
        constexpr int TallRowHeight = 54;
        constexpr int RowGap = 2;
        constexpr int MostRows = 5;

        // The old order of a window, kept out of sight. Its controls go on working for the window.
        QWidget* putAside(QWidget* window)
        {
            auto* aside = new QWidget(window);
            aside->setObjectName(QStringLiteral("qaflOldOrder"));
            aside->hide();
            if (auto* old = window->layout()) {
                aside->setLayout(old);
            }
            return aside;
        }

        class ThinBar final : public QObject
        {
        public:
            explicit ThinBar(QProgressBar* bar)
                : QObject(bar)
                , m_bar(bar)
            {
                bar->setTextVisible(false);
                bar->setFixedHeight(Metrics::s(4));
                bar->installEventFilter(this);
                m_round.setStartValue(0.0);
                m_round.setEndValue(1.0);
                m_round.setDuration(Motion::Lock::Waiting);
                m_round.setLoopCount(-1);
                connect(&m_round, &QVariantAnimation::valueChanged, bar, qOverload<>(&QWidget::update));
            }

        protected:
            bool eventFilter(QObject*, QEvent* event) override
            {
                if (event->type() == QEvent::Hide) {
                    m_round.stop();
                }
                if (event->type() != QEvent::Paint) {
                    return false;
                }
                const auto colors = current();
                const QRectF track(m_bar->rect());
                const qreal range = m_bar->maximum() - m_bar->minimum();
                const bool endless = range <= 0; // nobody knows yet how much there is
                if (endless && Motion::enabled() && m_round.state() != QAbstractAnimation::Running) {
                    m_round.start();
                } else if (!endless || !Motion::enabled()) {
                    m_round.stop();
                }
                auto filled = track;
                if (endless) {
                    // A bolt that slides from one side to the other and back.
                    const qreal at = m_round.state() == QAbstractAnimation::Running ? m_round.currentValue().toReal() : 0.25;
                    const qreal there = at < 0.5 ? at * 2 : 2 - at * 2;
                    filled.setWidth(track.width() * 0.3);
                    filled.moveLeft(track.left() + (track.width() - filled.width()) * QEasingCurve(QEasingCurve::InOutSine).valueForProgress(there));
                } else {
                    filled.setWidth(track.width() * qBound(0.0, (m_bar->value() - m_bar->minimum()) / range, 1.0));
                    if (m_bar->isRightToLeft() != m_bar->invertedAppearance()) {
                        filled.moveRight(track.right());
                    }
                }
                QPainter painter(m_bar);
                painter.setRenderHint(QPainter::Antialiasing);
                painter.setPen(Qt::NoPen);
                const qreal round = track.height() / 2;
                painter.setBrush(QColor(colors.bgControl));
                painter.drawRoundedRect(track, round, round);
                painter.setBrush(QColor(colors.accent));
                painter.drawRoundedRect(filled, round, round);
                return true;
            }

        private:
            QProgressBar* m_bar;
            QVariantAnimation m_round;
        };

        void paintWords(QPainter* painter, const QRectF& rect, const QString& text, const QFont& font, const QColor& color, bool rightToLeft)
        {
            const QFontMetricsF metrics(font);
            QTextOption option(Qt::AlignAbsolute | (rightToLeft ? Qt::AlignRight : Qt::AlignLeft));
            option.setWrapMode(QTextOption::NoWrap);
            option.setTextDirection(text.isRightToLeft() ? Qt::RightToLeft : Qt::LeftToRight);
            QTextLayout layout(metrics.elidedText(text, Qt::ElideRight, rect.width()), font);
            layout.setTextOption(option);
            layout.beginLayout();
            auto line = layout.createLine();
            line.setLineWidth(rect.width());
            layout.endLayout();
            painter->setPen(color);
            layout.draw(painter, QPointF(rect.left(), rect.center().y() - line.height() / 2));
        }
    } // namespace

    void setLook(QPushButton* button, Look look)
    {
        const char* name = look == Look::Main || look == Look::Danger ? "qaflPrimaryButton"
                           : look == Look::Other                      ? "qaflSecondaryButton"
                                                                      : "qaflLinkButton";
        for (const auto* other : {"qaflPrimaryButton", "qaflSecondaryButton", "qaflLinkButton"}) {
            button->setProperty(other, qstrcmp(other, name) == 0);
        }
        button->setProperty("qaflDanger", look == Look::Danger);
        if (look == Look::Words) {
            Painter::followKeys(button);
        }
        button->setIcon({});
        button->setMinimumHeight(Metrics::buttonHeight());
        button->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);
        Type::apply(button, Type::controlLabel);
        repolish(button);
    }

    void setQuiet(QLabel* label, bool quiet)
    {
        styleProperty(label, "qaflSecondary", false); // the color comes from here
        const auto ink = [label, quiet] {
            auto palette = label->palette();
            palette.setColor(QPalette::All, QPalette::WindowText, QColor(quiet ? current().textSecondary : current().textPrimary));
            label->setPalette(palette);
        };
        ink();
        installThemeRefresh(label, ink);
    }

    void makeThin(QProgressBar* bar)
    {
        if (bar) {
            new ThinBar(bar);
        }
    }

    Form::Form(QWidget* window, const QString& title)
        : m_window(window)
    {
        putAside(window);
        window->setProperty("qaflFits", true);
        auto* lines = new QVBoxLayout(window);
        lines->setContentsMargins(0, 0, 0, 0);
        lines->setSpacing(Metrics::s(Sheet::Gap));
        // Its own least height counts lines that would wrap in a narrower window. The sheet measures at its width.
        lines->setSizeConstraint(QLayout::SetNoConstraint);
        m_page.host = m_page.column = window;
        m_page.layout = lines;
        if (!title.isEmpty()) {
            window->setWindowTitle(title);
        }
    }

    QLabel* Form::say(const QString& text, bool quiet)
    {
        auto* label = new QLabel(text, m_window);
        label->setTextFormat(Qt::PlainText);
        label->setWordWrap(true);
        Type::startWithLanguage(label, Qt::AlignTop);
        Type::apply(label, Type::body);
        setQuiet(label, quiet);
        m_page.layout->addWidget(label);
        return label;
    }

    void Form::add(QWidget* widget)
    {
        m_page.layout->addWidget(widget);
        if (widget->focusPolicy() & Qt::TabFocus) {
            m_page.tabOrder.append(widget);
        }
    }

    void Form::addField(const QString& title, QWidget* control, const QString& help)
    {
        auto* block = new QVBoxLayout;
        block->setSpacing(Metrics::s(5));
        auto* name = new QLabel(title, m_window);
        name->setTextFormat(Qt::PlainText);
        name->setBuddy(control);
        Type::startWithLanguage(name);
        Type::apply(name, Type::fieldLabel);
        setQuiet(name, false);
        block->addWidget(name);
        block->addWidget(control);
        control->setAccessibleName(title);
        control->setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
        control->setSizePolicy(QSizePolicy::Expanding, control->sizePolicy().verticalPolicy());
        if (!help.isEmpty()) {
            block->addWidget(makeCaption(m_window, help));
            control->setAccessibleDescription(help);
        }
        m_page.layout->addLayout(block);
        m_page.tabOrder.append(control);
    }

    Section Form::rows(const QString& title)
    {
        return addSection(m_page, title);
    }

    CalmPage& Form::page()
    {
        return m_page;
    }

    void Form::endWith(QPushButton* main, const QList<QPushButton*>& others, QPushButton* leave)
    {
        m_end = new QHBoxLayout;
        m_end->setSpacing(Metrics::s(Metrics::Space2));
        m_end->setContentsMargins(0, Metrics::s(4), 0, 0);
        const auto put = [&](QPushButton* button, Look look) {
            if (button) {
                if (!button->property("qaflDanger").toBool()) {
                    setLook(button, look);
                }
                m_end->addWidget(button);
                m_page.tabOrder.append(button);
            }
        };
        put(main, Look::Main);
        for (auto* other : others) {
            put(other, Look::Other);
        }
        put(leave, Look::Words);
        m_end->addStretch(1);
        m_page.layout->addLayout(m_end);
        applyTabOrder(m_page.tabOrder);
    }

    void Form::endWith(QWidget* buttonBox)
    {
        m_end = new QHBoxLayout;
        m_end->setContentsMargins(0, Metrics::s(4), 0, 0);
        m_end->addWidget(buttonBox);
        m_end->addStretch(1);
        m_page.layout->addLayout(m_end);
        if (auto* box = qobject_cast<QDialogButtonBox*>(buttonBox)) {
            box->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
            for (auto* button : box->buttons()) {
                m_page.tabOrder.append(button);
            }
        }
        applyTabOrder(m_page.tabOrder);
    }

    QHBoxLayout* Form::lastLine() const
    {
        return m_end;
    }

    RowsDelegate::RowsDelegate(QAbstractItemView* view, Options options)
        : QStyledItemDelegate(view)
        , m_view(view)
        , m_options(std::move(options))
    {
    }

    void RowsDelegate::install(QAbstractItemView* view, const Options& options)
    {
        styleProperty(view, "qaflFieldFrame", false);
        view->setFrameShape(QFrame::NoFrame);
        view->setItemDelegate(new RowsDelegate(view, options));
        view->setMouseTracking(true);
        Painter::followKeys(view);
        view->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        view->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        view->setAlternatingRowColors(false);
        view->setTabKeyNavigation(false);
        const auto ground = [view] {
            auto palette = view->palette();
            palette.setColor(QPalette::All, QPalette::Base, QColor(current().bgSurface));
            palette.setColor(QPalette::All, QPalette::Highlight, Qt::transparent); // the row draws its own shape
            view->setPalette(palette);
            view->viewport()->setPalette(palette);
        };
        ground();
        installThemeRefresh(view, ground);
        const int row = Metrics::s((options.split ? TallRowHeight : RowHeight) + RowGap);
        if (auto* table = qobject_cast<QTableView*>(view)) {
            table->setShowGrid(false);
            table->horizontalHeader()->hide();
            table->verticalHeader()->hide();
            table->verticalHeader()->setMinimumSectionSize(0);
            table->verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
            table->verticalHeader()->setDefaultSectionSize(row);
        } else if (auto* tree = qobject_cast<QTreeView*>(view)) {
            tree->setRootIsDecorated(false);
            tree->setIndentation(0);
            tree->header()->hide();
        }
        const int rows = view->model() ? view->model()->rowCount(view->rootIndex()) : 0;
        view->setFixedHeight(row * (options.rows > 0 ? options.rows : qBound(1, rows, MostRows)));
    }

    void RowsDelegate::paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const
    {
        const auto colors = current();
        const bool chosen = option.state & QStyle::State_Selected;
        const bool enabled = index.flags() & Qt::ItemIsEnabled;
        const bool rightToLeft = option.direction == Qt::RightToLeft;
        const int rows = index.model()->rowCount(index.parent());
        // One shape for the whole row, and each cell shows its own part of it.
        const QRectF row(0, option.rect.top(), m_view->viewport()->width(), option.rect.height() - Metrics::s(RowGap));
        const auto under = m_view->viewport()->mapFromGlobal(QCursor::pos());
        const bool hovered = enabled && m_view->viewport()->underMouse() && row.contains(under);
        painter->save();
        painter->setClipRect(option.rect, Qt::IntersectClip);
        painter->setRenderHint(QPainter::Antialiasing);
        const auto shape = RowGroup::segment(row, index.row() == 0, index.row() == rows - 1);
        painter->fillPath(shape, QColor(chosen ? colors.accentSubtle : hovered ? colors.bgControl : colors.bgSurface2));
        if (chosen && isHighContrast()) {
            painter->strokePath(shape, QPen(QColor(colors.accent), 2));
        } else if (option.state & QStyle::State_HasFocus && m_view->hasFocus()
                   && m_view->property("qaflUsesKeys").toBool()) {
            painter->strokePath(shape, QPen(QColor(colors.accent), focusRingWidth()));
        }
        QRectF words = QRectF(option.rect).adjusted(Metrics::s(RowPadding), 0, -Metrics::s(RowPadding), -Metrics::s(RowGap));
        const bool name = index.column() == m_options.title;
        if (index.column() == m_options.ticks) {
            const int side = Metrics::s(16);
            if (chosen) {
                QRectF place(0, 0, side, side);
                place.moveCenter(QPointF(rightToLeft ? words.left() + side / 2.0 : words.right() - side / 2.0, words.center().y()));
                painter->drawPixmap(place.toRect(),
                                    icons()->icon(QStringLiteral("dialog-ok"), true, QColor(colors.accent)).pixmap(QSize(side, side)));
            }
            words.adjust(rightToLeft ? side + Metrics::s(8) : 0, 0, rightToLeft ? 0 : -(side + Metrics::s(8)), 0);
        }
        const auto say = [&](const QRectF& where, const QString& text, bool first) {
            auto font = first ? Type::listTitle() : Type::listSecondary();
            if (const auto own = index.data(Qt::FontRole); own.isValid()) {
                font.setStrikeOut(own.value<QFont>().strikeOut());
            }
            const auto ink = !enabled ? colors.textDisabled
                             : first  ? colors.textPrimary
                             : chosen ? colors.textSelectedSecondary
                                      : colors.textSecondary;
            paintWords(painter, where, text, font, QColor(ink), rightToLeft);
        };
        const auto text = index.data().toString();
        if (const auto parts = m_options.split ? m_options.split(text) : QStringList(); parts.size() > 1) {
            const qreal half = words.height() / 2;
            say(words.adjusted(0, Metrics::s(6), 0, -half), parts.first(), true);
            say(words.adjusted(0, half, 0, -Metrics::s(6)), parts.last(), false);
        } else {
            say(words, text, name);
        }
        painter->restore();
    }

    QSize RowsDelegate::sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const
    {
        return {QStyledItemDelegate::sizeHint(option, index).width() + Metrics::s(2 * RowPadding),
                Metrics::s((m_options.split ? TallRowHeight : RowHeight) + RowGap)};
    }
} // namespace Qafl::Windows
