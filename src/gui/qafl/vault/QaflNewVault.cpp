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

#include "gui/qafl/vault/QaflNewVault.h"
#include "gui/styles/qafl/QaflMetrics.h"

#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/styles/qafl/QaflDoor.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflTokens.h"
#include "gui/styles/qafl/QaflType.h"

#include "core/Config.h"
#include "core/PasswordHealth.h"
#include "gui/FileDialog.h"
#include "gui/Icons.h"
#include "gui/PasswordWidget.h"
#include "gui/dbsettings/DatabaseSettingsWidget.h"
#include "gui/wizard/NewDatabaseWizard.h"
#include "gui/wizard/NewDatabaseWizardPage.h"

#ifdef KPXC_FEATURE_NETWORK
#include "cloud/CloudSyncManager.h"
#include "cloud/DropboxProvider.h"
#include "cloud/GoogleDriveProvider.h"
#include "cloud/OAuthLoopback.h"
#include "cloud/SyncedFolderProvider.h"
#endif

#include <QAbstractButton>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontMetrics>
#include <QFormLayout>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHostAddress>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStyle>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include <functional>

namespace Qafl
{
    namespace
    {
        // Wizard page ids. The first three are the upstream pages and keep their ids.
        constexpr int NamePage = 0;
        constexpr int SecurityPage = 1;
        constexpr int PasswordPage = 2;
        constexpr int StepCount = 3;

        constexpr int InputHeight = 40;

        QLabel* plainLabel(const QString& text, bool secondary = false)
        {
            auto label = new QLabel(text);
            label->setTextFormat(Qt::PlainText);
            label->setWordWrap(true);
            if (secondary) {
                label->setProperty("qaflSecondary", true);
            }
            return label;
        }

        // The information icon follows the palette when the theme changes.
        class NoteIcon : public QLabel
        {
        public:
            explicit NoteIcon(QWidget* parent)
                : QLabel(parent)
            {
                setFixedSize(Metrics::s(20), Metrics::s(20));
                setAlignment(Qt::AlignCenter);
                refresh();
            }

        protected:
            void changeEvent(QEvent* event) override
            {
                QLabel::changeEvent(event);
                if (event->type() == QEvent::PaletteChange || event->type() == QEvent::StyleChange) {
                    refresh();
                }
            }

        private:
            void refresh()
            {
                setPixmap(icons()->icon("dialog-information").pixmap(Metrics::size(16, 16), devicePixelRatioF()));
            }
        };

        // The "Automatic backups" section. Reads the existing "backup before save" app setting when it
        // is created and writes it only when the wizard is accepted.
        class BackupSection : public QWidget
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::NewVault)

        public:
            explicit BackupSection(QWidget* parent)
                : QWidget(parent)
            {
                setObjectName("qaflBackupSection");
                auto layout = new QVBoxLayout(this);
                layout->setContentsMargins(0, Metrics::s(Metrics::Space1), 0, 0);
                layout->setSpacing(Metrics::s(Metrics::Space2));
                auto title = plainLabel(tr("Automatic backups"));
                title->setObjectName("qaflBackupTitle");
                Type::apply(title, Type::subtitle);
                layout->addWidget(title);
                layout->addWidget(plainLabel(tr("Qafl can keep a safety copy of your vault every time you save."), true));
                m_check = new QCheckBox(tr("Keep a backup copy each time I save (recommended)"), this);
                m_check->setObjectName("qaflBackupCheck");
                m_check->setMinimumHeight(Metrics::s(28));
                layout->addWidget(m_check);
                auto where = plainLabel({}, true);
                where->setObjectName("qaflBackupWhere");
                layout->addWidget(where);
                auto scope = plainLabel(tr("This setting applies to all your vaults on this computer. "
                                           "You can change it later in Settings."),
                                        true);
                scope->setObjectName("qaflBackupScope");
                layout->addWidget(scope);

                m_check->setChecked(config()->get(Config::BackupBeforeSave).toBool());
                m_check->setEnabled(!config()->isManaged(Config::BackupBeforeSave));
                connect(m_check, &QCheckBox::clicked, this, [this] { m_userToggled = true; });
                auto pattern = config()->get(Config::BackupFilePathPattern).toString();
                if (pattern.isEmpty()) {
                    pattern = config()->getDefault(Config::BackupFilePathPattern).toString();
                }
                // An isolated run keeps the file pattern readable inside right-to-left text.
                const auto shown = QStringLiteral("⁨%1⁩").arg(pattern);
                where->setText(QDir::isRelativePath(pattern)
                                   ? tr("Backups are saved next to your vault, named with the pattern %1.").arg(shown)
                                   : tr("Backups are saved using the path pattern %1.").arg(shown));
            }

            void save()
            {
                const bool wanted = m_check->isChecked();
                if (m_check->isEnabled() && config()->get(Config::BackupBeforeSave).toBool() != wanted) {
                    config()->set(Config::BackupBeforeSave, wanted);
                }
            }

            void defaultOnForSyncedVault()
            {
                if (m_check && m_check->isEnabled() && !m_userToggled) {
                    m_check->setChecked(true);
                }
            }

