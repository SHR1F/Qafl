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
        col->setSpacing(Metrics::s(Metrics::Space4));

        // 1. Greeting header with trailing-corner mashrabiya lattice L1.
        m_greetingHeader = new GreetingHeader(m_column);
        col->addWidget(m_greetingHeader);

        // 2. One-time name prompt card (stored only in QaflSettings, never in the vault).
        m_nameCard = new CardFrame(m_column);
        m_nameCard->setObjectName(QStringLiteral("qaflHomeNameCard"));
        auto* nameLayout = new QVBoxLayout(m_nameCard);
        nameLayout->setContentsMargins(Metrics::margins(20, 16));
        nameLayout->setSpacing(Metrics::s(10));

        auto* nameTextCol = new QVBoxLayout;
        nameTextCol->setContentsMargins(0, 0, 0, 0);
        nameTextCol->setSpacing(Metrics::s(2));
        m_namePrompt = new QLabel(m_nameCard);
        m_namePrompt->setObjectName(QStringLiteral("qaflHomeNamePrompt"));
        m_namePrompt->setTextFormat(Qt::PlainText);
        m_namePrompt->setWordWrap(true);
        m_namePrompt->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
        Type::apply(m_namePrompt, Type::subtitle);
        m_nameHint = new QLabel(m_nameCard);
        m_nameHint->setObjectName(QStringLiteral("qaflHomeNameHint"));
        m_nameHint->setTextFormat(Qt::PlainText);
        m_nameHint->setWordWrap(true);
        m_nameHint->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
        m_nameHint->setProperty("qaflSecondary", true);
        Type::apply(m_nameHint, Type::caption);
        nameTextCol->addWidget(m_namePrompt);
        nameTextCol->addWidget(m_nameHint);
        nameLayout->addLayout(nameTextCol);

        auto* nameInputRow = new QHBoxLayout;
        nameInputRow->setContentsMargins(0, 0, 0, 0);
        nameInputRow->setSpacing(Metrics::s(Metrics::Space2));
        m_nameEdit = new QLineEdit(m_nameCard);
        m_nameEdit->setObjectName(QStringLiteral("qaflHomeNameEdit"));
        m_nameEdit->setFixedHeight(Metrics::s(34));
        m_nameEdit->setMaxLength(64);
        m_namePrompt->setBuddy(m_nameEdit);

        m_nameSave = new HomePushButton(m_nameCard);
        m_nameSave->setObjectName(QStringLiteral("qaflHomeNameSave"));
        m_nameSave->setProperty("qaflPrimaryButton", true);
        m_nameSave->setAutoDefault(false);
        m_nameSave->setDefault(false);
        m_nameSave->setFocusPolicy(Qt::StrongFocus);
        m_nameSave->setFixedHeight(Metrics::s(34));
        m_nameSave->setEnabled(false);
        Type::apply(m_nameSave, Type::controlLabel);

        m_nameDismiss = new HomePushButton(m_nameCard);
        m_nameDismiss->setObjectName(QStringLiteral("qaflHomeNameDismiss"));
        m_nameDismiss->setProperty("qaflSecondaryButton", true);
        m_nameDismiss->setAutoDefault(false);
        m_nameDismiss->setDefault(false);
        m_nameDismiss->setFocusPolicy(Qt::StrongFocus);
        m_nameDismiss->setFixedHeight(Metrics::s(34));
        Type::apply(m_nameDismiss, Type::controlLabelRegular);

        nameInputRow->addWidget(m_nameEdit, 1);
        nameInputRow->addWidget(m_nameSave, 0);
        nameInputRow->addWidget(m_nameDismiss, 0);
        nameLayout->addLayout(nameInputRow);
        col->addWidget(m_nameCard);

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

        // Safety Check attention card.
        m_safetyCard = new CardFrame(m_column);
        m_safetyCard->setObjectName(QStringLiteral("qaflHomeSafetyCard"));
        auto* safetyLayout = new QHBoxLayout(m_safetyCard);
        safetyLayout->setContentsMargins(Metrics::margins(20, 16));
        safetyLayout->setSpacing(Metrics::s(14));

        auto* safetyTextCol = new QVBoxLayout;
        safetyTextCol->setContentsMargins(0, 0, 0, 0);
        safetyTextCol->setSpacing(Metrics::s(2));
        m_safetyHeading = new QLabel(m_safetyCard);
        m_safetyHeading->setObjectName(QStringLiteral("qaflHomeSafetyHeading"));
        m_safetyHeading->setTextFormat(Qt::PlainText);
        m_safetyHeading->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
        Type::apply(m_safetyHeading, Type::subtitle);
        m_safetySummary = new QLabel(m_safetyCard);
        m_safetySummary->setObjectName(QStringLiteral("qaflHomeSafetySummary"));
        m_safetySummary->setTextFormat(Qt::PlainText);
        m_safetySummary->setWordWrap(true);
        m_safetySummary->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
        m_safetySummary->setProperty("qaflSecondary", true);
        Type::apply(m_safetySummary, Type::body);
        safetyTextCol->addWidget(m_safetyHeading);
        safetyTextCol->addWidget(m_safetySummary);
        safetyLayout->addLayout(safetyTextCol, 1);

        m_openSafetyButton = new HomePushButton(m_safetyCard);
        m_openSafetyButton->setObjectName(QStringLiteral("qaflHomeOpenSafety"));
        m_openSafetyButton->setProperty("qaflSecondaryButton", true);
        m_openSafetyButton->setAutoDefault(false);
        m_openSafetyButton->setDefault(false);
        m_openSafetyButton->setFocusPolicy(Qt::StrongFocus);
        m_openSafetyButton->setFixedHeight(Metrics::s(34));
        Type::apply(m_openSafetyButton, Type::controlLabelRegular);
        safetyLayout->addWidget(m_openSafetyButton, 0, Qt::AlignVCenter);
        col->addWidget(m_safetyCard);
        connect(m_openSafetyButton, &QPushButton::clicked, this, &Widget::safetyCheckRequested);

        // 4. Status row of three chips.
        auto* statusRow = new QHBoxLayout;
        statusRow->setContentsMargins(0, 0, 0, 0);
        statusRow->setSpacing(Metrics::s(10));
        m_backupChip = new StatusChip("qaflHomeChipBackup", m_column);
        m_totpChip = new StatusChip("qaflHomeChipTotp", m_column);
        m_autoLockChip = new StatusChip("qaflHomeChipAutoLock", m_column);
        for (auto* chip : {m_backupChip, m_totpChip, m_autoLockChip}) {
            statusRow->addWidget(chip, 1);
            connect(chip, &QAbstractButton::clicked, this,
                    chip == m_backupChip ? &Widget::backupSettingsRequested : &Widget::settingsRequested);
            chip->installEventFilter(this);
        }
        col->addLayout(statusRow);

        // 5. Recently used section (up to 6 rows, 56 px each).
        auto* recentSection = new QWidget(m_column);
        recentSection->setObjectName(QStringLiteral("qaflHomeRecentSection"));
        auto* recentSectionLayout = new QVBoxLayout(recentSection);
        recentSectionLayout->setContentsMargins(0, Metrics::s(Metrics::Space1), 0, 0);
        recentSectionLayout->setSpacing(Metrics::s(Metrics::Space2));

        m_recentHeading = new QLabel(recentSection);
        m_recentHeading->setObjectName(QStringLiteral("qaflHomeRecentHeading"));
        m_recentHeading->setTextFormat(Qt::PlainText);
        m_recentHeading->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
        Type::apply(m_recentHeading, Type::subtitle);
        recentSectionLayout->addWidget(m_recentHeading);

        m_recentGridHost = new QWidget(recentSection);
        m_recentGridHost->setObjectName(QStringLiteral("qaflHomeRecentCard"));
        m_recentLayout = new QGridLayout(m_recentGridHost);
        m_recentLayout->setContentsMargins(0, 0, 0, 0);
        m_recentLayout->setSpacing(Metrics::s(FavoriteGap));
        recentSectionLayout->addWidget(m_recentGridHost);

        m_recentEmpty = new QLabel(recentSection);
        m_recentEmpty->setObjectName(QStringLiteral("qaflHomeRecentEmpty"));
        m_recentEmpty->setTextFormat(Qt::PlainText);
        m_recentEmpty->setWordWrap(true);
        m_recentEmpty->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
        m_recentEmpty->setProperty("qaflSecondary", true);
        Type::apply(m_recentEmpty, Type::body);
        recentSectionLayout->addWidget(m_recentEmpty);
        col->addWidget(recentSection);

        // 6. Favorites section (up to 8 compact tiles in a grid).
        auto* favoritesSection = new QWidget(m_column);
        favoritesSection->setObjectName(QStringLiteral("qaflHomeFavoritesSection"));
        auto* favoritesSectionLayout = new QVBoxLayout(favoritesSection);
        favoritesSectionLayout->setContentsMargins(0, Metrics::s(Metrics::Space1), 0, 0);
        favoritesSectionLayout->setSpacing(Metrics::s(Metrics::Space2));

        m_favoritesHeading = new QLabel(favoritesSection);
        m_favoritesHeading->setObjectName(QStringLiteral("qaflHomeFavoritesHeading"));
        m_favoritesHeading->setTextFormat(Qt::PlainText);
        m_favoritesHeading->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
        Type::apply(m_favoritesHeading, Type::subtitle);
        favoritesSectionLayout->addWidget(m_favoritesHeading);

        m_favoritesGridHost = new QWidget(favoritesSection);
        m_favoritesGridHost->setObjectName(QStringLiteral("qaflHomeFavoritesGrid"));
        m_favoritesGrid = new QGridLayout(m_favoritesGridHost);
        m_favoritesGrid->setContentsMargins(0, 0, 0, 0);
        m_favoritesGrid->setSpacing(Metrics::s(FavoriteGap));
        favoritesSectionLayout->addWidget(m_favoritesGridHost);

        m_favoritesEmpty = new QLabel(favoritesSection);
        m_favoritesEmpty->setObjectName(QStringLiteral("qaflHomeFavoritesEmpty"));
        m_favoritesEmpty->setTextFormat(Qt::PlainText);
        m_favoritesEmpty->setWordWrap(true);
        m_favoritesEmpty->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
        m_favoritesEmpty->setProperty("qaflSecondary", true);
        Type::apply(m_favoritesEmpty, Type::body);
        favoritesSectionLayout->addWidget(m_favoritesEmpty);
        col->addWidget(favoritesSection);

        auto* quickSection = new QWidget(m_column);
        auto* quickLayout = new QVBoxLayout(quickSection);
        quickLayout->setContentsMargins(0, Metrics::s(Metrics::Space1), 0, 0);
        quickLayout->setSpacing(Metrics::s(Metrics::Space2));
        m_quickHeading = new QLabel(quickSection);
        m_quickHeading->setObjectName(QStringLiteral("qaflHomeQuickHeading"));
        Type::apply(m_quickHeading, Type::subtitle);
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
            tile->setMinimumHeight(Metrics::s(FavoriteTileHeight));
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

        for (QWidget* w : {static_cast<QWidget*>(m_nameEdit),
                           static_cast<QWidget*>(m_nameSave),
                           static_cast<QWidget*>(m_nameDismiss),
                           static_cast<QWidget*>(m_openSafetyButton)}) {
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
                refreshConfigChips();
            } else if (key == Config::GUI_HideUsernames) {
                scheduleRefresh();
            }
        });

        refreshStaticText();
        refreshGreetingAndPrompt();
        refreshConfigChips();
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
        refreshConfigChips();
        rebuildRecentRows();
        rebuildFavoriteTiles();
    }

    void Widget::clear()
    {
        m_refreshTimer.stop();
        m_dirty = true;
        clearSafetyAnalysis();

        for (auto* row : m_recentRows) {
            m_recentLayout->removeWidget(row);
            delete row;
        }
        m_recentRows.clear();
        m_recentGridHost->hide();
        m_recentEmpty->show();

        for (auto* tile : m_favoriteTiles) {
            m_favoritesGrid->removeWidget(tile);
            delete tile;
        }
        m_favoriteTiles.clear();
        m_favoritesGridHost->hide();
        m_favoritesEmpty->show();
    }

    void Widget::collectFocusOrder(QList<QWidget*>& sequence) const
    {
        const auto addIfFocusable = [&sequence](QWidget* widget) {
            if (widget && !widget->isHidden() && widget->isEnabled()) {
                sequence.append(widget);
            }
        };
        if (!m_nameCard->isHidden()) {
            addIfFocusable(m_nameEdit);
            addIfFocusable(m_nameSave);
            addIfFocusable(m_nameDismiss);
        }
        addIfFocusable(m_openSafetyButton);
        addIfFocusable(m_backupChip);
        addIfFocusable(m_totpChip);
        addIfFocusable(m_autoLockChip);
        for (const auto* row : m_recentRows) {
            addIfFocusable(row->itemButton());
            addIfFocusable(row->fillButton());
        }
        for (auto* tile : m_favoriteTiles) {
            addIfFocusable(tile);
        }
        for (auto* tile : m_quickButtons) {
            addIfFocusable(tile);
        }
    }

    void Widget::showEvent(QShowEvent* event)
    {
        QWidget::showEvent(event);
        refreshGreetingAndPrompt();
        refreshConfigChips();
        if (m_dirty) {
            refresh();
        } else {
            relayoutRecentRows();
            relayoutFavorites();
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
        relayoutRecentRows();
        relayoutFavorites();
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
            refreshConfigChips();
            refreshSafetyDisplay();
            if (!m_dirty) {
                const auto* top = window();
                const auto* autoTypeAction =
                    top ? top->findChild<QAction*>(QStringLiteral("actionEntryAutoType")) : nullptr;
                const bool autoTypeVisible = !autoTypeAction || autoTypeAction->isVisible();
                for (auto* row : m_recentRows) {
                    row->refresh(autoTypeVisible);
                }
                for (auto* tile : m_favoriteTiles) {
                    tile->refresh();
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

        const bool showPrompt = !Settings::homeNameAsked();
        m_nameCard->setVisible(showPrompt);
        if (showPrompt && m_nameEdit->text().isEmpty() && !name.isEmpty()) {
            m_nameEdit->setText(name);
        }
    }

    void Widget::refreshStaticText()
    {
        setAccessibleName(Text::tr("Home"));
        const QString prompt = Text::tr("What should Qafl call you?");
        m_namePrompt->setText(prompt);
        m_nameHint->setText(Text::tr("Stored only on this computer, never in your vault."));
        m_nameEdit->setPlaceholderText(Text::tr("Your name"));
        m_nameEdit->setAccessibleName(prompt);

        const QString saveLabel = Text::tr("Save");
        m_nameSave->setText(saveLabel);
        m_nameSave->setAccessibleName(saveLabel);
        m_nameSave->setMinimumWidth(
            qMax(Metrics::s(76), QFontMetrics(Type::controlLabel()).horizontalAdvance(saveLabel) + Metrics::s(32)));

        const QString dismissLabel = Text::tr("Not now");
        m_nameDismiss->setText(dismissLabel);
        m_nameDismiss->setAccessibleName(dismissLabel);
        m_nameDismiss->setMinimumWidth(
            qMax(Metrics::s(84),
                 QFontMetrics(Type::controlLabelRegular()).horizontalAdvance(dismissLabel) + Metrics::s(32)));

        const QString openSafety = Text::tr("Open Safety Check");
        m_openSafetyButton->setText(openSafety);
        m_openSafetyButton->setAccessibleName(openSafety);
        m_openSafetyButton->setMinimumWidth(qMax(
            Metrics::s(136), QFontMetrics(Type::controlLabelRegular()).horizontalAdvance(openSafety) + Metrics::s(32)));

        m_recentHeading->setText(Text::tr("Recently used"));
        m_recentEmpty->setText(Text::tr("Items you use will appear here."));
        m_favoritesHeading->setText(Text::tr("Favorites"));
        m_favoritesEmpty->setText(Text::tr("Star an item to keep it here."));
        m_quickHeading->setText(Text::tr("Quick actions"));
        for (std::size_t i = 0; i < QuickActions.size(); ++i) {
            auto* tile = m_quickButtons.at(i);
            const auto label = Text::tr(QuickActions[i].label);
            tile->setText(label);
            tile->setAccessibleName(label);
        }
        relayoutQuickActions();
    }

    void Widget::refreshConfigChips()
    {
        const bool backupsOn = config()->get(Config::BackupBeforeSave).toBool();
        m_backupChip->setState(backupsOn ? Text::tr("Backups on") : Text::tr("Backups off · Turn on"),
                               backupsOn ? QStringLiteral("dialog-ok") : QStringLiteral("dialog-warning"),
                               backupsOn ? StatusChip::Tone::Ok : StatusChip::Tone::Warning);

        const bool lockIdle = config()->get(Config::Security_LockDatabaseIdle).toBool();
        const int idleSeconds = config()->get(Config::Security_LockDatabaseIdleSeconds).toInt();
        if (lockIdle && idleSeconds > 0) {
            const int minutes = qMax(1, (idleSeconds + 30) / 60);
            m_autoLockChip->setState(Text::tr("Locks after %n minute(s)", nullptr, minutes),
                                     QStringLiteral("database-lock"),
                                     StatusChip::Tone::Ok);
        } else {
            m_autoLockChip->setState(Text::tr("Auto-lock off"),
                                     QStringLiteral("lock-open-alert"),
                                     StatusChip::Tone::Warning);
        }
    }

    void Widget::refreshSafetyDisplay()
    {
        m_safetyHeading->setText(Text::tr("Safety Check"));
        if (!m_hasSafetyResult) {
            m_safetySummary->setText(Text::tr("Checking vault on this device…"));
            m_totpChip->setState(Text::tr("Checking 2FA…"),
                                 QStringLiteral("fingerprint"),
                                 StatusChip::Tone::Neutral);
            return;
        }

        m_safetySummary->setText(Watchtower::attentionText(m_attention));

        if (m_upgradeSuggestions == 0) {
            m_totpChip->setState(Text::tr("No sign-in upgrades found"),
                                 QStringLiteral("dialog-ok"),
                                 StatusChip::Tone::Ok);
        } else {
            m_totpChip->setState(Text::tr("%n sign-in upgrade(s) available", nullptr, m_upgradeSuggestions),
                                 QStringLiteral("fingerprint"),
                                 StatusChip::Tone::Info);
        }
    }

    void Widget::rebuildRecentRows()
    {
        for (auto* row : m_recentRows) {
            m_recentLayout->removeWidget(row);
            delete row;
        }
        m_recentRows.clear();
        m_recentColumns = 0;

        const auto database = (m_database && !m_database->isLocked()) ? m_database->database() : QSharedPointer<Database>();
        const auto entries = recentEntries(database, MaxRecentItems);
        const auto* top = window();
        const auto* autoTypeAction =
            top ? top->findChild<QAction*>(QStringLiteral("actionEntryAutoType")) : nullptr;
        const bool autoTypeVisible = !autoTypeAction || autoTypeAction->isVisible();

        for (auto* entry : entries) {
            auto* row = new RecentRow(entry, autoTypeVisible, m_recentGridHost);
            row->itemButton()->installEventFilter(this);
            row->fillButton()->installEventFilter(this);
            connect(row->itemButton(), &QAbstractButton::clicked, this, [this, ptr = QPointer<Entry>(entry)] {
                if (ptr) {
                    emit entryOpenRequested(ptr.data());
                }
            });
            connect(row->fillButton(), &QPushButton::clicked, this, [this, ptr = QPointer<Entry>(entry)] {
                if (ptr) {
                    emit entryFillRequested(ptr.data());
                }
            });
            m_recentRows.append(row);
        }
        m_recentGridHost->setVisible(!m_recentRows.isEmpty());
        m_recentEmpty->setVisible(m_recentRows.isEmpty());
        relayoutRecentRows();
    }

    void Widget::relayoutRecentRows()
    {
        if (m_recentRows.isEmpty()) {
            return;
        }
        const int columns = width() - 56 >= 2 * 220 + FavoriteGap ? 2 : 1;
        if (columns == m_recentColumns) {
            return;
        }
        m_recentColumns = columns;
        for (auto* row : m_recentRows) {
            m_recentLayout->removeWidget(row);
        }
        m_recentLayout->setColumnStretch(0, 1);
        m_recentLayout->setColumnStretch(1, columns == 2 ? 1 : 0);
        for (int i = 0; i < m_recentRows.size(); ++i) {
            m_recentLayout->addWidget(m_recentRows.at(i), i / columns, i % columns);
        }
    }

    void Widget::rebuildFavoriteTiles()
    {
        for (auto* tile : m_favoriteTiles) {
            m_favoritesGrid->removeWidget(tile);
            delete tile;
        }
        m_favoriteTiles.clear();
        m_favoriteColumns = 0;

        const auto database = (m_database && !m_database->isLocked()) ? m_database->database() : QSharedPointer<Database>();
        const auto entries = favoriteEntries(database, MaxFavoriteItems);
        for (auto* entry : entries) {
            auto* tile = new FavoriteTile(entry, m_favoritesGridHost);
            tile->installEventFilter(this);
            connect(tile, &QAbstractButton::clicked, this, [this, ptr = QPointer<Entry>(entry)] {
                if (ptr) {
                    emit entryOpenRequested(ptr.data());
                }
            });
            m_favoriteTiles.append(tile);
        }

        const bool hasFavorites = !m_favoriteTiles.isEmpty();
        m_favoritesGridHost->setVisible(hasFavorites);
        m_favoritesEmpty->setVisible(!hasFavorites);
        if (hasFavorites) {
            relayoutFavorites();
        }
    }

    void Widget::relayoutFavorites()
    {
        if (m_favoriteTiles.isEmpty()) {
            return;
        }
        const int available = qMax(FavoriteMinWidth, qMin(MaxColumnWidth, width() - 56));
        const int columns = qBound(2, (available + FavoriteGap) / (FavoriteMinWidth + FavoriteGap), 4);
        if (columns == m_favoriteColumns) {
            return;
        }
        m_favoriteColumns = columns;
        for (auto* tile : m_favoriteTiles) {
            m_favoritesGrid->removeWidget(tile);
        }
        for (int col = 0; col < 4; ++col) {
            m_favoritesGrid->setColumnStretch(col, col < columns ? 1 : 0);
        }
        for (int i = 0; i < m_favoriteTiles.size(); ++i) {
            m_favoritesGrid->addWidget(m_favoriteTiles.at(i), i / columns, i % columns);
        }
    }

    void Widget::refreshTheme()
    {
        applyBgWindow(this);
        applyBgWindow(m_scroll);
        applyBgWindow(m_scroll->viewport());
        applyBgWindow(m_body);


        const auto* top = window();
        const auto* autoTypeAction =
            top ? top->findChild<QAction*>(QStringLiteral("actionEntryAutoType")) : nullptr;
        const bool autoTypeVisible = !autoTypeAction || autoTypeAction->isVisible();
        for (auto* row : m_recentRows) {
            row->refresh(autoTypeVisible);
        }
        for (auto* tile : m_favoriteTiles) {
            tile->refresh();
        }
        for (std::size_t i = 0; i < QuickActions.size(); ++i) {
            m_quickButtons.at(i)->setIcon(icons()->icon(QLatin1String(QuickActions[i].icon)));
        }
        relayoutQuickActions();
        m_greetingHeader->update();
        m_safetyCard->update();
        m_backupChip->update();
        m_totpChip->update();
        m_autoLockChip->update();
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
        Settings::setHomeUserName(trimmed);
        Settings::setHomeNameAsked(true);
    }

    void Widget::dismissName()
    {
        Settings::setHomeNameAsked(true);
    }
} // namespace Qafl::Home
