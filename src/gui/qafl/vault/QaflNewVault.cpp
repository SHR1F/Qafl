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

#include "gui/qafl/vault/QaflNewVault_p.h"

#include "core/AsyncTask.h"
#include "core/Config.h"
#include "core/Database.h"
#include "core/Metadata.h"
#include "crypto/kdf/Kdf.h"
#include "format/KeePass2.h"
#include "gui/databasekey/KeyComponentWidget.h"
#include "gui/databasekey/PasswordEditWidget.h"
#include "gui/dbsettings/DatabaseSettingsWidget.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/qafl/vault/QaflKeyRows.h"
#include "gui/qafl/vault/QaflNewPassword.h"
#include "gui/qafl/vault/QaflWizardParts.h"
#include "gui/qafl/windows/QaflWindowForm.h"
#include "gui/styles/qafl/QaflDoor.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflRows.h"
#include "gui/styles/qafl/QaflType.h"
#include "gui/wizard/NewDatabaseWizard.h"
#include "gui/wizard/NewDatabaseWizardPage.h"
#ifdef KPXC_FEATURE_NETWORK
#include "cloud/CloudSyncManager.h"
#endif

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDir>
#include <QEvent>
#include <QFileInfo>
#include <QFuture>
#include <QGroupBox>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QScopeGuard>
#include <QScrollArea>
#include <QUuid>
#include <QVBoxLayout>

