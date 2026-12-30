/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef QAFL_KEYROWS_H
#define QAFL_KEYROWS_H

#include "gui/qafl/settings/QaflSettingsPages.h"

#include <QObject>
#include <QPointer>
#include <QVector>

#include <functional>

class KeyComponentWidget;

namespace Qafl::VaultSettings
{
    // How long opening takes, in tenths of a second.
    QString openingTimeWords(int tenths);

    // What opens a vault, one row for each: the password, the key file and the hardware key. KeePassXC's own
    // forms do the work under the row that is being changed.
    class KeyRows final : public QObject
    {
    public:
        enum Kind
        {
            Password = 1,
            KeyFile = 2,
            HardwareKey = 4,
        };

        explicit KeyRows(QObject* parent);

        std::function<void()> changed;

        // `keys` is the page of KeePassXC that holds the forms.
        void addPassword(SettingsPages::Section& section, QWidget* keys);
        void addOthers(SettingsPages::Section& section, QWidget* keys);
        void refresh();
        int present() const; // the kinds the vault has now
        bool isAdding() const; // one of them is being filled in

    private:
        struct Row
        {
            QPointer<KeyComponentWidget> widget;
            QPointer<QWidget> row;
            bool set = false;
            bool open = false; // its form shows
        };

        void add(SettingsPages::Section& section,
                 KeyComponentWidget* widget,
                 const char* name,
                 const QString& title,
                 const QString& detail);
        void show(int index);

        QVector<Row> m_rows;
    };
} // namespace Qafl::VaultSettings

#endif // QAFL_KEYROWS_H
