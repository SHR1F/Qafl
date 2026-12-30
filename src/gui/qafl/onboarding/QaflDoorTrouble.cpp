/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gui/qafl/onboarding/QaflDoorTrouble.h"

#include "config-keepassx.h"
#include "core/Clock.h"
#include "core/Config.h"
#include "format/KeePass1.h"
#include "format/KeePass2.h"
#include "gui/DatabaseOpenWidget.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/FileDialog.h"
#include "gui/qafl/onboarding/QaflOnboarding.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/qafl/vault/QaflBackups.h"
#include "gui/styles/qafl/QaflDoor.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflType.h"
#ifdef KPXC_FEATURE_NETWORK
#include "cloud/CloudSyncManager.h"
#endif

#include <QAction>
#include <QCoreApplication>
#include <QDataStream>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontMetrics>
#include <QFutureWatcher>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>
#include <QtConcurrentRun>

#include <algorithm>

namespace Qafl
{
    namespace
    {
        // A drive that comes back is noticed this soon.
        constexpr int LookAgain = 1500;
        constexpr int SentenceLines = 2;

        // An error of the readers that says nothing about the file's health.
        bool saysOneOf(const QString& error, std::initializer_list<std::pair<const char*, const char*>> known)
        {
            return std::any_of(known.begin(), known.end(), [&](const auto& one) {
                const auto words = QCoreApplication::translate(one.first, one.second).section(QStringLiteral("%1"), 0, 0);
                return error.contains(words) || error.contains(QLatin1String(one.second).left(24));
            });
        }

        QDir nearestFolder(const QString& path)
        {
            QDir folder = QFileInfo(path).dir();
            while (!folder.exists() && !folder.isRoot() && folder.cdUp()) {
            }
            return folder.exists() ? folder : QDir::home();
        }

        // What Qafl remembers about a vault goes with it to its new place.
        void moveMemory(const QString& from, const QString& to)
        {
            auto recent = config()->get(Config::LastDatabases).toStringList();
            recent.removeAll(from);
            config()->set(Config::LastDatabases, recent);
            for (const auto key : {Config::LastKeyFiles, Config::LastChallengeResponse}) {
                auto known = config()->get(key).toHash();
                if (known.contains(from) && !to.isEmpty()) {
                    known.insert(to, known.take(from));
                    config()->set(key, known);
                }
            }
        }
    } // namespace

    DoorTrouble::DoorTrouble(DatabaseOpenWidget* page, QWidget* ways, QWidget* messages, Door::Surface* door)
        : QWidget(ways->parentWidget())
        , m_page(page)
        , m_ways(ways)
        , m_messages(messages)
        , m_door(door)
    {
        setObjectName(QStringLiteral("qaflDoorTrouble"));
        auto* lines = new QVBoxLayout(this);
        lines->setContentsMargins(0, 0, 0, 0);
        lines->setSpacing(Metrics::s(Metrics::Space2));
        const auto words = [&](const char* name, Type::Style style, Door::Ink ink) {
            auto* label = new QLabel(this);
            label->setObjectName(QLatin1String(name));
            label->setTextFormat(Qt::PlainText);
            label->setWordWrap(true);
            label->setAlignment(Qt::AlignCenter);
            Type::apply(label, style);
            Door::setInk(label, ink);
            lines->addWidget(label);
            return label;
        };
        m_title = words("qaflDoorTroubleTitle", Type::bodyStrong, Door::Ink::Warning);
        m_sentence = words("qaflDoorTroubleSentence", Type::body, Door::Ink::Soft);
        const auto button = [&](const char* name, const char* kind, std::function<void()>* act) {
            auto* made = new QPushButton(this);
            made->setObjectName(QLatin1String(name));
            made->setAutoDefault(true);
            made->setFixedHeight(Metrics::s(act == &m_mainAct ? 40 : 36));
            Door::setButton(made, kind);
            connect(made, &QPushButton::clicked, this, [act] {
                if (*act) {
                    (*act)();
                }
            });
            lines->addWidget(made, 0, Qt::AlignHCenter);
            return made;
        };
        m_main = button("qaflDoorTroubleMain", "main", &m_mainAct);
        m_other = button("qaflDoorTroubleOther", "quiet", &m_otherAct);
        Type::apply(m_main, Type::controlLabel);
        Type::apply(m_other, Type::controlLabelRegular);
        lines->addStretch();
        // The lock over it stays where it is, whatever there is to say and to press.
        for (auto* one : {m_main, m_other}) {
            auto policy = one->sizePolicy();
            policy.setRetainSizeWhenHidden(true);
            one->setSizePolicy(policy);
        }
        m_sentence->setMinimumHeight(SentenceLines * QFontMetrics(Type::body()).lineSpacing());
        m_watch.setSingleShot(true);
        m_watch.setInterval(LookAgain);
        connect(&m_watch, &QTimer::timeout, this, &DoorTrouble::lookForReturn);
        hide();
    }

