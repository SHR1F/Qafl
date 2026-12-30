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

package app.qafl.ui.theme

import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.material3.ColorScheme
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.darkColorScheme
import androidx.compose.material3.lightColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.Immutable
import androidx.compose.runtime.remember
import androidx.compose.runtime.staticCompositionLocalOf
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.platform.LocalContext

/**
 * Identity C tokens for the phone (MOBILE.md §3.1, DESIGN.md §18): warm sand (light) and
 * night teal (dark). Every value here is the table in MOBILE.md §3.1, unchanged.
 * `ContrastTest` checks every text and UI pair against WCAG 2.1 with the formula of
 * `docs/design/contrast_check.py`.
 */
@Immutable
data class QaflColors(
    val isDark: Boolean,
    /** Background of every screen. */
    val screen: Color,
    /** Grouped lists, search, chips, bottom bar. */
    val card: Color,
    /** Bottom sheets: the screen's own colour, so the groups on them read the same. */
    val sheet: Color,
    /** The bottom bar: the screen's own colour, no line above it. */
    val container: Color,
    /** Search pills and segmented tracks (a filled field on the screen background). */
    val field: Color,
    /** Card borders and dividers. */
    val hairline: Color,
    /** The sheet grabber and stronger lines. */
    val strong: Color,
    /** Borders of fields you type into (≥ 3:1). */
    val inputBorder: Color,
    val text: Color,
    val textSecondary: Color,
    /** Primary button, Fill, the + button. */
    val accent: Color,
    /** Text and icons on [accent]. */
    val onAccent: Color,
    /** Active tab pill, best match, reassurance notes. */
    val tint: Color,
    /** Text and icons on [tint]; also row copy icons and the active tab label. */
    val tintText: Color,
    /** "Needs attention" card, a code about to change. */
    val attention: Color,
    val attentionText: Color,
    /** The small amber lamp on a tab: a count of things to look at. */
    val lamp: Color,
    val onLamp: Color,
    val danger: Color,
    /** Text and icons on [danger]. */
    val onDanger: Color,
    /** Disabled button/control fill. */
    val disabledContainer: Color,
    /** Disabled button/control text and icons. */
    val disabledContent: Color,
    /** Favorite stars only. */
    val brass: Color,
    /** The inverted toast. */
    val toast: Color,
    val toastText: Color,
    /** Secondary detail line inside the toast. */
    val toastDetail: Color,
    /** Camera scanner backdrop and overlay inks (always dark so the viewfinder reads cleanly). */
    val cameraBackdrop: Color,
    val onCamera: Color,
    val onCameraSecondary: Color,
    val cameraFrame: Color,
    /** High-contrast QR plate (always dark modules on white so cameras can scan in both themes). */
    val qrBackground: Color,
    val qrModule: Color,
    /** The mashrabiya lattice. */
    val lattice: Color,
    /** Soft shadow of the + button and the toast. */
    val shadow: Color,
    /** The scrim behind sheets. */
    val scrim: Color,
)

/**
 * The locked door and everything that is part of the lock: Unlock, the first screen, the closed
 * logo (DESIGN.md §18). The brand's own colours, so they ignore the chosen accent.
 */
@Immutable
data class DoorColors(
    val surface: Color,
    /** The bolt across the door, and buttons and chips on it. */
    val raised: Color,
    /** The logo's own tile, which the door becomes when it opens. */
    val tile: Color,
    val text: Color,
    /** Quieter words on the door. */
    val soft: Color,
    /** The bolt of the closed logo; also the one bright button on the door. */
    val bolt: Color,
    val onBolt: Color,
    /** The two dots of the ق, and the ring around the field you type in. */
    val pin: Color,
    /** The password field: the same cream paper in both themes. */
    val field: Color,
    val fieldText: Color,
    val fieldHint: Color,
    /** The open arrow inside the field. */
    val go: Color,
    val onGo: Color,
    val error: Color,
    val errorRing: Color,
)

