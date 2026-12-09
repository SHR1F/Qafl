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

#include "gui/qafl/safety/QaflSafetySummary.h"
#include "gui/styles/qafl/QaflMetrics.h"

#include "gui/styles/qafl/QaflType.h"

#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/qafl/safety/QaflWatchtower.h"

#include "core/Database.h"
#include "core/Entry.h"
#include "core/EntryAttributes.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "core/PasswordHealth.h"
#include "gui/Icons.h"

#include <QCoreApplication>
#include <QEvent>
#include <QFutureWatcher>
#include <QHash>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLayout>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmapCache>
#include <QPushButton>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>
#include <QtConcurrent>

#include <botan/hash.h>

#include <functional>
#include <limits>
#include <memory>
#include <optional>

namespace Qafl::SafetySummary
{
    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::SafetySummary)
        };

        constexpr int DotSize = 8;
        constexpr int DotCell = 16;
        constexpr int RowGap = 6;

        // The vault root owns the index. Releasing the vault on lock or close destroys the root and its index.
        class ReuseIndex final : public QObject
        {
        public:
            explicit ReuseIndex(Database* database)
                : QObject(database->rootGroup())
                , m_root(database->rootGroup())
                , m_salt(16, '\0')
                , m_hash(Botan::HashFunction::create_or_throw("SHA-256"))
            {
                setObjectName(QStringLiteral("qaflReuseIndex"));
                for (auto& byte : m_salt) {
                    byte = static_cast<char>(QRandomGenerator::system()->bounded(256));
                }
                connect(database, &ModifiableObject::modified, this, &ReuseIndex::invalidate);
                connect(database, &Database::databaseDiscarded, this, &ReuseIndex::invalidate);
                connect(database, &Database::groupAdded, this, &ReuseIndex::invalidate);
                connect(database, &Database::groupRemoved, this, &ReuseIndex::invalidate);
                connect(database, &Database::groupMoved, this, &ReuseIndex::invalidate);
                connect(database->metadata(), &ModifiableObject::modified, this, &ReuseIndex::invalidate);
                connect(&m_watcher, &QFutureWatcher<BuildOutput>::finished, this, &ReuseIndex::onAsyncBuildFinished);
            }

            ~ReuseIndex() override
            {
                m_watcher.disconnect(this);
                if (m_watcher.isRunning()) {
                    m_watcher.cancel();
                }
            }

            static ReuseIndex* find(const Database* database)
            {
                return static_cast<ReuseIndex*>(database->rootGroup()->findChild<QObject*>(
                    QStringLiteral("qaflReuseIndex"), Qt::FindDirectChildrenOnly));
            }

            static ReuseIndex* ensure(Database* database)
            {
                auto* index = find(database);
                if (!index) {
                    index = new ReuseIndex(database);
                }
                return index;
            }

            int otherUsers(const Entry* entry, const QString& password)
            {
                const auto key = digest(*m_hash, m_salt, password);
                const bool counted = Watchtower::countsForReuse(entry, password);
                // The selected entry's preview can refresh on Entry::modified before Group::entryDataChanged.
                if (m_dirty || (counted && m_digests.value(entry) != key)) {
                    rebuild();
                }
                const int others = qMax(0, m_counts.value(key) - (counted ? 1 : 0));
                if (others > 0 && counted) {
                    const QString entryFamily = Watchtower::sharedCredentialFamily(entry->url());
                    if (!entryFamily.isEmpty() && m_singleFamily.value(key) == entryFamily) {
                        return 0;
                    }
                }
                return others;
            }

            void requestAsyncRebuild(std::function<void()> onReady)
            {
                if (onReady) {
                    m_waiters.append(std::move(onReady));
                }
                if (m_asyncRunning) {
                    return;
                }
                m_asyncRunning = true;
                const quint64 generation = ++m_generation;

                // Attach group signals on the GUI thread before snapshotting entries so any
                // mutation during background hashing bumps m_generation and invalidates the result.
                m_groupSignals = std::make_unique<QObject>();
                const auto invalidateIndex = [this] { invalidate(); };
                const auto groups = std::as_const(*m_root).groupsRecursive(true);
                qsizetype total = 0;
                for (const auto group : groups) {
                    total += group->entries().size();
                }
                QList<SnapshotItem> snapshot;
                snapshot.reserve(total);
                for (const auto group : groups) {
                    connect(group, &Group::entryDataChanged, m_groupSignals.get(), invalidateIndex);
                    connect(group, &Group::entryAdded, m_groupSignals.get(), invalidateIndex);
                    connect(group, &Group::entryRemoved, m_groupSignals.get(), invalidateIndex);
                    for (const auto entry : group->entries()) {
                        const auto password = entry->password();
                        if (Watchtower::countsForReuse(entry, password)) {
                            snapshot.append({entry, password, Watchtower::sharedCredentialFamily(entry->url())});
                        }
                    }
                }

                const QByteArray salt = m_salt;
                m_watcher.setFuture(QtConcurrent::run([snapshot = std::move(snapshot), salt, generation]() mutable {
                    BuildOutput out;
                    out.generation = generation;
                    out.counts.reserve(snapshot.size());
                    out.digests.reserve(snapshot.size());
                    const auto hash = Botan::HashFunction::create_or_throw("SHA-256");
                    for (auto& item : snapshot) {
                        const auto key = digest(*hash, salt, item.password);
                        // Scrub plaintext password copy from worker snapshot immediately after hashing.
                        item.password.fill(QChar(0));
                        ++out.counts[key];
                        out.digests.insert(item.entry, key);
                        const auto it = out.singleFamily.find(key);
                        if (it == out.singleFamily.end()) {
                            out.singleFamily.insert(key, item.family);
                        } else if (it.value().isEmpty() || item.family != it.value()) {
                            it.value().clear();
                        }
                    }
                    return out;
                }));
            }

            QList<QByteArray> digests() const
            {
                auto result = m_counts.keys();
                result.append(m_digests.values());
                return result;
            }

            int builds() const
            {
                return m_builds;
            }

            bool needsRebuild(const Entry* entry, const QString& password) const
            {
                if (m_dirty) {
                    return true;
                }
                return m_digests.value(entry) != digest(*m_hash, m_salt, password);
            }

        private:
            struct SnapshotItem
            {
                const Entry* entry = nullptr;
                QString password;
                QString family;
            };

            struct BuildOutput
            {
                quint64 generation = 0;
                QHash<QByteArray, int> counts;
                QHash<const Entry*, QByteArray> digests;
                QHash<QByteArray, QString> singleFamily;
            };

            static QByteArray digest(Botan::HashFunction& hash, const QByteArray& salt, const QString& password)
            {
                // Hash the QString code units directly to preserve exact equality without a plaintext buffer.
                hash.update(reinterpret_cast<const uint8_t*>(salt.constData()), salt.size());
                hash.update(reinterpret_cast<const uint8_t*>(password.constData()), password.size() * sizeof(QChar));
                QByteArray result(hash.output_length(), '\0');
                hash.final(reinterpret_cast<uint8_t*>(result.data()));
                return result;
            }

            void invalidate()
            {
                ++m_generation;
                m_dirty = true;
                m_counts.clear();
                m_digests.clear();
                m_singleFamily.clear();
            }

            void onAsyncBuildFinished()
            {
                m_asyncRunning = false;
                if (m_watcher.isCanceled()) {
                    m_waiters.clear();
                    return;
                }
                BuildOutput out = m_watcher.result();
                if (out.generation == m_generation) {
                    m_counts = std::move(out.counts);
                    m_digests = std::move(out.digests);
                    m_singleFamily = std::move(out.singleFamily);
                    m_dirty = false;
                    ++m_builds;
                }
                auto waiters = std::move(m_waiters);
                m_waiters.clear();
                for (const auto& cb : waiters) {
                    if (cb) {
                        cb();
                    }
                }
            }

            void rebuild()
            {
                invalidate();
                m_dirty = false;
                ++m_builds;
                // Database::modified is delayed. These signals cover edits and moves between existing groups
                // immediately. Replacing the receiver drops connections to groups that have left the vault.
                m_groupSignals = std::make_unique<QObject>();
                const auto invalidateIndex = [this] { invalidate(); };
                const auto groups = std::as_const(*m_root).groupsRecursive(true);
                qsizetype entries = 0;
                for (const auto group : groups) {
                    entries += group->entries().size();
                }
                m_counts.reserve(entries);
                m_digests.reserve(entries);
                for (const auto group : groups) {
                    connect(group, &Group::entryDataChanged, m_groupSignals.get(), invalidateIndex);
                    connect(group, &Group::entryAdded, m_groupSignals.get(), invalidateIndex);
                    connect(group, &Group::entryRemoved, m_groupSignals.get(), invalidateIndex);
                    for (const auto entry : group->entries()) {
                        const auto password = entry->password();
                        if (Watchtower::countsForReuse(entry, password)) {
                            const auto key = digest(*m_hash, m_salt, password);
                            ++m_counts[key];
                            m_digests.insert(entry, key);
                            const QString fam = Watchtower::sharedCredentialFamily(entry->url());
                            const auto it = m_singleFamily.find(key);
                            if (it == m_singleFamily.end()) {
                                m_singleFamily.insert(key, fam);
                            } else if (it.value().isEmpty() || fam != it.value()) {
                                it.value().clear();
                            }
                        }
                    }
                }
            }

            Group* const m_root;
            std::unique_ptr<QObject> m_groupSignals;
            QByteArray m_salt;
            mutable std::unique_ptr<Botan::HashFunction> m_hash;
            QHash<QByteArray, int> m_counts;
            QHash<const Entry*, QByteArray> m_digests;
            QHash<QByteArray, QString> m_singleFamily;
            QFutureWatcher<BuildOutput> m_watcher;
            QList<std::function<void()>> m_waiters;
            quint64 m_generation = 0;
            bool m_dirty = true;
            bool m_asyncRunning = false;
            int m_builds = 0;
        };

        int otherUsers(const Entry* entry, const QString& password)
        {
            auto database = const_cast<Database*>(entry->database());
            if (!database || password.isEmpty()) {
                return 0;
            }
            auto index = ReuseIndex::find(database);
            if (!index) {
                index = new ReuseIndex(database);
            }
            return index->otherUsers(entry, password);
        }

        int pendingReuseCount(const Entry* entry, const QString& password)
        {
            const auto database = entry->database();
            if (!database || !Watchtower::countsForReuse(entry, password)) {
                return 0;
            }
            const auto index = ReuseIndex::find(database);
            if (index && !index->needsRebuild(entry, password)) {
                return 0;
            }
            // A cold index starts to exceed the 2 ms budget above this size on the test machine.
            constexpr qsizetype MaxInlineEntries = 1000;
            qsizetype count = 0;
            for (const auto group : database->rootGroup()->groupsRecursive(true)) {
                count += group->entries().size();
            }
            return count > MaxInlineEntries ? static_cast<int>(qMin<qsizetype>(count, std::numeric_limits<int>::max())) : 0;
        }

        QString strengthText(Watchtower::Strength strength)
        {
            switch (strength) {
            case Watchtower::Strength::Excellent: return Text::tr("Excellent");
            case Watchtower::Strength::Good: return Text::tr("Good");
            case Watchtower::Strength::Weak: return Text::tr("Weak");
            case Watchtower::Strength::VeryWeak: return Text::tr("Very weak");
            }
            return {};
        }

        Tone strengthTone(Watchtower::Strength strength)
        {
            switch (strength) {
            case Watchtower::Strength::Excellent:
            case Watchtower::Strength::Good: return Tone::Good;
            default: return Tone::Bad;
            }
        }

        Row strengthRow(const PasswordHealth& health)
        {
            const auto strength = Watchtower::strengthOf(health);
            // Upper-band Weak passwords (score 60..74) get a calm amber "Fair" tier when shown in UI.
            if (strength == Watchtower::Strength::Weak && health.score() >= 60) {
                return {Tone::Attention, Text::tr("Fair")};
            }
            return {strengthTone(strength), strengthText(strength)};
        }

        QColor dotColor(Tone tone, const Tokens& colors)
        {
            switch (tone) {
            case Tone::Good: return QColor(colors.healthOk);
            case Tone::Attention: return QColor(colors.warningIcon);
            case Tone::Bad: return QColor(colors.danger);
            case Tone::Info: return QColor(colors.info);
            case Tone::Neutral: return QColor(colors.textSecondary);
            }
            return QColor(colors.textSecondary);
        }

        void setTextColor(QLabel* label, QRgb color)
        {
            auto palette = label->palette();
            const QColor foreground(color);
            if (palette.color(QPalette::WindowText) != foreground) {
                palette.setColor(QPalette::All, QPalette::WindowText, foreground);
                label->setPalette(palette);
            }
        }

        struct StatusColors
        {
            QRgb text;
            QRgb tint;
        };

        StatusColors statusColors(Tone tone, const Tokens& colors)
        {
            switch (tone) {
            case Tone::Good: return {colors.successText, colors.bannerSuccess};
            case Tone::Attention: return {colors.warning, colors.bannerWarning};
            case Tone::Bad: return {colors.danger, colors.bannerDanger};
            case Tone::Info: return {colors.info, colors.bannerInfo};
            case Tone::Neutral: return {colors.textSecondary, colors.bgControl};
            }
            return {colors.textSecondary, colors.bgControl};
        }

        QString shortDate(const QDateTime& date)
        {
            return formatDate(date);
        }
    } // namespace

    NoteSecretMatch detectNoteSecret(const QString& notes, bool extractValue)
    {
        NoteSecretMatch out;
        if (notes.trimmed().isEmpty()) {
            return out;
        }
        static const QRegularExpression pemRe(
            QStringLiteral("-----BEGIN [A-Z0-9 ]*PRIVATE KEY-----[\\s\\S]+?-----END [A-Z0-9 ]*PRIVATE KEY-----"));
        if (const auto m = pemRe.match(notes); m.hasMatch()) {
            out.found = true;
            out.fieldName = Text::tr("Private key");
            out.matchStart = m.capturedStart(0);
            out.matchLength = m.capturedLength(0);
            if (extractValue) {
                out.secretValue = m.captured(0);
            }
            return out;
        }
        static const QRegularExpression tokenRe(
            QStringLiteral("\\b(AKIA[0-9A-Z]{16}|gh[pousr]_[A-Za-z0-9_]{20,}|sk-(?:live-|test-|proj-)?[A-Za-z0-9_-]{20,})\\b"));
        if (const auto m = tokenRe.match(notes); m.hasMatch()) {
            out.found = true;
            out.fieldName = Text::tr("Secret token");
            out.matchStart = m.capturedStart(1);
            out.matchLength = m.capturedLength(1);
            if (extractValue) {
                out.secretValue = m.captured(1);
            }
            return out;
        }
        static const QRegularExpression labeledRe(
            QStringLiteral("(?im)^\\s*(password|passphrase|secret|api[\\s_-]?key|access[\\s_-]?token|token|pin)\\s*[:=]\\s*(\\S{6,})\\s*$"));
        if (const auto m = labeledRe.match(notes); m.hasMatch()) {
            const auto value = m.capturedView(2);
            if (!value.startsWith(QLatin1String("http://"), Qt::CaseInsensitive)
                && !value.startsWith(QLatin1String("https://"), Qt::CaseInsensitive)) {
                out.found = true;
                out.fieldName = Text::tr("Moved secret");
                out.matchStart = m.capturedStart(2);
                out.matchLength = m.capturedLength(2);
                if (extractValue) {
                    out.secretValue = m.captured(2);
                }
                return out;
            }
        }
        return out;
    }

    int otherUsers(const Entry* entry)
    {
        return otherUsers(entry, entry->password());
    }

    static Summary summarizeEntry(const Entry* entry, const QDateTime& now, std::optional<int> otherCount)
    {
        Summary result;
        if (!entry) {
            return result;
        }
        const auto password = entry->password();
        const bool hasPassword = !password.isEmpty();
        QSharedPointer<PasswordHealth> cachedHealth;
        if (hasPassword) {
            if (!entry->isAttributeReference(EntryAttributes::PasswordKey)) {
                cachedHealth = const_cast<Entry*>(entry)->passwordHealth();
            } else {
                cachedHealth = QSharedPointer<PasswordHealth>::create(password);
            }
        }
        const auto strength = cachedHealth ? Watchtower::strengthOf(*cachedHealth) : Watchtower::Strength::VeryWeak;
        if (cachedHealth) {
            result.strength = strengthRow(*cachedHealth);
        }

        const bool hasTotp = entry->hasTotp();
        int recoveryRemaining = -1;
        int recoveryTotal = 0;
        const bool hasRecovery = Watchtower::recoveryCodeStats(entry, recoveryRemaining, recoveryTotal);
        QDateTime changed;
        if (hasPassword && !entry->isAttributeReference(EntryAttributes::PasswordKey)) {
            changed = Watchtower::passwordChangedAt(entry);
        }
        const bool old = changed.isValid() && changed.addYears(1) <= now;
        if (entry->excludeFromReports()) {
            result.rows.append({Tone::Neutral, Text::tr("Excluded from password reports")});
        } else if (!entry->isRecycled()) {
            const auto& time = entry->timeInfo();
            const auto expiry = time.expires() ? time.expiryTime() : QDateTime();
            if (expiry.isValid() && expiry <= now) {
                result.problems.append({Tone::Bad,
                                        Text::tr("Expired"),
                                        Text::tr("This item expired on %1.").arg(shortDate(expiry)),
                                        QStringLiteral("entry-expire"),
                                        Action::RotatePassword});
            }
            if (Watchtower::countsForReuse(entry, password)) {
                const int others = otherCount ? *otherCount : otherUsers(entry, password);
                if (others > 0) {
                    result.problems.append({Tone::Bad,
                                            Watchtower::reuseText(others + 1),
                                            Text::tr("Use a different password for each item."),
                                            QStringLiteral("entry-clone"),
                                            Action::RotatePassword});
                }
            }
            // We only repeat the badge's weakness in a banner, where the explanation is useful.
            if (result.problems.isEmpty() && hasPassword && strength <= Watchtower::Strength::Weak) {
                const bool isFair = result.strength.tone == Tone::Attention;
                result.problems.append({isFair ? Tone::Attention : Tone::Bad,
                                        strength == Watchtower::Strength::VeryWeak
                                            ? Text::tr("Very weak password")
                                            : (isFair ? Text::tr("Fair password") : Text::tr("Weak password")),
                                        Text::tr("Replace this password with a stronger one."),
                                        QStringLiteral("shield-alert"),
                                        Action::RotatePassword});
            }
            if (old) {
                result.problems.append({Tone::Attention,
                                        Text::tr("Not changed for over a year"),
                                        Text::tr("Last changed on %1.").arg(shortDate(changed)),
                                        QStringLiteral("view-history"),
                                        Action::RotatePassword});
            }
            if (expiry.isValid() && expiry > now && expiry <= now.addDays(Watchtower::ExpiringWithinDays)) {
                result.problems.append({Tone::Attention,
                                        Text::tr("Expires soon"),
                                        Text::tr("This item expires on %1.").arg(shortDate(expiry)),
                                        QStringLiteral("entry-expire"),
                                        Action::None});
            }
            if (hasPassword && !hasTotp && !entry->url().trimmed().isEmpty()) {
                result.problems.append({Tone::Info,
                                        Text::tr("No verification code saved in Qafl"),
                                        Text::tr("You may already use another authenticator app."),
                                        QStringLiteral("fingerprint"),
                                        Action::SetupTotp});
            }
            if (hasRecovery && recoveryRemaining <= 2) {
                result.problems.append({Tone::Attention,
                                        recoveryRemaining == 0
                                            ? Text::tr("No recovery codes left")
                                            : Text::tr("Only %n recovery code(s) left", nullptr, recoveryRemaining),
                                        Text::tr("Generate fresh recovery codes in your account security settings."),
                                        QStringLiteral("shield-alert"),
                                        Action::None});
            }
            if (entry->attributes() && !entry->attributes()->isProtected(EntryAttributes::NotesKey)
                && detectNoteSecret(entry->notes(), false).found) {
                result.problems.append({Tone::Bad,
                                        Text::tr("Secret found in plaintext notes"),
                                        Text::tr("Move this secret into a protected custom field."),
                                        QStringLiteral("password-show-off"),
                                        Action::MoveNoteSecret});
            }
        }

        if (hasPassword && hasTotp) {
            result.rows.append({Tone::Good, Text::tr("2FA code saved")});
        }
        if (hasRecovery && result.rows.size() < 3) {
            result.rows.append({recoveryRemaining <= 2 ? Tone::Attention : Tone::Neutral,
                                Text::tr("%1 of %2 recovery codes left").arg(recoveryRemaining).arg(recoveryTotal)});
        }
        if (changed.isValid()) {
            result.passwordChangedText = Text::tr("Password changed %1").arg(shortDate(changed));
        }
        if (hasPassword) {
            result.historyCount = entry->historyItems().size();
        }
        return result;
    }

    Summary summarize(const Entry* entry, const QDateTime& now)
    {
        return summarizeEntry(entry, now, std::nullopt);
    }

    QList<QByteArray> cachedDigests(const Database* database)
    {
        const auto index = ReuseIndex::find(database);
        return index ? index->digests() : QList<QByteArray>();
    }

    int indexBuilds(const Database* database)
    {
        const auto index = ReuseIndex::find(database);
        return index ? index->builds() : 0;
    }

    // -------------------------------------------------------------------------------------------------------------
    // Widget

    namespace
    {
        // A chip keeps its natural width and moves to the next line when it reaches the trailing edge.
        class ChipLayout final : public QLayout
        {
        public:
            explicit ChipLayout(QWidget* parent)
                : QLayout(parent)
            {
                setContentsMargins(0, 0, 0, 0);
            }

            ~ChipLayout() override
            {
                while (auto item = takeAt(0)) {
                    delete item;
                }
            }

            void addItem(QLayoutItem* item) override { m_items.append(item); }
            int count() const override { return m_items.size(); }
            QLayoutItem* itemAt(int index) const override { return m_items.value(index); }
            QLayoutItem* takeAt(int index) override
            {
                return index >= 0 && index < m_items.size() ? m_items.takeAt(index) : nullptr;
            }
            bool hasHeightForWidth() const override { return true; }
            int heightForWidth(int width) const override
            {
                return arrange(QRect(0, 0, width, 0), false);
            }
            QSize sizeHint() const override { return minimumSize(); }
            QSize minimumSize() const override
            {
                QSize size(0, 0);
                for (const auto item : m_items) {
                    if (!item->isEmpty()) {
                        size = size.expandedTo(item->sizeHint());
                    }
                }
                return size;
            }
            void setGeometry(const QRect& rect) override
            {
                QLayout::setGeometry(rect);
                arrange(rect, true);
            }

        private:
            int arrange(const QRect& rect, bool place) const
            {
                constexpr int Gap = 6;
                constexpr int Height = 24;
                int x = 0;
                int y = 0;
                bool any = false;
                for (const auto item : m_items) {
                    if (item->isEmpty()) {
                        continue;
                    }
                    const int width = item->sizeHint().width();
                    if (x > 0 && x + width > rect.width()) {
                        x = 0;
                        y += Metrics::s(Height) + Metrics::s(Gap);
                    }
                    if (place) {
                        const QRect cell(rect.x() + x, rect.y() + y, width, Metrics::s(Height));
                        item->setGeometry(QStyle::visualRect(parentWidget()->layoutDirection(), rect, cell));
                    }
                    x += width + Metrics::s(Gap);
                    any = true;
                }
                return any ? y + Metrics::s(Height) : 0;
            }

            QList<QLayoutItem*> m_items;
        };

        template <typename Widget> class StatusSurface : public Widget
        {
        public:
            StatusSurface(QWidget* parent, int radius, bool border = false)
                : Widget(parent)
                , m_radius(radius)
                , m_border(border)
            {
            }

            void setColors(StatusColors colors)
            {
                if (m_colors.text != colors.text || m_colors.tint != colors.tint) {
                    m_colors = colors;
                    this->update();
                }
            }

        protected:
            void paintEvent(QPaintEvent* event) override
            {
                {
                    QPainter painter(this);
                    painter.setRenderHint(QPainter::Antialiasing);
                    auto outline = QColor(m_colors.text);
                    if (!isHighContrast()) {
                        outline.setAlpha(89);
                    }
                    painter.setPen(m_border ? QPen(outline) : QPen(Qt::NoPen));
                    painter.setBrush(QColor(m_colors.tint));
                    const qreal inset = m_border ? 0.5 : 0;
                    painter.drawRoundedRect(QRectF(this->rect()).adjusted(inset, inset, -inset, -inset),
                                            m_radius,
                                            m_radius);
                }
                Widget::paintEvent(event);
            }

        private:
            const int m_radius;
            const bool m_border;
            StatusColors m_colors{};
        };

        void setProblemIcon(QLabel* label, const Problem& problem, QRgb color)
        {
            const auto key = QStringLiteral("qaflDetails:%1:%2:%3:%4")
                                 .arg(problem.icon, QColor(color).name())
                                 .arg(label->width())
                                 .arg(label->devicePixelRatioF());
            QPixmap pixmap;
            if (!QPixmapCache::find(key, &pixmap)) {
                pixmap = icons()->icon(problem.icon, true, QColor(color)).pixmap(label->size(), label->devicePixelRatioF());
                QPixmapCache::insert(key, pixmap);
            }
            if (label->pixmap().cacheKey() != pixmap.cacheKey()) {
                label->setPixmap(pixmap);
            }
        }
        QString actionLabel(Action action)
        {
            switch (action) {
            case Action::RotatePassword: return Text::tr("Guided Rotate");
            case Action::SetupTotp: return Text::tr("Add 2FA code");
            case Action::MoveNoteSecret: return Text::tr("Move to protected field");
            case Action::None: return {};
            }
            return {};
        }

        class ClickableChip final : public StatusSurface<QFrame>
        {
        public:
            ClickableChip(QWidget* parent, std::function<void(Action)> onAction)
                : StatusSurface<QFrame>(parent, 12)
                , m_onAction(std::move(onAction))
            {
            }

            void setAction(Action action)
            {
                m_action = action;
                const bool actionable = action != Action::None;
                setCursor(actionable ? Qt::PointingHandCursor : Qt::ArrowCursor);
                setFocusPolicy(actionable ? Qt::TabFocus : Qt::NoFocus);
                const QString label = actionLabel(action);
                setToolTip(label);
                setAccessibleDescription(label);
            }

        protected:
            void mouseReleaseEvent(QMouseEvent* event) override
            {
                if (event->button() == Qt::LeftButton && rect().contains(event->pos()) && m_action != Action::None
                    && m_onAction) {
                    m_onAction(m_action);
                    event->accept();
                    return;
                }
                StatusSurface<QFrame>::mouseReleaseEvent(event);
            }

            void keyPressEvent(QKeyEvent* event) override
            {
                if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter || event->key() == Qt::Key_Space)
                    && !event->isAutoRepeat() && m_action != Action::None && m_onAction) {
                    m_onAction(m_action);
                    event->accept();
                    return;
                }
                StatusSurface<QFrame>::keyPressEvent(event);
            }

        private:
            std::function<void(Action)> m_onAction;
            Action m_action = Action::None;
        };
    } // namespace

    class Section::Attention final : public QWidget
    {
    public:
        Attention(QWidget* parent, std::function<void(Action)> onAction)
            : QWidget(parent)
            , m_onAction(std::move(onAction))
            , m_banner(new StatusSurface<QFrame>(this, 10, true))
            , m_icon(new QLabel(m_banner))
            , m_title(new QLabel(m_banner))
            , m_explanation(new QLabel(m_banner))
            , m_actionButton(new QPushButton(m_banner))
            , m_chipHost(new QWidget(this))
        {
            setObjectName(QStringLiteral("qaflNeedsAttention"));
            auto column = new QVBoxLayout(this);
            column->setContentsMargins(0, 0, 0, 0);
            column->setSpacing(Metrics::s(6));
            m_banner->setObjectName(QStringLiteral("qaflAttentionBanner"));
            auto bannerRow = new QHBoxLayout(m_banner);
            bannerRow->setContentsMargins(Metrics::margins(14, 12));
            bannerRow->setSpacing(Metrics::s(Metrics::Space2));
            m_icon->setFixedSize(Metrics::s(16), Metrics::s(16));
            bannerRow->addWidget(m_icon, 0, Qt::AlignTop);
            auto copy = new QVBoxLayout;
            copy->setSpacing(Metrics::s(2));
            m_title->setObjectName(QStringLiteral("qaflAttentionTitle"));
            m_explanation->setObjectName(QStringLiteral("qaflAttentionExplanation"));
            Type::apply(m_title, Type::bodyStrong);
            Type::apply(m_explanation, Type::caption);
            for (auto label : {m_title, m_explanation}) {
                label->setTextFormat(Qt::PlainText);
                label->setWordWrap(true);
                copy->addWidget(label);
            }
            bannerRow->addLayout(copy, 1);

            m_actionButton->setObjectName(QStringLiteral("qaflAttentionAction"));
            m_actionButton->setProperty("qaflSecondaryButton", true);
            m_actionButton->setAutoDefault(false);
            m_actionButton->setFocusPolicy(Qt::TabFocus);
            m_actionButton->setFixedHeight(Metrics::s(28));
            Type::apply(m_actionButton, Type::controlLabelRegular);
            connect(m_actionButton, &QPushButton::clicked, this, [this] {
                if (m_bannerAction != Action::None && m_onAction) {
                    m_onAction(m_bannerAction);
                }
            });
            m_actionButton->hide();
            bannerRow->addWidget(m_actionButton, 0, Qt::AlignVCenter);
            column->addWidget(m_banner);

            m_chipHost->setObjectName(QStringLiteral("qaflAttentionChips"));
            auto flow = new ChipLayout(m_chipHost);
            for (auto& chip : m_chips) {
                chip.frame = new ClickableChip(m_chipHost, m_onAction);
                chip.frame->setObjectName(QStringLiteral("qaflAttentionChip"));
                chip.frame->setFixedHeight(Metrics::s(24));
                auto row = new QHBoxLayout(chip.frame);
                row->setContentsMargins(Metrics::margins(8, 0));
                row->setSpacing(Metrics::s(Metrics::Space1));
                chip.icon = new QLabel(chip.frame);
                chip.icon->setFixedSize(Metrics::s(12), Metrics::s(12));
                chip.label = new QLabel(chip.frame);
                chip.label->setTextFormat(Qt::PlainText);
                Type::apply(chip.label, Type::caption);
                row->addWidget(chip.icon);
                row->addWidget(chip.label);
                flow->addWidget(chip.frame);
            }
            column->addWidget(m_chipHost);
            hide();
        }

        void showProblems(const QList<Problem>& problems, const Tokens& colors, bool measuring = false)
        {
            QStringList description;
            if (problems.isEmpty()) {
                m_title->clear();
                m_explanation->clear();
                m_bannerAction = Action::None;
                m_actionButton->hide();
            } else {
                const auto& first = problems.first();
                const auto status = statusColors(first.tone, colors);
                m_banner->setColors(status);
                setProblemIcon(m_icon, first, status.text);
                m_title->setText(first.title);
                m_explanation->setText(first.explanation);
                setTextColor(m_title, status.text);
                setTextColor(m_explanation, colors.textPrimary);
                m_bannerAction = first.action;
                const QString btnLabel = actionLabel(first.action);
                if (!btnLabel.isEmpty()) {
                    m_actionButton->setText(btnLabel);
                    m_actionButton->setAccessibleName(btnLabel);
                    m_actionButton->show();
                } else {
                    m_actionButton->hide();
                }
                description << first.title << first.explanation;
            }
            Q_ASSERT(problems.size() <= qsizetype(m_chips.size() + 1));
            for (size_t i = 0; i < m_chips.size(); ++i) {
                auto& chip = m_chips[i];
                const bool show = qsizetype(i + 1) < problems.size();
                if (show) {
                    const auto& problem = problems.at(i + 1);
                    const auto status = statusColors(problem.tone, colors);
                    chip.frame->setColors(status);
                    chip.frame->setAction(problem.action);
                    setProblemIcon(chip.icon, problem, status.text);
                    chip.label->setText(problem.title);
                    setTextColor(chip.label, status.text);
                    description << problem.title;
                } else {
                    chip.frame->setAction(Action::None);
                    chip.label->clear();
                }
                chip.frame->setVisible(show);
            }
            m_chipHost->setVisible(problems.size() > 1);
            if (!measuring) {
                setAccessibleName(problems.isEmpty() ? QString() : Text::tr("Needs attention"));
                setAccessibleDescription(description.join(QLatin1String("\n")));
            }
            setVisible(!problems.isEmpty() || minimumHeight() > 0);
        }

        int heightForProblems(const QList<Problem>& problems, const Tokens& colors)
        {
            if (problems.isEmpty()) {
                return 0;
            }
            showProblems(problems, colors, true);
            const int width = qMax(1, parentWidget()->contentsRect().width() - Metrics::s(32));
            return layout()->hasHeightForWidth() ? layout()->totalHeightForWidth(width) : sizeHint().height();
        }

    private:
        struct Chip
        {
            ClickableChip* frame;
            QLabel* icon;
            QLabel* label;
        };
        std::function<void(Action)> m_onAction;
        StatusSurface<QFrame>* const m_banner;
        QLabel* const m_icon;
        QLabel* const m_title;
        QLabel* const m_explanation;
        QPushButton* const m_actionButton;
        Action m_bannerAction = Action::None;
        QWidget* const m_chipHost;
        // Expired and Expires soon are mutually exclusive, and weakness only appears in a banner.
        std::array<Chip, 3> m_chips;
    };

    class Dot : public QWidget
    {
    public:
        explicit Dot(QWidget* parent)
            : QWidget(parent)
        {
            setFixedSize(Metrics::s(DotCell), Metrics::s(DotCell));
            setAttribute(Qt::WA_TransparentForMouseEvents);
        }

        void setColor(const QColor& color)
        {
            m_color = color;
            update();
        }

    protected:
        void paintEvent(QPaintEvent*) override
        {
            QPainter painter(this);
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setPen(Qt::NoPen);
            painter.setBrush(m_color);
            const QRectF dot((width() - DotSize) / 2.0, (height() - DotSize) / 2.0, DotSize, DotSize);
            painter.drawEllipse(dot);
        }

    private:
        QColor m_color;
    };

    class Section::StatusLine final : public QWidget
    {
    public:
        explicit StatusLine(QWidget* parent)
            : QWidget(parent)
            , m_dot(new Dot(this))
            , m_label(new QLabel(this))
        {
            setObjectName(QStringLiteral("qaflSafetyRow"));
            auto layout = new QHBoxLayout(this);
            layout->setContentsMargins(0, 0, 0, 0);
            layout->setSpacing(Metrics::s(Metrics::Space2));
            m_dot->setObjectName(QStringLiteral("qaflSafetyDot"));
            m_label->setObjectName(QStringLiteral("qaflSafetyText"));
            m_label->setTextInteractionFlags(Qt::NoTextInteraction);
            m_label->setWordWrap(true);
            m_label->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
            layout->addWidget(m_dot, 0, Qt::AlignTop);
            layout->addWidget(m_label, 1);
            hide();
        }

        void showStatus(const Row& item, const Tokens& colors)
        {
            m_dot->setColor(dotColor(item.tone, colors));
            setTextColor(m_label, colors.textPrimary);
            m_label->setTextFormat(Qt::PlainText);
            m_label->setText(item.text);
            show();
        }

        void clear()
        {
            m_label->clear();
            hide();
        }

    private:
        Dot* const m_dot;
        QLabel* const m_label;
    };

    class Section::Badge final : public QWidget
    {
        class Ring final : public QWidget
        {
        public:
            explicit Ring(QWidget* parent)
                : QWidget(parent)
            {
                setObjectName(QStringLiteral("qaflStrengthRing"));
                setFixedSize(Metrics::s(12), Metrics::s(12));
                setAttribute(Qt::WA_TransparentForMouseEvents);
            }

            void setColor(const QColor& color)
            {
                if (m_color != color) {
                    m_color = color;
                    update();
                }
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                painter.setBrush(Qt::NoBrush);
                painter.setPen(QPen(m_color, 2.4));
                const QRectF circle =
                    QRectF(rect()).adjusted(Metrics::sf(1.5), Metrics::sf(1.5), Metrics::sf(-1.5), Metrics::sf(-1.5));
                painter.drawEllipse(circle);
            }

        private:
            QColor m_color;
        };

    public:
        explicit Badge(QWidget* parent)
            : QWidget(parent)
            , m_label(new QLabel(this))
            , m_ring(new Ring(this))
            , m_reusePill(new StatusSurface<QFrame>(this, 10))
            , m_reuseLabel(new QLabel(m_reusePill))
        {
            setObjectName(QStringLiteral("qaflStrengthIndicator"));
            auto* layout = new QHBoxLayout(this);
            layout->setContentsMargins(0, 0, 0, 0);
            layout->setSpacing(Metrics::s(6));
            m_label->setObjectName(QStringLiteral("qaflStrengthBadge"));
            m_label->setTextFormat(Qt::PlainText);
            m_label->setAlignment(Qt::AlignVCenter | Qt::AlignLeading);
            Type::apply(m_label, Type::listSecondary);
            layout->addWidget(m_label);
            layout->addWidget(m_ring, 0, Qt::AlignVCenter);

            m_reusePill->setObjectName(QStringLiteral("qaflReusePill"));
            m_reusePill->setFixedHeight(Metrics::s(20));
            auto* pillLayout = new QHBoxLayout(m_reusePill);
            pillLayout->setContentsMargins(Metrics::margins(7, 0));
            pillLayout->setSpacing(0);
            m_reuseLabel->setObjectName(QStringLiteral("qaflReusePillLabel"));
            m_reuseLabel->setTextFormat(Qt::PlainText);
            m_reuseLabel->setAlignment(Qt::AlignCenter);
            Type::apply(m_reuseLabel, Type::caption);
            pillLayout->addWidget(m_reuseLabel);
            m_reusePill->hide();
            layout->addWidget(m_reusePill, 0, Qt::AlignVCenter);
            hide();
        }

        void showStrength(const Row& strength, const Tokens& colors, int reuseCount = 0)
        {
            const bool visible = !strength.text.isEmpty();
            m_label->setText(strength.text);
            setTextColor(m_label, colors.textSecondary);
            QRgb ringRgb = colors.danger;
            if (strength.tone == Tone::Good) {
                ringRgb = colors.accent;
            } else if (strength.tone == Tone::Attention) {
                ringRgb = colors.warningIcon;
            }
            m_ring->setColor(QColor(ringRgb));

            if (visible && reuseCount > 1) {
                const auto status = statusColors(Tone::Bad, colors);
                m_reusePill->setColors(status);
                m_reuseLabel->setText(Text::tr("Reused (%1)").arg(reuseCount));
                setTextColor(m_reuseLabel, status.text);
                m_reusePill->show();
            } else {
                m_reuseLabel->clear();
                m_reusePill->hide();
            }
            setVisible(visible);
        }

    private:
        QLabel* const m_label;
        Ring* const m_ring;
        StatusSurface<QFrame>* const m_reusePill;
        QLabel* const m_reuseLabel;
    };

    Section::Section(QWidget* parent, QHBoxLayout* passwordRow)
        : QWidget(parent)
        , m_passwordRow(passwordRow)
        , m_attention(new Attention(parent, [this](Action action) {
            if (action == Action::RotatePassword) {
                emit rotatePasswordRequested();
            } else if (action == Action::SetupTotp) {
                emit setupTotpRequested();
            } else if (action == Action::MoveNoteSecret) {
                emit moveNoteSecretRequested();
            }
        }))
        , m_badge(new Badge(parent))
        , m_title(new QLabel(Text::tr("Account safety"), this))
        , m_metaLine(new QLabel(this))
    {
        setObjectName(QStringLiteral("qaflSafetySummary"));
        auto layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(Metrics::s(RowGap));

        m_title->setObjectName(QStringLiteral("qaflSafetyTitle"));
        Type::apply(m_title, Type::fieldLabel);
        m_title->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
        layout->addWidget(m_title);
        for (auto& line : m_lines) {
            line = new StatusLine(this);
            layout->addWidget(line);
        }
        m_metaLine->setObjectName(QStringLiteral("qaflPasswordMeta"));
        m_metaLine->setWordWrap(true);
        m_metaLine->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
        Type::apply(m_metaLine, Type::metaText);
        connect(m_metaLine, &QLabel::linkActivated, this, [this] { emit historyRequested(); });
        m_metaLine->hide();
        layout->addWidget(m_metaLine);
        applyColors();
        installThemeRefresh(this, [this] { applyColors(); });
        hide();
    }

    QWidget* Section::attention() const
    {
        return m_attention;
    }

    void Section::setAvailable(bool available)
    {
        if (m_available == available) {
            return;
        }
        m_available = available;
        if (available) {
            m_passwordRow->insertWidget(0, m_badge, 0, Qt::AlignVCenter);
        } else {
            m_passwordRow->removeWidget(m_badge);
            m_badge->hide();
        }
        rebuild();
    }

    void Section::setEntry(const Entry* entry)
    {
        if (m_entry != entry) {
            m_attention->setMinimumHeight(0);
        }
        m_entry = entry;
        rebuild();
    }

    int Section::rowCount() const
    {
        const bool hasMeta = !m_summary.passwordChangedText.isEmpty() || m_summary.historyCount > 0;
        return static_cast<int>(m_summary.rows.size()) + (hasMeta ? 1 : 0);
    }

    void Section::changeEvent(QEvent* event)
    {
        QWidget::changeEvent(event);
        if (event->type() == QEvent::LanguageChange) {
            m_title->setText(Text::tr("Account safety"));
            rebuild();
        } else if (event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange) {
            applyColors();
        }
    }

    void Section::rebuild(bool allowDeferred)
    {
        const auto entry = m_available ? m_entry.data() : nullptr;
        const int potentialReuse = allowDeferred && entry ? pendingReuseCount(entry, entry->password()) : 0;
        m_reusePending = potentialReuse > 0;
        if (m_reusePending) {
            const auto now = QDateTime::currentDateTime();
            const auto possible = summarizeEntry(entry, now, potentialReuse - 1);
            m_summary = summarizeEntry(entry, now, 0);
            const auto colors = current();
            const int height = qMax(m_attention->heightForProblems(possible.problems, colors),
                                    m_attention->heightForProblems(m_summary.problems, colors));
            // Hold the space through the deferred update, until the user selects another entry.
            m_attention->setMinimumHeight(height);
            if (!m_reuseQueued) {
                m_reuseQueued = true;
                auto* database = const_cast<Database*>(entry->database());
                if (database) {
                    auto* index = ReuseIndex::ensure(database);
                    QPointer<Section> guard(this);
                    index->requestAsyncRebuild([guard] {
                        if (!guard) {
                            return;
                        }
                        guard->m_reuseQueued = false;
                        if (guard->m_reusePending) {
                            guard->rebuild(false);
                        }
                    });
                } else {
                    m_reuseQueued = false;
                }
            }
        } else {
            m_summary = entry ? summarize(entry) : Summary();
            if (!entry) {
                m_attention->setMinimumHeight(0);
            }
        }
        applyColors();
        const bool hasMeta = !m_summary.passwordChangedText.isEmpty() || m_summary.historyCount > 0;
        setVisible(!m_summary.rows.isEmpty() || hasMeta);
    }

    void Section::applyColors()
    {
        const auto colors = current();
        int reuseCount = 0;
        if (const auto* entry = m_available ? m_entry.data() : nullptr; entry && !m_reusePending
            && !entry->excludeFromReports() && !entry->isRecycled()) {
            const auto password = entry->password();
            const auto* idx = entry->database() ? ReuseIndex::find(entry->database()) : nullptr;
            if (idx && !idx->needsRebuild(entry, password) && Watchtower::countsForReuse(entry, password)) {
                const int others = otherUsers(entry, password);
                if (others > 0) {
                    reuseCount = others + 1;
                }
            }
        }
        m_badge->showStrength(m_summary.strength, colors, reuseCount);
        m_attention->showProblems(m_summary.problems, colors);
        setTextColor(m_title, colors.textSecondary);
        const auto count = static_cast<size_t>(m_summary.rows.size());
        Q_ASSERT(count <= m_lines.size());
        for (size_t i = 0; i < m_lines.size(); ++i) {
            if (i < count) {
                m_lines[i]->showStatus(m_summary.rows[static_cast<qsizetype>(i)], colors);
            } else {
                m_lines[i]->clear();
            }
        }
        const bool hasMeta = !m_summary.passwordChangedText.isEmpty() || m_summary.historyCount > 0;
        if (hasMeta) {
            setTextColor(m_metaLine, colors.textSecondary);
            const QString historyLabel = Text::tr("History (%1)").arg(m_summary.historyCount);
            if (m_summary.historyCount > 0) {
                const QString link = QStringLiteral("<a href=\"history\" style=\"color:%1;\">%2</a>")
                                         .arg(QColor(colors.accent).name(), historyLabel.toHtmlEscaped());
                m_metaLine->setTextFormat(Qt::RichText);
                m_metaLine->setText(m_summary.passwordChangedText.isEmpty()
                                        ? link
                                        : QStringLiteral("%1 · %2").arg(m_summary.passwordChangedText.toHtmlEscaped(), link));
                m_metaLine->setTextInteractionFlags(Qt::LinksAccessibleByMouse | Qt::LinksAccessibleByKeyboard);
                m_metaLine->setFocusPolicy(Qt::TabFocus);
            } else {
                m_metaLine->setTextFormat(Qt::PlainText);
                m_metaLine->setText(QStringLiteral("%1 · %2").arg(m_summary.passwordChangedText, historyLabel));
                m_metaLine->setTextInteractionFlags(Qt::NoTextInteraction);
                m_metaLine->setFocusPolicy(Qt::NoFocus);
            }
            m_metaLine->show();
        } else {
            m_metaLine->clear();
            m_metaLine->hide();
        }
    }
} // namespace Qafl::SafetySummary
