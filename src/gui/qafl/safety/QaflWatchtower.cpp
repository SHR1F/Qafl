/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gui/qafl/safety/QaflWatchtower.h"

#include "gui/qafl/safety/QaflChange.h"
#include "gui/qafl/safety/QaflSafetyLeaks.h"
#include "gui/qafl/safety/QaflSafetyList.h"
#include "gui/qafl/safety/QaflSafetyPins.h"
#include "gui/qafl/safety/QaflWatchtower_p.h"
#include "gui/qafl/settings/QaflSettingsPages.h"
#include "gui/qafl/shell/QaflUndo.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/qafl/shell/QaflShell.h"
#include "gui/styles/qafl/QaflEmptyPlace.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflMotion.h"
#include "gui/styles/qafl/QaflNote.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflRows.h"
#include "gui/styles/qafl/QaflSmallWindow.h"
#include "gui/styles/qafl/QaflTrace.h"
#include "gui/styles/qafl/QaflType.h"

#include "core/Database.h"
#include "core/Entry.h"
#include "gui/CategoryListWidget.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/Icons.h"
#include "gui/MainWindow.h"
#include "gui/reports/ReportsDialog.h"

#include <QAbstractButton>
#include <QAction>
#include <QBoxLayout>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScrollBar>

#include <algorithm>

