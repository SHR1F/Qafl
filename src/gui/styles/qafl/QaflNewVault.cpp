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

#include "QaflNewVault.h"

#include "QaflLanguage.h"
#include "QaflPalette.h"
#include "QaflTokens.h"
#include "QaflType.h"

#include "core/Config.h"
#include "gui/FileDialog.h"
#include "gui/Icons.h"
#include "gui/PasswordWidget.h"
#include "gui/dbsettings/DatabaseSettingsWidget.h"
#include "gui/wizard/NewDatabaseWizard.h"
#include "gui/wizard/NewDatabaseWizardPage.h"

#ifdef KPXC_FEATURE_NETWORK
#include "cloud/CloudSyncManager.h"
#endif

#include <QAbstractButton>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QEvent>
#include <QFontMetrics>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QStyle>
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

        // Dynamic properties only reach the stylesheet when the widget is polished again.
        void repolish(QWidget* widget)
        {
            widget->style()->unpolish(widget);
            widget->style()->polish(widget);
            widget->update();
        }

        // The information icon follows the palette when the theme changes.
        class NoteIcon : public QLabel
        {
        public:
            explicit NoteIcon(QWidget* parent)
                : QLabel(parent)
            {
                setFixedSize(20, 20);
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
                setPixmap(icons()->icon("dialog-information").pixmap(QSize(16, 16), devicePixelRatioF()));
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
                layout->setContentsMargins(0, 4, 0, 0);
                layout->setSpacing(8);
                auto title = plainLabel(tr("Automatic backups"));
                title->setObjectName("qaflBackupTitle");
                Type::apply(title, Type::subtitle);
                layout->addWidget(title);
                layout->addWidget(plainLabel(tr("Qafl can keep a safety copy of your vault every time you save."), true));
                m_check = new QCheckBox(tr("Keep a backup copy each time I save (recommended)"), this);
                m_check->setObjectName("qaflBackupCheck");
                m_check->setMinimumHeight(28);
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
                setMinimumHeight(60);
                setText(title);
                setAccessibleName(subtitle.isEmpty() ? title : QStringLiteral("%1 — %2").arg(title, subtitle));
                Qafl::installThemeRefresh(this, [this] { update(); });
            }

            QSize sizeHint() const override
            {
                const QFontMetrics titleFm(Type::bodyStrong());
                const QFontMetrics subFm(Type::caption());
                const int w = qMax(360, qMax(titleFm.horizontalAdvance(m_title), subFm.horizontalAdvance(m_subtitle)) + 64);
                const int h = qMax(60, titleFm.height() + subFm.height() + 26);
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
                painter.drawRoundedRect(cardRect, 8.0, 8.0);

                if (hasFocus()) {
                    const qreal ring = Qafl::focusRingWidth(1.5);
                    painter.setBrush(Qt::NoBrush);
                    painter.setPen(QPen(QColor(tok.accent), ring));
                    painter.drawRoundedRect(QRectF(rect()).adjusted(ring, ring, -ring, -ring), 9.0, 9.0);
                }

                const auto visual = [this](const QRect& r) { return QStyle::visualRect(layoutDirection(), rect(), r); };
                const int pad = 12;
                const int radioSize = 16;
                const QRect radioRect = visual(QRect(pad, (height() - radioSize) / 2, radioSize, radioSize));
                painter.setBrush(checked ? QColor(tok.accent) : Qt::NoBrush);
                painter.setPen(QPen(QColor(enabled ? (checked ? tok.accent : tok.borderStrong) : tok.textDisabled), 1.5));
                painter.drawEllipse(QRectF(radioRect).adjusted(0.75, 0.75, -0.75, -0.75));
                if (checked) {
                    painter.setPen(Qt::NoPen);
                    painter.setBrush(QColor(tok.accentOn));
                    painter.drawEllipse(QRectF(radioRect).adjusted(5.0, 5.0, -5.0, -5.0));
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
                auto* layout = new QVBoxLayout(this);
                layout->setContentsMargins(0, 12, 0, 0);
                layout->setSpacing(8);

                auto* title = plainLabel(tr("Where to keep your vault"));
                title->setObjectName(QStringLiteral("qaflStorageTitle"));
                Type::apply(title, Type::subtitle);
                layout->addWidget(title);

                auto* intro = plainLabel(
                    tr("Your encrypted vault is always saved locally first so it opens instantly offline."),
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
                m_group->addButton(m_syncFolderBtn, SyncFolder);
                layout->addWidget(m_syncFolderBtn);

                m_folderPickerWrap = new QWidget(this);
                m_folderPickerWrap->setObjectName(QStringLiteral("qaflStorageFolderWrap"));
                auto* folderWrapLayout = new QVBoxLayout(m_folderPickerWrap);
                folderWrapLayout->setContentsMargins(24, 0, 0, 4);
                folderWrapLayout->setSpacing(4);
                m_folderCombo = new QComboBox(m_folderPickerWrap);
                m_folderCombo->setObjectName(QStringLiteral("qaflStorageFolderCombo"));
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
                    tr("Zero-knowledge sync with Google Drive, Dropbox, OneDrive, or WebDAV / Nextcloud."),
                    this);
                m_cloudBtn->setObjectName(QStringLiteral("qaflStorageCloud"));
                m_group->addButton(m_cloudBtn, CloudAccount);
                layout->addWidget(m_cloudBtn);

                m_cloudPickerWrap = new QWidget(this);
                m_cloudPickerWrap->setObjectName(QStringLiteral("qaflStorageCloudWrap"));
                auto* cloudWrapLayout = new QVBoxLayout(m_cloudPickerWrap);
                cloudWrapLayout->setContentsMargins(24, 0, 0, 4);
                cloudWrapLayout->setSpacing(4);
                m_providerCombo = new QComboBox(m_cloudPickerWrap);
                m_providerCombo->setObjectName(QStringLiteral("qaflStorageProviderCombo"));
                m_providerCombo->addItem(tr("Google Drive"), QStringLiteral("gdrive"));
                m_providerCombo->addItem(tr("Dropbox"), QStringLiteral("dropbox"));
                m_providerCombo->addItem(tr("OneDrive"), QStringLiteral("onedrive"));
                m_providerCombo->addItem(tr("WebDAV / Nextcloud"), QStringLiteral("webdav"));
                cloudWrapLayout->addWidget(m_providerCombo);
                auto* cloudNote = plainLabel(
                    tr("Your vault is cached locally first with rolling local backups enabled automatically. "
                       "Finish connecting in Settings under Backups & sync after saving."),
                    true);
                cloudNote->setObjectName(QStringLiteral("qaflStorageCloudNote"));
                Type::apply(cloudNote, Type::caption);
                cloudWrapLayout->addWidget(cloudNote);
                m_cloudPickerWrap->setVisible(false);
                layout->addWidget(m_cloudPickerWrap);

                const auto syncProperties = [this]() { updateWizardProperties(); };
                connect(m_group, &QButtonGroup::idClicked, this, [this](int id) {
                    m_folderPickerWrap->setVisible(id == SyncFolder && m_folderCombo->count() > 0);
                    m_cloudPickerWrap->setVisible(id == CloudAccount);
                    updateWizardProperties();
                    if (id != Local && m_onSyncSelected) {
                        m_onSyncSelected();
                    }
                });
                connect(m_folderCombo, &QComboBox::currentIndexChanged, this, syncProperties);
                connect(m_providerCombo, &QComboBox::currentIndexChanged, this, syncProperties);
                updateWizardProperties();
            }

            void setOnSyncSelected(std::function<void()> cb)
            {
                m_onSyncSelected = std::move(cb);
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

        private:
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
            std::function<void()> m_onSyncSelected;
        };

        // Arranges the existing pages and buttons as three steps.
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
                m_wizard->setMinimumSize(620, 680);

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
                layout->setContentsMargins(0, 0, 0, 8);
                layout->setSpacing(4);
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
                nameEdit->setMinimumHeight(InputHeight);
                descriptionEdit->setMinimumHeight(InputHeight);
                auto nameLabel = widget->findChild<QLabel*>("databaseNameLabel");
                auto descriptionLabel = widget->findChild<QLabel*>("databaseDescriptionLabel");
                nameLabel->setText(tr("Vault name"));
                descriptionLabel->setText(tr("Description (optional)"));
                descriptionLabel->setProperty("qaflSecondary", true);
                repolish(descriptionLabel);
                descriptionLabel->setContentsMargins(0, 12, 0, 0);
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
                    repolish(toggle);
                }

                auto backups = new BackupSection(widget);
                auto note = new QFrame(widget);
                note->setObjectName("qaflPasswordNote");
                note->setProperty("qaflNote", "info");
                note->setAttribute(Qt::WA_StyledBackground, true);
                auto row = new QHBoxLayout(note);
                row->setContentsMargins(12, 10, 12, 10);
                row->setSpacing(10);
                row->addWidget(new NoteIcon(note), 0, Qt::AlignTop);
                auto text = plainLabel(tr("Qafl cannot recover this password. Write it down and keep it somewhere safe."));
                text->setObjectName("qaflPasswordNoteText");
                row->addWidget(text, 1);
                if (auto layout = qobject_cast<QVBoxLayout*>(widget->layout())) {
                    layout->setSpacing(16);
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
        };
    } // namespace

    namespace NewVault
    {
        void install(NewDatabaseWizard* wizard)
        {
            (new Flow(wizard))->install();
        }
    } // namespace NewVault
} // namespace Qafl
