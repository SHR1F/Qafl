/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef QAFL_NEWPASSWORD_H
#define QAFL_NEWPASSWORD_H

#include <QObject>
#include <QTimer>

#include <functional>

class PasswordEditWidget;
class PasswordWidget;
class QLabel;

namespace Qafl
{
    // How long a password holds, said as time.
    struct Guess
    {
        int bars = 0; // of four
        bool strong = false; // KeePassXC lets it through without a warning
        QString words;
    };
    Guess guess(const QString& password);

    // Random words, as many as it takes to be strong.
    QString suggestPassword();

    class StrengthLine;

    // The two fields for a new master password, in KeePassXC's own form: the name with an offer of one beside
    // it, how long it holds, and whether the second is the same as the first. The form makes its fields anew
    // each time it opens, and this goes with them.
    class NewPassword final : public QObject
    {
    public:
        // The one that belongs to the fields that are there now, or nothing while there are none.
        static NewPassword* dress(PasswordEditWidget* form, const QString& name, const QString& again);

        // Called a moment after the last key.
        std::function<void()> changed;

        bool isEmpty() const;
        bool isStrong() const;
        bool isTwice() const;
        // Says what is missing next to the field that misses it, and puts the keyboard there.
        void askFor(const QString& what);
        void askAgain();

    private:
        NewPassword(PasswordWidget* first, PasswordWidget* second, const QString& name, const QString& again);
        void check();
        void suggest();
        void sayAgain(const QString& words, bool wrong);
        void inkSame();

        PasswordWidget* const m_first;
        PasswordWidget* const m_second;
        StrengthLine* m_strength = nullptr;
        QLabel* m_same = nullptr;
        bool m_wrong = false;
        QTimer m_pause;
    };
} // namespace Qafl

#endif // QAFL_NEWPASSWORD_H