namespace Qafl::Watchtower
{
    using detail::Issues;
    using detail::indexOf;

    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::Watchtower)
        };

        constexpr int Side = 30;
        constexpr int Widest = 828; // one column under the pins, in the middle of a wide window
        constexpr int CompactBelow = 600;
        constexpr int TightBelow = 480; // a small screen at 200%: the items matter more than the words about them

        struct Check
        {
            Category category;
            const char* key;
            const char* name;
            bool advice;
        };

        // In the order of the pins. Advice is worth a look but is not a place that stands open.
        constexpr std::array<Check, 6> Checks{{
            {Category::Breached, "Leaked", QT_TRANSLATE_NOOP("Qafl::Watchtower", "Leaked"), false},
            {Category::Reused, "Reused", QT_TRANSLATE_NOOP("Qafl::Watchtower", "Reused"), false},
            {Category::Weak, "Weak", QT_TRANSLATE_NOOP("Qafl::Watchtower", "Weak"), false},
            {Category::Expiring, "Ending", QT_TRANSLATE_NOOP("Qafl::Watchtower", "Ending"), false},
            {Category::Upgrades, "SignIn", QT_TRANSLATE_NOOP("Qafl::Watchtower", "Sign-in"), true},
            {Category::Old, "Old", QT_TRANSLATE_NOOP("Qafl::Watchtower", "Old"), true},
        }};

        QList<Check> checks()
        {
            QList<Check> all(Checks.begin(), Checks.end());
            if (!LeakCheck::isAvailable()) {
                all.removeFirst();
            }
            return all;
        }

        // Items that ended and items that end soon stand on one pin.
        QList<Category> categoriesOf(Category category)
        {
            return category == Category::Expiring || category == Category::Expired
                       ? QList<Category>{Category::Expired, Category::Expiring}
                       : QList<Category>{category};
        }

        int countOf(const Report& report, Category category)
        {
            int count = 0;
            for (const auto one : categoriesOf(category)) {
                count += report.count(one);
            }
            return count;
        }

        QLabel* label(QWidget* parent, const char* name, Type::Style style)
        {
            auto* result = new QLabel(parent);
            result->setObjectName(QLatin1String(name));
            result->setTextFormat(Qt::PlainText);
            result->setWordWrap(true);
            result->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            result->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
            Type::apply(result, style);
            return result;
        }

        void setTextColor(QLabel* label, const QColor& color)
        {
            auto palette = label->palette();
            palette.setColor(QPalette::All, QPalette::WindowText, color);
            label->setPalette(palette);
        }

        QPushButton* button(QWidget* parent, const char* name, const char* look)
        {
            auto* result = new QPushButton(parent);
            result->setObjectName(QLatin1String(name));
            result->setProperty(look, true);
            result->setAutoDefault(false);
            Type::apply(result, Type::controlLabel);
            return result;
        }
    } // namespace

    // The door at the top of the page, with the round corners of the sheet it stands on.
    class Widget::Head final : public QWidget
    {
    public:
        using QWidget::QWidget;

    protected:
        void paintEvent(QPaintEvent*) override
        {
            QPainter painter(this);
            painter.setRenderHint(QPainter::Antialiasing);
            const qreal round = Metrics::sf(Metrics::RadiusSheet) - 1.0;
            QPainterPath shape;
            shape.addRoundedRect(QRectF(rect()).adjusted(0, 0, 0, round * 2), round, round);
            const auto colors = current();
            painter.fillPath(shape, isHighContrast() ? QColor(colors.bgWindow) : QColor(brandTokens(isDark()).door));
            if (isHighContrast()) {
                painter.fillRect(QRectF(0, height() - 1.5, width(), 1.5), QColor(colors.borderStrong));
            }
        }
    };

    // Quiet rows where the items are going to be, while the first check runs.
    class Widget::Skeleton final : public QWidget
    {
    public:
        using QWidget::QWidget;

        QSize sizeHint() const override
        {
            return {Metrics::s(400), Metrics::s(3 * 62)};
        }

    protected:
        void paintEvent(QPaintEvent*) override
        {
            const auto colors = current();
            QPainter painter(this);
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setPen(Qt::NoPen);
            const auto place = [this](const QRectF& logical) {
                return isRightToLeft() ? QRectF(width() - logical.right(), logical.top(), logical.width(), logical.height())
                                       : logical;
            };
            for (int i = 0; i < 3; ++i) {
                const QRectF row(0, i * Metrics::sf(62), width(), Metrics::sf(60));
                painter.setBrush(QColor(colors.bgSurfaceAlt));
                painter.drawPath(RowGroup::segment(row, i == 0, i == 2));
                painter.setBrush(QColor(colors.bgControlHover));
                const qreal tile = Metrics::sf(36);
                painter.drawRoundedRect(place({Metrics::sf(14), row.center().y() - tile / 2, tile, tile}),
                                        Metrics::sf(Metrics::RadiusControl),
                                        Metrics::sf(Metrics::RadiusControl));
                const qreal line = Metrics::sf(10);
                painter.drawRoundedRect(
                    place({Metrics::sf(62), row.center().y() - line / 2, width() * (0.34 - i * 0.06), line}),
                    line / 2,
                    line / 2);
            }
        }
    };

    Widget::Widget(QWidget* parent)
        : QWidget(parent)
        , m_leakCheck(new LeakCheck(this))
        , m_head(new Head(this))
        , m_heading(label(m_head, "qaflSafetyHeading", Type::detailTitle))
        , m_sentence(label(m_head, "qaflSafetySentence", Type::body))
        , m_pins(new Pins(m_head))
    {
        const Qafl::Trace::Scope trace("cold-watchtower-widget");
        setObjectName(QStringLiteral("qaflWatchtower"));
        setAccessibleName(Text::tr("Safety"));

        auto* head = new QVBoxLayout(m_head);
        head->setContentsMargins(0, Metrics::s(22), 0, 0);
        head->setSpacing(0);
        m_headWords = new QVBoxLayout;
        m_headWords->setSpacing(Metrics::s(2));
        m_headWords->addWidget(m_heading);
        m_headWords->addWidget(m_sentence);
        head->addLayout(m_headWords);
        head->addWidget(m_pins);

        auto* column = new QVBoxLayout(this);
        column->setContentsMargins(0, 0, 0, 0);
        column->setSpacing(0);
        column->addWidget(m_head);
        column->addWidget(buildBody(), 1);
        column->addWidget(buildFooter());

        connect(m_pins, &Pins::picked, this, [this](int index) {
            const auto all = checks();
            if (index >= 0 && index < all.size()) {
                selectCategory(all.at(index).category);
            }
        });
        connect(m_pins, &Pins::downPressed, this, &Widget::restoreDetailFocus);
        connect(m_leakCheck, &LeakCheck::changed, this, [this] {
            if (isVisible()) {
                populate();
            }
        });
        connect(Change::notifier(), &Change::Notifier::changed, this, [this] {
            if (isVisible()) {
                populate();
            }
        });
        const auto refresh = [this] {
            const auto colors = current();
            const auto brand = brandTokens(isDark());
            setTextColor(m_heading, isHighContrast() ? QColor(colors.textPrimary) : QColor(Qt::white));
            setTextColor(m_sentence, isHighContrast() ? QColor(colors.textPrimary) : QColor(brand.doorText));
            m_more->setIcon(icons()->icon(QStringLiteral("ellipsis"), true, QColor(colors.textSecondary)));
            update();
        };
        refresh();
        installThemeRefresh(this, refresh);
        populate();
    }

    Widget::~Widget() = default;

    QWidget* Widget::buildBody()
    {
        auto* host = new QWidget(this);
        auto* line = new QHBoxLayout(host);
        line->setSpacing(0);
        m_bodyLine = line;
        auto* inner = new QWidget(host);
        line->addWidget(inner, 1);
        m_body = new QVBoxLayout(inner);
        m_body->setContentsMargins(0, 0, 0, 0);
        m_body->setSpacing(Metrics::s(Metrics::Space3));

        m_changing = new Note(inner);
        m_changing->setObjectName(QStringLiteral("qaflSafetyChanging"));
        connect(m_changing->mainButton(), &QPushButton::clicked, this, [this] { Change::confirm(m_changingEntry); });
        connect(m_changing->otherButton(), &QPushButton::clicked, this, [this] { Change::drop(m_changingEntry); });
        m_body->addWidget(m_changing);

        m_words = new QWidget(inner);
        auto* top = new QHBoxLayout(m_words);
        top->setContentsMargins(0, 0, 0, 0);
        top->setSpacing(Metrics::s(Metrics::Space3));
        auto* words = new QVBoxLayout;
        words->setSpacing(Metrics::s(2));
        m_title = label(m_words, "qaflSafetyTitle", Type::subtitle);
        m_explain = label(m_words, "qaflSafetyExplain", Type::body);
        m_explain->setProperty("qaflSecondary", true);
        words->addWidget(m_title);
        words->addWidget(m_explain);
        top->addLayout(words, 1);
        m_showItems = button(m_words, "qaflRadarShowItems", "qaflLinkButton");
        m_showItems->setText(Text::tr("Show in the list"));
        connect(m_showItems, &QPushButton::clicked, this, [this] {
            if (m_loaded && countOf(m_report, m_category) > 0) {
                emit showItemsRequested(m_category);
            }
        });
        top->addWidget(m_showItems, 0, Qt::AlignTop);
        m_body->addWidget(m_words);

        m_list = new IssueList(inner);
        m_list->setObjectName(QStringLiteral("qaflRadarItems"));
        connect(m_list, &IssueList::acted, this, &Widget::act);
        m_body->addWidget(m_list, 1);

        m_leakNote = new Note(inner);
        m_leakNote->setObjectName(QStringLiteral("qaflSafetyLeakNote"));
        m_leakNote->setMainButtonFilled(true);
        m_leakNote->mainButton()->setObjectName(QStringLiteral("qaflSafetyLeakCheck"));
        connect(m_leakNote->mainButton(), &QPushButton::clicked, this, &Widget::startLeakCheck);
        connect(m_leakNote->otherButton(), &QPushButton::clicked, this, [this] {
            if (m_leakCheck->isRunning()) {
                m_leakCheck->stop();
            } else {
                m_userSelected = false;
                populate();
            }
        });
        m_body->addWidget(m_leakNote);

        m_next = button(inner, "qaflSafetyNext", "qaflSecondaryButton");
        connect(m_next, &QPushButton::clicked, this, [this] {
            m_userSelected = false;
            populate();
            restoreDetailFocus();
        });
        m_body->addWidget(m_next, 0, Qt::AlignLeading);

        m_skeleton = new Skeleton(inner);
        m_body->addWidget(m_skeleton, 0, Qt::AlignTop);

        m_empty = new EmptyPlace(host);
        m_empty->setObjectName(QStringLiteral("qaflSafetyClean"));
        auto* back = m_empty->addButton(Text::tr("Back to the vault"));
        back->setObjectName(QStringLiteral("qaflSafetyBackToVault"));
        connect(back, &QPushButton::clicked, this, &Widget::vaultRequested);
        m_emptyLeaks = m_empty->addButton(Text::tr("Check for leaks too"));
        m_emptyLeaks->setObjectName(QStringLiteral("qaflSafetyCleanLeaks"));
        connect(m_emptyLeaks, &QPushButton::clicked, this, [this] {
            selectCategory(Category::Breached);
            restoreDetailFocus();
        });
        line->addWidget(m_empty, 1);
        m_body->addStretch(0);
        return host;
    }

    QWidget* Widget::buildFooter()
    {
        auto* footer = new QWidget(this);
        footer->setObjectName(QStringLiteral("qaflSafetyFooter"));
        auto* line = new QHBoxLayout(footer);
        m_footerLine = line;
        line->setSpacing(Metrics::s(Metrics::Space2));
        m_privacy = label(footer, "qaflSafetyPrivacy", Type::caption);
        m_privacy->setProperty("qaflSecondary", true);
        line->addWidget(m_privacy, 1);
        m_leftOut = button(footer, "qaflSafetyLeftOut", "qaflLinkButton");
        connect(m_leftOut, &QPushButton::clicked, this, &Widget::showLeftOut);
        line->addWidget(m_leftOut);
        m_more = button(footer, "qaflSafetyMore", "qaflSecondaryButton");
        m_more->setAccessibleName(Text::tr("More"));
        m_more->setToolTip(m_more->accessibleName());
        m_more->setFixedSize(Metrics::size(34, 34));
        m_more->setIconSize(Metrics::size(16, 16));
        connect(m_more, &QPushButton::clicked, this, &Widget::showMenu);
        line->addWidget(m_more);
        return footer;
    }

    void Widget::load(const QSharedPointer<Database>& database)
    {
        if (database != m_database.toStrongRef()) {
            clear();
            m_database = database;
            m_analysis = Analysis::forDatabase(database.data());
            if (m_analysis) {
                connect(m_analysis, &Analysis::reportChanged, this, &Widget::applyReport);
            }
        }
        if (isVisible()) {
            applyReport();
        }
    }

    void Widget::clear()
    {
        m_leakCheck->stop();
        if (m_analysis) {
            disconnect(m_analysis, nullptr, this, nullptr);
            m_analysis->clear();
            m_analysis.clear();
        }
        m_database.clear();
        m_changingEntry.clear();
        m_userSelected = false;
        m_category = Category::Reused;
        m_row = -1;
        m_scroll = 0;
        m_report = {};
        m_loaded = false;
        m_pins->forget();
        populate();
    }

    void Widget::showEvent(QShowEvent* event)
    {
        QWidget::showEvent(event);
        applyReport();
        if (m_loaded && m_userSelected && countOf(m_report, m_category) == 0) {
            // What was looked at last time is done, so the page opens on what is left.
            m_userSelected = false;
            populate();
        }
    }

    void Widget::hideEvent(QHideEvent* event)
    {
        // A hidden page holds nothing of the vault. The pins keep where they stood, to move on from there.
        if (m_loaded) {
            m_row = m_list->currentIndex().row();
            m_scroll = m_list->verticalScrollBar()->value();
        }
        m_report = {};
        m_loaded = false;
        m_list->setItems(nullptr, {}, m_database);
        QWidget::hideEvent(event);
    }

    void Widget::resizeEvent(QResizeEvent* event)
    {
        QWidget::resizeEvent(event);
        const bool compact = height() < Metrics::s(CompactBelow);
        m_pins->setCompact(compact);
        m_head->layout()->setContentsMargins(0, Metrics::s(compact ? 14 : 22), 0, 0);
        const int side = qMax(Metrics::s(Side), (width() - Metrics::s(Widest)) / 2);
        m_headWords->setContentsMargins(side, 0, side, 0);
        m_bodyLine->setContentsMargins(side, Metrics::s(20), side, 0);
        m_footerLine->setContentsMargins(side, Metrics::s(8), side, Metrics::s(10));
        const bool tight = height() < Metrics::s(TightBelow);
        m_sentence->setVisible(!tight);
        m_explain->setVisible(!tight || !m_list->isVisibleTo(this));
    }

    bool Widget::focusNextPrevChild(bool next)
    {
        // DatabaseWidget's own focus order covers the item list. The Tab key goes through this page while it is open.
        if (auto* focused = focusWidget(); focused && isAncestorOf(focused)) {
            auto* candidate = focused;
            do {
                candidate = next ? candidate->nextInFocusChain() : candidate->previousInFocusChain();
                if (candidate->isVisible() && candidate->isEnabled() && (candidate->focusPolicy() & Qt::TabFocus)) {
                    candidate->setFocus(next ? Qt::TabFocusReason : Qt::BacktabFocusReason);
                    return true;
                }
            } while (candidate != focused);
        }
        return QWidget::focusNextPrevChild(next);
    }

    // What the last check found stays on screen until the next one is done, so nothing jumps after a save.
    void Widget::applyReport()
    {
        if (!isVisible() || !m_analysis) {
            return;
        }
        if (!m_analysis->latest()) {
            m_analysis->request();
        }
        const auto* report = m_analysis->shown();
        if (m_loaded && report && report->serial == m_report.serial && report->attention == m_report.attention
            && report->affectedEntries == m_report.affectedEntries) {
            populateFooter();
            askAboutChange();
            return;
        }
        if (m_loaded) {
            m_row = m_list->currentIndex().row();
            m_scroll = m_list->verticalScrollBar()->value();
        }
        m_loaded = report != nullptr;
        m_report = report ? *report : Report();
        populate();
    }

    void Widget::chooseFirstOpen()
    {
        for (const auto& check : checks()) {
            if (countOf(m_report, check.category) > 0) {
                m_category = check.category;
                return;
            }
        }
    }

    void Widget::selectCategory(Category category)
    {
        if (category == Category::Expired) {
            category = Category::Expiring;
        }
        if (category == Category::Ignored) {
            showLeftOut();
            return;
        }
        if (category != m_category) {
            m_row = -1;
            m_scroll = 0;
        }
        m_category = category;
        m_userSelected = true;
        populate();
    }

    void Widget::populate()
    {
        if (!m_userSelected) {
            chooseFirstOpen();
        }
        const auto all = checks();
        const bool open = std::any_of(
            all.cbegin(), all.cend(), [this](const Check& check) { return countOf(m_report, check.category) > 0; });
        const bool nothing = m_loaded && !open && m_report.eligible == 0;
        const bool clean = m_loaded && !open && !nothing;
        populateHead(nothing, clean);
        populateBody(nothing, clean);
        populateFooter();
    }

    void Widget::populateHead(bool nothing, bool clean)
    {
        const bool leaksChecked = m_analysis && m_analysis->leaks().checkedAt.isValid();
        const auto all = checks();
        QList<Pins::Pin> pins;
        int chosen = -1;
        for (const auto& check : all) {
            Pins::Pin pin{Text::tr(check.name), QLatin1String(check.key), countOf(m_report, check.category), check.advice};
            pin.trying = !m_loaded && m_analysis;
            if (check.category == Category::Breached) {
                pin.asleep = !leaksChecked;
                pin.trying = m_leakCheck->isRunning();
            }
            if (check.category == m_category && !nothing && m_loaded && (!clean || m_userSelected)) {
                chosen = static_cast<int>(pins.size());
            }
            pins.append(pin);
        }
        m_pins->setPins(pins, clean);
        m_pins->choose(chosen);

        const bool leaksAsleep = LeakCheck::isAvailable() && !leaksChecked;
        m_heading->setText(!m_loaded ? Text::tr("Checking…")
                           : nothing ? Text::tr("Nothing to check yet")
                           : clean   ? Text::tr("Closed tight")
                                     : attentionText(m_report.uniqueAttention));
        m_sentence->setText(clean && leaksAsleep ? Text::tr("Every pin is home. The leak check sleeps until you ask for it.")
                            : clean              ? Text::tr("Every pin is home.")
                                    : Text::tr("Each pin is a check. A raised pin means something is still open."));
    }

    void Widget::populateBody(bool nothing, bool clean)
    {
        const bool place = nothing || (clean && !m_userSelected);
        const bool leaks = m_category == Category::Breached && m_loaded && !place;
        const int count = countOf(m_report, m_category);
        const auto& issue = Issues[indexOf(m_category)];

        if (place) {
            m_empty->setLocked(clean);
            m_empty->set(nothing ? Text::tr("Your passwords are checked here") : Text::tr("Everything is locked down"),
                         nothing ? Text::tr("Add a login and Qafl looks at it right away.")
                                 : Text::tr("Every password is strong, unique and recent. Qafl checks again whenever "
                                            "something changes."));
        }
        m_emptyLeaks->setVisible(clean && LeakCheck::isAvailable() && m_analysis
                                 && !m_analysis->leaks().checkedAt.isValid());
        m_empty->setVisible(place);
        m_body->parentWidget()->setVisible(!place);

        const bool rows = m_loaded && count > 0 && !place;
        m_skeleton->setVisible(!m_loaded);
        m_words->setVisible(m_loaded);
        m_showItems->setVisible(rows);
        const bool oneGroup = m_category == Category::Reused && count > 0 && m_report.reuseHeaders.size() == 1;
        m_title->setText(oneGroup ? detail::clusterText(count) : Text::tr(issue.title));
        m_explain->setText(rows ? Text::tr(issue.sentence) : Text::tr(issue.nothing));
        m_explain->setVisible(!rows || height() >= Metrics::s(TightBelow));
        m_list->setVisible(rows);
        m_list->setItems(rows ? &m_report : nullptr, categoriesOf(m_category), m_database);
        if (rows && m_row >= 0) {
            m_list->setCurrentIndex(m_list->model()->index(qMin(m_row, m_list->model()->rowCount() - 1), 0));
            m_list->verticalScrollBar()->setValue(m_scroll);
        }
        // The page says where to go on once a pin is home.
        bool others = false;
        for (const auto& check : checks()) {
            others = others || (check.category != m_category && countOf(m_report, check.category) > 0);
        }
        m_next->setVisible(m_loaded && !rows && others && !leaks);
        m_next->setText(Text::tr("Go on to the next open pin"));
        m_leakNote->setVisible(leaks && !rows);
        if (leaks) {
            populateLeaks();
        }
        askAboutChange();
        m_body->setStretch(m_body->count() - 1, rows ? 0 : 1);
    }

    void Widget::populateLeaks()
    {
        const auto checked = m_analysis ? m_analysis->leaks().checkedAt : QDateTime();
        if (m_leakCheck->isRunning()) {
            m_words->hide();
            m_leakNote->show();
            m_list->hide();
            m_leakNote->set(Note::Kind::Info,
                            QStringLiteral("web"),
                            Text::tr("Checking for leaks"),
                            m_leakCheck->total() > 0 ? Text::tr("%1 of %2 passwords done")
                                                           .arg(formatNumber(m_leakCheck->done()),
                                                                formatNumber(m_leakCheck->total()))
                                                     : Text::tr("Getting your passwords ready"));
            m_leakNote->setMainButton({});
            m_leakNote->setOtherButton(Text::tr("Stop"));
        } else if (m_leakCheck->hasFailed()) {
            m_words->hide();
            m_leakNote->show();
            m_list->hide();
            m_leakNote->set(Note::Kind::Warning,
                            QStringLiteral("web"),
                            Text::tr("The leak check could not finish"),
                            Text::tr("There is no internet, or Have I Been Pwned does not answer. Nothing was kept."));
            m_leakNote->setMainButton(Text::tr("Try again"));
            m_leakNote->setOtherButton(Text::tr("Not now"));
        } else if (!checked.isValid()) {
            m_words->hide();
            m_leakNote->set(Note::Kind::Info,
                            QStringLiteral("web"),
                            Text::tr("This check needs the internet, so it is off"),
                            Text::tr("Qafl sends the first 5 characters of a scrambled copy of each password to Have I "
                                     "Been Pwned. The passwords themselves never leave this computer."));
            m_leakNote->setMainButton(Text::tr("Check once now"));
            m_leakNote->setOtherButton(Text::tr("Not now"));
        } else {
            m_leakNote->set(Note::Kind::Good,
                            QStringLiteral("dialog-ok"),
                            Text::tr("Checked with Have I Been Pwned"),
                            Text::tr("Qafl asks only when you press the button, and forgets the answer when it locks."));
            m_leakNote->setMainButton({});
            m_leakNote->setOtherButton({});
            m_leakNote->setMainButton(Text::tr("Check again"));
        }
        // The first answer is the page's own main step; asking again is not.
        m_leakNote->setMainButtonFilled(!checked.isValid());
    }

    void Widget::populateFooter()
    {
        const bool asked = m_analysis && m_analysis->leaks().checkedAt.isValid();
        m_privacy->setText(asked ? Text::tr("Checked on this computer. Only the leak check used the internet.")
                                 : Text::tr("Checked on this computer. Nothing leaves it."));
        const int left = m_report.count(Category::Ignored);
        m_leftOut->setText(Text::tr("Items left out (%1)").arg(formatNumber(left)));
        m_leftOut->setVisible(left > 0);
    }

    // A new password that waits for its answer comes first: until then the site and the vault may not agree.
    void Widget::askAboutChange()
    {
        const auto database = m_database.toStrongRef();
        m_changingEntry = isVisible() && database ? Change::waitingIn(database.data()) : nullptr;
        m_changing->setVisible(m_changingEntry);
        if (m_changingEntry) {
            Change::askIn(m_changing, m_changingEntry);
            m_empty->hide();
            m_body->parentWidget()->show();
        }
    }

    void Widget::act(Entry* entry, RowAction action)
    {
        if (!m_loaded || !isVisible() || !entry || entry->isRecycled()) {
            return;
        }
        switch (action) {
        case RowAction::Change: emit entryActivated(entry, true); break;
        case RowAction::Open: emit entryActivated(entry, false); break;
        case RowAction::AddCode: emit codeRequested(entry); break;
        case RowAction::SecurityPage:
            if (const auto page = securityPage(entry); !page.isEmpty()) {
                QDesktopServices::openUrl(page);
            }
            break;
        case RowAction::UseHttps:
            if (const auto address = httpsVersion(entry->url()); !address.isEmpty()) {
                entry->beginUpdate();
                entry->setUrl(address);
                entry->endUpdate();
            }
            break;
        case RowAction::LeaveOut: leaveOut(entry); break;
        case RowAction::CheckAgain: entry->setExcludeFromReports(false); break;
        }
    }

    void Widget::leaveOut(Entry* entry)
    {
        entry->setExcludeFromReports(true);
        Undo::offer(this, Text::tr("Left out of Safety"), [entry = QPointer<Entry>(entry)] {
            if (entry) {
                entry->setExcludeFromReports(false);
            }
        });
    }

    void Widget::showLeftOut()
    {
        if (!m_loaded || m_report.count(Category::Ignored) == 0) {
            return;
        }
        auto* sheet = new SmallWindow(this, Text::tr("Left out of Safety"), SmallWindow::Width::Usual);
        sheet->setObjectName(QStringLiteral("qaflSafetyLeftOutSheet"));
        sheet->setAttribute(Qt::WA_DeleteOnClose);
        sheet->addText(Text::tr("Safety does not look at these items."));
        auto* list = new IssueList(sheet);
        list->setObjectName(QStringLiteral("qaflSafetyLeftOutItems"));
        constexpr int RowsAtOnce = 5;
        const auto fill = [this, sheet, list] {
            const auto* report = m_analysis ? m_analysis->shown() : nullptr;
            if (!report || report->count(Category::Ignored) == 0) {
                sheet->accept();
                return;
            }
            const int row = list->currentIndex().row();
            list->setItems(report, {Category::Ignored}, m_database);
            list->setFixedHeight(list->heightFor(RowsAtOnce));
            if (row >= 0) {
                list->setCurrentIndex(list->model()->index(qMin(row, list->model()->rowCount() - 1), 0));
            }
        };
        fill();
        sheet->body()->addWidget(list);
        connect(list, &IssueList::acted, sheet, [this, sheet](Entry* entry, RowAction action) {
            act(entry, action);
            if (action == RowAction::Open) {
                sheet->accept();
            }
        });
        if (m_analysis) {
            connect(m_analysis, &Analysis::reportChanged, sheet, fill);
        }
        auto* close = sheet->addButton(Text::tr("Close"));
        connect(close, &QPushButton::clicked, sheet, &QDialog::accept);
        for (auto* widget = parentWidget(); widget; widget = widget->parentWidget()) {
            if (auto* vault = qobject_cast<DatabaseWidget*>(widget)) {
                sheet->closeWith(vault);
                break;
            }
        }
        sheet->open();
        list->setFocus();
    }

    void Widget::startLeakCheck()
    {
        const auto database = m_database.toStrongRef();
        if (!isVisible() || !database || m_leakCheck->isRunning()) {
            return;
        }
        m_userSelected = true;
        m_leakCheck->start(database.data(), m_analysis);
        emit breachCheckStarted();
    }

    void Widget::showMenu()
    {
        auto* menu = new QMenu(this);
        menu->setObjectName(QStringLiteral("qaflSafetyMenu"));
        menu->setAttribute(Qt::WA_DeleteOnClose);
        const auto add = [&](const char* name, const char* icon, const QString& text, auto&& what) {
            auto* action = menu->addAction(icons()->icon(QLatin1String(icon)), text, this, what);
            action->setObjectName(QLatin1String(name));
            return action;
        };
        add("qaflSafetyRecheck", "refresh", Text::tr("Check again"), [this] {
            if (m_analysis) {
                m_analysis->request(true);
            }
        })->setEnabled(m_analysis && !m_analysis->isRunning());
        menu->addSeparator();
        add("qaflSafetyBackups", "view-history", Text::tr("Backups"), [this] { emit backupSettingsRequested(); });
        add("qaflSafetySheet", "print", Text::tr("Emergency sheet"), [this] { emit emergencySheetRequested(); });
        add("qaflSafetyReports", "reports", Text::tr("More reports"), [this] { emit advancedReportsRequested(); });
        const auto size = menu->sizeHint();
        const auto corner = m_more->mapToGlobal(isRightToLeft() ? QPoint(0, 0) : QPoint(m_more->width(), 0));
        menu->popup(corner - QPoint(isRightToLeft() ? 0 : size.width(), size.height()));
    }

    QString Widget::issueContext() const
    {
        return Text::tr(Issues[indexOf(m_category)].list);
    }

    void Widget::restoreDetailFocus()
    {
        if (m_list->isVisible()) {
            m_list->setFocus();
        } else if (m_empty->isVisible()) {
            m_empty->findChild<QPushButton*>(QStringLiteral("qaflSafetyBackToVault"))->setFocus();
        } else if (m_leakNote->isVisible() && m_leakNote->mainButton()->isVisible()) {
            m_leakNote->mainButton()->setFocus();
        } else if (m_next->isVisible()) {
            m_next->setFocus();
        } else if (auto* pin = m_pins->button(qMax(0, m_pins->chosen()))) {
            pin->setFocus();
        }
    }

    bool Widget::isLoaded() const
    {
        return m_loaded;
    }

    const Report& Widget::report() const
    {
        return m_report;
    }

    Category Widget::currentCategory() const
    {
        return m_category;
    }

    void install(ReportsDialog*)
    {
        // The ReportsDialog constructor still calls this hook before installing the existing report pages.
    }

    void styleNavigation(ReportsDialog* dialog)
    {
        const Qafl::Trace::Scope trace("cold-reports-stylenav");
        const auto categories = dialog->findChild<CategoryListWidget*>("categoryList");
        const auto list = categories ? categories->findChild<QListWidget*>("categoryList") : nullptr;
        SettingsPages::configureCategoryList(list);
        SettingsPages::updateSidebarWidth(list);
        if (auto* buttons = dialog->findChild<QDialogButtonBox*>("buttonBox")) {
            if (auto* close = buttons->button(QDialogButtonBox::Close)) {
                close->setText(QCoreApplication::translate("Qafl::Dialogs", "Close"));
            }
        }
    }

    void installAction(MainWindow* window, DatabaseTabWidget* tabs)
    {
        auto action = new QAction(icons()->icon(QStringLiteral("shield-alert")), Text::tr("Safety"), window);
        action->setObjectName(QStringLiteral("actionWatchtower"));
        action->setEnabled(false);
        if (auto menu = window->findChild<QMenu*>(QStringLiteral("menuFile"))) {
            if (auto before = window->findChild<QAction*>(QStringLiteral("actionReports"))) {
                menu->insertAction(before, action);
            } else {
                menu->addAction(action);
            }
        }

        const auto refresh = [action, tabs] {
            const auto current = tabs->currentDatabaseWidget();
            action->setEnabled(current && !current->isLocked() && current->database()
                               && current->database()->isInitialized());
        };
        QObject::connect(tabs, &DatabaseTabWidget::activeDatabaseChanged, action, refresh);
        QObject::connect(tabs, &DatabaseTabWidget::databaseUnlocked, action, refresh);
        QObject::connect(tabs, &DatabaseTabWidget::databaseLocked, action, refresh);
        QObject::connect(tabs, &DatabaseTabWidget::databaseOpened, action, refresh);
        QObject::connect(tabs, &DatabaseTabWidget::databaseClosed, action, refresh);

        QObject::connect(action, &QAction::triggered, window, [tabs] {
            Shell::showSafety(tabs->currentDatabaseWidget());
        });
        refresh();
    }
    namespace
    {
        const QString ListQueryPrefix = QStringLiteral("qafl-safety:");
    } // namespace

    QString listQuery(Category category)
    {
        return ListQueryPrefix + QString::number(static_cast<int>(category));
    }

    bool isListQuery(const QString& query)
    {
        if (!query.startsWith(ListQueryPrefix)) {
            return false;
        }
        bool ok = false;
        const int index = QStringView(query).mid(ListQueryPrefix.size()).toInt(&ok);
        return ok && index >= 0 && index < static_cast<int>(CategoryCount);
    }

    QString listTitle(const QString& query)
    {
        if (!isListQuery(query)) {
            return {};
        }
        const int index = QStringView(query).mid(ListQueryPrefix.size()).toInt();
        return Text::tr(Issues[static_cast<std::size_t>(index)].list);
    }

    QList<Entry*> listEntries(const Database* database, const QString& query)
    {
        QList<Entry*> entries;
        if (!isListQuery(query)) {
            return entries;
        }
        const auto* report = Analysis::shownReport(database);
        if (!report) {
            return entries;
        }
        const int index = QStringView(query).mid(ListQueryPrefix.size()).toInt();
        QSet<const Entry*> seen;
        for (const auto category : categoriesOf(static_cast<Category>(index))) {
            for (const auto& item : report->of(category)) {
                Entry* entry = item.entry.data();
                if (entry && !seen.contains(entry)) {
                    seen.insert(entry);
                    entries.append(entry);
                }
            }
        }
        return entries;
    }
} // namespace Qafl::Watchtower
