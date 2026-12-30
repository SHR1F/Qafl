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

#ifndef QAFLTYPE_H
#define QAFLTYPE_H

#include <QFont>
#include <QTextCharFormat>

class QLabel;
class QWidget;

namespace Qafl::Type
{
    void ensureBundledFontsLoaded();
    void applyApplicationFont(QFont& font);

    QFont caption();
    QFont captionStrong();
    QFont body();
    QFont bodyStrong();
    QFont bodyMedium();
    QFont subtitle();
    QFont title();
    QFont display();
    QFont mono();

    QFont listTitle();
    QFont listTitleSelected();
    QFont listSecondary();
    QFont listSection();
    QFont controlLabel();
    QFont controlLabelRegular();
    QFont detailTitle();
    QFont fieldLabel();
    QFont fieldValue();
    QFont noteText();
    QFont fieldValueMono();
    QFont verificationCode();
    QFont metaText();
    QFont sidebarLabel();
    QFont sidebarLabelStrong();
    QFont pageTitle();
    QFont vaultName();
    QFont sectionHeading();
    QFont sentence(); // a setting said in words, and the choices inside it
    QFont sentencePick();
    QFont searchText(); // the one line that Quick Access is about
    QFont badge();
    QFont keycap();
    QFont keycapMono();
    QFont tileLetters(); // for letter tiles: turned into a shape and scaled, never drawn as text
    QFont largeTypeChar();
    QFont largeTypeIndex();

    // Letters inside a line that are the ones someone typed.
    QTextCharFormat matched(const QColor& color);

    using Style = QFont (*)();
    void apply(QWidget* widget, Style style);
    void applyMono(QWidget* widget);

    // Starts a line of the app's own words where its language starts, also when every letter in it is Latin.
    // Left alone, a label goes by its text: "Windows Hello" would sit at the far end of an Arabic page.
    void startWithLanguage(QLabel* label, Qt::Alignment vertical = Qt::AlignVCenter);
} // namespace Qafl::Type

#endif // QAFLTYPE_H
