/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gui/qafl/vault/QaflNewVault_p.h"

#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/qafl/vault/QaflCloudAccount.h"
#include "gui/qafl/vault/QaflWizardParts.h"
#include "gui/qafl/windows/QaflWindowForm.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflNote.h"
#include "gui/styles/qafl/QaflRows.h"
#include "gui/styles/qafl/QaflType.h"
#ifdef KPXC_FEATURE_NETWORK
#include "cloud/SyncedFolderProvider.h"
#endif

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QLabel>
#include <QScrollArea>
#include <QStandardPaths>
#include <QVBoxLayout>

#include <algorithm>

namespace Qafl::NewVault
{
    using namespace SettingsPages;

    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::NewVault)
        };

        constexpr int TileWidth = 150;

        // Documents/Qafl, where a vault is kept unless another place is chosen.
        QString ownFolder()
        {
            const auto documents = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
            return QDir(documents.isEmpty() ? QDir::homePath() : documents).filePath(QStringLiteral("Qafl"));
        }

        // Who syncs this folder, or nothing when nobody is known to.
        QString syncedBy(const QString& folder)
        {
#ifdef KPXC_FEATURE_NETWORK
            return Cloud::SyncedFolderProvider::detectProviderForPath(folder);
#else
            Q_UNUSED(folder)
            return {};
#endif
        }
    } // namespace

    Place::Place(CalmPage& page, QObject* parent)
        : QObject(parent)
        , m_scroll(page.scroll)
        , m_folder(ownFolder())
    {
        auto* block = new QVBoxLayout;
        block->setSpacing(Metrics::s(Metrics::Space2));
        auto* heading = new QLabel(Text::tr("Keep it in"), page.column);
        Type::startWithLanguage(heading);
        Type::apply(heading, Type::fieldLabel);
        Windows::setQuiet(heading, false);
        block->addWidget(heading);
        m_grid = new Wizards::TileGrid(TileWidth, page.column);
        m_grid->setObjectName(QStringLiteral("qaflNewVaultPlaces"));
        m_grid->setAccessibleName(heading->text());
        block->addWidget(m_grid);
        page.layout->addLayout(block);
        m_group = new QButtonGroup(this);

        const auto home = syncedBy(ownFolder());
        addChoice(Kind::Computer,
                  QStringLiteral("monitor"),
                  Text::tr("This computer"),
                  home.isEmpty() ? Text::tr("Documents folder") : Text::tr("Documents, in %1").arg(isolateLtr(home)),
                  ownFolder());
#ifdef KPXC_FEATURE_NETWORK
        const auto synced = Cloud::SyncedFolderProvider::detectSyncFolders();
        for (const auto& folder : synced) {
            const bool alone = std::count_if(synced.cbegin(), synced.cend(), [&](const auto& other) {
                                   return other.providerName == folder.providerName;
                               }) == 1;
            addChoice(Kind::Synced,
                      QStringLiteral("remote-sync"),
                      folder.providerName,
                      alone ? Text::tr("Also on your other devices") : isolateBidi(QFileInfo(folder.rootPath).fileName()),
                      QDir(folder.rootPath).filePath(QStringLiteral("Qafl")));
        }
        addChoice(Kind::Account,
                  QStringLiteral("cloud"),
                  Text::tr("Cloud account"),
                  Text::tr("Google Drive, Dropbox, a server"),
                  {});
#endif
        addChoice(Kind::Elsewhere, QStringLiteral("folder"), Text::tr("Somewhere else"), Text::tr("Choose a folder"), {});

        m_problem = new Note(page.column);
        m_problem->setObjectName(QStringLiteral("qaflNewVaultProblem"));
        m_problem->hide();
        page.layout->addWidget(m_problem);
#ifdef KPXC_FEATURE_NETWORK
        addAccount(page);
#endif
        auto where = addSection(page, {}, "qaflNewVaultWhere");
        m_file = new ListRow(where.card);
        m_file->setObjectName(QStringLiteral("qaflNewVaultFile"));
        m_file->setGlyph(QStringLiteral("vault"));
        detail::addOptionRow(where, m_file, false);
        ++where.visibleOptions;
        page.tabOrder.append(m_file);
        connect(m_file, &ListRow::clicked, this, &Place::changeFolder);
        finalizeSection(where);
        m_choices.first().tile->setChecked(true);
        connect(m_group, &QButtonGroup::idClicked, this, &Place::choose);
        choose(0);
    }

    void Place::addChoice(Kind kind, const QString& glyph, const QString& title, const QString& detail, const QString& folder)
    {
        auto* tile = new Wizards::Tile(Wizards::Tile::Shape::Block, m_grid);
        tile->setGlyph(glyph);
        tile->setWords(title, detail);
        const auto index = static_cast<int>(m_choices.size());
        tile->setObjectName(QStringLiteral("qaflNewVaultPlace_%1").arg(index));
        tile->setProperty("qaflPlace", static_cast<int>(kind));
        m_group->addButton(tile, index);
        m_grid->addTile(tile);
        m_choices.append({kind, folder, tile});
    }

