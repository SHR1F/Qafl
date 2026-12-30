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
 */

#include "gui/qafl/quick/QaflQuickAccess.h"

#include "autotype/AutoType.h"
#include "autotype/AutoTypePlatform.h"
#include "core/Config.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/EntryAttributes.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "gui/Clipboard.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/Icons.h"
#include "gui/MainWindow.h"
#include "gui/osutils/OSUtils.h"
#include "gui/qafl/home/QaflNewItem.h"
#include "gui/qafl/quick/QaflQuickParts.h"
#include "gui/qafl/shell/QaflCommandPalette.h"
#include "gui/qafl/shell/QaflKeyboardLayout.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/qafl/shell/QaflSearchRow.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflMotion.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflType.h"

#include <QAccessible>
#include <QAction>
#include <QApplication>
#include <QCursor>
#include <QDesktopServices>
#include <QEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QRegularExpression>
#include <QScreen>
#include <QScrollArea>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QStyle>
#include <QUrl>

#include <algorithm>
#include <utility>

namespace Qafl
{
    using namespace Quick;
    using detail::itemRowHeight;
    using detail::normalized;
    using detail::publicAttribute;
    using detail::quoted;
    using detail::urlHost;
    using Metrics::s;
    using Metrics::sf;

    namespace
    {
        const QString kShortcutName(QStringLiteral("quickaccess"));
        constexpr int MaximumMatches = 6;
        constexpr int MaximumForWindow = 9;
        constexpr int CloseAfterCopyMs = 1200;

        // The panel's own measures.
        constexpr int CardWidth = 620;
        constexpr int CardPadding = 8;
        constexpr int CardRadius = 18;
        constexpr int SearchHeight = 54;
        constexpr int ShadowSide = 24;
        constexpr int ShadowTop = 12;
        constexpr int ShadowBottom = 30;

        QString keysFor(Qt::Key key)
        {
            return QKeySequence(Qt::CTRL | key).toString(QKeySequence::NativeText);
        }

        bool isProtectedTitle(const Entry* entry)
        {
            const auto* database = entry->database();
            return (database && database->metadata()->protectTitle())
                   || entry->attributes()->isProtected(EntryAttributes::TitleKey);
        }

        QString visibleUsername(const Entry* entry)
        {
            if (!entry || !entry->attributes() || config()->get(Config::GUI_HideUsernames).toBool()) {
                return {};
            }
            const auto* database = entry->database();
            const bool vaultProtected = database && database->metadata() && database->metadata()->protectUsername();
            return detail::publicUsername(entry, vaultProtected);
        }

        QString displayTitle(const Entry* entry)
        {
            if (!entry || isProtectedTitle(entry)) {
                return QaflQuickAccess::tr("(Protected)");
            }
            const QString title = entry->attributes()->value(EntryAttributes::TitleKey);
            return title.isEmpty() ? QCoreApplication::translate("Qafl::Home", "Untitled") : title;
        }

        QString hostFor(const Entry* entry)
        {
            if (!entry || !entry->attributes()) {
                return {};
            }
            const auto* database = entry->database();
            const bool vaultProtected = database && database->metadata() && database->metadata()->protectUrl();
            return urlHost(publicAttribute(entry, EntryAttributes::URLKey, vaultProtected));
        }

        // "Lumen Bank - Google Chrome" is a window of Google Chrome.
        QString programName(const QString& windowTitle)
        {
            static const QRegularExpression dash(QStringLiteral("\\s[-\\x{2013}\\x{2014}]\\s"));
            QString name = windowTitle.section(dash, -1).remove(QChar(0x200B)).trimmed();
            return name.size() > 32 ? name.left(31).trimmed() + QChar(0x2026) : name;
        }

        struct SearchTerm
        {
            QString text;
            int field = 0; // 0 any, 1 title, 2 username, 3 url, 4 tags
        };

        QList<SearchTerm> parseSearchTerms(const QString& rawQuery)
        {
            QList<SearchTerm> terms;
            const auto parts = rawQuery.split(QChar(' '), Qt::SkipEmptyParts);
            for (const auto& part : parts) {
                SearchTerm term;
                QString word = part;
                const auto lower = part.toCaseFolded();
                const auto stripPrefix = [&](const QString& prefix, int field, SearchTerm& out) {
                    if (lower.startsWith(prefix)) {
                        out.field = field;
                        word = part.mid(prefix.size());
                        return true;
                    }
                    return false;
                };
                if (!stripPrefix(QStringLiteral("title:"), 1, term)
                    && !stripPrefix(QStringLiteral("username:"), 2, term)
                    && !stripPrefix(QStringLiteral("user:"), 2, term) && !stripPrefix(QStringLiteral("url:"), 3, term)
                    && !stripPrefix(QStringLiteral("tag:"), 4, term)
                    && !stripPrefix(QStringLiteral("tags:"), 4, term)) {
                    term.field = 0;
                }
                term.text = normalized(word).remove(QLatin1Char('*'));
                if (!term.text.isEmpty()) {
                    terms.append(std::move(term));
                }
            }
            return terms;
        }

        // Where the typed words stand in a title, letter by letter.
        QList<int> marksIn(const QString& title, const QStringList& words)
        {
            QList<int> marks;
            if (words.isEmpty()) {
                return marks;
            }
            QList<int> places;
            const auto key = normalized(title, &places);
            for (const auto& word : words) {
                const auto at = key.indexOf(word);
                for (auto i = at; at >= 0 && i < at + word.size(); ++i) {
                    if (!marks.contains(places.at(i))) {
                        marks.append(places.at(i));
                    }
                }
            }
            std::sort(marks.begin(), marks.end());
            return marks;
        }
    } // namespace

