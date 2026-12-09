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

#ifndef QAFL_ONBOARDING_H
#define QAFL_ONBOARDING_H

#include <QPainterPath>
#include <QString>

class QAction;
class DatabaseOpenWidget;
class DatabaseWidget;
class EntryView;
class QLabel;
class QSize;
class WelcomeWidget;

namespace Ui
{
    class DatabaseOpenWidget;
}

namespace Qafl::Onboarding
{
    void installWelcome(WelcomeWidget* welcome, QAction* create, QAction* open, QAction* import);
    void installUnlock(DatabaseOpenWidget* page, Ui::DatabaseOpenWidget& ui);
    void setUnlockTitle(Ui::DatabaseOpenWidget& ui, const QString& path, const QString& publicName);
    void setUnlockQuickUnlockState(Ui::DatabaseOpenWidget& ui, bool helloAvailable, const QString& hintText = {});
    void showUnlockFailure(Ui::DatabaseOpenWidget& ui, const QString& error = {});
    void installEmptyState(DatabaseWidget* database, EntryView* view, QLabel* searchBanner);
    QPainterPath latticeStrokes(const QSize& size);
} // namespace Qafl::Onboarding

#endif // QAFL_ONBOARDING_H