        private:
            QCheckBox* m_check = nullptr;
            bool m_userToggled = false;
        };

        // Calm radio-style choice card for Step 1 vault storage selection.
        class StorageChoiceCard : public QAbstractButton
        {
        public:
            StorageChoiceCard(const QString& title, const QString& subtitle, QWidget* parent = nullptr)
                : QAbstractButton(parent)
                , m_title(title)
                , m_subtitle(subtitle)
            {
                setCheckable(true);
                setFocusPolicy(Qt::StrongFocus);
                setCursor(Qt::PointingHandCursor);
                setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
                setMinimumHeight(Metrics::s(60));
                setText(title);
                setAccessibleName(subtitle.isEmpty() ? title : QStringLiteral("%1 — %2").arg(title, subtitle));
                Qafl::installThemeRefresh(this, [this] { update(); });
            }

            QSize sizeHint() const override
            {
                const QFontMetrics titleFm(Type::bodyStrong());
                const QFontMetrics subFm(Type::caption());
                const int w = qMax(Metrics::s(360),
                                   qMax(titleFm.horizontalAdvance(m_title), subFm.horizontalAdvance(m_subtitle))
                                       + Metrics::s(64));
                const int h = qMax(Metrics::s(60), titleFm.height() + subFm.height() + Metrics::s(26));
                return {w, h};
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing, true);
                const Tokens tok = Qafl::current();
                const bool enabled = isEnabled();
                const bool checked = isChecked();

                QColor fill(checked ? tok.accentSubtle : (underMouse() && enabled ? tok.bgControlHover : tok.bgSurface));
                QColor border(checked ? tok.accent : tok.borderSubtle);
                if (!enabled) {
                    fill = QColor(tok.bgSurfaceAlt);
                    border = QColor(tok.borderSubtle);
                }

                const qreal penW = checked ? 1.5 : 1.0;
                const QRectF cardRect = QRectF(rect()).adjusted(penW, penW, -penW, -penW);
                painter.setBrush(fill);
                painter.setPen(QPen(border, penW));
                painter.drawRoundedRect(
                    cardRect, Metrics::sf(Metrics::RadiusContainer), Metrics::sf(Metrics::RadiusContainer));

                if (hasFocus()) {
                    const qreal ring = Qafl::focusRingWidth(1.5);
                    painter.setBrush(Qt::NoBrush);
                    painter.setPen(QPen(QColor(tok.accent), ring));
                    painter.drawRoundedRect(
                        QRectF(rect()).adjusted(ring, ring, -ring, -ring), Metrics::sf(9.0), Metrics::sf(9.0));
                }

                const auto visual = [this](const QRect& r) { return QStyle::visualRect(layoutDirection(), rect(), r); };
                const int pad = 12;
                const int radioSize = 16;
                const QRect radioRect = visual(QRect(pad, (height() - radioSize) / 2, radioSize, radioSize));
                painter.setBrush(checked ? QBrush(QColor(tok.accent)) : QBrush(Qt::NoBrush));
                painter.setPen(QPen(QColor(enabled ? (checked ? tok.accent : tok.borderStrong) : tok.textDisabled), 1.5));
                painter.drawEllipse(QRectF(radioRect).adjusted(
                    Metrics::sf(0.75), Metrics::sf(0.75), Metrics::sf(-0.75), Metrics::sf(-0.75)));
                if (checked) {
                    painter.setPen(Qt::NoPen);
                    painter.setBrush(QColor(tok.accentOn));
                    painter.drawEllipse(QRectF(radioRect).adjusted(
                        Metrics::sf(5.0), Metrics::sf(5.0), Metrics::sf(-5.0), Metrics::sf(-5.0)));
                }

                const int textX = pad + radioSize + 12;
                const int textW = qMax(0, width() - textX - pad);
                const QFont titleFont = Type::bodyStrong();
                const QFont subFont = Type::caption();
                const QFontMetrics titleFm(titleFont);
                const QFontMetrics subFm(subFont);
                const int titleH = titleFm.height();
                const int subH = m_subtitle.isEmpty() ? 0 : subFm.height();
                const int totalH = titleH + (subH > 0 ? subH + 3 : 0);
                const int top = (height() - totalH) / 2;

                const Qt::Alignment align = QStyle::visualAlignment(layoutDirection(), Qt::AlignLeading | Qt::AlignVCenter);
                painter.setFont(titleFont);
                painter.setPen(QColor(enabled ? tok.textPrimary : tok.textDisabled));
                painter.drawText(visual(QRect(textX, top, textW, titleH)),
                                 align,
                                 titleFm.elidedText(m_title, Qt::ElideRight, textW));

                if (subH > 0) {
                    painter.setFont(subFont);
                    painter.setPen(QColor(enabled ? tok.textSecondary : tok.textDisabled));
                    painter.drawText(visual(QRect(textX, top + titleH + 3, textW, subH)),
                                     align,
                                     subFm.elidedText(m_subtitle, Qt::ElideRight, textW));
                }
            }

        private:
            QString m_title;
            QString m_subtitle;
        };

        struct DetectedFolderItem
        {
            QString providerName;
            QString rootPath;
        };

        QList<DetectedFolderItem> detectSyncFoldersForWizard()
        {
            QList<DetectedFolderItem> out;
#ifdef KPXC_FEATURE_NETWORK
            const auto detected = Qafl::Cloud::CloudSyncManager::detectCloudFolders();
            for (const auto& folder : detected) {
                out.append({folder.providerName, folder.rootPath});
            }
#else
            const QString home = QDir::homePath();
            const struct
            {
                const char* label;
                QString path;
            } candidates[] = {
                {"OneDrive", qEnvironmentVariable("OneDrive").isEmpty() ? home + QStringLiteral("/OneDrive")
                                                                        : qEnvironmentVariable("OneDrive")},
                {"Dropbox", home + QStringLiteral("/Dropbox")},
                {"Google Drive", home + QStringLiteral("/Google Drive")},
                {"My Drive", home + QStringLiteral("/My Drive")},
            };
            for (const auto& c : candidates) {
                if (!c.path.isEmpty() && QDir(c.path).exists()) {
                    out.append({QLatin1String(c.label), c.path});
                }
            }
#endif
            return out;
        }

        QString defaultVaultDirectory()
        {
            const QString docs = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
            const QString base = docs.isEmpty() ? QDir::homePath() : docs;
            return QDir(base).filePath(QStringLiteral("Qafl"));
        }

        bool isRfc1918Host(const QString& host)
        {
            QHostAddress addr;
            if (!addr.setAddress(host)) {
                return false;
            }
            const quint32 ip = addr.toIPv4Address();
            if (ip == 0) {
                return false;
            }
            return ((ip & 0xFF000000u) == 0x0A000000u)
                   || ((ip & 0xFFF00000u) == 0xAC100000u)
                   || ((ip & 0xFFFF0000u) == 0xC0A80000u);
        }

        // Step 1 storage selector: Local PC, Detected Sync Folder (1-click), or Connect Cloud Account.
        class StorageSection : public QWidget
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::NewVault)

        public:
            enum Mode
            {
                Local = 0,
                SyncFolder = 1,
                CloudAccount = 2,
            };

            explicit StorageSection(NewDatabaseWizard* wizard, QWidget* parent = nullptr)
                : QWidget(parent)
                , m_wizard(wizard)
            {
                setObjectName(QStringLiteral("qaflStorageSection"));
                setProperty("qaflIsStorageSection", true);
                auto* layout = new QVBoxLayout(this);
                layout->setContentsMargins(0, Metrics::s(Metrics::Space3), 0, 0);
                layout->setSpacing(Metrics::s(Metrics::Space2));

                auto* title = plainLabel(tr("Where to keep your vault"));
                title->setObjectName(QStringLiteral("qaflStorageTitle"));
                Type::apply(title, Type::subtitle);
                layout->addWidget(title);

                auto* intro = plainLabel(
                    tr("Choose whether to keep this vault on this PC only or sync it automatically to your cloud."),
                    true);
                intro->setObjectName(QStringLiteral("qaflStorageIntro"));
                Type::apply(intro, Type::caption);
                layout->addWidget(intro);

                m_group = new QButtonGroup(this);
                m_group->setExclusive(true);

                m_localBtn = new StorageChoiceCard(
                    tr("This PC (Local)"),
                    tr("Keep your vault on this device only. You can enable cloud sync anytime in Settings."),
                    this);
                m_localBtn->setObjectName(QStringLiteral("qaflStorageLocal"));
                m_localBtn->setChecked(true);
                m_group->addButton(m_localBtn, Local);
                layout->addWidget(m_localBtn);

                const QList<DetectedFolderItem> folders = detectSyncFoldersForWizard();
                QStringList folderNames;
                for (const auto& f : folders) {
                    if (!folderNames.contains(f.providerName)) {
                        folderNames.append(f.providerName);
                    }
                }
                const QString folderTitle = folders.size() == 1
                                                ? tr("Detected sync folder (%1)").arg(folders.constFirst().providerName)
                                                : tr("Detected sync folder");
                const QString folderSub = folders.isEmpty()
                                              ? tr("No OneDrive, Dropbox, or Google Drive folder was found on this PC.")
                                              : tr("1-click sync via %1. Works across devices with KeePassDX or Strongbox.")
                                                    .arg(folderNames.join(QStringLiteral(", ")));
                m_syncFolderBtn = new StorageChoiceCard(folderTitle, folderSub, this);
                m_syncFolderBtn->setObjectName(QStringLiteral("qaflStorageSyncFolder"));
                m_syncFolderBtn->setEnabled(!folders.isEmpty());
                // A choice that cannot be made only asks to be understood.
                m_syncFolderBtn->setVisible(!folders.isEmpty());
                m_group->addButton(m_syncFolderBtn, SyncFolder);
                layout->addWidget(m_syncFolderBtn);

                m_folderPickerWrap = new QWidget(this);
                m_folderPickerWrap->setObjectName(QStringLiteral("qaflStorageFolderWrap"));
                auto* folderWrapLayout = new QVBoxLayout(m_folderPickerWrap);
                folderWrapLayout->setContentsMargins(Metrics::s(Metrics::Space6), 0, 0, Metrics::s(Metrics::Space1));
                folderWrapLayout->setSpacing(Metrics::s(Metrics::Space1));
                m_folderCombo = new QComboBox(m_folderPickerWrap);
                m_folderCombo->setObjectName(QStringLiteral("qaflStorageFolderCombo"));
                m_folderCombo->setAccessibleName(tr("Detected sync folder"));
                m_folderCombo->setAccessibleDescription(
                    tr("Choose which desktop-synced folder will store your new encrypted vault."));
                for (const auto& f : folders) {
                    m_folderCombo->addItem(
                        QStringLiteral("%1 — %2").arg(f.providerName, Qafl::isolateLtr(QDir::toNativeSeparators(f.rootPath))),
                        f.rootPath);
                }
                folderWrapLayout->addWidget(m_folderCombo);
                m_folderPickerWrap->setVisible(false);
                layout->addWidget(m_folderPickerWrap);

                m_cloudBtn = new StorageChoiceCard(
                    tr("Connect cloud account"),
                    tr("Zero-knowledge sync with Google Drive, Dropbox, or WebDAV / Nextcloud."),
                    this);
                m_cloudBtn->setObjectName(QStringLiteral("qaflStorageCloud"));
                m_group->addButton(m_cloudBtn, CloudAccount);
                layout->addWidget(m_cloudBtn);

                m_cloudPickerWrap = new QWidget(this);
                m_cloudPickerWrap->setObjectName(QStringLiteral("qaflStorageCloudWrap"));
                auto* cloudWrapLayout = new QVBoxLayout(m_cloudPickerWrap);
                cloudWrapLayout->setContentsMargins(
                    Metrics::s(Metrics::Space6), Metrics::s(Metrics::Space1), 0, Metrics::s(Metrics::Space1));
                cloudWrapLayout->setSpacing(Metrics::s(Metrics::Space2));

                m_providerCombo = new QComboBox(m_cloudPickerWrap);
                m_providerCombo->setObjectName(QStringLiteral("qaflStorageProviderCombo"));
                m_providerCombo->setAccessibleName(tr("Cloud provider"));
                m_providerCombo->setAccessibleDescription(
                    tr("Choose Google Drive, Dropbox, or WebDAV / Nextcloud for zero-knowledge vault sync."));
                m_providerCombo->addItem(tr("Google Drive"), QStringLiteral("gdrive"));
                m_providerCombo->addItem(tr("Dropbox"), QStringLiteral("dropbox"));
                m_providerCombo->addItem(tr("WebDAV / Nextcloud"), QStringLiteral("webdav"));
                cloudWrapLayout->addWidget(m_providerCombo);

#ifdef KPXC_FEATURE_NETWORK
                // Cloud storage sub-mode: Cloud + Local (Recommended) vs Cloud only
                auto* subModeGroup = new QButtonGroup(m_cloudPickerWrap);
                m_cloudLocalRadio = new QRadioButton(tr("Cloud + Local (Recommended)"), m_cloudPickerWrap);
                m_cloudLocalRadio->setObjectName(QStringLiteral("qaflNewVaultCloudLocalRadio"));
                m_cloudLocalRadio->setChecked(true);
                m_cloudLocalRadio->setAccessibleName(tr("Cloud + Local (Recommended)"));
                m_cloudLocalRadio->setAccessibleDescription(
                    tr("Save a local copy for instant offline access and sync automatically to your cloud."));
                Type::apply(m_cloudLocalRadio, Type::body);

                m_localDirWrap = new QWidget(m_cloudPickerWrap);
                auto* localDirRow = new QHBoxLayout(m_localDirWrap);
                localDirRow->setContentsMargins(Metrics::s(22), 0, 0, 0);
                localDirRow->setSpacing(Metrics::s(6));
                auto* localDirLabel = plainLabel(tr("Local folder"), true);
                Type::apply(localDirLabel, Type::caption);
                m_localDirEdit = new QLineEdit(QDir::toNativeSeparators(defaultVaultDirectory()), m_localDirWrap);
                m_localDirEdit->setObjectName(QStringLiteral("qaflNewVaultLocalDirEdit"));
                m_localDirEdit->setAccessibleName(tr("Local folder"));
                m_localDirEdit->setAccessibleDescription(
                    tr("Folder on this PC where Qafl saves your synced local vault copy."));
                Qafl::setLtrText(m_localDirEdit);
                auto* browseLocalBtn = new QPushButton(tr("Change…"), m_localDirWrap);
                browseLocalBtn->setObjectName(QStringLiteral("qaflNewVaultBrowseLocalDir"));
                browseLocalBtn->setProperty("qaflSecondaryButton", true);
                browseLocalBtn->setAutoDefault(false);
                browseLocalBtn->setAccessibleName(tr("Change local folder"));
                browseLocalBtn->setAccessibleDescription(
                    tr("Pick a different folder on this PC for your synced vault copy."));
                localDirRow->addWidget(localDirLabel);
                localDirRow->addWidget(m_localDirEdit, 1);
                localDirRow->addWidget(browseLocalBtn);

                m_cloudOnlyRadio = new QRadioButton(tr("Cloud only"), m_cloudPickerWrap);
                m_cloudOnlyRadio->setObjectName(QStringLiteral("qaflNewVaultCloudOnlyRadio"));
                m_cloudOnlyRadio->setAccessibleName(tr("Cloud only"));
                m_cloudOnlyRadio->setAccessibleDescription(
                    tr("Store this vault in your cloud and wipe temporary local cache whenever you lock or close."));
                Type::apply(m_cloudOnlyRadio, Type::body);

                auto* cloudOnlyHint = plainLabel(
                    tr("No permanent local file is kept; temporary cache is wiped when you lock or close Qafl."),
                    true);
                cloudOnlyHint->setContentsMargins(Metrics::s(22), 0, 0, 0);
                Type::apply(cloudOnlyHint, Type::caption);

                subModeGroup->addButton(m_cloudLocalRadio, 0);
                subModeGroup->addButton(m_cloudOnlyRadio, 1);
                cloudWrapLayout->addWidget(m_cloudLocalRadio);
                cloudWrapLayout->addWidget(m_localDirWrap);
                cloudWrapLayout->addWidget(m_cloudOnlyRadio);
                cloudWrapLayout->addWidget(cloudOnlyHint);

                connect(m_cloudLocalRadio, &QRadioButton::toggled, m_localDirWrap, &QWidget::setVisible);
                connect(browseLocalBtn, &QPushButton::clicked, this, [this]() {
                    const QString start = m_localDirEdit->text().trimmed().isEmpty()
                                              ? defaultVaultDirectory()
                                              : m_localDirEdit->text().trimmed();
                    const QString picked = QFileDialog::getExistingDirectory(
                        this,
                        tr("Choose local folder for synced vault"),
                        QFileInfo::exists(start) ? start : QDir::homePath());
                    if (!picked.isEmpty()) {
                        m_localDirEdit->setText(QDir::toNativeSeparators(picked));
                    }
                });

                // Inline provider auth stack (Page 0: OAuth, Page 1: WebDAV)
                m_authStack = new QStackedWidget(m_cloudPickerWrap);
                m_authStack->setObjectName(QStringLiteral("qaflNewVaultAuthStack"));

                auto* oauthPage = new QWidget(m_authStack);
                auto* oauthLayout = new QVBoxLayout(oauthPage);
                oauthLayout->setContentsMargins(0, Metrics::s(2), 0, 0);
                oauthLayout->setSpacing(Metrics::s(6));

                m_oauthStatus = plainLabel({}, true);
                m_oauthStatus->setObjectName(QStringLiteral("qaflNewVaultOAuthStatus"));
                Type::apply(m_oauthStatus, Type::caption);
                oauthLayout->addWidget(m_oauthStatus);

                auto* oauthBtnRow = new QHBoxLayout();
                oauthBtnRow->setContentsMargins(0, 0, 0, 0);
                oauthBtnRow->setSpacing(Metrics::s(Metrics::Space2));
                m_oauthSignInBtn = new QPushButton(tr("Sign in with browser…"), oauthPage);
                m_oauthSignInBtn->setObjectName(QStringLiteral("qaflNewVaultOAuthSignIn"));
                m_oauthSignInBtn->setProperty("qaflDialogAction", QStringLiteral("primary"));
                m_oauthSignInBtn->setAutoDefault(false);
                m_oauthSignInBtn->setAccessibleName(tr("Sign in with browser"));
                m_oauthSignInBtn->setAccessibleDescription(
                    tr("Connect your cloud account now via OAuth 2.0 + PKCE."));

                m_oauthCancelBtn = new QPushButton(tr("Cancel sign-in"), oauthPage);
                m_oauthCancelBtn->setObjectName(QStringLiteral("qaflNewVaultOAuthCancel"));
                m_oauthCancelBtn->setProperty("qaflSecondaryButton", true);
                m_oauthCancelBtn->setAutoDefault(false);
                m_oauthCancelBtn->setAccessibleName(tr("Cancel sign-in"));
                m_oauthCancelBtn->setAccessibleDescription(tr("Cancel the in-progress browser sign-in."));
                m_oauthCancelBtn->hide();

                m_oauthCustomToggle = new QPushButton(tr("Use custom OAuth app"), oauthPage);
                m_oauthCustomToggle->setObjectName(QStringLiteral("qaflNewVaultOAuthCustomToggle"));
                m_oauthCustomToggle->setProperty("qaflLinkButton", true);
                m_oauthCustomToggle->setCheckable(true);
                m_oauthCustomToggle->setAutoDefault(false);
                m_oauthCustomToggle->setCursor(Qt::PointingHandCursor);
                m_oauthCustomToggle->setAccessibleName(tr("Use custom OAuth app"));
                m_oauthCustomToggle->setAccessibleDescription(
                    tr("Configure a custom OAuth Desktop Client ID and Client Secret."));

                oauthBtnRow->addWidget(m_oauthSignInBtn);
                oauthBtnRow->addWidget(m_oauthCancelBtn);
                oauthBtnRow->addStretch(1);
                oauthBtnRow->addWidget(m_oauthCustomToggle);
                oauthLayout->addLayout(oauthBtnRow);

                m_oauthCustomWrap = new QWidget(oauthPage);
                auto* customLayout = new QVBoxLayout(m_oauthCustomWrap);
                customLayout->setContentsMargins(0, Metrics::s(2), 0, 0);
                customLayout->setSpacing(Metrics::s(6));
                m_clientIdEdit = new QLineEdit(m_oauthCustomWrap);
                m_clientIdEdit->setObjectName(QStringLiteral("qaflNewVaultClientId"));
                m_clientIdEdit->setPlaceholderText(tr("Custom OAuth Desktop Client ID (optional if built in)"));
                m_clientIdEdit->setAccessibleName(m_clientIdEdit->placeholderText());
                m_clientIdEdit->setAccessibleDescription(
                    tr("Optional OAuth Desktop Client ID for signing in to this cloud provider."));
                Qafl::setLtrText(m_clientIdEdit);
                m_clientSecretEdit = new QLineEdit(m_oauthCustomWrap);
                m_clientSecretEdit->setObjectName(QStringLiteral("qaflNewVaultClientSecret"));
                m_clientSecretEdit->setEchoMode(QLineEdit::Password);
                m_clientSecretEdit->setPlaceholderText(
                    tr("OAuth Desktop Client Secret (required by Google Desktop OAuth)"));
                m_clientSecretEdit->setAccessibleName(m_clientSecretEdit->placeholderText());
                m_clientSecretEdit->setAccessibleDescription(
                    tr("Stored encrypted with Windows DPAPI and never written to qafl.ini."));
                Qafl::setLtrText(m_clientSecretEdit);
                customLayout->addWidget(m_clientIdEdit);
                customLayout->addWidget(m_clientSecretEdit);
                m_oauthCustomWrap->hide();
                oauthLayout->addWidget(m_oauthCustomWrap);
                connect(m_oauthCustomToggle, &QPushButton::toggled, m_oauthCustomWrap, &QWidget::setVisible);
                m_authStack->addWidget(oauthPage);

                auto* webdavPage = new QWidget(m_authStack);
                auto* webdavLayout = new QVBoxLayout(webdavPage);
                webdavLayout->setContentsMargins(0, Metrics::s(2), 0, 0);
                webdavLayout->setSpacing(Metrics::s(6));
                m_webdavUrlEdit = new QLineEdit(webdavPage);
                m_webdavUrlEdit->setObjectName(QStringLiteral("qaflNewVaultWebDavUrl"));
                m_webdavUrlEdit->setPlaceholderText(
                    QStringLiteral("https://cloud.example.com/remote.php/dav/files/user/Qafl/"));
                m_webdavUrlEdit->setAccessibleName(tr("WebDAV folder URL"));
                m_webdavUrlEdit->setAccessibleDescription(
                    tr("HTTPS URL of the WebDAV or Nextcloud folder where your vault will sync."));
                Qafl::setLtrText(m_webdavUrlEdit);
                auto* webdavCredRow = new QHBoxLayout();
                webdavCredRow->setContentsMargins(0, 0, 0, 0);
                webdavCredRow->setSpacing(Metrics::s(6));
                m_webdavUserEdit = new QLineEdit(webdavPage);
                m_webdavUserEdit->setObjectName(QStringLiteral("qaflNewVaultWebDavUser"));
                m_webdavUserEdit->setPlaceholderText(tr("Username"));
                m_webdavUserEdit->setAccessibleName(tr("Username"));
                m_webdavUserEdit->setAccessibleDescription(tr("WebDAV account username."));
                Qafl::setLtrText(m_webdavUserEdit);
                m_webdavPassEdit = new QLineEdit(webdavPage);
                m_webdavPassEdit->setObjectName(QStringLiteral("qaflNewVaultWebDavPass"));
                m_webdavPassEdit->setEchoMode(QLineEdit::Password);
                m_webdavPassEdit->setPlaceholderText(tr("App password"));
                m_webdavPassEdit->setAccessibleName(tr("App password"));
                m_webdavPassEdit->setAccessibleDescription(
                    tr("WebDAV app password, stored encrypted with Windows DPAPI."));
                Qafl::setLtrText(m_webdavPassEdit);
                webdavCredRow->addWidget(m_webdavUserEdit, 1);
                webdavCredRow->addWidget(m_webdavPassEdit, 1);
                webdavLayout->addWidget(m_webdavUrlEdit);
                webdavLayout->addLayout(webdavCredRow);
                m_authStack->addWidget(webdavPage);

                cloudWrapLayout->addWidget(m_authStack);

                m_cloudFeedback = plainLabel({}, true);
                m_cloudFeedback->setObjectName(QStringLiteral("qaflNewVaultCloudFeedback"));
                Type::apply(m_cloudFeedback, Type::caption);
                m_cloudFeedback->hide();
                cloudWrapLayout->addWidget(m_cloudFeedback);

                connect(m_oauthSignInBtn, &QPushButton::clicked, this, [this]() { startInlineOAuth(); });
                connect(m_oauthCancelBtn, &QPushButton::clicked, this, [this]() { cancelInlineOAuth(); });
                connect(m_webdavUrlEdit, &QLineEdit::textChanged, this, [this]() {
                    const QUrl u(m_webdavUrlEdit->text().trimmed());
                    if (!u.userInfo().isEmpty()) {
                        setCloudFeedback(
                            tr("Do not include username or password in the WebDAV URL; enter them in the fields below."));
                    } else {
                        setCloudFeedback({});
                    }
                    notifyReadyState();
                });
#else
                auto* cloudNote = plainLabel(
                    tr("Network cloud sync is disabled in this build."),
                    true);
                cloudNote->setObjectName(QStringLiteral("qaflStorageCloudNote"));
                Type::apply(cloudNote, Type::caption);
                cloudWrapLayout->addWidget(cloudNote);
#endif
                m_cloudPickerWrap->setVisible(false);
                layout->addWidget(m_cloudPickerWrap);

                const auto syncProperties = [this]() {
                    updateWizardProperties();
                    notifyReadyState();
                };
                connect(m_group, &QButtonGroup::idClicked, this, [this](int id) {
                    m_folderPickerWrap->setVisible(id == SyncFolder && m_folderCombo->count() > 0);
                    m_cloudPickerWrap->setVisible(id == CloudAccount);
#ifdef KPXC_FEATURE_NETWORK
                    if (id == CloudAccount) {
                        refreshCloudProviderUi();
                    } else {
                        cancelInlineOAuth();
                    }
#endif
                    updateWizardProperties();
                    notifyReadyState();
                    if (id != Local && m_onSyncSelected) {
                        m_onSyncSelected();
                    }
                });
                connect(m_folderCombo, &QComboBox::currentIndexChanged, this, syncProperties);
                connect(m_providerCombo, &QComboBox::currentIndexChanged, this, [this]() {
#ifdef KPXC_FEATURE_NETWORK
                    refreshCloudProviderUi();
#endif
                    updateWizardProperties();
                    notifyReadyState();
                });
                updateWizardProperties();
            }

            ~StorageSection() override
            {
#ifdef KPXC_FEATURE_NETWORK
                cancelInlineOAuth();
                m_oauthTokens.clear();
                if (m_clientSecretEdit) {
                    m_clientSecretEdit->clear();
                }
                if (m_webdavPassEdit) {
                    m_webdavPassEdit->clear();
                }
#endif
            }

            void setOnSyncSelected(std::function<void()> cb)
            {
                m_onSyncSelected = std::move(cb);
            }

            void setOnReadyChanged(std::function<void()> cb)
            {
                m_onReadyChanged = std::move(cb);
            }

            bool isReadyToContinue() const
            {
                const int mode = m_group->checkedId();
                if (mode != CloudAccount) {
                    return true;
                }
#ifdef KPXC_FEATURE_NETWORK
                const auto kind = selectedCloudProvider();
                if (kind == Qafl::Cloud::ProviderType::WebDav) {
                    const QString raw = m_webdavUrlEdit ? m_webdavUrlEdit->text().trimmed() : QString();
                    const QUrl u(raw);
                    if (!u.isValid() || raw.isEmpty() || !u.userInfo().isEmpty()) {
                        return false;
                    }
                    if (u.scheme().compare(QLatin1String("https"), Qt::CaseInsensitive) == 0) {
                        return true;
                    }
                    return u.scheme().compare(QLatin1String("http"), Qt::CaseInsensitive) == 0
                           && isRfc1918Host(u.host());
                }
                return m_hasOAuthTokens;
#else
                return false;
#endif
            }

            void applyOnAccepted() const
            {
                if (!m_wizard) {
                    return;
                }
                const int mode = m_group->checkedId();
                if (mode == SyncFolder) {
                    const QString folderPath = m_folderCombo->currentData().toString();
                    if (!folderPath.isEmpty() && QDir(folderPath).exists()) {
                        FileDialog::saveLastDir(QStringLiteral("db"), folderPath);
                    }
                }
            }