    QaflQuickAccess::QaflQuickAccess(MainWindow* window)
        : QWidget(window, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::NoDropShadowWindowHint)
        , m_window(window)
        , m_closeSoon(this)
    {
        setObjectName(QStringLiteral("qaflQuickAccess"));
        setAttribute(Qt::WA_TranslucentBackground);
        setFocusPolicy(Qt::NoFocus);
        hide();

        m_registrar = [](const QString& name, const QKeySequence& sequence, bool registerShortcut, QString* error) {
            if (!registerShortcut) {
                return osUtils->unregisterGlobalShortcut(name);
            }
            if (sequence.isEmpty()) {
                if (error) {
                    *error = QaflQuickAccess::tr("No shortcut is set");
                }
                return false;
            }
            const int code = sequence[0];
            const auto key = static_cast<Qt::Key>(code & ~static_cast<int>(Qt::KeyboardModifierMask));
            const auto modifiers = static_cast<Qt::KeyboardModifiers>(code & Qt::KeyboardModifierMask);
            return osUtils->registerGlobalShortcut(name, key, modifiers, error);
        };

        m_tabs = window ? window->findChild<DatabaseTabWidget*>() : nullptr;

        buildUi();
        refreshLook();

        m_closeSoon.setSingleShot(true);
        connect(&m_closeSoon, &QTimer::timeout, this, [this] { hidePanel(); });

        connect(m_search, &QLineEdit::textChanged, this, [this] {
            if (m_showing) {
                updateResults();
            }
        });
        if (m_tabs) {
            connect(m_tabs, &DatabaseTabWidget::databaseUnlockDialogFinished, this, &QaflQuickAccess::unlockAnswered);
            // A vault that locks while the panel is open takes its items with it.
            const auto gone = [this] {
                if (m_showing) {
                    hidePanel();
                }
            };
            connect(m_tabs, &DatabaseTabWidget::databaseLocked, this, gone);
            connect(m_tabs, &DatabaseTabWidget::databaseClosed, this, gone);
        }

        installThemeRefresh(this, [this] {
            refreshLook();
            if (isVisible()) {
                placeWindow();
                updateResults();
            }
        });
    }

    QaflQuickAccess::~QaflQuickAccess()
    {
        unregisterShortcut();
    }

    void QaflQuickAccess::setGlobalShortcutRegistrar(GlobalShortcutRegistrar registrar)
    {
        m_registrar = std::move(registrar);
    }

    bool QaflQuickAccess::registerWithRegistrar(const QKeySequence& sequence, QString* error)
    {
        QString localError;
        const bool ok = m_registrar ? m_registrar(kShortcutName, sequence, true, &localError) : false;
        if (ok) {
            m_registeredSequence = sequence;
            m_lastRegistrationError.clear();
            return true;
        }
        m_lastRegistrationError = localError;
        if (error) {
            *error = localError;
        }
        return false;
    }

    void QaflQuickAccess::unregisterShortcut()
    {
        QString ignored;
        if (m_registrar) {
            m_registrar(kShortcutName, {}, false, &ignored);
        }
        m_registeredSequence = QKeySequence();
    }

    bool QaflQuickAccess::refreshRegistration(QString* error)
    {
        const bool enabled = config()->get(Config::QuickAccess_Enabled).toBool();
        if (!enabled) {
            unregisterShortcut();
            m_lastRegistrationError.clear();
            return true;
        }
        const auto sequence = QKeySequence(config()->get(Config::QuickAccess_Shortcut).toString());
        if (!sequence.isEmpty() && sequence == m_registeredSequence) {
            m_lastRegistrationError.clear();
            return true;
        }
        const auto previous = m_registeredSequence;
        if (registerWithRegistrar(sequence, error)) {
            return true;
        }
        // Keep the previous shortcut working when the OS refuses the new one.
        if (!previous.isEmpty() && previous != sequence) {
            registerWithRegistrar(previous, nullptr);
        }
        return false;
    }

    bool QaflQuickAccess::applyShortcut(const QKeySequence& sequence, QString* error)
    {
        const auto previous = m_registeredSequence;
        if (registerWithRegistrar(sequence, error)) {
            return true;
        }
        if (!previous.isEmpty() && previous != sequence) {
            registerWithRegistrar(previous, nullptr);
        }
        return false;
    }

    void QaflQuickAccess::buildUi()
    {
        // Every part is placed by arrange(), so a keystroke never waits for a layout.
        m_search = new QLineEdit(this);
        m_search->setObjectName(QStringLiteral("qaflQuickSearch"));
        m_search->setPlaceholderText(tr("Search Qafl"));
        m_search->setAccessibleName(tr("Search Qafl"));
        m_search->setFrame(false);
        m_search->setContextMenuPolicy(Qt::NoContextMenu); // a menu would take the focus and close the panel
        m_search->installEventFilter(this);
        Type::apply(m_search, Type::searchText);
        Qafl::keepTextAtStart(m_search);

        m_context = new QLabel(this);
        m_context->setObjectName(QStringLiteral("qaflQuickContext"));
        m_context->setTextFormat(Qt::PlainText);
        Type::apply(m_context, Type::caption);

        m_results = new ResultList(this);
        connect(m_results, &ResultList::ran, this, &QaflQuickAccess::runChosen);
        connect(m_results, &ResultList::chosen, this, &QaflQuickAccess::chosenChanged);

        m_actionsArea = new QScrollArea(this);
        m_actionsArea->setObjectName(QStringLiteral("qaflQuickActionsArea"));
        m_actionsArea->setFrameShape(QFrame::NoFrame);
        m_actionsArea->setFocusPolicy(Qt::NoFocus);
        m_actionsArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_actionsArea->viewport()->setAutoFillBackground(false);
        m_actionsPage = new QWidget;
        m_actionsPage->setObjectName(QStringLiteral("qaflQuickActions"));
        m_actionsPage->setAutoFillBackground(false);
        m_actionsArea->setWidget(m_actionsPage);
        m_actionsPage->setAutoFillBackground(false);
        m_actionsArea->hide();
        m_header = new ItemHeader(m_actionsPage);
        connect(m_header, &QPushButton::clicked, this, &QaflQuickAccess::showResults);

        const auto add = [this](const char* name, const char* icon, const QString& text, const QString& keys, auto run) {
            auto* row = new ActionRow(
                QLatin1String(name), QLatin1String(icon), text, keys, m_actionsPage);
            row->installEventFilter(this);
            connect(row, &QPushButton::clicked, this, run);
            m_actions.append(row);
        };
        add("qaflQuickFillButton", "auto-type", tr("Fill username and password"), tr("Enter"), [this] { fillSelected(); });
        add("qaflQuickCopyPasswordButton", "password-copy", tr("Copy password"), keysFor(Qt::Key_C), [this] {
            copyFromSelected(Motion::CopiedField::Password);
        });
        add("qaflQuickCopyUsernameButton", "username-copy", tr("Copy username"), keysFor(Qt::Key_B), [this] {
            copyFromSelected(Motion::CopiedField::Username);
        });
        add("qaflQuickCopyCodeButton", "totp", tr("Copy one-time code"), keysFor(Qt::Key_T), [this] {
            copyFromSelected(Motion::CopiedField::OneTimeCode);
        });
        add("qaflQuickOpenSiteButton", "web", tr("Open website"), keysFor(Qt::Key_O), [this] { openSelectedUrl(); });
        add("qaflQuickShowButton", "database-search", tr("Show in Qafl"), QString(), [this] { showInQafl(); });

        m_footer = new QWidget(this);
        m_footer->setObjectName(QStringLiteral("qaflQuickFooter"));
        m_actionsHint = new Hint(QStringLiteral("qaflQuickActionsHint"), tr("Tab"), tr("Actions"), m_footer);
        connect(m_actionsHint, &QPushButton::clicked, this, &QaflQuickAccess::showActions);
        m_copyHint = new Hint(QStringLiteral("qaflQuickCopyHint"), keysFor(Qt::Key_C), tr("Copy password"), m_footer);
        connect(m_copyHint, &QPushButton::clicked, this, [this] { copyFromSelected(Motion::CopiedField::Password); });
        m_backHint = new Hint(QStringLiteral("qaflQuickBackHint"), tr("Esc"), tr("Back"), m_footer);
        connect(m_backHint, &QPushButton::clicked, this, &QaflQuickAccess::showResults);
        m_closeHint = new Hint(QStringLiteral("qaflQuickCloseHint"), tr("Esc"), tr("Close"), m_footer);
        connect(m_closeHint, &QPushButton::clicked, this, [this] { hidePanel(); });

        m_bolt = new Bolt(this);
        m_bolt->raise();
    }

