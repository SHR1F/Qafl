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
class QFrame;
class QLabel;
class QLineEdit;
class QPushButton;
class QScrollArea;
class QVBoxLayout;
class MainWindow;

namespace Qafl
{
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

    protected:
        bool eventFilter(QObject* watched, QEvent* event) override;
        void changeEvent(QEvent* event) override;
        void showEvent(QShowEvent* event) override;
        void paintEvent(QPaintEvent* event) override;

    private:
        struct ResultItem
        {
            QPointer<Entry> entry;
            QString sequence;
        };

        struct IndexedEntry
        {
            QPointer<Entry> entry;
            QString titleKey;
            QString usernameKey;
            QString urlKey;
            QStringList tagKeys;
        };

        void buildUi();
        void alignWithUi(QLabel* label) const;
        void applyStaticStyles();
        void collectUnlocked();
        void rebuildIndex();
        void rebuildResults();
        void updateGeometryForScreen();
        void moveSelection(int offset);
        void fillSelected();
        void copyFromSelected(const QString& kind);
        void openSelectedUrl();
        void showCopiedToast(Motion::CopiedField field);
        void restoreCapturedWindow();
        void hideAndRestoreFocus();
        bool registerWithRegistrar(const QKeySequence& sequence, QString* error);
        QString vaultNameFor(DatabaseWidget* widget) const;
        DatabaseWidget* firstUnlockedWidget() const;
        DatabaseWidget* firstLockedWidget() const;
        QWidget* makeSectionLabel(const QString& text);
        QWidget* makeRow(const ResultItem& item, int itemIndex, bool selected, bool best);
        QWidget* makeBestCard(const ResultItem& item, int itemIndex, bool selected);
        QWidget* makeResultRow(const ResultItem& item, int itemIndex, bool selected);
        QWidget* makeActionButtons(const ResultItem& item);
        QPushButton* makeActionButton(const QString& objectName,
                                      const QString& text,
                                      const QString& keycap,
                                      const std::function<void()>& activate);
        QLabel* makeKeycap(const QString& text, const QString& objectName = {});
        QLabel* makeTile(const ResultItem& item, int tileSize);
        void clearResultsLayout();

        QPointer<MainWindow> m_window;
        QPointer<DatabaseTabWidget> m_tabs;
        QFrame* m_card = nullptr;
        QLineEdit* m_search = nullptr;
        QLabel* m_vaultLabel = nullptr;
        QScrollArea* m_scroll = nullptr;
        QWidget* m_resultsHost = nullptr;
        QVBoxLayout* m_resultsLayout = nullptr;
        // The selected item's action chips, kept across keystrokes while their set of chips
        // and direction stay the same: rebuilding and polishing them was most of a keystroke.
        QPointer<QWidget> m_actionBar;
        int m_actionBarShape = -1;
        QWidget* m_footer = nullptr;
        QWidget* m_footerContent = nullptr;
        QLabel* m_footerShortcut = nullptr;
        QLabel* m_toast = nullptr;
        QTimer m_toastTimer;

        QList<QSharedPointer<Database>> m_unlockedDatabases;
        QList<DatabaseWidget*> m_unlockedWidgets;
        QList<IndexedEntry> m_index;
        QList<AutoTypeMatch> m_windowMatches;
        QList<ResultItem> m_items;
        int m_selectedIndex = -1;
        bool m_bestMode = false;

        QString m_windowTitle;
        WId m_windowId = 0;
        QPointer<QWidget> m_previousWindow;
        QPointer<QWidget> m_previousFocusWidget;
        bool m_showing = false;
        bool m_seenActive = false;
        bool m_pendingActivation = false;
        int m_activationGeneration = 0;
        QElapsedTimer m_showTimer;

        GlobalShortcutRegistrar m_registrar;
        QKeySequence m_registeredSequence;
        QString m_lastRegistrationError;
        quint64 m_styledGeneration = 0;
    };
} // namespace Qafl

#endif // QAFL_QUICK_ACCESS_H
