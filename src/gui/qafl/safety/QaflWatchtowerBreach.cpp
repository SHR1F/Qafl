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
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/qafl/home/QaflNewItem.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/settings/QaflSettingsPages.h"
#include "gui/qafl/shell/QaflShell.h"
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
    using detail::passwordBytes;
    using detail::saltedPasswordHash;

    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::Watchtower)
        };
    } // namespace

#ifdef KPXC_FEATURE_NETWORK
    namespace
    {
        constexpr int MaxConcurrentHibpRequests = 6;

        struct BreachPrepItem
        {
            QPointer<Entry> entry;
            QByteArray password;
        };

        class BreachState final : public QObject
        {
        public:
            explicit BreachState(QObject* parent)
                : QObject(parent)
            {
                setObjectName(QStringLiteral("qaflBreachState"));
            }

            ~BreachState() override
            {
                cancelAll();
            }

            void cancelAll()
            {
                ++generation;
                prepWatcher.disconnect(this);
                if (prepWatcher.isRunning()) {
                    prepWatcher.cancel();
                }
                const auto downloaders = std::exchange(activeDownloaders, {});
                for (auto* dl : downloaders) {
                    if (dl) {
                        dl->disconnect();
                        dl->abort();
                        dl->deleteLater();
                    }
                }
            }

            bool isBusy() const
            {
                return prepWatcher.isRunning() || !activeDownloaders.isEmpty();
            }

            static BreachState* ensure(QObject* owner)
            {
                auto* existing = static_cast<BreachState*>(
                    owner->findChild<QObject*>(QStringLiteral("qaflBreachState"), Qt::FindDirectChildrenOnly));
                return existing ? existing : new BreachState(owner);
            }

            QFutureWatcher<QList<QList<QPointer<Entry>>>> prepWatcher;
            QList<HibpDownloader*> activeDownloaders;
            quint64 generation = 0;
        };
    } // namespace
#endif

    void Widget::resetBreach()
    {
        if (m_breachConsent) {
            m_breachConsent->close();
        }
#ifdef KPXC_FEATURE_NETWORK
        if (auto* state = static_cast<BreachState*>(
                findChild<QObject*>(QStringLiteral("qaflBreachState"), Qt::FindDirectChildrenOnly))) {
            state->cancelAll();
        }
        m_downloader = nullptr;
        m_breachQueue.clear();
        m_breachHits.clear();
        m_breachButton->setEnabled(true);
        m_breachStatus->setText(Text::tr("Not checked yet. Runs only when you choose."));
#else
        m_breachButton->setEnabled(false);
        m_breachStatus->setText(Text::tr("Off · Online breach checks are unavailable in this build."));
#endif
    }

    void Widget::confirmBreachCheck()
    {
#ifdef KPXC_FEATURE_NETWORK
        const auto database = m_database.toStrongRef();
        auto* state = BreachState::ensure(this);
        if (!isVisible() || !m_loaded || !database || !database->rootGroup() || state->isBusy() || m_downloader
            || m_breachConsent) {
            return;
        }
        if (!m_breachAllowed) {
            auto* prompt = new QMessageBox(
                QMessageBox::Question,
                Text::tr("Check for leaked passwords?"),
                Text::tr("Qafl sends only the first 5 characters of each password’s SHA-1 fingerprint to Have I Been "
                         "Pwned, using your proxy settings. Your passwords and the rest of each fingerprint stay "
                         "on this device."),
                QMessageBox::Yes | QMessageBox::Cancel, this);
            prompt->setObjectName(QStringLiteral("qaflRadarBreachConsent"));
            prompt->setAttribute(Qt::WA_DeleteOnClose);
            prompt->setDefaultButton(QMessageBox::Cancel);
            prompt->button(QMessageBox::Yes)->setText(Text::tr("Check now"));
            m_breachConsent = prompt;
            connect(prompt, &QMessageBox::finished, this, [this](int choice) {
                m_breachConsent.clear();
                if (choice == QMessageBox::Yes && isVisible()) {
                    m_breachAllowed = true;
                    confirmBreachCheck();
                }
            });
            prompt->open();
            return;
        }

        resetBreach();
        reload();

        // Snapshot eligible entries on the GUI thread and run salted password grouping off-thread.
        QList<BreachPrepItem> snapshot;
        const auto allEntries = database->rootGroup()->entriesRecursive();
        snapshot.reserve(allEntries.size());
        for (auto* entry : allEntries) {
            if (!entry || entry->excludeFromReports()) {
                continue;
            }
            const auto password = entry->password();
            if (countsForReuse(entry, password)) {
                snapshot.append(BreachPrepItem{entry, passwordBytes(password).toByteArray()});
            }
        }
        if (snapshot.isEmpty()) {
            m_breachStatus->setText(Text::tr("No passwords to check."));
            return;
        }

        m_breachStatus->setText(Text::tr("Checking with Have I Been Pwned…"));
        m_breachButton->setEnabled(false);
        emit breachCheckStarted();

        const QByteArray salt = randomGen()->randomArray(32);
        const quint64 generation = ++state->generation;
        state->prepWatcher.disconnect(this);
        connect(&state->prepWatcher, &QFutureWatcher<QList<QList<QPointer<Entry>>>>::finished, this, [this, state, generation] {
            if (state->generation != generation || state->prepWatcher.isCanceled() || !isVisible() || !m_loaded) {
                return;
            }
            m_breachQueue = state->prepWatcher.result();
            if (m_breachQueue.isEmpty()) {
                m_breachStatus->setText(Text::tr("No passwords to check."));
                m_breachButton->setEnabled(true);
                return;
            }
            checkNextPassword();
        });
        state->prepWatcher.setFuture(QtConcurrent::run([snapshot = std::move(snapshot), salt]() mutable {
            QHash<QByteArray, QList<QPointer<Entry>>> grouped;
            grouped.reserve(snapshot.size());
            for (auto& item : snapshot) {
                const QByteArray hash = saltedPasswordHash(salt, item.password);
                item.password.fill('\0');
                grouped[hash].append(item.entry);
            }
            QList<QList<QPointer<Entry>>> queue;
            queue.reserve(grouped.size());
            for (auto it = grouped.begin(); it != grouped.end(); ++it) {
                queue.append(std::move(it.value()));
            }
            return queue;
        }));
#endif
    }