    void QaflQuickAccess::refreshLook()
    {
        const auto colors = current();
        auto field = m_search->palette();
        field.setColor(QPalette::Base, Qt::transparent);
        field.setColor(QPalette::Text, QColor(colors.textPrimary));
        field.setColor(QPalette::PlaceholderText, QColor(colors.textPlaceholder));
        m_search->setPalette(field);
        m_search->setStyleSheet(QStringLiteral("QLineEdit { background: transparent; border: none; padding: 0px; }"));
        m_context->setStyleSheet(QStringLiteral("QLabel { color: %1; }").arg(QColor(colors.textSecondary).name()));
        update();
    }

    // The panel and its shadow. The shadow is painted because a QGraphicsDropShadowEffect on a translucent
    // tool window never settles under the offscreen platform.
    void QaflQuickAccess::paintEvent(QPaintEvent* event)
    {
        QWidget::paintEvent(event);
        if (m_pendingActivation && m_showing) {
            // Activation requested before the platform window existed can be lost;
            // by the first paint it exists, so (re)issue activation and focus here.
            activateWindow();
            m_search->setFocus(Qt::PopupFocusReason);
            if (isActiveWindow()) {
                m_seenActive = true;
                m_pendingActivation = false;
            }
        }
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const auto colors = current();
        const qreal radius = sf(CardRadius);
        if (!isHighContrast()) {
            // Only the rim: the panel covers the rest of the shadow.
            const int inside = qCeil(radius);
            painter.save();
            painter.setClipRegion(QRegion(rect()).subtracted(m_cardRect.adjusted(inside, inside, -inside, -inside)));
            const int totalAlpha = isDark() ? 89 : 46; // 35% dark / 18% light, 30px blur spread
            constexpr int layers = 8;
            painter.setPen(Qt::NoPen);
            for (int i = layers; i >= 1; --i) {
                const qreal t = qreal(i) / layers;
                const qreal spread = sf(30) * 0.5 * t;
                painter.setBrush(QColor(0, 0, 0, qRound(totalAlpha * t / layers * 2.0)));
                painter.drawRoundedRect(QRectF(m_cardRect).adjusted(-spread, -spread * 0.6, spread, spread),
                                        radius + spread * 0.5,
                                        radius + spread * 0.5);
            }
            painter.restore();
        }
        painter.setBrush(QColor(colors.bgElevated));
        painter.setPen(QPen(QColor(isHighContrast() ? colors.borderStrong : colors.borderSubtle), 1.0));
        painter.drawRoundedRect(QRectF(m_cardRect).adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);
    }

    QString QaflQuickAccess::vaultNameFor(DatabaseWidget* widget) const
    {
        if (!widget || !widget->database()) {
            return {};
        }
        const QString name = widget->database()->metadata()->name();
        if (!name.isEmpty()) {
            return name;
        }
        const QString fileName = widget->displayFileName();
        return fileName.isEmpty() ? tr("New Database") : fileName;
    }

    void QaflQuickAccess::collectUnlocked()
    {
        m_unlockedDatabases.clear();
        m_unlockedWidgets.clear();
        if (!m_window) {
            return;
        }
        for (auto* widget : m_window->getOpenDatabases()) {
            if (widget && !widget->isLocked() && widget->database() && widget->database()->rootGroup()) {
                m_unlockedWidgets.append(widget);
                m_unlockedDatabases.append(widget->database());
            }
        }
    }

    DatabaseWidget* QaflQuickAccess::firstUnlockedWidget() const
    {
        if (m_tabs && m_tabs->currentDatabaseWidget() && !m_tabs->currentDatabaseWidget()->isLocked()) {
            return m_tabs->currentDatabaseWidget();
        }
        return m_unlockedWidgets.isEmpty() ? nullptr : m_unlockedWidgets.first().data();
    }

    DatabaseWidget* QaflQuickAccess::widgetFor(const Entry* entry) const
    {
        for (const auto& widget : m_unlockedWidgets) {
            if (widget && !widget->isLocked() && widget->database().data() == entry->database()) {
                return widget;
            }
        }
        return nullptr;
    }