namespace Qafl::NewVault
{
    using namespace SettingsPages;

    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::NewVault)
        };

        // The pages of KeePassXC keep their numbers. The one between these two, for the encryption, is left
        // out: its one choice that matters is on the last page.
        constexpr int NamePage = 0;
        constexpr int EncryptionPage = 1;
        constexpr int PasswordPage = 2;
        constexpr int StepCount = 2;
        constexpr int PageWidth = 620;
        const auto FlowName = QStringLiteral("qaflNewVaultFlow");
        const auto OpeningTimeKey = QStringLiteral("KPXC_DECRYPTION_TIME_PREFERENCE");

        // Letters that a file cannot have in its name, and the endings that Windows drops.
        QString fileBase(const QString& name)
        {
            QString base = name.trimmed();
            for (const QChar bad : QStringLiteral("/\\:*?\"<>|")) {
                base.replace(bad, QLatin1Char('_'));
            }
            while (base.endsWith(QLatin1Char('.')) || base.endsWith(QLatin1Char(' '))) {
                base.chop(1);
            }
            if (base.isEmpty()) {
                base = QStringLiteral("Passwords");
            }
            if (base.endsWith(QLatin1String(".kdbx"), Qt::CaseInsensitive)) {
                base.chop(5);
            }
            return base;
        }

        class Flow final : public QObject
        {
        public:
            explicit Flow(NewDatabaseWizard* wizard)
                : QObject(wizard)
                , m_wizard(wizard)
            {
                setObjectName(FlowName);
                wizard->setWindowTitle(Text::tr("Create a new vault"));
                wizard->removePage(EncryptionPage);
                // Going back and forth keeps what was typed.
                wizard->setOption(QWizard::IndependentPages, true);
                m_door = new Door::Side(QString(), QString());
                m_door->setObjectName(QStringLiteral("qaflNewVaultDoor"));
                m_door->surface()->buildLock();
                Wizards::dress(wizard, m_door, PageWidth);
                wizard->setButtonText(QWizard::FinishButton, Text::tr("Create the vault"));
                buildNamePage();
                buildPasswordPage();
                wizard->installEventFilter(this);
                connect(wizard, &QWizard::currentIdChanged, this, &Flow::showStep);
                connect(wizard, &QDialog::finished, this, [this] { m_place->wipe(); });
                showStep(NamePage);
            }

            void follow(CreationIntent* intent)
            {
                m_intent = intent;
            }

            void begin(int page, const QSharedPointer<Database>& vault)
            {
                if (page != PasswordPage) {
                    return;
                }
                // What the page in between would have set, with the same values.
                vault->setKey(QSharedPointer<CompositeKey>::create(), true, false, false);
                vault->setKdf(KeePass2::uuidToKdf(KeePass2::KDF_ARGON2D));
                vault->setCipher(KeePass2::CIPHER_AES256);
                measure();
            }

            bool mayLeave(int page)
            {
                if (page == NamePage) {
                    if (m_name->text().trimmed().isEmpty()) {
                        m_name->setText(Text::tr("Passwords"));
                    }
                    return m_place->isSettled();
                }
                if (page != PasswordPage || !m_password) {
                    return true;
                }
                if (m_password->isEmpty()) {
                    // Without one KeePassXC asks whether that is meant, once something else opens the vault.
                    if (m_others->isAdding()) {
                        return true;
                    }
                    m_password->askFor(Text::tr("Choose a password first."));
                    return false;
                }
                if (!m_password->isTwice()) {
                    m_password->askAgain();
                    return false;
                }
                return true;
            }

            // The key is chosen. How long it takes to open is worked out by now, or in a moment.
            void finish(const QSharedPointer<Database>& vault)
            {
                m_busy = true;
                const auto done = qScopeGuard([this] { m_busy = false; });
                for (const auto which : {QWizard::FinishButton, QWizard::BackButton, QWizard::CancelButton}) {
                    m_wizard->button(which)->setEnabled(false);
                }
                m_wizard->setButtonText(QWizard::FinishButton, Text::tr("Creating…"));
                m_door->surface()->wait();

                const auto kdf = vault->kdf();
                kdf->setRounds(AsyncTask::waitForFuture(m_rounds));
                kdf->randomizeSeed();
                vault->setKdf(kdf);
                vault->metadata()->customData()->set(OpeningTimeKey, QString::number(m_time->currentData().toInt() * 100));
                if (m_backup->isEnabled() && config()->get(Config::BackupBeforeSave).toBool() != m_backup->isChecked()) {
                    config()->set(Config::BackupBeforeSave, m_backup->isChecked());
                }
                if (m_intent) {
                    m_place->describe(*m_intent);
                    if (m_intent->keepAtOnce) {
                        keep(vault, *m_intent);
                    }
                }
                m_door->surface()->rest();
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                // While the vault is being written there is nothing to go back to.
                if (m_busy
                    && (event->type() == QEvent::Close
                        || (event->type() == QEvent::KeyPress && static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape))) {
                    event->ignore();
                    return true;
                }
                return QObject::eventFilter(watched, event);
            }

        private:
            NewDatabaseWizardPage* page(int id) const
            {
                return qobject_cast<NewDatabaseWizardPage*>(m_wizard->page(id));
            }

            // A page of Qafl's own in the place of KeePassXC's, which stays behind it with its controls at work.
            CalmPage build(int id, int step, const QString& title, const QString& sentence)
            {
                auto* page = this->page(id);
                page->setTitle({});
                page->setSubTitle({});
                page->findChild<QScrollArea*>(QStringLiteral("pageContent"))->hide();
                auto calm = createScrollPage(nullptr, step == 1 ? "qaflNewVaultScroll1" : "qaflNewVaultScroll2", "qaflNewVaultColumn");
                calm.scroll->setFocusPolicy(Qt::NoFocus);
                page->layout()->setContentsMargins(0, 0, 0, 0);
                page->layout()->addWidget(calm.scroll);
                calm.layout->addWidget(Wizards::makeHeader(calm.column, step, StepCount, title, sentence).root);
                return calm;
            }

            void buildNamePage()
            {
                auto calm = build(NamePage, 1, Text::tr("Name it and pick a place"), {});
                m_name = page(NamePage)->pageWidget()->findChild<QLineEdit*>(QStringLiteral("databaseName"));
                auto* block = new QVBoxLayout;
                block->setSpacing(Metrics::s(5));
                auto* label = new QLabel(Text::tr("Vault name"), calm.column);
                label->setObjectName(QStringLiteral("qaflNewVaultNameLabel"));
                label->setBuddy(m_name);
                Type::startWithLanguage(label);
                Type::apply(label, Type::fieldLabel);
                Windows::setQuiet(label, false);
                block->addWidget(label);
                block->addWidget(m_name);
                m_name->setAccessibleName(label->text());
                keepTextAtStart(m_name);
                calm.layout->addLayout(block);
                calm.tabOrder.append(m_name);
                m_place = new Place(calm, this);
                m_place->setVaultName(m_name->text());
                m_place->changed = [this] { offerBackups(); };
                connect(m_name, &QLineEdit::textChanged, m_place, &Place::setVaultName);
                applyTabOrder(calm.tabOrder, true);
            }

            void buildPasswordPage()
            {
                auto calm = build(PasswordPage,
                                  2,
                                  Text::tr("Choose the one password to remember"),
                                  Text::tr("A few random words are strong and easy to recall. Write them down and keep them somewhere "
                                           "safe: nobody can bring the password back, not even Qafl."));
                auto* keys = page(PasswordPage)->pageWidget();
                m_form = keys->findChild<PasswordEditWidget*>();
                auto* group = m_form->findChild<QGroupBox*>(QStringLiteral("groupBox"));
                group->setTitle({});
                group->setAccessibleName(Text::tr("Master password"));
                styleProperty(group, "qaflFlatGroup", true);
                group->layout()->setContentsMargins(0, 0, 0, 0);
                m_form->findChild<QPushButton*>(QStringLiteral("cancelButton"))->hide();
                calm.layout->addWidget(m_form);

                auto rows = addSection(calm, {}, "qaflNewVaultMore");
                m_backup = new QCheckBox(rows.card);
                m_backup->setObjectName(QStringLiteral("qaflBackupCheck"));
                m_backup->setChecked(config()->get(Config::BackupBeforeSave).toBool());
                m_backup->setEnabled(!config()->isManaged(Config::BackupBeforeSave));
                connect(m_backup, &QCheckBox::clicked, this, [this] { m_backupChosen = true; });
                addSwitch(calm,
                          rows,
                          m_backup,
                          Text::tr("Keep a backup"),
                          Text::tr("Each time a vault is saved, the version before it is kept beside it. For every vault on "
                                   "this computer."));
                auto* advanced = addActionRow(calm,
                                              rows,
                                              "qaflNewVaultAdvanced",
                                              {},
                                              Text::tr("Advanced options"),
                                              Text::tr("A key file, a hardware key, and how long opening takes."));
                advanced->setEnd(ListRow::End::Unfold);
                advanced->setCheckable(true);
                finalizeSection(rows);

                auto more = addSection(calm, {}, "qaflNewVaultKeys");
                m_others = new VaultSettings::KeyRows(this);
                m_others->addOthers(more, keys);
                m_time = addChoice(calm,
                                   more,
                                   "qaflNewVaultOpeningTime",
                                   Text::tr("Time to open"),
                                   Text::tr("On this computer, each time. Someone with a copy of the file waits as long for every "
                                            "password they try."));
                for (const int tenths : {5, 10, 20, 50}) {
                    m_time->addItem(VaultSettings::openingTimeWords(tenths), tenths);
                }
                m_time->setCurrentIndex(m_time->findData(Kdf::DEFAULT_ENCRYPTION_TIME / 100));
                connect(m_time, &QComboBox::currentIndexChanged, this, &Flow::measure);
                finalizeSection(more);
                more.widget->hide();
                connect(advanced, &ListRow::toggled, this, [this, keys = more.widget, scroll = calm.scroll](bool open) {
                    m_others->refresh();
                    keys->setVisible(open);
                    if (open) {
                        QMetaObject::invokeMethod(keys, [keys, scroll] { scroll->ensureWidgetVisible(keys); }, Qt::QueuedConnection);
                    }
                });
                offerBackups();
            }

            // On for the very first vault and for one that more than one device can change, unless it was
            // answered already.
            void offerBackups()
            {
                if (!m_backup || m_backupChosen || !m_backup->isEnabled()) {
                    return;
                }
                const bool first = config()->get(Config::LastDatabases).toStringList().isEmpty();
                m_backup->setChecked(config()->get(Config::BackupBeforeSave).toBool() || first || m_place->isShared());
            }

            // How many rounds take the time that was chosen, found out while the password is being typed.
            void measure()
            {
                const int milliseconds = m_time->currentData().toInt() * 100;
                m_rounds = QtConcurrent::run([milliseconds] {
                    return KeePass2::uuidToKdf(KeePass2::KDF_ARGON2D)->benchmark(milliseconds);
                });
            }

            // The two pins of the lock are the two things a new vault needs: a strong password, and the same
            // one typed again. Until the last step they hang over their empty places in the bolt.
            void showStep(int id)
            {
                if (id != PasswordPage) {
                    m_door->setText(Text::tr("Your passwords, behind your own door"),
                                    Text::tr("Everything is encrypted on this computer. No account, no server."));
                    return;
                }
                m_door->setText(Text::tr("Two pins lock your door"),
                                Text::tr("The first drops when your password is strong. The second drops when you type it again."));
                // The form makes its fields when the page opens.
                m_password = NewPassword::dress(m_form, Text::tr("Master password"), Text::tr("Type it once more"));
                if (m_password) {
                    m_password->changed = [this] { dropPins(); };
                }
                dropPins();
            }

            void dropPins()
            {
                const bool strong = m_password && m_password->isStrong();
                m_door->surface()->setPins(strong, strong && m_password->isTwice());
            }

            NewDatabaseWizard* const m_wizard;
            Door::Side* m_door = nullptr;
            CreationIntent* m_intent = nullptr;
            QLineEdit* m_name = nullptr;
            Place* m_place = nullptr;
            PasswordEditWidget* m_form = nullptr;
            QPointer<NewPassword> m_password;
            VaultSettings::KeyRows* m_others = nullptr;
            QCheckBox* m_backup = nullptr;
            bool m_backupChosen = false;
            QComboBox* m_time = nullptr;
            QFuture<int> m_rounds;
            bool m_busy = false;
        };

        // None in the classic look.
        Flow* flowOf(const NewDatabaseWizard* wizard)
        {
            return static_cast<Flow*>(wizard->findChild<QObject*>(FlowName, Qt::FindDirectChildrenOnly));
        }

