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

#include "gui/styles/qafl/QaflIcons.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/qafl/shell/QaflLayout.h"
#include "gui/qafl/onboarding/QaflOnboarding.h"
#include "gui/styles/qafl/QaflPalette.h"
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
    // Pure helpers

    QString greetingText(const QTime& time, const QString& name)
    {
        const QString trimmed = name.trimmed();
        const int hour = time.isValid() ? time.hour() : 18;
        if (hour >= 5 && hour < 12) {
            return trimmed.isEmpty() ? Text::tr("Good morning") : Text::tr("Good morning, %1").arg(trimmed);
        }
        if (hour >= 12 && hour < 18) {
            return trimmed.isEmpty() ? Text::tr("Good afternoon") : Text::tr("Good afternoon, %1").arg(trimmed);
        }
        return trimmed.isEmpty() ? Text::tr("Good evening") : Text::tr("Good evening, %1").arg(trimmed);
    }

    QList<Entry*> recentEntries(const QSharedPointer<Database>& database, int limit)
    {
        if (!database || !database->rootGroup() || limit <= 0) {
            return {};
        }
        const auto* metadata = database->metadata();
        const bool protectTitle = !metadata || metadata->protectTitle();
        struct RankedEntry
        {
            Entry* entry;
            qsizetype order;
            QDateTime access;
            QDateTime modified;
        };
        QList<RankedEntry> entries;
        const auto all = database->rootGroup()->entriesRecursive();
        entries.reserve(all.size());
        qsizetype idx = 0;
        for (auto* entry : all) {
            if (!entry || entry->isRecycled()) {
                continue;
            }
            const auto& ti = entry->timeInfo();
            entries.append({entry, idx++, ti.lastAccessTime(), ti.lastModificationTime()});
        }
        const auto cmp = [protectTitle](const RankedEntry& a, const RankedEntry& b) {
            if (a.access.isValid() != b.access.isValid()) {
                return a.access.isValid();
            }
            if (a.access != b.access) {
                return a.access > b.access;
            }
            if (a.modified != b.modified) {
                return a.modified > b.modified;
            }
            const QString aTitle = publicAttribute(a.entry, EntryAttributes::TitleKey, protectTitle);
            const QString bTitle = publicAttribute(b.entry, EntryAttributes::TitleKey, protectTitle);
            const int titleCmp = QString::localeAwareCompare(aTitle, bTitle);
            if (titleCmp != 0) {
                return titleCmp < 0;
            }
            return a.order < b.order;
        };
        const qsizetype keep = qMin<qsizetype>(entries.size(), limit);
        std::partial_sort(entries.begin(), entries.begin() + keep, entries.end(), cmp);
        QList<Entry*> result;
        result.reserve(keep);
        for (qsizetype i = 0; i < keep; ++i) {
            result.append(entries[i].entry);
        }
        return result;
    }

    QList<Entry*> favoriteEntries(const QSharedPointer<Database>& database, int limit)
    {
        if (!database || !database->rootGroup() || limit <= 0) {
            return {};
        }
        const auto* metadata = database->metadata();
        const bool protectTitle = !metadata || metadata->protectTitle();
        struct RankedFav
        {
            Entry* entry;
            qsizetype order;
            QString title;
        };
        QList<RankedFav> entries;
        qsizetype idx = 0;
        for (auto* entry : database->rootGroup()->entriesRecursive()) {
            if (!entry || entry->isRecycled() || !Layout::isFavorite(entry)) {
                continue;
            }
            entries.append({entry, idx++, publicAttribute(entry, EntryAttributes::TitleKey, protectTitle)});
        }
        const auto cmp = [](const RankedFav& a, const RankedFav& b) {
            const int titleCmp = QString::localeAwareCompare(a.title, b.title);
            if (titleCmp != 0) {
                return titleCmp < 0;
            }
            return a.order < b.order;
        };
        const qsizetype keep = qMin<qsizetype>(entries.size(), limit);
        std::partial_sort(entries.begin(), entries.begin() + keep, entries.end(), cmp);
        QList<Entry*> result;
        result.reserve(keep);
        for (qsizetype i = 0; i < keep; ++i) {
            result.append(entries[i].entry);
        }
        return result;
    }

    bool isVisibleFor(const DatabaseWidget* database)
    {
        return Shell::isHomeVisible(database);
    }

    void hideFor(DatabaseWidget* database)
    {
        Shell::hideHome(database);
    }

    void insertInFocusOrder(QList<QWidget*>& sequence, QWidget* entryView)
    {
        if (!isActive() || !entryView) {
            return;
        }
        auto* database = findDatabaseWidget(entryView);
        if (!database || !isVisibleFor(database)) {
            return;
        }
        auto* home = database->findChild<Widget*>(QStringLiteral("qaflHomePage"));
        if (!home || !home->isVisible()) {
            return;
        }
        const int insertAt = sequence.indexOf(entryView);
        if (insertAt < 0) {
            return;
        }
        QList<QWidget*> homeControls;
        home->collectFocusOrder(homeControls);
        int pos = insertAt;
        for (QWidget* control : homeControls) {
            sequence.insert(pos++, control);
        }
    }
} // namespace Qafl::Home
