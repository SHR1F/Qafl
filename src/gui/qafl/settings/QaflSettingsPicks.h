/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef QAFL_SETTINGSPICKS_H
#define QAFL_SETTINGSPICKS_H

#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>

#include <functional>

class QAbstractButton;
class QCheckBox;
class QComboBox;
class QSpinBox;

// A choice in words that stands for controls of the hidden KeePassXC pages. Those controls stay in charge:
// they load and save the setting, and the choice only shows and changes them.
namespace Qafl::Picks
{
    // Item data: what a sentence shows for the chosen item, when it differs from the item's own text.
    constexpr int WordsRole = 0x0100 + 7;

    struct Numbers
    {
        QList<int> offers;
        std::function<QString(int)> words;
        // What the list calls "off", and how a sentence puts it.
        QString off;
        QString offInSentence;
        QString another;
        // Names and sizes of the units the small window for another number offers.
        QList<QPair<QString, int>> units;
    };

    void follow(QComboBox* pick, QCheckBox* check, const QString& on, const QString& off);
    void follow(QComboBox* pick, QComboBox* original);
    // One choice for a switch and its number. A stored number that is not on offer gets its own item.
    void follow(QComboBox* pick, QCheckBox* check, QSpinBox* spin, const Numbers& numbers);
    // One choice for a switch and the two ways it can work: off, the first way or the second.
    void follow(QComboBox* pick, QCheckBox* check, QAbstractButton* first, QAbstractButton* second);
    // One choice for a row of buttons of which one is always on.
    void follow(QComboBox* pick, const QList<QAbstractButton*>& buttons);

    // The names of the controls that a choice stands for.
    QStringList standsFor(const QComboBox* pick);

    // "15 minutes", "1 hour", "11 minutes 40 seconds".
    QString durationWords(int seconds);
    Numbers times(const QList<int>& offers, const QString& off, const QString& offInSentence);
} // namespace Qafl::Picks

#endif // QAFL_SETTINGSPICKS_H