#ifdef KPXC_FEATURE_NETWORK
        // The vault is written. From here on it is kept in step with its other place.
        bool startSync(const Database& vault, const QString& name, const QString& profileId, const QString& path, const CreationIntent& intent, QString* problem)
        {
            Cloud::SyncProfile profile;
            profile.profileId = profileId;
            profile.vaultUuid = vault.uuid().toString(QUuid::WithoutBraces);
            profile.vaultDisplayName = name;
            profile.localFilePath = path;
            profile.provider = intent.provider;
            profile.storageMode = intent.storageMode;
            profile.displayProvider = intent.displayProvider;
            profile.customClientId = intent.customClientId;
            profile.remoteUrl = intent.remoteUrl;
            profile.username = intent.username;
            profile.allowInsecureLanHttp = intent.allowInsecureLanHttp;
            profile.enabled = true;
            if (intent.provider == Cloud::ProviderType::SyncedFolder) {
                profile.remotePath = path;
            } else {
                const auto remote = QStringLiteral("%1-%2.kdbx").arg(fileBase(name), profileId.left(8).toLower());
                profile.remotePath = intent.provider == Cloud::ProviderType::WebDav ? remote : QStringLiteral("Qafl/") + remote;
            }
            auto* sync = Cloud::CloudSyncManager::instance();
            const bool signedIn = !intent.hasTokens || intent.provider == Cloud::ProviderType::SyncedFolder
                                  || sync->tokenStore()->saveTokens(profile.profileId, intent.tokens, problem);
            return signedIn && sync->upsertProfile(profile, problem);
        }
