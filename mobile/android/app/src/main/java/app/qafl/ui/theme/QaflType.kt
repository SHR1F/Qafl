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

import android.content.Context
import android.content.res.AssetManager
import android.graphics.Typeface
import android.os.Build
import androidx.annotation.RequiresApi
import androidx.compose.material3.Typography
import androidx.compose.runtime.Composable
import androidx.compose.runtime.Immutable
import androidx.compose.runtime.remember
import androidx.compose.runtime.staticCompositionLocalOf
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.ExperimentalTextApi
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.AndroidFont
import androidx.compose.ui.text.font.Font
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontLoadingStrategy
import androidx.compose.ui.text.font.FontStyle
import androidx.compose.ui.text.font.FontVariation
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.LineHeightStyle
import androidx.compose.ui.unit.isSpecified
import androidx.compose.ui.unit.sp

/**
 * Qafl's own fonts (OFL 1.1, built by docs/design/build_fonts.py), so Qafl looks the same on every
 * phone and on the computer (MOBILE.md §3.2). The build copies the desktop's files from
 * `share/fonts/qafl` into the app's assets.
 *
 * Text uses Qafl UI with Qafl Arabic as its fallback, so an Arabic title in an English interface
 * keeps its font; in Arabic the order is reversed. Titles use Qafl Display, which has both
 * scripts. Android 9 has no custom fallback chains, so there text in the other script uses the
 * phone's own font.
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

    /**
     * The interface family for the current script direction: one fallback chain (Qafl UI,
     * then Qafl Arabic, or the reverse) per weight, so Medium and SemiBold text really
     * uses the Medium and SemiBold files. A single chained typeface would draw every weight
     * as Regular, because Compose doesn't re-select inside a typeface it is handed.
     */
    fun sans(assets: AssetManager, arabicFirst: Boolean): FontFamily {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
            val latin = platformFamily(assets, "QaflUI")
            val arabic = platformFamily(assets, "QaflArabic")
            if (latin != null && arabic != null) {
                val (first, second) = if (arabicFirst) arabic to latin else latin to arabic
                return FontFamily(weights.map { (weight, _) -> ChainedFont(FontWeight(weight), chain(first, second, weight)) })
            }
        }
        return assetFamily(assets, if (arabicFirst) "QaflArabic" else "QaflUI")
    }

    @RequiresApi(Build.VERSION_CODES.Q)
    private fun chain(
        first: android.graphics.fonts.FontFamily,
        second: android.graphics.fonts.FontFamily,
        weight: Int,
    ): Typeface = Typeface.CustomFallbackBuilder(first)
        .addCustomFallback(second)
        .setStyle(android.graphics.fonts.FontStyle(weight, android.graphics.fonts.FontStyle.FONT_SLANT_UPRIGHT))
        .setSystemFallback("sans-serif")
        .build()

    /** A Compose font backed by an already-built typeface (one weight of a fallback chain). */
    @OptIn(ExperimentalTextApi::class)
    private class ChainedFont(override val weight: FontWeight, val typeface: Typeface) :
        AndroidFont(FontLoadingStrategy.Blocking, Loader, FontVariation.Settings()) {
        override val style: FontStyle = FontStyle.Normal

        object Loader : AndroidFont.TypefaceLoader {
            override fun loadBlocking(context: Context, font: AndroidFont): Typeface? = (font as? ChainedFont)?.typeface
            override suspend fun awaitLoad(context: Context, font: AndroidFont): Typeface? = (font as? ChainedFont)?.typeface
        }
    }

    private val types = HashMap<Boolean, QaflType>()

    /**
     * The type scale, built once per process for each script direction. Building it reads
     * eleven font files (about 0.8 MB) into memory, so it must never happen per composable.
     */
    @Synchronized
    fun type(assets: AssetManager, arabicFirst: Boolean): QaflType =
        types.getOrPut(arabicFirst) { qaflTypeFor(sans(assets, arabicFirst), mono(assets), display(assets)) }

    /** Qafl Code for passwords and codes: letters that look alike elsewhere stay apart. */
    fun mono(assets: AssetManager): FontFamily = assetFamily(assets, "QaflCode")

    /** Qafl Display for titles, in both scripts. */
    fun display(assets: AssetManager): FontFamily = assetFamily(assets, "QaflDisplay", weights.drop(1))

    @OptIn(ExperimentalTextApi::class)
    private fun assetFamily(assets: AssetManager, name: String, from: List<Pair<Int, String>> = weights): FontFamily = FontFamily(
        from.map { (weight, style) -> Font(path = "fonts/$name-$style.ttf", assetManager = assets, weight = FontWeight(weight)) },
    )
}

