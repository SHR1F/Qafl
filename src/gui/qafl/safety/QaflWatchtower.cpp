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
#include "gui/styles/qafl/QaflMotion.h"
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
#include <QTimer>
#include <QPainterPath>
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
                , m_icon(new QWidget(this))
                , m_countBadge(new QWidget(this))
                , m_chevron(new QWidget(this))
            {
                setAutoDefault(false);
                setCheckable(true);
                setCursor(Qt::PointingHandCursor);
                setAttribute(Qt::WA_Hover);
                setAttribute(Qt::WA_LayoutUsesWidgetRect);
                setFixedHeight(Metrics::s(48));
                setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

                auto* row = new QHBoxLayout(this);
                row->setContentsMargins(Metrics::margins(Metrics::Space3, 0));
                row->setSpacing(Metrics::s(Metrics::Space2));
                m_icon->setFixedSize(Metrics::size(20, 20));
                row->addWidget(m_icon, 0, Qt::AlignVCenter);

                auto* title = label(this, Text::tr(Issues[issue].title), Type::bodyStrong);
                title->setWordWrap(false);
                row->addWidget(title, 1);

                row->addWidget(m_countBadge, 0, Qt::AlignVCenter);
                m_chevron->setFixedSize(Metrics::s(14), Metrics::s(16));
                row->addWidget(m_chevron, 0, Qt::AlignVCenter);
                for (auto* child : {m_icon, m_countBadge, m_chevron, static_cast<QWidget*>(title)}) {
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

            void setShowSeparator(bool show)
            {
                m_showSeparator = show;
                update();
            }

            QSize sizeHint() const override
            {
                return {Metrics::s(310), Metrics::s(48)};
            }

            QSize minimumSizeHint() const override
            {
                return {Metrics::s(190), Metrics::s(48)};
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                const auto colors = current();
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                const QColor surface(isDown() || isChecked() ? QColor(colors.accentSubtle)
                                     : underMouse()          ? QColor(colors.bgControlHover)
                                                             : QColor(Qt::transparent));
                if (surface.alpha() > 0) {
                    painter.setPen(Qt::NoPen);
                    painter.setBrush(surface);
                    painter.fillRect(rect(), surface);
                }
                if (hasFocus()) {
                    const qreal ring = focusRingWidth(1.5);
                    painter.setPen(QPen(QColor(colors.accent), ring));
                    painter.setBrush(Qt::NoBrush);
                    painter.drawRoundedRect(QRectF(rect()).adjusted(ring / 2.0, ring / 2.0, -ring / 2.0, -ring / 2.0),
                                            Metrics::sf(Metrics::RadiusControl),
                                            Metrics::sf(Metrics::RadiusControl));
                }

                const QColor iconColor(colors.*m_appearance.foreground);
                icons()->icon(QLatin1String(m_appearance.icon), true, iconColor).paint(&painter, m_icon->geometry());

                const auto countRect = m_countBadge->geometry();
                if (m_hasFindings) {
                    painter.setPen(Qt::NoPen);
                    painter.setBrush(QColor(colors.*m_appearance.background));
                    painter.drawRoundedRect(countRect, countRect.height() / 2.0, countRect.height() / 2.0);
                    painter.setFont(Type::captionStrong());
                    painter.setPen(iconColor);
                    painter.drawText(countRect, Qt::AlignCenter, m_count);
                } else {
                    painter.setFont(Type::caption());
                    painter.setPen(QColor(colors.textSecondary));
                    painter.drawText(countRect, Qt::AlignCenter, m_count);
                }

                const auto* chevron = layoutDirection() == Qt::RightToLeft ? "chevron-left" : "chevron-right";
                icons()
                    ->icon(QLatin1String(chevron), true, QColor(colors.textSecondary))
                    .paint(&painter, m_chevron->geometry());

                if (m_showSeparator) {
                    painter.setPen(QPen(QColor(colors.borderSubtle), 1.0));
                    painter.drawLine(
                        Metrics::s(Metrics::Space3), height() - 1, width() - Metrics::s(Metrics::Space3), height() - 1);
                }
            }

        private:
            IssueAppearance m_appearance;
            QWidget* m_icon;
            QWidget* m_countBadge;
            QWidget* m_chevron;
            QString m_count;
            bool m_hasFindings = false;
            bool m_showSeparator = false;
        };

        class PassedRowButton final : public QPushButton
        {
        public:
            explicit PassedRowButton(QWidget* parent)
                : QPushButton(parent)
                , m_icon(new QWidget(this))
                , m_chevron(new QWidget(this))
            {
                setObjectName(QStringLiteral("qaflRadarPassedChecks"));
                setAutoDefault(false);
                setCursor(Qt::PointingHandCursor);
                setAttribute(Qt::WA_Hover);
                setAttribute(Qt::WA_LayoutUsesWidgetRect);
                setFixedHeight(Metrics::s(48));
                setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

                auto* row = new QHBoxLayout(this);
                row->setContentsMargins(Metrics::margins(Metrics::Space3, 0));
                row->setSpacing(Metrics::s(Metrics::Space2));
                m_icon->setFixedSize(Metrics::size(20, 20));
                row->addWidget(m_icon, 0, Qt::AlignVCenter);
                m_title = label(this, {}, Type::body);
                m_title->setProperty("qaflSecondary", true);
                m_title->setWordWrap(false);
                row->addWidget(m_title, 1);
                m_chevron->setFixedSize(Metrics::s(14), Metrics::s(16));
                row->addWidget(m_chevron, 0, Qt::AlignVCenter);
                for (auto* child : {m_icon, m_chevron, static_cast<QWidget*>(m_title)}) {
                    child->setAttribute(Qt::WA_TransparentForMouseEvents);
                }
            }

            void setPassedText(const QString& text)
            {
                m_title->setText(text);
                setText(text);
                setAccessibleName(text);
                update();
            }

            void setExpanded(bool expanded)
            {
                m_expanded = expanded;
                setAccessibleDescription(expanded ? Text::tr("Expanded. Activate to collapse.")
                                                  : Text::tr("Collapsed. Activate to expand."));
                update();
            }

            void setShowSeparator(bool show)
            {
                m_showSeparator = show;
                update();
            }

            QSize sizeHint() const override
            {
                return {Metrics::s(310), Metrics::s(48)};
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                const auto colors = current();
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                if (isDown() || underMouse()) {
                    painter.setPen(Qt::NoPen);
                    painter.fillRect(rect(), QColor(colors.bgControlHover));
                }
                if (hasFocus()) {
                    const qreal ring = focusRingWidth(1.5);
                    painter.setPen(QPen(QColor(colors.accent), ring));
                    painter.setBrush(Qt::NoBrush);
                    painter.drawRoundedRect(QRectF(rect()).adjusted(ring / 2.0, ring / 2.0, -ring / 2.0, -ring / 2.0),
                                            Metrics::sf(Metrics::RadiusControl),
                                            Metrics::sf(Metrics::RadiusControl));
                }
                icons()
                    ->icon(QStringLiteral("dialog-ok"), true, QColor(colors.textSecondary))
                    .paint(&painter, m_icon->geometry());
                const char* chevron = m_expanded ? "chevron-up" : "chevron-down";
                icons()
                    ->icon(QLatin1String(chevron), true, QColor(colors.textSecondary))
                    .paint(&painter, m_chevron->geometry());
                if (m_showSeparator) {
                    painter.setPen(QPen(QColor(colors.borderSubtle), 1.0));
                    painter.drawLine(
                        Metrics::s(Metrics::Space3), height() - 1, width() - Metrics::s(Metrics::Space3), height() - 1);
                }
            }

        private:
            QWidget* m_icon;
            QWidget* m_chevron;
            QLabel* m_title;
            bool m_expanded = false;
            bool m_showSeparator = false;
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
            // No setMask(): the rounded corners are painted above, and rebuilding a polygon mask on
            // every resize made window resizing stutter. Children keep inside the card's margins.
        };

        QString relativeCheckedText(const QDateTime& when)
        {
            if (!when.isValid()) {
                return {};
            }
            const qint64 seconds = qMax<qint64>(0, when.secsTo(QDateTime::currentDateTime()));
            if (seconds < 60) {
                return Text::tr("just now");
            }
            const qint64 minutes = seconds / 60;
            if (minutes < 60) {
                return minutes == 1 ? Text::tr("1 minute ago")
                                    : Text::tr("%n minutes ago", nullptr, static_cast<int>(minutes));
            }
            const qint64 hours = minutes / 60;
            if (hours < 24) {
                return hours == 1 ? Text::tr("1 hour ago") : Text::tr("%n hours ago", nullptr, static_cast<int>(hours));
            }
            const qint64 days = hours / 24;
            return days == 1 ? Text::tr("1 day ago") : Text::tr("%n days ago", nullptr, static_cast<int>(days));
        }

        QVBoxLayout* card(QWidget* parent, const char* name)
        {
            auto* frame = new Surface(parent);
            frame->setObjectName(QLatin1String(name));
            auto* layout = new QVBoxLayout(frame);
            layout->setContentsMargins(Metrics::margins(14, 12));
            layout->setSpacing(Metrics::s(7));
            return layout;
        }
        // Safety score ring (desktop audit Task 6): teal arc for the score with the number in the
        // middle; while a check runs, a short arc sweeps around (static when motion is off).
        class ScoreRing final : public QWidget
        {
        public:
            explicit ScoreRing(QWidget* parent)
                : QWidget(parent)
            {
                setObjectName(QStringLiteral("qaflRadarScoreRing"));
                setFixedSize(Metrics::s(56), Metrics::s(56));
                setFocusPolicy(Qt::NoFocus);
                m_spin.setInterval(16);
                QObject::connect(&m_spin, &QTimer::timeout, this, [this] {
                    m_angle = (m_angle + 6) % 360;
                    update();
                });
            }

            void setChecking()
            {
                m_checking = true;
                setAccessibleName(Text::tr("Checking"));
                if (Motion::enabled() && isVisible()) {
                    m_spin.start();
                }
                update();
            }

            void setScore(int score)
            {
                m_checking = false;
                m_spin.stop();
                m_score = qBound(0, score, 100);
                setAccessibleName(Text::tr("Safety score %1 out of 100").arg(m_score));
                update();
            }

            bool checking() const
            {
                return m_checking;
            }

            int score() const
            {
                return m_score;
            }

        protected:
            void showEvent(QShowEvent* event) override
            {
                QWidget::showEvent(event);
                if (m_checking && Motion::enabled()) {
                    m_spin.start();
                }
            }

            void hideEvent(QHideEvent* event) override
            {
                m_spin.stop();
                QWidget::hideEvent(event);
            }

            void paintEvent(QPaintEvent*) override
            {
                const auto colors = current();
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                const qreal stroke = Metrics::sf(5);
                const QRectF ring = QRectF(rect()).adjusted(stroke / 2 + 1, stroke / 2 + 1, -stroke / 2 - 1, -stroke / 2 - 1);
                painter.setPen(QPen(QColor(colors.borderSubtle), stroke));
                painter.drawEllipse(ring);
                painter.setPen(QPen(QColor(colors.accent), stroke, Qt::SolidLine, Qt::RoundCap));
                if (m_checking) {
                    painter.drawArc(ring, (90 - m_angle) * 16, -90 * 16);
                    return;
                }
                if (m_score > 0) {
                    painter.drawArc(ring, 90 * 16, -qRound(m_score * 3.6 * 16));
                }
                painter.setPen(QColor(colors.textPrimary));
                painter.setFont(Type::subtitle());
                // Digits read the same way in both directions.
                painter.drawText(rect(), Qt::AlignCenter | Qt::TextForceLeftToRight, QString::number(m_score));
            }

        private:
            QTimer m_spin;
            int m_angle = 0;
            int m_score = 100;
            bool m_checking = true;
        };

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
        auto* scoreRing = new ScoreRing(content);
        m_scoreRing = scoreRing;
        header->addWidget(scoreRing, 0, Qt::AlignVCenter);
        auto* words = new QVBoxLayout;
        words->setSpacing(Metrics::s(2));
        words->addWidget(label(content, Text::tr("Safety Check"), Type::title));
        auto* privacy = label(content,
                              Text::tr("Based on reused, weak and old passwords in this vault. Nothing leaves your device."),
                              Type::caption);
        privacy->setObjectName(QStringLiteral("qaflRadarPrivacy"));
        privacy->setProperty("qaflSecondary", true);
        privacy->setWordWrap(true);
        words->addWidget(privacy);
        m_summary = label(content, {}, Type::caption);
        m_summary->setObjectName(QStringLiteral("qaflRadarSummary"));
        m_summary->setProperty("qaflSecondary", true);
        words->addWidget(m_summary);
        header->addLayout(words, 1);
        m_recheck = button(content, Text::tr("Recheck"), "qaflRadarRecheck");
        m_recheck->setAccessibleName(m_recheck->text());
        m_recheck->setFlat(true);
        m_recheck->setFixedHeight(Metrics::s(32));
        m_recheck->setIconSize(Metrics::size(16, 16));
        m_recheck->setIcon(icons()->icon(QStringLiteral("refresh")));
        header->addWidget(m_recheck, 0, Qt::AlignTrailing | Qt::AlignVCenter);
        page->addLayout(header);

        m_cleanState = new QWidget(content);
        m_cleanState->setObjectName(QStringLiteral("qaflRadarCleanState"));
        auto* cleanLayout = new QVBoxLayout(m_cleanState);
        cleanLayout->setContentsMargins(Metrics::margins(16, 24));
        cleanLayout->setSpacing(Metrics::s(6));
        auto* cleanIcon = new QLabel(m_cleanState);
        const auto refreshCleanIcon = [cleanIcon] {
            cleanIcon->setPixmap(icons()
                                     ->icon(QStringLiteral("dialog-ok"), true, QColor(current().success))
                                     .pixmap(Metrics::size(36, 36), cleanIcon->devicePixelRatioF()));
        };
        refreshCleanIcon();
        cleanLayout->addWidget(cleanIcon, 0, Qt::AlignHCenter);
        auto* cleanTitle = label(m_cleanState, Text::tr("Everything looks good"), Type::subtitle);
        cleanTitle->setObjectName(QStringLiteral("qaflRadarCleanTitle"));
        cleanTitle->setAlignment(Qt::AlignCenter);
        cleanLayout->addWidget(cleanTitle);
        m_cleanTitle = cleanTitle;
        m_cleanIcon = cleanIcon;
        m_lastCheckedLabel = label(m_cleanState, {}, Type::caption);
        m_lastCheckedLabel->setObjectName(QStringLiteral("qaflRadarLastChecked"));
        m_lastCheckedLabel->setProperty("qaflSecondary", true);
        m_lastCheckedLabel->setAlignment(Qt::AlignCenter);
        cleanLayout->addWidget(m_lastCheckedLabel);
        m_cleanRecheck = button(m_cleanState, Text::tr("Recheck"), "qaflRadarCleanRecheck");
        m_cleanRecheck->setAccessibleName(m_cleanRecheck->text());
        m_cleanRecheck->setFlat(true);
        m_cleanRecheck->setFixedHeight(Metrics::s(32));
        m_cleanRecheck->setIconSize(Metrics::size(16, 16));
        m_cleanRecheck->setIcon(icons()->icon(QStringLiteral("refresh")));
        cleanLayout->addWidget(m_cleanRecheck, 0, Qt::AlignHCenter);
        page->addWidget(m_cleanState);

        const auto requestRecheck = [this] {
            if (m_analysis && m_loaded) {
                m_analysis->request(true);
                m_recheck->setEnabled(false);
                if (m_cleanRecheck) {
                    m_cleanRecheck->setEnabled(false);
                }
                m_summary->setText(Text::tr("Checking vault on this device…"));
                static_cast<ScoreRing*>(m_scoreRing)->setChecking();
            }
        };
        connect(m_recheck, &QPushButton::clicked, this, requestRecheck);
        connect(m_cleanRecheck, &QPushButton::clicked, this, requestRecheck);

        m_issues = new QWidget(content);
        m_split = new QBoxLayout(QBoxLayout::LeftToRight, m_issues);
        m_split->setContentsMargins(0, 0, 0, 0);
        m_split->setSpacing(Metrics::s(Metrics::Space3));
        auto* rail = new QWidget(m_issues);
        rail->setObjectName(QStringLiteral("qaflRadarCategories"));
        rail->setAccessibleName(Text::tr("Issue categories"));
        auto* railLayout = new QVBoxLayout(rail);
        railLayout->setContentsMargins(0, 0, 0, 0);
        railLayout->setSpacing(0);
        auto* categoryCard = new Surface(rail);
        categoryCard->setObjectName(QStringLiteral("qaflRadarCategoryCard"));
        m_categoryLayout = new QVBoxLayout(categoryCard);
        m_categoryLayout->setContentsMargins(0, 0, 0, 0);
        m_categoryLayout->setSpacing(0);
        for (std::size_t i = 0; i < Issues.size(); ++i) {
            auto* issue = new IssueButton(categoryCard, i);
            issue->setObjectName(QStringLiteral("qaflRadarCategory%1").arg(i));
            issue->installEventFilter(this);
            m_categoryLayout->addWidget(issue);
            m_categories[i] = issue;
            connect(issue, &QPushButton::clicked, this, [this, i] {
                selectCategory(static_cast<Category>(i));
                if (m_loaded && m_split->direction() == QBoxLayout::TopToBottom) {
                    m_scroll->ensureWidgetVisible(m_list->isVisible() ? static_cast<QWidget*>(m_list)
                                                                      : m_detailHeading);
                }
            });
        }
        m_passedRow = new PassedRowButton(categoryCard);
        m_passedRow->installEventFilter(this);
        m_categoryLayout->addWidget(m_passedRow);
        connect(m_passedRow, &QPushButton::clicked, this, [this] {
            m_zeroExpanded = !m_zeroExpanded;
            reorderCategories();
        });
        railLayout->addWidget(categoryCard);
        m_split->addWidget(rail, 1, Qt::AlignTop);
        auto* details = card(m_issues, "qaflRadarDetails");
        auto* detailSurface = details->parentWidget();
        m_detailHeading = label(detailSurface, {}, Type::sectionHeading);
        m_detailDescription = label(detailSurface, {}, Type::caption);
        m_detailDescription->setProperty("qaflSecondary", true);
        details->addWidget(m_detailHeading);
        details->addWidget(m_detailDescription);
        m_startUpdate = button(detailSurface, Text::tr("Start guided update"), "qaflRadarStartUpdate");
        m_startUpdate->setProperty("qaflPrimaryButton", true);
        m_startUpdate->setFixedHeight(Metrics::s(32));
        m_showItems = button(detailSurface, Text::tr("Show items"), "qaflRadarShowItems");
        m_showItems->setFixedHeight(Metrics::s(32));
        m_showItems->setAccessibleDescription(Text::tr("Show these items in the item list."));
        auto* detailActions = new QHBoxLayout;
        detailActions->setContentsMargins(0, 0, 0, 0);
        detailActions->setSpacing(Metrics::s(Metrics::Space2));
        detailActions->addWidget(m_startUpdate, 0);
        detailActions->addWidget(m_showItems, 0);
        detailActions->addStretch(1);
        details->addLayout(detailActions);
        connect(m_showItems, &QPushButton::clicked, this, [this] {
            if (m_loaded && !m_report.of(m_category).isEmpty()) {
                emit showItemsRequested(m_category);
            }
        });
        connect(m_startUpdate, &QPushButton::clicked, this, [this] {
            if (m_priorityEntry) {
                activateEntry(m_priorityEntry, true);
            }
        });
        auto* listCard = new Surface(detailSurface);
        listCard->setObjectName(QStringLiteral("qaflRadarItemsCard"));
        auto* listLayout = new QVBoxLayout(listCard);
        listLayout->setContentsMargins(0, 0, 0, 0);
        listLayout->setSpacing(0);
        m_list = new QListView(listCard);
        m_list->setObjectName(QStringLiteral("qaflRadarItems"));
        m_list->setAccessibleName(Text::tr("Affected items"));
        m_list->setAccessibleDescription(Text::tr("Use the arrow keys to move between items and actions. "
                                                  "Press Enter to open an item and Delete to ignore it."));
        m_list->setFrameShape(QFrame::NoFrame);
        m_list->setMinimumHeight(Metrics::s(290));
        m_list->setUniformItemSizes(false);
        m_list->setLayoutMode(QListView::Batched);
        m_list->setBatchSize(128);
        m_list->setResizeMode(QListView::Adjust);
        m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_list->setEditTriggers(QAbstractItemView::NoEditTriggers);
        m_list->viewport()->setMouseTracking(true);
        m_model = new DetailModel(m_list);
        m_list->setModel(m_model);
        auto* delegate = new DetailDelegate(m_list);
        m_list->setItemDelegate(delegate);
        m_list->installEventFilter(this);
        m_list->viewport()->installEventFilter(this);
        listLayout->addWidget(m_list);
        details->addWidget(listCard, 1);
        connect(m_list->selectionModel(), &QItemSelectionModel::currentChanged, this, [delegate] {
            delegate->m_action = 0;
        });
        m_split->addWidget(detailSurface, 1);
        page->addWidget(m_issues);

        auto* breach = card(content, "qaflWatchtowerBreachCard");
        auto* breachHeading = label(breach->parentWidget(), Text::tr("Check for leaked passwords"), Type::subtitle);
        breach->addWidget(breachHeading);
        // Plain words here; the technical detail (SHA-1 prefix, Have I Been Pwned) is in the
        // consent dialog that opens before anything is sent.
        auto* explain = label(breach->parentWidget(),
                              Text::tr("Compares your passwords with known data breaches. Only a short, anonymous "
                                       "piece of each password’s fingerprint leaves this device."));
        explain->setObjectName(QStringLiteral("qaflRadarBreachExplain"));
        explain->setWordWrap(true);
        explain->setProperty("qaflSecondary", true);
        breach->addWidget(explain);
        m_breachStatus = label(breach->parentWidget());
        m_breachStatus->setObjectName(QStringLiteral("qaflRadarBreachStatus"));
        breach->addWidget(m_breachStatus);
        m_breachButton = button(breach->parentWidget(), Text::tr("Check now…"), "qaflWatchtowerBreachButton");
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
            if (m_cleanRecheck) {
                m_cleanRecheck->setIcon(icons()->icon(QStringLiteral("refresh")));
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
        m_zeroExpanded = false;
        m_lastChecked = {};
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
        m_userSelected = false;
        m_zeroExpanded = false;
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
                QMetaObject::invokeMethod(
                    this,
                    [this, row = QPersistentModelIndex(index), entry = item.entry, action, ignored] {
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
                    },
                    Qt::QueuedConnection);
            };

            if (watched == m_list->viewport() && event->type() == QEvent::MouseMove) {
                const auto* mouse = static_cast<QMouseEvent*>(event);
                const auto index = m_list->indexAt(mouse->position().toPoint());
                if (delegate->m_hoverIndex != index) {
                    const auto previous = QModelIndex(delegate->m_hoverIndex);
                    delegate->m_hoverIndex = index;
                    if (previous.isValid()) {
                        m_list->viewport()->update(m_list->visualRect(previous));
                    }
                    if (index.isValid()) {
                        m_list->viewport()->update(m_list->visualRect(index));
                    }
                }
            } else if (watched == m_list->viewport() && event->type() == QEvent::Leave) {
                if (delegate->m_hoverIndex.isValid()) {
                    const auto previous = QModelIndex(delegate->m_hoverIndex);
                    delegate->m_hoverIndex = QModelIndex();
                    m_list->viewport()->update(m_list->visualRect(previous));
                }
            } else if (watched == m_list && (event->type() == QEvent::FocusIn || event->type() == QEvent::FocusOut)) {
                if (m_list->currentIndex().isValid()) {
                    m_list->viewport()->update(m_list->visualRect(m_list->currentIndex()));
                }
            } else if (watched == m_list->viewport()
                       && (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonRelease)) {
                const auto* mouse = static_cast<QMouseEvent*>(event);
                if (mouse->button() == Qt::LeftButton) {
                    const auto index = m_list->indexAt(mouse->position().toPoint());
                    const auto actions = m_model->actionsFor(m_model->itemAt(index));
                    const auto texts = m_model->data(index, DetailModel::ActionsRole).toStringList();
                    const auto bounds = DetailDelegate::actionRects(m_list->visualRect(index),
                                                                    m_list->layoutDirection(),
                                                                    texts);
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
                    if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) {
                        if (!key->isAutoRepeat()) {
                            dispatch(index, RowAction::Open);
                        }
                        return true;
                    }
                    if (key->key() == Qt::Key_Delete) {
                        if (!key->isAutoRepeat()
                            && actions.contains(RowAction::Ignore)) {
                            dispatch(index, RowAction::Ignore);
                        }
                        return true;
                    }
                    if (key->key() == Qt::Key_Space) {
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
            // Stacked, the protection buttons share one width instead of three ragged ones.
            const Qt::Alignment survivalAlignment =
                direction == QBoxLayout::TopToBottom ? Qt::Alignment() : Qt::Alignment(Qt::AlignLeading);
            for (int i = 0; i < m_survivalLayout->count(); ++i) {
                if (auto* action = m_survivalLayout->itemAt(i)->widget()) {
                    m_survivalLayout->setAlignment(action, survivalAlignment);
                }
            }
        }
        if (event->type() == QEvent::KeyPress && m_categoryLayout) {
            auto* watchedButton = qobject_cast<QAbstractButton*>(watched);
            const bool isCategoryRow =
                watchedButton && std::find(m_categories.cbegin(), m_categories.cend(), watchedButton) != m_categories.cend();
            const bool isPassedRow = watched == m_passedRow;
            if (isCategoryRow || isPassedRow) {
                const int key = static_cast<QKeyEvent*>(event)->key();
                if (key == Qt::Key_Up || key == Qt::Key_Down) {
                    QList<QWidget*> rows;
                    for (int i = 0; i < m_categoryLayout->count(); ++i) {
                        if (auto* row = m_categoryLayout->itemAt(i)->widget(); row && row->isVisible()) {
                            rows.append(row);
                        }
                    }
                    const int current = rows.indexOf(qobject_cast<QWidget*>(watched));
                    if (current >= 0 && !rows.isEmpty()) {
                        const int next = qBound(0, current + (key == Qt::Key_Up ? -1 : 1), rows.size() - 1);
                        rows.at(next)->setFocus(Qt::OtherFocusReason);
                        m_scroll->ensureWidgetVisible(rows.at(next));
                    }
                    return true;
                }
                if (key == Qt::Key_Return || key == Qt::Key_Enter) {
                    watchedButton->click();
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
        m_lastChecked = QDateTime::currentDateTime();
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
        if (m_list) {
            if (auto* delegate = static_cast<DetailDelegate*>(m_list->itemDelegate())) {
                delegate->m_action = 0;
            }
        }
        if (m_loaded && m_list->isVisible() && m_list->currentIndex().isValid()) {
            m_list->setFocus();
        } else if (m_issues->isVisible()) {
            categoryFocus()->setFocus();
        } else if (m_cleanRecheck && m_cleanRecheck->isVisible() && m_cleanRecheck->isEnabled()) {
            m_cleanRecheck->setFocus();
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
        if (m_loaded && m_report.count(category) == 0) {
            m_zeroExpanded = true;
        }
        reorderCategories();
        populateDetails();
    }

    void Widget::populate()
    {
        if (!m_userSelected) {
            for (std::size_t i = 0; i < Issues.size(); ++i) {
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
            const QString accessible = Text::tr("%1 · %2").arg(Text::tr(Issues[i].title), formatNumber(count));
            issue->setText(accessible);
            issue->setAccessibleName(accessible);
            issue->setChecked(m_loaded && category == m_category);
            if (i < indexOf(Category::Expired)) {
                issue->setAccessibleDescription(Text::tr("Fix first"));
            } else if (i < indexOf(Category::Upgrades)) {
                issue->setAccessibleDescription(Text::tr("Soon"));
            } else {
                issue->setAccessibleDescription(Text::tr("Suggestions"));
            }
        }
        const bool clean =
            m_loaded && std::all_of(m_report.items.cbegin(), m_report.items.cend(), [](const auto& items) {
                return items.isEmpty();
            });
        const bool running = m_analysis && m_analysis->isRunning();
        m_recheck->setEnabled(m_loaded && !running);
        if (m_cleanRecheck) {
            m_cleanRecheck->setEnabled(m_loaded && !running);
        }
        m_recheck->setVisible(!clean);
        int attentionCount = 0;
        {
            QSet<const Entry*> affected;
            for (std::size_t i = 0; i < indexOf(Category::Ignored); ++i) {
                for (const auto& item : std::as_const(m_report.items[i])) {
                    if (item.entry) {
                        affected.insert(item.entry.data());
                    }
                }
            }
            attentionCount = static_cast<int>(affected.size());
            if (attentionCount == 0) {
                attentionCount = m_report.count(Category::Ignored);
            }
        }
        // Lead with the same number as the sidebar badge and Home (weak or reused passwords),
        // then the other findings, so the three places never seem to disagree.
        const int worth = qMin(m_report.uniqueAttention, attentionCount);
        const int review = attentionCount - worth;
        QString summary;
        if (worth > 0) {
            summary = attentionText(worth);
            if (review > 0) {
                summary += QStringLiteral(" \u00b7 ") + Text::tr("%n more to review", nullptr, review);
            }
        } else {
            summary = Text::tr("%n item(s) to review", nullptr, attentionCount);
        }
        if (auto* ring = static_cast<ScoreRing*>(m_scoreRing)) {
            if (!m_loaded || running) {
                ring->setChecking();
            } else {
                ring->setScore(m_report.score);
            }
        }
        m_summary->setText(!m_loaded || running ? Text::tr("Checking vault on this device…")
                           : clean              ? Text::tr("Everything looks good")
                                                : summary);
        // With no passwords there is nothing to judge yet, so the page says so instead of a green tick.
        const bool nothingToCheck = clean && m_report.eligible == 0;
        if (m_cleanTitle) {
            m_cleanTitle->setText(nothingToCheck ? Text::tr("Nothing to check yet. Add a login and Safety Check will look at it.")
                                                 : Text::tr("Everything looks good"));
            m_cleanTitle->setWordWrap(true);
        }
        if (m_cleanIcon) {
            m_cleanIcon->setVisible(!nothingToCheck);
        }
        if (m_cleanRecheck) {
            m_cleanRecheck->setVisible(!nothingToCheck);
        }
        if (m_lastCheckedLabel) {
            m_lastCheckedLabel->setVisible(!nothingToCheck);
        }
        m_cleanState->setVisible(clean);
        // The clean state already says "Everything looks good" in the middle of the page.
        m_summary->setVisible(!clean);
        if (clean && m_lastCheckedLabel) {
            m_lastCheckedLabel->setText(m_lastChecked.isValid()
                                            ? Text::tr("Last checked %1").arg(relativeCheckedText(m_lastChecked))
                                            : QString());
        }
        if (m_loaded || !m_analysis) {
            m_issues->setVisible(!clean);
        }
        reorderCategories();
        populateDetails();
    }

    void Widget::reorderCategories()
    {
        if (!m_categoryLayout || !m_passedRow) {
            return;
        }
        QList<std::size_t> nonzero;
        QList<std::size_t> zero;
        for (std::size_t i = 0; i < Issues.size(); ++i) {
            const int count = m_loaded ? m_report.count(static_cast<Category>(i)) : 0;
            (count > 0 ? nonzero : zero).append(i);
        }
        for (auto* row : m_categories) {
            m_categoryLayout->removeWidget(row);
        }
        m_categoryLayout->removeWidget(m_passedRow);

        QList<QWidget*> visible;
        for (const std::size_t i : nonzero) {
            auto* row = m_categories[i];
            row->setVisible(m_loaded);
            m_categoryLayout->addWidget(row);
            if (m_loaded) {
                visible.append(row);
            }
        }
        if (m_loaded && !zero.isEmpty()) {
            const int zeroCount = static_cast<int>(zero.size());
            static_cast<PassedRowButton*>(m_passedRow)
                ->setPassedText(Text::tr("%n more checks passed", nullptr, zeroCount));
            static_cast<PassedRowButton*>(m_passedRow)->setExpanded(m_zeroExpanded);
            m_passedRow->setVisible(true);
            m_categoryLayout->addWidget(m_passedRow);
            visible.append(m_passedRow);
        } else {
            m_passedRow->setVisible(false);
        }
        for (const std::size_t i : zero) {
            auto* row = m_categories[i];
            const bool show = m_loaded && m_zeroExpanded;
            row->setVisible(show);
            m_categoryLayout->addWidget(row);
            if (show) {
                visible.append(row);
            }
        }
        for (auto* row : m_categories) {
            static_cast<IssueButton*>(row)->setShowSeparator(visible.contains(row) && row != visible.last());
        }
        static_cast<PassedRowButton*>(m_passedRow)
            ->setShowSeparator(visible.contains(m_passedRow) && m_passedRow != visible.last());
    }

    void Widget::updateDetailAction()
    {
        m_priorityEntry.clear();
        bool show = false;
        if (m_loaded && canGuide(m_category)) {
            const auto& items = m_report.of(m_category);
            if (!items.isEmpty()) {
                int index = 0;
                if (m_category == Category::Reused) {
                    index = qBound(0, m_report.priorityReuseIndex, items.size() - 1);
                }
                m_priorityEntry = items.at(index).entry;
                show = !m_priorityEntry.isNull();
            }
        }
        m_startUpdate->setVisible(show);
        m_startUpdate->setEnabled(show);
        if (m_showItems) {
            const bool hasItems = m_loaded && m_category != Category::Ignored && !m_report.of(m_category).isEmpty();
            m_showItems->setVisible(hasItems);
            m_showItems->setEnabled(hasItems);
        }
    }

    void Widget::populateDetails()
    {
        m_model->setDetails(m_loaded ? &m_report : nullptr, m_category, m_database);
        const bool hasRows = m_loaded && m_model->rowCount() > 0;
        m_list->setVisible(hasRows);
        if (auto* listCard = m_list->parentWidget()) {
            listCard->setVisible(hasRows);
        }
        m_list->verticalScrollBar()->setValue(0);
        m_detailHeading->setVisible(m_loaded);
        m_detailDescription->setVisible(m_loaded);
        const auto& issue = Issues[indexOf(m_category)];
        m_detailHeading->setText(m_loaded ? Text::tr(issue.title) : QString());
        QStringList tooltip;
        if (m_loaded) {
            tooltip << Text::tr(issue.description) << Text::tr(issue.consequence);
            for (const auto* step : issue.steps) {
                tooltip << Text::tr(step);
            }
            if (m_category == Category::Upgrades) {
                tooltip << Text::tr("Directory data from 2FA Directory and the FIDO Alliance.");
            }
            if (m_model->rowCount() == 0) {
                tooltip << (m_category == Category::Breached
                                ? Text::tr("Breach results appear here after you run the optional check.")
                                : Text::tr("No affected items."));
            }
        }
        m_detailDescription->setText(m_loaded ? Text::tr(issue.description) : QString());
        m_detailDescription->setToolTip(tooltip.join(u' '));
        updateDetailAction();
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
        return Text::tr(Issues[static_cast<std::size_t>(index)].title);
    }

    QList<Entry*> listEntries(const Database* database, const QString& query)
    {
        QList<Entry*> entries;
        if (!isListQuery(query)) {
            return entries;
        }
        const auto* report = Analysis::cachedReport(database);
        if (!report) {
            return entries;
        }
        const int index = QStringView(query).mid(ListQueryPrefix.size()).toInt();
        QSet<const Entry*> seen;
        for (const auto& item : report->of(static_cast<Category>(index))) {
            Entry* entry = item.entry.data();
            if (entry && !seen.contains(entry)) {
                seen.insert(entry);
                entries.append(entry);
            }
        }
        return entries;
    }
} // namespace Qafl::Watchtower
