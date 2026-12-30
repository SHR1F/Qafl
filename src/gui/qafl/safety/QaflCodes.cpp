/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gui/qafl/safety/QaflCodes.h"

#include "core/Clock.h"
#include "core/Config.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "core/Totp.h"
#include "gui/DatabaseWidget.h"
#include "gui/Icons.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/styles/qafl/QaflCode.h"
#include "gui/styles/qafl/QaflEmptyPlace.h"
#include "gui/styles/qafl/QaflIcons.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflMotion.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflType.h"

#include <QAbstractListModel>
#include <QBoxLayout>
#include <QCollator>
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QKeyEvent>
#include <QLabel>
#include <QListView>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScrollBar>
#include <QStyledItemDelegate>

#include <algorithm>
#include <cmath>

namespace Qafl::Codes
{
    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::Codes)
        };

        constexpr int CardHeight = 72;
        constexpr int CardGap = 8;
        constexpr int CardPad = 16;
        constexpr int TileSide = 40;
        constexpr int LeastCardWidth = 330;
        constexpr int CopiedFor = 1600;

        bool hidesCodes()
        {
            return config()->get(Config::Security_HideTotpPreviewPanel).toBool();
        }

        int periodOf(const Entry* entry)
        {
            const auto settings = entry ? entry->totpSettings() : QSharedPointer<Totp::Settings>();
            return settings ? int(settings->step) : 0;
        }

        // "123 456": two halves are easier to carry to another screen than six digits in a row.
        QString spaced(QString code)
        {
            if (code.size() >= 6) {
                code.insert(code.size() / 2, QLatin1Char(' '));
            }
            return code;
        }

        int scrollBarWidth(const QListView* list)
        {
            return list->style()->pixelMetric(QStyle::PM_ScrollBarExtent, nullptr, list->verticalScrollBar());
        }

        QString codeOf(const Entry* entry)
        {
            bool valid = false;
            const auto code = entry ? entry->totp(&valid) : QString();
            return valid ? spaced(code) : QString();
        }
    } // namespace

    class Model final : public QAbstractListModel
    {
    public:
        enum Role
        {
            UsernameRole = Qt::UserRole + 1,
            CopiedRole,
        };

        using QAbstractListModel::QAbstractListModel;

        void setEntries(const QList<QPointer<Entry>>& entries)
        {
            beginResetModel();
            m_entries = entries;
            endResetModel();
        }

        Entry* entryAt(const QModelIndex& index) const
        {
            return index.isValid() && index.row() < m_entries.size() ? m_entries.at(index.row()).data() : nullptr;
        }

        QModelIndex indexOf(const Entry* entry) const
        {
            for (qsizetype i = 0; entry && i < m_entries.size(); ++i) {
                if (m_entries.at(i) == entry) {
                    return index(int(i));
                }
            }
            return {};
        }

        // The period most of the codes share: the one that the bar above them tells.
        int sharedPeriod() const
        {
            QHash<int, int> votes;
            for (const auto& entry : m_entries) {
                ++votes[periodOf(entry)];
            }
            int best = 0;
            for (auto it = votes.cbegin(); it != votes.cend(); ++it) {
                if (it.key() > 0 && (it.value() > votes.value(best) || (it.value() == votes.value(best) && it.key() < best))) {
                    best = it.key();
                }
            }
            return best;
        }

        void setCopied(const Entry* entry)
        {
            const auto before = indexOf(m_copied);
            m_copied = entry;
            for (const auto& changed : {before, indexOf(m_copied)}) {
                if (changed.isValid()) {
                    emit dataChanged(changed, changed);
                }
            }
        }

        const Entry* copied() const
        {
            return m_copied;
        }

        int rowCount(const QModelIndex& parent = {}) const override
        {
            return parent.isValid() ? 0 : int(m_entries.size());
        }

        QVariant data(const QModelIndex& index, int role) const override
        {
            const auto* entry = entryAt(index);
            if (!entry) {
                return {};
            }
            const auto username = [entry] { return entry->resolveMultiplePlaceholders(entry->username()); };
            switch (role) {
            case Qt::DisplayRole:
            case Qt::AccessibleTextRole: {
                const auto title = entry->resolveMultiplePlaceholders(entry->title()).simplified();
                return title.isEmpty() ? Text::tr("Unnamed item") : title;
            }
            case UsernameRole: return username().simplified();
            case CopiedRole: return m_copied == entry;
            case Qt::AccessibleDescriptionRole: {
                QStringList parts{username().simplified()};
                if (!hidesCodes()) {
                    parts.append(codeOf(entry));
                }
                parts.append(m_copied == entry ? Text::tr("Copied") : Text::tr("Press Enter to copy the code"));
                parts.removeAll(QString());
                return parts.join(QStringLiteral(". "));
            }
            default: return {};
            }
        }

    private:
        QList<QPointer<Entry>> m_entries;
        QPointer<const Entry> m_copied;
    };

    namespace
    {
        class CardDelegate final : public QStyledItemDelegate
        {
        public:
            using QStyledItemDelegate::QStyledItemDelegate;

            void setSharedPeriod(int seconds)
            {
                m_sharedPeriod = seconds;
            }

            void setCell(const QSize& cell)
            {
                m_cell = cell;
            }

            QSize cell() const
            {
                return m_cell;
            }

            QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override
            {
                return m_cell;
            }

            void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
            {
                const auto* model = static_cast<const Model*>(index.model());
                const auto* entry = model->entryAt(index);
                if (!entry) {
                    return;
                }
                const auto colors = current();
                const bool copied = index.data(Model::CopiedRole).toBool();
                const bool hovered = option.state.testFlag(QStyle::State_MouseOver);
                const bool focused = option.state.testFlag(QStyle::State_HasFocus);
                const bool rtl = option.direction == Qt::RightToLeft;
                const qreal half = Metrics::sf(CardGap / 2.0);
                const QRectF card = QRectF(option.rect).adjusted(half, half, -half, -half);
                const qreal radius = Metrics::sf(16);

                painter->save();
                painter->setRenderHint(QPainter::Antialiasing);
                painter->setPen(isHighContrast() ? QPen(QColor(colors.borderStrong), 1.0) : QPen(Qt::NoPen));
                painter->setBrush(QColor(copied ? colors.accentSubtle : hovered ? colors.bgControl : colors.bgSurfaceAlt));
                painter->drawRoundedRect(card, radius, radius);

                const auto place = [&](const QRectF& logical) {
                    return rtl ? QRectF(card.left() + card.right() - logical.right(), logical.top(), logical.width(), logical.height())
                               : logical;
                };
                const qreal pad = Metrics::sf(CardPad);
                const qreal side = Metrics::sf(TileSide);
                const QRectF tile = place({card.left() + pad, card.center().y() - side / 2.0, side, side});
                const auto picture = IconTheme::entryIconPixmap(entry, IconSize::Default, option.widget, qRound(side));
                if (!picture.isNull()) {
                    painter->drawPixmap(tile.topLeft().toPoint(), picture);
                }

                const bool shown = !hidesCodes() || hovered || focused || copied;
                const auto code = codeOf(entry);
                const auto digits = code.isEmpty() ? Text::tr("Not valid")
                                    : shown        ? code
                                                   : QStringLiteral("••• •••");
                const auto codeFont = code.isEmpty() ? Type::body() : Type::verificationCode();
                const qreal codeWidth = std::ceil(QFontMetricsF(codeFont).horizontalAdvance(digits));
                const QRectF codeRect = place({card.right() - pad - codeWidth, card.top(), codeWidth, card.height()});
                painter->setFont(codeFont);
                painter->setPen(QColor(copied              ? colors.accentSubtleText
                                       : code.isEmpty() ? colors.textSecondary
                                                        : colors.textPrimary));
                painter->drawText(codeRect, Qt::AlignCenter | Qt::TextSingleLine | Qt::TextForceLeftToRight, digits);

                const qreal gap = Metrics::sf(14);
                const qreal wordsLeft = card.left() + pad + side + gap;
                const QRectF words = place(
                    {wordsLeft, card.top(), qMax(0.0, card.right() - pad - codeWidth - gap - wordsLeft), card.height()});
                const auto detail = copied ? Text::tr("Copied") : index.data(Model::UsernameRole).toString();
                const auto titleFont = Type::bodyStrong();
                const auto detailFont = Type::caption();
                const qreal titleHeight = QFontMetricsF(titleFont).height();
                const qreal detailHeight = detail.isEmpty() ? 0.0 : QFontMetricsF(detailFont).height();
                const qreal top = card.center().y() - (titleHeight + detailHeight) / 2.0;
                Painter::drawItemText(*painter,
                                      {words.left(), top, words.width(), titleHeight},
                                      index.data().toString(),
                                      titleFont,
                                      QColor(copied ? colors.accentSubtleText : colors.textPrimary),
                                      rtl);
                Painter::drawItemText(*painter,
                                      {words.left(), top + titleHeight, words.width(), detailHeight},
                                      detail,
                                      detailFont,
                                      QColor(copied ? colors.accentSubtleText : colors.textSecondary),
                                      rtl);

                if (const int period = periodOf(entry); period > 0 && period != m_sharedPeriod) {
                    // A code on a clock of its own tells its own time.
                    const qint64 whole = qint64(period) * 1000;
                    const qint64 left = whole - Clock::currentMilliSecondsSinceEpoch() % whole;
                    const qreal height = Metrics::sf(3);
                    TimeBar::paint(*painter,
                                   {codeRect.left(), card.bottom() - Metrics::sf(12), codeRect.width(), height},
                                   std::ceil(left / 1000.0) / period,
                                   left <= TimeBar::UrgentSeconds * 1000,
                                   rtl);
                }
                if (focused && Painter::shouldDrawRowRing(option)) {
                    Painter::drawFocusRing(*painter, card, radius);
                }
                painter->restore();
            }

        private:
            int m_sharedPeriod = 0;
            QSize m_cell = Metrics::size(LeastCardWidth, CardHeight + CardGap);
        };
    } // namespace

    Page::Page(DatabaseWidget* database, QWidget* parent)
        : QWidget(parent)
        , m_database(database)
        , m_model(new Model(this))
        , m_list(new QListView(this))
        , m_time(new QLabel(this))
        , m_bar(new TimeBar(this))
        , m_scan(new QPushButton(Text::tr("Add from the screen"), this))
        , m_empty(new EmptyPlace(this))
    {
        setObjectName(QStringLiteral("qaflCodesPage"));
        setAccessibleName(Text::tr("Codes"));

        auto* title = new QLabel(Text::tr("Codes"), this);
        title->setObjectName(QStringLiteral("qaflCodesTitle"));
        title->setTextFormat(Qt::PlainText);
        Type::apply(title, Type::detailTitle);
        m_time->setObjectName(QStringLiteral("qaflCodesTime"));
        m_time->setTextFormat(Qt::PlainText);
        m_time->setProperty("qaflSecondary", true);
        Type::apply(m_time, Type::body);
        m_scan->setObjectName(QStringLiteral("qaflCodesScan"));
        m_scan->setProperty("qaflSecondaryButton", true);
        m_scan->setAutoDefault(false);
        m_scan->setMinimumHeight(Metrics::s(36));
        m_scan->setIconSize(Metrics::size(16, 16));
        Type::apply(m_scan, Type::controlLabel);
        connect(m_scan, &QPushButton::clicked, this, &Page::scanRequested);
        m_bar->setObjectName(QStringLiteral("qaflCodesBar"));
        m_bar->setFixedHeight(Metrics::s(5));

        m_list->setObjectName(QStringLiteral("qaflCodesList"));
        m_list->setAccessibleName(Text::tr("Codes"));
        m_list->setFrameShape(QFrame::NoFrame);
        m_list->setModel(m_model);
        m_list->setItemDelegate(new CardDelegate(m_list));
        m_list->setFlow(QListView::LeftToRight);
        m_list->setWrapping(true);
        m_list->setResizeMode(QListView::Adjust);
        m_list->setMovement(QListView::Static);
        m_list->setUniformItemSizes(true);
        m_list->setSelectionMode(QAbstractItemView::SingleSelection);
        m_list->setEditTriggers(QAbstractItemView::NoEditTriggers);
        m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_list->setMouseTracking(true);
        m_list->viewport()->setCursor(Qt::PointingHandCursor);
        m_list->viewport()->setAutoFillBackground(false);
        Painter::followKeys(m_list);
        m_list->installEventFilter(this);
        m_list->viewport()->installEventFilter(this);
        connect(m_list, &QListView::clicked, this, [this](const QModelIndex& index) { copy(m_model->entryAt(index)); });

        m_empty->setObjectName(QStringLiteral("qaflCodesEmpty"));
        m_empty->set(Text::tr("No codes yet"),
                     Text::tr("Add the code a site offers, and Qafl takes the place of your authenticator app."));
        auto* first = m_empty->addMainButton(Text::tr("Scan a QR code on the screen"));
        first->setObjectName(QStringLiteral("qaflCodesFirst"));
        connect(first, &QPushButton::clicked, this, &Page::scanRequested);

        auto* head = new QHBoxLayout;
        head->setContentsMargins(0, 0, 0, 0);
        head->setSpacing(Metrics::s(14));
        head->addWidget(title);
        head->addWidget(m_time);
        head->addStretch(1);
        head->addWidget(m_scan);
        auto* above = new QVBoxLayout;
        above->setContentsMargins(Metrics::s(30), Metrics::s(24), Metrics::s(30), 0);
        above->setSpacing(Metrics::s(14));
        above->addLayout(head);
        above->addWidget(m_bar);
        auto* below = new QVBoxLayout;
        below->addWidget(m_list);
        m_below = below;
        placeMargins();
        auto* column = new QVBoxLayout(this);
        column->setContentsMargins(0, 0, 0, 0);
        column->setSpacing(0);
        column->addLayout(above);
        column->addLayout(below, 1);
        column->addWidget(m_empty, 1);

        m_tick.setTimerType(Qt::PreciseTimer);
        m_tick.setSingleShot(true);
        connect(&m_tick, &QTimer::timeout, this, &Page::tick);
        m_reload.setSingleShot(true);
        connect(&m_reload, &QTimer::timeout, this, &Page::load);
        connect(config(), &Config::changed, this, [this](Config::ConfigKey key) {
            if (key == Config::Security_HideTotpPreviewPanel) {
                m_list->viewport()->update();
            }
        });
        const auto refresh = [this] {
            auto colors = m_list->palette();
            colors.setColor(QPalette::Base, Qt::transparent);
            m_list->setPalette(colors);
            m_scan->setIcon(icons()->icon(QStringLiteral("qrcode")));
            update();
        };
        refresh();
        installThemeRefresh(this, refresh);
        load();
    }

    Page::~Page() = default;

    void Page::follow()
    {
        auto* now = m_database && !m_database->isLocked() ? m_database->database().data() : nullptr;
        if (now == m_followed) {
            return;
        }
        if (m_followed) {
            disconnect(m_followed, nullptr, this, nullptr);
        }
        m_followed = now;
        if (now) {
            connect(now, &Database::modified, this, [this] {
                if (isVisible()) {
                    m_reload.start(120);
                }
            });
        }
    }

    void Page::load()
    {
        follow();
        QList<QPointer<Entry>> entries;
        if (m_followed && m_followed->rootGroup()) {
            const auto* bin = m_followed->metadata()->recycleBinEnabled() ? m_followed->metadata()->recycleBin() : nullptr;
            const auto collect = [&](auto&& self, const Group* group) -> void {
                if (group == bin) {
                    return;
                }
                for (auto* entry : group->entries()) {
                    if (entry->hasTotp()) {
                        entries.append(entry);
                    }
                }
                for (const auto* child : group->children()) {
                    self(self, child);
                }
            };
            collect(collect, m_followed->rootGroup());
        }
        QCollator collator;
        collator.setCaseSensitivity(Qt::CaseInsensitive);
        collator.setNumericMode(true);
        std::stable_sort(entries.begin(), entries.end(), [&](const auto& a, const auto& b) {
            return collator.compare(a->resolveMultiplePlaceholders(a->title()), b->resolveMultiplePlaceholders(b->title())) < 0;
        });

        const QPointer<Entry> chosen = m_model->entryAt(m_list->currentIndex());
        const int scrolled = m_list->verticalScrollBar()->value();
        m_model->setEntries(entries);
        const int period = m_model->sharedPeriod();
        m_bar->setPeriod(period);
        static_cast<CardDelegate*>(m_list->itemDelegate())->setSharedPeriod(period);
        const bool any = !entries.isEmpty();
        m_list->setVisible(any);
        m_bar->setVisible(any);
        m_time->setText({});
        m_scan->setVisible(any);
        m_empty->setVisible(!any);
        arrange();
        if (const auto index = m_model->indexOf(chosen); index.isValid()) {
            m_list->setCurrentIndex(index);
        }
        m_list->verticalScrollBar()->setValue(scrolled);
        m_second = -1;
        tick();
    }

    void Page::clear()
    {
        m_reload.stop();
        m_tick.stop();
        if (m_followed) {
            disconnect(m_followed, nullptr, this, nullptr);
            m_followed.clear();
        }
        m_model->setCopied(nullptr);
        m_model->setEntries({});
    }

    int Page::count() const
    {
        return m_model->rowCount();
    }

    void Page::focusCodes()
    {
        if (m_list->isHidden()) {
            m_empty->findChild<QPushButton*>(QStringLiteral("qaflCodesFirst"))->setFocus();
            return;
        }
        if (!m_list->currentIndex().isValid()) {
            m_list->setCurrentIndex(m_model->index(0));
        }
        m_list->setFocus();
    }

    void Page::copy(Entry* entry)
    {
        bool valid = false;
        const auto code = entry ? entry->totp(&valid) : QString();
        if (!valid || code.isEmpty() || !m_database || m_database->isLocked()) {
            return;
        }
        m_database->setClipboardTextAndMinimize(code);
        Motion::showCopiedToast(window(), Motion::CopiedField::OneTimeCode);
        m_model->setCopied(entry);
        QTimer::singleShot(CopiedFor, this, [this, entry = QPointer<Entry>(entry)] {
            if (m_model->copied() == entry) {
                m_model->setCopied(nullptr);
            }
        });
    }

    // Once a second, right after the second changes: the words above the cards, and the cards when their codes do.
    void Page::tick()
    {
        if (!isVisible() || m_model->rowCount() == 0) {
            m_tick.stop();
            return;
        }
        const qint64 now = Clock::currentMilliSecondsSinceEpoch();
        if (const qint64 second = now / 1000; second != m_second) {
            m_second = second;
            m_time->setText(Text::tr("New codes in %1 s").arg(formatNumber(m_bar->secondsLeft())));
            m_list->viewport()->update();
        }
        m_tick.start(int(1000 - now % 1000) + 4);
    }

    // The cards keep half of the gap between them inside their own place, and the scroll bar stands in the margin.
    void Page::placeMargins()
    {
        const int side = Metrics::s(30 - CardGap / 2);
        const int end = qMax(0, side - scrollBarWidth(m_list));
        m_below->setContentsMargins(isRightToLeft() ? end : side, Metrics::s(10), isRightToLeft() ? side : end, Metrics::s(12));
    }

    void Page::changeEvent(QEvent* event)
    {
        QWidget::changeEvent(event);
        if (event->type() == QEvent::LayoutDirectionChange) {
            placeMargins();
        }
    }

    void Page::arrange()
    {
        // The view keeps the scroll bar's place free whether it shows or not, so the cards never jump.
        const int room = m_list->width() - scrollBarWidth(m_list);
        if (room <= 0) {
            return;
        }
        const int columns = qBound(1, room / Metrics::s(LeastCardWidth), qMax(1, m_model->rowCount()));
        const QSize cell(room / columns, Metrics::s(CardHeight + CardGap));
        if (auto* cards = static_cast<CardDelegate*>(m_list->itemDelegate()); cards->cell() != cell) {
            cards->setCell(cell);
            m_list->setGridSize(cell);
        }
    }

    void Page::showEvent(QShowEvent* event)
    {
        QWidget::showEvent(event);
        load();
    }

    void Page::hideEvent(QHideEvent* event)
    {
        m_tick.stop();
        m_model->setCopied(nullptr);
        QWidget::hideEvent(event);
    }

    void Page::resizeEvent(QResizeEvent* event)
    {
        QWidget::resizeEvent(event);
        const bool narrow = width() < Metrics::s(520);
        m_time->setVisible(!narrow);
    }

    void Page::showMenu(const QPoint& position, const QModelIndex& index)
    {
        const QPointer<Entry> entry = m_model->entryAt(index);
        if (!entry) {
            return;
        }
        auto* menu = new QMenu(m_list);
        menu->setObjectName(QStringLiteral("qaflCodesMenu"));
        menu->setAttribute(Qt::WA_DeleteOnClose);
        menu->addAction(icons()->icon(QStringLiteral("edit-copy")), Text::tr("Copy the code"), this, [this, entry] {
            copy(entry);
        });
        menu->addAction(icons()->icon(QStringLiteral("system-search")), Text::tr("Open the item"), this, [this, entry] {
            if (entry) {
                emit entryOpenRequested(entry);
            }
        });
        menu->popup(position);
    }

    bool Page::eventFilter(QObject* watched, QEvent* event)
    {
        if (watched == m_list && event->type() == QEvent::Resize) {
            arrange();
        } else if (watched == m_list->viewport() && event->type() == QEvent::ContextMenu) {
            auto* context = static_cast<QContextMenuEvent*>(event);
            const bool keyboard = context->reason() == QContextMenuEvent::Keyboard;
            const auto index = keyboard ? m_list->currentIndex() : m_list->indexAt(context->pos());
            showMenu(keyboard ? m_list->viewport()->mapToGlobal(m_list->visualRect(index).center()) : context->globalPos(),
                     index);
            return true;
        } else if (watched == m_list && event->type() == QEvent::KeyPress) {
            const auto* key = static_cast<QKeyEvent*>(event);
            if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter || key->key() == Qt::Key_Space
                || key->matches(QKeySequence::Copy)) {
                if (!key->isAutoRepeat()) {
                    copy(m_model->entryAt(m_list->currentIndex()));
                }
                return true;
            }
        }
        return QWidget::eventFilter(watched, event);
    }
} // namespace Qafl::Codes