#ifdef KPXC_FEATURE_NETWORK
    void Place::addAccount(CalmPage& page)
    {
        auto account = addSection(page, {}, "qaflNewVaultAccount");
        m_accountRows = account.widget;
        m_provider = SettingsPages::addChoice(page, account, "qaflNewVaultProvider", Text::tr("Which one"), {});
        for (const auto kind : {Cloud::ProviderType::GoogleDrive, Cloud::ProviderType::Dropbox}) {
            m_provider->addItem(Cloud::providerDisplayName(kind), static_cast<int>(kind));
        }
        m_provider->addItem(Text::tr("Nextcloud or WebDAV"), static_cast<int>(Cloud::ProviderType::WebDav));
        m_account = new CloudAccount(page, account, QStringLiteral("qaflNewVault"), this);
        m_account->setQuiet();
        m_account->complain = [this](const QString& problem) { complain(problem); };
        m_account->changed = [this] { complain({}); };
        m_keepCopy = new QCheckBox(account.card);
        m_keepCopy->setObjectName(QStringLiteral("qaflNewVaultKeepCopy"));
        m_keepCopy->setChecked(true);
        addSwitch(page,
                  account,
                  m_keepCopy,
                  Text::tr("Keep a copy on this computer"),
                  Text::tr("Opens without internet too. Off, nothing stays here once the vault is locked."));
        finalizeSection(account);
        connect(m_provider, &QComboBox::currentIndexChanged, this, &Place::showProvider);
        connect(m_keepCopy, &QCheckBox::toggled, this, &Place::sayWhere);
    }