    void QaflQuickAccess::rebuildIndex()
    {
        m_index.clear();
        m_index.reserve(1024);
        const bool hideUsernames = config()->get(Config::GUI_HideUsernames).toBool();
        for (const auto& database : std::as_const(m_unlockedDatabases)) {
            const auto* metadata = database->metadata();
            const bool protectTitle = metadata->protectTitle();
            const bool protectUsername = hideUsernames || metadata->protectUsername();
            const bool protectUrl = metadata->protectUrl();
            for (auto* entry : database->rootGroup()->entriesRecursive()) {
                if (!entry || entry->isRecycled()) {
                    continue;
                }
                IndexedEntry item;
                item.entry = entry;
                item.titleKey = normalized(publicAttribute(entry, EntryAttributes::TitleKey, protectTitle));
                item.usernameKey = normalized(detail::publicUsername(entry, protectUsername));
                item.urlKey = normalized(urlHost(publicAttribute(entry, EntryAttributes::URLKey, protectUrl)));
                for (const auto& tag : entry->tagList()) {
                    item.tagKeys.append(normalized(tag));
                }
                m_index.append(std::move(item));
            }
        }
    }

    // Nothing of a vault stays behind in a closed panel.
    void QaflQuickAccess::forget()
    {
        m_index.clear();
        m_windowMatches.clear();
        m_unlockedDatabases.clear();
        m_results->setRows({});
        m_header->setItem({});
        const QSignalBlocker blocker(m_search);
        m_search->clear();
    }

    Entry* QaflQuickAccess::selectedEntry() const
    {
        const auto* row = m_results->chosenRow();
        return row ? row->entry.data() : nullptr;
    }

    QStringList QaflQuickAccess::resultTitles() const
    {
        QStringList titles;
        for (const auto& row : m_results->rows()) {
            if (row.kind == Row::Kind::Item) {
                titles.append(row.title);
            }
        }
        return titles;
    }

    bool QaflQuickAccess::isShowingActions() const
    {
        return !m_actionsArea->isHidden();
    }

    Row QaflQuickAccess::rowFor(Entry* entry, const QString& sequence, const QStringList& marked) const
    {
        Row row;
        row.entry = entry;
        row.sequence = sequence;
        if (isProtectedTitle(entry)) {
            row.title = tr("(Protected)");
        } else {
            row.title = entry->attributes()->value(EntryAttributes::TitleKey);
            row.highlights = marksIn(row.title, marked);
            if (row.title.isEmpty()) {
                row.title = QCoreApplication::translate("Qafl::Home", "Untitled");
            }
        }
        row.username = visibleUsername(entry);
        row.host = hostFor(entry);
        return row;
    }

    // Before anything is typed: what belongs to the window behind the panel, or else what was used last.
    QList<Row> QaflQuickAccess::suggestedRows() const
    {
        QList<Row> rows;
        for (const auto& match : m_windowMatches) {
            if (match.first && rows.size() < MaximumForWindow) {
                rows.append(rowFor(match.first, match.second));
            }
        }
        if (!rows.isEmpty()) {
            return rows;
        }
        std::vector<Entry*> recent;
        recent.reserve(m_index.size());
        for (const auto& indexed : m_index) {
            if (indexed.entry) {
                recent.push_back(indexed.entry.data());
            }
        }
        const auto count = std::min<std::size_t>(recent.size(), MaximumMatches);
        std::partial_sort(recent.begin(), recent.begin() + count, recent.end(), [](const Entry* a, const Entry* b) {
            return a->timeInfo().lastAccessTime() > b->timeInfo().lastAccessTime();
        });
        for (std::size_t i = 0; i < count; ++i) {
            rows.append(rowFor(recent.at(i), recent.at(i)->effectiveAutoTypeSequence()));
        }
        return rows;
    }

    QList<Row> QaflQuickAccess::matchingRows(const QString& query) const
    {
        const auto terms = parseSearchTerms(query);
        if (terms.isEmpty()) {
            return {};
        }
        struct Scored
        {
            Entry* entry = nullptr;
            int score = 0;
            int order = 0;
        };
        std::vector<Scored> scored;
        for (int i = 0; i < m_index.size(); ++i) {
            const auto& indexed = m_index.at(i);
            int score = 0;
            for (const auto& term : terms) {
                int best = -1;
                const auto count = [&best](bool hit, int value) {
                    if (hit) {
                        best = qMax(best, value);
                    }
                };
                if (term.field == 0 || term.field == 1) {
                    const auto at = indexed.titleKey.indexOf(term.text);
                    count(at >= 0, at == 0 ? 120 : 100);
                }
                if (best < 100) {
                    if (term.field == 0 || term.field == 2) {
                        count(indexed.usernameKey.contains(term.text), 60);
                    }
                    if (term.field == 0 || term.field == 3) {
                        count(indexed.urlKey.contains(term.text), 40);
                    }
                    if (term.field == 0 || term.field == 4) {
                        count(std::any_of(indexed.tagKeys.cbegin(),
                                          indexed.tagKeys.cend(),
                                          [&term](const QString& tag) { return tag.contains(term.text); }),
                              30);
                    }
                }
                if (best < 0) {
                    score = -1;
                    break;
                }
                score += best;
            }
            if (score >= 0 && indexed.entry) {
                scored.push_back({indexed.entry, score, i});
            }
        }
        const auto count = std::min<std::size_t>(scored.size(), MaximumMatches);
        std::partial_sort(scored.begin(), scored.begin() + count, scored.end(), [](const Scored& a, const Scored& b) {
            return a.score != b.score ? a.score > b.score : a.order < b.order;
        });

        QStringList marked;
        for (const auto& term : terms) {
            if (term.field <= 1) {
                marked.append(term.text);
            }
        }
        QList<Row> rows;
        for (std::size_t i = 0; i < count; ++i) {
            auto* entry = scored.at(i).entry;
            // What this window needs typed, when the item was made for it.
            const auto match = std::find_if(m_windowMatches.cbegin(), m_windowMatches.cend(), [entry](const auto& each) {
                return each.first == entry;
            });
            rows.append(rowFor(
                entry, match != m_windowMatches.cend() ? match->second : entry->effectiveAutoTypeSequence(), marked));
        }
        return rows;
    }

