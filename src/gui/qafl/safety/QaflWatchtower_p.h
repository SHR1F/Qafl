/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef QAFL_WATCHTOWER_P_H
#define QAFL_WATCHTOWER_P_H

#include "gui/qafl/safety/QaflWatchtower.h"

#include <QCoreApplication>

#include <array>

namespace Qafl::Watchtower::detail
{
    struct Text
    {
        Q_DECLARE_TR_FUNCTIONS(Qafl::Watchtower)
    };

    struct Issue
    {
        const char* list; // the name of its items as a list
        const char* title;
        const char* sentence;
        const char* nothing;
    };

#define SAFETY_TEXT(source) QT_TRANSLATE_NOOP("Qafl::Watchtower", source)
    constexpr std::array<Issue, CategoryCount> Issues{{
        {SAFETY_TEXT("Reused passwords"),
         SAFETY_TEXT("Passwords used more than once"),
         SAFETY_TEXT("If one of these places leaks, the others are open too. Give each one a password of its own."),
         SAFETY_TEXT("Every item has a password of its own.")},
        {SAFETY_TEXT("Weak passwords"),
         SAFETY_TEXT("Passwords that are easy to guess"),
         SAFETY_TEXT("They are short or common, so a computer finds them quickly."),
         SAFETY_TEXT("No password here is easy to guess.")},
        {SAFETY_TEXT("Leaked passwords"),
         SAFETY_TEXT("Passwords on a list of leaks"),
         SAFETY_TEXT("Attackers try these first. Change them today."),
         SAFETY_TEXT("None of your passwords is on the known lists of leaks.")},
        {SAFETY_TEXT("Ended or ending soon"),
         SAFETY_TEXT("Ended or ending soon"),
         SAFETY_TEXT("You gave these items an end date."),
         SAFETY_TEXT("Nothing ends in the next 30 days.")},
        {SAFETY_TEXT("Ended or ending soon"),
         SAFETY_TEXT("Ended or ending soon"),
         SAFETY_TEXT("You gave these items an end date."),
         SAFETY_TEXT("Nothing ends in the next 30 days.")},
        {SAFETY_TEXT("Safer sign-in"),
         SAFETY_TEXT("A safer way to sign in"),
         SAFETY_TEXT("These sites offer more than a password, or are saved without encryption."),
         SAFETY_TEXT("There is nothing to add here.")},
        {SAFETY_TEXT("Old passwords"),
         SAFETY_TEXT("Not changed for more than a year"),
         SAFETY_TEXT("An old password has had more time to leak. Start with the accounts that matter most."),
         SAFETY_TEXT("Every password is from the last year.")},
        {SAFETY_TEXT("Left out of Safety"),
         SAFETY_TEXT("Left out of Safety"),
         SAFETY_TEXT("You chose not to have these items checked."),
         SAFETY_TEXT("Every item is checked.")},
    }};
#undef SAFETY_TEXT

    inline std::size_t indexOf(Category category)
    {
        return static_cast<std::size_t>(category);
    }

    QString entryTitle(const Entry* entry, const Database& database);
    QString entryUsername(const Entry* entry, const Database& database);
    QByteArray saltedPasswordHash(const QByteArray& salt, QByteArrayView password);
    QByteArrayView passwordBytes(const QString& password);
    bool isLogin(const Entry* entry);

    inline QString clusterText(int accounts)
    {
        return Text::tr("%n item(s) share one password", nullptr, accounts);
    }
} // namespace Qafl::Watchtower::detail

#endif // QAFL_WATCHTOWER_P_H
