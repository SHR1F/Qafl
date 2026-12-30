/*
 *  Copyright (C) 2026 Qafl contributors
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 2 or (at your option)
 *  version 3 of the License.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "gui/qafl/shell/QaflCommandPalette.h"
#include "gui/qafl/shell/QaflCommandPalette_p.h"
#ifdef KPXC_FEATURE_NETWORK
#include "gui/qafl/entry/QaflSiteLogos.h"
#endif
#include "gui/styles/qafl/QaflIcons.h"

#include <QMenu>
#include <QMenuBar>
#include <QToolButton>

namespace Qafl
{
    using namespace detail;

    namespace
    {
        // One command of the list. The words are what people may type for it: English, then Arabic.
        struct Known
        {
            const char* action;
            Area area;
            const char* title;
            const char* icon; // for an action that has none of its own
            const char* words;
            bool common = false; // in the short list, before anything is typed
            bool loose = false; // found by its letters anywhere, as well as at the start of a word
        };

        // In the order the lists show them. Everything else the menus hold follows by itself, under its own name.
        constexpr Known KnownCommands[] = {
            {"actionEntryEdit", Area::Item, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Edit item"), nullptr, "edit|تعديل"},
            {"actionEntryClone", Area::Item, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Duplicate item"), nullptr, "clone|copy item|تكرار"},
            {"actionEntryDelete", Area::Item, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Delete item"), nullptr, "remove|حذف"},
            {"actionEntryRestore", Area::Item, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Restore item"), nullptr, "undelete|استعاده"},
            {"actionEntryCopyPassword", Area::Item, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Copy password"), nullptr, "pass|نسخ كلمه المرور"},
            {"actionEntryCopyUsername", Area::Item, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Copy username"), nullptr, "user|نسخ اسم المستخدم"},
            {"actionEntryCopyTotp", Area::Item, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Copy one-time code"), nullptr, "totp|2fa|otp|نسخ الرمز"},
            {"actionEntryOpenUrl", Area::Item, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Open website"), nullptr, "url|browser|موقع|فتح الموقع"},
            {"actionEntryAutoType", Area::Item, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Fill with Auto-Type"), nullptr, "autotype|auto-type|type|تعبئه"},
            {"actionEntrySetupTotp", Area::Item, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Set up one-time code"), "totp", "totp|2fa|otp|رمز لمره واحده"},
            {"actionEntryTotpQRCode", Area::Item, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Show one-time code as QR code"), "totp", "qr|رمز QR"},
            {"actionEntryExpire", Area::Item, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Mark item as expired"), nullptr, "expire|انتهاء"},

            {"actionDatabaseOpen", Area::Vault, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Open vault…"), nullptr, "open|فتح|فتح خزنه", false, true},
            {"actionDatabaseNew", Area::Vault, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "New vault…"), nullptr, "database|create|خزنه جديده"},
            {"qaflOpenFromCloud", Area::Vault, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Open from cloud…"), nullptr, "google drive|dropbox|onedrive|cloud|سحابه"},
            {"actionEntryNew", Area::Vault, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "New item"), nullptr, "add|create|جديد|عنصر جديد|اضافه", false, true},
            {"actionImport", Area::Vault, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Bring in passwords…"), "document-import", "import|csv|move|استيراد|نقل", true, true},
            {"actionDatabaseMerge", Area::Vault, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Merge another vault…"), nullptr, "merge|دمج", true},
            {"actionDatabaseSaveBackup", Area::Vault, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Back up now"), nullptr, "backup|back up vault|نسخ احتياطي|نسخه احتياطيه", true, true},
            {"qaflRestoreBackupAsCopy", Area::Vault, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Open a backup as a copy…"), nullptr, "restore backup|استعاده نسخه"},
            {"actionEmergencySheet", Area::Vault, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Emergency sheet…"), "document-export", "print|طوارئ|ورقه الطوارئ", true, true},
            {"actionDatabaseSettings", Area::Vault, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Vault settings"), nullptr, "database settings|اعدادات الخزنه", true},
            {"actionDatabaseSecurity", Area::Vault, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Change the master password"), nullptr, "vault security|key|امان الخزنه|كلمه المرور الرئيسيه"},
            {"actionDatabaseSave", Area::Vault, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Save vault"), nullptr, "save|حفظ"},
            {"actionDatabaseSaveAs", Area::Vault, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Save vault as…"), nullptr, "save as|حفظ باسم"},
            {"actionDatabaseClose", Area::Vault, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Close vault"), nullptr, "close|اغلاق"},
            {"actionExportCsv", Area::Vault, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Export as CSV…"), "document-export", "export|csv|تصدير"},
            {"actionExportHtml", Area::Vault, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Export as HTML…"), "document-export", "export|html|تصدير"},
            {"actionExportXML", Area::Vault, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Export as XML…"), "document-export", "export|xml|تصدير"},

            {"actionGroupNew", Area::Folder, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "New folder"), nullptr, "group|folder|مجلد جديد"},
            {"actionGroupEdit", Area::Folder, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Edit folder"), nullptr, "group|rename folder|تعديل المجلد"},
            {"actionGroupEmptyRecycleBin", Area::Folder, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Empty Recently deleted"), nullptr, "trash|recycle bin|سله المحذوفات|افراغ"},

            {"actionPasswordGenerator", Area::Tools, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Make a password"), nullptr, "password generator|gen|توليد|كلمه مرور", true, true},
            {"actionWatchtower", Area::Tools, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Check my passwords"), "shield-alert", "safety check|watchtower|health|weak|الامان|فحص الامان", true, true},
            {"actionPasskeys", Area::Tools, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Passkeys"), "passkey", "passkey|webauthn|مفاتيح المرور"},
            {"actionReports", Area::Tools, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Vault numbers and reports"), nullptr, "reports|health|hibp|statistics|تقارير|ارقام", true},
            {"qaflBackfillSiteLogos", Area::Tools, nullptr, "favicon-download", "icons|logos|شعارات|ايقونات"},
            {"actionKeyboardShortcuts", Area::Tools, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Keyboard shortcuts"), "keyboard-shortcuts", "shortcuts|keys|اختصارات", true, true},

            {"qaflFocusMode", Area::Look, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Focus mode"), "panel-left", "focus|zen|hide sidebar|تركيز|وضع التركيز", false, true},
            {"actionAlwaysOnTop", Area::Look, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Keep window on top"), "monitor", "always on top|pin|فوق النوافذ"},
            {"actionHideUsernames", Area::Look, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Hide usernames"), IconTheme::CrossedEye, "privacy|اخفاء اسماء المستخدمين"},
            {"actionHidePasswords", Area::Look, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Hide passwords"), IconTheme::CrossedEye, "privacy|اخفاء كلمات المرور"},
            {"actionAllowScreenCapture", Area::Look, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Allow screen capture"), "monitor", "screenshot|capture|privacy|تصوير الشاشه", false, true},
            {"actionThemeClassic", Area::Look, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Classic KeePassXC look"), "monitor", "theme|classic|كلاسيك|الشكل القديم"},

            {"actionLockDatabase", Area::App, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Lock now"), nullptr, "lock vault|قفل|قفل الخزنه", true, true},
            {"actionLockAllDatabases", Area::App, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Lock all vaults"), nullptr, "lock all|قفل الكل"},
            {"actionSettings", Area::App, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Settings"), nullptr, "options|preferences|الاعدادات|اعدادات", true, true},
            {"actionQaflHelp", Area::App, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Help"), "system-help", "docs|guide|مساعده", true},
            {"actionUserGuide", Area::App, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "User guide"), "system-help", "help|docs|دليل"},
            {"actionAbout", Area::App, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "About Qafl"), nullptr, "version|حول"},
            {"actionQuit", Area::App, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Quit Qafl"), nullptr, "exit|خروج"},
        };

        // Menus that fill themselves in as they open. One row each opens the menu itself.
        struct Submenu
        {
            const char* menu;
            Area area;
            const char* title;
            const char* icon;
            const char* words;
        };
        constexpr Submenu Submenus[] = {
            {"menuEntryCopyAttribute", Area::Item, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Copy another field…"), "attributes-copy", "copy attribute|title|notes|نسخ حقل"},
            {"menuTags", Area::Item, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Tags…"), "tag", "tag|label|وسوم"},
            {"menuRecentDatabases", Area::Vault, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Open a recent vault…"), "document-open-recent", "recent|open|فتح|الاخيره"},
            {"menuRemoteSync", Area::Vault, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Sync with a server…"), "remote-sync", "remote sync|scp|مزامنه"},
        };

        // The same choices under names of Qafl's own.
        bool isShownOtherwise(const QString& name)
        {
            static const QSet<QString> names{QStringLiteral("actionThemeAuto"),
                                             QStringLiteral("actionThemeLight"),
                                             QStringLiteral("actionThemeDark")};
            return names.contains(name);
        }

        QStringList searchKeys(const QString& title, const char* words)
        {
            QStringList keys{normalized(title)};
            const auto all = QString::fromUtf8(words);
            for (const auto& word : all.split(QLatin1Char('|'), Qt::SkipEmptyParts)) {
                keys.append(normalized(word));
            }
            return keys;
        }

        Area areaOfMenu(const QString& name)
        {
            static const QHash<QString, Area> areas{{QStringLiteral("menuFile"), Area::Vault},
                                                      {QStringLiteral("menuEntries"), Area::Item},
                                                      {QStringLiteral("menuGroups"), Area::Folder},
                                                      {QStringLiteral("menuTools"), Area::Tools},
                                                      {QStringLiteral("menuView"), Area::Look}};
            return areas.value(name, Area::App);
        }

        const char* iconOfArea(Area area)
        {
            switch (area) {
            case Area::Item: return "entry-edit";
            case Area::Vault: return "database-settings";
            case Area::Folder: return "group-edit";
            case Area::Tools: return "hammer-wrench";
            case Area::Look: return "preferences-desktop-icons";
            case Area::App: break;
            }
            return "configure";
        }
    } // namespace

    QString QaflCommandPalette::areaTitle(int area)
    {
        switch (static_cast<Area>(area)) {
        case Area::Item: return tr("This item");
        case Area::Vault: return tr("This vault");
        case Area::Folder: return tr("Folders");
        case Area::Tools: return tr("Tools");
        case Area::Look: return tr("Appearance");
        case Area::App: break;
        }
        return QStringLiteral("Qafl");
    }

    // Everything that can be done right now, in the order of the groups. Built when the list opens: nothing in
    // here can change while it is up.
    void QaflCommandPalette::collectCommands()
    {
        auto& commands = m_snapshot->commands;
        commands.clear();
        QSet<QString> placed;
        const bool noVault = !m_database;
        const auto add = [&commands](Row row, const char* words) {
            row.kind = RowKind::Action;
            row.keys = searchKeys(row.title, words);
            commands.append(std::move(row));
        };

        if (m_database && m_database->isLocked()) {
            Row unlock;
            unlock.title = tr("Open this vault");
            unlock.command = Command::Unlock;
            unlock.icon = icons()->icon(QStringLiteral("lock-open"));
            unlock.area = Area::Vault;
            unlock.common = true;
            unlock.loose = true;
            add(std::move(unlock), "unlock vault|فتح القفل");
        }
#ifdef KPXC_FEATURE_NETWORK
        if (auto* logos = action("qaflBackfillSiteLogos")) {
            logos->setText(SiteLogos::backfillTitle());
            logos->setEnabled(SiteLogos::canFetchForVault(m_database));
        }
#endif
        for (const auto& known : KnownCommands) {
            placed.insert(QLatin1String(known.action));
            auto* existing = action(known.action);
            if (!existing || !existing->isEnabled() || !existing->isVisible()) {
                continue;
            }
            Row row;
            row.title = known.title ? tr(known.title) : existing->text();
            row.action = existing;
            if (existing->icon().isNull()) {
                row.icon = icons()->icon(QLatin1String(known.icon ? known.icon : iconOfArea(known.area)));
            }
            row.area = known.area;
            row.loose = known.loose;
            // With no vault open, the way to one comes first.
            const auto name = QLatin1String(known.action);
            row.common = known.common
                         || (noVault && (name == QLatin1String("actionDatabaseOpen") || name == QLatin1String("actionDatabaseNew")));
            add(std::move(row), known.words);
        }

        for (const auto& submenu : Submenus) {
            placed.insert(QLatin1String(submenu.menu));
            auto* menu = m_window->findChild<QMenu*>(QLatin1String(submenu.menu));
            if (!menu || !menu->isEnabled() || !menu->menuAction()->isVisible()) {
                continue;
            }
            Row row;
            row.title = tr(submenu.title);
            row.menu = menu;
            row.command = Command::OpenMenu;
            row.icon = icons()->icon(QLatin1String(submenu.icon));
            row.area = submenu.area;
            add(std::move(row), submenu.words);
        }

        // Whatever the menu bar still holds, so nothing it can do is missing here.
        const std::function<void(const QMenu*, Area, const QString&)> collect =
            [&](const QMenu* menu, Area area, const QString& prefix) {
                for (auto* item : menu->actions()) {
                    if (const auto* child = item->menu()) {
                        if (!placed.contains(child->objectName())) {
                            const bool named = child->objectName() == QLatin1String("menuExport")
                                               || child->objectName() == QLatin1String("menuEntryTotp");
                            collect(child, area, named ? QString() : plainText(child->title()));
                        }
                        continue;
                    }
                    const auto name = item->objectName();
                    if (item->isSeparator() || name.isEmpty() || placed.contains(name) || isShownOtherwise(name)
                        || !item->isEnabled() || !item->isVisible()) {
                        continue;
                    }
                    placed.insert(name);
                    Row row;
                    const auto text = plainText(item->text());
                    row.title = prefix.isEmpty() ? text : tr("%1: %2").arg(prefix, text);
                    row.action = item;
                    if (item->icon().isNull()) {
                        row.icon = icons()->icon(QLatin1String(iconOfArea(area)));
                    }
                    row.area = area;
                    add(std::move(row), "");
                }
            };
        for (const auto* top : m_window->menuBar()->actions()) {
            if (top->menu()) {
                collect(top->menu(), areaOfMenu(top->menu()->objectName()), {});
            }
        }

        const bool dark = kpxcApp->isDarkTheme();
        Row theme;
        theme.title = dark ? tr("Switch to light theme") : tr("Switch to dark theme");
        theme.icon = icons()->icon(dark ? QStringLiteral("sun") : QStringLiteral("moon"));
        theme.command = Command::ToggleTheme;
        theme.area = Area::Look;
        theme.common = true;
        theme.loose = true;
        // "light" is not a word for it in the light theme: "gh" would find it on the way to GitHub.
        add(std::move(theme),
            dark ? "theme|light|toggle dark mode|مظهر|فاتح" : "theme|dark|toggle dark mode|مظهر|داكن|الوضع الليلي");
        if (auto* automatic = action("qaflMoreThemeAuto"); automatic && !automatic->isChecked()) {
            Row follow;
            follow.title = tr("Follow the theme of Windows");
            follow.action = automatic;
            follow.area = Area::Look;
            add(std::move(follow), "theme|auto|match windows|مظهر|تلقائي");
        }

        Row style;
        style.title = Settings::listStyle() == Settings::ListStyle::Cards ? tr("Show the list in columns")
                                                                          : tr("Show the list as cards");
        style.command = Command::SwitchStyle;
        style.icon = icons()->icon(QStringLiteral("list"));
        style.area = Area::Look;
        style.loose = true;
        add(std::move(style), "list style|columns|cards|بطاقات|اعمده");

        const int zoomTarget = Settings::uiZoomPercent() == 110 ? 100 : 110;
        Row zoom;
        zoom.title = zoomTarget == 110 ? tr("Zoom 110%") : tr("Reset zoom to 100%");
        zoom.icon = icons()->icon(QStringLiteral("system-search"));
        zoom.command = Command::Zoom;
        zoom.shortcut = zoomTarget == 110 ? QKeySequence(Qt::CTRL | Qt::Key_Equal) : QKeySequence(Qt::CTRL | Qt::Key_0);
        zoom.area = Area::Look;
        zoom.loose = true;
        add(std::move(zoom), "zoom|110|scale|bigger|تكبير|حجم");

        if (auto* rail = m_window->findChild<QToolButton*>(QStringLiteral("qaflRailCollapse")); rail && rail->isVisible()) {
            Row sidebar;
            sidebar.title = rail->isChecked() ? tr("Expand sidebar") : tr("Collapse sidebar");
            sidebar.icon = rail->icon();
            sidebar.shortcut = QKeySequence(Qt::CTRL | Qt::Key_Backslash);
            sidebar.command = Command::ToggleSidebar;
            sidebar.area = Area::Look;
            add(std::move(sidebar), "sidebar|panel|الشريط الجانبي");
        }

        const bool arabic = Settings::uiLocale().language() == QLocale::Arabic;
        Row language;
        language.title = arabic ? tr("Switch to English") : tr("Switch to Arabic");
        language.icon = icons()->icon(QStringLiteral("web"));
        language.command = Command::Language;
        language.area = Area::App;
        language.loose = true;
        add(std::move(language), arabic ? "english|language|انجليزي|لغه" : "arabic|language|عربي|العربيه|لغه");

        std::stable_sort(commands.begin(), commands.end(),
                         [](const Row& a, const Row& b) { return a.area < b.area; });
    }

    // The commands that fit what was typed, best first.
    QList<Row> QaflCommandPalette::matchingCommands(const QString& query, bool everything) const
    {
        QList<QPair<int, qsizetype>> found;
        const auto& commands = m_snapshot->commands;
        // Two letters are in nearly every name somewhere; that is not a find.
        const bool anywhere = query.size() > 2;
        for (qsizetype i = 0; i < commands.size(); ++i) {
            const auto& command = commands.at(i);
            int best = NoMatch;
            for (const auto& key : command.keys) {
                if (everything || (command.loose && anywhere) || matchesAtWordStart(key, query)) {
                    best = qMax(best, fuzzyScore(key, query));
                }
            }
            if (best != NoMatch) {
                found.append({best, i});
            }
        }
        std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        QList<Row> rows;
        rows.reserve(found.size());
        for (const auto& [score, at] : std::as_const(found)) {
            rows.append(commands.at(at));
        }
        return rows;
    }
} // namespace Qafl
