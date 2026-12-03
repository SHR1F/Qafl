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

#ifndef QAFL_COCKPIT_H
#define QAFL_COCKPIT_H

#include <QFrame>
#include <QPointer>
#include <QString>
#include <QToolButton>

class DatabaseWidget;
class Entry;
class QDialog;
class QLabel;
class QPushButton;
class QWidget;

namespace Qafl::Cockpit
{
    // Format a password into syntax-colored HTML using pwLetter / pwDigit / pwSymbol tokens.
    QString formatSyntaxPasswordHtml(const QString& password);
    void applySyntaxPassword(QLabel* label, const QString& password);

    // Modal numbered character grid for transcribing secrets; auto-wiped and closed on lock.
    QDialog* showLargeType(QWidget* parent, const QString& title, const QString& secret, DatabaseWidget* db = nullptr);

    // Live clipboard-wipe countdown pill ("Copied · 15s · Clear") wired to Clipboard::instance().
    class ClipboardCountdownButton final : public QToolButton
    {
        Q_OBJECT

    public:
        explicit ClipboardCountdownButton(QWidget* parent = nullptr);

        void setActive(bool active);
        void clearCountdown();

        QSize sizeHint() const override;
        QSize minimumSizeHint() const override;

    protected:
        void keyPressEvent(QKeyEvent* event) override;
        void paintEvent(QPaintEvent* event) override;
        void changeEvent(QEvent* event) override;

    private:
        void onCountdown(int percentage, const QString& message);
        void refreshText();

        bool m_active = false;
        int m_seconds = 0;
    };

    // Inline 3-step Guided Password Rotation bar pinned inside the credential cockpit.
    class GuidedRotationBar final : public QFrame
    {
        Q_OBJECT

    public:
        GuidedRotationBar(QWidget* parent, Entry* entry, DatabaseWidget* database);
        ~GuidedRotationBar() override;

        Entry* entry() const;
        void wipeAndClose();

    signals:
        void finished(bool saved);

    protected:
        void paintEvent(QPaintEvent* event) override;
        void hideEvent(QHideEvent* event) override;
        void changeEvent(QEvent* event) override;

    private:
        void regenerate();
        void wipeStaged();
        void refreshAppearance();

        QPointer<Entry> m_entry;
        QPointer<DatabaseWidget> m_database;
        QString m_staged;
        QLabel* m_icon = nullptr;
        QLabel* m_heading = nullptr;
        QLabel* m_stagedLabel = nullptr;
        QFrame* m_stagedBox = nullptr;
        QPushButton* m_openSite = nullptr;
        QPushButton* m_copyCurrent = nullptr;
        QPushButton* m_regenerate = nullptr;
        QPushButton* m_copyNew = nullptr;
        QPushButton* m_save = nullptr;
        QPushButton* m_cancel = nullptr;
        bool m_closed = false;
    };
} // namespace Qafl::Cockpit

#endif // QAFL_COCKPIT_H
