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

package app.qafl

import android.app.Application
import app.qafl.data.AppGraph
import app.qafl.ui.AppController

class QaflApplication : Application() {
    lateinit var graph: AppGraph
        private set
    lateinit var controller: AppController
        private set

    override fun attachBaseContext(base: android.content.Context) {
        // Western digits in every language (see LatinDigitsContext).
        super.attachBaseContext(app.qafl.ui.theme.LatinDigitsContext(base))
    }

    override fun onCreate() {
        super.onCreate()
        graph = AppGraph(this)
        graph.autoLock.start()
        controller = AppController(this, graph)
        Shortcuts.publish(this)
    }
}