private val lightDoor = DoorColors(
    surface = Color(0xFF0A4A40),
    raised = Color(0xFF12604F),
    tile = Color(0xFF0B7F63),
    text = Color.White,
    soft = Color(0xFFD5F2E7),
    bolt = Color(0xFF5FE0BD),
    onBolt = Color(0xFF04261C),
    pin = Color(0xFF7CF0D0),
    field = Color(0xFFFFFDF9),
    fieldText = Color(0xFF1F1B16),
    fieldHint = Color(0xFF5E574D),
    go = Color(0xFF007866),
    onGo = Color.White,
    error = Color(0xFFFFC6BE),
    errorRing = Color(0xFFFF9C8F),
)
private val darkDoor = lightDoor.copy(surface = Color(0xFF0B3D35), raised = Color(0xFF14564A))

fun doorColors(dark: Boolean): DoorColors = if (dark) darkDoor else lightDoor

/** One of the six curated desktop accents (DESIGN.md §16). */
enum class QaflAccent { Teal, Blue, Indigo, Violet, Berry, Graphite }

private data class AccentSet(val accent: Color, val onAccent: Color, val tint: Color, val tintText: Color, val lattice: Color)

private fun accentSet(accent: QaflAccent, dark: Boolean): AccentSet =
    if (!dark) {
        when (accent) {
            QaflAccent.Teal -> AccentSet(Color(0xFF007866), Color.White, Color(0xFFDDF1E9), Color(0xFF0A5C4E), Color(0x21007866))
            QaflAccent.Blue -> AccentSet(Color(0xFF1F63C4), Color.White, Color(0xFFE3EEFB), Color(0xFF174C99), Color(0x211F63C4))
            QaflAccent.Indigo -> AccentSet(Color(0xFF4B4FC4), Color.White, Color(0xFFE8E8F8), Color(0xFF3A3D9C), Color(0x214B4FC4))
            QaflAccent.Violet -> AccentSet(Color(0xFF7442BD), Color.White, Color(0xFFEFE6F8), Color(0xFF5A3394), Color(0x217442BD))
            QaflAccent.Berry -> AccentSet(Color(0xFFA8336F), Color.White, Color(0xFFF8E4EE), Color(0xFF842857), Color(0x21A8336F))
            QaflAccent.Graphite -> AccentSet(Color(0xFF4A535B), Color.White, Color(0xFFE6E9EB), Color(0xFF383F45), Color(0x214A535B))
        }
    } else {
        when (accent) {
            QaflAccent.Teal -> AccentSet(Color(0xFF2CC9A0), Color(0xFF04261C), Color(0xFF16382F), Color(0xFFA7F0D6), Color(0x292CC9A0))
            QaflAccent.Blue -> AccentSet(Color(0xFF7AABF2), Color(0xFF08203F), Color(0xFF1A2E47), Color(0xFFC2DBFB), Color(0x297AABF2))
            QaflAccent.Indigo -> AccentSet(Color(0xFFA3A6F7), Color(0xFF16184A), Color(0xFF25284A), Color(0xFFD6D7FC), Color(0x29A3A6F7))
            QaflAccent.Violet -> AccentSet(Color(0xFFC39DF2), Color(0xFF2A1446), Color(0xFF2F2542), Color(0xFFE3D2FA), Color(0x29C39DF2))
            QaflAccent.Berry -> AccentSet(Color(0xFFF294C7), Color(0xFF45102E), Color(0xFF3D2232), Color(0xFFFAD0E6), Color(0x29F294C7))
            QaflAccent.Graphite -> AccentSet(Color(0xFFB9C1C8), Color(0xFF1B2126), Color(0xFF283034), Color(0xFFDDE2E6), Color(0x29B9C1C8))
        }
    }