    DoorTrouble::Kind DoorTrouble::judge(const QString& path, const QString& error)
    {
        if (path.isEmpty() || error.isEmpty() || Onboarding::isCredentialError(error)) {
            return Kind::None;
        }
        if (!QFileInfo::exists(path)) {
            return Kind::Missing;
        }
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            return Kind::None; // in use, or not ours to read
        }
        QDataStream start(&file);
        start.setByteOrder(QDataStream::LittleEndian);
        quint32 first = 0;
        quint32 second = 0;
        quint32 version = 0;
        start >> first >> second >> version;
        if (start.status() == QDataStream::Ok && first == KeePass2::SIGNATURE_1) {
            // Vaults of another age are whole, only not for this app.
            if (second == KeePass1::SIGNATURE_2
                || (second == KeePass2::SIGNATURE_2
                    && (version & KeePass2::FILE_VERSION_CRITICAL_MASK) > KeePass2::FILE_VERSION_4)) {
                return Kind::None;
            }
        }
        const bool aboutTheKey = saysOneOf(error,
                                           {{"Kdbx4Reader", "Unable to calculate database key: %1"},
                                            {"Kdbx3Reader", "Unable to calculate database key"},
                                            {"Kdbx3Reader", "Unable to issue challenge-response: %1"}});
        const bool notKnownHere = saysOneOf(error,
                                            {{"Kdbx4Reader", "Unknown cipher"},
                                             {"Kdbx4Reader", "Unsupported key derivation function (KDF) or invalid parameters"},
                                             {"KdbxReader", "Unsupported cipher"},
                                             {"KdbxReader", "Unsupported compression algorithm"}});
        return aboutTheKey || notKnownHere ? Kind::None : Kind::Damaged;
    }

    bool DoorTrouble::isAbout(const QString& path, const QString& error)
    {
        return judge(path, error) != Kind::None;
    }

    void DoorTrouble::take(const QString& error, const QSharedPointer<const CompositeKey>& key)
    {
        m_path = m_page->filename();
        m_key = key;
        show(judge(m_path, error));
    }

    void DoorTrouble::lookAt(const QString& path)
    {
#ifdef KPXC_FEATURE_NETWORK
        const bool comesBackByItself = Cloud::CloudSyncManager::instance()->isCloudRecoverableProfilePath(path);
#else
        const bool comesBackByItself = false;
#endif
        if (path.isEmpty() || comesBackByItself || QFileInfo::exists(path)) {
            leave();
            return;
        }
        m_path = path;
        m_key.reset();
        show(Kind::Missing);
    }

    void DoorTrouble::show(Kind kind)
    {
        ++m_round;
        m_kind = kind;
        m_messages->hide();
        m_ways->hide();
        if (kind == Kind::Missing) {
            showMissing();
        } else {
            showDamaged();
        }
        setMinimumHeight(m_ways->sizeHint().height());
        setVisible(true);
        if (m_page->isVisible() && !m_main->isHidden()) {
            m_main->setFocus(Qt::OtherFocusReason);
        }
    }

    void DoorTrouble::leave()
    {
        if (m_kind == Kind::None) {
            return;
        }
        ++m_round;
        m_kind = Kind::None;
        m_watch.stop();
        m_key.reset();
        hide();
        m_ways->show();
        m_door->rest();
    }

    void DoorTrouble::say(const QString& title, const QString& sentence)
    {
        m_title->setText(title);
        m_sentence->setText(sentence);
        setAccessibleName(title + QStringLiteral(". ") + sentence);
        updateGeometry();
    }

    void DoorTrouble::offer(QPushButton* button, const QString& words, std::function<void()> act)
    {
        button->setVisible(act != nullptr);
        button->setText(words);
        (button == m_main ? m_mainAct : m_otherAct) = std::move(act);
    }

    namespace
    {
        // The vault's own tab, or nothing in a window of its own.
        DatabaseTabWidget* tabsOf(const DatabaseOpenWidget* page)
        {
            if (qobject_cast<QDialog*>(page->window())) {
                return nullptr;
            }
            for (auto* parent = page->parentWidget(); parent; parent = parent->parentWidget()) {
                if (auto* tabs = qobject_cast<DatabaseTabWidget*>(parent)) {
                    return tabs;
                }
            }
            return nullptr;
        }
    } // namespace

    // --- The file is not there

    void DoorTrouble::showMissing()
    {
        const QFileInfo file(m_path);
        const auto folder = isolateLtr(QDir::toNativeSeparators(file.absolutePath()));
        say(tr("“%1” is not where it was").arg(isolateBidi(file.fileName())),
            file.dir().exists() ? tr("It was in %1. It may have been moved or renamed.").arg(folder)
                                : tr("It was in %1. Its drive may be unplugged. It opens here as soon as it is back.").arg(folder));
        if (tabsOf(m_page)) {
            offer(m_main, tr("Look for it"), [this] { chooseItsPlace(); });
            offer(m_other, tr("Forget this vault"), [this] { forget(); });
        } else {
            offer(m_main, {}, nullptr);
            offerClose();
        }
        m_door->refuse();
        m_watch.start();
    }

    // Off the main thread: asking a network drive that is away can take seconds.
    void DoorTrouble::lookForReturn()
    {
        if (m_kind != Kind::Missing || m_looking) {
            return;
        }
        m_looking = true;
        auto* answer = new QFutureWatcher<bool>(this);
        connect(answer, &QFutureWatcher<bool>::finished, this, [this, answer, round = m_round] {
            answer->deleteLater();
            m_looking = false;
            if (m_kind != Kind::Missing) {
                return;
            }
            if (round == m_round && answer->result()) {
                m_page->load(m_path, false, {}, true);
            } else {
                m_watch.start();
            }
        });
        answer->setFuture(QtConcurrent::run([path = m_path] { return QFileInfo::exists(path); }));
    }

    void DoorTrouble::chooseItsPlace()
    {
        const QPointer<DoorTrouble> self(this);
        const auto picked = fileDialog()->getOpenFileName(this,
                                                          tr("Look for “%1”").arg(QFileInfo(m_path).fileName()),
                                                          nearestFolder(m_path).absolutePath(),
                                                          tr("Vaults") + QStringLiteral(" (*.kdbx);;") + tr("All files")
                                                              + QStringLiteral(" (*)"));
        auto* tabs = self ? tabsOf(m_page) : nullptr;
        if (picked.isEmpty() || !tabs || m_kind != Kind::Missing) {
            return;
        }
        moveMemory(m_path, QDir::toNativeSeparators(picked));
        const QPointer<DatabaseWidget> old(qobject_cast<DatabaseWidget*>(m_page->parentWidget()));
        QMetaObject::invokeMethod(
            tabs,
            [tabs, old, picked] {
                tabs->addDatabaseTab(picked);
                if (old) {
                    tabs->closeDatabaseTab(old);
                }
            },
            Qt::QueuedConnection);
    }

    void DoorTrouble::forget()
    {
        auto* tabs = tabsOf(m_page);
        moveMemory(m_path, {});
        const QPointer<DatabaseWidget> old(qobject_cast<DatabaseWidget*>(m_page->parentWidget()));
        QMetaObject::invokeMethod(
            tabs,
            [tabs, old] {
                if (old) {
                    tabs->closeDatabaseTab(old);
                }
            },
            Qt::QueuedConnection);
    }

    // --- The file cannot be read

    void DoorTrouble::showDamaged()
    {
        say(tr("Qafl cannot read this file"), tr("Looking for a backup that opens…"));
        offer(m_main, {}, nullptr);
        offerAnother();
        m_door->wait();
        Backups::findNewest(this, m_path, m_key, [this, round = m_round](const Backups::Offer& found) {
            if (round == m_round) {
                showBackup(found);
            }
        });
    }

    void DoorTrouble::offerAnother()
    {
        auto* open = tabsOf(m_page) ? m_page->window()->findChild<QAction*>(QStringLiteral("actionDatabaseOpen")) : nullptr;
        if (open) {
            offer(m_other, tr("Choose another file"), [open] { open->trigger(); });
        } else {
            offerClose();
        }
    }

    // The small window that opens for the browser or for typing is about this one vault.
    void DoorTrouble::offerClose()
    {
        offer(m_other, tr("Close"), [this] { QMetaObject::invokeMethod(m_page, "reject"); });
    }

    void DoorTrouble::showBackup(const Backups::Offer& backup)
    {
        m_door->refuse();
        const auto title = tr("Qafl cannot read this file");
        if (backup.path.isEmpty()) {
            say(title, tr("It is damaged, or it is not a vault. There is no backup of it on this computer."));
            return;
        }
        const auto time = backup.time.toLocalTime();
        const auto today = Clock::currentDateTime().date();
        const auto clock = Settings::uiLocale().toString(time.time(), QLocale::ShortFormat);
        const auto when = time.date() == today                ? tr("today, %1").arg(clock)
                          : time.date() == today.addDays(-1) ? tr("yesterday, %1").arg(clock)
                                                             : formatDate(time.date());
        if (backup.opens) {
            say(title, tr("The newest backup is from %1, and it opens fine. What you changed after that is not in it.").arg(when));
            offer(m_main, tr("Open the backup"), [this, path = backup.path, when] { putBackupInPlace(path, when); });
        } else {
            say(title, tr("The newest backup is from %1. It may open with the password you had then.").arg(when));
            offer(m_main,
                  tr("Open the backup"),
                  tabsOf(m_page) ? std::function<void()>([this, path = backup.path] { openBackupCopy(path); }) : nullptr);
        }
        if (!m_main->isHidden() && m_page->isActiveWindow()) {
            m_main->setFocus(Qt::OtherFocusReason);
        }
    }

    // The backup takes the vault's place and opens with the key that is still in the field.
    void DoorTrouble::putBackupInPlace(const QString& backup, const QString& when)
    {
        setEnabled(false);
        m_door->wait();
        auto* answer = new QFutureWatcher<Backups::Exchange>(this);
        connect(answer, &QFutureWatcher<Backups::Exchange>::finished, this, [this, answer, backup, when, round = m_round] {
            answer->deleteLater();
            setEnabled(true);
            if (round != m_round) {
                return;
            }
            const auto exchange = answer->result();
            if (!exchange.done) {
                m_door->refuse();
                say(tr("The backup could not take its place"),
                    tr("The folder may not allow changes, or another app is using the file."));
                offer(m_main,
                      tr("Open a copy of it"),
                      tabsOf(m_page) ? std::function<void()>([this, backup] { openBackupCopy(backup); }) : nullptr);
                return;
            }
            if (auto* vault = qobject_cast<DatabaseWidget*>(m_page->parentWidget())) {
                const auto words = tr("This is the backup from %1. The damaged file is still beside it, as %2.")
                                       .arg(when, isolateLtr(QFileInfo(exchange.aside).fileName()));
                connect(
                    vault,
                    &DatabaseWidget::databaseUnlocked,
                    vault,
                    [vault, words] {
                        vault->showMessage(words, MessageWidget::Information, true, MessageWidget::LongAutoHideTimeout);
                    },
                    Qt::ConnectionType(Qt::QueuedConnection | Qt::SingleShotConnection));
            }
            leave();
            emit openAgain();
        });
        answer->setFuture(QtConcurrent::run([backup, path = m_path] { return Backups::putInPlace(backup, path); }));
    }

    void DoorTrouble::openBackupCopy(const QString& backup)
    {
        setEnabled(false);
        auto* answer = new QFutureWatcher<QString>(this);
        connect(answer, &QFutureWatcher<QString>::finished, this, [this, answer] {
            answer->deleteLater();
            setEnabled(true);
            auto* tabs = tabsOf(m_page);
            const auto copy = answer->result();
            if (copy.isEmpty() || !tabs) {
                say(m_title->text(), tr("The backup could not be copied. Its folder may not allow changes, or the drive is full."));
                return;
            }
            QMetaObject::invokeMethod(tabs, [tabs, copy] { tabs->addDatabaseTab(copy); }, Qt::QueuedConnection);
        });
        answer->setFuture(QtConcurrent::run([backup] { return Backups::copyToWorkOn(backup); }));
    }
} // namespace Qafl
