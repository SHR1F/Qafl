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
 */

#ifndef QAFL_QUICK_ACCESS_H
#define QAFL_QUICK_ACCESS_H

#include <QElapsedTimer>
#include <QKeySequence>
#include <QList>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QWidget>

#include <functional>

#include "autotype/AutoTypeMatch.h"
#include "gui/styles/qafl/QaflMotion.h"

class Database;
class DatabaseTabWidget;
class DatabaseWidget;
class Entry;
class QEvent;
class QKeyEvent;
class QLabel;
class QLineEdit;
class QMouseEvent;
class QPushButton;
class QScrollArea;
class MainWindow;

namespace Qafl
{
    namespace Quick
    {
        class ActionRow;
        class Bolt;
        class Hint;
        class ItemHeader;
        class ResultList;
        struct Row;
    } // namespace Quick

    // Ctrl+Shift+Space search panel: a frameless always-on-top card that suggests the
    // account for the window behind it and fills/copies without bringing up the main window.
    class QaflQuickAccess final : public QWidget
    {
        Q_OBJECT

    public:
        // Returns true when the OS accepted the shortcut; on failure writes a user-visible message.
        // An empty sequence with registerShortcut=false means "unregister".
        using GlobalShortcutRegistrar = std::function<
            bool(const QString& name, const QKeySequence& sequence, bool registerShortcut, QString* error)>;

        explicit QaflQuickAccess(MainWindow* window);
        ~QaflQuickAccess() override;

        // Capture the active window (same calls global Auto-Type uses), then show the panel.
        void showForActiveWindow();
        // Test hook: show the panel for an explicit window title without a real hotkey.
        void showForWindowTitle(const QString& windowTitle, WId window = 0);
        void hidePanel();

        // (Un)register according to QuickAccess/Enabled + QuickAccess/Shortcut.
        // Returns false and fills *error when the OS refuses the shortcut.
        bool refreshRegistration(QString* error = nullptr);
        // Try registering a candidate sequence (used by the settings shortcut field).
        bool applyShortcut(const QKeySequence& sequence, QString* error = nullptr);
        void unregisterShortcut();
        QString lastRegistrationError() const
        {
            return m_lastRegistrationError;
        }
        QKeySequence registeredSequence() const
        {
            return m_registeredSequence;
        }

        // Injectable shortcut registrar; tests supply their own so the production path is exercised.
        void setGlobalShortcutRegistrar(GlobalShortcutRegistrar registrar);

        Entry* selectedEntry() const;
        QStringList resultTitles() const;
        // The page with everything that can be done with the chosen item is open.
        bool isShowingActions() const;

    protected:
        bool eventFilter(QObject* watched, QEvent* event) override;
        void changeEvent(QEvent* event) override;
        void showEvent(QShowEvent* event) override;
        void mousePressEvent(QMouseEvent* event) override;
        void paintEvent(QPaintEvent* event) override;

    private:
        struct IndexedEntry
        {
            QPointer<Entry> entry;
            QString titleKey;
            QString usernameKey;
            QString urlKey;
            QStringList tagKeys;
        };

        void buildUi();
        void refreshLook();
        void collectUnlocked();
        void rebuildIndex();
        void forget();
        void present();
        // Every vault is locked: the small unlock window comes first, then the panel.
        bool askToUnlock();
        void unlockAnswered(bool accepted, DatabaseWidget* widget);

        Quick::Row rowFor(Entry* entry, const QString& sequence, const QStringList& marked = {}) const;
        QList<Quick::Row> suggestedRows() const;
        QList<Quick::Row> matchingRows(const QString& query) const;
        QList<Quick::Row> rowsFor(const QString& query);
        void updateResults();
        void chosenChanged();
        void showActions();
        void showResults();
        QList<Quick::ActionRow*> shownActions() const;
        void focusAction(int index);

        void placeWindow();
        void arrange();

        void runChosen();
        void fillSelected();
        void copyFromSelected(Motion::CopiedField field);
        void openSelectedUrl();
        void showInQafl();
        void createItem(const QString& title);
        void say(const QString& text);
        void restoreCapturedWindow();
        void hideAndRestoreFocus();
        bool handleKey(QKeyEvent* event);
        bool registerWithRegistrar(const QKeySequence& sequence, QString* error);
        QString vaultNameFor(DatabaseWidget* widget) const;
        DatabaseWidget* widgetFor(const Entry* entry) const;
        DatabaseWidget* firstUnlockedWidget() const;

        QPointer<MainWindow> m_window;
        QPointer<DatabaseTabWidget> m_tabs;
        QRect m_cardRect; // the visible panel inside this window; the rest is its shadow and room to grow
        int m_bodyRoom = 0;
        bool m_footerFits = true;
        QLineEdit* m_search = nullptr;
        QLabel* m_context = nullptr;
        Quick::Bolt* m_bolt = nullptr;
        Quick::ResultList* m_results = nullptr;
        QScrollArea* m_actionsArea = nullptr;
        QWidget* m_actionsPage = nullptr;
        Quick::ItemHeader* m_header = nullptr;
        QList<Quick::ActionRow*> m_actions;
        QWidget* m_footer = nullptr;
        Quick::Hint* m_actionsHint = nullptr;
        Quick::Hint* m_copyHint = nullptr;
        Quick::Hint* m_closeHint = nullptr;
        Quick::Hint* m_backHint = nullptr;
        QTimer m_closeSoon;

        QList<QSharedPointer<Database>> m_unlockedDatabases;
        QList<QPointer<DatabaseWidget>> m_unlockedWidgets;
        QList<IndexedEntry> m_index;
        QList<AutoTypeMatch> m_windowMatches;

        QString m_windowTitle;
        WId m_windowId = 0;
        QPointer<QWidget> m_previousWindow;
        QPointer<QWidget> m_previousFocusWidget;
        // Unlocked for this panel: locked again after filling, when the setting for Auto-Type says so.
        QPointer<DatabaseWidget> m_unlockedHere;
        bool m_unlocking = false;
        bool m_showing = false;
        bool m_seenActive = false;
        bool m_pendingActivation = false;
        int m_activationGeneration = 0;
        QElapsedTimer m_showTimer;

        GlobalShortcutRegistrar m_registrar;
        QKeySequence m_registeredSequence;
        QString m_lastRegistrationError;
    };
} // namespace Qafl

#endif // QAFL_QUICK_ACCESS_H