/** The token set for a theme and accent. */
fun qaflColors(dark: Boolean, accent: QaflAccent = QaflAccent.Teal): QaflColors {
    val a = accentSet(accent, dark)
    return if (!dark) {
        QaflColors(
            isDark = false,
            screen = Color(0xFFF7F4EE),
            card = Color(0xFFFFFDF9),
            sheet = Color(0xFFF7F4EE),
            container = Color(0xFFF7F4EE),
            field = Color(0xFFEFE9DF),
            hairline = Color(0xFFE8E1D5),
            strong = Color(0xFFD3C8B6),
            inputBorder = Color(0xFF857B6C),
            text = Color(0xFF1F1B16),
            textSecondary = Color(0xFF5E574D),
            accent = a.accent,
            onAccent = a.onAccent,
            tint = a.tint,
            tintText = a.tintText,
            attention = Color(0xFFFBEFD3),
            attentionText = Color(0xFF7A4B00),
            lamp = Color(0xFFFFC94D),
            onLamp = Color(0xFF3A2800),
            danger = Color(0xFFA6261C),
            onDanger = Color.White,
            disabledContainer = Color(0xFFEFE9DF),
            disabledContent = Color(0xFF857B6C),
            brass = Color(0xFF8A6A28),
            toast = Color(0xFF1F1B16),
            toastText = Color(0xFFF7F4EE),
            toastDetail = Color(0xB8F7F4EE),
            cameraBackdrop = Color(0xFF0B0F0E),
            onCamera = Color.White,
            onCameraSecondary = Color(0xBFFFFFFF),
            cameraFrame = Color(0x2EFFFFFF),
            qrBackground = Color.White,
            qrModule = Color(0xFF1F1B16),
            lattice = a.lattice,
            shadow = Color(0x291F1B16),
            scrim = Color(0x73090D12),
        )
    } else {
        QaflColors(
            isDark = true,
            screen = Color(0xFF0D1919),
            card = Color(0xFF122121),
            sheet = Color(0xFF0D1919),
            container = Color(0xFF0D1919),
            field = Color(0xFF1E3333),
            hairline = Color(0xFF223737),
            strong = Color(0xFF2E4545),
            inputBorder = Color(0xFF6F837F),
            text = Color(0xFFE6EEEC),
            textSecondary = Color(0xFF9DB1AD),
            accent = a.accent,
            onAccent = a.onAccent,
            tint = a.tint,
            tintText = a.tintText,
            attention = Color(0xFF33290F),
            attentionText = Color(0xFFF2C14E),
            lamp = Color(0xFFFFC94D),
            onLamp = Color(0xFF3A2800),
            danger = Color(0xFFF6A29A),
            onDanger = Color(0xFF0D1919),
            disabledContainer = Color(0xFF1E3333),
            disabledContent = Color(0xFF6F837F),
            brass = Color(0xFFCDB27A),
            toast = Color(0xFFE6EEEC),
            toastText = Color(0xFF0D1919),
            toastDetail = Color(0xB80D1919),
            cameraBackdrop = Color(0xFF0B0F0E),
            onCamera = Color.White,
            onCameraSecondary = Color(0xBFFFFFFF),
            cameraFrame = Color(0x2EFFFFFF),
            qrBackground = Color.White,
            qrModule = Color(0xFF1F1B16),
            lattice = a.lattice,
            shadow = Color(0x73000000),
            scrim = Color(0x8C000000),
        )
    }
}

/** The tile palette, the same eight pairs as on the desktop (DESIGN.md §18, MOBILE.md §3.3). */
@Immutable
data class TileColors(val background: Color, val letter: Color)

private val lightTiles = listOf(
    TileColors(Color(0xFFCBE6EE), Color(0xFF0F5566)), // lagoon
    TileColors(Color(0xFFD8E8F9), Color(0xFF194D7F)), // blue
    TileColors(Color(0xFFE0E5FB), Color(0xFF393E88)), // indigo
    TileColors(Color(0xFFEEE5FA), Color(0xFF5B3A8A)), // violet
    TileColors(Color(0xFFF8E3EF), Color(0xFF822F63)), // pink
    TileColors(Color(0xFFFADCD8), Color(0xFF8A2E28)), // red
    TileColors(Color(0xFFFCDFC6), Color(0xFF7A3D0C)), // orange
    TileColors(Color(0xFFDCEFD6), Color(0xFF2F5A26)), // green
)

