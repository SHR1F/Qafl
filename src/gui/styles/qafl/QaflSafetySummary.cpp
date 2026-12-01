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

#include "QaflSafetySummary.h"

#include "QaflPalette.h"
#include "QaflSettings.h"
#include "QaflWatchtower.h"

#include "core/Database.h"
#include "core/Entry.h"
#include "core/EntryAttributes.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "core/PasswordHealth.h"

#include <QCoreApplication>
#include <QEvent>
#include <QHash>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QPainter>
#include <QRandomGenerator>
#include <QVBoxLayout>

#include <botan/hash.h>

#include <memory>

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

        QString isolated(const QString& text)
        {
            return text.isEmpty() ? text : QStringLiteral("⁨%1⁩").arg(text);
        }

        // The vault root owns the index. Releasing the vault on lock or close destroys the root and its index.
        class ReuseIndex final : public QObject
        {
        public:
            explicit ReuseIndex(Database* database)
                : QObject(database->rootGroup())
                , m_root(database->rootGroup())
                , m_salt(16, '\0')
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
            }

            static ReuseIndex* find(const Database* database)
            {
                return static_cast<ReuseIndex*>(database->rootGroup()->findChild<QObject*>(
                    QStringLiteral("qaflReuseIndex"), Qt::FindDirectChildrenOnly));
            }

            int otherUsers(const Entry* entry, const QString& password)
            {
                const auto hash = Botan::HashFunction::create_or_throw("SHA-256");
                const auto key = digest(*hash, password);
                const bool counted = Watchtower::countsForReuse(entry, password);
                // The selected entry's preview can refresh on Entry::modified before Group::entryDataChanged.
                if (m_dirty || (counted && m_digests.value(entry) != key)) {
                    rebuild();
                }
                return qMax(0, m_counts.value(key) - (counted ? 1 : 0));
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

        private:
            QByteArray digest(Botan::HashFunction& hash, const QString& password) const
            {
                // Hash the QString code units directly to preserve exact equality without a plaintext buffer.
                hash.update(reinterpret_cast<const uint8_t*>(m_salt.constData()), m_salt.size());
                hash.update(reinterpret_cast<const uint8_t*>(password.constData()), password.size() * sizeof(QChar));
                QByteArray result(hash.output_length(), '\0');
                hash.final(reinterpret_cast<uint8_t*>(result.data()));
                return result;
            }

            void invalidate()
            {
                m_dirty = true;
                m_counts.clear();
                m_digests.clear();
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
                const auto hash = Botan::HashFunction::create_or_throw("SHA-256");
                for (const auto group : groups) {
                    connect(group, &Group::entryDataChanged, m_groupSignals.get(), invalidateIndex);
                    connect(group, &Group::entryAdded, m_groupSignals.get(), invalidateIndex);
                    connect(group, &Group::entryRemoved, m_groupSignals.get(), invalidateIndex);
                    for (const auto entry : group->entries()) {
                        const auto password = entry->password();
                        if (Watchtower::countsForReuse(entry, password)) {
                            const auto key = digest(*hash, password);
                            ++m_counts[key];
                            m_digests.insert(entry, key);
                        }
                    }
                }
            }

            Group* const m_root;
            std::unique_ptr<QObject> m_groupSignals;
            QByteArray m_salt;
            QHash<QByteArray, int> m_counts;
            QHash<const Entry*, QByteArray> m_digests;
            bool m_dirty = true;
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

        QString strengthText(Watchtower::Strength strength)
        {
            switch (strength) {
            case Watchtower::Strength::Strong: return Text::tr("Strong password");
            case Watchtower::Strength::Fair: return Text::tr("Fair password");
            case Watchtower::Strength::Weak: return Text::tr("Weak password");
            case Watchtower::Strength::VeryWeak: return Text::tr("Very weak password");
            }
            return {};
        }

        Tone strengthTone(Watchtower::Strength strength)
        {
            switch (strength) {
            case Watchtower::Strength::Strong: return Tone::Good;
            case Watchtower::Strength::Fair: return Tone::Neutral;
            default: return Tone::Bad;
            }
        }

        QColor dotColor(Tone tone, const Tokens& colors)
        {
            switch (tone) {
            case Tone::Good: return QColor(colors.healthOk);
            case Tone::Attention: return QColor(colors.warningIcon);
            case Tone::Bad: return QColor(colors.danger);
            case Tone::Neutral: return QColor(colors.textSecondary);
            }
            return QColor(colors.textSecondary);
        }

        void setTextColor(QLabel* label, QRgb color)
        {
            auto palette = label->palette();
            palette.setColor(QPalette::All, QPalette::WindowText, QColor(color));
            label->setPalette(palette);
        }
    } // namespace

    int otherUsers(const Entry* entry)
    {
        return otherUsers(entry, entry->password());
    }

    QList<Row> rows(const Entry* entry, const QDateTime& now)
    {
        QList<Row> result;
        if (!entry) {
            return result;
        }
        const auto password = entry->password();
        if (password.isEmpty()) {
            return result;
        }

        if (entry->excludeFromReports()) {
            result.append({Tone::Neutral, Text::tr("Excluded from password reports"), {}});
        } else {
            // Watchtower uses the unadjusted PasswordHealth quality for strength.
            const auto strength = Watchtower::strengthOf(PasswordHealth(password));
            Row status{strengthTone(strength), strengthText(strength), {}};
            if (Watchtower::countsForReuse(entry, password)) {
                if (const int others = otherUsers(entry, password); others > 0) {
                    status.reuseText = Text::tr("Reused in %n other item(s)", nullptr, others);
                    if (status.tone != Tone::Bad) {
                        status.tone = Tone::Attention;
                    }
                }
            }
            result.append(status);
        }

        // Not alarming: whether a site supports 2FA is unknown until the site list exists (batch 20).
        if (entry->hasTotp()) {
            result.append({Tone::Good, Text::tr("2FA code saved"), {}});
        } else if (!entry->url().trimmed().isEmpty()) {
            result.append({Tone::Neutral, Text::tr("No 2FA code saved"), {}});
        }

        // Recovery codes (batch 13) plug in here.

        // A password that points at another entry has no age of its own (as in Watchtower).
        if (!entry->isAttributeReference(EntryAttributes::PasswordKey)) {
            const auto changed = Watchtower::passwordChangedAt(entry);
            if (changed.isValid()) {
                if (changed.addYears(1) <= now) {
                    result.append({Tone::Attention, Text::tr("Not changed for over a year"), {}});
                } else {
                    const auto date = Settings::uiLocale().toString(changed.toLocalTime().date(), QLocale::ShortFormat);
                    result.append({Tone::Good, Text::tr("Changed %1").arg(isolated(date)), {}});
                }
            }
        }
        return result;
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

    class Dot : public QWidget
    {
    public:
        explicit Dot(QWidget* parent)
            : QWidget(parent)
        {
            setFixedSize(DotCell, DotCell);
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
            layout->setSpacing(8);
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
            if (item.reuseText.isEmpty()) {
                m_label->setTextFormat(Qt::PlainText);
                m_label->setText(item.text);
                m_label->setAccessibleName({});
            } else {
                const auto combined = Text::tr("%1 · %2");
                const auto warning = QStringLiteral("<span style=\"color:%1\">%2</span>")
                                         .arg(QColor(colors.warning).name(), item.reuseText.toHtmlEscaped());
                m_label->setTextFormat(Qt::RichText);
                m_label->setText(combined.toHtmlEscaped().arg(item.text.toHtmlEscaped(), warning));
                m_label->setAccessibleName(combined.arg(item.text, item.reuseText));
            }
            show();
        }

        void clear()
        {
            m_label->clear();
            m_label->setAccessibleName({});
            hide();
        }

    private:
        Dot* const m_dot;
        QLabel* const m_label;
    };

    Section::Section(QWidget* parent)
        : QWidget(parent)
        , m_title(new QLabel(Text::tr("Account safety"), this))
    {
        setObjectName(QStringLiteral("qaflSafetySummary"));
        auto layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(RowGap);

        m_title->setObjectName(QStringLiteral("qaflSafetyTitle"));
        m_title->setStyleSheet(QStringLiteral("font-size: 12px; font-weight: normal;"));
        m_title->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
        layout->addWidget(m_title);
        for (auto& line : m_lines) {
            line = new StatusLine(this);
            layout->addWidget(line);
        }
        applyColors();
        hide();
    }

    void Section::setAvailable(bool available)
    {
        m_available = available;
        rebuild();
    }

    void Section::setEntry(const Entry* entry)
    {
        m_entry = entry;
        rebuild();
    }

    int Section::rowCount() const
    {
        return static_cast<int>(m_rows.size());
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

    void Section::rebuild()
    {
        m_rows = m_available && m_entry ? rows(m_entry) : QList<Row>();
        applyColors();
        setVisible(!m_rows.isEmpty());
    }

    void Section::applyColors()
    {
        const auto colors = current();
        setTextColor(m_title, colors.textSecondary);
        const auto count = static_cast<size_t>(m_rows.size());
        Q_ASSERT(count <= m_lines.size());
        for (size_t i = 0; i < m_lines.size(); ++i) {
            if (i < count) {
                m_lines[i]->showStatus(m_rows[static_cast<qsizetype>(i)], colors);
            } else {
                m_lines[i]->clear();
            }
        }
    }
} // namespace Qafl::SafetySummary
