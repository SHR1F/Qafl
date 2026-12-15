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
            if (expiry.isValid() && expiry > now && expiry <= now.addDays(Watchtower::ExpiringWithinDays)) {
                result.problems.append({Tone::Attention,
                                        Text::tr("Expires soon"),
                                        Text::tr("This item expires on %1.").arg(shortDate(expiry)),
                                        QStringLiteral("entry-expire"),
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
            case Action::RotatePassword: return Text::tr("Change password");
            case Action::SetupTotp: return Text::tr("Add one-time code");
            case Action::MoveNoteSecret: return Text::tr("Move to protected field");
            case Action::None: return {};
            }
            return {};
        }
    } // namespace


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

        // Spec 1.6: strength reads as a small ring that fills with the strength (a quarter for
        // weak, half for fair, full for strong), drawn from 12 o'clock.
        void setFraction(qreal fraction)
        {
            m_fraction = qBound<qreal>(0.0, fraction, 1.0);
            update();
        }

    protected:
        void paintEvent(QPaintEvent*) override
        {
            QPainter painter(this);
            painter.setRenderHint(QPainter::Antialiasing);
            const qreal stroke = Metrics::sf(RingStroke);
            const qreal side = Metrics::sf(RingSize);
            const QRectF ring = QRectF((width() - side) / 2.0, (height() - side) / 2.0, side, side)
                                    .adjusted(stroke / 2, stroke / 2, -stroke / 2, -stroke / 2);
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QPen(QColor(current().borderSubtle), stroke));
            painter.drawEllipse(ring);
            painter.setPen(QPen(m_color, stroke, Qt::SolidLine, Qt::FlatCap));
            if (m_fraction >= 1.0) {
                painter.drawEllipse(ring);
            } else {
                painter.drawArc(ring, 90 * 16, -qRound(m_fraction * 360.0 * 16.0));
            }
        }

    private:
        QColor m_color;
        qreal m_fraction = 1.0;
    };


    class Section::Badge final : public QWidget
    {
    public:
        explicit Badge(QWidget* parent)
            : QWidget(parent)
            , m_dot(new Dot(this))
            , m_label(new QLabel(this))
        {
            setObjectName(QStringLiteral("qaflStrengthIndicator"));
            auto* layout = new QHBoxLayout(this);
            layout->setContentsMargins(0, 0, 0, 0);
            layout->setSpacing(Metrics::s(6));
            m_dot->setObjectName(QStringLiteral("qaflStrengthDot"));
            m_label->setObjectName(QStringLiteral("qaflStrengthBadge"));
            m_label->setTextFormat(Qt::PlainText);
            m_label->setAlignment(Qt::AlignVCenter | Qt::AlignLeading);
            Type::apply(m_label, Type::caption);
            layout->addWidget(m_dot, 0, Qt::AlignVCenter);
            layout->addWidget(m_label);
            hide();
        }

        void showStrength(const Row& strength, const Tokens& colors)
        {
            const bool visible = !strength.text.isEmpty();
            m_label->setText(strength.text);
            setTextColor(m_label, colors.textSecondary);
            m_dot->setColor(dotColor(strength.tone, colors));
            m_dot->setFraction(strength.tone == Tone::Bad         ? 0.25
                               : strength.tone == Tone::Attention ? 0.5
                               : strength.tone == Tone::Good      ? 1.0
                                                                  : 0.75);
            setVisible(visible);
        }

    private:
        Dot* const m_dot;
        QLabel* const m_label;
    };


    Section::Section(QWidget* parent, QHBoxLayout* passwordRow)
        : QWidget(parent)
        , m_passwordRow(passwordRow)
        , m_badge(new Badge(parent))
        , m_icon(new QLabel(this))
        , m_text(new QLabel(this))
        , m_actionButton(new QPushButton(this))
    {
        setObjectName(QStringLiteral("qaflSafetySummary"));
        setMinimumHeight(Metrics::detailFieldMinHeight());
        auto* layout = new QHBoxLayout(this);
        layout->setContentsMargins(Metrics::margins(Metrics::Space4, Metrics::Space3));
        layout->setSpacing(Metrics::s(Metrics::Space2));
        m_icon->setObjectName(QStringLiteral("qaflSafetyIcon"));
        m_icon->setFixedSize(Metrics::s(16), Metrics::s(16));
        layout->addWidget(m_icon, 0, Qt::AlignVCenter);
        m_text->setObjectName(QStringLiteral("qaflSafetyText"));
        m_text->setTextFormat(Qt::PlainText);
        m_text->setWordWrap(true);
        m_text->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
        Type::apply(m_text, Type::caption);
        layout->addWidget(m_text, 1);
        m_actionButton->setObjectName(QStringLiteral("qaflSafetyAction"));
        m_actionButton->setProperty("qaflLinkButton", true);
        m_actionButton->setAutoDefault(false);
        m_actionButton->setFocusPolicy(Qt::TabFocus);
        m_actionButton->setCursor(Qt::PointingHandCursor);
        Type::apply(m_actionButton, Type::captionStrong);
        connect(m_actionButton, &QPushButton::clicked, this, [this] {
            if (m_action == Action::RotatePassword) {
                emit rotatePasswordRequested();
            } else if (m_action == Action::SetupTotp) {
                emit setupTotpRequested();
            } else if (m_action == Action::MoveNoteSecret) {
                emit moveNoteSecretRequested();
            }
        });
        m_actionButton->hide();
        layout->addWidget(m_actionButton, 0, Qt::AlignVCenter);
        connect(&Settings::changes(), &Settings::Changes::uiZoomChanged, this,
                [this] { setMinimumHeight(Metrics::detailFieldMinHeight()); });
        connect(&Settings::changes(), &Settings::Changes::densityChanged, this,
                [this] { setMinimumHeight(Metrics::detailFieldMinHeight()); });
        applyColors();
        installThemeRefresh(this, [this] { applyColors(); });
        hide();
    }

    QWidget* Section::attention() const
    {
        return const_cast<Section*>(this);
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
        m_entry = entry;
        rebuild();
    }

    int Section::rowCount() const
    {
        return m_summary.problems.isEmpty() ? 0 : 1;
    }

    void Section::changeEvent(QEvent* event)
    {
        QWidget::changeEvent(event);
        if (event->type() == QEvent::LanguageChange) {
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
        applyColors();
        setVisible(m_available && entry && !m_summary.problems.isEmpty());
    }

    void Section::applyColors()
    {
        const auto colors = current();
        m_badge->showStrength(m_summary.strength, colors);
        if (m_summary.problems.isEmpty()) {
            m_action = Action::None;
            m_text->clear();
            m_actionButton->hide();
            return;
        }
        const auto& problem = m_summary.problems.first();
        const QColor severity = dotColor(problem.tone, colors);
        setProblemIcon(m_icon, problem, severity.rgba());
        m_text->setText(problem.explanation);
        setTextColor(m_text, colors.textPrimary);
        setAccessibleName(problem.title);
        setAccessibleDescription(problem.explanation);
        m_action = problem.action;
        const QString label = actionLabel(problem.action);
        if (!label.isEmpty()) {
            m_actionButton->setText(label);
            m_actionButton->setAccessibleName(label);
            m_actionButton->show();
        } else {
            m_actionButton->hide();
        }
        if (m_available && m_entry && !m_summary.problems.isEmpty()) {
            setVisible(true);
        }
    }
} // namespace Qafl::SafetySummary