private val darkTiles = listOf(
    TileColors(Color(0xFF1D4A5A), Color(0xFFB9E6F5)),
    TileColors(Color(0xFF1F3B55), Color(0xFFB2D9FD)),
    TileColors(Color(0xFF2B3153), Color(0xFFC6CEFF)),
    TileColors(Color(0xFF382D52), Color(0xFFDCC8FF)),
    TileColors(Color(0xFF492D41), Color(0xFFF4BCD9)),
    TileColors(Color(0xFF4A2A2A), Color(0xFFF6B8B2)),
    TileColors(Color(0xFF493521), Color(0xFFF5D0A3)),
    TileColors(Color(0xFF2F4526), Color(0xFFC9E6BD)),
)

/** Tile colours for hue 0-7 (the Rust core picks the hue as the desktop does). */
fun tileColors(hue: Int, dark: Boolean): TileColors = (if (dark) darkTiles else lightTiles)[Math.floorMod(hue, 8)]

/** Every tile pair, for the contrast test. */
fun allTileColors(dark: Boolean): List<TileColors> = if (dark) darkTiles else lightTiles

val LocalQaflColors = staticCompositionLocalOf { qaflColors(dark = false) }

/** Theme setting: Match system is the default (MOBILE.md §3.1). */
enum class ThemeMode { System, Light, Dark }

private fun materialScheme(c: QaflColors): ColorScheme {
    val base = if (c.isDark) darkColorScheme() else lightColorScheme()
    return base.copy(
        primary = c.accent,
        onPrimary = c.onAccent,
        primaryContainer = c.tint,
        onPrimaryContainer = c.tintText,
        secondary = c.tintText,
        onSecondary = c.screen,
        secondaryContainer = c.tint,
        onSecondaryContainer = c.tintText,
        background = c.screen,
        onBackground = c.text,
        surface = c.card,
        onSurface = c.text,
        surfaceVariant = c.card,
        onSurfaceVariant = c.textSecondary,
        surfaceContainer = c.container,
        surfaceContainerLow = c.card,
        surfaceContainerHigh = c.field,
        surfaceContainerHighest = c.sheet,
        outline = c.inputBorder,
        outlineVariant = c.hairline,
        error = c.danger,
        onError = c.onDanger,
        scrim = c.scrim,
        inverseSurface = c.toast,
        inverseOnSurface = c.toastText,
    )
}

/**
 * Qafl's theme: identity C colours mapped into Material 3 (no dynamic colour, MOBILE.md §3.1)
 * and Qafl's own fonts (§3.2).
 */
@Composable
fun QaflTheme(
    mode: ThemeMode = ThemeMode.System,
    accent: QaflAccent = QaflAccent.Teal,
    content: @Composable () -> Unit,
) {
    val dark = when (mode) {
        ThemeMode.System -> isSystemInDarkTheme()
        ThemeMode.Light -> false
        ThemeMode.Dark -> true
    }
    val colors = remember(dark, accent) { qaflColors(dark, accent) }
    val colorScheme = remember(colors) { materialScheme(colors) }
    val base = LocalContext.current
    val configuration = LocalConfiguration.current
    val context = remember(base, configuration.locales) { if (base is LatinDigitsContext) base else LatinDigitsContext(base) }
    val reducedMotion = remember(base) { isReducedMotion(base) }
    val arabic = configuration.locales[0]?.language == "ar"
    val type = QaflFonts.type(base.assets, arabicFirst = arabic)
    CompositionLocalProvider(
        LocalQaflColors provides colors,
        LocalQaflMetrics provides DefaultQaflMetrics,
        LocalReducedMotion provides reducedMotion,
        LocalContext provides context,
        LocalQaflType provides type,
    ) {
        MaterialTheme(
            colorScheme = colorScheme,
            typography = qaflMaterialTypography(),
            content = content,
        )
    }
}

/** Shorthand: `Qafl.colors`, `Qafl.type`, `Qafl.metrics`, `Qafl.reducedMotion`. */
object Qafl {
    val colors: QaflColors
        @Composable get() = LocalQaflColors.current
    val type: QaflType
        @Composable get() = qaflType()
    val door: DoorColors
        @Composable get() = doorColors(LocalQaflColors.current.isDark)
    val metrics: QaflMetrics
        @Composable get() = LocalQaflMetrics.current
    val reducedMotion: Boolean
        @Composable get() = LocalReducedMotion.current
}
