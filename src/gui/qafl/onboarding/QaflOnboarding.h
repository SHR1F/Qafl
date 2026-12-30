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
#include <QSharedPointer>
#include <QString>

#include <optional>

class CompositeKey;
class QAction;
class Database;
class DatabaseOpenWidget;
class DatabaseWidget;
class EntryView;
class QLabel;
class QSize;
class QWidget;
class WelcomeWidget;

namespace Ui
{
    class DatabaseOpenWidget;
}

namespace Qafl::Onboarding
{
    void installWelcome(WelcomeWidget* welcome, QAction* create, QAction* open, QAction* import);
    void installUnlock(DatabaseOpenWidget* page, Ui::DatabaseOpenWidget& ui);
    void setUnlockTitle(Ui::DatabaseOpenWidget& ui, const QString& path, Database& database);
    void setUnlockQuickUnlockState(Ui::DatabaseOpenWidget& ui, bool helloAvailable, const QString& hintText = {});
    void showUnlockFailure(Ui::DatabaseOpenWidget& ui, const QString& error = {});
    bool isCredentialError(const QString& error);
    // The key may be right, but the file is away or cannot be read: the door says so in the password's place.
    bool isFileTrouble(const QString& path, const QString& error);
    void showFileTrouble(DatabaseOpenWidget* page, const QString& error, const QSharedPointer<const CompositeKey>& key);
    // Folds the door of this vault into the logo in the top bar; the vault is already open under it.
    void openDoor(QWidget* database, QWidget* logo);
    // The vault was just locked: the bolt slides in over the green that already covers it.
    void closeDoor(QWidget* database);
    void installEmptyState(DatabaseWidget* database, EntryView* view, QLabel* searchBanner);
    QPainterPath latticeStrokes(const QSize& size);
    // Peak alpha of the mashrabiya lattice over the window background. Halved from the
    // original 0.15 (light) / 0.20 (dark); the dark value stays below the halved alpha
    // because 0.10 would exceed a 1.15:1 contrast ratio against every dark background
    // (verified by TestQaflWelcome::latticeContrastWithinLimit).
    qreal latticeOpacity(bool dark);
    // True when the file name should be shown under the vault name: only when it differs
    // from the vault name once a trailing ".kdbx" is removed from the file name.
    bool shouldShowUnlockFileName(const QString& vaultName, const QString& displayFile);
    // Test seam for the Caps Lock hint: overrides the OS Caps Lock state when set.
    void setCapsLockOverrideForTesting(std::optional<bool> on);
    std::optional<bool> capsLockOverrideForTesting();
} // namespace Qafl::Onboarding

#endif // QAFL_ONBOARDING_H