#ifdef KPXC_FEATURE_NETWORK
            Qafl::NewVault::CreationIntent buildIntent() const
            {
                Qafl::NewVault::CreationIntent intent;
                const int mode = m_group->checkedId();
                if (mode == SyncFolder) {
                    const QString folderPath = m_folderCombo->currentData().toString();
                    if (!folderPath.isEmpty()) {
                        intent.storageMode = Qafl::Cloud::StorageMode::CloudAndLocal;
                        intent.provider = Qafl::Cloud::ProviderType::SyncedFolder;
                        const QString detected = Qafl::Cloud::SyncedFolderProvider::detectProviderForPath(folderPath);
                        intent.displayProvider = detected.isEmpty() ? tr("Synced Folder") : detected;
                        intent.localDirectory = QDir(folderPath).filePath(QStringLiteral("Qafl"));
                    }
                    return intent;
                }
                if (mode == CloudAccount) {
                    const auto kind = selectedCloudProvider();
                    intent.provider = kind;
                    intent.displayProvider = Qafl::Cloud::providerDisplayName(kind);
                    intent.storageMode = (m_cloudOnlyRadio && m_cloudOnlyRadio->isChecked())
                                             ? Qafl::Cloud::StorageMode::CloudOnly
                                             : Qafl::Cloud::StorageMode::CloudAndLocal;
                    if (intent.storageMode == Qafl::Cloud::StorageMode::CloudAndLocal) {
                        const QString customDir = m_localDirEdit ? m_localDirEdit->text().trimmed() : QString();
                        intent.localDirectory = customDir.isEmpty() ? defaultVaultDirectory() : customDir;
                    }
                    if (kind == Qafl::Cloud::ProviderType::WebDav) {
                        const QString raw = m_webdavUrlEdit ? m_webdavUrlEdit->text().trimmed() : QString();
                        QUrl u(raw);
                        if (!u.userInfo().isEmpty()) {
                            u.setUserInfo(QString());
                        }
                        intent.remoteUrl = u.toString();
                        intent.username = m_webdavUserEdit ? m_webdavUserEdit->text().trimmed() : QString();
                        intent.allowInsecureLanHttp =
                            u.scheme().compare(QLatin1String("http"), Qt::CaseInsensitive) == 0
                            && isRfc1918Host(u.host());
                        intent.tokens.password = m_webdavPassEdit ? m_webdavPassEdit->text().toUtf8() : QByteArray();
                        intent.hasTokens = true;
                    } else {
                        intent.customClientId = m_activeCustomClientId;
                        intent.tokens = m_oauthTokens;
                        intent.hasTokens = m_hasOAuthTokens;
                    }
                }
                return intent;
            }
