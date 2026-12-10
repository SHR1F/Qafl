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

#include "gui/qafl/onboarding/QaflOnboarding.h"
#include "config-keepassx.h"

#include "gui/styles/qafl/QaflIcons.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/styles/qafl/QaflCards.h"
#include "gui/qafl/shell/QaflLayout.h"
#include "gui/styles/qafl/QaflMotion.h"
#ifdef KPXC_FEATURE_NETWORK
#include "gui/qafl/vault/QaflOpenFromCloud.h"
#include "cloud/CloudSyncManager.h"
#endif
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/styles/qafl/QaflType.h"
#include "ui_DatabaseOpenWidget.h"

#include "core/Config.h"
#include "core/Database.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "gui/DatabaseOpenWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/Icons.h"
#include "gui/SearchWidget.h"
#include "gui/WelcomeWidget.h"
#include "gui/entry/EntryView.h"
#ifndef Q_OS_WIN
#include "gui/osutils/OSUtils.h"
#endif

#include <QAbstractNativeEventFilter>
#include <QAction>
#include <QDir>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QGuiApplication>
#include <QInputMethod>
#include <QKeyEvent>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPointer>
#include <QResizeEvent>
#include <QScrollArea>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QToolButton>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

#include <algorithm>
#include <cmath>
#include <iterator>

namespace Qafl
{
    namespace
    {
        std::optional<bool> g_capsLockOverride;
    } // namespace

    namespace Onboarding
    {
        qreal latticeOpacity(bool dark)
        {
            return dark ? 0.08 : 0.075;
        }

        bool shouldShowUnlockFileName(const QString& vaultName, const QString& displayFile)
        {
            if (displayFile.isEmpty()) {
                return false;
            }
            QString base = QFileInfo(displayFile).fileName();
            if (base.endsWith(QStringLiteral(".kdbx"), Qt::CaseInsensitive)) {
                base.chop(5); // ".kdbx"
            }
            return base != vaultName;
        }

        void setCapsLockOverrideForTesting(std::optional<bool> on)
        {
            g_capsLockOverride = on;
        }

        std::optional<bool> capsLockOverrideForTesting()
        {
            return g_capsLockOverride;
        }

        QPainterPath latticeStrokes(const QSize& size)
        {
            // Stroke the whole lattice with one gradient so overlaps keep the same opacity.
            constexpr int Tile = 32;
            constexpr qreal Scale = 4.0 / 3.0;
            constexpr qreal Half = Tile / 2.0;
            QPainterPath lattice;
            for (int x = 0; x <= size.width(); x += Tile) {
                lattice.moveTo(x + Half, 0);
                lattice.lineTo(x + Half, size.height());
            }
            for (int y = 0; y <= size.height(); y += Tile) {
                lattice.moveTo(0, y + Half);
                lattice.lineTo(size.width(), y + Half);
                for (int x = 0; x <= size.width(); x += Tile) {
                    lattice.addEllipse(QPointF(x + Half, y + Half), 2.6 * Scale, 2.6 * Scale);
                    for (const int offset : {8, 24}) {
                        lattice.addEllipse(QPointF(x + offset, y + Half), 2.2 * Scale, 1.4 * Scale);
                        lattice.addEllipse(QPointF(x + Half, y + offset), 1.4 * Scale, 2.2 * Scale);
                    }
                }
            }
            QPainterPathStroker stroker;
            stroker.setWidth(1.33);
            auto strokes = stroker.createStroke(lattice);
            strokes.setFillRule(Qt::WindingFill);
            return strokes;
        }
    } // namespace Onboarding
} // namespace Qafl
