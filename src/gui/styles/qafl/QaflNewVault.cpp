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
#include "QaflType.h"

#include "core/Config.h"
#include "gui/Icons.h"
#include "gui/PasswordWidget.h"
#include "gui/dbsettings/DatabaseSettingsWidget.h"
#include "gui/wizard/NewDatabaseWizard.h"
#include "gui/wizard/NewDatabaseWizardPage.h"

#include <QAbstractButton>
#include <QCheckBox>
#include <QCoreApplication>
#include <QDir>
#include <QEvent>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QStyle>
#include <QVBoxLayout>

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

        private:
            QCheckBox* m_check = nullptr;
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
                polishNamePage(name);

                auto advanced = page(SecurityPage);
                addHeader(advanced, tr("Step %1 of %2").arg(2).arg(StepCount), tr("Security settings"),
                          tr("The recommended settings are already chosen. Only change them if you know what you need."));

                auto password = page(PasswordPage);
                addHeader(password, tr("Step %1 of %2").arg(3).arg(StepCount), tr("Choose your master password"),
                          tr("One password opens your vault. Make it long, and make it yours."));
                auto backups = polishPasswordPage(password);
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

            void polishNamePage(NewDatabaseWizardPage* page)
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
                if (auto form = qobject_cast<QFormLayout*>(widget->layout())) {
                    form->setRowWrapPolicy(QFormLayout::WrapAllRows);
                    form->setContentsMargins(0, 0, 0, 0);
                    form->setVerticalSpacing(6);
                }

                QStringList syncNames;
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
                for (const auto& candidate : candidates) {
                    if (!candidate.path.isEmpty() && QDir(candidate.path).exists()
                        && !syncNames.contains(QLatin1String(candidate.label))) {
                        syncNames.append(QLatin1String(candidate.label));
                    }
                }
                if (!syncNames.isEmpty()) {
                    auto* hint = new QFrame(page);
                    hint->setObjectName(QStringLiteral("qaflSyncFolderHint"));
                    hint->setProperty("qaflNote", QStringLiteral("info"));
                    hint->setAttribute(Qt::WA_StyledBackground, true);
                    auto* row = new QHBoxLayout(hint);
                    row->setContentsMargins(12, 10, 12, 10);
                    row->setSpacing(10);
                    row->addWidget(new NoteIcon(hint), 0, Qt::AlignTop);
                    auto* text = plainLabel(
                        tr("Detected sync folders (%1). Saving your vault file inside one keeps it synced across "
                           "devices with KeePassDX or Strongbox.")
                            .arg(syncNames.join(QStringLiteral(", "))));
                    text->setObjectName(QStringLiteral("qaflSyncFolderHintText"));
                    row->addWidget(text, 1);
                    if (auto* pageLayout = qobject_cast<QVBoxLayout*>(page->layout())) {
                        pageLayout->addWidget(hint);
                    }
                }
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