#endif

        private:
            void notifyReadyState()
            {
                if (m_onReadyChanged) {
                    m_onReadyChanged();
                }
            }

#ifdef KPXC_FEATURE_NETWORK
            Qafl::Cloud::ProviderType selectedCloudProvider() const
            {
                const QString key = m_providerCombo->currentData().toString();
                if (key == QLatin1String("dropbox")) {
                    return Qafl::Cloud::ProviderType::Dropbox;
                }
                if (key == QLatin1String("webdav")) {
                    return Qafl::Cloud::ProviderType::WebDav;
                }
                return Qafl::Cloud::ProviderType::GoogleDrive;
            }

            void setCloudFeedback(const QString& text)
            {
                if (!m_cloudFeedback) {
                    return;
                }
                if (text.trimmed().isEmpty()) {
                    m_cloudFeedback->clear();
                    m_cloudFeedback->hide();
                } else {
                    m_cloudFeedback->setText(text);
                    m_cloudFeedback->show();
                }
            }

            void cancelInlineOAuth()
            {
                if (m_activeOAuth) {
                    m_activeOAuth->cancel();
                    m_activeOAuth->deleteLater();
                    m_activeOAuth.clear();
                }
                if (m_oauthCancelBtn) {
                    m_oauthCancelBtn->hide();
                }
                if (m_oauthSignInBtn) {
                    m_oauthSignInBtn->setEnabled(true);
                }
            }

            void refreshCloudProviderUi()
            {
                cancelInlineOAuth();
                setCloudFeedback({});
                m_oauthTokens.clear();
                m_hasOAuthTokens = false;
                m_activeCustomClientId.clear();

                const auto kind = selectedCloudProvider();
                if (kind == Qafl::Cloud::ProviderType::WebDav) {
                    m_authStack->setCurrentIndex(1);
                    return;
                }
                m_authStack->setCurrentIndex(0);

                const QString name = Qafl::Cloud::providerDisplayName(kind);
                bool hasBundledId = false;
                if (kind == Qafl::Cloud::ProviderType::GoogleDrive) {
                    hasBundledId = !Qafl::Cloud::GoogleDriveProvider::effectiveClientId().isEmpty();
                } else if (kind == Qafl::Cloud::ProviderType::Dropbox) {
                    hasBundledId = !Qafl::Cloud::DropboxProvider::effectiveClientId().isEmpty();
                }
                m_clientSecretEdit->setVisible(kind == Qafl::Cloud::ProviderType::GoogleDrive
                                               || m_oauthCustomToggle->isChecked());
                {
                    const QSignalBlocker b(m_oauthCustomToggle);
                    m_oauthCustomToggle->setChecked(!hasBundledId);
                    m_oauthCustomWrap->setVisible(!hasBundledId);
                }

                QString reusedClientId;
                const auto reused = Qafl::Cloud::CloudSyncManager::instance()->findReusableTokensForProvider(
                    kind, &reusedClientId);
                if (reused.has_value()) {
                    m_oauthTokens = *reused;
                    m_hasOAuthTokens = true;
                    m_activeCustomClientId = reusedClientId;
                    m_oauthStatus->setText(tr("Signed in with your saved %1 account — ready to create and sync.").arg(name));
                    m_oauthSignInBtn->setText(tr("Switch %1 account…").arg(name));
                    m_oauthSignInBtn->setProperty("qaflDialogAction", QVariant());
                    m_oauthSignInBtn->setProperty("qaflSecondaryButton", true);
                } else {
                    m_oauthStatus->setText(
                        tr("Sign in to %1 first so Qafl can create and sync your vault immediately.").arg(name));
                    m_oauthSignInBtn->setText(tr("Sign in to %1…").arg(name));
                    m_oauthSignInBtn->setProperty("qaflSecondaryButton", false);
                    m_oauthSignInBtn->setProperty("qaflDialogAction", QStringLiteral("primary"));
                }
                Qafl::repolish(m_oauthSignInBtn);
            }

            void startInlineOAuth()
            {
                const auto kind = selectedCloudProvider();
                if (kind != Qafl::Cloud::ProviderType::GoogleDrive && kind != Qafl::Cloud::ProviderType::Dropbox) {
                    return;
                }
                cancelInlineOAuth();

                const QString customId = m_clientIdEdit->text().trimmed();
                const QByteArray customSecret = m_clientSecretEdit->text().trimmed().toUtf8();
                Qafl::Cloud::OAuthEndpointConfig cfg;
                if (kind == Qafl::Cloud::ProviderType::GoogleDrive) {
                    cfg = Qafl::Cloud::GoogleDriveProvider::oauthConfig(customId, customSecret);
                } else {
                    cfg = Qafl::Cloud::DropboxProvider::oauthConfig(customId, customSecret);
                }
                if (cfg.clientId.isEmpty()) {
                    m_oauthCustomToggle->setChecked(true);
                    setCloudFeedback(tr("Enter an OAuth Desktop Client ID above to sign in with %1.")
                                         .arg(Qafl::Cloud::providerDisplayName(kind)));
                    return;
                }
                if (kind == Qafl::Cloud::ProviderType::GoogleDrive && cfg.clientSecret.isEmpty()) {
                    m_oauthCustomToggle->setChecked(true);
                    setCloudFeedback(tr("Google Desktop OAuth requires both Client ID and Client Secret."));
                    return;
                }

                auto* mgr = Qafl::Cloud::CloudSyncManager::instance();
                auto* flow = new Qafl::Cloud::OAuthLoopback(mgr->networkAccessManager(), this);
                m_activeOAuth = flow;
                m_oauthSignInBtn->setEnabled(false);
                m_oauthCancelBtn->show();

                QPointer<StorageSection> self(this);
                connect(flow,
                        &Qafl::Cloud::OAuthLoopback::completed,
                        this,
                        [self, flow, kind, customId](const Qafl::Cloud::OAuthTokenSet& tokens) {
                            if (!self) {
                                return;
                            }
                            if (self->m_activeOAuth == flow) {
                                self->m_activeOAuth.clear();
                            }
                            flow->deleteLater();
                            self->m_oauthCancelBtn->hide();
                            self->m_oauthSignInBtn->setEnabled(true);
                            self->m_clientSecretEdit->clear();
                            if (self->selectedCloudProvider() != kind) {
                                return;
                            }
                            self->m_oauthTokens = tokens;
                            self->m_hasOAuthTokens = true;
                            self->m_activeCustomClientId = customId;
                            const QString name = Qafl::Cloud::providerDisplayName(kind);
                            self->m_oauthStatus->setText(
                                tr("Signed in to %1 — ready to create and sync.").arg(name));
                            self->m_oauthSignInBtn->setText(tr("Switch %1 account…").arg(name));
                            self->m_oauthSignInBtn->setProperty("qaflDialogAction", QVariant());
                            self->m_oauthSignInBtn->setProperty("qaflSecondaryButton", true);
                            Qafl::repolish(self->m_oauthSignInBtn);
                            self->setCloudFeedback({});
                            self->notifyReadyState();
                        });
                connect(flow, &Qafl::Cloud::OAuthLoopback::failed, this, [self, flow](const QString& err) {
                    if (!self) {
                        return;
                    }
                    if (self->m_activeOAuth == flow) {
                        self->m_activeOAuth.clear();
                    }
                    flow->deleteLater();
                    self->m_oauthCancelBtn->hide();
                    self->m_oauthSignInBtn->setEnabled(true);
                    self->setCloudFeedback(err);
                    self->notifyReadyState();
                });

                QString startErr;
                if (!flow->startAuthorization(cfg, &startErr)) {
                    m_activeOAuth.clear();
                    flow->deleteLater();
                    m_oauthCancelBtn->hide();
                    m_oauthSignInBtn->setEnabled(true);
                    setCloudFeedback(startErr);
                    return;
                }
                setCloudFeedback(tr("Waiting for browser sign-in… complete authorization in your browser."));
            }
