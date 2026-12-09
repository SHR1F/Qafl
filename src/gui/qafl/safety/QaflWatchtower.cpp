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

static void initQaflSites()
{
    Q_INIT_RESOURCE(qaflsites);
}

namespace Qafl::Watchtower
{
    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::Watchtower)
        };

        struct Issue
        {
            const char* title;
            const char* description;
            const char* consequence;
            std::array<const char*, 3> steps;
        };

#define RADAR_TEXT(source) QT_TRANSLATE_NOOP("Qafl::Watchtower", source)
        constexpr std::array<Issue, CategoryCount> Issues{{
            {RADAR_TEXT("Reuse chains"),
             RADAR_TEXT("These accounts share the same password."),
             RADAR_TEXT("A leak at one site can give someone access to the other accounts in the chain."),
             {RADAR_TEXT("Pick an account in the chain."), RADAR_TEXT("Use Guided update to change its password."),
              RADAR_TEXT("Repeat until each account has a unique password.")}},
            {RADAR_TEXT("Weak passwords"),
             RADAR_TEXT("These passwords are easy to guess."),
             RADAR_TEXT("A guessable password can expose the account even without a data breach."),
             {RADAR_TEXT("Choose an affected account."), RADAR_TEXT("Generate a strong, unique replacement."),
              RADAR_TEXT("Change it at the site, then save it in the vault.")}},
            {RADAR_TEXT("Found in a breach"),
             RADAR_TEXT("The optional online check found these passwords in known breach data."),
             RADAR_TEXT("Someone may already know a password that appeared in a breach."),
             {RADAR_TEXT("Start a guided update for the affected account."),
              RADAR_TEXT("Set a unique password on the site and save it here."),
              RADAR_TEXT("Review recent sign-ins on the site.")}},
            {RADAR_TEXT("Expired"),
             RADAR_TEXT("These items have passed the expiry dates saved in the vault."),
             RADAR_TEXT("An expired credential can interrupt access to an account or service."),
             {RADAR_TEXT("Open an affected item."), RADAR_TEXT("Renew or replace the credential if needed."),
              RADAR_TEXT("Update the item and its expiry date.")}},
            {RADAR_TEXT("Expiring within 30 days"),
             RADAR_TEXT("These items have expiry dates within the next 30 days."),
             RADAR_TEXT("Renewing early gives you time to restore access if anything goes wrong."),
             {RADAR_TEXT("Check the upcoming expiry date."), RADAR_TEXT("Renew the credential before it expires."),
              RADAR_TEXT("Record the new expiry date in the vault.")}},
            {RADAR_TEXT("2FA and passkey upgrades"),
             RADAR_TEXT("These sites support 2FA or passkeys. You may already use another authenticator app."),
             RADAR_TEXT("An additional factor or a passkey can protect access if a password is stolen."),
             {RADAR_TEXT("Open the site's security settings."), RADAR_TEXT("Enable an available sign-in upgrade."),
              RADAR_TEXT("Save the authenticator or passkey with the login.")}},
            {RADAR_TEXT("Old passwords"),
             RADAR_TEXT("These passwords have been unchanged for more than a year."),
             RADAR_TEXT("An older password may still be known to someone who previously had access."),
             {RADAR_TEXT("Review whether the account still needs this password."),
              RADAR_TEXT("Use Guided update if you decide to replace it."),
              RADAR_TEXT("Save the replacement after the site accepts it.")}},
            {RADAR_TEXT("Ignored"),
             RADAR_TEXT("You excluded these items from reports."),
             RADAR_TEXT("Safety Check skips ignored items."),
             {RADAR_TEXT("Review an ignored item."), RADAR_TEXT("Choose Restore to include it again."),
              RADAR_TEXT("Check its issues in the categories above.")}},
        }};
