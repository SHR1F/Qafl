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

        constexpr int DotCell = 16;
        constexpr qreal RingSize = 10.0;
        constexpr qreal RingStroke = 2.0;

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

        if (!entry->excludeFromReports() && !entry->isRecycled()) {
            const auto& time = entry->timeInfo();
            const auto expiry = time.expires() ? time.expiryTime() : QDateTime();
            if (expiry.isValid() && expiry <= now) {
                result.problems.append({Tone::Bad,
                                        Text::tr("This item has expired"),
                                        Text::tr("It expired on %1. Change the password, or move the date.")
                                            .arg(shortDate(expiry)),
                                        QStringLiteral("entry-expire"),
                                        Action::RotatePassword});
            }
            if (Watchtower::countsForReuse(entry, password)) {
                const int others = otherCount ? *otherCount : otherUsers(entry, password);
                if (others > 0) {
                    result.problems.append({Tone::Bad,
                                            Text::tr("This password is used in %n items", nullptr, others + 1),
                                            Text::tr("If one of them leaks, the others are open too."),
                                            QStringLiteral("entry-clone"),
                                            Action::RotatePassword});
                }
            }
            // We only repeat the badge's weakness in a banner, where the explanation is useful.
            if (result.problems.isEmpty() && hasPassword && strength <= Watchtower::Strength::Weak) {
                const bool isFair = result.strength.tone == Tone::Attention;
                result.problems.append({isFair ? Tone::Attention : Tone::Bad,
                                        strength == Watchtower::Strength::VeryWeak
                                            ? Text::tr("This password is very easy to guess")
                                            : (isFair ? Text::tr("This password could be stronger")
                                                      : Text::tr("This password is easy to guess")),
                                        Text::tr("A longer one is safer."),
                                        QStringLiteral("shield-alert"),
                                        Action::RotatePassword});
            }
            if (expiry.isValid() && expiry > now && expiry <= now.addDays(Watchtower::ExpiringWithinDays)) {
                result.problems.append({Tone::Attention,
                                        Text::tr("This item expires soon"),
                                        Text::tr("It expires on %1.").arg(shortDate(expiry)),
                                        QStringLiteral("entry-expire"),
                                        Action::None});
            }
            if (entry->attributes() && !entry->attributes()->isProtected(EntryAttributes::NotesKey)
                && detectNoteSecret(entry->notes(), false).found) {
                result.problems.append({Tone::Bad,
                                        Text::tr("There is a secret in the notes"),
                                        Text::tr("In a field of its own it stays hidden until you ask for it."),
                                        QStringLiteral("password-show-off"),
                                        Action::MoveNoteSecret});
            }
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
        QString actionLabel(Action action)
        {
            switch (action) {
            case Action::RotatePassword: return Text::tr("Change it");
            case Action::SetupTotp: return Text::tr("Add one-time code");
            case Action::MoveNoteSecret: return Text::tr("Move it");
            case Action::None: return {};
            }
            return {};
        }
    } // namespace

    Section::Section(QWidget* parent)
        : Note(parent)
        , m_strength(new QLabel(parent))
    {
        setObjectName(QStringLiteral("qaflSafetySummary"));
        m_strength->setObjectName(QStringLiteral("qaflStrengthBadge"));
        m_strength->setTextFormat(Qt::PlainText);
        Type::apply(m_strength, Type::captionStrong);
        m_strength->hide();
        setMainButtonFilled(false);
        mainButton()->setObjectName(QStringLiteral("qaflSafetyAction"));
        mainButton()->setFocusPolicy(Qt::TabFocus); // a click keeps the item list's keyboard
        connect(mainButton(), &QPushButton::clicked, this, [this] {
            if (m_action == Action::RotatePassword) {
                emit rotatePasswordRequested();
            } else if (m_action == Action::SetupTotp) {
                emit setupTotpRequested();
            } else if (m_action == Action::MoveNoteSecret) {
                emit moveNoteSecretRequested();
            }
        });
        installThemeRefresh(this, [this] { refresh(); });
        // The word stands in the password's row and stays there when there is nothing to warn about.
        installThemeRefresh(m_strength, [this] { colorStrength(); });
        hide();
    }

    void Section::setStrengthSlot(QHBoxLayout* slot)
    {
        m_strengthSlot = slot;
    }

    void Section::setAvailable(bool available)
    {
        if (m_available == available) {
            return;
        }
        m_available = available;
        if (available && m_strengthSlot) {
            // After the field's name, before the empty rest of the line.
            m_strengthSlot->insertWidget(m_strengthSlot->count() - 1, m_strength, 0, Qt::AlignVCenter);
        } else if (m_strengthSlot) {
            m_strengthSlot->removeWidget(m_strength);
        }
        rebuild();
    }

    void Section::setEntry(const Entry* entry)
    {
        m_entry = entry;
        rebuild();
    }

    int Section::rowCount() const
    {
        return m_summary.problems.isEmpty() ? 0 : 1;
    }

    void Section::changeEvent(QEvent* event)
    {
        Note::changeEvent(event);
        if (event->type() == QEvent::LanguageChange) {
            rebuild();
        }
    }

    void Section::rebuild(bool allowDeferred)
    {
        const auto entry = m_available ? m_entry.data() : nullptr;
        const int potentialReuse = allowDeferred && entry ? pendingReuseCount(entry, entry->password()) : 0;
        m_reusePending = potentialReuse > 0;
        if (m_reusePending) {
            m_summary = summarizeEntry(entry, QDateTime::currentDateTime(), 0);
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
        }
        refresh();
    }

    void Section::colorStrength()
    {
        const auto colors = current();
        setTextColor(m_strength, m_summary.strength.tone == Tone::Good ? colors.accentSubtleText : colors.warning);
    }

    void Section::refresh()
    {
        m_strength->setText(m_summary.strength.text);
        colorStrength();
        m_strength->setVisible(m_available && !m_summary.strength.text.isEmpty());
        if (m_summary.problems.isEmpty()) {
            m_action = Action::None;
            hide();
            return;
        }
        // One thing at a time, and always amber: it is the person's to look at, nothing is lost yet.
        const auto& problem = m_summary.problems.first();
        m_action = problem.action;
        set(Kind::Warning, problem.icon, problem.title, problem.explanation);
        setMainButton(actionLabel(problem.action));
        setVisible(m_available && m_entry);
    }
} // namespace Qafl::SafetySummary