#endif
    } // namespace

    bool CreationIntent::isCloudBacked() const
    {
#ifdef KPXC_FEATURE_NETWORK
        return storageMode != Cloud::StorageMode::LocalOnly && provider != Cloud::ProviderType::None;
#else
        return false;
#endif
    }

    QString buildUniqueVaultPath(const QString& directory, const QString& vaultName)
    {
        const auto base = fileBase(vaultName);
        const QDir folder(directory);
        auto path = folder.filePath(base + QStringLiteral(".kdbx"));
        for (int number = 2; QFileInfo::exists(path); ++number) {
            path = folder.filePath(QStringLiteral("%1-%2.kdbx").arg(base).arg(number));
        }
        return path;
    }

    void keep(const QSharedPointer<Database>& vault, CreationIntent& intent)
    {
        auto name = vault->metadata()->name().trimmed();
        if (name.isEmpty()) {
            name = Text::tr("Passwords");
        }
        const auto profileId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        auto path = intent.localDirectory.isEmpty() ? QString() : buildUniqueVaultPath(intent.localDirectory, name);
#ifdef KPXC_FEATURE_NETWORK
        if (intent.isCloudBacked() && intent.storageMode == Cloud::StorageMode::CloudOnly) {
            path = Cloud::CloudSyncManager::instance()->cloudCachePathForProfile(profileId);
        }
#endif
        if (path.isEmpty()) {
            return;
        }
        const auto how = config()->get(Config::UseAtomicSaves).toBool()       ? Database::Atomic
                         : config()->get(Config::UseDirectWriteSaves).toBool() ? Database::DirectWrite
                                                                               : Database::TempFile;
        QString error;
        QApplication::setOverrideCursor(Qt::BusyCursor);
        const auto done = qScopeGuard([] { QApplication::restoreOverrideCursor(); });
        if (!QDir().mkpath(QFileInfo(path).absolutePath()) || !vault->saveAs(path, how, {}, &error)) {
            intent.problem =
                Text::tr("The vault is open but not saved yet, because Qafl could not write to %1. Save it somewhere else.")
                    .arg(isolateLtr(QDir::toNativeSeparators(QFileInfo(path).absolutePath())));
            qWarning("New vault not saved: %s", qPrintable(error));
            return;
        }
        intent.kept = true;
#ifdef KPXC_FEATURE_NETWORK
        if (intent.isCloudBacked() && !startSync(*vault, name, profileId, path, intent, &error)) {
            intent.problem = Text::tr("The vault is saved on this computer, but sync did not start: %1").arg(error);
        }
#endif
    }

    void install(NewDatabaseWizard* wizard)
    {
        new Flow(wizard);
    }

    void follow(NewDatabaseWizard* wizard, CreationIntent* intent)
    {
        if (auto* flow = flowOf(wizard)) {
            flow->follow(intent);
        }
    }

    void begin(NewDatabaseWizard* wizard, int page, const QSharedPointer<Database>& vault)
    {
        if (auto* flow = flowOf(wizard)) {
            flow->begin(page, vault);
        }
    }

    bool mayLeave(NewDatabaseWizard* wizard, int page)
    {
        auto* flow = flowOf(wizard);
        return !flow || flow->mayLeave(page);
    }

    void finish(NewDatabaseWizard* wizard, int page, const QSharedPointer<Database>& vault)
    {
        auto* flow = flowOf(wizard);
        if (flow && page == PasswordPage) {
            flow->finish(vault);
        }
    }
} // namespace Qafl::NewVault