    QList<Row> QaflQuickAccess::rowsFor(const QString& query)
    {
        const auto say = [](const QString& title, const QString& detail) {
            Row row;
            row.kind = Row::Kind::Nothing;
            row.title = title;
            row.detail = detail;
            return row;
        };
        const auto offer = [](const QString& title, const char* icon, std::function<void()> run) {
            Row row;
            row.kind = Row::Kind::Command;
            row.title = title;
            row.icon = icons()->icon(QLatin1String(icon));
            row.run = std::move(run);
            return row;
        };
        if (m_unlockedDatabases.isEmpty()) {
            return {say(tr("No vault is open"), tr("Open one in Qafl, then search it from anywhere.")),
                    offer(tr("Open Qafl"), "object-locked", [this] {
                        hidePanel();
                        if (m_window) {
                            m_window->bringToFront();
                        }
                    })};
        }
        auto rows = query.isEmpty() ? suggestedRows() : matchingRows(query);
        if (!rows.isEmpty()) {
            return rows;
        }
        if (query.isEmpty()) {
            return {say(tr("No items yet"), tr("What you save in Qafl can be found here from any program.")),
                    offer(tr("New item"), "entry-new", [this] { createItem({}); })};
        }
        // The keyboard may have been on the other language.
        for (const auto& reading : otherLayout(query)) {
            rows = matchingRows(reading);
            if (!rows.isEmpty()) {
                Row note;
                note.kind = Row::Kind::Note;
                note.title = QaflCommandPalette::tr(
                                 "Nothing for “%1”. Showing “%2”, the same keys in the other language.")
                                 .arg(quoted(query), quoted(reading));
                rows.prepend(note);
                return rows;
            }
        }
        return {say(QaflCommandPalette::tr("Nothing matches “%1”").arg(quoted(query)),
                    QaflCommandPalette::tr("Qafl looked in titles, usernames, websites and tags.")),
                offer(QaflCommandPalette::tr("New item “%1”").arg(query), "entry-new", [this, query] {
                    createItem(query);
                })};
    }

    void QaflQuickAccess::updateResults()
    {
        // Whoever goes on typing after a copy is not done yet.
        m_closeSoon.stop();
        m_bolt->quiet();
        m_results->setRows(rowsFor(m_search->text().trimmed()));
        m_actionsArea->hide();
        m_results->show();
        chosenChanged();
        arrange();
    }

    // The foot of the panel only offers what the chosen row can do.
    void QaflQuickAccess::chosenChanged()
    {
        const auto* entry = selectedEntry();
        const bool actions = isShowingActions();
        m_actionsHint->setVisible(entry && !actions);
        m_copyHint->setVisible(entry && !actions && !entry->password().isEmpty());
        m_closeHint->setVisible(!actions);
        m_backHint->setVisible(actions);
        int x = s(6);
        for (auto* hint : {m_actionsHint, m_copyHint, m_backHint, m_closeHint}) {
            if (hint->isHidden()) {
                continue;
            }
            const auto size = hint->sizeHint();
            hint->setGeometry(QStyle::visualRect(layoutDirection(),
                                                 m_footer->rect(),
                                                 QRect({x, (m_footer->height() - size.height()) / 2}, size)));
            x += size.width() + s(6);
        }
    }

    void QaflQuickAccess::showActions()
    {
        const auto* row = m_results->chosenRow();
        if (!row || !row->entry) {
            return;
        }
        const auto* entry = row->entry.data();
        const auto* attributes = entry->attributes();
        m_header->setItem(*row);
        const auto offer = [this](const char* name, bool offered) {
            m_actionsPage->findChild<ActionRow*>(QLatin1String(name))->setVisible(offered);
        };
        const bool hasPassword = !entry->password().isEmpty();
        const bool hasUsername = !attributes->value(EntryAttributes::UserNameKey).isEmpty();
        auto* fill = m_actions.first();
        fill->setText(hasPassword && hasUsername ? tr("Fill username and password") : tr("Fill"));
        offer("qaflQuickFillButton", true);
        offer("qaflQuickCopyPasswordButton", hasPassword);
        offer("qaflQuickCopyUsernameButton", hasUsername);
        offer("qaflQuickCopyCodeButton", entry->hasValidTotp());
        offer("qaflQuickOpenSiteButton", !attributes->value(EntryAttributes::URLKey).isEmpty());
        offer("qaflQuickShowButton", true);
        m_results->hide();
        m_actionsArea->show();
        arrange();
        chosenChanged();
        focusAction(0);
    }

    void QaflQuickAccess::showResults()
    {
        if (!isShowingActions()) {
            return;
        }
        m_search->setFocus(Qt::OtherFocusReason);
        m_actionsArea->hide();
        m_results->show();
        arrange();
        chosenChanged();
    }

    QList<ActionRow*> QaflQuickAccess::shownActions() const
    {
        QList<ActionRow*> shown;
        for (auto* row : m_actions) {
            if (!row->isHidden()) {
                shown.append(row);
            }
        }
        return shown;
    }

    void QaflQuickAccess::focusAction(int index)
    {
        const auto rows = shownActions();
        if (auto* row = rows.value(qBound(0, index, int(rows.size()) - 1))) {
            row->setFocus(Qt::OtherFocusReason);
            m_actionsArea->ensureWidgetVisible(row, 0, index <= 0 ? m_header->height() : 0);
        }
    }

    // The window is as high as the panel can become, and stays so while it is open: only what is painted in
    // it changes, so the search field never moves and nothing flickers as the results come and go.
    void QaflQuickAccess::placeWindow()
    {
        const auto* screen = QApplication::screenAt(QCursor::pos());
        if (!screen) {
            screen = QApplication::primaryScreen();
        }
        if (!screen) {
            return;
        }
        const QRect available = screen->availableGeometry();
        const int edge = s(8);
        const int width = qMax(qMin(s(360), available.width()),
                               qMin(s(CardWidth), available.width() - 2 * (s(ShadowSide) + edge)));
        const int screenRoom = qMax(s(120), available.height() - s(ShadowTop) - s(ShadowBottom) - 2 * edge);
        const int chrome = 2 * s(CardPadding) + s(SearchHeight) + s(4);
        const int footer = m_closeHint->sizeHint().height() + s(8);
        int actions = m_header->sizeHint().height();
        for (const auto* row : m_actions) {
            actions += row->sizeHint().height();
        }
        // On a small screen with large text the results come before the foot.
        m_footerFits = screenRoom - chrome - footer >= 3 * itemRowHeight();
        const int room = screenRoom - chrome - (m_footerFits ? footer : 0);
        m_bodyRoom = qMax(itemRowHeight(), qMin(room, qMax(MaximumMatches * itemRowHeight(), actions)));

        const int height = chrome + m_bodyRoom + (m_footerFits ? footer : 0);
        const int panelWidth = width + 2 * s(ShadowSide);
        const int panelHeight = height + s(ShadowTop) + s(ShadowBottom);
        const int x = available.left() + (available.width() - panelWidth) / 2;
        const int lowest = available.bottom() + 1 + s(ShadowBottom) - edge - panelHeight;
        const int y = qMax(available.top() + edge - s(ShadowTop),
                           qMin(available.top() + qRound(available.height() * 0.2) - s(ShadowTop), lowest));
        setGeometry(x, y, panelWidth, panelHeight);
        m_cardRect = QRect(s(ShadowSide), s(ShadowTop), width, height);
        arrange();
    }

