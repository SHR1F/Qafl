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

#include "QaflWatchtower.h"
#include "QaflLanguage.h"
#include "QaflNewItem.h"
#include "QaflPalette.h"
#include "QaflSettingsPages.h"
#include "QaflShell.h"
#include "QaflType.h"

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

#include <QAction>
#include <QBoxLayout>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QScopedValueRollback>
#include <QScrollArea>
#include <QSet>

#include <algorithm>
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
             {RADAR_TEXT("Pick an account in the chain."), RADAR_TEXT("Use Guided Rotate to change its password."),
              RADAR_TEXT("Repeat until each account has a unique password.")}},
            {RADAR_TEXT("Weak passwords"),
             RADAR_TEXT("These passwords are easy to guess."),
             RADAR_TEXT("A guessable password can expose the account even without a data breach."),
             {RADAR_TEXT("Choose an affected account."), RADAR_TEXT("Generate a strong, unique replacement."),
              RADAR_TEXT("Change it at the site, then save it in the vault.")}},
            {RADAR_TEXT("Found in a breach"),
             RADAR_TEXT("The optional online check found these passwords in known breach data."),
             RADAR_TEXT("Someone may already know a password that appeared in a breach."),
             {RADAR_TEXT("Start Guided Rotate for the affected account."),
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
             RADAR_TEXT("The offline directory lists an upgrade for these logins."),
             RADAR_TEXT("An additional factor or a passkey can protect access if a password is stolen."),
             {RADAR_TEXT("Open the site's security settings."), RADAR_TEXT("Enable an available sign-in upgrade."),
              RADAR_TEXT("Save the authenticator or passkey with the login.")}},
            {RADAR_TEXT("Old passwords"),
             RADAR_TEXT("These passwords have been unchanged for more than a year."),
             RADAR_TEXT("An older password may still be known to someone who previously had access."),
             {RADAR_TEXT("Review whether the account still needs this password."),
              RADAR_TEXT("Use Guided Rotate if you decide to replace it."),
              RADAR_TEXT("Save the replacement after the site accepts it.")}},
            {RADAR_TEXT("Ignored"),
             RADAR_TEXT("You excluded these items from reports."),
             RADAR_TEXT("Ignored items are skipped when Radar looks for issues."),
             {RADAR_TEXT("Review an ignored item."), RADAR_TEXT("Choose Undo ignore to include it again."),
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

        QByteArray saltedPasswordHash(const QByteArray& salt, const QString& password)
        {
            QCryptographicHash hash(QCryptographicHash::Sha256);
            hash.addData(salt);
            hash.addData(QByteArray::fromRawData(reinterpret_cast<const char*>(password.utf16()),
                                                 password.size() * sizeof(char16_t)));
            return hash.result();
        }

        struct PasswordGroup
        {
            int id = 0;
            QList<QPointer<Entry>> entries;
        };

        // The hash table is local to the analysis or breach preparation. Its keys never enter the report.
        QHash<QByteArray, PasswordGroup> passwordGroups(const QList<Entry*>& entries, const QByteArray& salt)
        {
            QHash<QByteArray, PasswordGroup> groups;
            for (auto* entry : entries) {
                if (entry->excludeFromReports()) {
                    continue;
                }
                const auto password = entry->password();
                if (countsForReuse(entry, password)) {
                    const auto hash = saltedPasswordHash(salt, password);
                    auto it = groups.find(hash);
                    if (it == groups.end()) {
                        it = groups.insert(hash, {static_cast<int>(groups.size()) + 1, {}});
                    }
                    it->entries.append(entry);
                }
            }
            return groups;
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

        QVBoxLayout* card(QWidget* parent, const char* name, QWidget** widget = nullptr)
        {
            auto* frame = new QWidget(parent);
            frame->setObjectName(QLatin1String(name));
            frame->setProperty("qaflRadarCard", true);
            auto* layout = new QVBoxLayout(frame);
            layout->setContentsMargins(14, 12, 14, 12);
            layout->setSpacing(7);
            if (widget) {
                *widget = frame;
            }
            return layout;
        }

        int distinctCount(const Report& report, std::initializer_list<Category> categories)
        {
            QSet<const Entry*> entries;
            for (auto category : categories) {
                for (const auto& item : report.of(category)) {
                    if (item.entry) {
                        entries.insert(item.entry);
                    }
                }
            }
            return static_cast<int>(entries.size());
        }

        void summarize(Report& report)
        {
            constexpr std::array<int, CategoryCount> penaltyByCategory{{8, 10, 10, 6, 2, 0, 3, 0}};
            QHash<const Entry*, int> severity;
            for (std::size_t i = 0; i < indexOf(Category::Ignored); ++i) {
                for (const auto& item : report.items[i]) {
                    if (item.entry) {
                        auto& penalty = severity[item.entry.data()];
                        penalty = qMax(penalty, penaltyByCategory[i]);
                    }
                }
            }
            report.attention = static_cast<int>(severity.size());
            qint64 penaltyTenths = 0;
            for (auto it = severity.cbegin(); it != severity.cend(); ++it) {
                if (it.value() > 0 && !it.key()->password().isEmpty()) {
                    penaltyTenths += it.value();
                }
            }
            report.score = report.eligible > 0
                               ? qBound(0, qRound(100.0 - 10.0 * penaltyTenths / report.eligible), 100)
                               : 100;
        }

        class ScoreRing final : public QWidget
        {
        public:
            explicit ScoreRing(QWidget* parent)
                : QWidget(parent)
            {
                setObjectName(QStringLiteral("qaflWatchtowerScoreRing"));
                setFixedSize(60, 60);
            }

            void setScore(std::optional<int> score)
            {
                m_score = score;
                setAccessibleName(score ? Text::tr("Safety score %1 of 100").arg(*score) : QString());
                update();
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                QPainter painter(this);
                paintScoreRing(&painter, rect(), m_score, 5.0);
            }

        private:
            std::optional<int> m_score;
        };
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

    QString scoreLabel(int score)
    {
        if (score >= 90) {
            return Text::tr("Excellent");
        }
        if (score >= 70) {
            return Text::tr("Good");
        }
        if (score >= 50) {
            return Text::tr("Fair");
        }
        return Text::tr("Needs work");
    }

    void paintScoreRing(QPainter* painter, const QRect& rect, std::optional<int> score, qreal strokeWidth)
    {
        if (!painter || rect.isEmpty()) {
            return;
        }
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setRenderHint(QPainter::TextAntialiasing);
        const auto colors = Qafl::current();

        const qreal inset = strokeWidth / 2.0 + 0.5;
        const QRectF ringRect = QRectF(rect).adjusted(inset, inset, -inset, -inset);

        // Track in border.subtle.
        painter->setPen(QPen(QColor(colors.borderSubtle), strokeWidth, Qt::SolidLine, Qt::FlatCap));
        painter->setBrush(Qt::NoBrush);
        painter->drawEllipse(ringRect);

        // Arc in a status token (success for Excellent/Good, warning for Fair, danger for Needs work).
        QString centerText;
        QColor textColor(colors.textPrimary);
        if (score.has_value()) {
            const int clamped = qBound(0, *score, 100);
            if (clamped > 0) {
                const QRgb arcRgb = clamped >= 70 ? colors.success : (clamped >= 50 ? colors.warning : colors.danger);
                painter->setPen(QPen(QColor(arcRgb), strokeWidth, Qt::SolidLine, Qt::RoundCap));
                if (clamped >= 100) {
                    painter->drawEllipse(ringRect);
                } else {
                    constexpr int startAngle = 90 * 16; // 12 o'clock
                    const int spanAngle = -qRound(360.0 * 16.0 * clamped / 100.0);
                    painter->drawArc(ringRect, startAngle, spanAngle);
                }
            }
            centerText = formatNumber(clamped);
        } else {
            centerText = QStringLiteral("\u2014");
            textColor = QColor(colors.textSecondary);
        }

        // Number uses text.primary (not the arc color) so contrast stays at text level on every theme.
        const int innerDiameter = qRound(qMin(ringRect.width(), ringRect.height()) - strokeWidth);
        const int innerWidth = innerDiameter - 6;
        const int maxHeight = innerDiameter - 14;
        const auto fits = [&](const QFont& candidate) {
            const QFontMetrics metrics(candidate);
            return metrics.horizontalAdvance(centerText) <= innerWidth && metrics.height() <= maxHeight;
        };
        QFont font = Type::title();
        if (!fits(font)) {
            font = Type::subtitle();
        }
        if (!fits(font)) {
            font = Type::bodyStrong();
        }
        if (!fits(font)) {
            font = Type::captionStrong();
        }
        painter->setFont(font);
        painter->setPen(textColor);
        painter->drawText(rect, Qt::AlignCenter, centerText);
        painter->restore();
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

    Report analyze(const QSharedPointer<Database>& database, const QDateTime& now)
    {
        Report report;
        if (!database || !database->rootGroup()) {
            return report;
        }
        const auto entries = database->rootGroup()->entriesRecursive();
        const auto salt = randomGen()->randomArray(32);
        const auto groups = passwordGroups(entries, salt);
        const auto append = [&](Category category, const Item& item) {
            report.items[indexOf(category)].append(item);
        };
        const auto shortDate = [](const QDateTime& value) {
            return formatDate(value);
        };

        const int loginType = NewItem::typeIndex(u"login");
        for (auto* entry : entries) {
            if (entry->isRecycled()) {
                continue;
            }
            Item item;
            item.entry = entry;
            if (entry->excludeFromReports()) {
                append(Category::Ignored, item);
                continue;
            }
            const auto& expiry = entry->timeInfo();
            if (expiry.expires() && expiry.expiryTime() <= now.addDays(ExpiringWithinDays)) {
                const bool expired = expiry.expiryTime() <= now;
                item.reason = expired ? Text::tr("Expired %1").arg(shortDate(expiry.expiryTime()))
                                      : Text::tr("Expires on %1").arg(shortDate(expiry.expiryTime()));
                append(expired ? Category::Expired : Category::Expiring, item);
            }

            const auto password = entry->password();
            if (NewItem::detectTypeIndex(entry) == loginType
                && (!password.isEmpty() || entry->hasPasskey() || entry->hasTotp())) {
                const auto site = siteForWebsite(entry->attributes()->value(EntryAttributes::URLKey));
                const bool suggestTotp = site.totp && !entry->hasTotp();
                const bool suggestPasskey = site.passkey && !entry->hasPasskey();
                if (suggestTotp || suggestPasskey) {
                    append(Category::Upgrades, Item{entry, 0, {}, suggestTotp, suggestPasskey});
                }
            }
            if (password.isEmpty()) {
                continue;
            }
            ++report.eligible;
            const bool reference = entry->isAttributeReference(EntryAttributes::PasswordKey);
            if (!reference) {
                const PasswordHealth health(password);
                const auto strength = strengthOf(health);
                if (strength <= Strength::Weak) {
                    item.reason = strength == Strength::Weak ? Text::tr("Weak") : Text::tr("Very weak");
                    append(Category::Weak, item);
                }
                const auto cluster = groups.constFind(saltedPasswordHash(salt, password));
                if (cluster != groups.cend() && cluster->entries.size() > 1) {
                    append(Category::Reused, Item{entry, cluster->id, {}, false, false});
                }
                const auto changed = passwordChangedAt(entry);
                if (changed.isValid() && changed.addDays(OldAfterDays) < now) {
                    item.reason = Text::tr("Not changed since %1").arg(shortDate(changed));
                    append(Category::Old, item);
                }
            }
        }

        for (auto& items : report.items) {
            std::stable_sort(items.begin(), items.end(), [&](const Item& lhs, const Item& rhs) {
                if (lhs.cluster != rhs.cluster) {
                    return lhs.cluster < rhs.cluster;
                }
                return QString::localeAwareCompare(entryTitle(lhs.entry, *database),
                                                   entryTitle(rhs.entry, *database)) < 0;
            });
        }
        summarize(report);
        return report;
    }

    Widget::Widget(QWidget* parent)
        : QWidget(parent)
        , m_scroll(new QScrollArea(this))
    {
        setObjectName(QStringLiteral("qaflWatchtower"));
        setAccessibleName(Text::tr("Security Radar"));
        auto* outer = new QVBoxLayout(this);
        outer->setContentsMargins(0, 0, 0, 0);
        m_scroll->setObjectName(QStringLiteral("qaflRadarScroll"));
        m_scroll->setWidgetResizable(true);
        m_scroll->setFrameShape(QFrame::NoFrame);
        outer->addWidget(m_scroll);
        auto* content = new QWidget;
        auto* page = new QVBoxLayout(content);
        page->setContentsMargins(16, 14, 16, 16);
        page->setSpacing(12);

        m_header = new QBoxLayout(QBoxLayout::LeftToRight);
        m_header->setSpacing(12);
        auto* heading = new QHBoxLayout;
        heading->setSpacing(12);
        m_scoreRing = new ScoreRing(content);
        heading->addWidget(m_scoreRing);
        auto* words = new QVBoxLayout;
        words->setSpacing(2);
        words->addWidget(label(content, Text::tr("Security Radar"), Type::title));
        m_summary = label(content);
        m_summary->setObjectName(QStringLiteral("qaflRadarSummary"));
        m_summary->setProperty("qaflSecondary", true);
        words->addWidget(m_summary);
        heading->addLayout(words, 1);
        m_header->addLayout(heading, 1);
        auto* reports = button(content, Text::tr("Advanced reports"), "qaflRadarAdvancedReports");
        m_header->addWidget(reports, 0, Qt::AlignTrailing | Qt::AlignVCenter);
        connect(reports, &QPushButton::clicked, this, &Widget::advancedReportsRequested);
        page->addLayout(m_header);

        auto* survival = card(content, "qaflRadarSurvival");
        survival->addWidget(label(survival->parentWidget(), Text::tr("Vault Survival"), Type::bodyStrong));
        m_survivalLayout = new QBoxLayout(QBoxLayout::LeftToRight);
        m_survivalLayout->setSpacing(8);
        m_encryption = label(survival->parentWidget());
        m_encryption->setObjectName(QStringLiteral("qaflRadarEncryption"));
        m_backup = button(survival->parentWidget(), {}, "qaflRadarBackup");
        auto* emergency = button(survival->parentWidget(), Text::tr("Emergency Recovery Sheet"), "qaflRadarEmergency");
        m_survivalLayout->addWidget(m_encryption, 1);
        m_survivalLayout->addWidget(m_backup, 0, Qt::AlignLeading);
        m_survivalLayout->addWidget(emergency, 0, Qt::AlignLeading);
        survival->addLayout(m_survivalLayout);
        page->addWidget(survival->parentWidget());
        connect(m_backup, &QPushButton::clicked, this, &Widget::backupSettingsRequested);
        connect(emergency, &QPushButton::clicked, this, &Widget::emergencySheetRequested);

        m_split = new QBoxLayout(QBoxLayout::LeftToRight);
        m_split->setSpacing(12);
        QWidget* rail = nullptr;
        auto* railLayout = card(content, "qaflRadarCategories", &rail);
        rail->setAccessibleName(Text::tr("Issue categories"));
        railLayout->addWidget(label(rail, Text::tr("Issue categories"), Type::subtitle));
        for (std::size_t i = 0; i < Issues.size(); ++i) {
            if (i == indexOf(Category::Reused)) {
                railLayout->addWidget(label(rail, Text::tr("Fix first"), Type::captionStrong));
            } else if (i == indexOf(Category::Expired)) {
                railLayout->addWidget(label(rail, Text::tr("Soon"), Type::captionStrong));
            } else if (i == indexOf(Category::Upgrades)) {
                railLayout->addWidget(label(rail, Text::tr("Suggestions"), Type::captionStrong));
            }
            auto* issue = button(rail, {});
            issue->setObjectName(QStringLiteral("qaflRadarCategory%1").arg(i));
            issue->setCheckable(true);
            issue->installEventFilter(this);
            issue->setProperty("qaflRadarCategory", true);
            railLayout->addWidget(issue);
            m_categories[i] = issue;
            connect(issue, &QPushButton::clicked, this, [this, i](bool checked) {
                const auto category = static_cast<Category>(i);
                selectCategory(category == Category::Ignored && !checked ? Category::Reused : category);
            });
        }
        m_split->addWidget(rail, 0, Qt::AlignTop);
        m_detailLayout = card(content, "qaflRadarDetails", &m_details);
        m_split->addWidget(m_details, 1, Qt::AlignTop);
        page->addLayout(m_split);

        auto* breach = card(content, "qaflWatchtowerBreachCard");
        auto* breachHeading = label(breach->parentWidget(), Text::tr("Breach check · optional, online"), Type::subtitle);
        breach->addWidget(breachHeading);
        auto* example = label(breach->parentWidget(),
                              QStringLiteral("SHA-1(password) = [5BAA6 → sent to HIBP] + [35 chars stay offline]"),
                              Type::mono);
        example->setObjectName(QStringLiteral("qaflRadarBreachSplit"));
        example->setLayoutDirection(Qt::LeftToRight);
        example->setAlignment(Qt::AlignLeft | Qt::AlignAbsolute | Qt::AlignVCenter);
        example->setAccessibleDescription(Text::tr("Illustration with an example prefix."));
        example->setProperty("qaflRadarHashExample", true);
        breach->addWidget(example);
        m_breachStatus = label(breach->parentWidget());
        m_breachStatus->setObjectName(QStringLiteral("qaflRadarBreachStatus"));
        breach->addWidget(m_breachStatus);
        m_breachButton = button(breach->parentWidget(), Text::tr("Run breach check…"), "qaflWatchtowerBreachButton");
        breach->addWidget(m_breachButton, 0, Qt::AlignLeading);
        page->addWidget(breach->parentWidget());
        connect(m_breachButton, &QPushButton::clicked, this, &Widget::confirmBreachCheck);
        page->addStretch();
        m_scroll->setWidget(content);
        m_scroll->viewport()->installEventFilter(this);

        m_refresh.setSingleShot(true);
        connect(&m_refresh, &QTimer::timeout, this, &Widget::reload);
        connect(config(), &Config::changed, this, [this](Config::ConfigKey key) {
            if (key == Config::BackupBeforeSave && isVisible()) {
                refreshSurvival();
            }
        });
        refreshAppearance();
        clearResults();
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
        }
        if (isVisible() && !m_loaded) {
            m_refresh.start(0);
        }
    }

    void Widget::clear()
    {
        m_database.clear();
        clearResults();
    }

    void Widget::clearResults()
    {
        m_refresh.stop();
        m_databaseSignals.reset();
        resetBreach();
        m_report = {};
        m_loaded = false;
        m_userSelected = false;
        m_category = Category::Reused;
        m_encryption->clear();
        m_backup->setText({});
        populate();
    }

    void Widget::showEvent(QShowEvent* event)
    {
        QWidget::showEvent(event);
        if (m_database.toStrongRef()) {
            m_refresh.start(0);
        }
    }

    void Widget::hideEvent(QHideEvent* event)
    {
        clearResults();
        QWidget::hideEvent(event);
    }

    bool Widget::eventFilter(QObject* watched, QEvent* event)
    {
        if (watched == m_scroll->viewport() && event->type() == QEvent::Resize && m_split) {
            const auto direction = m_scroll->width() < 610 ? QBoxLayout::TopToBottom
                                                                       : QBoxLayout::LeftToRight;
            m_split->setDirection(direction);
            m_header->setDirection(direction);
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

    void Widget::changeEvent(QEvent* event)
    {
        QWidget::changeEvent(event);
        if (event->type() == QEvent::PaletteChange) {
            refreshAppearance();
        }
    }

    void Widget::refreshAppearance()
    {
        const auto colors = current();
        const auto style = QStringLiteral(R"(
QWidget[qaflRadarCard="true"] {
    background: %1;
    border: 1px solid %2;
    border-radius: 9px;
}
QPushButton[qaflRadarCategory="true"]:checked { background: %3; color: %4; }
QLabel[qaflRadarHashExample="true"] { background: %5; color: %4; padding: 8px; }
QLabel[qaflRadarBadge="true"] { background: %6; color: %7; padding: 3px 7px; border-radius: 5px; }
)")
                               .arg(QColor(colors.bgSurface).name(),
                                    QColor(colors.borderSubtle).name(),
                                    QColor(colors.accentSelected).name(),
                                    QColor(colors.textPrimary).name(),
                                    QColor(colors.bgWindow).name(),
                                    QColor(colors.accentSubtle).name(),
                                    QColor(colors.accentSubtleText).name());
        if (styleSheet() != style) {
            setStyleSheet(style);
        }
    }

    void Widget::reload()
    {
        const auto database = m_database.toStrongRef();
        if (!database || !database->rootGroup() || !isVisible()) {
            return;
        }
        m_report = analyze(database);
#ifdef KPXC_FEATURE_NETWORK
        auto& breached = m_report.items[indexOf(Category::Breached)];
        for (const auto& item : m_breachHits) {
            if (item && !item->excludeFromReports() && !item->isRecycled()) {
                breached.append(Item{item, 0, {}, false, false});
            }
        }
        if (!breached.isEmpty()) {
            summarize(m_report);
        }
#endif
        m_loaded = true;
        m_databaseSignals = std::make_unique<QObject>();
        auto* receiver = m_databaseSignals.get();
        const auto changed = [this] {
            if (!m_changingIgnore) {
                resetBreach();
                m_refresh.start(120);
            }
        };
        connect(database.data(), &Database::databaseDiscarded, receiver, [this] { clear(); });
        connect(database.data(), &Database::groupAdded, receiver, changed);
        connect(database.data(), &Database::groupRemoved, receiver, changed);
        connect(database.data(), &Database::groupMoved, receiver, changed);
        connect(database.data(), &Database::groupDataChanged, receiver, changed);
        connect(database->metadata(), &ModifiableObject::modified, receiver, changed);
        for (const auto* group : database->rootGroup()->groupsRecursive(true)) {
            connect(group, &Group::entryDataChanged, receiver, changed);
            connect(group, &Group::entryAdded, receiver, changed);
            connect(group, &Group::entryRemoved, receiver, changed);
        }
        refreshSurvival();
        populate();
    }

    void Widget::refreshSurvival()
    {
        if (const auto database = m_database.toStrongRef()) {
            const auto facts = vaultSurvival(*database);
            m_encryption->setText(Text::tr("%1 · %2 · %3")
                                      .arg(facts.kdf, facts.cipher, facts.strongKdf ? Text::tr("Strong")
                                                                                  : Text::tr("Review KDF settings")));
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
        populate();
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
            auto* issue = m_categories[i];
            const int count = m_report.count(category);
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
        static_cast<ScoreRing*>(m_scoreRing)->setScore(m_loaded ? std::optional<int>(m_report.score) : std::nullopt);
        const auto urgent = distinctCount(m_report, {Category::Reused, Category::Weak, Category::Breached});
        const auto soon = distinctCount(m_report, {Category::Expired, Category::Expiring});
        const auto suggestions = distinctCount(m_report, {Category::Upgrades, Category::Old});
        const auto urgentText = urgent == 1 ? Text::tr("1 problem to fix first")
                                            : Text::tr("%n problems to fix first", nullptr, urgent);
        const auto suggestionText = suggestions == 1 ? Text::tr("1 suggestion")
                                                     : Text::tr("%n suggestions", nullptr, suggestions);
        m_summary->setText(m_loaded ? Text::tr("Score %1 · %2, %3, %4")
                                          .arg(formatNumber(m_report.score),
                                               urgentText,
                                               Text::tr("%n coming up soon", nullptr, soon),
                                               suggestionText)
                                    : QString());
        populateDetails();
    }

    void Widget::populateDetails()
    {
        while (auto* layoutItem = m_detailLayout->takeAt(0)) {
            delete layoutItem->widget();
            delete layoutItem;
        }
        if (!m_loaded) {
            return;
        }
        const auto& issue = Issues[indexOf(m_category)];
        m_detailLayout->addWidget(label(m_details, Text::tr(issue.title), Type::subtitle));
        m_detailLayout->addWidget(label(m_details, Text::tr("What it is"), Type::bodyStrong));
        m_detailLayout->addWidget(label(m_details, Text::tr(issue.description)));
        if (m_category == Category::Upgrades) {
            auto* source = label(m_details, Text::tr("Directory data from 2FA Directory and the FIDO Alliance."),
                                 Type::caption);
            source->setProperty("qaflSecondary", true);
            m_detailLayout->addWidget(source);
        }
        m_detailLayout->addWidget(label(m_details, Text::tr("Why it matters"), Type::bodyStrong));
        m_detailLayout->addWidget(label(m_details, Text::tr(issue.consequence)));
        m_detailLayout->addWidget(label(m_details, Text::tr("How to fix it"), Type::bodyStrong));
        for (std::size_t i = 0; i < issue.steps.size(); ++i) {
            m_detailLayout->addWidget(
                label(m_details, Text::tr("%1. %2").arg(formatNumber(static_cast<int>(i + 1)), Text::tr(issue.steps[i]))));
        }

        const auto& items = m_report.of(m_category);
        if (items.isEmpty()) {
            const auto message = m_category == Category::Breached
                                     ? Text::tr("Breach results appear here after you run the optional check.")
                                     : Text::tr("No affected items.");
            m_detailLayout->addWidget(label(m_details, message));
            return;
        }
        m_detailLayout->addWidget(label(m_details, Text::tr("Affected items"), Type::bodyStrong));
        int currentCluster = 0;
        for (auto it = items.cbegin(); it != items.cend(); ++it) {
            if (it->cluster != currentCluster) {
                currentCluster = it->cluster;
                const auto end = std::find_if(it, items.cend(), [currentCluster](const Item& item) {
                    return item.cluster != currentCluster;
                });
                const int accounts = static_cast<int>(end - it);
                auto* chain = label(m_details,
                                    Text::tr("%n accounts → 1 password · Rotate any %1 to break the chain",
                                             nullptr, accounts)
                                        .arg(formatNumber(accounts - 1)),
                                    Type::bodyStrong);
                chain->setObjectName(QStringLiteral("qaflRadarChain"));
                m_detailLayout->addWidget(chain);
            }
            addEntryRow(*it, m_category);
        }
    }

    void Widget::addEntryRow(const Item& item, Category category)
    {
        const auto database = m_database.toStrongRef();
        if (!item.entry || !database) {
            return;
        }
        auto* row = card(m_details, "qaflRadarEntry");
        auto* rowWidget = row->parentWidget();
        const auto title = entryTitle(item.entry, *database);
        row->addWidget(label(rowWidget, title, Type::bodyStrong));
        const auto username = entryUsername(item.entry, *database);
        if (!username.isEmpty()) {
            row->addWidget(label(rowWidget, username, Type::caption));
        }
        if (!item.reason.isEmpty()) {
            row->addWidget(label(rowWidget, item.reason, Type::caption));
        }
        if (item.suggestTotp || item.suggestPasskey) {
            QStringList badges;
            if (item.suggestTotp) {
                badges.append(Text::tr("Supports 2FA"));
            }
            if (item.suggestPasskey) {
                badges.append(Text::tr("Supports Passkeys"));
            }
            auto* status = label(rowWidget, badges.join(QStringLiteral(" · ")), Type::captionStrong);
            status->setProperty("qaflRadarBadge", true);
            row->addWidget(status);
        }
        if (category == Category::Upgrades) {
            const auto site = siteForWebsite(item.entry->attributes()->value(EntryAttributes::URLKey));
            if (site.security.isValid() && site.security.scheme() == u"https") {
                auto* security = button(rowWidget, Text::tr("Open security settings"), "qaflRadarOpenSecurity");
                security->setAccessibleDescription(title);
                row->addWidget(security, 0, Qt::AlignLeading);
                connect(security, &QPushButton::clicked, this, [url = site.security] {
                    QDesktopServices::openUrl(url);
                });
            }
        }
        if (category != Category::Ignored) {
            const bool rotate = category == Category::Weak || category == Category::Reused
                                || category == Category::Old || category == Category::Breached;
            auto* open = button(rowWidget,
                                rotate ? Text::tr("Guided Rotate") : Text::tr("Open item"),
                                rotate ? "qaflRadarRotate" : "qaflRadarOpenItem");
            open->setAccessibleDescription(title);
            row->addWidget(open, 0, Qt::AlignLeading);
            connect(open, &QPushButton::clicked, this, [this, entry = item.entry, rotate, source = QPointer<QPushButton>(open)] {
                if (source && isVisible() && entry && !entry->isRecycled()) {
                    emit entryActivated(entry, rotate);
                }
            }, Qt::QueuedConnection);
        }
        const bool ignored = category == Category::Ignored;
        auto* ignore = button(rowWidget,
                              ignored ? Text::tr("Undo ignore") : Text::tr("Ignore for this item"),
                              ignored ? "qaflRadarUndoIgnore" : "qaflRadarIgnore");
        ignore->setAccessibleDescription(title);
        row->addWidget(ignore, 0, Qt::AlignLeading);
        connect(ignore, &QPushButton::clicked, this, [this, entry = item.entry, ignored, source = QPointer<QPushButton>(ignore)] {
            if (source && isVisible() && entry && !entry->isRecycled()) {
                const QScopedValueRollback changingIgnore(m_changingIgnore, true);
                entry->setExcludeFromReports(!ignored);
                reload();
                categoryFocus()->setFocus();
            }
        }, Qt::QueuedConnection);
        m_detailLayout->addWidget(rowWidget);
    }

    void Widget::resetBreach()
    {
        if (m_breachConsent) {
            m_breachConsent->close();
        }
#ifdef KPXC_FEATURE_NETWORK
        if (auto* downloader = std::exchange(m_downloader, nullptr)) {
            downloader->disconnect(this);
            downloader->abort();
            downloader->deleteLater();
        }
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
        if (!isVisible() || !m_loaded || !database || !database->rootGroup() || m_downloader || m_breachConsent) {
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
        const auto groups = passwordGroups(database->rootGroup()->entriesRecursive(), randomGen()->randomArray(32));
        for (const auto& group : groups) {
            m_breachQueue.append(group.entries);
        }
        if (m_breachQueue.isEmpty()) {
            m_breachStatus->setText(Text::tr("No passwords to check."));
            return;
        }
        m_breachStatus->setText(Text::tr("Checking with Have I Been Pwned…"));
        m_breachButton->setEnabled(false);
        emit breachCheckStarted();
        checkNextPassword();
#endif
    }

#ifdef KPXC_FEATURE_NETWORK
    void Widget::checkNextPassword()
    {
        if (!isVisible() || !m_loaded) {
            return;
        }
        QList<QPointer<Entry>> entries;
        while (entries.isEmpty() && !m_breachQueue.isEmpty()) {
            entries = m_breachQueue.takeLast();
            entries.removeIf([](const QPointer<Entry>& entry) {
                return !entry || entry->excludeFromReports() || entry->isRecycled();
            });
        }
        if (entries.isEmpty()) {
            m_breachStatus->setText(Text::tr("Check complete · %1 affected")
                                        .arg(formatNumber(static_cast<int>(m_breachHits.size()))));
            m_breachButton->setEnabled(true);
            reload();
            return;
        }
        auto* downloader = new HibpDownloader(this);
        m_downloader = downloader;
        connect(downloader, &HibpDownloader::hibpResult, this, [this, downloader, entries](const QString&, int count) {
            if (count > 0) {
                m_breachHits.append(entries);
            }
            m_downloader = nullptr;
            downloader->deleteLater();
            checkNextPassword();
        });
        connect(downloader, &HibpDownloader::fetchFailed, this, [this] {
            // The upstream message can include the request URL or response body. Keep both out of the UI.
            resetBreach();
            m_breachStatus->setText(Text::tr("You're offline or Have I Been Pwned is unreachable. Try again later."));
            reload();
        });
        downloader->add(entries.first()->password());
        downloader->validate();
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
        auto action = new QAction(icons()->icon(QStringLiteral("shield-alert")), Text::tr("Safety check"), window);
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
