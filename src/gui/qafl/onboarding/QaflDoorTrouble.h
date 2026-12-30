/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef QAFL_DOORTROUBLE_H
#define QAFL_DOORTROUBLE_H

#include <QDateTime>
#include <QPointer>
#include <QSharedPointer>
#include <QTimer>
#include <QWidget>

#include <functional>

class CompositeKey;
class DatabaseOpenWidget;
class QLabel;
class QPushButton;

namespace Qafl
{
    namespace Backups
    {
        struct Offer;
    }
    namespace Door
    {
        class Surface;
    }

    // Why a vault stays shut although nothing is wrong with the key: its file is not where it was, or it
    // cannot be read. The door says so in the place of the password, with the way out first.
    class DoorTrouble final : public QWidget
    {
        Q_OBJECT

    public:
        // Stands in for `ways`, the part of the page with the password.
        DoorTrouble(DatabaseOpenWidget* page, QWidget* ways, QWidget* messages, Door::Surface* door);

        // A wrong password and everything else about the key is not its business.
        static bool isAbout(const QString& path, const QString& error);
        void take(const QString& error, const QSharedPointer<const CompositeKey>& key);
        // For a page that just got its vault: looks whether the file is there.
        void lookAt(const QString& path);

    signals:
        // A file that opens is back in its place.
        void openAgain();

    private:
        enum class Kind
        {
            None,
            Missing,
            Damaged,
        };
        static Kind judge(const QString& path, const QString& error);

        void show(Kind kind);
        void leave();
        void say(const QString& title, const QString& sentence);
        void offer(QPushButton* button, const QString& words, std::function<void()> act);

        void showMissing();
        void lookForReturn();
        void chooseItsPlace();
        void forget();

        void showDamaged();
        void showBackup(const Backups::Offer& backup);
        void putBackupInPlace(const QString& backup, const QString& when);
        void openBackupCopy(const QString& backup);
        void offerAnother();
        void offerClose();

        DatabaseOpenWidget* const m_page;
        QWidget* const m_ways;
        QWidget* const m_messages;
        Door::Surface* const m_door;
        QLabel* m_title = nullptr;
        QLabel* m_sentence = nullptr;
        QPushButton* m_main = nullptr;
        QPushButton* m_other = nullptr;
        std::function<void()> m_mainAct;
        std::function<void()> m_otherAct;
        Kind m_kind = Kind::None;
        QString m_path;
        QSharedPointer<const CompositeKey> m_key;
        QTimer m_watch;
        bool m_looking = false;
        int m_round = 0; // an answer for an earlier trouble is not for this one
    };
} // namespace Qafl

#endif // QAFL_DOORTROUBLE_H
