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

#include "cloud/BackupNames.h"
#include "core/Clock.h"
#include "core/Group.h"
#include "core/Tools.h"
#include "gui/qafl/safety/QaflChange.h"
#include "gui/qafl/safety/QaflWatchtower.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/styles/qafl/QaflNote.h"
#include "gui/styles/qafl/QaflRows.h"
#include "gui/styles/qafl/QaflTrace.h"

#include <QDateTime>
#include <QEvent>
#include <QFutureWatcher>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QScrollArea>
#include <QVBoxLayout>
#include <QtConcurrent>

namespace Qafl::Home
{
    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::Home)
        };

        using Watchtower::Category;

        bool backupsOn()
        {
            return config()->get(Config::BackupBeforeSave).toBool();
        }

        bool locksByItself()
        {
            return config()->get(Config::Security_LockDatabaseIdle).toBool()
                   && config()->get(Config::Security_LockDatabaseIdleSeconds).toInt() > 0;
        }

        // Today and yesterday by name, anything older by its date.
        QString whenText(const QDateTime& when)
        {
            const auto local = when.toLocalTime();
            const auto today = Clock::currentDateTime().date();
            const QString time = Settings::uiLocale().toString(local.time(), QLocale::ShortFormat);
            if (local.date() == today) {
                return Text::tr("Last backup: today, %1").arg(time);
            }
            if (local.date() == today.addDays(-1)) {
                return Text::tr("Last backup: yesterday, %1").arg(time);
            }
            return Text::tr("Last backup: %1").arg(formatDate(local.date()));
        }

        QLabel* textLabel(QWidget* parent, const char* name, Type::Style style, bool quiet)
        {
            auto* label = new QLabel(parent);
            label->setObjectName(QLatin1String(name));
            label->setTextFormat(Qt::PlainText);
            label->setWordWrap(true);
            label->setAlignment(Qt::AlignLeading | Qt::AlignTop);
            if (quiet) {
                label->setProperty("qaflSecondary", true);
            }
            Type::apply(label, style);
            return label;
        }

        HomeLinkButton* linkButton(QWidget* parent, const char* name)
        {
            auto* button = new HomeLinkButton(parent);
            button->setObjectName(QLatin1String(name));
            button->setAutoDefault(false);
            button->setFocusPolicy(Qt::StrongFocus);
            button->setCursor(Qt::PointingHandCursor);
            Type::apply(button, Type::controlLabelRegular);
            return button;
        }
    } // namespace

    Widget::Widget(DatabaseWidget* database, QWidget* parent)
        : QWidget(parent)
        , m_database(database)
    {
        const Qafl::Trace::Scope trace("cold-home-widget");
        setObjectName(QStringLiteral("qaflHomePage"));

        auto* rootLayout = new QVBoxLayout(this);
        rootLayout->setContentsMargins(0, 0, 0, 0);
        m_scroll = new QScrollArea(this);
        m_scroll->setObjectName(QStringLiteral("qaflHomeScroll"));
        m_scroll->setFrameShape(QFrame::NoFrame);
        m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_scroll->setWidgetResizable(true);
        m_scroll->setFocusPolicy(Qt::NoFocus);
        m_body = new Body(m_scroll);
        m_body->setObjectName(QStringLiteral("qaflHomeBody"));
        m_scroll->setWidget(m_body);
        rootLayout->addWidget(m_scroll);

        auto* bodyLayout = new QHBoxLayout(m_body);
        bodyLayout->setContentsMargins(0, 0, 0, 0);
        auto* column = new QWidget(m_body);
        column->setObjectName(QStringLiteral("qaflHomeColumn"));
        column->setMaximumWidth(Metrics::s(MaxColumnWidth));
        bodyLayout->addWidget(column, 100);
        bodyLayout->addStretch(1);

        auto* page = new QVBoxLayout(column);
        page->setSpacing(Metrics::s(Metrics::Space4));

        // 1. The greeting and one sentence about the vault.
        auto* words = new QVBoxLayout;
        words->setSpacing(Metrics::s(6));
        m_greeting = textLabel(column, "qaflHomeGreeting", Type::display, false);
        m_sentence = textLabel(column, "qaflHomeSentence", Type::fieldValue, true);
        words->addWidget(m_greeting);
        words->addWidget(m_sentence);

        // The name is asked for once, on one quiet line, and stays in Qafl's own settings.
        m_nameCard = new QWidget(column);
        m_nameCard->setObjectName(QStringLiteral("qaflHomeNameCard"));
        auto* nameLayout = new QVBoxLayout(m_nameCard);
        nameLayout->setContentsMargins(0, 0, 0, 0);
        m_nameLinkRow = new QWidget(m_nameCard);
        m_nameLinkRow->setObjectName(QStringLiteral("qaflHomeNameLinkRow"));
        auto* nameLinks = new QHBoxLayout(m_nameLinkRow);
        nameLinks->setContentsMargins(0, 0, 0, 0);
        nameLinks->setSpacing(Metrics::s(Metrics::Space2));
        m_nameAdd = linkButton(m_nameLinkRow, "qaflHomeNameAdd");
        m_nameDismiss = linkButton(m_nameLinkRow, "qaflHomeNameDismiss");
        nameLinks->addWidget(m_nameAdd);
        nameLinks->addWidget(m_nameDismiss);
        nameLinks->addStretch(1);
        nameLayout->addWidget(m_nameLinkRow);

        m_nameEditRow = new QWidget(m_nameCard);
        m_nameEditRow->setObjectName(QStringLiteral("qaflHomeNameEditRow"));
        auto* nameInput = new QHBoxLayout(m_nameEditRow);
        nameInput->setContentsMargins(0, 0, 0, 0);
        nameInput->setSpacing(Metrics::s(Metrics::Space2));
        m_nameEdit = new QLineEdit(m_nameEditRow);
        m_nameEdit->setObjectName(QStringLiteral("qaflHomeNameEdit"));
        m_nameEdit->setFixedHeight(Metrics::s(Metrics::ButtonHeightBase));
        m_nameEdit->setMaximumWidth(Metrics::s(320));
        m_nameEdit->setMaxLength(64);
        m_nameSave = new HomePushButton(m_nameEditRow);
        m_nameSave->setObjectName(QStringLiteral("qaflHomeNameSave"));
        m_nameSave->setAutoDefault(false);
        m_nameSave->setFocusPolicy(Qt::StrongFocus);
        m_nameSave->setFixedHeight(Metrics::s(Metrics::ButtonHeightBase));
        m_nameSave->setEnabled(false);
        Type::apply(m_nameSave, Type::controlLabel);
        nameInput->addWidget(m_nameEdit, 1);
        nameInput->addWidget(m_nameSave);
        nameInput->addStretch(1);
        nameLayout->addWidget(m_nameEditRow);
        words->addWidget(m_nameCard);
        page->addLayout(words);

        connect(m_nameAdd, &QPushButton::clicked, this, [this] {
            m_nameEditing = true;
            const QString stored = Settings::homeUserName();
            if (m_nameEdit->text().trimmed().isEmpty() && !stored.isEmpty()) {
                m_nameEdit->setText(stored);
                m_nameEdit->selectAll();
            }
            refreshNamePrompt();
            m_nameEdit->setFocus(Qt::TabFocusReason);
        });
        connect(m_nameEdit, &QLineEdit::textChanged, this, [this](const QString& value) {
            m_nameSave->setEnabled(!value.trimmed().isEmpty());
        });
        connect(m_nameEdit, &QLineEdit::returnPressed, this, &Widget::saveName);
        connect(m_nameSave, &QPushButton::clicked, this, &Widget::saveName);
        connect(m_nameDismiss, &QPushButton::clicked, this, &Widget::dismissName);

        // 2. One thing worth a minute, or nothing at all.
        m_advice = new Note(column);
        m_advice->setObjectName(QStringLiteral("qaflHomeAdvice"));
        m_advice->hide();
        page->addWidget(m_advice);
        connect(m_advice->otherButton(), &QPushButton::clicked, this, [this] { Change::drop(m_changing); });
        connect(Change::notifier(), &Change::Notifier::changed, this, [this] {
            if (isVisible()) {
                refreshAdvice();
            }
        });
        connect(m_advice->mainButton(), &QPushButton::clicked, this, [this] {
            if (m_adviceStep) {
                m_adviceStep();
            }
        });

        // 3. What was used lately.
        auto* recent = new QVBoxLayout;
        recent->setSpacing(Metrics::s(Metrics::Space2));
        m_recentHeading = textLabel(column, "qaflHomeRecentHeading", Type::listSection, true);
        recent->addWidget(m_recentHeading);
        m_tilesHost = new QWidget(column);
        m_tilesHost->setObjectName(QStringLiteral("qaflHomeRecentTiles"));
        m_tilesHost->installEventFilter(this);
        m_tilesGrid = new QGridLayout(m_tilesHost);
        m_tilesGrid->setContentsMargins(0, 0, 0, 0);
        m_tilesGrid->setSpacing(Metrics::s(Metrics::Space2));
        recent->addWidget(m_tilesHost);
        page->addLayout(recent);

        // 4. The dates that matter, and the way to the rest of Safety.
        m_dates = new RowList(column);
        m_dates->setObjectName(QStringLiteral("qaflHomeDates"));
        page->addWidget(m_dates);
        page->addStretch(1);

        for (QWidget* child : {static_cast<QWidget*>(m_nameAdd),
                               static_cast<QWidget*>(m_nameEdit),
                               static_cast<QWidget*>(m_nameSave),
                               static_cast<QWidget*>(m_nameDismiss),
                               static_cast<QWidget*>(m_advice->mainButton())}) {
            child->installEventFilter(this);
        }

        m_refreshTimer.setSingleShot(true);
        m_refreshTimer.setInterval(RefreshDebounceMs);
        connect(&m_refreshTimer, &QTimer::timeout, this, &Widget::refresh);
        // The analysis never runs on the way from unlocking to the list.
        m_safetyTimer.setSingleShot(true);
        connect(&m_safetyTimer, &QTimer::timeout, this, &Widget::ensureSafetyAnalysis);

        if (m_database) {
            connect(m_database, &DatabaseWidget::databaseModified, this, &Widget::scheduleRefresh);
            connect(m_database, &DatabaseWidget::databaseSaved, this, &Widget::refreshLastBackup);
            connect(m_database, &DatabaseWidget::databaseReplaced, this, &Widget::onDatabaseReplaced);
            connect(m_database, &DatabaseWidget::databaseLocked, this, &Widget::clear);
        }
        connect(&Settings::changes(), &Settings::Changes::homeNameChanged, this, [this] {
            refreshGreeting();
            refreshNamePrompt();
        });
        connect(&Settings::changes(), &Settings::Changes::letterTilesChanged, this, &Widget::scheduleRefresh);
        connect(&Settings::changes(), &Settings::Changes::databaseIconsChanged, this, &Widget::scheduleRefresh);
        connect(config(), &Config::changed, this, [this](Config::ConfigKey key) {
            if (key == Config::BackupBeforeSave || key == Config::BackupFilePathPattern
                || key == Config::Security_LockDatabaseIdle || key == Config::Security_LockDatabaseIdleSeconds) {
                refreshAdvice();
                refreshLastBackup();
            } else if (key == Config::GUI_HideUsernames) {
                scheduleRefresh();
            }
        });

        refreshStaticText();
        refreshGreeting();
        refreshNamePrompt();
        refreshAdvice();
        refreshTheme();
        installThemeRefresh(this, [this] { refreshTheme(); });
    }

    Widget::~Widget() = default;

    void Widget::refresh()
    {
        m_refreshTimer.stop();
        m_dirty = false;
        refreshGreeting();
        refreshNamePrompt();
        rebuildTiles();
        refreshAdvice();
    }

    void Widget::clear()
    {
        m_refreshTimer.stop();
        m_dirty = true;
        m_lastBackup.clear();
        ++m_backupScan;
        qDeleteAll(m_tiles);
        m_tiles.clear();
        m_recentHeading->hide();
        clearSafetyAnalysis();
    }

    void Widget::collectFocusOrder(QList<QWidget*>& sequence) const
    {
        const auto add = [&sequence](QWidget* widget) {
            if (widget && widget->isVisible() && widget->isEnabled()) {
                sequence.append(widget);
            }
        };
        add(m_nameAdd);
        add(m_nameDismiss);
        add(m_nameEdit);
        add(m_nameSave);
        add(m_advice->mainButton());
        for (auto* tile : m_tiles) {
            add(tile);
        }
        for (auto* row : m_dates->rows()) {
            if (row->focusPolicy() != Qt::NoFocus) {
                add(row);
            }
        }
    }

    void Widget::showEvent(QShowEvent* event)
    {
        QWidget::showEvent(event);
        if (m_dirty) {
            refresh();
        } else {
            refreshGreeting();
            refreshNamePrompt();
        }
        placeTiles();
        m_safetyTimer.start(0);
        refreshLastBackup();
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
        const bool narrow = width() < Metrics::s(520);
        const auto* pageWidget = m_greeting->parentWidget();
        if (auto* page = pageWidget ? pageWidget->layout() : nullptr) {
            page->setContentsMargins(narrow ? Metrics::margins(22, 26) : Metrics::margins(40, 40));
        }
        placeTiles();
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
            refreshGreeting();
            refreshNamePrompt();
            for (auto* tile : m_tiles) {
                tile->refresh();
            }
            refreshAdvice();
            break;
        case QEvent::LayoutDirectionChange:
            m_body->update();
            break;
        default:
            break;
        }
    }

    bool Widget::eventFilter(QObject* watched, QEvent* event)
    {
        if (watched == m_tilesHost && event->type() == QEvent::Resize) {
            placeTiles();
        }
        if (event->type() == QEvent::FocusIn) {
            if (auto* child = qobject_cast<QWidget*>(watched)) {
                m_scroll->ensureWidgetVisible(child, 16, 24);
            }
        }
        if (watched == m_nameEdit && event->type() == QEvent::KeyPress) {
            const auto* key = static_cast<QKeyEvent*>(event);
            if (key->key() == Qt::Key_Escape && !key->isAutoRepeat()) {
                cancelNameEdit();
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
            refreshLastBackup();
        }
    }

    const Watchtower::Report* Widget::report() const
    {
        return m_analysis ? m_analysis->shown() : nullptr;
    }

    void Widget::clearSafetyAnalysis()
    {
        m_safetyTimer.stop();
        if (m_analysis) {
            disconnect(m_analysis, nullptr, this, nullptr);
            m_analysis->clear();
            m_analysis.clear();
        }
        refreshAdvice();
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
        if (analysis->latest()) {
            applySafetyResult();
        }
    }

    void Widget::applySafetyResult()
    {
        refreshAdvice();
        if (m_analysis && !m_analysis->latest() && isVisible() && m_database && !m_database->isLocked()) {
            m_safetyTimer.start(SafetyDebounceMs);
        } else {
            m_safetyTimer.stop();
        }
    }

    void Widget::refreshGreeting()
    {
        const QString text = greetingText(Clock::currentDateTime().time(), Settings::homeUserName());
        m_greeting->setText(text);
        m_greeting->setAccessibleName(text);
    }

    void Widget::refreshNamePrompt()
    {
        const bool asked = Settings::homeNameAsked();
        m_nameEditing = m_nameEditing && !asked;
        m_nameCard->setVisible(!asked);
        m_nameLinkRow->setVisible(!asked && !m_nameEditing);
        m_nameEditRow->setVisible(!asked && m_nameEditing);
        m_nameSave->setEnabled(!m_nameEdit->text().trimmed().isEmpty());
    }

    void Widget::refreshStaticText()
    {
        setAccessibleName(Text::tr("Today"));
        const auto label = [](QPushButton* button, const QString& text) {
            button->setText(text);
            button->setAccessibleName(text);
        };
        label(m_nameAdd, Text::tr("Add your name"));
        label(m_nameDismiss, Text::tr("Not now"));
        label(m_nameSave, Text::tr("Save"));
        m_nameEdit->setPlaceholderText(Text::tr("Your name"));
        m_nameEdit->setAccessibleName(m_nameAdd->text());
        m_recentHeading->setText(Text::tr("Used lately"));
    }

    // The most important open point becomes the note, everything else one row that leads to Safety.
    void Widget::refreshAdvice()
    {
        const auto* found = report();
        const bool open = m_database && !m_database->isLocked();
        const auto name = [this](const Watchtower::Item& item) {
            return item.entry ? isolateBidi(readSafeDisplay(item.entry.data(), this, Metrics::s(TilePictureSide)).title)
                              : QString();
        };
        const auto toSafety = [this] { emit safetyCheckRequested(); };

        struct Advice
        {
            Note::Kind kind = Note::Kind::Warning;
            QString icon;
            QString title;
            QString detail;
            QString step;
            std::function<void()> run;
        };
        Advice advice;
        int told = 0;
        m_changing = open ? Change::waitingIn(m_database->database().data()) : nullptr;
        m_advice->setOtherButton({});
        if (m_changing) {
            m_sentence->setText(Text::tr("Your vault is open. One thing is worth a minute today."));
            m_adviceStep = [entry = m_changing] { Change::confirm(entry); };
            Change::askIn(m_advice, m_changing);
            m_advice->show();
            refreshDates(found, open, told);
            return;
        }
        if (open && found && found->count(Category::Breached) > 0) {
            const auto& items = found->of(Category::Breached);
            told = items.size();
            advice = Advice{Note::Kind::Danger,
                      QStringLiteral("shield-alert"),
                      told == 1 ? Text::tr("The password of %1 has leaked").arg(name(items.first()))
                                : Text::tr("%n password(s) have leaked", nullptr, told),
                      Text::tr("Attackers try leaked passwords first. Change it today."),
                      Text::tr("Change it"),
                      toSafety};
        } else if (open && found && found->count(Category::Reused) > 0) {
            const auto& items = found->of(Category::Reused);
            const auto& first = items.at(qBound(qsizetype(0), qsizetype(found->priorityReuseIndex), items.size() - 1));
            Watchtower::Item second;
            for (const auto& item : items) {
                if (item.cluster == first.cluster && item.entry != first.entry) {
                    second = item;
                    break;
                }
            }
            told = first.clusterSize;
            advice = Advice{Note::Kind::Warning,
                      QStringLiteral("shield-alert"),
                      told > 2 ? Text::tr("%1 and %n more share a password", nullptr, told - 1).arg(name(first))
                               : Text::tr("%1 and %2 share a password").arg(name(first), name(second)),
                      told > 2 ? Text::tr("Give each its own. One takes about a minute.")
                               : Text::tr("Give one of them its own. It takes about a minute."),
                      Text::tr("Fix it"),
                      toSafety};
        } else if (open && found && found->count(Category::Weak) > 0) {
            const auto& items = found->of(Category::Weak);
            told = items.size();
            advice = Advice{Note::Kind::Warning,
                      QStringLiteral("shield-alert"),
                      told == 1 ? Text::tr("The password of %1 is easy to guess").arg(name(items.first()))
                                : Text::tr("%n password(s) are easy to guess", nullptr, told),
                      Text::tr("Qafl can make a strong one for you."),
                      Text::tr("Fix it"),
                      toSafety};
        } else if (open && !backupsOn()) {
            advice = Advice{Note::Kind::Warning,
                      QStringLiteral("document-save-copy"),
                      Text::tr("Qafl is not keeping backups"),
                      Text::tr("With backups on, there is always an earlier copy to go back to."),
                      Text::tr("Turn on backups"),
                      [this] { emit backupSettingsRequested(); }};
        } else if (open && !locksByItself()) {
            advice = Advice{Note::Kind::Warning,
                      QStringLiteral("lock-open-alert"),
                      Text::tr("Qafl does not lock by itself"),
                      Text::tr("Let it lock when you step away from the computer."),
                      Text::tr("Set a time"),
                      [this] { emit settingsRequested(); }};
        }

        const bool any = !advice.title.isEmpty();
        m_adviceStep = advice.run;
        if (any) {
            m_advice->set(advice.kind, advice.icon, advice.title, advice.detail);
            m_advice->setMainButton(advice.step);
        }
        m_advice->setVisible(any);
        m_sentence->setText(any     ? Text::tr("Your vault is open. One thing is worth a minute today.")
                            : found ? Text::tr("Your vault is open. Nothing needs you today.")
                                    : Text::tr("Your vault is open."));
        refreshDates(open ? found : nullptr, open, told);
    }

    // The rows under the note: what expires next, what else waits in Safety, and the newest backup. "told" is how
    // many items the note already speaks for, so Safety's row counts only the rest.
    void Widget::refreshDates(const Watchtower::Report* found, bool open, int told)
    {
        m_dates->clearRows();
        if (!open) {
            return;
        }
        const auto addRow = [this](const char* objectName, const QString& icon, const QString& text) {
            auto* row = new ListRow(m_dates);
            row->setObjectName(QLatin1String(objectName));
            row->setGlyph(icon);
            row->setWords(text);
            row->setEnd(ListRow::End::Arrow);
            row->installEventFilter(this);
            m_dates->addRow(row);
            return row;
        };
        if (found) {
            const Watchtower::Item* soonest = nullptr;
            for (const auto category : {Category::Expired, Category::Expiring}) {
                for (const auto& item : found->of(category)) {
                    if (item.entry
                        && (!soonest
                            || item.entry->timeInfo().expiryTime() < soonest->entry->timeInfo().expiryTime())) {
                        soonest = &item;
                    }
                }
            }
            if (soonest) {
                const auto days = static_cast<int>(
                    Clock::currentDateTime().date().daysTo(soonest->entry->timeInfo().expiryTime().toLocalTime().date()));
                const QString title =
                    isolateBidi(readSafeDisplay(soonest->entry.data(), this, Metrics::s(TilePictureSide)).title);
                auto* row = addRow("qaflHomeExpiry",
                                   QStringLiteral("clock"),
                                   days < 0    ? Text::tr("%1 has expired").arg(title)
                                   : days == 0 ? Text::tr("%1 expires today").arg(title)
                                               : Text::tr("%1 expires in %n day(s)", nullptr, days).arg(title));
                connect(row,
                        &QAbstractButton::clicked,
                        this,
                        [this, entry = QPointer<Entry>(soonest->entry)] {
                            if (entry) {
                                emit entryOpenRequested(entry);
                            }
                        });
            }
            const int rest = found->uniqueAttention - told;
            if (rest > 0) {
                auto* row = addRow("qaflHomeOpenSafety",
                                   QStringLiteral("health"),
                                   told > 0 ? Text::tr("%n more item(s) to look at in Safety", nullptr, rest)
                                            : Text::tr("%n item(s) to look at in Safety", nullptr, rest));
                connect(row, &QAbstractButton::clicked, this, [this] { emit safetyCheckRequested(); });
            }
        }
        if (backupsOn() && !m_lastBackup.isEmpty()) {
            auto* row = addRow("qaflHomeBackup", QStringLiteral("view-history"), m_lastBackup);
            connect(row, &QAbstractButton::clicked, this, &Widget::backupSettingsRequested);
        }
    }

    // Looks for the newest backup beside the window, never in its way.
    void Widget::refreshLastBackup()
    {
        const quint64 scan = ++m_backupScan;
        const auto database = m_database && !m_database->isLocked() ? m_database->database() : nullptr;
        const QString vault = database ? database->filePath() : QString();
        if (!isVisible() || vault.isEmpty() || !backupsOn()) {
            return;
        }
        const QString pattern = config()->get(Config::BackupFilePathPattern).toString();
        auto* watcher = new QFutureWatcher<QDateTime>(this);
        connect(watcher, &QFutureWatcher<QDateTime>::finished, this, [this, watcher, scan] {
            watcher->deleteLater();
            if (scan != m_backupScan) {
                return;
            }
            const auto newest = watcher->result();
            const QString text = newest.isValid() ? whenText(newest) : QString();
            if (text != m_lastBackup) {
                m_lastBackup = text;
                refreshAdvice();
            }
        });
        watcher->setFuture(QtConcurrent::run([vault, pattern] {
            const auto found =
                Cloud::BackupNames::findBackups(vault, Tools::substituteBackupFilePath(pattern, vault));
            return found.isEmpty() ? QDateTime() : found.first().lastModified();
        }));
    }

    void Widget::rebuildTiles()
    {
        const auto database =
            (m_database && !m_database->isLocked()) ? m_database->database() : QSharedPointer<Database>();
        const auto entries = recentEntries(database);
        bool same = entries.size() == m_tiles.size();
        for (qsizetype i = 0; same && i < entries.size(); ++i) {
            same = m_tiles.at(i)->entry() == entries.at(i);
        }
        if (same) {
            for (auto* tile : m_tiles) {
                tile->refresh();
            }
            return;
        }
        qDeleteAll(m_tiles);
        m_tiles.clear();
        for (auto* entry : entries) {
            auto* tile = new Tile(entry, m_tilesHost);
            tile->installEventFilter(this);
            connect(tile, &QAbstractButton::clicked, this, [this, tile] {
                if (auto* chosen = tile->entry()) {
                    emit entryOpenRequested(chosen);
                }
            });
            m_tiles.append(tile);
        }
        m_recentHeading->setVisible(!m_tiles.isEmpty());
        m_columns = 0;
        placeTiles();
    }

    void Widget::placeTiles()
    {
        const int gap = Metrics::s(Metrics::Space2);
        const int room = m_tilesHost->width();
        const int columns = qBound(1, (room + gap) / (Metrics::s(TileLeastWidth) + gap), 3);
        if (columns == m_columns || m_tiles.isEmpty()) {
            return;
        }
        m_columns = columns;
        for (auto* tile : m_tiles) {
            m_tilesGrid->removeWidget(tile);
        }
        for (int i = 0; i < 3; ++i) {
            m_tilesGrid->setColumnStretch(i, i < columns ? 1 : 0);
        }
        for (int i = 0; i < m_tiles.size(); ++i) {
            m_tilesGrid->addWidget(m_tiles.at(i), i / columns, i % columns);
            m_tiles.at(i)->show();
        }
    }

    void Widget::refreshTheme()
    {
        for (QWidget* area : {static_cast<QWidget*>(this), static_cast<QWidget*>(m_scroll), m_scroll->viewport()}) {
            auto palette = area->palette();
            const QColor surface(current().bgSurface);
            palette.setColor(QPalette::All, QPalette::Window, surface);
            palette.setColor(QPalette::All, QPalette::Base, surface);
            if (area->palette() != palette) {
                area->setPalette(palette);
            }
        }
        for (auto* tile : m_tiles) {
            tile->refresh();
        }
        m_body->update();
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
        refreshNamePrompt();
    }

    void Widget::dismissName()
    {
        m_nameEditing = false;
        Settings::setHomeNameAsked(true);
        refreshNamePrompt();
    }

    void Widget::cancelNameEdit()
    {
        m_nameEditing = false;
        m_nameEdit->setText(Settings::homeUserName());
        refreshNamePrompt();
        m_nameAdd->setFocus(Qt::TabFocusReason);
    }
} // namespace Qafl::Home
