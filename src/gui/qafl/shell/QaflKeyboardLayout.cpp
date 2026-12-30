/*
 *  Copyright (C) 2026 Qafl contributors
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 2 or (at your option)
 *  version 3 of the License.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "gui/qafl/shell/QaflKeyboardLayout.h"

#include <QHash>

#include <algorithm>
#include <iterator>

namespace Qafl
{
    namespace
    {
        // Windows' Arabic (101) next to US English, key by key. B is not here: it writes two letters.
        constexpr QStringView Latin = u"qwertyuiop[]asdfghjkl;'zxcvnm,./`";
        constexpr QStringView Arabic = u"ضصثقفغعهخحجدشسيبلاتنمكطئءؤرىةوزظذ";
        static_assert(Latin.size() == 33);
        static_assert(Latin.size() == Arabic.size());

        // What the same Arabic keys write with Shift: a capital letter typed on the wrong layout. T and G write
        // two letters each (below), so they hold a sign that nobody types.
        constexpr QStringView ShiftedLatin = u"qwertyuiopasdfghjklzxcvnm";
        constexpr QStringView ShiftedArabic = u"\u064E\u064B\u064F\u064C\uE000\u0625\u2018\u00F7\u00D7\u061B"
                                              u"\u0650\u064D][\uE000\u0623\u0640\u060C/~\u0652}{\u0622\u2019";
        static_assert(ShiftedLatin.size() == ShiftedArabic.size());

        // Keys that write two letters, longest reading first.
        struct Pair
        {
            QStringView letters;
            char16_t key;
        };
        constexpr Pair Pairs[] = {{u"لا", u'b'}, {u"لأ", u'g'}, {u"لإ", u't'}, {u"لآ", u'b'}};

        const QHash<QChar, QChar>& toLatin()
        {
            static const auto table = [] {
                QHash<QChar, QChar> keys;
                for (qsizetype i = 0; i < ShiftedLatin.size(); ++i) {
                    keys.insert(ShiftedArabic.at(i), ShiftedLatin.at(i));
                }
                for (qsizetype i = 0; i < Latin.size(); ++i) {
                    keys.insert(Arabic.at(i), Latin.at(i));
                }
                return keys;
            }();
            return table;
        }

        const QHash<QChar, QString>& toArabic()
        {
            static const auto table = [] {
                QHash<QChar, QString> keys{{QLatin1Char('b'), QStringLiteral("لا")}};
                for (qsizetype i = 0; i < Latin.size(); ++i) {
                    keys.insert(Latin.at(i), Arabic.at(i));
                }
                return keys;
            }();
            return table;
        }

        QString readAsLatin(const QString& typed, bool pairs)
        {
            QString out;
            out.reserve(typed.size());
            for (qsizetype i = 0; i < typed.size(); ++i) {
                if (pairs) {
                    const auto rest = QStringView(typed).mid(i, 2);
                    const auto* pair = std::find_if(
                        std::begin(Pairs), std::end(Pairs), [rest](const Pair& one) { return rest == one.letters; });
                    if (pair != std::end(Pairs)) {
                        out += QChar(pair->key);
                        ++i;
                        continue;
                    }
                }
                out += toLatin().value(typed.at(i), typed.at(i));
            }
            return out;
        }
    } // namespace

    QStringList otherLayout(const QString& typed)
    {
        const bool arabic = std::any_of(typed.cbegin(), typed.cend(), [](QChar one) {
            return one.script() == QChar::Script_Arabic && one.isLetter();
        });
        QStringList readings;
        if (arabic) {
            readings = {readAsLatin(typed, true), readAsLatin(typed, false)};
        } else {
            QString out;
            out.reserve(typed.size() + 4);
            for (const auto one : typed.toLower()) {
                const auto letter = toArabic().constFind(one);
                letter == toArabic().cend() ? out += one : out += *letter;
            }
            readings = {out};
        }
        readings.removeDuplicates();
        readings.removeAll(typed);
        return readings;
    }
} // namespace Qafl