#endif

    const Place::Choice& Place::chosen() const
    {
        return m_choices[m_chosen];
    }

    void Place::choose(int index)
    {
        if (m_choices[index].kind == Kind::Elsewhere && !askFolder(m_choices[index].folder)) {
            // Nothing was picked, so nothing changes.
            chosen().tile->setChecked(true);
            chosen().tile->setFocus(Qt::OtherFocusReason);
            return;
        }
        m_chosen = index;
        const bool account = chosen().kind == Kind::Account;
        if (m_accountRows) {
            m_accountRows->setVisible(account);
        }
        if (account) {
            showProvider();
        } else {
            stop();
            complain({});
            sayWhere();
        }
        if (changed) {
            changed();
        }
    }

    bool Place::askFolder(QString& folder)
    {
        const auto start = folder.isEmpty() || !QFileInfo::exists(folder) ? QDir::homePath() : folder;
        const auto picked = QFileDialog::getExistingDirectory(m_scroll, Text::tr("Choose where to keep the vault"), start);
        if (picked.isEmpty()) {
            return !folder.isEmpty();
        }
        folder = picked;
        return true;
    }

    void Place::changeFolder()
    {
        auto& folder = chosen().kind == Kind::Account ? m_folder : m_choices[m_chosen].folder;
        if (askFolder(folder)) {
            complain({});
            sayWhere();
        }
    }

    void Place::showProvider()
    {
#ifdef KPXC_FEATURE_NETWORK
        complain({});
        m_account->show(static_cast<Cloud::ProviderType>(m_provider->currentData().toInt()));
        sayWhere();
#endif
    }

    void Place::setVaultName(const QString& name)
    {
        m_name = name;
        sayWhere();
    }

    bool Place::staysHere() const
    {
        return chosen().kind != Kind::Account || m_keepCopy->isChecked();
    }

    QString Place::folder() const
    {
        return chosen().kind == Kind::Account ? m_folder : chosen().folder;
    }

    void Place::sayWhere()
    {
        const bool own = chosen().kind == Kind::Elsewhere || chosen().kind == Kind::Account;
        const QFileInfo file(buildUniqueVaultPath(folder(), m_name));
        if (staysHere()) {
            m_file->setLeftToRight(false, true);
            m_file->setWords(isolateBidi(file.fileName()), QDir::toNativeSeparators(file.absolutePath()));
        } else {
            m_file->setLeftToRight(false, false);
            m_file->setWords(isolateBidi(file.fileName()), Text::tr("Only in %1").arg(m_provider->currentText()));
        }
        m_file->setPressable(own && staysHere());
        m_file->setEndText(own && staysHere() ? Text::tr("Change") : QString());
    }

    bool Place::isShared() const
    {
        return chosen().kind == Kind::Account || !syncedBy(folder()).isEmpty();
    }

    void Place::complain(const QString& problem)
    {
        m_problem->set(Note::Kind::Warning, QStringLiteral("dialog-warning"), problem);
        m_problem->setVisible(!problem.isEmpty());
        if (!problem.isEmpty()) {
            QMetaObject::invokeMethod(m_problem, [this] { m_scroll->ensureWidgetVisible(m_problem); }, Qt::QueuedConnection);
        }
    }

    bool Place::isSettled()
    {
        QString problem;
        CreationIntent intent;
#ifdef KPXC_FEATURE_NETWORK
        if (chosen().kind == Kind::Account) {
            Cloud::SyncProfile profile;
            if (!m_account->describe(profile, intent.tokens, &problem) && problem.isEmpty()) {
                problem = Text::tr("Sign in to %1 first.").arg(m_provider->currentText());
            }
        }
#endif
        if (problem.isEmpty() && staysHere()) {
            // The nearest folder that is there says whether a file can be made in it.
            QFileInfo there(folder());
            while (!there.exists() && !there.isRoot()) {
                there.setFile(there.absolutePath());
            }
            if (!there.isDir() || !there.isWritable()) {
                problem = Text::tr("Qafl cannot save in this folder. Choose another one.");
            }
        }
        complain(problem);
        return problem.isEmpty();
    }

    void Place::describe(CreationIntent& intent) const
    {
        intent.localDirectory = staysHere() ? folder() : QString();
#ifdef KPXC_FEATURE_NETWORK
        if (chosen().kind == Kind::Account) {
            Cloud::SyncProfile profile;
            QString problem;
            m_account->describe(profile, intent.tokens, &problem);
            intent.hasTokens = true;
            intent.provider = profile.provider;
            intent.displayProvider = profile.displayProvider;
            intent.remoteUrl = profile.remoteUrl;
            intent.username = profile.username;
            intent.customClientId = profile.customClientId;
            intent.allowInsecureLanHttp = profile.allowInsecureLanHttp;
            intent.storageMode = staysHere() ? Cloud::StorageMode::CloudAndLocal : Cloud::StorageMode::CloudOnly;
        } else if (const auto by = syncedBy(folder()); !by.isEmpty()) {
            intent.provider = Cloud::ProviderType::SyncedFolder;
            intent.displayProvider = by;
            intent.storageMode = Cloud::StorageMode::CloudAndLocal;
        }
#endif
    }

    void Place::stop()
    {
#ifdef KPXC_FEATURE_NETWORK
        m_account->stop();
#endif
    }

    void Place::wipe()
    {
#ifdef KPXC_FEATURE_NETWORK
        m_account->wipe();
#endif
    }
} // namespace Qafl::NewVault