#endif

            void updateWizardProperties()
            {
                if (!m_wizard) {
                    return;
                }
                const int mode = m_group->checkedId();
                if (mode == SyncFolder) {
                    m_wizard->setProperty("qaflStorageMode", QStringLiteral("sync_folder"));
                    m_wizard->setProperty("qaflPreferredSaveDir", m_folderCombo->currentData().toString());
                    m_wizard->setProperty("qaflPreferredCloudProvider", QString());
                } else if (mode == CloudAccount) {
                    m_wizard->setProperty("qaflStorageMode", QStringLiteral("cloud"));
                    m_wizard->setProperty("qaflPreferredSaveDir", QString());
                    m_wizard->setProperty("qaflPreferredCloudProvider", m_providerCombo->currentData().toString());
                } else {
                    m_wizard->setProperty("qaflStorageMode", QStringLiteral("local"));
                    m_wizard->setProperty("qaflPreferredSaveDir", QString());
                    m_wizard->setProperty("qaflPreferredCloudProvider", QString());
                }
            }

            NewDatabaseWizard* m_wizard = nullptr;
            QButtonGroup* m_group = nullptr;
            StorageChoiceCard* m_localBtn = nullptr;
            StorageChoiceCard* m_syncFolderBtn = nullptr;
            StorageChoiceCard* m_cloudBtn = nullptr;
            QWidget* m_folderPickerWrap = nullptr;
            QComboBox* m_folderCombo = nullptr;
            QWidget* m_cloudPickerWrap = nullptr;
            QComboBox* m_providerCombo = nullptr;