#undef RADAR_TEXT

        std::size_t indexOf(Category category)
        {
            return static_cast<std::size_t>(category);
        }

        QString entryTitle(const Entry* entry, const Database& database)
        {
            const auto key = EntryAttributes::TitleKey;
            const auto* attributes = entry->attributes();
            const auto title = database.metadata()->protectTitle() || attributes->isProtected(key)
                                   ? QString()
                                   : attributes->value(key);
            return title.trimmed().isEmpty() ? Text::tr("Untitled item") : title;
        }

        QString entryUsername(const Entry* entry, const Database& database)
        {
            const auto key = EntryAttributes::UserNameKey;
            const auto* attributes = entry->attributes();
            return config()->get(Config::GUI_HideUsernames).toBool() || database.metadata()->protectUsername()
                           || attributes->isProtected(key)
                       ? QString()
                       : attributes->value(key);
        }

        // Hash the UTF-16 bytes so reuse compares the exact stored value.
        QByteArray saltedPasswordHash(const QByteArray& salt, QByteArrayView password)
        {
            QCryptographicHash hash(QCryptographicHash::Sha256);
            hash.addData(salt);
            hash.addData(password);
            return hash.result();
        }

        QByteArrayView passwordBytes(const QString& password)
        {
            return {reinterpret_cast<const char*>(password.constData()), password.size() * qsizetype(sizeof(QChar))};
        }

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
                row->setContentsMargins(10, 9, 10, 9);
                row->setSpacing(8);
                m_badge->setFixedSize(30, 30);
                row->addWidget(m_badge, 0, Qt::AlignVCenter);

                auto* words = new QVBoxLayout;
                words->setSpacing(2);
                auto* title = label(this, Text::tr(Issues[issue].title), Type::bodyStrong);
                auto* description = label(this, Text::tr(Issues[issue].description), Type::caption);
                description->setProperty("qaflSecondary", true);
                words->addWidget(title);
                words->addWidget(description);
                row->addLayout(words, 1);

                row->addWidget(m_countBadge, 0, Qt::AlignVCenter);
                m_chevron->setFixedSize(14, 16);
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
                m_countBadge->setFixedSize(qMax(26, metrics.horizontalAdvance(m_count) + 12),
                                           qMax(22, metrics.height() + 6));
                update();
            }

            QSize sizeHint() const override
            {
                return {310, qMax(58, heightForWidth(310))};
            }

            QSize minimumSizeHint() const override
            {
                return {190, 58};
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
                painter.drawRoundedRect(QRectF(rect()).adjusted(inset, inset, -inset, -inset), 10, 10);
                painter.setPen(Qt::NoPen);

                const QColor iconColor(colors.*m_appearance.foreground);
                const QColor badgeColor(colors.*m_appearance.background);
                const auto badge = m_badge->geometry();
                painter.setBrush(badgeColor);
                painter.drawRoundedRect(badge, 8, 8);
                icons()->icon(QLatin1String(m_appearance.icon), true, iconColor)
                    .paint(&painter, badge.adjusted(6, 6, -6, -6));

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
                painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 10, 10);
            }
        };

        QVBoxLayout* card(QWidget* parent, const char* name)
        {
            auto* frame = new Surface(parent);
            frame->setObjectName(QLatin1String(name));
            auto* layout = new QVBoxLayout(frame);
            layout->setContentsMargins(14, 12, 14, 12);
            layout->setSpacing(7);
            return layout;
        }

        struct EntrySnapshot
        {
            QByteArray password;
            QString title;
            QString url;
            QDateTime expiry;
            QDateTime passwordChanged;
            bool excludeFromReports = false;
            bool hasTotp = false;
            bool hasPasskey = false;
            bool passwordReference = false;
            int typeIndex = -1;
            int recoveryRemaining = -1;
            int recoveryTotal = 0;
        };

        struct Snapshot
        {
            QList<EntrySnapshot> entries;
            QByteArray salt;
            QDateTime now;
            int loginType = -1;

            ~Snapshot()
            {
                wipePasswords();
            }

            void wipePasswords()
            {
                for (auto& entry : entries) {
                    entry.password.fill(0);
                    entry.password.clear();
                }
            }
        };

        // Only the GUI owns these handles. A worker refers to entries by snapshot index.
        struct EntryHandle
        {
            QPointer<Entry> entry;
            QUuid uuid;
        };

        void snapshotEntry(Snapshot& snapshot, QList<EntryHandle>& handles, Entry* entry, const Database& database)
        {
            if (entry->isRecycled()) {
                return;
            }
            handles.append({entry, entry->uuid()});
            EntrySnapshot values;
            values.title = entryTitle(entry, database);
            values.excludeFromReports = entry->excludeFromReports();
            if (!values.excludeFromReports) {
                const auto password = entry->password();
                const auto bytes = passwordBytes(password);
                values.password = QByteArray(bytes.data(), bytes.size());
                values.passwordReference = entry->isAttributeReference(EntryAttributes::PasswordKey);
                // Derive the change timestamp from history here; old passwords need not leave the GUI thread.
                if (!values.password.isEmpty() && !values.passwordReference) {
                    values.passwordChanged = passwordChangedAt(entry);
                }
                const auto& time = entry->timeInfo();
                if (time.expires()) {
                    values.expiry = time.expiryTime();
                }
                values.url = entry->attributes()->value(EntryAttributes::URLKey);
                values.hasTotp = entry->hasTotp();
                values.hasPasskey = entry->hasPasskey();
                values.typeIndex = NewItem::detectTypeIndex(entry);
                recoveryCodeStats(entry, values.recoveryRemaining, values.recoveryTotal);
            }
            snapshot.entries.append(std::move(values));
        }

        struct Finding
        {
            int entryIndex;
            int cluster = 0;
            QString reason;
            bool suggestTotp = false;
            bool suggestPasskey = false;
            int clusterSize = 0;
        };

        struct AnalysisResult
        {
            Report report;
            std::array<QList<Finding>, CategoryCount> findings;
            QList<int> affectedIndexes;
            QDateTime validUntil;
        };

            struct PasswordFacts
            {
                int cluster;
                int count;
                Strength strength;
                QString family;
                bool mixedFamily = false;
                bool fair = false;
            };

            AnalysisResult analyzeSnapshot(Snapshot& snapshot,
                                           const std::atomic<quint64>* generation = nullptr,
                                           quint64 revision = 0)
            {
                const auto canceled = [generation, revision] {
                    return generation && generation->load(std::memory_order_relaxed) != revision;
                };

                AnalysisResult result;
            QHash<QByteArray, PasswordFacts> passwords;
            QList<PasswordFacts> factsByEntry;
            factsByEntry.reserve(snapshot.entries.size());
            QList<QByteArray> hashes;
            hashes.reserve(snapshot.entries.size());
            for (const auto& entry : std::as_const(snapshot.entries)) {
                if (canceled()) {
                    snapshot.wipePasswords();
                    return {};
                }
                QByteArray hash;
                if (!entry.password.isEmpty() && !entry.passwordReference) {
                    hash = saltedPasswordHash(snapshot.salt, entry.password);
                    const QString fam = sharedCredentialFamily(entry.url);
                    auto facts = passwords.find(hash);
                    if (facts == passwords.end()) {
                        const auto password = QString::fromRawData(
                            reinterpret_cast<const QChar*>(entry.password.constData()),
                            entry.password.size() / qsizetype(sizeof(QChar)));
                        const PasswordHealth health(password);
                        const auto strength = strengthOf(health);
                        const bool isFair = strength == Strength::Weak && health.score() >= 60;
                        facts = passwords.insert(hash,
                                                 {static_cast<int>(passwords.size()) + 1,
                                                  0,
                                                  strength,
                                                  fam,
                                                  fam.isEmpty(),
                                                  isFair});
                    } else if (facts->family.isEmpty() || fam != facts->family) {
                        facts->mixedFamily = true;
                    }
                    ++facts->count;
                }
                hashes.append(std::move(hash));
            }
            for (auto it = passwords.begin(); it != passwords.end(); ++it) {
                if (it->count > 1 && !it->mixedFamily && !it->family.isEmpty()) {
                    it->count = 1;
                }
            }
            // The report and the remaining analysis carry only derived data.
            for (const auto& hash : std::as_const(hashes)) {
                factsByEntry.append(passwords.value(hash, {0, 0, Strength::Excellent, {}, false, false}));
            }
            const auto expiresSoon = snapshot.now.addDays(ExpiringWithinDays);
            const auto nextTransition = [&](const QDateTime& when) {
                if (when > snapshot.now && (!result.validUntil.isValid() || when < result.validUntil)) {
                    result.validUntil = when;
                }
            };
            const auto append = [&](Category category, Finding finding) {
                result.findings[indexOf(category)].append(std::move(finding));
            };

            qint64 penaltyTenths = 0;
            for (int i = 0; i < snapshot.entries.size(); ++i) {
                if (canceled()) {
                    snapshot.wipePasswords();
                    return {};
                }
                const auto& entry = std::as_const(snapshot.entries).at(i);
                if (entry.excludeFromReports) {
                    append(Category::Ignored, {i, 0, {}});
                    continue;
                }

                int penalty = 0;
                if (entry.expiry.isValid()) {
                    nextTransition(entry.expiry.addDays(-ExpiringWithinDays));
                    nextTransition(entry.expiry);
                    if (entry.expiry <= expiresSoon) {
                        const bool expired = entry.expiry <= snapshot.now;
                        append(expired ? Category::Expired : Category::Expiring,
                               {i, 0, (expired ? Text::tr("Expired %1") : Text::tr("Expires on %1"))
                                          .arg(formatDate(entry.expiry))});
                        penalty = expired ? 6 : 2;
                    }
                }

                bool upgrade = false;
                if (entry.typeIndex == snapshot.loginType
                    && (!entry.password.isEmpty() || entry.hasTotp || entry.hasPasskey)) {
                    const auto site = siteForWebsite(entry.url);
                    const bool totp = site.totp && !entry.hasTotp;
                    const bool passkey = site.passkey && !entry.hasPasskey;
                    upgrade = totp || passkey;
                    if (upgrade) {
                        append(Category::Upgrades, {i, 0, {}, totp, passkey});
                    }
                }
                const bool lowRecovery = entry.recoveryTotal > 0 && entry.recoveryRemaining <= 2;
                if (lowRecovery) {
                    const QString recoveryReason = entry.recoveryRemaining == 0
                        ? Text::tr("No recovery codes left")
                        : Text::tr("Only %n recovery code(s) left", nullptr, entry.recoveryRemaining);
                    append(Category::Upgrades, {i, 0, recoveryReason, false, false});
                }

                const auto& facts = factsByEntry.at(i);
                if (facts.count > 1) {
                    append(Category::Reused, {i, facts.cluster, {}, false, false, facts.count});
                    penalty = qMax(penalty, 8);
                }
                if (facts.strength <= Strength::Weak) {
                    const QString reason = facts.strength == Strength::VeryWeak
                                               ? Text::tr("Very weak")
                                               : (facts.fair ? Text::tr("Fair") : Text::tr("Weak"));
                    append(Category::Weak, {i, 0, reason});
                    penalty = qMax(penalty, facts.fair ? 5 : 10);
                }
                if (penalty > 0) {
                    result.affectedIndexes.append(i);
                }

                const auto oldAt = entry.passwordChanged.addDays(OldAfterDays);
                const bool old = oldAt.isValid() && oldAt < snapshot.now;
                nextTransition(oldAt.addMSecs(1));
                if (old) {
                    append(Category::Old, {i, 0, Text::tr("Not changed since %1").arg(formatDate(entry.passwordChanged))});
                }
                result.report.attention += penalty > 0 || old || upgrade || lowRecovery;
                if (!entry.password.isEmpty()) {
                    ++result.report.eligible;
                    penaltyTenths += qMax(penalty, old ? 3 : 0);
                }
            }
            snapshot.wipePasswords();

            for (auto& findings : result.findings) {
                if (canceled()) {
                    return {};
                }
                std::stable_sort(findings.begin(), findings.end(), [&](const Finding& lhs, const Finding& rhs) {
                    if (lhs.cluster != rhs.cluster) {
                        return lhs.cluster < rhs.cluster;
                    }
                    const auto& entries = std::as_const(snapshot.entries);
                    return QString::localeAwareCompare(entries.at(lhs.entryIndex).title,
                                                       entries.at(rhs.entryIndex).title) < 0;
                });
            }
            const auto& reused = result.findings[indexOf(Category::Reused)];
            int largestCluster = 0;
            for (int i = 0; i < reused.size();) {
                const auto size = reused.at(i).clusterSize;
                result.report.reuseHeaders.append(i + static_cast<int>(result.report.reuseHeaders.size()));
                if (size > largestCluster) {
                    result.report.priorityReuseIndex = i;
                    largestCluster = size;
                }
                i += size;
            }
            if (result.report.eligible > 0) {
                result.report.score = qBound(0, qRound(100.0 - 10.0 * penaltyTenths / result.report.eligible), 100);
            }
            return result;
        }

        Report attachEntries(AnalysisResult result, const QList<EntryHandle>& handles)
        {
            for (std::size_t category = 0; category < CategoryCount; ++category) {
                auto& items = result.report.items[category];
                const auto& findings = result.findings[category];
                items.reserve(findings.size());
                for (const auto& finding : findings) {
                    const auto& handle = handles.at(finding.entryIndex);
                    Q_ASSERT(!handle.entry || handle.entry->uuid() == handle.uuid);
                    items.append({handle.entry, finding.cluster, finding.reason, finding.suggestTotp,
                                  finding.suggestPasskey, finding.clusterSize});
                }
            }
            result.report.affectedEntries.reserve(result.affectedIndexes.size());
            for (const auto entryIndex : std::as_const(result.affectedIndexes)) {
                const auto& handle = handles.at(entryIndex);
                if (handle.entry) {
                    result.report.affectedEntries.insert(handle.uuid);
                }
            }
            result.report.uniqueAttention = static_cast<int>(result.report.affectedEntries.size());
            return std::move(result.report);
        }
    }

    QUrl websiteUrl(const QString& website)
    {
        const auto text = website.trimmed();
        if (text.isEmpty() || text.contains(u'{') || text.contains(u'}') || text.startsWith(u'/')) {
            return {};
        }
        QUrl url(text, QUrl::StrictMode);
        if (url.scheme().isEmpty() || (!text.contains(QStringLiteral("://")) && url.host().isEmpty())) {
            url = QUrl(QStringLiteral("https://") + text, QUrl::StrictMode);
        }
        if (!url.isValid() || (url.scheme() != u"https" && url.scheme() != u"http")
            || !url.host().contains(u'.') || !url.userInfo().isEmpty()) {
            return {};
        }
        return url;
    }

    QString sharedCredentialFamily(const QString& website)
    {
        const QUrl url = websiteUrl(website);
        if (!url.isValid()) {
            return {};
        }
        QString host = url.host().toLower();
        if (host.startsWith(QLatin1String("www."))) {
            host.remove(0, 4);
        }
        static const struct
        {
            const char* suffix;
            const char* family;
        } families[] = {
            {"google.com", "google"},
            {"youtube.com", "google"},
            {"gmail.com", "google"},
            {"googleusercontent.com", "google"},
            {"microsoft.com", "microsoft"},
            {"live.com", "microsoft"},
            {"outlook.com", "microsoft"},
            {"office.com", "microsoft"},
            {"microsoftonline.com", "microsoft"},
            {"xbox.com", "microsoft"},
            {"apple.com", "apple"},
            {"icloud.com", "apple"},
            {"facebook.com", "meta"},
            {"instagram.com", "meta"},
            {"messenger.com", "meta"},
            {"threads.net", "meta"},
            {"amazon.com", "amazon"},
            {"aws.amazon.com", "amazon"},
            {"audible.com", "amazon"},
            {"proton.me", "proton"},
            {"protonmail.com", "proton"},
        };
        for (const auto& entry : families) {
            const QLatin1String suffix(entry.suffix);
            if (host == suffix || host.endsWith(QLatin1Char('.') + suffix)) {
                return QString::fromLatin1(entry.family);
            }
        }
        return {};
    }

    Site siteForWebsite(const QString& website)
    {
        static const auto sites = [] {
            initQaflSites();
            QHash<QByteArray, Site> directory;
            QFile file(QStringLiteral(":/qafl/sites/2fa-passkeys.json"));
            if (file.open(QIODevice::ReadOnly)) {
                const auto records = QJsonDocument::fromJson(file.readAll()).object().value("sites").toObject();
                for (auto it = records.begin(); it != records.end(); ++it) {
                    const auto row = it.value().toObject();
                    directory.insert(it.key().toLatin1(),
                                     {row.value("totp").toBool(),
                                      row.value("passkey").toBool(),
                                      QUrl(row.value("security").toString()),
                                      QUrl(row.value("changePassword").toString())});
                }
            }
            return directory;
        }();
        auto host = QUrl::toAce(websiteUrl(website).host()).toLower();
        if (host.endsWith('.')) {
            host.chop(1);
        }
        for (auto dot = host.indexOf('.'); dot >= 0; dot = host.indexOf('.')) {
            const auto site = sites.constFind(host);
            if (site != sites.cend()) {
                return *site;
            }
            host.remove(0, dot + 1);
        }
        return {};
    }

    Survival vaultSurvival(const Database& database)
    {
        const auto kdf = database.kdf();
        const auto argon2 = qSharedPointerDynamicCast<Argon2Kdf>(kdf);
        // A local baseline for memory-hard settings, independent of the machine's timing or tuning.
        const bool strong = argon2 && argon2->memory() >= Argon2Kdf::toKibibytes(64) && argon2->rounds() >= 3;
        return {KeePass2::cipherToString(database.cipher()),
                KeePass2::kdfToString(kdf ? kdf->uuid() : QUuid()),
                strong,
                config()->get(Config::BackupBeforeSave).toBool()};
    }

    Strength strengthOf(const PasswordHealth& health)
    {
        switch (health.quality()) {
        case PasswordHealth::Quality::Bad:
        case PasswordHealth::Quality::Poor: return Strength::VeryWeak;
        case PasswordHealth::Quality::Weak: return Strength::Weak;
        case PasswordHealth::Quality::Good: return Strength::Good;
        case PasswordHealth::Quality::Excellent: return Strength::Excellent;
        }
        return Strength::VeryWeak;
    }

    bool countsForReuse(const Entry* entry, const QString& password)
    {
        // Password references always start with an opening brace. Skip matching ordinary passwords.
        return !password.isEmpty() && !entry->isRecycled()
               && (!password.contains(QLatin1Char('{')) || !entry->isAttributeReference(EntryAttributes::PasswordKey));
    }

    QString reuseText(int count)
    {
        return Text::tr("Used in %n item(s)", nullptr, count);
    }

    QString attentionText(int count)
    {
        if (count == 0) {
            return Text::tr("Nothing to fix right now");
        }
        return count == 1 ? Text::tr("1 item worth fixing") : Text::tr("%n items worth fixing", nullptr, count);
    }

    QDateTime passwordChangedAt(const Entry* entry)
    {
        const auto current = entry->password();
        const auto& history = entry->historyItems(); // oldest to newest
        for (qsizetype i = history.size() - 1; i >= 0; --i) {
            if (history[i]->password() != current) {
                // The version after this one is the first that carries the current password.
                const auto changed = i + 1 < history.size() ? history[i + 1]->timeInfo().lastModificationTime()
                                                            : entry->timeInfo().lastModificationTime();
                return changed.isValid() ? changed : entry->timeInfo().creationTime();
            }
        }
        return entry->timeInfo().creationTime();
    }

    QList<RecoveryCodeItem> parseRecoveryCodes(const QString& raw)
    {
        QList<RecoveryCodeItem> items;
        const auto lines = raw.split(QLatin1Char('\n'));
        for (const QString& line : lines) {
            const QString trimmed = line.trimmed();
            if (trimmed.isEmpty()) {
                continue;
            }
            if (trimmed.startsWith(QLatin1String("[x]"), Qt::CaseInsensitive)) {
                const QString code = trimmed.mid(3).trimmed();
                if (!code.isEmpty()) {
                    items.append({code, true});
                }
            } else if (trimmed.startsWith(QLatin1String("[ ]"))) {
                const QString code = trimmed.mid(3).trimmed();
                if (!code.isEmpty()) {
                    items.append({code, false});
                }
            } else {
                items.append({trimmed, false});
            }
        }
        return items;
    }

    QString serializeRecoveryCodes(const QList<RecoveryCodeItem>& items)
    {
        QStringList lines;
        lines.reserve(items.size());
        for (const auto& item : items) {
            const QString clean = item.code.trimmed();
            if (!clean.isEmpty()) {
                lines.append((item.used ? QStringLiteral("[x] ") : QStringLiteral("[ ] ")) + clean);
            }
        }
        return lines.join(QLatin1Char('\n'));
    }

    bool recoveryCodeStats(const Entry* entry, int& remainingOut, int& totalOut)
    {
        remainingOut = -1;
        totalOut = 0;
        if (!entry || !entry->attributes()) {
            return false;
        }
        const auto key = QString::fromLatin1(RecoveryCodesAttribute);
        if (!entry->attributes()->contains(key)) {
            return false;
        }
        const auto items = parseRecoveryCodes(entry->attributes()->value(key));
        totalOut = static_cast<int>(items.size());
        if (totalOut == 0) {
            return false;
        }
        int remaining = 0;
        for (const auto& item : items) {
            if (!item.used) {
                ++remaining;
            }
        }
        remainingOut = remaining;
        return true;
    }

    Report analyze(const QSharedPointer<Database>& database, const QDateTime& now)
    {
        if (!database || !database->rootGroup()) {
            return {};
        }
        Snapshot snapshot;
        snapshot.salt = randomGen()->randomArray(32);
        snapshot.now = now;
        snapshot.loginType = NewItem::typeIndex(u"login");
        QList<EntryHandle> handles;
        const auto entries = database->rootGroup()->entriesRecursive();
        for (auto* entry : entries) {
            snapshotEntry(snapshot, handles, entry, *database);
        }
        return attachEntries(analyzeSnapshot(snapshot), handles);
    }

    struct Analysis::State
    {
        Database* database = nullptr;
        QPointer<const Group> root;
        std::unique_ptr<QObject> groupConnections;
        QTimer work;
        QTimer expiry;
        std::shared_ptr<std::atomic<quint64>> generation = std::make_shared<std::atomic<quint64>>(0);
        quint64 revision = 0;
        std::optional<Report> report;
        std::shared_ptr<Snapshot> snapshot;
        QList<Entry*> pending;
        QList<EntryHandle> handles;
        qsizetype cursor = 0;
        bool running = false;
    };

    Analysis* Analysis::forDatabase(Database* database)
    {
        if (!database) {
            return nullptr;
        }
        auto* analysis = database->findChild<Analysis*>(QString(), Qt::FindDirectChildrenOnly);
        return analysis ? analysis : new Analysis(database);
    }

    const Report* Analysis::cachedReport(const Database* database)
    {
        const auto* analysis = database ? database->findChild<Analysis*>(QString(), Qt::FindDirectChildrenOnly)
                                        : nullptr;
        return analysis ? analysis->latest() : nullptr;
    }

    Analysis::Analysis(Database* database)
        : QObject(database)
        , m_state(std::make_unique<State>())
    {
        auto& state = *m_state;
        state.database = database;
        state.revision = database->dirtyRevision();
        state.work.setSingleShot(true);
        state.expiry.setSingleShot(true);
        state.expiry.setTimerType(Qt::PreciseTimer);
        connect(&state.work, &QTimer::timeout, this, [this] {
            if (m_state->snapshot) {
                collect();
            } else {
                start();
            }
        });
        connect(&state.expiry, &QTimer::timeout, this, &Analysis::clear);
        connect(database, &Database::databaseDiscarded, this, &Analysis::clear);
        connect(database, &Database::modified, this, [this] {
            if (m_state->revision != m_state->database->dirtyRevision()) {
                clear();
            }
        });
        const auto topologyChanged = [this] {
            watchGroups();
            clear();
        };
        connect(database, &Database::groupAdded, this, topologyChanged);
        connect(database, &Database::groupRemoved, this, topologyChanged);
        connect(database, &Database::groupMoved, this, topologyChanged);
        connect(database, &Database::groupDataChanged, this, &Analysis::clear);
        connect(database->metadata(), &ModifiableObject::modified, this, &Analysis::clear);
        watchGroups();
    }

    Analysis::~Analysis()
    {
        m_state->generation->fetch_add(1, std::memory_order_relaxed);
    }

    void Analysis::watchGroups()
    {
        auto& state = *m_state;
        state.groupConnections = std::make_unique<QObject>();
        state.root = state.database->rootGroup();
        if (!state.root) {
            return;
        }
        auto* receiver = state.groupConnections.get();
        connect(state.root.data(), &QObject::destroyed, receiver, [this] { clear(); });
        for (const auto* group : state.root->groupsRecursive(true)) {
            connect(group, &Group::entryModified, receiver, [this] { clear(); });
            connect(group, &Group::entryAdded, receiver, [this] { clear(); });
            connect(group, &Group::entryRemoved, receiver, [this] { clear(); });
        }
    }

    const Report* Analysis::latest() const
    {
        const auto& state = *m_state;
        return state.report && state.root && state.root == state.database->rootGroup()
                       && state.revision == state.database->dirtyRevision()
                   ? &*state.report
                   : nullptr;
    }

    void Analysis::clear()
    {
        auto& state = *m_state;
        const bool changed = state.running || state.report.has_value();
        state.generation->fetch_add(1, std::memory_order_relaxed);
        state.revision = state.database->dirtyRevision();
        state.expiry.stop();
        state.work.stop();
        state.running = false;
        state.snapshot.reset();
        state.pending.clear();
        state.handles.clear();
        state.report.reset();
        if (changed) {
            emit reportChanged();
        }
    }

    bool Analysis::isRunning() const
    {
        return m_state->running;
    }

    void Analysis::request(bool refresh)
    {
        auto& state = *m_state;
        if (state.root != state.database->rootGroup()) {
            watchGroups();
            clear();
        } else if (state.revision != state.database->dirtyRevision()) {
            clear();
        }
        if (state.root && !state.running && (refresh || !state.report)) {
            state.running = true;
            state.work.start(0);
        }
    }

    void Analysis::start()
    {
        auto& state = *m_state;
        if (!state.root) {
            clear();
            return;
        }
        state.revision = state.database->dirtyRevision();
        state.snapshot = std::make_shared<Snapshot>();
        state.snapshot->now = QDateTime::currentDateTime();
        state.snapshot->salt = randomGen()->randomArray(32);
        state.snapshot->loginType = NewItem::typeIndex(u"login");
        state.pending = state.root->entriesRecursive();
        state.snapshot->entries.reserve(state.pending.size());
        state.handles.reserve(state.pending.size());
        state.cursor = 0;
        collect();
    }

    void Analysis::collect()
    {
        auto& state = *m_state;
        if (!state.root || state.root != state.database->rootGroup() || state.revision != state.database->dirtyRevision()) {
            clear();
            return;
        }
        const auto end = qMin(state.cursor + 128, state.pending.size());
        for (; state.cursor < end; ++state.cursor) {
            snapshotEntry(*state.snapshot, state.handles, state.pending.at(state.cursor), *state.database);
        }
        if (state.cursor < state.pending.size()) {
            state.work.start(0);
            return;
        }
        state.pending.clear();
        const auto generation = state.generation->load(std::memory_order_relaxed);
        auto* watcher = new QFutureWatcher<AnalysisResult>(this);
        connect(watcher, &QFutureWatcher<AnalysisResult>::finished, this, [this, watcher, generation] {
            watcher->deleteLater();
            auto& currentState = *m_state;
            if (generation != currentState.generation->load(std::memory_order_relaxed)) {
                return;
            }
            if (!currentState.root || currentState.root != currentState.database->rootGroup()
                || currentState.revision != currentState.database->dirtyRevision()) {
                clear();
                return;
            }
            auto result = watcher->result();
            const auto validUntil = result.validUntil;
            const auto milliseconds = QDateTime::currentDateTime().msecsTo(validUntil);
            if (validUntil.isValid() && milliseconds <= 0) {
                clear();
                return;
            }
            currentState.report = attachEntries(std::move(result), currentState.handles);
            currentState.handles.clear();
            currentState.running = false;
            if (validUntil.isValid()) {
                currentState.expiry.start(static_cast<int>(qMin<qint64>(milliseconds, std::numeric_limits<int>::max())));
            }
            emit reportChanged();
        });
        watcher->setFuture(QtConcurrent::run([snapshot = std::move(state.snapshot), token = state.generation, generation] {
            return analyzeSnapshot(*snapshot, token.get(), generation);
        }));
    }

    namespace
    {
        enum class RowAction { GuidedUpdate, Open, SecuritySettings, Ignore, Restore };

        bool canGuide(Category category)
        {
            return category == Category::Reused || category == Category::Weak || category == Category::Breached
                   || category == Category::Old;
        }

        QString actionText(RowAction action)
        {
            switch (action) {
            case RowAction::GuidedUpdate: return Text::tr("Guided update");
            case RowAction::Open: return Text::tr("Open");
            case RowAction::SecuritySettings: return Text::tr("Open security settings");
            case RowAction::Ignore: return Text::tr("Ignore");
            case RowAction::Restore: return Text::tr("Restore");
            }
            return {};
        }

        QString clusterText(int accounts)
        {
            return Text::tr("%n accounts share one password", nullptr, accounts);
        }
    }

    class DetailModel final : public QAbstractListModel
    {
    public:
        enum Role { TitleRole = Qt::UserRole + 1, UsernameRole, ReasonRole, ActionsRole, HeaderRole };

        explicit DetailModel(QObject* parent)
            : QAbstractListModel(parent)
        {
        }

        void setDetails(const Report* report, Category category, const QWeakPointer<Database>& database)
        {
            beginResetModel();
            m_items = report ? report->of(category) : QList<Item>();
            m_headers = report && category == Category::Reused ? report->reuseHeaders : QList<int>();
            m_category = category;
            m_database = database;
            endResetModel();
        }

        int rowCount(const QModelIndex& parent = {}) const override
        {
            return parent.isValid() ? 0 : static_cast<int>(m_items.size() + m_headers.size());
        }

        Item itemAt(const QModelIndex& index) const
        {
            if (!index.isValid() || index.model() != this || index.row() >= rowCount()) {
                return {};
            }
            const auto header = std::lower_bound(m_headers.cbegin(), m_headers.cend(), index.row());
            if (header != m_headers.cend() && *header == index.row()) {
                return {};
            }
            return m_items.at(index.row() - (header - m_headers.cbegin()));
        }

        Category category() const
        {
            return m_category;
        }

        Qt::ItemFlags flags(const QModelIndex& index) const override
        {
            return itemAt(index).entry ? Qt::ItemIsSelectable | Qt::ItemIsEnabled : Qt::NoItemFlags;
        }

        QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override
        {
            if (!index.isValid() || index.model() != this || index.row() >= rowCount()) {
                return {};
            }
            const auto header = std::lower_bound(m_headers.cbegin(), m_headers.cend(), index.row());
            const auto& item = m_items.at(index.row() - (header - m_headers.cbegin()));
            if (header != m_headers.cend() && *header == index.row()) {
                if (role == Qt::DisplayRole || role == Qt::AccessibleTextRole || role == TitleRole) {
                    return clusterText(item.clusterSize);
                }
                return role == HeaderRole ? QVariant(true) : QVariant();
            }
            const auto database = m_database.toStrongRef();
            if (!database || !item.entry) {
                return {};
            }
            switch (role) {
            case Qt::DisplayRole:
            case Qt::AccessibleTextRole:
            case TitleRole:
                return entryTitle(item.entry, *database);
            case UsernameRole:
                return entryUsername(item.entry, *database);
            case ReasonRole: {
                QStringList reasons;
                if (!item.reason.isEmpty()) {
                    reasons.append(item.reason);
                }
                if (m_category == Category::Reused) {
                    reasons.append(reuseText(item.clusterSize));
                } else if (m_category == Category::Breached) {
                    reasons.append(Text::tr("Found in a breach"));
                }
                if (item.suggestTotp) {
                    reasons.append(Text::tr("No verification code saved in Qafl"));
                }
                if (item.suggestPasskey) {
                    reasons.append(Text::tr("Supports passkeys"));
                }
                return reasons.join(QStringLiteral(" · "));
            }
            case ActionsRole: {
                QStringList actions;
                for (const auto action : actionsFor(item)) {
                    actions.append(actionText(action));
                }
                return actions;
            }
            case Qt::AccessibleDescriptionRole: {
                QStringList parts;
                for (const int part : {int(UsernameRole), int(ReasonRole)}) {
                    const auto text = data(index, part).toString();
                    if (!text.isEmpty()) {
                        parts.append(text);
                    }
                }
                parts.append(data(index, ActionsRole).toStringList());
                return parts.join(QStringLiteral(". "));
            }
            default:
                return {};
            }
        }

        QList<RowAction> actionsFor(const Item& item) const
        {
            if (!item.entry) {
                return {};
            }
            if (m_category == Category::Ignored) {
                return {RowAction::Restore};
            }
            QList<RowAction> actions;
            if (canGuide(m_category)) {
                actions.append(RowAction::GuidedUpdate);
            }
            actions.append(RowAction::Open);
            if (m_category == Category::Upgrades && !securityUrl(item).isEmpty()) {
                actions.append(RowAction::SecuritySettings);
            }
            actions.append(RowAction::Ignore);
            return actions;
        }

        static QUrl securityUrl(const Item& item)
        {
            const auto url = siteForWebsite(item.entry->attributes()->value(EntryAttributes::URLKey)).security;
            return url.isValid() && url.scheme() == u"https" ? url : QUrl();
        }

    private:
        QWeakPointer<Database> m_database;
        QList<Item> m_items;
        QList<int> m_headers;
        Category m_category = Category::Reused;
    };

    namespace
    {
        class DetailDelegate final : public QStyledItemDelegate
        {
        public:
            explicit DetailDelegate(QObject* parent)
                : QStyledItemDelegate(parent)
            {
            }

            QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex&) const override
            {
                return {1, qMax(96, 4 * option.fontMetrics.height() + 22)};
            }

            static QList<QRect> actionRects(const QRect& row, Qt::LayoutDirection direction, int count)
            {
                QList<QRect> rects;
                if (count == 0) {
                    return rects;
                }
                constexpr int gap = 6;
                const auto width = qMax(1, (row.width() - 20 - (count - 1) * gap) / count);
                for (int i = 0; i < count; ++i) {
                    const QRect bounds(row.left() + 10 + i * (width + gap), row.bottom() - 33, width, 25);
                    rects.append(QStyle::visualRect(direction, row, bounds));
                }
                return rects;
            }

            void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
            {
                painter->save();
                painter->setClipRect(option.rect);
                painter->setRenderHint(QPainter::Antialiasing);
                const auto colors = current();
                const bool header = index.data(DetailModel::HeaderRole).toBool();
                const auto row = option.rect.adjusted(1, 1, -1, -3);
                const bool selected = option.state.testFlag(QStyle::State_Selected);
                painter->setPen(QColor(selected ? colors.accent : colors.borderSubtle));
                painter->setBrush(header || selected ? QBrush(QColor(colors.accentSubtle))
                                                      : option.palette.brush(QPalette::Base));
                painter->drawRoundedRect(row, 7, 7);
                const auto drawLine = [&](int top, const QString& text, const QFont& font, const QColor& color) {
                    const QRect bounds(row.left() + 10, top, row.width() - 20, QFontMetrics(font).height());
                    painter->setFont(font);
                    painter->setPen(color);
                    painter->drawText(bounds, QStyle::visualAlignment(option.direction, Qt::AlignLeading),
                                      QFontMetrics(font).elidedText(text, Qt::ElideRight, bounds.width()));
                };
                const auto titleFont = Type::bodyStrong();
                const auto captionFont = Type::caption();
                const auto titleHeight = QFontMetrics(titleFont).height();
                const auto captionHeight = QFontMetrics(captionFont).height();
                drawLine(header ? row.center().y() - titleHeight / 2 : row.top() + 7,
                         index.data(DetailModel::TitleRole).toString(), titleFont, QColor(colors.textPrimary));
                if (!header) {
                    const auto user = index.data(DetailModel::UsernameRole).toString();
                    const auto textTop = row.top() + 7 + titleHeight;
                    drawLine(textTop, user, captionFont, QColor(colors.textSecondary));
                    drawLine(textTop + (user.isEmpty() ? 0 : captionHeight),
                             index.data(DetailModel::ReasonRole).toString(), captionFont, QColor(colors.textSecondary));
                    const auto actions = index.data(DetailModel::ActionsRole).toStringList();
                    const auto rects = actionRects(option.rect, option.direction, static_cast<int>(actions.size()));
                    const auto* style = option.widget ? option.widget->style() : QApplication::style();
                    for (qsizetype i = 0; i < actions.size(); ++i) {
                        QStyleOptionButton action;
                        action.rect = rects.at(i);
                        action.state = QStyle::State_Enabled;
                        action.palette = option.palette;
                        action.direction = option.direction;
                        action.fontMetrics = QFontMetrics(Type::controlLabelRegular());
                        if ((option.state & QStyle::State_HasFocus) && i == m_action) {
                            action.state |= QStyle::State_HasFocus | QStyle::State_KeyboardFocusChange;
                        }
                        action.text = action.fontMetrics.elidedText(actions.at(i), Qt::ElideRight,
                                                                    qMax(0, action.rect.width() - 14));
                        painter->setFont(Type::controlLabelRegular());
                        style->drawControl(QStyle::CE_PushButton, &action, painter, option.widget);
                    }
                }
                painter->restore();
            }

            qsizetype m_action = 0;
            QPersistentModelIndex m_pressedIndex;
            qsizetype m_pressedAction = -1;
        };
    }

    Widget::Widget(QWidget* parent)
        : QWidget(parent)
        , m_scroll(new QScrollArea(this))
    {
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
        columns->setContentsMargins(16, 14, 16, 16);
        auto* content = new QWidget(scrollBody);
        content->setMaximumWidth(880);
        columns->addStretch(1);
        columns->addWidget(content, 100);
        columns->addStretch(1);
        auto* page = new QVBoxLayout(content);
        page->setContentsMargins(0, 0, 0, 0);
        page->setSpacing(12);

        auto* header = new QHBoxLayout;
        header->setSpacing(12);
        auto* words = new QVBoxLayout;
        words->setSpacing(2);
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
        cleanLayout->setContentsMargins(16, 24, 16, 24);
        cleanLayout->setSpacing(6);
        auto* cleanIcon = new QLabel(m_cleanState);
        const auto refreshCleanIcon = [cleanIcon] {
            cleanIcon->setPixmap(icons()->icon(QStringLiteral("security-high"), true, QColor(current().accent))
                                    .pixmap(QSize(36, 36), cleanIcon->devicePixelRatioF()));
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
        m_split->setSpacing(12);
        auto* rail = new QWidget(m_issues);
        rail->setObjectName(QStringLiteral("qaflRadarCategories"));
        rail->setAccessibleName(Text::tr("Issue categories"));
        auto* railLayout = new QVBoxLayout(rail);
        railLayout->setContentsMargins(0, 0, 0, 0);
        railLayout->setSpacing(6);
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
        m_list->setMinimumHeight(290);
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
        m_survivalLayout->setSpacing(8);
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
        m_breachStatus->setText(Text::tr("Off · Runs only when you choose to check."));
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
                Text::tr("Run an online breach check?"),
                Text::tr("Qafl will send only the first five characters of each password’s SHA-1 hash to Have I Been "
                         "Pwned using your proxy settings. The remaining 35 characters are compared locally."),
                QMessageBox::Yes | QMessageBox::Cancel, this);
            prompt->setObjectName(QStringLiteral("qaflRadarBreachConsent"));
            prompt->setAttribute(Qt::WA_DeleteOnClose);
            prompt->setDefaultButton(QMessageBox::Cancel);
            prompt->button(QMessageBox::Yes)->setText(Text::tr("Run breach check"));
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

    void install(ReportsDialog*)
    {
        // The ReportsDialog constructor still calls this hook before installing the existing report pages.
    }

    void styleNavigation(ReportsDialog* dialog)
    {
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
