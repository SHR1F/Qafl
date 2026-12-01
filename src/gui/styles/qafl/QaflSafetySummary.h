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

#ifndef QAFL_SAFETYSUMMARY_H
#define QAFL_SAFETYSUMMARY_H

#include <QByteArray>
#include <QDateTime>
#include <QList>
#include <QPointer>
#include <QString>
#include <QWidget>

#include <array>

class Database;
class Entry;
class QLabel;

// "Account safety" in the Qafl details card (DESIGN.md, batch 22a): a few calm rows about the selected item, each a
// small status dot and translated status text. The only values shown are the reuse count and change date.
namespace Qafl::SafetySummary
{
    enum class Tone
    {
        Good,
        Attention,
        Bad,
        Neutral,
    };

    struct Row
    {
        Tone tone = Tone::Neutral;
        QString text;
        QString reuseText; // optional warning alongside the strength
    };

    // The rows for an entry, in display order. Empty when the entry has no password. Read-only.
    QList<Row> rows(const Entry* entry, const QDateTime& now = QDateTime::currentDateTime());

    // How many other (non-recycled, non-reference) items use the entry's password. Uses the cached index.
    int otherUsers(const Entry* entry);

    // Inspection of the in-memory re-use index for tests. The index holds salted SHA-256 digests and counts only.
    QList<QByteArray> cachedDigests(const Database* database);
    int indexBuilds(const Database* database);

    class Section : public QWidget
    {
        Q_OBJECT

    public:
        explicit Section(QWidget* parent);

        // The section is only part of the card layout; the list layout never shows it.
        void setAvailable(bool available);
        // Shows the rows for the entry, or hides the section when the entry has no password.
        void setEntry(const Entry* entry);

        int rowCount() const;

    protected:
        void changeEvent(QEvent* event) override;

    private:
        class StatusLine;

        void rebuild();
        void applyColors();

        QPointer<const Entry> m_entry;
        QLabel* m_title;
        std::array<StatusLine*, 3> m_lines;
        QList<Row> m_rows;
        bool m_available = false;
    };
} // namespace Qafl::SafetySummary

#endif // QAFL_SAFETYSUMMARY_H
