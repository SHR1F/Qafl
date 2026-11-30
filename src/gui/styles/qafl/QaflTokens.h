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

#ifndef QAFL_TOKENS_H
#define QAFL_TOKENS_H

#include <QRgb>

#include <array>

namespace Qafl
{
    struct LetterTileColors
    {
        QRgb background;
        QRgb foreground;
    };

    // Qafl color tokens, named by role. MUST mirror docs/design/contrast_check.py,
    // which verifies every text/UI pair against WCAG 2.1 (DESIGN.md section 2).
    struct Tokens
    {
        QRgb bgWindow, bgSurface, bgSurfaceAlt, bgElevated, bgControl, bgControlHover, bgTooltip;
        QRgb borderSubtle, borderStrong, borderInput;
        QRgb textPrimary, textSecondary, textPlaceholder, textDisabled;
        QRgb accent, accentHover, accentOn, accentSubtle, accentSubtleText;
        QRgb accentSelected, chipBg;
        QRgb danger, warning, warningIcon, info;
        QRgb bannerDanger, bannerWarning, bannerInfo;
        QRgb healthCritical, healthBad, healthWeak, healthOk, healthExcellent;
        QRgb iconDisabled;
        // FNV-1a index order: teal, blue, indigo, violet, pink, red, orange, green.
        std::array<LetterTileColors, 8> letterTiles;
    };

    constexpr Tokens LightTokens{
        0xF6F7F7, 0xFFFFFF, 0xF9FAFA, 0xFFFFFF, 0xF0F2F3, 0xE7EAEC, 0xFFFFFF, // bg
        0xE4E7E9, 0xCDD2D6, 0x80898F,                                         // border
        0x1A1D1F, 0x596167, 0x687076, 0xB3B9BE,                               // text
        0x0B7F63, 0x096B54, 0xFFFFFF, 0xE3F3EE, 0x075A46,                     // accent
        0xC8E7DC, 0xD6EEE6,                                                   // selected row, tag chip
        0xC23434, 0x8F5B00, 0xB87500, 0x1F6FB2,                               // status
        0xFBEAEA, 0xFBF2DE, 0xE6F0F9,                                         // banners
        0xC23434, 0xD9822B, 0xD8B000, 0x4C9F70, 0x0B7F63,                     // password health
        0x9AA1A7, // disabled icons: darker than text.disabled so they look disabled, not missing
        {{{0xDBF1EB, 0x10594E},
          {0xDEECFA, 0x194D7F},
          {0xE5E9FC, 0x393E88},
          {0xEFE4FA, 0x593485},
          {0xF8E3EF, 0x822F63},
          {0xFAE5E4, 0x8A3736},
          {0xFAEAD8, 0x80460F},
          {0xE4F1E0, 0x345E2C}}},
    };

    // Dark. Accent B ("soft" #3FBF94) chosen 2026-11-27 over A ("bright" #2DD4A0).
    constexpr Tokens DarkTokens{
        0x151719, 0x1C1F21, 0x1F2224, 0x24282B, 0x262A2D, 0x2E3337, 0x2E3337,
        0x2A2F32, 0x3A4044, 0x6C747A,
        0xE7E9EA, 0x9CA4A9, 0x8A9297, 0x4F565B,
        0x3FBF94, 0x5CCFA8, 0x04261C, 0x173A31, 0xA7F0D6,
        0x173A31, 0x1B4438,
        0xF47C7C, 0xF2C14E, 0xF2C14E, 0x6CB2F0,
        0x3A1F20, 0x3B2A14, 0x1A2C3D,
        0xE56B6B, 0xE8A15A, 0xE8C833, 0x70B88F, 0x3FBF94, // health, ~20% lighter for dark
        0x4F565B, // disabled icons: same as text.disabled (already ~2.4:1 on bg.window)
        {{{0x1C3B36, 0xA6E7D6},
          {0x22384C, 0xB2D9FD},
          {0x2B3153, 0xC6CEFF},
          {0x3C2C4B, 0xE2C4F7},
          {0x492D41, 0xF4BCD9},
          {0x4B302F, 0xF5C1BE},
          {0x493521, 0xF5D0A3},
          {0x303E29, 0xC9E6BD}}},
    };
} // namespace Qafl

#endif // QAFL_TOKENS_H