    void QaflQuickAccess::arrange()
    {
        const QRect inside = m_cardRect.adjusted(s(CardPadding), s(CardPadding), -s(CardPadding), 0);
        const auto visual = [this](const QRect& logical) { return QStyle::visualRect(layoutDirection(), m_cardRect, logical); };

        const QRect searchRow(inside.left() + s(6), inside.top(), inside.width() - s(12), s(SearchHeight));
        m_bolt->setGeometry(visual(searchRow.adjusted(-s(4), 0, 0, 0)));
        const int contextWidth = m_context->text().isEmpty() ? 0 : qMin(m_context->sizeHint().width(), searchRow.width() * 2 / 5);
        const int start = searchRow.left() + s(32 + 12);
        const int end = searchRow.right() - (contextWidth ? contextWidth + s(12) : 0) - s(6);
        m_search->setGeometry(visual(QRect(start, searchRow.top(), end - start + 1, searchRow.height())));
        m_context->setGeometry(
            visual(QRect(searchRow.right() - s(6) - contextWidth + 1, searchRow.top(), contextWidth, searchRow.height())));

        const int top = searchRow.bottom() + 1 + s(4);
        int height = 0;
        if (isShowingActions()) {
            int y = 0;
            const auto place = [&](QWidget* row) {
                const int next = row->sizeHint().height();
                row->setGeometry(0, y, inside.width(), next);
                y += next;
            };
            place(m_header);
            for (auto* row : shownActions()) {
                place(row);
            }
            m_actionsPage->resize(inside.width(), y);
            height = qMin(y, m_bodyRoom);
            m_actionsArea->setGeometry(inside.left(), top, inside.width(), height);
        } else {
            height = m_results->heightFor(inside.width(), m_bodyRoom);
            m_results->setGeometry(inside.left(), top, inside.width(), height);
        }

        int bottom = top + height;
        m_footer->setVisible(m_footerFits);
        if (m_footerFits) {
            const int footer = m_closeHint->sizeHint().height() + s(8);
            m_footer->setGeometry(inside.left(), bottom, inside.width(), footer);
            bottom += footer;
        }
        const int cardHeight = bottom + s(CardPadding) - m_cardRect.top();
        if (cardHeight != m_cardRect.height()) {
            m_cardRect.setHeight(cardHeight);
            update();
        }
    }

    void QaflQuickAccess::showForActiveWindow()
    {
        // A question that is already open, like the unlock window, comes first.
        if (auto* question = QApplication::activeModalWidget()) {
            question->raise();
            question->activateWindow();
            return;
        }
        QString title;
        WId window = 0;
        if (autoType() && autoType()->platform()) {
            window = autoType()->platform()->activeWindow();
            title = autoType()->platform()->activeWindowTitle();
        }
        showForWindowTitle(title, window);
    }

    void QaflQuickAccess::showForWindowTitle(const QString& windowTitle, WId window)
    {
        m_windowTitle = windowTitle;
        m_windowId = window;
        m_unlockedHere.clear();
        if (auto* active = QApplication::activeWindow(); active && active != this) {
            m_previousWindow = active;
        }

        // Focus returns to the captured window on close/Fill; remember the pre-panel widget.
        if (auto* focused = QApplication::focusWidget()) {
            if (focused->window() && focused->window() != this) {
                m_previousWindow = focused->window();
                m_previousFocusWidget = focused;
            }
        }

        collectUnlocked();
        if (m_unlockedDatabases.isEmpty() && askToUnlock()) {
            return;
        }
        present();
    }

    bool QaflQuickAccess::askToUnlock()
    {
        const auto widgets = m_window ? m_window->getOpenDatabases() : QList<DatabaseWidget*>();
        if (!m_tabs || std::none_of(widgets.cbegin(), widgets.cend(), [](const DatabaseWidget* widget) {
                return widget && widget->isLocked();
            })) {
            return false;
        }
        m_unlocking = true;
        m_tabs->unlockAnyDatabaseInDialog(DatabaseOpenDialog::Intent::None);
        return true;
    }

    void QaflQuickAccess::unlockAnswered(bool accepted, DatabaseWidget* widget)
    {
        if (!std::exchange(m_unlocking, false)) {
            return;
        }
        if (!accepted) {
            restoreCapturedWindow();
            return;
        }
        m_unlockedHere = widget;
        // The vault itself opens right after this signal.
        QTimer::singleShot(0, this, [this] {
            collectUnlocked();
            present();
        });
    }

    void QaflQuickAccess::present()
    {
        m_windowMatches.clear();
        if (!m_unlockedDatabases.isEmpty() && autoType()) {
            m_windowMatches = autoType()->matchesForWindowTitle(m_unlockedDatabases, m_windowTitle);
        }
        rebuildIndex();

        const auto program = m_windowMatches.isEmpty() ? QString() : programName(m_windowTitle);
        if (!program.isEmpty()) {
            m_context->setText(tr("For %1").arg(QStringLiteral("\u2068%1\u2069").arg(program)));
        } else {
            QStringList names;
            for (const auto& widget : std::as_const(m_unlockedWidgets)) {
                names.append(vaultNameFor(widget));
            }
            m_context->setText(names.join(QStringLiteral(" \u00b7 ")));
        }
        m_context->setToolTip(m_context->text());

        {
            const QSignalBlocker blocker(m_search);
            m_search->clear();
        }
        m_showing = true;
        m_seenActive = false;
        m_pendingActivation = true;
        m_showTimer.start();
        ++m_activationGeneration; // invalidate any pending deferred-deactivation check

        if (layoutDirection() != (m_window ? m_window->layoutDirection() : QApplication::layoutDirection())) {
            setLayoutDirection(m_window ? m_window->layoutDirection() : QApplication::layoutDirection());
        }
        placeWindow();
        updateResults();

        show();
        Motion::showPalette(this);
        activateWindow();
        if (isActiveWindow()) {
            m_seenActive = true;
        }
        m_search->setFocus(Qt::PopupFocusReason);
    }