#ifdef KPXC_FEATURE_NETWORK
    void Widget::checkNextPassword()
    {
        if (!isVisible() || !m_loaded) {
            return;
        }
        auto* state = BreachState::ensure(this);
        const quint64 generation = state->generation;

        while (state->activeDownloaders.size() < MaxConcurrentHibpRequests && !m_breachQueue.isEmpty()) {
            QList<QPointer<Entry>> entries = m_breachQueue.takeLast();
            entries.removeIf([](const QPointer<Entry>& entry) {
                return !entry || entry->excludeFromReports() || entry->isRecycled();
            });
            if (entries.isEmpty()) {
                continue;
            }
            auto* downloader = new HibpDownloader(this);
            state->activeDownloaders.append(downloader);
            m_downloader = state->activeDownloaders.first();
            connect(downloader, &HibpDownloader::hibpResult, this,
                    [this, state, generation, downloader, entries](const QString&, int count) {
                        if (state->generation != generation) {
                            return;
                        }
                        if (count > 0) {
                            m_breachHits.append(entries);
                        }
                        state->activeDownloaders.removeOne(downloader);
                        m_downloader = state->activeDownloaders.isEmpty() ? nullptr : state->activeDownloaders.first();
                        downloader->deleteLater();
                        checkNextPassword();
                    });
            connect(downloader, &HibpDownloader::fetchFailed, this, [this, state, generation] {
                if (state->generation != generation) {
                    return;
                }
                // The upstream message can include the request URL or response body. Keep both out of the UI.
                resetBreach();
                m_breachStatus->setText(Text::tr("You're offline or Have I Been Pwned is unreachable. Try again later."));
                reload();
            });
            downloader->add(entries.first()->password());
            downloader->validate();
        }

        if (m_breachQueue.isEmpty() && state->activeDownloaders.isEmpty()) {
            m_downloader = nullptr;
            m_breachStatus->setText(Text::tr("Check complete · %1 affected")
                                        .arg(formatNumber(static_cast<int>(m_breachHits.size()))));
            m_breachButton->setEnabled(true);
            reload();
        }
    }
#endif
} // namespace Qafl::Watchtower
