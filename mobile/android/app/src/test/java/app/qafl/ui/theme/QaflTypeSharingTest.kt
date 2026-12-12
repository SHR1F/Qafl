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

import androidx.compose.foundation.layout.Column
import androidx.compose.runtime.Composable
import androidx.compose.ui.test.junit4.createComposeRule
import org.junit.Assert.assertEquals
import org.junit.Assert.assertSame
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode

/**
 * Every place that reads `Qafl.type` gets the same type scale, so the nine font files are
 * read once per process. Each read used to load them again (about 2 MB a row), which ran
 * the Safety list of a large vault out of memory: the crash the owner saw.
 */
@RunWith(RobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(sdk = [35])
class QaflTypeSharingTest {
    @get:Rule
    val compose = createComposeRule()

    @Test
    fun everyRowSharesOneTypeScale() {
        val seen = mutableListOf<QaflType>()

        @Composable
        fun Row() {
            seen += Qafl.type
        }
        compose.setContent {
            QaflTheme {
                Column { repeat(50) { Row() } }
            }
        }
        compose.waitForIdle()
        assertEquals(50, seen.size)
        for (t in seen) assertSame(seen.first(), t)
    }

    @Test
    fun outsideTheThemeTooTheScaleIsBuiltOnce() {
        val seen = mutableListOf<QaflType>()
        compose.setContent {
            Column {
                repeat(10) { seen += qaflType() }
            }
        }
        compose.waitForIdle()
        for (t in seen) assertSame(seen.first(), t)
    }
}
