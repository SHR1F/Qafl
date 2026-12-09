/*
 *  Copyright (C) 2026 Qafl contributors
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 2 or (at your option)
 *  version 3 of the License.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "gui/qafl/safety/QaflWatchtower.h"
#include "gui/qafl/home/QaflNewItem.h"
#include "gui/qafl/settings/QaflSettingsPages.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/qafl/shell/QaflShell.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflTrace.h"
#include "gui/styles/qafl/QaflType.h"

#include "core/Config.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/EntryAttributes.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "core/PasswordHealth.h"
#include "crypto/Random.h"
#include "crypto/kdf/Argon2Kdf.h"
#include "format/KeePass2.h"
#include "gui/CategoryListWidget.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/Icons.h"
#include "gui/MainWindow.h"
#include "gui/reports/ReportsDialog.h"

#ifdef KPXC_FEATURE_NETWORK
#include "networking/HibpDownloader.h"
#endif

#include <QAbstractListModel>
#include <QAction>
#include <QApplication>
#include <QBoxLayout>
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QFile>
#include <QFutureWatcher>
#include <QItemSelectionModel>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QListView>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPersistentModelIndex>
#include <QPushButton>
#include <QScopedValueRollback>
#include <QScrollArea>
#include <QScrollBar>
#include <QSet>
#include <QStringList>
#include <QStyledItemDelegate>
#include <QStyleOptionButton>
#include <QtConcurrent/qtconcurrentrun.h>

#include <algorithm>
#include <atomic>
#include <limits>
#include <optional>
#include <utility>

#include "gui/qafl/safety/QaflWatchtower_p.h"

namespace Qafl::Watchtower
{
    using detail::Issues;
    using detail::RowAction;
    using detail::actionText;
    using detail::canGuide;
    using detail::clusterText;
    using detail::indexOf;

    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::Watchtower)
        };

        QLabel* label(QWidget* parent, const QString& text = {}, Type::Style style = Type::body)
        {
            auto* result = new QLabel(text, parent);
            result->setTextFormat(Qt::PlainText);
            result->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            result->setWordWrap(true);
            result->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
            Type::apply(result, style);
            return result;
        }

        QPushButton* button(QWidget* parent, const QString& text, const char* name = "")
        {
            auto* result = new QPushButton(text, parent);
            result->setObjectName(QLatin1String(name));
            result->setAutoDefault(false);
            Type::apply(result, Type::controlLabelRegular);
            return result;
        }

        struct IssueAppearance
        {
            const char* icon;
            QRgb Tokens::*foreground;
            QRgb Tokens::*background;
        };

        constexpr std::array<IssueAppearance, CategoryCount> IssueAppearances{{
            {"password-copy", &Tokens::danger, &Tokens::bannerDanger},
            {"shield-alert", &Tokens::danger, &Tokens::bannerDanger},
            {"lock-open-alert", &Tokens::danger, &Tokens::bannerDanger},
            {"entry-expire", &Tokens::warning, &Tokens::bannerWarning},
            {"totp", &Tokens::warning, &Tokens::bannerWarning},
            {"fingerprint", &Tokens::info, &Tokens::bannerInfo},
            {"view-history", &Tokens::info, &Tokens::bannerInfo},
            {"reports-exclude", &Tokens::textSecondary, &Tokens::bgControl},
        }};

        class IssueButton final : public QPushButton
        {
        public:
            IssueButton(QWidget* parent, std::size_t issue)
                : QPushButton(parent)
                , m_appearance(IssueAppearances[issue])
                , m_badge(new QWidget(this))
                , m_countBadge(new QWidget(this))
                , m_chevron(new QWidget(this))
            {
                setAutoDefault(false);
                setCheckable(true);
                setCursor(Qt::PointingHandCursor);
                setAttribute(Qt::WA_Hover);
                setAttribute(Qt::WA_LayoutUsesWidgetRect);
                QSizePolicy policy(QSizePolicy::Expanding, QSizePolicy::Preferred);
                policy.setHeightForWidth(true);
                setSizePolicy(policy);

                auto* row = new QHBoxLayout(this);
                row->setContentsMargins(Metrics::margins(10, 9));
                row->setSpacing(Metrics::s(Metrics::Space2));
                m_badge->setFixedSize(Metrics::s(30), Metrics::s(30));
                row->addWidget(m_badge, 0, Qt::AlignVCenter);

                auto* words = new QVBoxLayout;
                words->setSpacing(Metrics::s(2));
                auto* title = label(this, Text::tr(Issues[issue].title), Type::bodyStrong);
                auto* description = label(this, Text::tr(Issues[issue].description), Type::caption);
                description->setProperty("qaflSecondary", true);
                words->addWidget(title);
                words->addWidget(description);
                row->addLayout(words, 1);

                row->addWidget(m_countBadge, 0, Qt::AlignVCenter);
                m_chevron->setFixedSize(Metrics::s(14), Metrics::s(16));
                row->addWidget(m_chevron, 0, Qt::AlignVCenter);
                for (auto* child : {m_badge, m_countBadge, m_chevron, static_cast<QWidget*>(title),
                                    static_cast<QWidget*>(description)}) {
                    child->setAttribute(Qt::WA_TransparentForMouseEvents);
                }
            }

            void setCount(int count)
            {
                m_count = formatNumber(count);
                m_hasFindings = count > 0;
                const QFontMetrics metrics(Type::captionStrong());
                m_countBadge->setFixedSize(qMax(Metrics::s(26), metrics.horizontalAdvance(m_count) + Metrics::s(12)),
                                           qMax(Metrics::s(22), metrics.height() + Metrics::s(6)));
                update();
            }

            QSize sizeHint() const override
            {
                return {Metrics::s(310), qMax(Metrics::s(58), heightForWidth(Metrics::s(310)))};
            }

            QSize minimumSizeHint() const override
            {
                return {Metrics::s(190), Metrics::s(58)};
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                const auto colors = current();
                const QColor border(hasFocus() || isChecked() ? colors.accent : colors.borderSubtle);
                const qreal borderWidth = hasFocus() ? focusRingWidth() : 1;
                const qreal inset = borderWidth / 2;
                const QColor surface(isDown() || isChecked() ? colors.accentSubtle
                                     : underMouse() ? colors.bgControlHover : colors.bgSurface);

                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                painter.setPen(QPen(border, borderWidth));
                painter.setBrush(surface);
                painter.drawRoundedRect(
                    QRectF(rect()).adjusted(inset, inset, -inset, -inset), Metrics::sf(10), Metrics::sf(10));
                painter.setPen(Qt::NoPen);

                const QColor iconColor(colors.*m_appearance.foreground);
                const QColor badgeColor(colors.*m_appearance.background);
                const auto badge = m_badge->geometry();
                painter.setBrush(badgeColor);
                painter.drawRoundedRect(
                    badge, Metrics::sf(Metrics::RadiusContainer), Metrics::sf(Metrics::RadiusContainer));
                icons()
                    ->icon(QLatin1String(m_appearance.icon), true, iconColor)
                    .paint(&painter, badge.adjusted(Metrics::s(6), Metrics::s(6), Metrics::s(-6), Metrics::s(-6)));

                const QColor countColor(m_hasFindings ? iconColor : QColor(colors.textSecondary));
                const auto countRect = m_countBadge->geometry();
                painter.setBrush(m_hasFindings ? badgeColor : QColor(colors.bgControl));
                painter.drawRoundedRect(countRect, countRect.height() / 2.0, countRect.height() / 2.0);
                painter.setFont(Type::captionStrong());
                painter.setPen(countColor);
                painter.drawText(countRect, Qt::AlignCenter, m_count);

                const auto* chevron = layoutDirection() == Qt::RightToLeft ? "chevron-left" : "chevron-right";
                icons()->icon(QLatin1String(chevron), true, QColor(colors.textSecondary))
                    .paint(&painter, m_chevron->geometry());
            }

        private:
            IssueAppearance m_appearance;
            QWidget* m_badge;
            QWidget* m_countBadge;
            QWidget* m_chevron;
            QString m_count;
            bool m_hasFindings = false;
        };

        class Surface final : public QWidget
        {
        public:
            explicit Surface(QWidget* parent)
                : QWidget(parent)
            {
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                painter.setPen(QColor(current().borderSubtle));
                painter.setBrush(QColor(current().bgSurface));
                painter.drawRoundedRect(
                    QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), Metrics::sf(10), Metrics::sf(10));
            }
        };

        QVBoxLayout* card(QWidget* parent, const char* name)
        {
            auto* frame = new Surface(parent);
            frame->setObjectName(QLatin1String(name));
            auto* layout = new QVBoxLayout(frame);
            layout->setContentsMargins(Metrics::margins(14, 12));
            layout->setSpacing(Metrics::s(7));
            return layout;
        }
    } // namespace

    /// Creates the Safety check page: summary, finding categories and the findings list.
    Widget::Widget(QWidget* parent)
        : QWidget(parent)
        , m_scroll(new QScrollArea(this))
    {
        const Qafl::Trace::Scope trace("cold-watchtower-widget");
        setObjectName(QStringLiteral("qaflWatchtower"));
        setAccessibleName(Text::tr("Safety Check"));
        auto* outer = new QVBoxLayout(this);
        outer->setContentsMargins(0, 0, 0, 0);
        m_scroll->setObjectName(QStringLiteral("qaflRadarScroll"));
        m_scroll->setWidgetResizable(true);
        m_scroll->setFrameShape(QFrame::NoFrame);
        m_scroll->viewport()->setBackgroundRole(QPalette::Window);
        outer->addWidget(m_scroll);
        auto* scrollBody = new QWidget;
        auto* columns = new QHBoxLayout(scrollBody);
        columns->setContentsMargins(
            Metrics::s(Metrics::Space4), Metrics::s(14), Metrics::s(Metrics::Space4), Metrics::s(Metrics::Space4));
        auto* content = new QWidget(scrollBody);
        content->setMaximumWidth(Metrics::s(880));
        columns->addStretch(1);
        columns->addWidget(content, 100);
        columns->addStretch(1);
        auto* page = new QVBoxLayout(content);
        page->setContentsMargins(0, 0, 0, 0);
        page->setSpacing(Metrics::s(Metrics::Space3));

        auto* header = new QHBoxLayout;
        header->setSpacing(Metrics::s(Metrics::Space3));
        auto* words = new QVBoxLayout;
        words->setSpacing(Metrics::s(2));
        words->addWidget(label(content, Text::tr("Safety Check"), Type::title));
        m_summary = label(content);
        m_summary->setObjectName(QStringLiteral("qaflRadarSummary"));
        m_summary->setProperty("qaflSecondary", true);
        words->addWidget(m_summary);
        header->addLayout(words, 1);
        m_recheck = button(content, Text::tr("Recheck"), "qaflRadarRecheck");
        m_recheck->setAccessibleName(m_recheck->text());
        m_recheck->setProperty("qaflSecondaryButton", true);
        m_recheck->setIcon(icons()->icon(QStringLiteral("refresh")));
        header->addWidget(m_recheck, 0, Qt::AlignTrailing | Qt::AlignVCenter);
        connect(m_recheck, &QPushButton::clicked, this, [this] {
            if (m_analysis && m_loaded) {
                m_analysis->request(true);
                m_recheck->setEnabled(false);
                m_summary->setText(Text::tr("Checking vault on this device…"));
            }
        });
        page->addLayout(header);

        m_cleanState = new QWidget(content);
        m_cleanState->setObjectName(QStringLiteral("qaflRadarCleanState"));
        auto* cleanLayout = new QVBoxLayout(m_cleanState);
        cleanLayout->setContentsMargins(Metrics::margins(16, 24));
        cleanLayout->setSpacing(Metrics::s(6));
        auto* cleanIcon = new QLabel(m_cleanState);
        const auto refreshCleanIcon = [cleanIcon] {
            cleanIcon->setPixmap(icons()
                                     ->icon(QStringLiteral("security-high"), true, QColor(current().accent))
                                     .pixmap(Metrics::size(36, 36), cleanIcon->devicePixelRatioF()));
        };
        refreshCleanIcon();
        cleanLayout->addWidget(cleanIcon, 0, Qt::AlignHCenter);
        auto* cleanTitle = label(m_cleanState, Text::tr("Everything looks good"), Type::subtitle);
        cleanTitle->setAlignment(Qt::AlignCenter);
        cleanLayout->addWidget(cleanTitle);
        auto* cleanDescription = label(m_cleanState, Text::tr("No issues found in this vault."));
        cleanDescription->setProperty("qaflSecondary", true);
        cleanDescription->setAlignment(Qt::AlignCenter);
        cleanLayout->addWidget(cleanDescription);
        page->addWidget(m_cleanState);

        auto* hero = card(content, "qaflRadarFixNext");
        m_hero = hero->parentWidget();
        hero->addWidget(label(m_hero, Text::tr("Fix next"), Type::captionStrong));
        m_heroIssue = label(m_hero, {}, Type::subtitle);
        hero->addWidget(m_heroIssue);
        auto* heroActions = new QHBoxLayout;
        m_startUpdate = button(m_hero, Text::tr("Start guided update"), "qaflRadarStartUpdate");
        m_startUpdate->setProperty("qaflPrimaryButton", true);
        auto* review = button(m_hero, Text::tr("Review"), "qaflRadarReview");
        review->setProperty("qaflSecondaryButton", true);
        heroActions->addWidget(m_startUpdate);
        heroActions->addWidget(review);
        heroActions->addStretch();
        hero->addLayout(heroActions);
        page->addWidget(m_hero);
        connect(m_startUpdate, &QPushButton::clicked, this, [this] {
            selectCategory(m_priorityCategory);
            activateEntry(m_priorityEntry, canGuide(m_priorityCategory));
        });
        connect(review, &QPushButton::clicked, this, [this] {
            selectCategory(m_priorityCategory);
            if (m_priorityCategory == Category::Reused) {
                const auto row = m_report.priorityReuseIndex;
                const auto& headers = m_report.reuseHeaders;
                for (int i = 0; i < headers.size(); ++i) {
                    if (headers.at(i) - i == row) {
                        m_list->setCurrentIndex(m_model->index(headers.at(i) + 1));
                        break;
                    }
                }
            } else {
                m_list->setCurrentIndex(m_model->index(0));
            }
            m_scroll->ensureWidgetVisible(m_list);
            m_list->setFocus();
        });

        m_issues = new QWidget(content);
        m_split = new QBoxLayout(QBoxLayout::LeftToRight, m_issues);
        m_split->setContentsMargins(0, 0, 0, 0);
        m_split->setSpacing(Metrics::s(Metrics::Space3));
        auto* rail = new QWidget(m_issues);
        rail->setObjectName(QStringLiteral("qaflRadarCategories"));
        rail->setAccessibleName(Text::tr("Issue categories"));
        auto* railLayout = new QVBoxLayout(rail);
        railLayout->setContentsMargins(0, 0, 0, 0);
        railLayout->setSpacing(Metrics::s(6));
        railLayout->addWidget(label(rail, Text::tr("Issue categories"), Type::subtitle));
        for (std::size_t i = 0; i < Issues.size(); ++i) {
            auto* issue = new IssueButton(rail, i);
            issue->setObjectName(QStringLiteral("qaflRadarCategory%1").arg(i));
            issue->installEventFilter(this);
            railLayout->addWidget(issue);
            m_categories[i] = issue;
            connect(issue, &QPushButton::clicked, this, [this, i](bool checked) {
                const auto category = static_cast<Category>(i);
                selectCategory(category == Category::Ignored && !checked ? Category::Reused : category);
                if (m_loaded && m_split->direction() == QBoxLayout::TopToBottom) {
                    m_scroll->ensureWidgetVisible(m_list->isVisible() ? static_cast<QWidget*>(m_list)
                                                                      : m_detailHeading);
                }
            });
        }
        m_split->addWidget(rail, 1, Qt::AlignTop);
        auto* details = card(m_issues, "qaflRadarDetails");
        auto* detailSurface = details->parentWidget();
        m_detailHeading = label(detailSurface, {}, Type::subtitle);
        m_detailDescription = label(detailSurface);
        details->addWidget(m_detailHeading);
        details->addWidget(m_detailDescription);
        m_list = new QListView(detailSurface);
        m_list->setObjectName(QStringLiteral("qaflRadarItems"));
        m_list->setAccessibleName(Text::tr("Affected items"));
        m_list->setAccessibleDescription(Text::tr("Use the arrow keys to move between items and actions. "
                                                  "Press Enter or Space to activate an action."));
        m_list->setFrameShape(QFrame::NoFrame);
        m_list->setMinimumHeight(Metrics::s(290));
        m_list->setUniformItemSizes(true);
        m_list->setLayoutMode(QListView::Batched);
        m_list->setBatchSize(128);
        m_list->setResizeMode(QListView::Adjust);
        m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_list->setEditTriggers(QAbstractItemView::NoEditTriggers);
        m_model = new DetailModel(m_list);
        m_list->setModel(m_model);
        auto* delegate = new DetailDelegate(m_list);
        m_list->setItemDelegate(delegate);
        m_list->installEventFilter(this);
        m_list->viewport()->installEventFilter(this);
        connect(m_list->selectionModel(), &QItemSelectionModel::currentChanged, this, [delegate] {
            delegate->m_action = 0;
        });
        details->addWidget(m_list);
        m_split->addWidget(detailSurface, 1);
        page->addWidget(m_issues);

        auto* breach = card(content, "qaflWatchtowerBreachCard");
        auto* breachHeading = label(breach->parentWidget(), Text::tr("Breach check · optional, online"), Type::subtitle);
        breach->addWidget(breachHeading);
        auto* example = label(breach->parentWidget(),
                              Text::tr("SHA-1(password) = [5BAA6: sent to HIBP] + [35 chars stay offline]"),
                              Type::mono);
        example->setObjectName(QStringLiteral("qaflRadarBreachSplit"));
        example->setLayoutDirection(Qt::LeftToRight);
        example->setAlignment(Qt::AlignLeft | Qt::AlignAbsolute | Qt::AlignVCenter);
        example->setAccessibleDescription(Text::tr("Illustration with an example prefix."));
        example->setBackgroundRole(QPalette::Window);
        example->setAutoFillBackground(true);
        example->setMargin(8);
        breach->addWidget(example);
        m_breachStatus = label(breach->parentWidget());
        m_breachStatus->setObjectName(QStringLiteral("qaflRadarBreachStatus"));
        breach->addWidget(m_breachStatus);
        m_breachButton = button(breach->parentWidget(), Text::tr("Run breach check…"), "qaflWatchtowerBreachButton");
        breach->addWidget(m_breachButton, 0, Qt::AlignLeading);
        page->addWidget(breach->parentWidget());
        connect(m_breachButton, &QPushButton::clicked, this, &Widget::confirmBreachCheck);

        auto* survival = card(content, "qaflRadarSurvival");
        auto* protection = survival->parentWidget();
        survival->addWidget(label(protection, Text::tr("Vault protection"), Type::subtitle));
        m_encryption = label(protection);
        m_encryption->setObjectName(QStringLiteral("qaflRadarEncryption"));
        m_encryption->setProperty("qaflSecondary", true);
        survival->addWidget(m_encryption);
        m_survivalLayout = new QBoxLayout(QBoxLayout::LeftToRight);
        m_survivalLayout->setSpacing(Metrics::s(Metrics::Space2));
        m_backup = button(protection, {}, "qaflRadarBackup");
        auto* emergency = button(protection, Text::tr("Emergency recovery sheet"), "qaflRadarEmergency");
        auto* reports = button(protection, Text::tr("Advanced reports"), "qaflRadarAdvancedReports");
        for (auto* action : {m_backup, emergency, reports}) {
            m_survivalLayout->addWidget(action, 0, Qt::AlignLeading);
        }
        m_survivalLayout->addStretch(1);
        survival->addLayout(m_survivalLayout);
        page->addWidget(protection);
        connect(m_backup, &QPushButton::clicked, this, &Widget::backupSettingsRequested);
        connect(emergency, &QPushButton::clicked, this, &Widget::emergencySheetRequested);
        connect(reports, &QPushButton::clicked, this, &Widget::advancedReportsRequested);

        page->addStretch();
        m_scroll->setWidget(scrollBody);
        m_scroll->viewport()->installEventFilter(this);

        m_refresh.setSingleShot(true);
        connect(&m_refresh, &QTimer::timeout, this, &Widget::reload);
        connect(config(), &Config::changed, this, [this](Config::ConfigKey key) {
            if (key == Config::BackupBeforeSave && isVisible()) {
                refreshSurvival();
            }
        });
        resetBreach();
        clearResults();
        installThemeRefresh(this, [this, content, detailSurface, refreshCleanIcon] {
            if (m_list) {
                m_list->viewport()->update();
            }
            content->update();
            for (auto* child : content->findChildren<QWidget*>(QString(), Qt::FindDirectChildrenOnly)) {
                child->update();
            }
            detailSurface->update();
            for (auto* category : m_categories) {
                category->update();
            }
            refreshCleanIcon();
            m_recheck->setIcon(icons()->icon(QStringLiteral("refresh")));
            if (auto* split = findChild<QLabel*>(QStringLiteral("qaflRadarBreachSplit"))) {
                split->update();
            }
            update();
        });
    }

    Widget::~Widget()
    {
        resetBreach();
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
        if (isVisible() && !m_loaded) {
            reload();
        }
    }

    void Widget::clear()
    {
        if (m_analysis) {
            disconnect(m_analysis, nullptr, this, nullptr);
            m_analysis->clear();
            m_analysis.clear();
        }
        m_database.clear();
        m_userSelected = false;
        m_category = Category::Reused;
        m_detailRow = -1;
        m_detailScroll = 0;
        m_encryption->clear();
        m_backup->setText({});
        resetBreach();
#ifdef KPXC_FEATURE_NETWORK
        m_breachAllowed = false;
#endif
        clearResults();
        emit attentionChanged(-1);
    }

    void Widget::clearResults()
    {
        m_refresh.stop();
        for (auto* menu : m_list->findChildren<QMenu*>(QString(), Qt::FindDirectChildrenOnly)) {
            menu->close();
        }
        m_report = {};
        m_loaded = false;
        populate();
    }

    void Widget::showEvent(QShowEvent* event)
    {
        QWidget::showEvent(event);
        reload();
    }

    void Widget::hideEvent(QHideEvent* event)
    {
        if (m_loaded) {
            m_detailRow = m_list->currentIndex().row();
            m_detailScroll = m_list->verticalScrollBar()->value();
        }
        resetBreach();
        clearResults();
        const auto* cached = m_analysis ? m_analysis->latest() : nullptr;
        emit attentionChanged(cached ? cached->uniqueAttention : -1);
        QWidget::hideEvent(event);
    }

    void Widget::activateEntry(const QPointer<Entry>& entry, bool rotate)
    {
        if (m_loaded && isVisible() && entry && !entry->isRecycled()) {
            emit entryActivated(entry, rotate);
        }
    }

    /// Routes clicks on a finding row's actions (open, guided update, security settings) to the entry,
    /// re-checking that the entry is still valid and visible before acting.
    bool Widget::eventFilter(QObject* watched, QEvent* event)
    {
        if (m_list && (watched == m_list || watched == m_list->viewport())) {
            auto* delegate = static_cast<DetailDelegate*>(m_list->itemDelegate());
            const auto dispatch = [this](const QModelIndex& index, RowAction action) {
                const auto item = m_model->itemAt(index);
                const bool ignored = m_model->category() == Category::Ignored;
                QMetaObject::invokeMethod(this, [this, row = QPersistentModelIndex(index), entry = item.entry,
                                                 action, ignored] {
                    if (!row.isValid() || !m_loaded || !isVisible() || !entry || entry->isRecycled()
                        || entry->excludeFromReports() != ignored) {
                        return;
                    }
                    switch (action) {
                    case RowAction::GuidedUpdate:
                    case RowAction::Open:
                        activateEntry(entry, action == RowAction::GuidedUpdate);
                        break;
                    case RowAction::SecuritySettings:
                        if (const auto url = DetailModel::securityUrl(Item{entry, 0, {}}); !url.isEmpty()) {
                            QDesktopServices::openUrl(url);
                        }
                        break;
                    case RowAction::Ignore:
                    case RowAction::Restore: {
                        const QScopedValueRollback changingIgnore(m_changingIgnore, true);
                        entry->setExcludeFromReports(action == RowAction::Ignore);
                        categoryFocus()->setFocus();
                        break;
                    }
                    }
                }, Qt::QueuedConnection);
            };

            if (watched == m_list->viewport()
                && (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonRelease)) {
                const auto* mouse = static_cast<QMouseEvent*>(event);
                if (mouse->button() == Qt::LeftButton) {
                    const auto index = m_list->indexAt(mouse->position().toPoint());
                    const auto actions = m_model->actionsFor(m_model->itemAt(index));
                    const auto bounds = DetailDelegate::actionRects(m_list->visualRect(index),
                                                                    m_list->layoutDirection(),
                                                                    static_cast<int>(actions.size()));
                    const auto found = std::find_if(bounds.cbegin(), bounds.cend(), [mouse](const QRect& rect) {
                        return rect.contains(mouse->position().toPoint());
                    });
                    const auto action = found == bounds.cend() ? -1 : found - bounds.cbegin();
                    if (event->type() == QEvent::MouseButtonPress && action >= 0) {
                        m_list->setCurrentIndex(index);
                        m_list->setFocus(Qt::MouseFocusReason);
                        delegate->m_action = action;
                        delegate->m_pressedIndex = index;
                        delegate->m_pressedAction = action;
                        m_list->viewport()->update(m_list->visualRect(index));
                        return true;
                    }
                    if (event->type() == QEvent::MouseButtonRelease && delegate->m_pressedAction >= 0) {
                        const auto pressedAction = std::exchange(delegate->m_pressedAction, qsizetype(-1));
                        const auto pressedIndex = std::exchange(delegate->m_pressedIndex, QPersistentModelIndex());
                        if (action == pressedAction && pressedIndex == index) {
                            dispatch(index, actions.at(action));
                        }
                        return true;
                    }
                }
            } else if (watched == m_list && event->type() == QEvent::KeyPress) {
                const auto* key = static_cast<QKeyEvent*>(event);
                auto index = m_list->currentIndex();
                if (!index.isValid()) {
                    for (int row = 0; row < m_model->rowCount(); ++row) {
                        index = m_model->index(row);
                        if (m_model->flags(index).testFlag(Qt::ItemIsSelectable)) {
                            m_list->setCurrentIndex(index);
                            break;
                        }
                    }
                }
                const auto item = m_model->itemAt(index);
                const auto actions = m_model->actionsFor(item);
                if (!actions.isEmpty()) {
                    if (key->key() == Qt::Key_Left || key->key() == Qt::Key_Right) {
                        const bool forward = (key->key() == Qt::Key_Right) != (layoutDirection() == Qt::RightToLeft);
                        delegate->m_action = (delegate->m_action + (forward ? 1 : actions.size() - 1)) % actions.size();
                        m_list->viewport()->update(m_list->visualRect(index));
                        return true;
                    }
                    if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter || key->key() == Qt::Key_Space) {
                        if (!key->isAutoRepeat()) {
                            dispatch(index, actions.at(qMin(delegate->m_action, actions.size() - 1)));
                        }
                        return true;
                    }
                }
            } else if (event->type() == QEvent::ContextMenu) {
                auto* context = static_cast<QContextMenuEvent*>(event);
                const auto index = context->reason() == QContextMenuEvent::Keyboard
                                       ? m_list->currentIndex() : m_list->indexAt(context->pos());
                const auto item = m_model->itemAt(index);
                const auto actions = m_model->actionsFor(item);
                if (!actions.isEmpty()) {
                    auto* menu = new QMenu(m_list);
                    connect(menu, &QMenu::aboutToHide, menu, &QObject::deleteLater);
                    for (const auto action : actions) {
                        connect(menu->addAction(actionText(action)), &QAction::triggered, this,
                                [dispatch, row = QPersistentModelIndex(index), action] {
                            if (row.isValid()) {
                                dispatch(QModelIndex(row), action);
                            }
                        });
                    }
                    menu->popup(context->reason() == QContextMenuEvent::Keyboard
                                    ? m_list->viewport()->mapToGlobal(m_list->visualRect(index).center())
                                    : context->globalPos());
                    return true;
                }
            }
        }

        if (watched == m_scroll->viewport() && event->type() == QEvent::Resize && m_split) {
            const auto direction = m_scroll->width() < 610 ? QBoxLayout::TopToBottom
                                                                       : QBoxLayout::LeftToRight;
            m_split->setDirection(direction);
            m_survivalLayout->setDirection(direction);
        }
        if (event->type() == QEvent::KeyPress) {
            const auto it = std::find(m_categories.cbegin(), m_categories.cend(), watched);
            if (it != m_categories.cend()) {
                const int key = static_cast<QKeyEvent*>(event)->key();
                if (key == Qt::Key_Up || key == Qt::Key_Down) {
                    const auto index = std::distance(m_categories.cbegin(), it);
                    const auto next = qBound(qsizetype(0),
                                             qsizetype(index + (key == Qt::Key_Up ? -1 : 1)),
                                             qsizetype(CategoryCount - 1));
                    selectCategory(static_cast<Category>(next));
                    categoryFocus()->setFocus(Qt::OtherFocusReason);
                    m_scroll->ensureWidgetVisible(categoryFocus());
                    return true;
                }
                if (key == Qt::Key_Return || key == Qt::Key_Enter) {
                    (*it)->click();
                    return true;
                }
            }
        }
        return QWidget::eventFilter(watched, event);
    }

    bool Widget::focusNextPrevChild(bool next)
    {
        // DatabaseWidget's Qafl focus order covers the item list. Traverse the Radar controls while it is open.
        if (auto* focused = focusWidget(); focused && isAncestorOf(focused)) {
            auto* candidate = focused;
            do {
                candidate = next ? candidate->nextInFocusChain() : candidate->previousInFocusChain();
                if (candidate->isVisible() && candidate->isEnabled() && (candidate->focusPolicy() & Qt::TabFocus)) {
                    candidate->setFocus(next ? Qt::TabFocusReason : Qt::BacktabFocusReason);
                    if (isAncestorOf(candidate)) {
                        m_scroll->ensureWidgetVisible(candidate, 12, 12);
                    }
                    return true;
                }
            } while (candidate != focused);
        }
        return QWidget::focusNextPrevChild(next);
    }

    void Widget::reload()
    {
        if (!isVisible() || !m_analysis) {
            return;
        }
        refreshSurvival();
        if (m_analysis->latest()) {
            applyReport();
        } else {
            m_analysis->request();
            if (m_loaded) {
                clearResults();
            }
        }
    }

    void Widget::applyReport()
    {
        if (!isVisible() || !m_analysis) {
            return;
        }
        const auto* report = m_analysis->latest();
        if (!report) {
#ifdef KPXC_FEATURE_NETWORK
            if (!m_changingIgnore || m_downloader) {
#else
            if (!m_changingIgnore) {
#endif
                resetBreach();
            }
            if (m_loaded) {
                m_detailRow = m_list->currentIndex().row();
                m_detailScroll = m_list->verticalScrollBar()->value();
                clearResults();
            }
            m_refresh.start(120);
            return;
        }
        m_refresh.stop();
        m_report = *report;
#ifdef KPXC_FEATURE_NETWORK
        auto& breached = m_report.items[indexOf(Category::Breached)];
        for (const auto& entry : m_breachHits) {
            if (entry && !entry->excludeFromReports() && !entry->isRecycled()) {
                breached.append({entry, 0, {}});
            }
        }
        if (!breached.isEmpty()) {
            QSet<const Entry*> attention;
            for (std::size_t i = 0; i < indexOf(Category::Ignored); ++i) {
                for (const auto& item : std::as_const(m_report.items[i])) {
                    if (item.entry) {
                        attention.insert(item.entry);
                        if (i == indexOf(Category::Breached)) {
                            m_report.affectedEntries.insert(item.entry->uuid());
                        }
                    }
                }
            }
            m_report.uniqueAttention = static_cast<int>(m_report.affectedEntries.size());
            m_report.attention = static_cast<int>(attention.size());
        }
#endif
        m_loaded = true;
        populate();
        if (m_detailRow >= 0 && m_detailRow < m_model->rowCount()) {
            m_list->setCurrentIndex(m_model->index(m_detailRow));
            m_list->verticalScrollBar()->setValue(m_detailScroll);
        }
        emit attentionChanged(m_report.uniqueAttention);
    }

    QString Widget::issueContext() const
    {
        return Text::tr(Issues[indexOf(m_category)].title);
    }

    void Widget::restoreDetailFocus()
    {
        if (m_loaded && m_list->isVisible() && m_list->currentIndex().isValid()) {
            m_list->setFocus();
        } else if (m_issues->isVisible()) {
            categoryFocus()->setFocus();
        } else {
            (m_recheck->isEnabled() ? m_recheck : m_backup)->setFocus();
        }
    }

    void Widget::refreshSurvival()
    {
        if (const auto database = m_database.toStrongRef()) {
            const auto facts = vaultSurvival(*database);
            m_encryption->setText(facts.strongKdf
                                      ? Text::tr("Your vault is encrypted. Strong protection against "
                                                 "password guessing is on.")
                                      : Text::tr("Your vault is encrypted. You can review its protection settings."));
            m_backup->setText(facts.backupsOn ? Text::tr("Backups on") : Text::tr("Backups off · Turn on"));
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

    QWidget* Widget::categoryFocus() const
    {
        return m_categories[indexOf(m_category)];
    }

    void Widget::selectCategory(Category category)
    {
        m_category = category;
        m_userSelected = true;
        m_detailRow = -1;
        m_detailScroll = 0;
        for (std::size_t i = 0; i < m_categories.size(); ++i) {
            m_categories[i]->setChecked(m_loaded && i == indexOf(m_category));
        }
        m_categories[indexOf(Category::Ignored)]->setAccessibleDescription(
            category == Category::Ignored ? Text::tr("Expanded. Activate to collapse.")
                                          : Text::tr("Collapsed. Activate to expand."));
        populateDetails();
    }

    void Widget::populate()
    {
        if (!m_userSelected) {
            for (std::size_t i = 0; i < indexOf(Category::Ignored); ++i) {
                if (!m_report.items[i].isEmpty()) {
                    m_category = static_cast<Category>(i);
                    break;
                }
            }
        }
        for (std::size_t i = 0; i < Issues.size(); ++i) {
            const auto category = static_cast<Category>(i);
            auto* issue = static_cast<IssueButton*>(m_categories[i]);
            const int count = m_report.count(category);
            issue->setCount(count);
            issue->setText(Text::tr("%1 · %2").arg(Text::tr(Issues[i].title), formatNumber(count)));
            issue->setChecked(m_loaded && category == m_category);
            if (category == Category::Ignored) {
                issue->setAccessibleDescription(issue->isChecked() ? Text::tr("Expanded. Activate to collapse.")
                                                                   : Text::tr("Collapsed. Activate to expand."));
            } else if (i < indexOf(Category::Expired)) {
                issue->setAccessibleDescription(Text::tr("Fix first"));
            } else if (i < indexOf(Category::Upgrades)) {
                issue->setAccessibleDescription(Text::tr("Soon"));
            } else {
                issue->setAccessibleDescription(Text::tr("Suggestions"));
            }
        }
        const bool hasFindings = std::any_of(m_report.items.cbegin(),
                                             m_report.items.cbegin() + indexOf(Category::Ignored),
                                             [](const auto& items) { return !items.isEmpty(); });
        const bool running = m_analysis && m_analysis->isRunning();
        const bool clean = m_loaded && !hasFindings;
        m_recheck->setEnabled(m_loaded && !running);
        m_summary->setText(!m_loaded || running ? Text::tr("Checking vault on this device…")
                           : clean             ? Text::tr("Vault scan complete.")
                                               : attentionText(m_report.uniqueAttention));
        m_cleanState->setVisible(clean);
        if (m_loaded || !m_analysis) {
            m_issues->setVisible(hasFindings || m_report.count(Category::Ignored) > 0);
        }
        updateHero();
        populateDetails();
    }

    void Widget::updateHero()
    {
        m_priorityEntry.clear();
        m_heroIssue->clear();
        if (m_loaded && m_report.uniqueAttention > 0) {
            for (const auto category : {Category::Breached, Category::Reused, Category::Weak,
                                        Category::Expired, Category::Expiring}) {
                const auto& items = m_report.of(category);
                if (items.isEmpty()) {
                    continue;
                }
                const auto& item = items.at(category == Category::Reused ? m_report.priorityReuseIndex : 0);
                m_priorityEntry = item.entry;
                m_priorityCategory = category;
                m_heroIssue->setText(category == Category::Reused ? clusterText(item.clusterSize)
                                                                 : Text::tr(Issues[indexOf(category)].title));
                m_startUpdate->setText(canGuide(category) ? Text::tr("Start guided update") : Text::tr("Open item"));
                break;
            }
        }
        m_hero->setVisible(!m_priorityEntry.isNull());
    }

    void Widget::populateDetails()
    {
        m_model->setDetails(m_loaded ? &m_report : nullptr, m_category, m_database);
        m_list->setVisible(m_loaded && m_model->rowCount() > 0);
        m_list->verticalScrollBar()->setValue(0);
        m_detailHeading->setVisible(m_loaded);
        m_detailDescription->setVisible(m_loaded);
        const auto& issue = Issues[indexOf(m_category)];
        m_detailHeading->setText(m_loaded ? Text::tr(issue.title) : QString());
        QStringList description;
        if (m_loaded) {
            description << Text::tr(issue.description) << Text::tr(issue.consequence);
            for (const auto* step : issue.steps) {
                description << Text::tr(step);
            }
            if (m_category == Category::Upgrades) {
                description << Text::tr("Directory data from 2FA Directory and the FIDO Alliance.");
            }
            if (m_model->rowCount() == 0) {
                description << (m_category == Category::Breached
                                    ? Text::tr("Breach results appear here after you run the optional check.")
                                    : Text::tr("No affected items."));
            }
        }
        m_detailDescription->setText(description.join(u' '));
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
        auto action = new QAction(icons()->icon(QStringLiteral("shield-alert")), Text::tr("Safety Check"), window);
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
} // namespace Qafl::Watchtower
