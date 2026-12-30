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

    struct AccentTokens
    {
        QRgb accent;
        QRgb accentHover;
        QRgb accentOn;
        QRgb accentSubtle;
        QRgb accentSubtleText;
        QRgb accentSelected;
        QRgb chipBg;
    };

    // Index order matches Qafl::Settings::Accent: Teal, Blue, Indigo, Slate.
    // All 16 combinations ({Warm Light, Cool Light, Night Dark, Cool Dark} x 4 accents)
    // are verified by docs/design/contrast_check.py against WCAG 2.1 AA and CIE76 separation.
    constexpr std::array<AccentTokens, 4> LightAccentPresets{{
        {0x007866, 0x00695A, 0xFFFFFF, 0xDDF1E9, 0x0A5C4E, 0xCDE9DE, 0xD6EEE6}, // Teal (default)
        {0x1B5EB8, 0x154D99, 0xFFFFFF, 0xEFF6FE, 0x124385, 0xCDE2FB, 0xD6E8FC}, // Blue
        {0x4A46B8, 0x3C389C, 0xFFFFFF, 0xF4F3FE, 0x36328E, 0xDCDCF9, 0xE0DFF9}, // Indigo
        {0x435361, 0x34424E, 0xFFFFFF, 0xE4E9ED, 0x2C3843, 0xD8E0E6, 0xDEE4E9}, // Slate
    }};

    constexpr std::array<AccentTokens, 4> DarkAccentPresets{{
        {0x2CC9A0, 0x49D8B2, 0x04261C, 0x16382F, 0xA7F0D6, 0x174337, 0x1B4438}, // Teal (default)
        {0x6BB0FF, 0x8CC3FF, 0x081E38, 0x122642, 0xBFE0FF, 0x1C3B5E, 0x1A3757}, // Blue
        {0x9B96FF, 0xB3AFFF, 0x141142, 0x262352, 0xD5D3FF, 0x302C66, 0x2B285C}, // Indigo
        {0x9EB3C4, 0xB6C8D6, 0x121B22, 0x24313B, 0xD2E0EB, 0x2D3D4A, 0x293844}, // Slate
    }};

    // Qafl color tokens, named by role. MUST mirror docs/design/contrast_check.py,
    // which verifies every text/UI pair against WCAG 2.1 (DESIGN.md section 2).
    struct Tokens
    {
        QRgb bgWindow, bgShell, bgSurface, bgSurfaceAlt, bgSurface2, bgElevated, bgControl, bgControlHover, bgTooltip;
        QRgb borderSubtle, borderStrong, borderInput;
        QRgb textPrimary, textSecondary, textSelectedSecondary, textPlaceholder, textDisabled;
        QRgb accent, accentHover, accentOn, accentSubtle, accentSubtleText;
        QRgb accentSelected, chipBg;
        QRgb danger, warning, warningIcon, info;
        QRgb bannerDanger, bannerWarning, bannerInfo;
        QRgb success, bannerSuccess;
        QRgb successText;
        QRgb healthCritical, healthBad, healthWeak, healthOk, healthExcellent;
        QRgb iconDisabled;
        QRgb favoriteStar, brass;
        QRgb pwLetter, pwDigit, pwSymbol;
        QRgb logoPlate, logoPlateBorder;
        // FNV-1a index order: lagoon, blue, indigo, violet, pink, red, orange, green.
        std::array<LetterTileColors, 8> letterTiles;
    };

    constexpr Tokens CoolLightTokens{
        0xF6F7F7, 0xF9FAFA, 0xFFFFFF, 0xF9FAFA, 0xF9FAFA, 0xFFFFFF, 0xF0F2F3, 0xE7EAEC, 0xFFFFFF, // bg
        0xE4E7E9, 0xCDD2D6, 0x80898F,                                         // border
        0x1A1D1F, 0x596167, 0x596167, 0x687076, 0xB3B9BE,                     // text
        0x007866, 0x00695A, 0xFFFFFF, 0xDDF3EC, 0x0A5C4E,                     // accent
        0xC6E6DA, 0xD6EEE6,                                                   // selected row, tag chip
        0xC23434, 0x8F5B00, 0xB87500, 0x1F6FB2,                               // status
        0xFBEAEA, 0xFBF2DE, 0xE6F0F9,                                         // banners
        0x007866, 0xE3F3EE,                                                   // success and its banner
        0x0A5C4E,                                                             // success text on its tint
        0xC23434, 0xD9822B, 0xD8B000, 0x4C9F70, 0x007866,                     // password health
        0x9AA1A7, // disabled icons: darker than text.disabled so they look disabled, not missing
        0x007866, 0x8A6A28, // favorite and crest
        0x1B1814, 0x0E5FA8, 0xA8336F, // password syntax
        0xFFFFFF, 0xDFD8CC, // logo plate and border
        {{{0xCBE6EE, 0x0F5566},
          {0xD8E8F9, 0x194D7F},
          {0xE0E5FB, 0x393E88},
          {0xEEE5FA, 0x5B3A8A},
          {0xF8E3EF, 0x822F63},
          {0xFADCD8, 0x8A2E28},
          {0xFCDFC6, 0x7A3D0C},
          {0xDCEFD6, 0x2F5A26}}},
    };

    constexpr Tokens CoolDarkTokens{
        0x151719, 0x181A1C, 0x1C1F21, 0x1F2224, 0x1F2224, 0x24282B, 0x262A2D, 0x2E3337, 0x2E3337, // bg
        0x2A2F32, 0x3A4044, 0x6C747A,
        0xE7E9EA, 0x9CA4A9, 0xB3BBC0, 0x8A9297, 0x4F565B,
        0x2CC9A0, 0x49D8B2, 0x04261C, 0x16382F, 0xA7F0D6,
        0x1D4A3E, 0x1B4438,
        0xF47C7C, 0xF2C14E, 0xF2C14E, 0x6CB2F0,
        0x3A1F20, 0x3B2A14, 0x1A2C3D,
        0x2CC9A0, 0x173A31, // success and its banner
        0x2CC9A0, // success text on its tint
        0xE56B6B, 0xE8A15A, 0xE8C833, 0x70B88F, 0x2CC9A0, // health, ~20% lighter for dark
        0x4F565B, // disabled icons: same as text.disabled (already ~2.4:1 on bg.window)
        0x2CC9A0, 0xCDB27A, // favorite and crest
        0xECF3F1, 0x8EC5FF, 0xF4A6CC, // password syntax
        0xF7F5F0, 0x2A3E3E, // logo plate and border
        {{{0x1D4A5A, 0xB9E6F5},
          {0x22384C, 0xB2D9FD},
          {0x2B3153, 0xC6CEFF},
          {0x3C2C4B, 0xE2C4F7},
          {0x492D41, 0xF4BCD9},
          {0x4B302F, 0xF5C1BE},
          {0x493521, 0xF5D0A3},
          {0x303E29, 0xC9E6BD}}},
    };

    constexpr Tokens WarmLightTokens = [] {
        auto t = CoolLightTokens;
        t.bgWindow = 0xF7F4EE;
        t.bgShell = 0xF8F5EE;
        t.bgSurface = 0xFFFDF9;
        t.bgSurfaceAlt = 0xF5F1E9; // grouped rows on a surface
        t.bgSurface2 = t.bgSurfaceAlt;
        t.bgElevated = 0xFFFDF9;
        t.bgControl = 0xEFE9DF;
        t.bgControlHover = 0xE6DED1;
        t.borderSubtle = 0xE8E1D5;
        t.borderStrong = 0xD3C8B6;
        t.borderInput = 0x857B6C;
        t.textPrimary = 0x1F1B16;
        t.textSecondary = 0x5E574D;
        t.textSelectedSecondary = t.textSecondary;
        t.textPlaceholder = 0x6B6357;
        t.accent = 0x007866;
        t.accentHover = 0x00695A;
        t.accentSubtle = 0xDDF1E9;
        t.accentSelected = 0xCDE9DE;
        t.danger = 0xA6261C;
        t.bannerDanger = 0xFBE4E1;
        t.warning = 0x7A4B00;
        t.bannerWarning = 0xFBEFD3;
        t.warningIcon = 0xA86C00;
        t.brass = 0x8A6A28;
        t.favoriteStar = t.brass;
        t.letterTiles[5].background = 0xFADAD6;
        return t;
    }();

    constexpr Tokens NightDarkTokens = [] {
        auto t = CoolDarkTokens;
        t.bgWindow = 0x0D1919;
        t.bgShell = 0x0F1C1C;
        t.bgSurface = 0x122121;
        t.bgSurfaceAlt = 0x182A2A; // grouped rows on a surface
        t.bgSurface2 = t.bgSurfaceAlt;
        t.bgElevated = 0x182A2A;
        t.bgControl = 0x1E3333;
        t.bgControlHover = 0x284141;
        t.bgTooltip = t.bgElevated;
        t.borderSubtle = 0x223737;
        t.borderStrong = 0x2E4545;
        t.borderInput = 0x6F837F;
        t.textPrimary = 0xE6EEEC;
        t.textSecondary = 0x9DB1AD;
        t.textSelectedSecondary = 0xB4C7C3;
        t.textPlaceholder = 0x8FA39F;
        t.accent = 0x2CC9A0;
        t.accentHover = 0x49D8B2;
        t.accentOn = 0x04261C;
        t.accentSubtle = 0x16382F;
        t.accentSelected = 0x174337;
        t.danger = 0xF6A29A;
        t.bannerDanger = 0x3A1D1B;
        t.warning = 0xF2C14E;
        t.bannerWarning = 0x33290F;
        t.warningIcon = t.warning;
        t.info = 0x6CB7F5;
        t.brass = 0xCDB27A;
        t.favoriteStar = t.brass;
        t.letterTiles[1] = {0x1F3B55, 0xB2D9FD};
        t.letterTiles[3] = {0x382D52, 0xDCC8FF};
        t.letterTiles[5] = {0x4A2A2A, 0xF6B8B2};
        t.letterTiles[7] = {0x2F4526, 0xC9E6BD};
        return t;
    }();

    constexpr Tokens HighContrastLightTokens{
        0xF7F6F2, 0xF7F8F6, 0xFFFFFF, 0xF4F6F5, 0xF4F6F5, 0xFFFFFF, 0xF1F3F2, 0xE5EBE8, 0xFFFFFF, // surfaces
        0x5E6863, 0x4E5853, 0x505E59, // borders
        0x101613, 0x26372F, 0x26372F, 0x35433D, 0x3B4842, // text
        0x00564A, 0x00473C, 0xFFFFFF, 0xEEF8F4, 0x00473C, // accent
        0xD6EEE5, 0xE0F2EC, // selection and tag chip
        0x891B24, 0x634100, 0x634100, 0x164B7A, // status
        0xFFF1F1, 0xFFF6DF, 0xEDF6FF, // banner surfaces
        0x0C542F, 0xE9F7EF, // success and its banner
        0x0C542F, // success text
        0x891B24, 0x78300B, 0x634100, 0x2C5336, 0x0C542F, // password health
        0x3B4842, // disabled icons
        0x5A3F10, 0x5A3F10, // favorite and crest
        0x101613, 0x00564A, 0x78300B, // password syntax
        0xFFFFFF, 0x4E5853, // logo plate and border
        {{{0xB8E0EE, 0x153348},
          {0xBCCFED, 0x1B2E51},
          {0xC8C9F0, 0x2F2856},
          {0xDDC9EF, 0x422653},
          {0xEDC4DD, 0x4C2540},
          {0xF4C8C5, 0x502424},
          {0xEDCBAD, 0x4C2C17},
          {0xCADDB2, 0x293C1B}}},
    };

    constexpr Tokens HighContrastDarkTokens{
        0x080D0C, 0x0C1210, 0x101715, 0x15201D, 0x15201D, 0x182420, 0x1C2A26, 0x23332D, 0x182420, // surfaces
        0xA1ADA8, 0xB8C6C0, 0xAFBFB8, // borders
        0xF7FFFB, 0xD1DED8, 0xD1DED8, 0xC3D3CC, 0xBDCFC6, // text
        0x81E8D1, 0xA0F2DF, 0x081613, 0x132E27, 0xA0F2DF, // accent
        0x15392F, 0x15332C, // selection and tag chip
        0xFFACAF, 0xFFDC85, 0xFFDC85, 0xA3D4FF, // status
        0x371D20, 0x312515, 0x152B3B, // banner surfaces
        0xA2EDBD, 0x173424, // success and its banner
        0xA2EDBD, // success text
        0xFFACAF, 0xFFC1A0, 0xFFDC85, 0xC3E998, 0xA2EDBD, // password health
        0xBDCFC6, // disabled icons
        0xF2D593, 0xF2D593, // favorite and crest
        0xF7FFFB, 0xA0F2DF, 0xFFDC85, // password syntax
        0xFFFFFF, 0x39443F, // logo plate and border
        {{{0x133946, 0xE0F7FF},
          {0x1E3455, 0xE2EDFF},
          {0x2C3059, 0xE7E7FF},
          {0x392B53, 0xF4E6FF},
          {0x48283D, 0xFFE6F5},
          {0x482A29, 0xFFE9E6},
          {0x432E1D, 0xFFF0DE},
          {0x293A20, 0xEFFFE0}}},
    };

    // The brand itself: the logo, the door (unlock, first run), the island and the Safety pins.
    // These do not follow the accent someone picks, and only the door gets darker in a dark theme.
    struct BrandTokens
    {
        QRgb tile; // the open logo
        QRgb pin; // its two dots
        QRgb door, doorRaised, doorText; // the locked logo, and every surface that is part of the lock
        QRgb bolt; // closed over the dots; also the one bright colour on a door surface
        QRgb boltText; // words on it
        QRgb lamp; // a pin that is still up
        QRgb doorError; // words about a mistake, on the door
    };

    inline constexpr BrandTokens brandTokens(bool dark)
    {
        return dark ? BrandTokens{0x0B7F63, 0x7CF0D0, 0x0B3D35, 0x14564A, 0xD5F2E7, 0x5FE0BD, 0x04261C, 0xFFC94D, 0xFFC6BE}
                    : BrandTokens{0x0B7F63, 0x7CF0D0, 0x0A4A40, 0x12604F, 0xD5F2E7, 0x5FE0BD, 0x04261C, 0xFFC94D, 0xFFC6BE};
    }

    // Stylized payment card surface tokens (used by QaflTypeCards_p.h).
    struct PaymentCardTokens
    {
        QRgb gradStart;
        QRgb gradMid;
        QRgb gradEnd;
        QRgb glow;
        int glowAlpha;
        QRgb border;
        int borderAlpha;
        QRgb chipStart;
        QRgb chipEnd;
        QRgb chipLine;
        QRgb inkPrimary;
        QRgb inkMuted;
        int inkMutedAlpha;
    };

    inline constexpr PaymentCardTokens paymentCardTokens(bool dark, bool highContrast)
    {
        if (highContrast) {
            return {0x0B2420, 0x0D1E1E, 0x132624, 0x3FBF94, 46, 0x3FBF94, 255,
                    0xE7CE94, 0xB5924A, 0x5C4416, 0xF7FFFB, 0xD8EFEA, 255};
        }
        if (dark) {
            return {0x0D352E, 0x102629, 0x1E2E2B, 0x2CC9A0, 56, 0x2CC9A0, 68,
                    0xE7CE94, 0xB5924A, 0x5C4416, 0xF7FFFB, 0xD6ECE7, 190};
        }
        return {0x0A594C, 0x0D3A35, 0x162B2B, 0x3FBF94, 46, 0x2CC9A0, 68,
                0xE7CE94, 0xB5924A, 0x5C4416, 0xF7FFFB, 0xD6ECE7, 190};
    }
} // namespace Qafl

#endif // QAFL_TOKENS_H
