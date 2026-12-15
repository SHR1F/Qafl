/*
 * Copyright (C) 2026 Qafl contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gui/styles/qafl/QaflMenus.h"
#include "gui/styles/qafl/QaflMetrics.h"

#include "gui/styles/qafl/QaflMotion.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/qafl/shell/QaflLinks.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/qafl/entry/QaflSiteLogos.h"
#include "gui/styles/qafl/QaflType.h"
#include "gui/qafl/safety/QaflWatchtower.h"
#include "core/Clock.h"
#include "core/Config.h"
#include "core/Entry.h"
#include "core/Totp.h"
#include "gui/Application.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/Icons.h"
#include "gui/DatabaseWidget.h"
#include "gui/MainWindow.h"
#include "gui/entry/EntryView.h"

#include <QApplication>
#include <QCommonStyle>
#include <QDesktopServices>
#include <QEvent>
#include <QFrame>
#include <QHash>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMenu>
#include <QPainter>
#include <QPointer>
#include <QScopedValueRollback>
#include <QScreen>
#include <QSet>
#include <QStyleOptionMenuItem>
#include <QTextBoundaryFinder>
#include <QTextLayout>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidgetAction>

#ifdef Q_OS_WIN
#include <QOperatingSystemVersion>
#include <windows.h>
#endif

#include <algorithm>
#include <bit>

namespace Qafl::Menus
{
    namespace
    {
        constexpr char StateName[] = "qaflMenuState";
        constexpr int RowHeight = 32;
        constexpr int SectionHeight = 28;
        constexpr int Padding = 6;
        constexpr int Radius = 5;
        constexpr int IconColumn = 28;
        constexpr int IconSize = 16;
        constexpr int ArrowColumn = 20;
        constexpr int FilterThreshold = 10;
        constexpr int InlineStrengthMaxLength = 48;

        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(QaflMenus)
        };

        QString actionName(const QAction* action)
        {
            if (const auto* submenu = action->menu(); action->objectName().isEmpty() && submenu) {
                return submenu->objectName();
            }
            return action->objectName();
        }

        bool destructive(const QAction* action)
        {
            return action
                   && (action->objectName() == QLatin1String("actionEntryDelete")
                       || action->objectName() == QLatin1String("actionGroupDelete")
                       || action->objectName() == QLatin1String("actionGroupEmptyRecycleBin"));
        }

        struct Section
        {
            const char* title;
            QList<const char*> actions;
        };

        struct Structure
        {
            QList<Section> sections;
            QList<const char*> first;
            QList<const char*> last;
        };

        const QHash<QString, Structure>& structures()
        {
            static const QHash<QString, Structure> menus{
                {"menuEntries",
                 {{{QT_TRANSLATE_NOOP("QaflMenus", "Copy"),
                    {"actionEntryCopyUsername", "actionEntryCopyPassword", "actionEntryCopyTotp",
                     "actionEntryCopyPasswordTotp", "actionEntryCopyURL", "menuEntryCopyAttribute"}},
                   {QT_TRANSLATE_NOOP("QaflMenus", "Item"),
                    {"actionEntryAutoType", "actionEntryOpenUrl", "actionEntryEdit", "actionEntryClone",
                     "actionEntryNew", "actionEntryExpire", "menuEntryTotp", "menuTags", "actionEntryMoveUp",
                     "actionEntryMoveDown", "actionEntryRestore", "qaflGetEntryLogo", "actionEntryDownloadIcon"}},
                   {QT_TRANSLATE_NOOP("QaflMenus", "Passkeys and SSH"),
                    {"actionEntryImportPasskey", "actionEntryRemovePasskey", "actionEntryAddToAgent",
                     "actionEntryRemoveFromAgent"}}},
                  {},
                  {"actionEntryDelete"}}},
                {"menuGroups",
                 {{{QT_TRANSLATE_NOOP("QaflMenus", "Folder"),
                    {"actionGroupNew", "actionGroupEdit", "actionGroupClone", "actionGroupSortAsc",
                     "actionGroupSortDesc", "actionGroupDownloadFavicons"}}},
                  {},
                  {"actionGroupEmptyRecycleBin", "actionGroupDelete"}}},
                {"menuFile",
                 {{{QT_TRANSLATE_NOOP("QaflMenus", "Vault"),
                    {"actionDatabaseNew", "actionDatabaseOpen", "menuRecentDatabases", "actionDatabaseClose"}},
                   {QT_TRANSLATE_NOOP("QaflMenus", "Save"),
                    {"actionDatabaseSave", "actionDatabaseSaveAs", "actionDatabaseSaveBackup"}},
                   {QT_TRANSLATE_NOOP("QaflMenus", "Lock"), {"actionLockDatabase", "actionLockAllDatabases"}},
                   {QT_TRANSLATE_NOOP("QaflMenus", "Vault settings and safety"),
                    {"actionDatabaseSettings", "actionDatabaseSecurity", "actionWatchtower", "actionReports",
                     "actionEmergencySheet"}},
                   {QT_TRANSLATE_NOOP("QaflMenus", "Passkeys"), {"actionPasskeys", "actionImportPasskey"}},
                   {QT_TRANSLATE_NOOP("QaflMenus", "Import and export"),
                    {"actionDatabaseMerge", "menuRemoteSync", "actionImport", "menuExport"}}},
                  {},
                  {"actionQuit"}}},
                {"menuView",
                 {{{QT_TRANSLATE_NOOP("QaflMenus", "Window"),
                    {"actionCompactMode", "actionAlwaysOnTop", "actionAllowScreenCapture"}},
                   {QT_TRANSLATE_NOOP("QaflMenus", "Panels"),
                    {"actionShowPreviewPanel", "actionShowGroupPanel", "actionShowMenubar", "actionShowToolbar"}},
                   {QT_TRANSLATE_NOOP("QaflMenus", "Privacy"), {"actionHideUsernames", "actionHidePasswords"}}},
                  {"menuTheme"},
                  {}}},
                {"menuHelp",
                 {{{QT_TRANSLATE_NOOP("QaflMenus", "Learn"),
                    {"actionQaflHelp", "actionWatchtower", "actionGettingStarted",
                     "actionUserGuide",
                     "actionKeyboardShortcuts",
                     "actionKeyboardShortcutsGuide",
                     "actionOnlineHelp"}},
                   {QT_TRANSLATE_NOOP("QaflMenus", "About"),
                    {"actionCheckForUpdates", "actionDonate", "actionBugReport", "actionAbout"}}},
                  {},
                  {}}}
            };
            return menus;
        }

        struct MenuLabel
        {
            QString text;
            qsizetype mnemonic = -1;
        };

        MenuLabel menuLabel(const QAction* action, QStringView text, const QMenu* menu = nullptr)
        {
            if (action) {
                const auto name = actionName(action);
                if (name == QLatin1String("menuEntryCopyAttribute")) {
                    return {Text::tr("More to copy")};
                }
                if (menu && menu->objectName() == QLatin1String("qaflMoreMenu")) {
                    if (name == QLatin1String("actionDatabaseNew")) {
                        return {Text::tr("New vault…")};
                    }
                    if (name == QLatin1String("actionDatabaseOpen")) {
                        return {Text::tr("Open vault…")};
                    }
                    if (name == QLatin1String("actionSettings")) {
                        return {Text::tr("Settings…")};
                    }
                    if (name == QLatin1String("actionShowGroupPanel")) {
                        return {action->isChecked() ? Text::tr("Hide sidebar") : Text::tr("Show sidebar")};
                    }
                    if (name == QLatin1String("actionKeyboardShortcuts")) {
                        return {Text::tr("Keyboard shortcuts")};
                    }
                    if (name == QLatin1String("actionDatabaseClose")) {
                        return {Text::tr("Close vault")};
                    }
                    if (name == QLatin1String("actionQuit")) {
                        return {Text::tr("Quit")};
                    }
                }
            }
            MenuLabel label;
            for (qsizetype i = 0; i < text.size(); ++i) {
                if (text[i] == u'&') {
                    if (i + 1 < text.size() && text[i + 1] == u'&') {
                        ++i;
                    } else {
                        label.mnemonic = label.text.size();
                        continue;
                    }
                }
                label.text += text[i];
            }
            return label;
        }

        QStringView withoutShortcut(QStringView text)
        {
            const auto tab = text.indexOf(u'\t');
            return tab < 0 ? text : text.first(tab);
        }

        bool arabicMark(QChar ch)
        {
            const auto code = ch.unicode();
            return (code >= 0x0600 && code <= 0x08ff)
                   && (ch.category() == QChar::Mark_NonSpacing || ch.category() == QChar::Mark_SpacingCombining
                       || ch.category() == QChar::Mark_Enclosing);
        }

        QString fold(QStringView text, QList<qsizetype>* sourcePositions = nullptr)
        {
            QString result;
            for (qsizetype i = 0; i < text.size(); ++i) {
                auto ch = text[i];
                if (arabicMark(ch)) {
                    continue;
                }
                switch (ch.unicode()) {
                case 0x0622: // alef with madda
                case 0x0623: // alef with hamza above
                case 0x0625: ch = u'\u0627'; break;
                case 0x0629: ch = u'\u0647'; break;
                case 0x0649: ch = u'\u064a'; break;
                default: break;
                }
                result += ch.toCaseFolded();
                if (sourcePositions) {
                    sourcePositions->append(i);
                }
            }
            return result;
        }

        QString relativeTime(const QDateTime& time, const QDateTime& now)
        {
            const auto start = time.date();
            const auto end = now.date();
            int months = (end.year() - start.year()) * 12 + end.month() - start.month();
            if (months > 0 && time.addMonths(months) > now) {
                --months;
            }
            if (months >= 12) {
                return Text::tr("%n year(s) ago", nullptr, months / 12);
            }
            if (months > 0) {
                return Text::tr("%n month(s) ago", nullptr, months);
            }
            const auto minutes = time.secsTo(now) / 60;
            if (minutes >= 24 * 60) {
                return Text::tr("%n day(s) ago", nullptr, int(minutes / (24 * 60)));
            }
            if (minutes >= 60) {
                return Text::tr("%n hour(s) ago", nullptr, int(minutes / 60));
            }
            if (minutes > 0) {
                return Text::tr("%n minute(s) ago", nullptr, int(minutes));
            }
            return Text::tr("just now");
        }

        QString passwordSummary(Entry* entry, const QDateTime& now)
        {
            const auto password = entry->password();
            if (password.isEmpty()) {
                return {};
            }

            const char* strength = nullptr;
            // A reference can expand to a much longer value or require a vault search.
            if (entry->hasCachedPasswordHealth()
                || (password.size() <= InlineStrengthMaxLength && !password.contains(u'{'))) {
                switch (Watchtower::strengthOf(*entry->passwordHealth())) {
                case Watchtower::Strength::VeryWeak: strength = QT_TRANSLATE_NOOP("QaflMenus", "Very weak"); break;
                case Watchtower::Strength::Weak: strength = QT_TRANSLATE_NOOP("QaflMenus", "Weak"); break;
                case Watchtower::Strength::Good: strength = QT_TRANSLATE_NOOP("QaflMenus", "Good"); break;
                case Watchtower::Strength::Excellent: strength = QT_TRANSLATE_NOOP("QaflMenus", "Excellent"); break;
                }
            }

            const auto& history = entry->historyItems();
            for (auto it = history.crbegin(); it != history.crend(); ++it) {
                if ((*it)->password() != password) {
                    const auto time = (*it)->timeInfo().lastModificationTime();
                    if (time.isValid()) {
                        const auto age = relativeTime(time, now);
                        return strength ? Text::tr("Password: %1 · changed %2").arg(Text::tr(strength), age)
                                        : Text::tr("Password changed %1").arg(age);
                    }
                    break;
                }
            }
            const auto time = entry->timeInfo().lastModificationTime();
            if (time.isValid()) {
                const auto age = relativeTime(time, now);
                return strength ? Text::tr("Password: %1 · Item changed %2").arg(Text::tr(strength), age)
                                : Text::tr("Item changed %1").arg(age);
            }
            return strength ? Text::tr("Password: %1").arg(Text::tr(strength)) : QString{};
        }

        void drawLabel(QPainter* painter,
                       QRect rect,
                       MenuLabel label,
                       const QFont& font,
                       Qt::LayoutDirection direction,
                       const QString& query,
                       bool elide = true);

        class CaptionLabel : public QLabel
        {
        public:
            CaptionLabel(QWidget* parent, const char* name)
                : QLabel(parent)
            {
                setObjectName(QLatin1String(name));
                setTextFormat(Qt::PlainText);
                setFont(Type::caption());
            }

            QSize sizeHint() const override
            {
                auto hint = QLabel::sizeHint();
                const auto margins = contentsMargins();
                hint.setWidth(qMax(hint.width(), fontMetrics().horizontalAdvance(text()) + margins.left() + margins.right()));
                return hint;
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                QPainter painter(this);
                painter.setPen(QColor(current().textSecondary));
                drawLabel(&painter, contentsRect(), {text()}, font(), layoutDirection(), {}, false);
            }
        };

        QLabel* caption(QWidget* parent, const char* name)
        {
            return new CaptionLabel(parent, name);
        }

        class CodeRing : public QWidget
        {
        public:
            explicit CodeRing(QWidget* parent)
                : QWidget(parent)
            {
                setFixedSize(Metrics::s(14), Metrics::s(14));
            }

            void setRemaining(uint seconds, uint period)
            {
                m_fraction = qreal(seconds) / period;
                update();
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                const QRectF ring = QRectF(rect()).adjusted(1, 1, -1, -1);
                const auto colors = current();
                painter.setPen(QPen(QColor(colors.borderStrong), 1.5));
                painter.drawEllipse(ring);
                painter.setPen(QPen(QColor(colors.accent), 1.5, Qt::SolidLine, Qt::RoundCap));
                painter.drawArc(ring, 90 * 16, -qRound(m_fraction * 360 * 16));
            }

        private:
            qreal m_fraction = 1;
        };

        class ItemInfo : public QFrame
        {
        public:
            explicit ItemInfo(QWidget* parent)
                : QFrame(parent)
            {
                setObjectName("qaflMenuInfo");
                setAttribute(Qt::WA_TransparentForMouseEvents);
                auto* layout = new QVBoxLayout(this);
                layout->setContentsMargins(Metrics::margins(12, 6));
                layout->setSpacing(Metrics::s(2));
                m_password = caption(this, "qaflMenuPassword");
                layout->addWidget(m_password);
                m_codeRow = new QWidget(this);
                auto* codeLayout = new QHBoxLayout(m_codeRow);
                codeLayout->setContentsMargins(0, 0, 0, 0);
                codeLayout->setSpacing(Metrics::s(5));
                m_ring = new CodeRing(m_codeRow);
                m_code = caption(m_codeRow, "qaflMenuCode");
                codeLayout->addWidget(m_ring);
                codeLayout->addWidget(m_code, 1);
                layout->addWidget(m_codeRow);
                m_lastUsed = caption(this, "qaflMenuLastUsed");
                layout->addWidget(m_lastUsed);

                m_timer.setInterval(1000);
                m_timer.setTimerType(Qt::PreciseTimer);
                connect(&m_timer, &QTimer::timeout, this, &ItemInfo::updateCode);
            }

            bool refresh(Entry* entry)
            {
                const auto font = Type::caption();
                for (auto* line : {m_password, m_code, m_lastUsed}) {
                    line->setFont(font);
                }

                const auto now = Clock::currentDateTimeUtc();
                setLine(m_password, entry ? passwordSummary(entry, now) : QString{});
                const auto lastAccess = entry ? entry->timeInfo().lastAccessTime() : QDateTime{};
                setLine(m_lastUsed, lastAccess.isValid() ? Text::tr("Last used %1").arg(relativeTime(lastAccess, now))
                                                         : QString{});
                const auto settings = entry ? entry->totpSettings() : nullptr;
                m_period = settings ? settings->step : 0;
                m_codeRow->setVisible(m_period > 0);
                if (m_period > 0) {
                    updateCode();
                    m_timer.start();
                } else {
                    m_timer.stop();
                    m_code->clear();
                }
                return !m_password->isHidden() || !m_codeRow->isHidden() || !m_lastUsed->isHidden();
            }

            void stop()
            {
                m_timer.stop();
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                painter.setPen(Qt::NoPen);
                painter.setBrush(QColor(current().bgSurfaceAlt));
                const qreal radius = Metrics::sf(Radius);
                painter.drawRoundedRect(rect(), radius, radius);
            }

        private:
            static void setLine(QLabel* label, const QString& text)
            {
                label->setText(text);
                label->setVisible(!text.isEmpty());
            }

            void updateCode()
            {
                const auto remaining = m_period - Clock::currentSecondsSinceEpoch() % m_period;
                m_code->setText(Text::tr("Code renews in %n s", nullptr, int(remaining)));
                m_ring->setRemaining(remaining, m_period);
            }

            QLabel* m_password;
            QWidget* m_codeRow;
            QLabel* m_code;
            QLabel* m_lastUsed;
            CodeRing* m_ring;
            QTimer m_timer;
            uint m_period = 0;
        };

        void roundNativeMenu(QMenu* menu)
        {
#ifdef Q_OS_WIN
            const auto os = QOperatingSystemVersion::current();
            if (QGuiApplication::platformName() != QLatin1String("windows")
                || os.majorVersion() < 10 || (os.majorVersion() == 10 && os.microVersion() < 22000)) {
                return;
            }
            using SetWindowAttribute = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
            static const auto setWindowAttribute = [] {
                const auto library = LoadLibraryExW(L"dwmapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
                return library
                           ? std::bit_cast<SetWindowAttribute>(GetProcAddress(library, "DwmSetWindowAttribute"))
                           : nullptr;
            }();
            if (setWindowAttribute) {
                constexpr DWORD CornerPreference = 33;
                constexpr DWORD Round = 2;
                setWindowAttribute(reinterpret_cast<HWND>(menu->winId()), CornerPreference, &Round, sizeof(Round));
            }
#else
            Q_UNUSED(menu);
#endif
        }

        class FilterField : public QFrame
        {
        public:
            explicit FilterField(QWidget* parent)
                : QFrame(parent)
            {
                setObjectName("qaflMenuFilter");
                setAttribute(Qt::WA_TransparentForMouseEvents);
                auto* layout = new QHBoxLayout(this);
                layout->setContentsMargins(Metrics::margins(10, 2));
                layout->setSpacing(Metrics::s(Metrics::Space2));
                m_query = new QLineEdit(this);
                m_query->setObjectName("qaflMenuFilterText");
                m_query->setReadOnly(true);
                m_query->setFocusPolicy(Qt::NoFocus);
                m_query->setFrame(false);
                updateQueryPalette();
                m_query->setAccessibleName(Text::tr("Filter menu"));
                m_query->setMinimumWidth(0);
                layout->addWidget(m_query, 1);
                m_count = caption(this, "qaflMenuFilterCount");
                layout->addWidget(m_count);
                setFixedHeight(Metrics::s(RowHeight));
            }

            void updateQuery(const QString& query, int matches, int total)
            {
                m_query->setText(query);
                m_count->setText(Text::tr("%n of %1", nullptr, matches).arg(QLocale().toString(total)));
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                const auto colors = current();
                const qreal radius = Metrics::sf(Radius);
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                painter.setPen(Qt::NoPen);
                painter.setBrush(QColor(colors.bgElevated));
                painter.drawRoundedRect(QRectF(rect()), radius, radius);
                Painter::drawFocusRing(painter, QRectF(rect()), radius);
            }

            void changeEvent(QEvent* event) override
            {
                QFrame::changeEvent(event);
                if (m_query && (event->type() == QEvent::PaletteChange
                                || event->type() == QEvent::ApplicationPaletteChange
                                || event->type() == QEvent::StyleChange)) {
                    updateQueryPalette();
                }
            }

        private:
            void updateQueryPalette()
            {
                auto palette = m_query->palette();
                palette.setColor(QPalette::All, QPalette::Base, Qt::transparent);
                palette.setColor(QPalette::All, QPalette::Text, QColor(current().textPrimary));
                m_query->setPalette(palette);
            }

            QLineEdit* m_query = nullptr;
            QLabel* m_count;
        };

        class MenuState : public QObject
        {
        public:
            explicit MenuState(QMenu* menu, QStyle* style)
                : QObject(menu)
                , m_menu(menu)
                , m_oldStyle(menu->testAttribute(Qt::WA_SetStyle) ? menu->style() : nullptr)
                , m_oldCollapsible(menu->separatorsCollapsible())
            {
                setObjectName(QLatin1String(StateName));
                menu->setStyle(style);
                menu->installEventFilter(this);
                connect(menu, &QMenu::aboutToShow, this, &MenuState::prepare);
                connect(menu, &QMenu::aboutToHide, this, &MenuState::resetPopup);
                connect(&Settings::changes(), &Settings::Changes::uiZoomChanged, this, [this] {
                    QEvent styleChange(QEvent::StyleChange);
                    QCoreApplication::sendEvent(m_menu, &styleChange);
                });
            }

            void installSections(const Structure& structure, DatabaseTabWidget* tabs)
            {
                if (m_structure) {
                    return;
                }
                const QScopedValueRollback updating(m_updating, true);
                m_structure = &structure;
                m_menu->setSeparatorsCollapsible(true);
                for (auto* action : m_menu->actions()) {
                    m_upstream.append(action);
                }
                for (const auto& section : structure.sections) {
                    auto* header = m_menu->addSection(Text::tr(section.title));
                    header->setObjectName("qaflMenuSection");
                    m_headers.append(header);
                }
                if (!structure.last.isEmpty()) {
                    m_divider = m_menu->addSeparator();
                    m_divider->setObjectName("qaflMenuDivider");
                }
                if (tabs) {
                    m_tabs = tabs;
#ifdef KPXC_FEATURE_NETWORK
                    for (auto* action : m_menu->actions()) {
                        if (actionName(action) == QLatin1String("actionEntryDownloadIcon")) {
                            m_legacyLogoAction = action;
                            m_menu->removeAction(action);
                            break;
                        }
                    }
                    m_getLogo = new QAction(Text::tr("Get logo"), m_menu);
                    m_getLogo->setObjectName(QStringLiteral("qaflGetEntryLogo"));
                    m_getLogo->setVisible(false);
                    connect(m_getLogo, &QAction::triggered, this, [this] {
                        auto* database = m_tabs ? m_tabs->currentDatabaseWidget() : nullptr;
                        if (database && database->isEntryViewActive() && !database->isEntryEditActive()) {
                            const auto selected = database->entryView()->selectedEntries();
                            if (selected.size() == 1) {
                                SiteLogos::fetchForEntry(database, selected.constFirst());
                            }
                        }
                    });
#endif
                    m_info = new ItemInfo(m_menu);
                    m_infoRow = new QWidgetAction(m_menu);
                    m_infoRow->setObjectName("qaflMenuInfoRow");
                    m_infoRow->setDefaultWidget(m_info);
                    m_infoRow->setEnabled(false);
                    m_infoRow->setVisible(false);
                }
                arrangeSections();
            }

            void detach()
            {
                m_menu->removeEventFilter(this);
                resetPopup();
                if (m_structure) {
                    for (auto* header : m_headers) {
                        delete header;
                    }
                    delete m_divider;
                    delete m_infoRow;
#ifdef KPXC_FEATURE_NETWORK
                    delete m_getLogo;
#endif
                    for (const auto& action : m_upstream) {
                        if (action) {
                            m_menu->insertAction(nullptr, action);
                        }
                    }
                    m_menu->setSeparatorsCollapsible(m_oldCollapsible);
                }
                m_menu->setStyle(m_oldStyle);
                m_menu->setGraphicsEffect(nullptr);
            }

            bool keyboard() const
            {
                return m_keyboard;
            }

            const QString& query() const
            {
                return m_query;
            }

        protected:
            bool eventFilter(QObject*, QEvent* event) override
            {
                switch (event->type()) {
                case QEvent::Show:
                    if (!m_filterRow) {
                        m_canFilter = visibleCommands(m_menu->actions()) >= FilterThreshold;
                    }
                    roundNativeMenu(m_menu);
                    break;
                case QEvent::KeyPress:
                    if (keyPress(static_cast<QKeyEvent*>(event))) {
                        return true;
                    }
                    break;
                case QEvent::MouseMove:
                case QEvent::MouseButtonPress:
                    setKeyboard(false);
                    break;
                case QEvent::ActionAdded:
                case QEvent::ActionRemoved:
                    if (!m_updating) {
                        membershipChanged(static_cast<QActionEvent*>(event));
                    }
                    break;
                case QEvent::ActionChanged:
                    if (!m_updating) {
                        const QScopedValueRollback updating(m_updating, true);
                        refreshHeaders();
                    }
                    break;
                case QEvent::LanguageChange:
                    if (m_structure && !m_updating) {
                        const QScopedValueRollback updating(m_updating, true);
                        for (qsizetype i = 0; i < m_headers.size(); ++i) {
                            m_headers[i]->setText(Text::tr(m_structure->sections[i].title));
                        }
                    }
                    break;
                default:
                    break;
                }
                return false;
            }

        private:
            void arrangeSections()
            {
                const QScopedValueRollback updating(m_updating, true);
                QList<QAction*> order;
                QHash<QString, QAction*> named;
                QSet<QAction*> placed;
#ifdef KPXC_FEATURE_NETWORK
                if (m_getLogo) {
                    named.insert(m_getLogo->objectName(), m_getLogo);
                    placed.insert(m_legacyLogoAction);
                }
#endif
                for (const auto& action : m_upstream) {
                    if (!action || placed.contains(action)) {
                        continue;
                    }
                    if (action->isSeparator() && action->text().isEmpty()) {
                        // Leading dividers collapse in QMenu. Keeping them preserves the original action set.
                        order.append(action);
                        placed.insert(action);
                    } else {
                        const auto name = actionName(action);
                        if (!name.isEmpty() && !named.contains(name)) {
                            named.insert(name, action);
                        }
                    }
                }

                const auto take = [&named, &placed](const QList<const char*>& names) {
                    QList<QAction*> actions;
                    for (const auto* name : names) {
                        if (auto* action = named.value(QLatin1String(name))) {
                            actions.append(action);
                            placed.insert(action);
                        }
                    }
                    return actions;
                };

                if (m_infoRow) {
                    order.append(m_infoRow);
                }
                order.append(take(m_structure->first));
                const auto last = take(m_structure->last);
                m_sectionActions.clear();
                for (qsizetype i = 0; i < m_headers.size(); ++i) {
                    m_headers[i]->setText(Text::tr(m_structure->sections[i].title));
                    auto actions = take(m_structure->sections[i].actions);
                    if (i == m_headers.size() - 1) {
                        for (const auto& action : m_upstream) {
                            if (action && !placed.contains(action)) {
                                actions.append(action);
                            }
                        }
                    }
                    m_sectionActions.append(QList<QPointer<QAction>>(actions.cbegin(), actions.cend()));
                    order.append(m_headers[i]);
                    order.append(actions);
                }
                if (m_divider) {
                    order.append(m_divider);
                    order.append(last);
                }
                m_lastActions = QList<QPointer<QAction>>(last.cbegin(), last.cend());
                for (auto* action : order) {
                    m_menu->insertAction(nullptr, action);
                }
                refreshHeaders();
                m_needsArrange = false;
            }

            void refreshHeaders()
            {
                if (!m_structure) {
                    return;
                }
                const auto present = m_menu->actions();
                const auto anyVisible = [&present](const QList<QPointer<QAction>>& actions) {
                    return std::any_of(actions.cbegin(), actions.cend(), [&present](const auto& action) {
                        return action && action->isVisible() && present.contains(action);
                    });
                };
                for (qsizetype i = 0; i < m_headers.size(); ++i) {
                    m_headers[i]->setVisible(anyVisible(m_sectionActions[i]));
                }
                if (m_divider) {
                    m_divider->setVisible(anyVisible(m_lastActions));
                }
            }

            void membershipChanged(QActionEvent* event)
            {
                auto* action = event->action();
                const auto added = event->type() == QEvent::ActionAdded;
                const auto updateMembership = [&](QList<QPointer<QAction>>& order) {
                    order.removeAll(action);
                    if (added) {
                        const auto before = order.indexOf(event->before());
                        order.insert(before >= 0 ? before : order.size(), action);
                    }
                };
                if (m_structure) {
                    updateMembership(m_upstream);
                    m_needsArrange = true;
                }
                if (m_filterRow) {
                    updateMembership(m_beforeFilter);
                    QTimer::singleShot(0, this, [this] {
                        if (m_filterRow) {
                            applyFilter();
                        }
                    });
                }
            }

            void prepare()
            {
                resetPopup();
                if (m_needsArrange) {
                    arrangeSections();
                }
                if (m_info) {
                    auto* database = m_tabs ? m_tabs->currentDatabaseWidget() : nullptr;
                    const auto selected = database && !database->isLocked() ? database->entryView()->selectedEntries()
                                                                            : QList<Entry*>{};
                    m_infoRow->setVisible(m_info->refresh(selected.size() == 1 ? selected.constFirst() : nullptr));
#ifdef KPXC_FEATURE_NETWORK
                    m_getLogo->setText(Text::tr("Get logo"));
                    m_getLogo->setVisible(database && database->isEntryViewActive() && !database->isEntryEditActive()
                                          && selected.size() == 1
                                          && SiteLogos::canFetchForEntry(database, selected.constFirst()));
#endif
                }
                m_canFilter = visibleCommands(m_menu->actions()) >= FilterThreshold;
            }

            void resetPopup()
            {
                clearFilter();
                setKeyboard(false);
                if (m_info) {
                    m_info->stop();
                }
            }

            void setKeyboard(bool keyboard)
            {
                if (m_keyboard != keyboard) {
                    m_keyboard = keyboard;
                    m_menu->update();
                }
            }

            static int visibleCommands(const QList<QAction*>& actions)
            {
                return std::count_if(actions.cbegin(), actions.cend(), [](const auto* action) {
                    return action->isVisible() && !action->isSeparator() && !qobject_cast<const QWidgetAction*>(action);
                });
            }

            bool keyPress(QKeyEvent* key)
            {
                setKeyboard(true);
                if (m_filterRow && key->key() == Qt::Key_Escape) {
                    clearFilter();
                    return true;
                }
                if (m_filterRow && key->key() == Qt::Key_Backspace) {
                    QTextBoundaryFinder grapheme(QTextBoundaryFinder::Grapheme, m_input);
                    grapheme.toEnd();
                    m_input.truncate(qMax<qsizetype>(0, grapheme.toPreviousBoundary()));
                    if (m_input.isEmpty()) {
                        clearFilter();
                    } else {
                        applyFilter();
                    }
                    return true;
                }
                const auto text = key->text();
                if (!m_canFilter || (key->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))
                    || text.isEmpty() || (!m_filterRow && text.trimmed().isEmpty())
                    || !std::all_of(text.cbegin(), text.cend(), [](QChar ch) {
                           return ch.isPrint() || ch.isSurrogate();
                       })) {
                    return false;
                }
                if (!m_filterRow) {
                    const QScopedValueRollback updating(m_updating, true);
                    const auto actions = m_menu->actions();
                    for (auto* action : actions) {
                        m_beforeFilter.append(action);
                    }
                    m_filterField = new FilterField(m_menu);
                    m_filterRow = new QWidgetAction(m_menu);
                    m_filterRow->setObjectName("qaflMenuFilterRow");
                    m_filterRow->setDefaultWidget(m_filterField);
                    m_filterRow->setEnabled(false);
                    m_menu->insertAction(actions.value(0), m_filterRow);
                }
                m_input += text;
                applyFilter();
                return true;
            }

            void applyFilter()
            {
                const QScopedValueRollback updating(m_updating, true);
                m_query = fold(m_input);
                const auto shown = m_menu->actions();
                QAction* before = nullptr;
                QAction* firstMatch = nullptr;
                int total = 0;
                int matches = 0;
                for (auto it = m_beforeFilter.crbegin(); it != m_beforeFilter.crend(); ++it) {
                    auto* action = it->data();
                    if (!action) {
                        continue;
                    }
                    const bool divider = action->isSeparator() && action->text().isEmpty();
                    const bool command = !action->isSeparator() && !qobject_cast<QWidgetAction*>(action);
                    if (command && action->isVisible()) {
                        ++total;
                        const auto text = menuLabel(action, withoutShortcut(action->text()), m_menu).text;
                        if (!fold(text).contains(m_query)) {
                            m_menu->removeAction(action);
                            continue;
                        }
                        ++matches;
                        if (action->isEnabled()) {
                            firstMatch = action;
                        }
                    } else if (divider && action != m_divider) {
                        m_menu->removeAction(action);
                        continue;
                    }
                    if (!shown.contains(action)) {
                        m_menu->insertAction(before, action);
                    }
                    before = action;
                }
                m_filterField->updateQuery(m_input, matches, total);
                refreshHeaders();
                if (!m_menu->activeAction() || !m_menu->actions().contains(m_menu->activeAction())) {
                    m_menu->setActiveAction(firstMatch);
                }
                fitPopup();
                m_menu->update();
            }

            void clearFilter()
            {
                if (!m_filterRow) {
                    return;
                }
                const QScopedValueRollback updating(m_updating, true);
                const auto shown = m_menu->actions();
                QAction* before = nullptr;
                for (auto it = m_beforeFilter.crbegin(); it != m_beforeFilter.crend(); ++it) {
                    if (auto* action = it->data()) {
                        if (!shown.contains(action)) {
                            m_menu->insertAction(before, action);
                        }
                        before = action;
                    }
                }
                delete m_filterRow;
                m_filterRow = nullptr;
                m_filterField = nullptr;
                m_beforeFilter.clear();
                m_query.clear();
                m_input.clear();
                refreshHeaders();
                fitPopup();
                m_menu->update();
            }

            void fitPopup()
            {
                if (!m_menu->isVisible()) {
                    return;
                }
                const auto hint = m_menu->sizeHint();
                if (const auto* screen = m_menu->screen()) {
                    const auto avail = screen->availableGeometry();
                    m_menu->resize(hint.width(), qMin(hint.height(), avail.height()));
                } else {
                    m_menu->resize(hint);
                }
            }

            QMenu* const m_menu;
            QPointer<QStyle> m_oldStyle;
            bool m_oldCollapsible;
            const Structure* m_structure = nullptr;
            QList<QPointer<QAction>> m_upstream;
            QList<QAction*> m_headers;
            QList<QList<QPointer<QAction>>> m_sectionActions;
            QList<QPointer<QAction>> m_lastActions;
            QAction* m_divider = nullptr;
            QPointer<DatabaseTabWidget> m_tabs;
            QWidgetAction* m_infoRow = nullptr;
            ItemInfo* m_info = nullptr;
#ifdef KPXC_FEATURE_NETWORK
            QAction* m_getLogo = nullptr;
            QPointer<QAction> m_legacyLogoAction;
#endif
            QWidgetAction* m_filterRow = nullptr;
            FilterField* m_filterField = nullptr;
            QList<QPointer<QAction>> m_beforeFilter;
            QString m_input;
            QString m_query;
            bool m_updating = false;
            bool m_needsArrange = false;
            bool m_keyboard = false;
            bool m_canFilter = false;
        };

        MenuState* state(const QWidget* menu)
        {
            return menu ? static_cast<MenuState*>(menu->findChild<QObject*>(QLatin1String(StateName),
                                                                           Qt::FindDirectChildrenOnly))
                        : nullptr;
        }

        void drawLabel(QPainter* painter,
                       QRect rect,
                       MenuLabel label,
                       const QFont& font,
                       Qt::LayoutDirection direction,
                       const QString& query,
                       bool elide)
        {
            if (rect.width() <= 0) {
                return;
            }
            if (elide) {
                label.text = QFontMetrics(font).elidedText(label.text, Qt::ElideRight, rect.width());
            }
            QTextLayout layout(label.text, font);
            layout.setTextOption(textOption(direction));
            QList<QTextLayout::FormatRange> formats;
            QTextCharFormat underline;
            underline.setFontUnderline(true);
            if (label.mnemonic >= 0 && label.mnemonic < label.text.size()) {
                formats.append({int(label.mnemonic), 1, underline});
            }
            if (!query.isEmpty()) {
                QList<qsizetype> positions;
                const auto folded = fold(label.text, &positions);
                for (qsizetype offset = 0; (offset = folded.indexOf(query, offset)) >= 0; offset += query.size()) {
                    const auto start = positions[offset];
                    auto end = positions[offset + query.size() - 1] + 1;
                    while (end < label.text.size() && arabicMark(label.text[end])) {
                        ++end;
                    }
                    formats.append({int(start), int(end - start), underline});
                }
            }
            layout.setFormats(formats);
            layout.beginLayout();
            auto line = layout.createLine();
            if (line.isValid()) {
                line.setLineWidth(rect.width());
            }
            layout.endLayout();
            if (line.isValid()) {
                layout.draw(painter, QPointF(rect.left(), rect.y() + (rect.height() - line.height()) / 2), {}, rect);
            }
        }

        void drawGlyph(QPainter* painter, const QRect& rect, const QColor& color, bool check, bool rtl)
        {
            const QPointF center = QRectF(rect).center();
            painter->setPen(QPen(color, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            const qreal direction = rtl ? -1 : 1;
            const QPolygonF points = check
                ? QPolygonF{center + QPointF(Metrics::sf(-5), 0),
                            center + QPointF(Metrics::sf(-1.5), Metrics::sf(3.5)),
                            center + QPointF(Metrics::sf(5), Metrics::sf(-3.5))}
                : QPolygonF{center + QPointF(Metrics::sf(-2) * direction, Metrics::sf(-4)),
                            center + QPointF(Metrics::sf(2) * direction, 0),
                            center + QPointF(Metrics::sf(-2) * direction, Metrics::sf(4))};
            painter->drawPolyline(points);
        }

        class MenuStyle : public QCommonStyle
        {
        public:
            int pixelMetric(PixelMetric metric, const QStyleOption* option, const QWidget* widget) const override
            {
                if (metric == PM_MenuHMargin || metric == PM_MenuVMargin) {
                    return Metrics::s(Padding);
                }
                if (metric == PM_MenuPanelWidth) {
                    return 1;
                }
                if (metric == PM_SmallIconSize) {
                    return Metrics::s(IconSize);
                }
                return QCommonStyle::pixelMetric(metric, option, widget);
            }

            int styleHint(StyleHint hint, const QStyleOption* option, const QWidget* widget,
                          QStyleHintReturn* data) const override
            {
                switch (hint) {
                case SH_Menu_SupportsSections:
                case SH_Menu_Scrollable:
                case SH_Menu_SelectionWrap:
                case SH_Menu_MouseTracking:
                    return true;
                case SH_Menu_AllowActiveAndDisabled:
                case SH_Menu_FlashTriggeredItem:
                case SH_Menu_FadeOutOnHide:
                    return false;
                case SH_UnderlineShortcut:
                    return QApplication::style()->styleHint(hint, option, widget, data);
                default:
                    return QCommonStyle::styleHint(hint, option, widget, data);
                }
            }

            QSize sizeFromContents(ContentsType type, const QStyleOption* option, const QSize& contents,
                                   const QWidget* widget) const override
            {
                if (type == CT_MenuItem) {
                    if (const auto* item = qstyleoption_cast<const QStyleOptionMenuItem*>(option)) {
                        if (item->menuItemType == QStyleOptionMenuItem::Separator) {
                            return item->text.isEmpty() && item->icon.isNull()
                                       ? Metrics::size(1, 9)
                                       : QSize(QFontMetrics(Type::captionStrong()).horizontalAdvance(item->text)
                                                   + Metrics::s(24),
                                               Metrics::s(SectionHeight));
                        }
                        const QAction* action = nullptr;
                        const auto* menu = qobject_cast<const QMenu*>(widget);
                        if (menu) {
                            for (const auto* candidate : menu->actions()) {
                                if (withoutShortcut(candidate->text()) == withoutShortcut(item->text)) {
                                    action = candidate;
                                    break;
                                }
                            }
                        }
                        const auto label = menuLabel(action, withoutShortcut(item->text), menu);
                        const int textWidth = QFontMetrics(item->font).horizontalAdvance(label.text);
                        const int shortcutWidth = item->text.contains(u'\t')
                            ? QFontMetrics(Type::caption()).horizontalAdvance(item->text.section(u'\t', 1))
                            : 0;
                        const int shortcutGap = shortcutWidth > 0 ? Metrics::s(16) : 0;
                        return QSize(qMax(contents.width(), textWidth) + Metrics::s(24) + Metrics::s(IconColumn)
                                         + Metrics::s(ArrowColumn) + shortcutGap
                                         + qMax(0, shortcutWidth - item->reservedShortcutWidth),
                                     Metrics::s(RowHeight));
                    }
                }
                return QCommonStyle::sizeFromContents(type, option, contents, widget);
            }

            void drawPrimitive(PrimitiveElement element, const QStyleOption* option, QPainter* painter,
                               const QWidget* widget) const override
            {
                if (element == PE_PanelMenu) {
                    const auto colors = current();
                    painter->fillRect(option->rect, QColor(colors.borderStrong));
                    painter->fillRect(option->rect.adjusted(1, 1, -1, -1), QColor(colors.bgElevated));
                    return;
                }
                if (element != PE_FrameMenu) {
                    QCommonStyle::drawPrimitive(element, option, painter, widget);
                }
            }

            void drawControl(ControlElement element, const QStyleOption* option, QPainter* painter,
                             const QWidget* widget) const override
            {
                if (element == CE_MenuEmptyArea || element == CE_MenuHMargin || element == CE_MenuVMargin) {
                    return;
                }
                if (element == CE_MenuScroller) {
                    const auto* menu = qobject_cast<const QMenu*>(widget);
                    if (menu && menu->sizeHint().height() <= menu->height()) {
                        return;
                    }
                    const auto colors = current();
                    painter->save();
                    painter->setRenderHint(QPainter::Antialiasing);
                    painter->fillRect(option->rect, QColor(colors.bgElevated));
                    const QPointF center = QRectF(option->rect).center();
                    const qreal dir = option->state.testFlag(State_DownArrow) ? 1.0 : -1.0;
                    painter->setPen(QPen(QColor(colors.textSecondary), 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                    painter->drawPolyline(QPolygonF{center + QPointF(Metrics::sf(-4), Metrics::sf(-2) * dir),
                                                    center + QPointF(0, Metrics::sf(2) * dir),
                                                    center + QPointF(Metrics::sf(4), Metrics::sf(-2) * dir)});
                    painter->restore();
                    return;
                }
                if (element == CE_MenuItem) {
                    if (const auto* item = qstyleoption_cast<const QStyleOptionMenuItem*>(option)) {
                        drawItem(item, painter, qobject_cast<const QMenu*>(widget));
                        return;
                    }
                }
                QCommonStyle::drawControl(element, option, painter, widget);
            }

        private:
            void drawItem(const QStyleOptionMenuItem* item, QPainter* painter, const QMenu* menu) const
            {
                const auto colors = current();
                const auto rect = item->rect;
                const auto direction = menu ? menu->layoutDirection() : item->direction;
                const bool rtl = direction == Qt::RightToLeft;
                const auto visual = [direction, rect](const QRect& logical) {
                    return visualRect(direction, rect, logical);
                };
                painter->save();
                painter->setRenderHint(QPainter::Antialiasing);
                if (item->menuItemType == QStyleOptionMenuItem::Separator) {
                    if (item->text.isEmpty() && item->icon.isNull()) {
                        painter->fillRect(
                            QRect(rect.x() + Metrics::s(6), rect.center().y(), rect.width() - Metrics::s(12), 1),
                            QColor(colors.borderStrong));
                    } else {
                        painter->setPen(QColor(colors.textSecondary));
                        drawLabel(painter,
                                  visual(rect.adjusted(Metrics::s(12), 0, Metrics::s(-12), 0)),
                                  {item->text},
                                  Type::captionStrong(),
                                  direction,
                                  {});
                    }
                    painter->restore();
                    return;
                }

                const auto* action = menu ? menu->actionAt(rect.center()) : nullptr;
                const auto* menuState = state(menu);
                const bool enabled = item->state.testFlag(State_Enabled);
                const auto textColor = QColor(!enabled ? colors.textDisabled
                                              : destructive(action) ? colors.danger : colors.textPrimary);
                if (enabled && item->state.testFlag(State_Selected)) {
                    const QRectF pill = QRectF(rect).adjusted(0, 1, 0, -1);
                    const qreal radius = Metrics::sf(Radius);
                    painter->setPen(Qt::NoPen);
                    painter->setBrush(QColor(colors.bgControlHover));
                    painter->drawRoundedRect(pill, radius, radius);
                    if (menuState && (menuState->keyboard() || Settings::alwaysShowFocusRings())) {
                        Painter::drawFocusRing(*painter, pill, radius);
                    }
                }

                const int iconSide = Metrics::s(IconSize);
                const QRect iconRect = visual(QRect(rect.x() + Metrics::s(12),
                                                    rect.y() + (rect.height() - iconSide) / 2, iconSide, iconSide));
                const bool moreMenuAction = menu && menu->objectName() == QLatin1String("qaflMoreMenu") && action;
                const bool overflowMenuAction =
                    menu && menu->objectName() == QLatin1String("qaflMoreOverflowMenu") && action;
                const bool hideCheck = moreMenuAction
                                       && (action->objectName() == QLatin1String("actionShowGroupPanel")
                                           || action->objectName() == QLatin1String("actionSettings")
                                           || action->objectName() == QLatin1String("actionPasswordGenerator")
                                           || action->objectName() == QLatin1String("actionDatabaseSettings"));
                const bool focusIcon = (moreMenuAction || overflowMenuAction) && !item->checked
                                       && action->objectName() == QLatin1String("qaflFocusMode");
                if (!hideCheck && !focusIcon && item->checkType != QStyleOptionMenuItem::NotCheckable) {
                    if (item->checked) {
                        drawGlyph(painter, iconRect, textColor, true, rtl);
                    }
                } else if (!item->icon.isNull()) {
                    const auto scale = painter->device()->devicePixelRatioF();
                    auto pixmap = item->icon.pixmap(iconRect.size(), scale);
                    if (!pixmap.isNull()) {
                        QPainter tint(&pixmap);
                        tint.setCompositionMode(QPainter::CompositionMode_SourceIn);
                        tint.fillRect(pixmap.rect(), textColor);
                        tint.end();
                        const auto iconSize = pixmap.deviceIndependentSize();
                        painter->drawPixmap(QRectF(iconRect).center() - QPointF(iconSize.width() / 2, iconSize.height() / 2),
                                            pixmap);
                    }
                }
                const auto secondary = QColor(enabled ? colors.textSecondary : colors.textDisabled);
                const int arrowCol = Metrics::s(ArrowColumn);
                if (item->menuItemType == QStyleOptionMenuItem::SubMenu) {
                    drawGlyph(painter, visual(QRect(rect.right() - Metrics::s(25), rect.y(), arrowCol, rect.height())),
                              secondary, false, rtl);
                }

                const auto shortcut = item->text.section(u'\t', 1);
                const auto font = Type::caption();
                const auto shortcutWidth = qMax(item->reservedShortcutWidth,
                                                QFontMetrics(font).horizontalAdvance(shortcut));
                const auto shortcutEnd = rect.right() - Metrics::s(12) - arrowCol;
                if (!shortcut.isEmpty()) {
                    painter->setPen(secondary);
                    painter->setFont(font);
                    painter->setLayoutDirection(Qt::LeftToRight);
                    painter->drawText(visual(QRect(shortcutEnd - shortcutWidth + 1, rect.y(), shortcutWidth,
                                                   rect.height())),
                                      Qt::AlignVCenter | Qt::AlignAbsolute
                                          | (rtl ? Qt::AlignLeft : Qt::AlignRight) | Qt::TextForceLeftToRight,
                                      shortcut);
                }
                const auto labelStart = rect.x() + Metrics::s(10) + Metrics::s(IconColumn);
                auto label = menuLabel(action, withoutShortcut(item->text), menu);
                if (!styleHint(SH_UnderlineShortcut, item, menu, nullptr)) {
                    label.mnemonic = -1;
                }
                painter->setPen(textColor);
                drawLabel(painter, visual(QRect(labelStart, rect.y(),
                                               shortcutEnd - shortcutWidth - labelStart + 1, rect.height())),
                          label, item->font, direction, menuState ? menuState->query() : QString{});
                painter->restore();
            }
        };

        class MenuWatcher : public QObject
        {
        public:
            explicit MenuWatcher(QObject* parent)
                : QObject(parent)
            {
            }

            void setActive(bool active)
            {
                if (m_active == active) {
                    return;
                }
                m_active = active;
                if (active) {
                    m_animate = QApplication::isEffectEnabled(Qt::UI_AnimateMenu);
                    m_fade = QApplication::isEffectEnabled(Qt::UI_FadeMenu);
                    QApplication::setEffectEnabled(Qt::UI_AnimateMenu, false);
                    QApplication::setEffectEnabled(Qt::UI_FadeMenu, false);
                    qApp->installEventFilter(this);
                } else {
                    qApp->removeEventFilter(this);
                    QApplication::setEffectEnabled(Qt::UI_AnimateMenu, m_animate);
                    QApplication::setEffectEnabled(Qt::UI_FadeMenu, m_fade);
                }
                QList<QPointer<QMenu>> menus;
                for (auto* widget : QApplication::allWidgets()) {
                    if (auto* menu = qobject_cast<QMenu*>(widget)) {
                        menus.append(menu);
                    }
                }
                // Detaching destroys the widgets used by the added menu rows.
                for (const auto& menu : menus) {
                    if (menu && active) {
                        attach(menu);
                    } else if (auto* existing = state(menu)) {
                        existing->detach();
                        delete existing;
                    }
                }
            }

            MenuState* attach(QMenu* menu)
            {
                if (auto* existing = state(menu)) {
                    return existing;
                }
                return new MenuState(menu, &m_style);
            }

        protected:
            bool eventFilter(QObject* object, QEvent* event) override
            {
                if (event->type() == QEvent::Polish || event->type() == QEvent::Show) {
                    if (auto* menu = qobject_cast<QMenu*>(object)) {
                        attach(menu);
                    }
                }
                return false;
            }

        private:
            MenuStyle m_style;
            bool m_active = false;
            bool m_animate = false;
            bool m_fade = false;
        };

        MenuWatcher* watcher()
        {
            static QPointer<MenuWatcher> instance;
            if (!instance && qApp) {
                instance = new MenuWatcher(qApp);
            }
            return instance;
        }
    }

    QTextOption textOption(Qt::LayoutDirection direction)
    {
        QTextOption options;
        options.setTextDirection(direction);
        options.setAlignment(direction == Qt::RightToLeft ? Qt::AlignRight : Qt::AlignLeft);
        return options;
    }

    void setActive(bool active)
    {
        if (auto* menus = watcher()) {
            menus->setActive(active);
        }
    }

    namespace
    {
        struct CommandLabel
        {
            const char* name;
            const char* label;
            const char* icon = nullptr;
        };

        const CommandLabel labels[] = {
            {"menuFile", QT_TRANSLATE_NOOP("QaflMenus", "&Vault")},
            {"menuRecentDatabases", QT_TRANSLATE_NOOP("QaflMenus", "Recent vaults")},
            {"menuEntries", QT_TRANSLATE_NOOP("QaflMenus", "&Item")},
            {"menuGroups", QT_TRANSLATE_NOOP("QaflMenus", "&Folder")},
            {"menuEntryTotp", QT_TRANSLATE_NOOP("QaflMenus", "One-time code")},
            {"menuEntryCopyAttribute", QT_TRANSLATE_NOOP("QaflMenus", "More to copy")},
            {"menuTheme", nullptr, "preferences-desktop-icons"},
            {"actionDatabaseNew", QT_TRANSLATE_NOOP("QaflMenus", "&New vault…")},
            {"actionDatabaseOpen", QT_TRANSLATE_NOOP("QaflMenus", "&Open vault…")},
            {"actionDatabaseClose", QT_TRANSLATE_NOOP("QaflMenus", "&Close vault")},
            {"actionDatabaseSave", QT_TRANSLATE_NOOP("QaflMenus", "&Save vault")},
            {"actionDatabaseSaveAs", QT_TRANSLATE_NOOP("QaflMenus", "Save vault &as…")},
            {"actionDatabaseSaveBackup", QT_TRANSLATE_NOOP("QaflMenus", "Back up vault…")},
            {"actionDatabaseMerge", QT_TRANSLATE_NOOP("QaflMenus", "Merge from vault…")},
            {"actionDatabaseSettings", QT_TRANSLATE_NOOP("QaflMenus", "Vault settings…")},
            {"actionDatabaseSecurity", QT_TRANSLATE_NOOP("QaflMenus", "Vault security…")},
            {"actionReports", QT_TRANSLATE_NOOP("QaflMenus", "Advanced safety checks…")},
            {"actionLockDatabase", QT_TRANSLATE_NOOP("QaflMenus", "&Lock")},
            {"actionLockAllDatabases", QT_TRANSLATE_NOOP("QaflMenus", "Lock &all vaults")},
            {"actionEntryNew", QT_TRANSLATE_NOOP("QaflMenus", "&New item…")},
            {"actionEntryEdit", QT_TRANSLATE_NOOP("QaflMenus", "&Edit item…")},
            {"actionEntryClone", QT_TRANSLATE_NOOP("QaflMenus", "Duplicate item…")},
            {"actionEntryExpire", QT_TRANSLATE_NOOP("QaflMenus", "Expire item")},
            {"actionEntryOpenUrl", QT_TRANSLATE_NOOP("QaflMenus", "Open website")},
            {"actionEntryCopyURL", QT_TRANSLATE_NOOP("QaflMenus", "Copy website")},
            {"actionEntryCopyTotp", QT_TRANSLATE_NOOP("QaflMenus", "Copy one-time code")},
            {"actionEntryCopyPasswordTotp", QT_TRANSLATE_NOOP("QaflMenus", "Copy password and one-time code")},
            {"actionEntryTotp", QT_TRANSLATE_NOOP("QaflMenus", "Show one-time code")},
            {"actionEntryTotpQRCode", QT_TRANSLATE_NOOP("QaflMenus", "Show 2FA QR code")},
            {"actionEntrySetupTotp", QT_TRANSLATE_NOOP("QaflMenus", "Set up one-time code…")},
            {"actionEntryDownloadIcon", QT_TRANSLATE_NOOP("QaflMenus", "Get logo")},
            {"actionEntryRemovePasskey", QT_TRANSLATE_NOOP("QaflMenus", "Remove passkey"), "document-close"},
            {"actionGroupNew", QT_TRANSLATE_NOOP("QaflMenus", "&New folder…")},
            {"actionGroupEdit", QT_TRANSLATE_NOOP("QaflMenus", "&Edit folder…")},
            {"actionGroupClone", QT_TRANSLATE_NOOP("QaflMenus", "Duplicate folder…")},
            {"actionGroupDelete", QT_TRANSLATE_NOOP("QaflMenus", "&Delete folder…")},
            {"actionGroupDownloadFavicons", QT_TRANSLATE_NOOP("QaflMenus", "Get all logos…")},
            {"actionShowGroupPanel", QT_TRANSLATE_NOOP("QaflMenus", "Show sidebar"), "group-edit"},
            {"actionShowPreviewPanel", QT_TRANSLATE_NOOP("QaflMenus", "Show item details"), "entry-edit"},
            {"actionShowMenubar", nullptr, "list"},
            {"actionShowToolbar", nullptr, "configure"},
            {"actionCompactMode", nullptr, "list"},
            {"actionAlwaysOnTop", nullptr, "move-up"},
            {"actionAllowScreenCapture", nullptr, "favicon-download"},
            {"actionHideUsernames", nullptr, "username-copy"},
            {"actionHidePasswords", nullptr, "password-copy"},
            {"actionThemeAuto", nullptr, "configure"},
            {"actionThemeLight", nullptr, "password-generator"},
            {"actionThemeDark", nullptr, "preferences-desktop-icons"},
            {"actionThemeClassic", nullptr, "list"},
            {"actionImportKeePass1", QT_TRANSLATE_NOOP("QaflMenus", "KeePass 1 vault…")},
            {"actionEntryAutoTypeTOTP", QT_TRANSLATE_NOOP("QaflMenus", "Auto-Type one-time code")},
            {"actionEntryAutoTypeURL", QT_TRANSLATE_NOOP("QaflMenus", "Auto-Type website")},
            {"actionEntryAutoTypeURLEnter", QT_TRANSLATE_NOOP("QaflMenus", "Auto-Type website and Enter")},
        };

        class CommandPresentation final : public QObject
        {
        public:
            explicit CommandPresentation(MainWindow* window)
                : QObject(window)
            {
                for (const auto& label : labels) {
                    auto* action = window->findChild<QAction*>(QLatin1String(label.name));
                    if (auto* menu = window->findChild<QMenu*>(QLatin1String(label.name))) {
                        action = menu->menuAction();
                    }
                    if (action) {
                        m_actions.append({action, &label, action->text(), action->icon()});
                    }
                }
                connect(&Settings::changes(), &Settings::Changes::themeActiveChanged, this, &CommandPresentation::refresh);
                window->installEventFilter(this);
                refresh(true);
            }

        protected:
            bool eventFilter(QObject*, QEvent* event) override
            {
                if (event->type() == QEvent::LanguageChange || event->type() == QEvent::StyleChange) {
                    QTimer::singleShot(0, this, [this] {
                        if (isActive()) {
                            refresh(true);
                        }
                    });
                }
                return false;
            }

        private:
            void refresh(bool active)
            {
                for (const auto& item : m_actions) {
                    if (!item.action) {
                        continue;
                    }
                    if (item.label->label) {
                        item.action->setText(active ? Text::tr(item.label->label) : item.originalText);
                    }
                    if (item.label->icon) {
                        item.action->setIcon(active ? icons()->icon(QLatin1String(item.label->icon)) : item.originalIcon);
                    }
                }
            }

            struct Item
            {
                QPointer<QAction> action;
                const CommandLabel* label;
                QString originalText;
                QIcon originalIcon;
            };
            QList<Item> m_actions;
        };
    } // namespace

    void install(MainWindow* window, DatabaseTabWidget* tabs)
    {
        if (!isActive()) {
            return;
        }
        new CommandPresentation(window);
        if (auto* help = window->findChild<QMenu*>(QStringLiteral("menuHelp"))) {
            auto* qaflHelp = help->addAction(icons()->icon("system-help"), Text::tr("Qafl help"));
            qaflHelp->setObjectName(QStringLiteral("actionQaflHelp"));
            QObject::connect(qaflHelp, &QAction::triggered, help, [] {
                QDesktopServices::openUrl(QUrl(QString::fromLatin1(qaflRepo)));
            });
            auto* safety = window->findChild<QAction*>(QStringLiteral("actionWatchtower"));
            if (safety) {
                help->addAction(safety);
            }
            QObject::connect(&Settings::changes(), &Settings::Changes::themeActiveChanged, help,
                             [help, qaflHelp, safety](bool active) {
                if (active) {
                    help->addAction(qaflHelp);
                    if (safety) {
                        help->addAction(safety);
                    }
                } else {
                    help->removeAction(qaflHelp);
                    if (safety) {
                        help->removeAction(safety);
                    }
                }
            });
        }
        if (auto* lockAll = window->findChild<QAction*>(QStringLiteral("actionLockAllDatabases"))) {
            const auto refreshLockAll = [tabs, lockAll] { lockAll->setVisible(!isActive() || tabs->count() >= 2); };
            QObject::connect(tabs, &DatabaseTabWidget::tabNameChanged, lockAll, refreshLockAll);
            QObject::connect(tabs, &DatabaseTabWidget::databaseClosed, lockAll, refreshLockAll);
            QObject::connect(&Settings::changes(), &Settings::Changes::themeActiveChanged, lockAll, refreshLockAll);
            refreshLockAll();
        }
        if (auto* themeMenu = window->findChild<QMenu*>(QStringLiteral("menuTheme"))) {
            for (auto* action : themeMenu->actions()) {
                QObject::connect(action, &QAction::triggered, window, [] {
                    if (Settings::themeOverride() == Settings::ThemeOverride::None) {
                        return;
                    }
                    Settings::setThemeOverride(Settings::ThemeOverride::None);
                    if (auto* app = kpxcApp; app && config()->get(Config::GUI_ApplicationTheme) != QStringLiteral("classic")) {
                        app->applyTheme();
                    }
                });
            }
        }
        for (auto* menu : window->findChildren<QMenu*>()) {
            auto name = menu->objectName();
            // MainWindow builds a second, unnamed item context menu with the shared entry actions.
            if (name.isEmpty() && menu->parentWidget() == window) {
                const auto actions = menu->actions();
                if (std::any_of(actions.cbegin(), actions.cend(), [](const auto* action) {
                        return action->objectName() == QLatin1String("actionEntryDelete");
                    })) {
                    name = QStringLiteral("menuEntries");
                }
            }
            const auto found = structures().constFind(name);
            if (found != structures().cend()) {
                watcher()->attach(menu)->installSections(found.value(), name == QLatin1String("menuEntries") ? tabs
                                                                                                            : nullptr);
            }
        }
    }
}
