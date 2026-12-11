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

import android.content.res.AssetManager
import android.graphics.Typeface
import android.os.Build
import androidx.compose.material3.Typography
import androidx.compose.runtime.Composable
import androidx.compose.runtime.Immutable
import androidx.compose.runtime.remember
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.ExperimentalTextApi
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.Font
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.LineHeightStyle
import androidx.compose.ui.unit.sp

/**
 * IBM Plex, bundled unmodified (OFL 1.1) so Qafl looks the same on every phone (MOBILE.md §3.2).
 * The build copies the desktop's files from `share/fonts/qafl` into the app's assets.
 *
 * Text uses IBM Plex Sans with IBM Plex Sans Arabic as its fallback, so an Arabic title in an
 * English interface is still Plex; in Arabic the order is reversed. Android 9 has no custom
 * fallback chains, so there the whole interface uses Plex Sans Arabic, which includes Latin.
 */
object QaflFonts {
    private val weights = listOf(400 to "Regular", 500 to "Medium", 600 to "SemiBold")

    private fun platformFamily(assets: AssetManager, name: String): android.graphics.fonts.FontFamily? {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.Q) return null
        var builder: android.graphics.fonts.FontFamily.Builder? = null
        for ((weight, style) in weights) {
            val font = android.graphics.fonts.Font.Builder(assets, "fonts/$name-$style.ttf").setWeight(weight).build()
            builder = builder?.apply { addFont(font) } ?: android.graphics.fonts.FontFamily.Builder(font)
        }
        return builder?.build()
    }

    /** The interface family for the current script direction. */
    fun sans(assets: AssetManager, arabicFirst: Boolean): FontFamily {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
            val latin = platformFamily(assets, "IBMPlexSans")
            val arabic = platformFamily(assets, "IBMPlexSansArabic")
            if (latin != null && arabic != null) {
                val (first, second) = if (arabicFirst) arabic to latin else latin to arabic
                val typeface = Typeface.CustomFallbackBuilder(first)
                    .addCustomFallback(second)
                    .setSystemFallback("sans-serif")
                    .build()
                return FontFamily(typeface)
            }
        }
        return assetFamily(assets, "IBMPlexSansArabic")
    }

    /** Plex Mono for passwords and codes. */
    fun mono(assets: AssetManager): FontFamily = assetFamily(assets, "IBMPlexMono")

    @OptIn(ExperimentalTextApi::class)
    private fun assetFamily(assets: AssetManager, name: String): FontFamily = FontFamily(
        weights.map { (weight, style) -> Font(path = "fonts/$name-$style.ttf", assetManager = assets, weight = FontWeight(weight)) },
    )
}

/** The phone type scale (MOBILE.md §3.2). */
@Immutable
data class QaflType(
    /** 32/38, SemiBold: tab titles (Codes, Safety). */
    val largeTitle: TextStyle,
    /** 28/36, SemiBold: item name, vault name on Unlock. */
    val hero: TextStyle,
    /** 22/28, SemiBold: the vault name in the top bar. */
    val screenTitle: TextStyle,
    /** 18/24, SemiBold: sheet titles. */
    val sheetTitle: TextStyle,
    /** 16/24, Medium: list row titles, buttons. */
    val bodyStrong: TextStyle,
    /** 16/24, Regular: field values. */
    val body: TextStyle,
    /** 15/20, Regular: secondary lines on hero areas. */
    val subtitle: TextStyle,
    /** 13/18, SemiBold: section labels ("Recently used"). */
    val label: TextStyle,
    /** 13/18, Regular: field labels, usernames in lists, metadata. */
    val caption: TextStyle,
    /** 12/16, Medium: bottom bar labels. */
    val tab: TextStyle,
    /** 26/32, Plex Mono Medium: a code on the item page. */
    val code: TextStyle,
    /** 24/30, Plex Mono Medium: a code in the Codes tab. */
    val codeList: TextStyle,
    /** 18/24, +2.5: hidden password dots. */
    val secretDots: TextStyle,
    /** 18/26, Plex Mono: a revealed password. */
    val secret: TextStyle,
)

private val trim = LineHeightStyle(LineHeightStyle.Alignment.Center, LineHeightStyle.Trim.None)

fun qaflTypeFor(sans: FontFamily, mono: FontFamily): QaflType {
    fun s(size: Int, line: Int, weight: FontWeight, tracking: Double = 0.0, family: FontFamily = sans) = TextStyle(
        fontFamily = family,
        fontSize = size.sp,
        lineHeight = line.sp,
        fontWeight = weight,
        letterSpacing = tracking.sp,
        lineHeightStyle = trim,
    )
    return QaflType(
        // No negative tracking: Android measures joined Arabic letters with it and then
        // breaks a short Arabic word (a title such as "قفل") across two lines.
        largeTitle = s(32, 38, FontWeight.SemiBold),
        hero = s(28, 36, FontWeight.SemiBold),
        screenTitle = s(22, 28, FontWeight.SemiBold),
        sheetTitle = s(18, 24, FontWeight.SemiBold),
        bodyStrong = s(16, 24, FontWeight.Medium),
        body = s(16, 24, FontWeight.Normal),
        subtitle = s(15, 20, FontWeight.Normal),
        label = s(13, 18, FontWeight.SemiBold, 0.1),
        caption = s(13, 18, FontWeight.Normal),
        tab = s(12, 16, FontWeight.Medium),
        code = s(26, 32, FontWeight.Medium, 1.0, mono),
        codeList = s(24, 30, FontWeight.Medium, 1.0, mono),
        secretDots = s(18, 24, FontWeight.Normal, 2.5),
        secret = s(18, 26, FontWeight.Normal, 0.5, mono),
    )
}

@Composable
fun qaflType(): QaflType {
    val assets = LocalContext.current.assets
    val arabic = LocalConfiguration.current.locales[0]?.language == "ar"
    return remember(assets, arabic) {
        qaflTypeFor(QaflFonts.sans(assets, arabicFirst = arabic), QaflFonts.mono(assets))
    }
}

@Composable
fun qaflMaterialTypography(): Typography {
    val t = qaflType()
    val base = Typography()
    return remember(t) {
        Typography(
            displayLarge = base.displayLarge.merge(t.largeTitle),
            headlineLarge = t.largeTitle,
            headlineMedium = t.hero,
            headlineSmall = t.screenTitle,
            titleLarge = t.screenTitle,
            titleMedium = t.sheetTitle,
            titleSmall = t.bodyStrong,
            bodyLarge = t.body,
            bodyMedium = t.subtitle,
            bodySmall = t.caption,
            labelLarge = t.bodyStrong,
            labelMedium = t.label,
            labelSmall = t.tab,
        )
    }
}