#ifdef KPXC_FEATURE_NETWORK
            QRadioButton* m_cloudLocalRadio = nullptr;
            QRadioButton* m_cloudOnlyRadio = nullptr;
            QWidget* m_localDirWrap = nullptr;
            QLineEdit* m_localDirEdit = nullptr;
            QStackedWidget* m_authStack = nullptr;
            QLabel* m_oauthStatus = nullptr;
            QPushButton* m_oauthSignInBtn = nullptr;
            QPushButton* m_oauthCancelBtn = nullptr;
            QPushButton* m_oauthCustomToggle = nullptr;
            QWidget* m_oauthCustomWrap = nullptr;
            QLineEdit* m_clientIdEdit = nullptr;
            QLineEdit* m_clientSecretEdit = nullptr;
            QLineEdit* m_webdavUrlEdit = nullptr;
            QLineEdit* m_webdavUserEdit = nullptr;
            QLineEdit* m_webdavPassEdit = nullptr;
            QLabel* m_cloudFeedback = nullptr;
            QPointer<Qafl::Cloud::OAuthLoopback> m_activeOAuth;
            Qafl::Cloud::OAuthTokenSet m_oauthTokens;
            bool m_hasOAuthTokens = false;
            QString m_activeCustomClientId;
#endif
            std::function<void()> m_onSyncSelected;
            std::function<void()> m_onReadyChanged;
        };

        // Arranges the existing pages and buttons as three steps.
        // Four short bars and a word: how hard the password is to guess.
        class StrengthLine final : public QWidget
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::NewVault)

        public:
            explicit StrengthLine(QWidget* parent)
                : QWidget(parent)
            {
                setObjectName(QStringLiteral("qaflStrengthLine"));
                setFixedHeight(QFontMetrics(Type::caption()).height() + Metrics::s(4));
            }

            void setPassword(const QString& password)
            {
                int bars = 0;
                QString word;
                if (!password.isEmpty()) {
                    switch (PasswordHealth(password).quality()) {
                    case PasswordHealth::Quality::Bad:
                    case PasswordHealth::Quality::Poor:
                        bars = 1;
                        word = tr("Easy to guess. Make it longer.");
                        break;
                    case PasswordHealth::Quality::Weak:
                        bars = 2;
                        word = tr("Almost. A few more characters.");
                        break;
                    case PasswordHealth::Quality::Good:
                        bars = 3;
                        word = tr("Strong");
                        break;
                    case PasswordHealth::Quality::Excellent:
                        bars = 4;
                        word = tr("Very strong");
                        break;
                    }
                }
                if (bars != m_bars || word != m_word) {
                    m_bars = bars;
                    m_word = word;
                    setAccessibleName(word);
                    update();
                }
            }

            bool isStrong() const
            {
                return m_bars >= 3;
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                const auto t = current();
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                painter.setPen(Qt::NoPen);
                const int bar = Metrics::s(28);
                const int gap = Metrics::s(4);
                const int thick = Metrics::s(4);
                const auto visual = [this](const QRect& logical) {
                    return QStyle::visualRect(layoutDirection(), rect(), logical);
                };
                const QColor on(m_bars == 1 ? t.danger : m_bars == 2 ? t.warningIcon : t.accent);
                for (int i = 0; i < 4; ++i) {
                    painter.setBrush(i < m_bars ? on : QColor(t.bgControl));
                    painter.drawRoundedRect(
                        visual(QRect(i * (bar + gap), (height() - thick) / 2, bar, thick)), thick / 2.0, thick / 2.0);
                }
                const int text = 4 * (bar + gap) + Metrics::s(6);
                painter.setFont(Type::caption());
                painter.setPen(QColor(t.textSecondary));
                painter.drawText(visual(QRect(text, 0, width() - text, height())),
                                 QStyle::visualAlignment(layoutDirection(), Qt::AlignLeading) | Qt::AlignVCenter,
                                 QFontMetrics(Type::caption()).elidedText(m_word, Qt::ElideRight, width() - text));
            }

        private:
            int m_bars = 0;
            QString m_word;
        };

        class Flow : public QObject
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::NewVault)

        public:
            explicit Flow(NewDatabaseWizard* wizard)
                : QObject(wizard)
                , m_wizard(wizard)
            {
            }

            void install()
            {
                m_wizard->setWindowTitle(tr("Create a new vault"));
                m_wizard->setPixmap(QWizard::BackgroundPixmap, QPixmap());
                // The sidebar-and-frame layout of the Mac style wastes a third of the width.
                m_wizard->setWizardStyle(QWizard::ClassicStyle);
                m_wizard->setMinimumSize(Metrics::s(620 + DoorWidth), Metrics::s(680));
                m_door = new Door::Side(QString(), QString());
                m_door->setObjectName(QStringLiteral("qaflNewVaultDoor"));
                m_door->surface()->buildLock();
                m_door->standIn(m_wizard, Metrics::s(DoorWidth));
                m_pinTimer.setSingleShot(true);
                m_pinTimer.setInterval(220);
                connect(&m_pinTimer, &QTimer::timeout, this, &Flow::checkPins);
                connect(m_wizard, &QWizard::currentIdChanged, this, &Flow::showStep);
                showStep(NamePage);

                auto name = page(NamePage);
                addHeader(name, tr("Step %1 of %2").arg(1).arg(StepCount), tr("Name your vault"),
                          tr("Give your vault a name. You can change it later."));
                auto storage = polishNamePage(name);

                auto advanced = page(SecurityPage);
                addHeader(advanced, tr("Step %1 of %2").arg(2).arg(StepCount), tr("Security settings"),
                          tr("The recommended settings are already chosen. Only change them if you know what you need."));

                auto password = page(PasswordPage);
                addHeader(password, tr("Step %1 of %2").arg(3).arg(StepCount), tr("Choose your master password"),
                          tr("One password opens your vault. Make it long, and make it yours."));
                auto backups = polishPasswordPage(password);
                if (storage && backups) {
                    storage->setOnSyncSelected([backups] { backups->defaultOnForSyncedVault(); });
                }
                if (storage) {
                    const auto syncNextEnabled = [this, name, storage]() {
                        if (m_wizard->currentId() == NamePage) {
                            if (auto* nextBtn = m_wizard->button(QWizard::NextButton)) {
                                nextBtn->setEnabled(name->isComplete() && storage->isReadyToContinue());
                            }
                        }
                    };
                    storage->setOnReadyChanged(syncNextEnabled);
                    connect(name, &QWizardPage::completeChanged, this, syncNextEnabled);
                    connect(m_wizard, &QWizard::currentIdChanged, this, [syncNextEnabled](int id) {
                        if (id == NamePage) {
                            syncNextEnabled();
                        }
                    });
                }
                connect(m_wizard, &QWizard::currentIdChanged, password, [password](int id) {
                    if (id == PasswordPage) {
                        for (auto edit : password->findChildren<QLineEdit*>("passwordEdit")) {
                            if (auto* field = qobject_cast<PasswordWidget*>(edit->parentWidget())) {
                                edit->setAccessibleName(field->accessibleName());
                            }
                            setLtrText(edit);
                            if (!edit->property("qaflMono").toBool()) {
                                Type::apply(edit, Type::mono);
                                edit->setProperty("qaflMono", true);
                            }
                        }
                    }
                });
                connect(m_wizard, &QDialog::accepted, backups, &BackupSection::save);
                if (storage) {
                    connect(m_wizard, &QDialog::accepted, storage, &StorageSection::applyOnAccepted);
                }

                m_wizard->setButtonText(QWizard::NextButton, tr("Continue"));
                m_wizard->setButtonText(QWizard::FinishButton, tr("Create vault"));
                m_wizard->setButtonText(QWizard::BackButton, tr("Back"));
                m_wizard->setButtonText(QWizard::CancelButton, tr("Cancel"));
            }

        private:
            static constexpr int DoorWidth = 260;

            // The two pins of the lock are the two things a new vault needs: a strong password, and the same
            // one typed again. Until the last step they hang over their empty places in the bolt.
            void showStep(int id)
            {
                if (id == PasswordPage) {
                    m_door->setText(tr("Two pins lock your door"),
                                    tr("The first drops when your password is strong. The second drops when you type it again."));
                    dressPasswordFields();
                    checkPins();
                } else {
                    m_door->setText(tr("Your passwords, behind your own door"),
                                    tr("Free, offline, no account needed. Your passwords stay on this computer."));
                }
            }

            // These fields are made anew each time the page opens.
            void dressPasswordFields()
            {
                auto* enter = page(PasswordPage)->findChild<PasswordWidget*>("enterPasswordEdit");
                auto* repeat = page(PasswordPage)->findChild<PasswordWidget*>("repeatPasswordEdit");
                if (!enter || !repeat || (m_enter == enter && m_repeat == repeat)) {
                    return;
                }
                m_enter = enter;
                m_repeat = repeat;
                enter->setQualityVisible(false);
                auto* form = qobject_cast<QFormLayout*>(enter->parentWidget()->layout());
                if (!form) {
                    return;
                }
                form->setRowWrapPolicy(QFormLayout::WrapAllRows);
                form->setVerticalSpacing(Metrics::s(6));
                const auto label = [form](QWidget* field, const QString& text) {
                    if (auto* above = qobject_cast<QLabel*>(form->labelForField(field))) {
                        above->setText(text);
                        above->setBuddy(field);
                    }
                };
                label(enter, tr("Master password"));
                label(repeat, tr("Type it once more"));
                m_strength = new StrengthLine(enter->parentWidget());
                form->insertRow(1, m_strength);
                // The page has a heading, and one way to leave: the box around the fields said both again.
                for (auto* parent = enter->parentWidget(); parent; parent = parent->parentWidget()) {
                    if (auto* box = qobject_cast<QGroupBox*>(parent)) {
                        if (auto* cancel = box->findChild<QPushButton*>("cancelButton")) {
                            cancel->hide();
                        }
                        box->setTitle(QString());
                        box->setAccessibleName(tr("Master password"));
                        box->setStyleSheet(
                            QStringLiteral("QGroupBox { border: none; background: transparent; margin: 0; padding: 0; }"));
                        if (box->layout()) {
                            box->layout()->setContentsMargins(0, 0, 0, 0);
                        }
                        break;
                    }
                }
                for (auto* field : {enter, repeat}) {
                    connect(field, &PasswordWidget::textChanged, this, [this] {
                        // After a pause, not with every key.
                        m_pinTimer.start();
                    });
                }
            }

            void checkPins()
            {
                if (!m_enter || !m_repeat || !m_strength) {
                    return;
                }
                const QString password = m_enter->text();
                m_strength->setPassword(password);
                const bool strong = m_strength->isStrong();
                m_door->surface()->setPins(strong, strong && m_repeat->text() == password);
            }

            NewDatabaseWizardPage* page(int id) const
            {
                return qobject_cast<NewDatabaseWizardPage*>(m_wizard->page(id));
            }

            // Inserts the step line, heading and one sentence above the existing page content.
            static void addHeader(NewDatabaseWizardPage* page, const QString& step, const QString& title,
                                  const QString& subtitle)
            {
                // The built-in wizard header is replaced; the page keeps no title of its own.
                page->setTitle(QString());
                page->setSubTitle(QString());
                auto header = new QWidget(page);
                header->setObjectName("qaflNewVaultHeader");
                auto layout = new QVBoxLayout(header);
                layout->setContentsMargins(0, 0, 0, Metrics::s(Metrics::Space2));
                layout->setSpacing(Metrics::s(Metrics::Space1));
                auto stepLabel = plainLabel(step, true);
                stepLabel->setObjectName("qaflStepLabel");
                Type::apply(stepLabel, Type::caption);
                layout->addWidget(stepLabel);
                auto heading = plainLabel(title);
                heading->setObjectName("qaflStepTitle");
                Type::apply(heading, Type::title);
                layout->addWidget(heading);
                auto sentence = plainLabel(subtitle, true);
                sentence->setObjectName("qaflStepSubtitle");
                layout->addWidget(sentence);
                static_cast<QVBoxLayout*>(page->layout())->insertWidget(0, header);
                if (auto scroll = page->findChild<QScrollArea*>("pageContent")) {
                    scroll->setMinimumSize(0, 0);
                    scroll->setFrameShape(QFrame::NoFrame);
                }
            }

            StorageSection* polishNamePage(NewDatabaseWizardPage* page)
            {
                auto widget = page->pageWidget();
                widget->setMinimumWidth(0);
                auto nameEdit = widget->findChild<QLineEdit*>("databaseName");
                auto descriptionEdit = widget->findChild<QLineEdit*>("databaseDescription");
                nameEdit->setMinimumHeight(Metrics::s(InputHeight));
                descriptionEdit->setMinimumHeight(Metrics::s(InputHeight));
                auto nameLabel = widget->findChild<QLabel*>("databaseNameLabel");
                auto descriptionLabel = widget->findChild<QLabel*>("databaseDescriptionLabel");
                nameLabel->setText(tr("Vault name"));
                descriptionLabel->setText(tr("Description (optional)"));
                descriptionLabel->setProperty("qaflSecondary", true);
                Qafl::repolish(descriptionLabel);
                descriptionLabel->setContentsMargins(0, Metrics::s(Metrics::Space3), 0, 0);
                auto* storage = new StorageSection(m_wizard, widget);
                if (auto form = qobject_cast<QFormLayout*>(widget->layout())) {
                    form->setRowWrapPolicy(QFormLayout::WrapAllRows);
                    form->setContentsMargins(0, 0, 0, 0);
                    form->setVerticalSpacing(6);
                    form->addRow(storage);
                } else if (auto* pageLayout = qobject_cast<QVBoxLayout*>(page->layout())) {
                    pageLayout->addWidget(storage);
                }
                return storage;
            }

            static BackupSection* polishPasswordPage(NewDatabaseWizardPage* page)
            {
                auto widget = page->pageWidget();
                widget->setMinimumWidth(0);
                // The input height comes from qafl.qss: the password fields are rebuilt by the existing
                // widget whenever its page changes, so they cannot be sized once here.
                if (auto toggle = widget->findChild<QPushButton*>("additionalKeyOptionsToggle")) {
                    toggle->setText(tr("Advanced options…"));
                    toggle->setProperty("qaflLinkButton", true);
                    toggle->setCursor(Qt::PointingHandCursor);
                    toggle->setAutoDefault(false);
                    Qafl::repolish(toggle);
                }

                auto backups = new BackupSection(widget);
                auto note = new QFrame(widget);
                note->setObjectName("qaflPasswordNote");
                note->setProperty("qaflNote", "info");
                note->setAttribute(Qt::WA_StyledBackground, true);
                auto row = new QHBoxLayout(note);
                row->setContentsMargins(Metrics::margins(12, 10));
                row->setSpacing(Metrics::s(10));
                row->addWidget(new NoteIcon(note), 0, Qt::AlignTop);
                auto text = plainLabel(tr("Qafl cannot recover this password. Write it down and keep it somewhere safe."));
                text->setObjectName("qaflPasswordNoteText");
                row->addWidget(text, 1);
                if (auto layout = qobject_cast<QVBoxLayout*>(widget->layout())) {
                    layout->setSpacing(Metrics::s(Metrics::Space4));
                    layout->setContentsMargins(0, 0, 0, 0);
                    layout->insertWidget(1, note);
                    if (auto toggle = widget->findChild<QPushButton*>("additionalKeyOptionsToggle")) {
                        layout->setAlignment(toggle, Qt::AlignLeading);
                    }
                    layout->insertWidget(2, backups);
                    if (auto toggle = widget->findChild<QPushButton*>("additionalKeyOptionsToggle")) {
                        QWidget::setTabOrder(backups->findChild<QCheckBox*>("qaflBackupCheck"), toggle);
                    }
                }
                return backups;
            }

            NewDatabaseWizard* const m_wizard;
            Door::Side* m_door = nullptr;
            QPointer<PasswordWidget> m_enter;
            QPointer<PasswordWidget> m_repeat;
            QPointer<StrengthLine> m_strength;
            QTimer m_pinTimer;
        };
    } // namespace

    namespace NewVault
    {
#ifdef KPXC_FEATURE_NETWORK
        CreationIntent extractCreationIntent(NewDatabaseWizard* wizard)
        {
            if (!wizard) {
                return {};
            }
            if (auto* w = wizard->findChild<QWidget*>(QStringLiteral("qaflStorageSection"));
                w && w->property("qaflIsStorageSection").toBool()) {
                return static_cast<StorageSection*>(w)->buildIntent();
            }
            return {};
        }

        QString buildUniqueVaultPath(const QString& directory, const QString& vaultName)
        {
            QString base = vaultName.trimmed();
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
            const QDir dir(directory);
            QString candidate = dir.filePath(base + QStringLiteral(".kdbx"));
            int suffix = 2;
            while (QFileInfo::exists(candidate)) {
                candidate = dir.filePath(QStringLiteral("%1-%2.kdbx").arg(base).arg(suffix++));
            }
            return candidate;
        }
#endif

        void install(NewDatabaseWizard* wizard)
        {
            (new Flow(wizard))->install();
        }
    } // namespace NewVault
} // namespace Qafl