/** The phone type scale (MOBILE.md §3.2). */
@Immutable
data class QaflType(
    /** 30/40, Display SemiBold: tab titles (Codes, Safety). */
    val largeTitle: TextStyle,
    /** 26/36, Display SemiBold: item name, vault name on Unlock. */
    val hero: TextStyle,
    /** 23/32, Display SemiBold: an item's title on its page. */
    val itemTitle: TextStyle,
    /** 30/40, Display SemiBold: big counts on the Safety cards and the score. */
    val stat: TextStyle,
    /** 20/28, Display SemiBold: the vault name in the top bar. */
    val screenTitle: TextStyle,
    /** 17/24, Display SemiBold: sheet titles. */
    val sheetTitle: TextStyle,
    /** 16/24, SemiBold: primary buttons, Save action, active vault title. */
    val actionStrong: TextStyle,
    /** 16/24, Medium: list row titles, secondary buttons. */
    val bodyStrong: TextStyle,
    /** 16/24, Regular: field values. */
    val body: TextStyle,
    /** 15/20, Regular: secondary lines on hero areas. */
    val subtitle: TextStyle,
    /** 14/20, Medium: chips, toast messages. */
    val bodySmallStrong: TextStyle,
    /** 14/20, Regular: notes, banners, toast details, helper explanations. */
    val bodySmall: TextStyle,
    /** 13/18, SemiBold: section labels ("Recently used"). */
    val label: TextStyle,
    /** 13/18, Regular: field labels, usernames in lists, metadata. */
    val caption: TextStyle,
    /** 12/16, SemiBold: active bottom bar label. */
    val tabActive: TextStyle,
    /** 12/16, Medium: bottom bar labels. */
    val tab: TextStyle,
    /** 11/11, SemiBold: countdown ring seconds label. */
    val micro: TextStyle,
    /** 26/32, Qafl Code Medium: a code on the item page. */
    val code: TextStyle,
    /** 28/34, Qafl Code Medium: a code on its own card in the Codes tab. */
    val codeLarge: TextStyle,
    /** 24/30, Qafl Code Medium: a code in the Codes tab. */
    val codeList: TextStyle,
    /** 18/24, +2.5: hidden password dots. */
    val secretDots: TextStyle,
    /** 18/26, Qafl Code: a revealed password. */
    val secret: TextStyle,
    /** 34/44, Qafl Code: large-type password inspection characters. */
    val secretLarge: TextStyle,
)

private val trim = LineHeightStyle(LineHeightStyle.Alignment.Center, LineHeightStyle.Trim.None)

fun qaflTypeFor(sans: FontFamily, mono: FontFamily, display: FontFamily): QaflType {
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
        largeTitle = s(30, 40, FontWeight.SemiBold, family = display),
        hero = s(26, 36, FontWeight.SemiBold, family = display),
        itemTitle = s(25, 34, FontWeight.SemiBold, family = display),
        stat = s(30, 40, FontWeight.SemiBold, family = display),
        screenTitle = s(20, 28, FontWeight.SemiBold, family = display),
        sheetTitle = s(17, 24, FontWeight.SemiBold, family = display),
        actionStrong = s(16, 24, FontWeight.SemiBold),
        bodyStrong = s(16, 24, FontWeight.Medium),
        body = s(16, 24, FontWeight.Normal),
        subtitle = s(15, 20, FontWeight.Normal),
        bodySmallStrong = s(14, 20, FontWeight.Medium),
        bodySmall = s(14, 20, FontWeight.Normal),
        label = s(13, 18, FontWeight.SemiBold, 0.1),
        caption = s(13, 18, FontWeight.Normal),
        tabActive = s(12, 16, FontWeight.SemiBold),
        tab = s(12, 16, FontWeight.Medium),
        micro = s(11, 11, FontWeight.SemiBold),
        code = s(32, 40, FontWeight.Medium, 1.0, mono),
        codeLarge = s(28, 34, FontWeight.Medium, 1.5, mono),
        codeList = s(24, 30, FontWeight.Medium, 1.0, mono),
        secretDots = s(18, 24, FontWeight.Normal, 2.5),
        secret = s(18, 26, FontWeight.Normal, 0.5, mono),
        secretLarge = s(34, 44, FontWeight.Normal, 0.5, mono),
    )
}

/** The type scale [QaflTheme] provides, so every screen reads one shared instance. */
val LocalQaflType = staticCompositionLocalOf<QaflType?> { null }

/**
 * The type scale for this composition: the one [QaflTheme] provides, or (outside the
 * theme) the process-wide one for the current script. The fonts are loaded once per
 * process. They used to be loaded again at every place that read `Qafl.type`, once
 * per list row, which ran a Safety list of a few hundred items out of memory.
 */
@Composable
fun qaflType(): QaflType {
    LocalQaflType.current?.let { return it }
    val assets = LocalContext.current.assets
    val arabic = LocalConfiguration.current.locales[0]?.language == "ar"
    return QaflFonts.type(assets, arabicFirst = arabic)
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

/**
 * Letter spacing for [text]: none when it has Arabic letters. Arabic is never tracked,
 * because spacing breaks its joins, and on Android a negative spacing makes the text
 * measure narrower than it draws, so a short Arabic title wrapped in the middle of a word.
 */
fun TextStyle.trackedFor(text: String): TextStyle =
    if (letterSpacing.isSpecified && letterSpacing.value != 0f && text.any(::isArabicLetter)) copy(letterSpacing = 0.sp) else this

internal fun isArabicLetter(c: Char): Boolean = Character.UnicodeScript.of(c.code) == Character.UnicodeScript.ARABIC
