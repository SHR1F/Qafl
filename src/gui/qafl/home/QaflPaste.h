/*
 * Copyright (C) 2026 Qafl contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef QAFL_PASTE_H
#define QAFL_PASTE_H

#include <QString>

// Reads a message with a login, a network or a card in it and says which part is which. Everything happens
// here, on this computer, and nothing is kept: whoever pasted it sees the result before anything is made of it.
namespace Qafl::Paste
{
    enum class Kind
    {
        Nothing, // not a message: a word somebody types while looking for a type
        Login,
        Wifi,
        Card,
        Note, // several lines without a login in them
    };

    struct Sorted
    {
        Kind kind = Kind::Nothing;
        QString title;
        QString username;
        QString password;
        QString url;
        QString code; // the setup key or the otpauth address of a one-time code
        QString network;
        QString security;
        QString cardNumber;
        QString cardHolder;
        QString expiry;
        QString securityCode;
        QString rest; // every line that found no place, as it was
    };

    Sorted sort(const QString& message);
    // "accounts.cedar.example" is "Cedar".
    QString siteName(const QString& url);
} // namespace Qafl::Paste

#endif // QAFL_PASTE_H