    void QaflQuickAccess::showEvent(QShowEvent* event)
    {
        QWidget::showEvent(event);
        if (m_showing) {
            // Activation requested before the window was exposed can be lost on
            // some platforms; re-issue it (and the search focus) once visible.
            activateWindow();
            if (isActiveWindow()) {
                m_seenActive = true;
            }
            m_search->setFocus(Qt::PopupFocusReason);
        }
    }

    void QaflQuickAccess::changeEvent(QEvent* event)
    {
        QWidget::changeEvent(event);
        if (event->type() != QEvent::ActivationChange) {
            return;
        }
        ++m_activationGeneration;
        if (isActiveWindow()) {
            m_seenActive = true;
            m_pendingActivation = false;
            return;
        }
        // Ignore the transient deactivation during show(), before activation settles
        // (asynchronous on some platforms); only a deactivation after the panel has
        // actually been active counts as losing focus. Defer the decision one event
        // loop turn so queued activation changes from window setup can settle first.
        if (!m_seenActive || !m_showing || !isVisible() || QApplication::activeWindow() == this
            || QGuiApplication::focusWindow() == windowHandle()) {
            return;
        }
        const int generation = m_activationGeneration;
        QTimer::singleShot(0, this, [this, generation] {
            // The short settle window right after show() must not close a freshly
            // opened panel: queued activations from the previous close's focus
            // restore can still be delivered during it.
            if (m_showTimer.elapsed() < 150) {
                return;
            }
            // A main-window activation landing on exactly the widget the previous
            // close restored focus to is that restore's queued activation arriving
            // late, not the user switching away: re-assert the panel instead.
            if (m_window && QApplication::activeWindow() == m_window.data() && m_previousFocusWidget
                && QApplication::focusWidget() == m_previousFocusWidget) {
                activateWindow();
                m_search->setFocus(Qt::PopupFocusReason);
                return;
            }
            if (generation == m_activationGeneration && m_seenActive && m_showing && isVisible() && !isActiveWindow()
                && QApplication::activeWindow() != this && QGuiApplication::focusWindow() != windowHandle()) {
                hideAndRestoreFocus();
            }
        });
    }

    void QaflQuickAccess::restoreCapturedWindow()
    {
        if (m_windowId != 0 && autoType() && autoType()->platform()) {
            autoType()->platform()->raiseWindow(m_windowId);
            return;
        }
        if (!m_previousWindow) {
            return;
        }
        if (m_previousWindow == m_window) {
            // The main window was active before the panel. Activating it synchronously
            // re-enters through QApplication::applicationActivated -> bringToFront ->
            // activateWindow, so hand focus back to the previous widget instead.
            if (m_previousFocusWidget && m_previousFocusWidget->window() == m_window) {
                m_previousFocusWidget->setFocus(Qt::OtherFocusReason);
                return;
            }
            QPointer<MainWindow> window = m_window;
            QTimer::singleShot(0, this, [window] {
                if (window) {
                    window->activateWindow();
                }
            });
            return;
        }
        // Defer: activating another window from inside key-event dispatch (or a
        // activation-change handler) can re-enter activation handling synchronously.
        QPointer<QWidget> previous = m_previousWindow;
        QTimer::singleShot(0, this, [previous] {
            if (previous) {
                previous->activateWindow();
            }
        });
    }

    void QaflQuickAccess::hideAndRestoreFocus()
    {
        if (!isVisible()) {
            return;
        }
        m_showing = false;
        ++m_activationGeneration;
        m_closeSoon.stop();
        hide();
        m_bolt->quiet();
        forget();
        restoreCapturedWindow();
    }

    void QaflQuickAccess::hidePanel()
    {
        hideAndRestoreFocus();
    }

    void QaflQuickAccess::runChosen()
    {
        const auto* row = m_results->chosenRow();
        if (!row) {
            return;
        }
        if (row->run) {
            const auto run = row->run; // the row is gone once the panel closes
            run();
        } else {
            fillSelected();
        }
    }

    void QaflQuickAccess::fillSelected()
    {
        const auto* row = m_results->chosenRow();
        if (!row || !row->entry) {
            return;
        }
        const QString sequence = row->sequence;
        if (sequence.isEmpty()) {
            showResults();
            say(tr("Filling is turned off for this item"));
            return;
        }
        const QPointer<Entry> entry(row->entry);
        const auto unlockedHere = m_unlockedHere;
        hideAndRestoreFocus();
        // Same execution entry point DatabaseWidget uses for a chosen sequence; the panel
        // is hidden and the captured window focused first, exactly as after dialog accept
        // (where the match is delivered over a queued connection). Deferring also keeps
        // the typing delays out of the key-event dispatch that triggered Fill.
        QTimer::singleShot(0, this, [entry, sequence, unlockedHere] {
            if (entry && autoType()) {
                autoType()->performAutoTypeWithSequence(entry.data(), sequence);
            }
            if (unlockedHere && !unlockedHere->isLocked() && config()->get(Config::Security_RelockAutoType).toBool()) {
                unlockedHere->lock();
            }
        });
    }

    void QaflQuickAccess::copyFromSelected(Motion::CopiedField field)
    {
        const auto* entry = selectedEntry();
        if (!entry) {
            return;
        }
        QString value;
        switch (field) {
        case Motion::CopiedField::Password: value = entry->resolveMultiplePlaceholders(entry->password()); break;
        case Motion::CopiedField::Username: value = entry->resolveMultiplePlaceholders(entry->username()); break;
        case Motion::CopiedField::OneTimeCode: value = entry->hasValidTotp() ? entry->totp() : QString(); break;
        default: break;
        }
        if (value.isEmpty()) {
            return;
        }
        clipboard()->setText(value);
        say(Motion::copiedText(field));
        m_closeSoon.start(CloseAfterCopyMs);
    }

    void QaflQuickAccess::say(const QString& text)
    {
        m_bolt->say(text);
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
        if (QAccessible::isActive()) {
            QAccessibleAnnouncementEvent announcement(this, text);
            QAccessible::updateAccessibility(&announcement);
        }
#endif
    }

