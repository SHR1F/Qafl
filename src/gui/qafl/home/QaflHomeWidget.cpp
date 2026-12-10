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

#include "gui/qafl/home/QaflHome.h"
#include "gui/qafl/home/QaflHome_p.h"
#include "gui/styles/qafl/QaflMetrics.h"

#include "gui/styles/qafl/QaflIcons.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/qafl/shell/QaflLayout.h"
#include "gui/qafl/onboarding/QaflOnboarding.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflTrace.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/qafl/shell/QaflShell.h"
#include "gui/styles/qafl/QaflType.h"
#include "gui/qafl/safety/QaflWatchtower.h"
#include "core/Clock.h"
#include "core/Config.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/EntryAttributes.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "gui/DatabaseWidget.h"
#include "gui/Icons.h"

#include <QAbstractButton>
#include <QAction>
#include <QCoreApplication>
#include <QDateTime>
#include <QEvent>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRadialGradient>
#include <QRegion>
#include <QScrollArea>
#include <QStyle>
#include <QTextLayout>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <array>

namespace Qafl::Home
{
    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::Home)
        };
    }

    // ---------------------------------------------------------------------------------------------------------------
    // Home Widget

    Widget::Widget(DatabaseWidget* database, QWidget* parent)
        : QWidget(parent)
        , m_database(database)
    {
        const Qafl::Trace::Scope trace("cold-home-widget");
        setObjectName(QStringLiteral("qaflHomePage"));
        setAccessibleName(Text::tr("Home"));
        setAutoFillBackground(true);

        auto* rootLayout = new QVBoxLayout(this);
        rootLayout->setContentsMargins(0, 0, 0, 0);
        rootLayout->setSpacing(0);

        m_scroll = new QScrollArea(this);
        m_scroll->setObjectName(QStringLiteral("qaflHomeScroll"));
        m_scroll->setFrameShape(QFrame::NoFrame);
        m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_scroll->setWidgetResizable(true);
        m_scroll->setFocusPolicy(Qt::NoFocus);

        m_body = new QWidget(m_scroll);
        m_body->setObjectName(QStringLiteral("qaflHomeBody"));
        m_body->setAutoFillBackground(true);
        m_scroll->setWidget(m_body);
        rootLayout->addWidget(m_scroll);

        auto* bodyLayout = new QHBoxLayout(m_body);
        bodyLayout->setContentsMargins(Metrics::s(28), Metrics::s(20), Metrics::s(28), Metrics::s(28));
        bodyLayout->setSpacing(0);
        bodyLayout->addStretch(1);

        m_column = new QWidget(m_body);
        m_column->setObjectName(QStringLiteral("qaflHomeColumn"));
        m_column->setMaximumWidth(Metrics::s(MaxColumnWidth));
        m_column->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        bodyLayout->addWidget(m_column, 100);
        bodyLayout->addStretch(1);

        auto* col = new QVBoxLayout(m_column);
        col->setContentsMargins(0, 0, 0, 0);
        col->setSpacing(Metrics::s(Metrics::Space8));

        // 1. Greeting header with trailing-corner mashrabiya lattice L1.
        m_greetingHeader = new GreetingHeader(m_column);
        col->addWidget(m_greetingHeader);

        // 2. One-time name prompt: one quiet line under the greeting (stored only in
        // QaflSettings, never in the vault). "Add your name" swaps the line for an
        // inline field with Save; Enter saves and Esc cancels back to the line.
        m_nameCard = new QWidget(m_column);
        m_nameCard->setObjectName(QStringLiteral("qaflHomeNameCard"));
        auto* nameLayout = new QVBoxLayout(m_nameCard);
        nameLayout->setContentsMargins(0, 0, 0, 0);
        nameLayout->setSpacing(Metrics::s(Metrics::Space2));

        m_nameLinkRow = new QWidget(m_nameCard);
        m_nameLinkRow->setObjectName(QStringLiteral("qaflHomeNameLinkRow"));
        auto* nameLinkLayout = new QHBoxLayout(m_nameLinkRow);
        nameLinkLayout->setContentsMargins(0, 0, 0, 0);
        nameLinkLayout->setSpacing(Metrics::s(Metrics::Space2));

        m_nameAdd = new HomeLinkButton(m_nameLinkRow);
        m_nameAdd->setObjectName(QStringLiteral("qaflHomeNameAdd"));
        m_nameAdd->setAutoDefault(false);
        m_nameAdd->setFocusPolicy(Qt::StrongFocus);
        m_nameAdd->setCursor(Qt::PointingHandCursor);
        Type::apply(m_nameAdd, Type::controlLabelRegular);

        auto* nameDot = new QLabel(QStringLiteral("\u00b7"), m_nameLinkRow);
        nameDot->setObjectName(QStringLiteral("qaflHomeNameDot"));
        nameDot->setTextFormat(Qt::PlainText);
        nameDot->setProperty("qaflSecondary", true);
        Type::apply(nameDot, Type::body);

        m_nameDismiss = new HomeLinkButton(m_nameLinkRow);
        m_nameDismiss->setObjectName(QStringLiteral("qaflHomeNameDismiss"));
        m_nameDismiss->setAutoDefault(false);
        m_nameDismiss->setFocusPolicy(Qt::StrongFocus);
        m_nameDismiss->setCursor(Qt::PointingHandCursor);
        Type::apply(m_nameDismiss, Type::controlLabelRegular);

        nameLinkLayout->addWidget(m_nameAdd, 0, Qt::AlignVCenter);
        nameLinkLayout->addWidget(nameDot, 0, Qt::AlignVCenter);
        nameLinkLayout->addWidget(m_nameDismiss, 0, Qt::AlignVCenter);
        nameLinkLayout->addStretch(1);
        nameLayout->addWidget(m_nameLinkRow);

        m_nameEditRow = new QWidget(m_nameCard);
        m_nameEditRow->setObjectName(QStringLiteral("qaflHomeNameEditRow"));
        auto* nameInputRow = new QHBoxLayout(m_nameEditRow);
        nameInputRow->setContentsMargins(0, 0, 0, 0);
        nameInputRow->setSpacing(Metrics::s(Metrics::Space2));

        m_nameEdit = new QLineEdit(m_nameEditRow);
        m_nameEdit->setObjectName(QStringLiteral("qaflHomeNameEdit"));
        m_nameEdit->setFixedHeight(Metrics::s(34));
        m_nameEdit->setMaximumWidth(Metrics::s(320));
        m_nameEdit->setMaxLength(64);

        m_nameSave = new HomePushButton(m_nameEditRow);
        m_nameSave->setObjectName(QStringLiteral("qaflHomeNameSave"));
        m_nameSave->setProperty("qaflPrimaryButton", true);
        m_nameSave->setAutoDefault(false);
        m_nameSave->setDefault(false);
        m_nameSave->setFocusPolicy(Qt::StrongFocus);
        m_nameSave->setFixedHeight(Metrics::s(34));
        m_nameSave->setEnabled(false);
        Type::apply(m_nameSave, Type::controlLabel);

        nameInputRow->addWidget(m_nameEdit, 0);
        nameInputRow->addWidget(m_nameSave, 0);
        nameInputRow->addStretch(1);
        nameLayout->addWidget(m_nameEditRow);
        col->addWidget(m_nameCard);

        connect(m_nameAdd, &QPushButton::clicked, this, [this] {
            m_nameEditing = true;
            const QString stored = Settings::homeUserName();
            if (m_nameEdit->text().trimmed().isEmpty() && !stored.isEmpty()) {
                m_nameEdit->setText(stored);
                m_nameEdit->selectAll();
            }
            refreshNamePromptRows();
            m_nameEdit->setFocus(Qt::TabFocusReason);
        });
        connect(m_nameEdit, &QLineEdit::textChanged, this, [this](const QString& value) {
            m_nameSave->setEnabled(!value.trimmed().isEmpty());
        });
        connect(m_nameEdit, &QLineEdit::returnPressed, this, [this] {
            if (m_nameSave->isEnabled()) {
                saveName();
            }
        });
        connect(m_nameSave, &QPushButton::clicked, this, &Widget::saveName);
        connect(m_nameDismiss, &QPushButton::clicked, this, &Widget::dismissName);

        // 3. Needs-attention card: heading plus trailing link, a muted count summary
        // kept for automation, and up to MaxAttentionRows clickable issue rows
        // (rebuilt by rebuildAttentionRows from the deferred Watchtower result and
        // the backup/auto-lock settings). Hidden entirely when nothing needs
        // attention; the quiet all-good line below takes its place then.
        m_safetyCard = new CardFrame(m_column);
        m_safetyCard->setObjectName(QStringLiteral("qaflHomeSafetyCard"));
        auto* safetyLayout = new QVBoxLayout(m_safetyCard);
        safetyLayout->setContentsMargins(Metrics::margins(16, 12));
        safetyLayout->setSpacing(Metrics::s(Metrics::Space1));

        auto* safetyHeader = new QHBoxLayout;
        safetyHeader->setContentsMargins(0, 0, 0, 0);
        safetyHeader->setSpacing(Metrics::s(Metrics::Space2));
        m_safetyHeading = new QLabel(m_safetyCard);
        m_safetyHeading->setObjectName(QStringLiteral("qaflHomeSafetyHeading"));
        m_safetyHeading->setTextFormat(Qt::PlainText);
        m_safetyHeading->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
        Type::apply(m_safetyHeading, Type::captionStrong);

        m_openSafetyButton = new HomeLinkButton(m_safetyCard);
        m_openSafetyButton->setObjectName(QStringLiteral("qaflHomeOpenSafety"));
        m_openSafetyButton->setAutoDefault(false);
        m_openSafetyButton->setDefault(false);
        m_openSafetyButton->setFocusPolicy(Qt::StrongFocus);
        m_openSafetyButton->setCursor(Qt::PointingHandCursor);
        Type::apply(m_openSafetyButton, Type::controlLabelRegular);

        safetyHeader->addWidget(m_safetyHeading, 0, Qt::AlignVCenter);
        safetyHeader->addStretch(1);
        safetyHeader->addWidget(m_openSafetyButton, 0, Qt::AlignVCenter);
        safetyLayout->addLayout(safetyHeader);

        m_safetySummary = new QLabel(m_safetyCard);
        m_safetySummary->setObjectName(QStringLiteral("qaflHomeSafetySummary"));
        m_safetySummary->setTextFormat(Qt::PlainText);
        m_safetySummary->setWordWrap(true);
        m_safetySummary->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
        m_safetySummary->setProperty("qaflSecondary", true);
        Type::apply(m_safetySummary, Type::body);
        safetyLayout->addWidget(m_safetySummary);

        m_attentionHost = new QWidget(m_safetyCard);
        m_attentionHost->setObjectName(QStringLiteral("qaflHomeAttentionList"));
        m_attentionLayout = new QVBoxLayout(m_attentionHost);
        m_attentionLayout->setContentsMargins(0, 0, 0, 0);
        m_attentionLayout->setSpacing(0);

        m_checkingRow = new QLabel(m_attentionHost);
        m_checkingRow->setObjectName(QStringLiteral("qaflHomeCheckingRow"));
        m_checkingRow->setTextFormat(Qt::PlainText);
        m_checkingRow->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
        m_checkingRow->setProperty("qaflSecondary", true);
        m_checkingRow->setFixedHeight(Metrics::s(AttentionRowHeight));
        Type::apply(m_checkingRow, Type::body);
        m_attentionLayout->addWidget(m_checkingRow);
        safetyLayout->addWidget(m_attentionHost);
        col->addWidget(m_safetyCard);
        connect(m_openSafetyButton, &QPushButton::clicked, this, &Widget::safetyCheckRequested);

        m_allGoodRow = new QWidget(m_column);
        m_allGoodRow->setObjectName(QStringLiteral("qaflHomeAllGood"));
        auto* allGoodLayout = new QHBoxLayout(m_allGoodRow);
        allGoodLayout->setContentsMargins(0, 0, 0, 0);
        allGoodLayout->setSpacing(Metrics::s(Metrics::Space2));
        m_allGoodIcon = new QLabel(m_allGoodRow);
        m_allGoodIcon->setObjectName(QStringLiteral("qaflHomeAllGoodIcon"));
        const int allGoodIconSide = Metrics::s(18);
        m_allGoodIcon->setFixedSize(Metrics::size(18, 18));
        Q_UNUSED(allGoodIconSide);
        m_allGoodIcon->setPixmap(
            icons()->icon(QStringLiteral("dialog-ok"), true, QColor(current().healthOk)).pixmap(QSize(allGoodIconSide, allGoodIconSide)));
        m_allGoodLabel = new QLabel(m_allGoodRow);
        m_allGoodLabel->setObjectName(QStringLiteral("qaflHomeAllGoodLabel"));
        m_allGoodLabel->setTextFormat(Qt::PlainText);
        m_allGoodLabel->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
        m_allGoodLabel->setProperty("qaflSecondary", true);
        Type::apply(m_allGoodLabel, Type::body);
        allGoodLayout->addWidget(m_allGoodIcon, 0, Qt::AlignVCenter);
        allGoodLayout->addWidget(m_allGoodLabel, 0, Qt::AlignVCenter);
        allGoodLayout->addStretch(1);
        col->addWidget(m_allGoodRow);

        // 4. Recently used section: a one-column list in a card with hairline
        // separators, at most MaxRecentItems rows plus a "Show all" link.
        auto* recentSection = new QWidget(m_column);
        recentSection->setObjectName(QStringLiteral("qaflHomeRecentSection"));
        auto* recentSectionLayout = new QVBoxLayout(recentSection);
        recentSectionLayout->setContentsMargins(0, 0, 0, 0);
        recentSectionLayout->setSpacing(Metrics::s(Metrics::Space2));

        m_recentHeading = new QLabel(recentSection);
        m_recentHeading->setObjectName(QStringLiteral("qaflHomeRecentHeading"));
        m_recentHeading->setTextFormat(Qt::PlainText);
        m_recentHeading->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
        Type::apply(m_recentHeading, Type::captionStrong);
        recentSectionLayout->addWidget(m_recentHeading);

        m_recentListHost = new CardFrame(recentSection);
        m_recentListHost->setObjectName(QStringLiteral("qaflHomeRecentCard"));
        m_recentLayout = new QVBoxLayout(m_recentListHost);
        m_recentLayout->setContentsMargins(0, 0, 0, 0);
        m_recentLayout->setSpacing(0);
        recentSectionLayout->addWidget(m_recentListHost);

        m_recentShowAll = new HomeLinkButton(recentSection);
        m_recentShowAll->setObjectName(QStringLiteral("qaflHomeRecentShowAll"));
        m_recentShowAll->setAutoDefault(false);
        m_recentShowAll->setDefault(false);
        m_recentShowAll->setFocusPolicy(Qt::StrongFocus);
        m_recentShowAll->setCursor(Qt::PointingHandCursor);
        Type::apply(m_recentShowAll, Type::controlLabelRegular);
        recentSectionLayout->addWidget(m_recentShowAll, 0, Qt::AlignLeading);
        connect(m_recentShowAll, &QPushButton::clicked, this, [this] {
            m_showAllRecent = true;
            rebuildRecentRows();
        });

        m_recentEmpty = new QLabel(recentSection);
        m_recentEmpty->setObjectName(QStringLiteral("qaflHomeRecentEmpty"));
        m_recentEmpty->setTextFormat(Qt::PlainText);
        m_recentEmpty->setWordWrap(true);
        m_recentEmpty->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
        m_recentEmpty->setProperty("qaflSecondary", true);
        Type::apply(m_recentEmpty, Type::body);
        recentSectionLayout->addWidget(m_recentEmpty);
        col->addWidget(recentSection);

        // 5. Favorites section: same one-column list, hidden entirely when empty.
        m_favoritesSection = new QWidget(m_column);
        m_favoritesSection->setObjectName(QStringLiteral("qaflHomeFavoritesSection"));
        auto* favoritesSectionLayout = new QVBoxLayout(m_favoritesSection);
        favoritesSectionLayout->setContentsMargins(0, 0, 0, 0);
        favoritesSectionLayout->setSpacing(Metrics::s(Metrics::Space2));

        m_favoritesHeading = new QLabel(m_favoritesSection);
        m_favoritesHeading->setObjectName(QStringLiteral("qaflHomeFavoritesHeading"));
        m_favoritesHeading->setTextFormat(Qt::PlainText);
        m_favoritesHeading->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
        Type::apply(m_favoritesHeading, Type::captionStrong);
        favoritesSectionLayout->addWidget(m_favoritesHeading);

        m_favoritesListHost = new CardFrame(m_favoritesSection);
        m_favoritesListHost->setObjectName(QStringLiteral("qaflHomeFavoritesList"));
        m_favoritesLayout = new QVBoxLayout(m_favoritesListHost);
        m_favoritesLayout->setContentsMargins(0, 0, 0, 0);
        m_favoritesLayout->setSpacing(0);
        favoritesSectionLayout->addWidget(m_favoritesListHost);
        col->addWidget(m_favoritesSection);

        auto* quickSection = new QWidget(m_column);
        auto* quickLayout = new QVBoxLayout(quickSection);
        quickLayout->setContentsMargins(0, Metrics::s(Metrics::Space1), 0, 0);
        quickLayout->setSpacing(Metrics::s(Metrics::Space2));
        m_quickHeading = new QLabel(quickSection);
        m_quickHeading->setObjectName(QStringLiteral("qaflHomeQuickHeading"));
        Type::apply(m_quickHeading, Type::captionStrong);
        quickLayout->addWidget(m_quickHeading);
        m_quickGrid = new QGridLayout;
        m_quickGrid->setSpacing(Metrics::s(FavoriteGap));
        quickLayout->addLayout(m_quickGrid);
        col->addWidget(quickSection);

        for (const auto& quick : QuickActions) {
            auto* tile = new QToolButton(quickSection);
            tile->setObjectName(QLatin1String(quick.objectName));
            tile->setProperty("qaflHomeQuickAction", true);
            tile->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
            tile->setIconSize(Metrics::size(20, 20));
            tile->setMinimumHeight(Metrics::s(64));
            tile->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            tile->setFocusPolicy(Qt::StrongFocus);
            Type::apply(tile, Type::controlLabelRegular);
            tile->installEventFilter(this);
            m_quickButtons.append(tile);

            auto* action = window()->findChild<QAction*>(QLatin1String(quick.command));
            tile->setEnabled(action && action->isEnabled());
            if (action) {
                connect(action, &QAction::changed, tile, [tile, action] { tile->setEnabled(action->isEnabled()); });
                connect(tile, &QToolButton::clicked, action, &QAction::trigger);
            }
        }
        col->addStretch(1);

        for (QWidget* w : {static_cast<QWidget*>(m_nameAdd),
                           static_cast<QWidget*>(m_nameEdit),
                           static_cast<QWidget*>(m_nameSave),
                           static_cast<QWidget*>(m_nameDismiss),
                           static_cast<QWidget*>(m_openSafetyButton),
                           static_cast<QWidget*>(m_recentShowAll)}) {
            w->installEventFilter(this);
        }

        // Debounced refresh on database modifications (only while Home is visible).
        m_refreshTimer.setSingleShot(true);
        m_refreshTimer.setInterval(RefreshDebounceMs);
        connect(&m_refreshTimer, &QTimer::timeout, this, &Widget::refresh);

        // Deferred / 500 ms debounced Watchtower analysis (never runs synchronously on unlock).
        m_safetyTimer.setSingleShot(true);
        connect(&m_safetyTimer, &QTimer::timeout, this, &Widget::ensureSafetyAnalysis);

        if (m_database) {
            connect(m_database, &DatabaseWidget::databaseModified, this, &Widget::scheduleRefresh);
            connect(m_database, &DatabaseWidget::databaseReplaced, this, &Widget::onDatabaseReplaced);
            connect(m_database, &DatabaseWidget::databaseLocked, this, &Widget::clear);
        }
        connect(&Settings::changes(), &Settings::Changes::homeNameChanged, this, &Widget::refreshGreetingAndPrompt);
        connect(&Settings::changes(), &Settings::Changes::letterTilesChanged, this, &Widget::scheduleRefresh);
        connect(&Settings::changes(), &Settings::Changes::databaseIconsChanged, this, &Widget::scheduleRefresh);
        connect(config(), &Config::changed, this, [this](Config::ConfigKey key) {
            if (key == Config::BackupBeforeSave || key == Config::Security_LockDatabaseIdle
                || key == Config::Security_LockDatabaseIdleSeconds) {
                refreshAttention();
            } else if (key == Config::GUI_HideUsernames) {
                scheduleRefresh();
            }
        });

        refreshStaticText();
        refreshGreetingAndPrompt();
        refreshAttention();
        refreshSafetyDisplay();
        refreshTheme();
        installThemeRefresh(this, [this] { refreshTheme(); });
    }

    Widget::~Widget() = default;

    void Widget::refresh()
    {
        m_refreshTimer.stop();
        m_dirty = false;
        refreshGreetingAndPrompt();
        refreshAttention();
        rebuildRecentRows();
        rebuildFavoriteRows();
    }

    void Widget::clear()
    {
        m_refreshTimer.stop();
        m_dirty = true;
        m_showAllRecent = false;
        clearSafetyAnalysis();

        for (auto* row : m_recentRows) {
            m_recentLayout->removeWidget(row);
            delete row;
        }
        m_recentRows.clear();
        m_recentTotal = 0;
        m_recentListHost->hide();
        m_recentShowAll->hide();
        m_recentEmpty->show();

        for (auto* row : m_favoriteRows) {
            m_favoritesLayout->removeWidget(row);
            delete row;
        }
        m_favoriteRows.clear();
        m_favoritesListHost->hide();
        m_favoritesSection->hide();
    }

    void Widget::collectFocusOrder(QList<QWidget*>& sequence) const
    {
        const auto addIfFocusable = [&sequence](QWidget* widget) {
            if (widget && !widget->isHidden() && widget->isEnabled()) {
                sequence.append(widget);
            }
        };
        if (m_nameCard && m_nameCard->isVisible()) {
            if (m_nameEditing) {
                addIfFocusable(m_nameEdit);
                addIfFocusable(m_nameSave);
            } else {
                addIfFocusable(m_nameAdd);
                addIfFocusable(m_nameDismiss);
            }
        }
        if (m_safetyCard && m_safetyCard->isVisible()) {
            addIfFocusable(m_openSafetyButton);
            for (auto* row : m_attentionRows) {
                addIfFocusable(row);
            }
        }
        for (const auto* row : m_recentRows) {
            addIfFocusable(row->itemButton());
        }
        addIfFocusable(m_recentShowAll);
        for (const auto* row : m_favoriteRows) {
            addIfFocusable(row->itemButton());
        }
        for (auto* tile : m_quickButtons) {
            addIfFocusable(tile);
        }
    }

    void Widget::showEvent(QShowEvent* event)
    {
        QWidget::showEvent(event);
        refreshGreetingAndPrompt();
        refreshAttention();
        if (m_dirty) {
            refresh();
        }
        relayoutQuickActions();
        ensureSafetyAnalysis();
    }

    void Widget::hideEvent(QHideEvent* event)
    {
        QWidget::hideEvent(event);
        m_refreshTimer.stop();
        m_safetyTimer.stop();
    }

    void Widget::resizeEvent(QResizeEvent* event)
    {
        QWidget::resizeEvent(event);
        relayoutQuickActions();
    }

    void Widget::changeEvent(QEvent* event)
    {
        QWidget::changeEvent(event);
        switch (event->type()) {
        case QEvent::StyleChange:
        case QEvent::ThemeChange:
            refreshTheme();
            break;
        case QEvent::LanguageChange:
            refreshStaticText();
            refreshGreetingAndPrompt();
            refreshAttention();
            refreshSafetyDisplay();
            if (!m_dirty) {
                for (auto* row : m_recentRows) {
                    row->refresh();
                }
                for (auto* row : m_favoriteRows) {
                    row->refresh();
                }
            }
            break;
        case QEvent::LayoutDirectionChange:
            update();
            break;
        case QEvent::FontChange:
            relayoutQuickActions();
            break;
        default:
            break;
        }
    }

    bool Widget::eventFilter(QObject* watched, QEvent* event)
    {
        if (event->type() == QEvent::FocusIn && m_scroll) {
            if (auto* child = qobject_cast<QWidget*>(watched)) {
                m_scroll->ensureWidgetVisible(child, 16, 24);
            }
        }
        if (watched == m_nameEdit && event->type() == QEvent::KeyPress) {
            auto* key = static_cast<QKeyEvent*>(event);
            if (key->key() == Qt::Key_Escape && !key->isAutoRepeat()) {
                cancelNameEdit();
                return true;
            }
        }
        if (event->type() == QEvent::KeyPress) {
            auto* tile = qobject_cast<QToolButton*>(watched);
            const auto* key = static_cast<QKeyEvent*>(event);
            if (tile && (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter)) {
                if (!key->isAutoRepeat()) {
                    tile->click();
                }
                return true;
            }
        }
        return QWidget::eventFilter(watched, event);
    }

    void Widget::scheduleRefresh()
    {
        m_dirty = true;
        if (isVisible()) {
            m_refreshTimer.start();
        }
    }

    void Widget::onDatabaseReplaced()
    {
        clearSafetyAnalysis();
        scheduleRefresh();
        if (isVisible()) {
            m_safetyTimer.start(0);
        }
    }

    void Widget::clearSafetyAnalysis()
    {
        m_safetyTimer.stop();
        if (m_analysis) {
            disconnect(m_analysis, nullptr, this, nullptr);
            m_analysis->clear();
            m_analysis.clear();
        }
        m_hasSafetyResult = false;
        m_attention = 0;
        m_passwordAttention = 0;
        m_upgradeSuggestions = 0;
        m_upgradeSuggestions = 0;
        refreshSafetyDisplay();
    }

    void Widget::ensureSafetyAnalysis()
    {
        if (!isVisible() || !m_database || m_database->isLocked()) {
            return;
        }
        const auto database = m_database->database();
        if (!database || !database->rootGroup()) {
            clearSafetyAnalysis();
            return;
        }
        auto* analysis = Watchtower::Analysis::forDatabase(database.data());
        if (m_analysis != analysis) {
            clearSafetyAnalysis();
            m_analysis = analysis;
            connect(analysis, &Watchtower::Analysis::reportChanged, this, &Widget::applySafetyResult);
        }
        if (!analysis->latest()) {
            analysis->request();
        }
        // On a cache hit, render immediately. A cache miss remains in the checking state.
        if (analysis->latest() || m_hasSafetyResult) {
            applySafetyResult();
        }
    }

    void Widget::applySafetyResult()
    {
        const auto* report = m_analysis ? m_analysis->latest() : nullptr;
        m_hasSafetyResult = report != nullptr;
        m_attention = report ? report->uniqueAttention : 0;
        m_upgradeSuggestions = report ? report->count(Watchtower::Category::Upgrades) : 0;
        m_passwordAttention = 0;
        if (report) {
            QList<QUuid> passwordEntries;
            for (const auto category : {Watchtower::Category::Weak, Watchtower::Category::Reused}) {
                for (const auto& item : report->of(category)) {
                    if (item.entry && !passwordEntries.contains(item.entry->uuid())) {
                        passwordEntries.append(item.entry->uuid());
                    }
                }
            }
            m_passwordAttention = passwordEntries.size();
        }
        refreshSafetyDisplay();
        if (!report && isVisible() && m_database && !m_database->isLocked()) {
            m_safetyTimer.start(SafetyDebounceMs);
        } else {
            m_safetyTimer.stop();
        }
    }

    void Widget::refreshGreetingAndPrompt()
    {
        const QString name = Settings::homeUserName();
        m_greetingHeader->setGreeting(Clock::currentDateTime(), name);

        if (Settings::homeNameAsked()) {
            m_nameEditing = false;
        }
        refreshNamePromptRows();
    }

    void Widget::refreshNamePromptRows()
    {
        const bool showPrompt = !Settings::homeNameAsked();
        m_nameCard->setVisible(showPrompt);
        m_nameLinkRow->setVisible(showPrompt && !m_nameEditing);
        m_nameEditRow->setVisible(showPrompt && m_nameEditing);
        if (m_nameEdit) {
            m_nameSave->setEnabled(!m_nameEdit->text().trimmed().isEmpty());
        }
    }

    void Widget::refreshStaticText()
    {
        setAccessibleName(Text::tr("Home"));

        const QString addLabel = Text::tr("Add your name");
        m_nameAdd->setText(addLabel);
        m_nameAdd->setAccessibleName(addLabel);
        m_nameAdd->setToolTip(addLabel);

        const QString dismissLabel = Text::tr("Not now");
        m_nameDismiss->setText(dismissLabel);
        m_nameDismiss->setAccessibleName(dismissLabel);
        m_nameDismiss->setToolTip(dismissLabel);

        m_nameEdit->setPlaceholderText(Text::tr("Your name"));
        m_nameEdit->setAccessibleName(addLabel);

        const QString saveLabel = Text::tr("Save");
        m_nameSave->setText(saveLabel);
        m_nameSave->setAccessibleName(saveLabel);
        m_nameSave->setMinimumWidth(
            qMax(Metrics::s(76), QFontMetrics(Type::controlLabel()).horizontalAdvance(saveLabel) + Metrics::s(32)));

        const QString openSafety = Text::tr("Open Safety Check");
        m_openSafetyButton->setText(openSafety);
        m_openSafetyButton->setAccessibleName(openSafety);
        m_openSafetyButton->setToolTip(openSafety);

        m_safetyHeading->setText(Text::tr("Needs attention"));
        m_checkingRow->setText(Text::tr("Checking your vault\u2026"));
        m_allGoodLabel->setText(Text::tr("Everything looks good"));

        m_recentHeading->setText(Text::tr("Recently used"));
        m_recentEmpty->setText(Text::tr("Items you use will appear here."));
        const QString showAllLabel = Text::tr("Show all");
        m_recentShowAll->setText(showAllLabel);
        m_recentShowAll->setAccessibleName(showAllLabel);
        m_recentShowAll->setToolTip(showAllLabel);

        m_favoritesHeading->setText(Text::tr("Favorites"));
        m_quickHeading->setText(Text::tr("Quick actions"));
        for (std::size_t i = 0; i < QuickActions.size(); ++i) {
            auto* tile = m_quickButtons.at(i);
            const auto label = Text::tr(QuickActions[i].label);
            tile->setText(label);
            tile->setAccessibleName(label);
        }
        relayoutQuickActions();
    }

    void Widget::refreshAttention()
    {
        rebuildAttentionRows();
    }

    void Widget::refreshSafetyDisplay()
    {
        m_safetySummary->setText(!m_hasSafetyResult ? Text::tr("Checking your vault\u2026")
                                                     : Watchtower::attentionText(m_attention));
        rebuildAttentionRows();
    }

    void Widget::rebuildAttentionRows()
    {
        for (auto* row : m_attentionRows) {
            m_attentionLayout->removeWidget(row);
            delete row;
        }
        m_attentionRows.clear();

        m_safetyHeading->setText(Text::tr("Needs attention"));
        m_checkingRow->setText(Text::tr("Checking your vault\u2026"));

        if (!m_hasSafetyResult) {
            m_safetyCard->show();
            m_checkingRow->show();
            m_safetySummary->hide();
            m_allGoodRow->hide();
            return;
        }

        m_safetySummary->setVisible(m_attention > 0);
        m_checkingRow->hide();

        struct Issue
        {
            AttentionRow::Severity severity;
            const char* icon;
            QString text;
            int rank;
        };
        QList<Issue> issues;
        if (m_passwordAttention > 0) {
            issues.append({AttentionRow::Severity::Danger,
                           "shield-alert",
                           Text::tr("%n item(s) have weak or reused passwords", nullptr, m_passwordAttention),
                           0});
        }
        if (!config()->get(Config::BackupBeforeSave).toBool()) {
            issues.append(
                {AttentionRow::Severity::Warning, "document-save-copy", Text::tr("Backups off"), 1});
        }
        const bool lockIdle = config()->get(Config::Security_LockDatabaseIdle).toBool();
        const int idleSeconds = config()->get(Config::Security_LockDatabaseIdleSeconds).toInt();
        if (!(lockIdle && idleSeconds > 0)) {
            issues.append(
                {AttentionRow::Severity::Warning, "lock-open-alert", Text::tr("Auto-lock off"), 2});
        }
        if (m_upgradeSuggestions > 0) {
            issues.append({AttentionRow::Severity::Info,
                           "fingerprint",
                           Text::tr("%n sign-in upgrade(s) available", nullptr, m_upgradeSuggestions),
                           3});
        }
        std::stable_sort(issues.begin(), issues.end(), [](const Issue& a, const Issue& b) { return a.rank < b.rank; });

        const int shown = qMin<int>(issues.size(), MaxAttentionRows);
        m_safetyCard->setVisible(shown > 0);
        m_allGoodRow->setVisible(shown == 0);
        for (int i = 0; i < shown; ++i) {
            const auto& issue = issues.at(i);
            auto* row = new AttentionRow(QString::fromLatin1(issue.icon), issue.severity, issue.text, m_attentionHost);
            row->setShowSeparator(i > 0);
            row->installEventFilter(this);
            connect(row, &QAbstractButton::clicked, this, [this, rank = issue.rank] {
                if (rank == 1) {
                    emit backupSettingsRequested();
                } else if (rank == 2) {
                    emit settingsRequested();
                } else {
                    emit safetyCheckRequested();
                }
            });
            m_attentionRows.append(row);
            m_attentionLayout->addWidget(row);
        }
    }

    void Widget::rebuildRecentRows()
    {
        for (auto* row : m_recentRows) {
            m_recentLayout->removeWidget(row);
            delete row;
        }
        m_recentRows.clear();

        const auto database =
            (m_database && !m_database->isLocked()) ? m_database->database() : QSharedPointer<Database>();
        const auto entries =
            recentEntries(database, m_showAllRecent ? MaxRecentExpandedItems : MaxRecentItems + 1);
        m_recentTotal = entries.size();
        const int shownCount = m_showAllRecent ? entries.size() : qMin(entries.size(), MaxRecentItems);
        for (int i = 0; i < shownCount; ++i) {
            auto* entry = entries.at(i);
            auto* row = new EntryListRow(entry, "qaflHomeRecentRow", "qaflHomeRecentItem", m_recentListHost);
            row->itemButton()->installEventFilter(this);
            connect(row->itemButton(), &QAbstractButton::clicked, this, [this, ptr = QPointer<Entry>(entry)] {
                if (ptr) {
                    emit entryOpenRequested(ptr.data());
                }
            });
            row->setShowSeparator(i > 0);
            m_recentRows.append(row);
            m_recentLayout->addWidget(row);
        }
        m_recentListHost->setVisible(!m_recentRows.isEmpty());
        m_recentEmpty->setVisible(m_recentRows.isEmpty());
        m_recentShowAll->setVisible(!m_showAllRecent && m_recentTotal > MaxRecentItems);
    }

    void Widget::rebuildFavoriteRows()
    {
        for (auto* row : m_favoriteRows) {
            m_favoritesLayout->removeWidget(row);
            delete row;
        }
        m_favoriteRows.clear();

        const auto database =
            (m_database && !m_database->isLocked()) ? m_database->database() : QSharedPointer<Database>();
        const auto entries = favoriteEntries(database, MaxFavoriteItems);
        for (int i = 0; i < entries.size(); ++i) {
            auto* entry = entries.at(i);
            auto* row = new EntryListRow(entry, "qaflHomeFavoriteRow", "qaflHomeFavoriteItem", m_favoritesListHost);
            row->itemButton()->installEventFilter(this);
            connect(row->itemButton(), &QAbstractButton::clicked, this, [this, ptr = QPointer<Entry>(entry)] {
                if (ptr) {
                    emit entryOpenRequested(ptr.data());
                }
            });
            row->setShowSeparator(i > 0);
            m_favoriteRows.append(row);
            m_favoritesLayout->addWidget(row);
        }

        const bool hasFavorites = !m_favoriteRows.isEmpty();
        m_favoritesSection->setVisible(hasFavorites);
        m_favoritesListHost->setVisible(hasFavorites);
    }

    void Widget::refreshTheme()
    {
        applyBgWindow(this);
        applyBgWindow(m_scroll);
        applyBgWindow(m_scroll->viewport());
        applyBgWindow(m_body);


        for (auto* row : m_recentRows) {
            row->refresh();
        }
        for (auto* row : m_favoriteRows) {
            row->refresh();
        }
        for (auto* row : m_attentionRows) {
            row->update();
        }
        const int iconSide = Metrics::s(18);
        m_allGoodIcon->setPixmap(icons()
                                     ->icon(QStringLiteral("dialog-ok"), true, QColor(current().healthOk))
                                     .pixmap(QSize(iconSide, iconSide)));
        for (std::size_t i = 0; i < QuickActions.size(); ++i) {
            m_quickButtons.at(i)->setIcon(icons()->icon(QLatin1String(QuickActions[i].icon)));
        }
        relayoutQuickActions();
        m_greetingHeader->update();
        m_safetyCard->update();
        update();
    }

    void Widget::relayoutQuickActions()
    {
        if (m_quickButtons.isEmpty()) {
            return;
        }
        int tileWidth = 0;
        for (auto* tile : m_quickButtons) {
            tileWidth = qMax(tileWidth, tile->sizeHint().width());
        }
        const int available = width() - 56;
        const int columns = available >= 4 * tileWidth + 3 * FavoriteGap ? 4
                            : available >= 2 * tileWidth + FavoriteGap ? 2 : 1;
        if (columns == m_quickColumns) {
            return;
        }
        m_quickColumns = columns;
        for (auto* tile : m_quickButtons) {
            m_quickGrid->removeWidget(tile);
        }
        for (int i = 0; i < m_quickButtons.size(); ++i) {
            m_quickGrid->setColumnStretch(i, i < columns ? 1 : 0);
            m_quickGrid->addWidget(m_quickButtons.at(i), i / columns, i % columns);
        }
    }

    void Widget::saveName()
    {
        const QString trimmed = m_nameEdit->text().trimmed();
        if (trimmed.isEmpty()) {
            return;
        }
        m_nameEditing = false;
        Settings::setHomeUserName(trimmed);
        Settings::setHomeNameAsked(true);
    }

    void Widget::dismissName()
    {
        m_nameEditing = false;
        Settings::setHomeNameAsked(true);
    }

    void Widget::cancelNameEdit()
    {
        m_nameEditing = false;
        m_nameEdit->setText(Settings::homeUserName());
        refreshNamePromptRows();
        if (m_nameCard->isVisible() && m_nameLinkRow->isVisible()) {
            m_nameAdd->setFocus(Qt::TabFocusReason);
        }
    }
} // namespace Qafl::Home