    void QaflQuickAccess::openSelectedUrl()
    {
        auto* entry = selectedEntry();
        if (!entry) {
            return;
        }
        const QString raw = entry->resolveMultiplePlaceholders(entry->url());
        if (raw.isEmpty()) {
            return;
        }
        // A command or another vault: the vault view asks first and opens it, as everywhere else.
        if (raw.startsWith(QLatin1String("cmd://")) || raw.startsWith(QLatin1String("kdbx://"))) {
            if (const QPointer<DatabaseWidget> owner = widgetFor(entry)) {
                const QPointer<Entry> entryGuard(entry);
                hidePanel();
                QTimer::singleShot(0, this, [owner, entryGuard] {
                    if (owner && entryGuard && !owner->isLocked()) {
                        owner->openUrlForEntry(entryGuard.data());
                    }
                });
            }
            return;
        }
        QUrl url(raw);
        // "nas.local:5001" has a port, but parses as a scheme.
        static const QRegularExpression hostAndPort(QStringLiteral(R"(^[^/:]+:\d{1,5}(?:[/?#]|$))"));
        if (url.scheme().isEmpty() || hostAndPort.match(raw).hasMatch()) {
            url = QUrl(QStringLiteral("https://") + raw);
        }
        hidePanel();
        // Launch after this key event has been dispatched and focus restored.
        QTimer::singleShot(0, this, [url] { QDesktopServices::openUrl(url); });
    }

    void QaflQuickAccess::showInQafl()
    {
        const QPointer<Entry> entry(selectedEntry());
        const QPointer<DatabaseWidget> owner(entry ? widgetFor(entry) : nullptr);
        if (!owner) {
            return;
        }
        hidePanel();
        m_window->bringToFront();
        if (owner && entry) {
            QaflCommandPalette::showItem(m_window, owner, entry);
        }
    }

    void QaflQuickAccess::createItem(const QString& title)
    {
        auto* target = firstUnlockedWidget();
        hidePanel();
        if (!target || !m_window) {
            return;
        }
        m_window->bringToFront();
        if (m_tabs) {
            m_tabs->setCurrentWidget(target);
        }
        auto* newItem = m_window->findChild<QAction*>(QStringLiteral("actionEntryNew"));
        if (title.isEmpty()) {
            if (newItem) {
                newItem->trigger();
            }
            return;
        }
        NewItem::createNamedLogin(newItem, title);
    }

    void QaflQuickAccess::mousePressEvent(QMouseEvent* event)
    {
        // The window is larger than the panel it paints: beside the panel is outside.
        if (!m_cardRect.contains(event->position().toPoint())) {
            hidePanel();
        }
    }

    bool QaflQuickAccess::eventFilter(QObject* watched, QEvent* event)
    {
        if (m_showing && isVisible() && (event->type() == QEvent::KeyPress || event->type() == QEvent::ShortcutOverride)) {
            auto* key = static_cast<QKeyEvent*>(event);
            if (handleKey(key)) {
                key->accept();
                return true;
            }
        }
        return QWidget::eventFilter(watched, event);
    }

    // A ShortcutOverride must be accepted, not just consumed, or QShortcutMap still hands the key to the
    // window's actions (Ctrl+O would open a vault). What the key does waits for its KeyPress.
    bool QaflQuickAccess::handleKey(QKeyEvent* event)
    {
        const bool act = event->type() == QEvent::KeyPress;
        const int key = event->key();
        const auto modifiers = event->modifiers() & ~Qt::KeypadModifier;
        const bool actions = isShowingActions();

        if (modifiers == Qt::ControlModifier) {
            const auto once = [&](auto run) {
                if (act && !event->isAutoRepeat()) {
                    run();
                }
                return true;
            };
            switch (key) {
            case Qt::Key_C: return once([this] { copyFromSelected(Motion::CopiedField::Password); });
            case Qt::Key_B: return once([this] { copyFromSelected(Motion::CopiedField::Username); });
            case Qt::Key_T: return once([this] { copyFromSelected(Motion::CopiedField::OneTimeCode); });
            case Qt::Key_O: return once([this] { openSelectedUrl(); });
            default: return false;
            }
        }

        if (key == Qt::Key_Backtab || (key == Qt::Key_Tab && modifiers == Qt::ShiftModifier)) {
            if (act && actions) {
                const auto rows = shownActions();
                const int at = rows.indexOf(qobject_cast<ActionRow*>(focusWidget()));
                at > 0 ? focusAction(at - 1) : showResults();
            }
            return true;
        }
        if (modifiers != Qt::NoModifier) {
            return false;
        }

        // The arrow that points back to the results in this language.
        const int back = isRightToLeft() ? Qt::Key_Right : Qt::Key_Left;
        switch (key) {
        case Qt::Key_Escape:
            if (act) {
                actions ? showResults() : hideAndRestoreFocus();
            }
            return true;
        case Qt::Key_Return:
        case Qt::Key_Enter:
            if (act && !event->isAutoRepeat()) {
                auto* row = qobject_cast<ActionRow*>(focusWidget());
                actions && row ? row->click() : runChosen();
            }
            return true;
        case Qt::Key_Up:
        case Qt::Key_Down:
        case Qt::Key_Tab: {
            const int step = key == Qt::Key_Up ? -1 : 1;
            if (!act) {
                return true;
            }
            if (actions) {
                focusAction(int(shownActions().indexOf(qobject_cast<ActionRow*>(focusWidget()))) + step);
            } else if (key == Qt::Key_Tab) {
                showActions();
            } else {
                m_results->move(step);
                chosenChanged();
            }
            return true;
        }
        case Qt::Key_PageUp:
        case Qt::Key_PageDown:
            if (act && !actions) {
                m_results->move(key == Qt::Key_PageUp ? -MaximumMatches : MaximumMatches);
                chosenChanged();
            }
            return true;
        default: break;
        }
        if (!actions) {
            return false;
        }
        if (key == back || key == Qt::Key_Backspace) {
            if (act) {
                showResults();
            }
            return true;
        }
        // Whoever goes on typing looks for something else.
        if (!event->text().isEmpty() && event->text().at(0).isPrint() && key != Qt::Key_Space) {
            if (act) {
                showResults();
                m_search->insert(event->text());
            }
            return true;
        }
        return false;
    }
} // namespace Qafl
