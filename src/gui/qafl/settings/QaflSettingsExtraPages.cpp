/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gui/qafl/settings/QaflSettingsPages_p.h"
#include "gui/qafl/settings/QaflSettingsPicks.h"
#include "gui/styles/qafl/QaflMetrics.h"

#include <QCoreApplication>
#include <QEvent>
#include <QRadioButton>

namespace Qafl::SettingsPages::detail
{
    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::SettingsPages)
        };

        constexpr int FieldWidth = 240;

        // An empty field shows, in grey, what is used as long as nothing is written in it.
        class ShowsWhatIsUsed final : public QObject
        {
        public:
            ShowsWhatIsUsed(QLineEdit* field, const QLabel* used)
                : QObject(field)
                , m_field(field)
                , m_used(used)
            {
                field->installEventFilter(this);
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (event->type() == QEvent::Show) {
                    m_field->setPlaceholderText(m_used->text());
                }
                return QObject::eventFilter(watched, event);
            }

        private:
            QLineEdit* const m_field;
            const QPointer<const QLabel> m_used;
        };

        CalmPage pageIn(QWidget* column, QVBoxLayout* layout)
        {
            CalmPage page;
            page.column = column;
            page.layout = layout;
            layout->setSpacing(Metrics::s(SectionSpacing));
            return page;
        }

        // What KeePassXC shows leaves the layout. It stays there, hidden, because it is still what loads and saves.
        QList<QWidget*> emptied(QWidget* widget, QLayout* layout)
        {
            while (auto* item = layout->takeAt(0)) {
                delete item;
            }
            layout->setContentsMargins(0, 0, 0, 0);
            return widget->findChildren<QWidget*>(QString(), Qt::FindDirectChildrenOnly);
        }

        void addField(CalmPage& page,
                      Section& section,
                      QLineEdit* field,
                      const QString& title,
                      const QString& description,
                      bool leftToRight)
        {
            field->setFixedWidth(Metrics::s(FieldWidth));
            field->setAccessibleName(title);
            addLabeledOption(page, section, new QLabel(title, section.card), field, description, leftToRight);
        }

        bool dressSshPage(QWidget* content)
        {
            auto* enable = content->findChild<QCheckBox*>("enableSSHAgentCheckBox");
            auto* state = content->findChild<QWidget*>("sshAuthSockMessageWidget");
            auto* body = content->findChild<QWidget*>("agentConfigPageBody");
            auto* socket = content->findChild<QLineEdit*>("sshAuthSockOverrideEdit");
            auto* provider = content->findChild<QLineEdit*>("sshSecurityKeyProviderOverrideEdit");
            auto* outer = qobject_cast<QVBoxLayout*>(content->layout());
            auto* inner = body ? qobject_cast<QVBoxLayout*>(body->layout()) : nullptr;
            if (!enable || !state || !socket || !provider || !outer || !inner) {
                return false;
            }
            outer->setContentsMargins(0, 0, 0, 0);

            auto page = pageIn(content, outer);
            auto main = addSection(page, {}, "qaflSshMain");
            addSwitch(page,
                      main,
                      enable,
                      Text::tr("Hand keys to the SSH agent"),
                      Text::tr("The ones in your items, for as long as the vault is open."));
            finalizeSection(main);
            outer->insertWidget(0, main.widget);
            outer->insertWidget(1, state);

            const auto old = emptied(body, inner);
            auto below = pageIn(body, inner);
#ifdef Q_OS_WIN
            auto* openSsh = body->findChild<QRadioButton*>("useOpenSSHRadioButton");
            auto* pageant = body->findChild<QRadioButton*>("usePageantRadioButton");
            auto* both = body->findChild<QRadioButton*>("useBothRadioButton");
            openSsh->setText(Text::tr("The one in Windows"));
            pageant->setText(Text::tr("Pageant, from PuTTY"));
            both->setText(Text::tr("Both"));
            auto agent = addSection(below, {}, "qaflSshAgent");
            Picks::follow(addChoice(below,
                                    agent,
                                    "qaflSshAgentPick",
                                    Text::tr("Which agent"),
                                    Text::tr("The program that signs in to servers for you.")),
                          {openSsh, pageant, both});
#else
            auto agent = addSection(below, Text::tr("If the agent is somewhere else"), "qaflSshAgent");
            addField(below,
                     agent,
                     socket,
                     QStringLiteral("SSH_AUTH_SOCK"),
                     Text::tr("Where the agent listens. Leave it empty to use what the system says."),
                     true);
            addField(below,
                     agent,
                     provider,
                     QStringLiteral("SSH_SK_PROVIDER"),
                     Text::tr("For keys on a security key. Leave it empty to use what the system says."),
                     true);
            new ShowsWhatIsUsed(socket, body->findChild<QLabel*>("sshAuthSockLabel"));
            new ShowsWhatIsUsed(provider, body->findChild<QLabel*>("sshSecurityKeyProviderLabel"));
#endif
            finalizeSection(agent);
            for (auto* widget : old) {
                if (widget != socket && widget != provider) {
                    widget->hide();
                }
            }
            outer->addStretch(1);
            return true;
        }

        bool dressSharingPage(QWidget* content)
        {
            auto* takeIn = content->findChild<QCheckBox*>("enableImportCheckBox");
            auto* sendOut = content->findChild<QCheckBox*>("enableExportCheckBox");
            auto* quiet = content->findChild<QCheckBox*>("quietSuccessCheckBox");
            auto* signer = content->findChild<QLineEdit*>("ownCertificateSignerEdit");
            auto* fingerprint = content->findChild<QLineEdit*>("ownCertificateFingerprintEdit");
            auto* renew = content->findChild<QPushButton*>("generateOwnCertificateButton");
            auto* outer = qobject_cast<QVBoxLayout*>(content->layout());
            if (!takeIn || !sendOut || !quiet || !signer || !fingerprint || !renew || !outer) {
                return false;
            }
            const auto old = emptied(content, outer);

            auto page = pageIn(content, outer);
            auto main = addSection(page, {}, "qaflSharingMain");
            addSwitch(page,
                      main,
                      takeIn,
                      Text::tr("Take in what others share with me"),
                      Text::tr("Their changes come in whenever the file changes."));
            addSwitch(page,
                      main,
                      sendOut,
                      Text::tr("Send out what I share"),
                      Text::tr("The shared file is written again each time you save."));
            addSwitch(page,
                      main,
                      quiet,
                      Text::tr("Only tell me when something goes wrong"),
                      Text::tr("Say nothing each time a shared folder is in step."));
            finalizeSection(main);

            auto signature = addSection(page, Text::tr("Your signature on shared files"), "qaflSharingSignature");
            addField(page,
                     signature,
                     signer,
                     Text::tr("Your name"),
                     Text::tr("KeePassXC 2.6 and older show it to the person you share with."),
                     false);
            addField(page,
                     signature,
                     fingerprint,
                     Text::tr("Fingerprint"),
                     Text::tr("They can compare it with the one they see."),
                     true);
            renew->setText(Text::tr("Make a new one"));
            renew->setAccessibleName(renew->text());
            renew->setToolTip({});
            addLabeledOption(page,
                             signature,
                             new QLabel(Text::tr("New signature"), signature.card),
                             renew,
                             Text::tr("If someone else may have used this computer."));
            finalizeSection(signature);
            for (auto* widget : old) {
                widget->hide();
            }
            outer->addStretch(1);
            return true;
        }
        bool dressLinuxAppsPage(QWidget* content)
        {
            auto* enable = content->findChild<QCheckBox*>("enableFdoSecretService");
            auto* tell = content->findChild<QCheckBox*>("showNotification");
            auto* askPassword = content->findChild<QCheckBox*>("confirmAccessItem");
            auto* askDelete = content->findChild<QCheckBox*>("confirmDeleteItem");
            auto* askUnlock = content->findChild<QCheckBox*>("unlockBeforeSearch");
            auto* outer = qobject_cast<QVBoxLayout*>(content->layout());
            auto* first = content->findChild<QWidget*>("tab");
            auto* inner = first ? qobject_cast<QVBoxLayout*>(first->layout()) : nullptr;
            if (!enable || !tell || !askPassword || !askDelete || !askUnlock || !outer || !inner) {
                return false;
            }
            auto page = pageIn(content, outer);
            auto main = addSection(page, {}, "qaflLinuxAppsMain");
            addSwitch(page,
                      main,
                      enable,
                      Text::tr("Answer other apps on this computer"),
                      Text::tr("Through the Secret Service, in place of the desktop's own keyring."));
            finalizeSection(main);
            outer->insertWidget(1, main.widget);

            auto inside = pageIn(first, inner);
            auto rules = addSection(inside, {}, "qaflLinuxAppsRules");
            addSwitch(inside,
                      rules,
                      askPassword,
                      Text::tr("Ask me before an app gets a password"),
                      Text::tr("Apps can always see the names of the items you let them reach."));
            addSwitch(inside,
                      rules,
                      askDelete,
                      Text::tr("Ask me before an app deletes an item"),
                      Text::tr("Also when Qafl itself deletes without asking."));
            addSwitch(inside,
                      rules,
                      tell,
                      Text::tr("Tell me when an app took a password"),
                      Text::tr("With a short message by the clock."));
            addSwitch(inside,
                      rules,
                      askUnlock,
                      Text::tr("Ask me to open the vault when an app searches"),
                      Text::tr("Some apps need it. Others give up after about 25 seconds."));
            finalizeSection(rules);
            inner->insertWidget(0, rules.widget);
            return true;
        }
    } // namespace

    // Pages that other parts of KeePassXC add to Settings, put into Qafl's rows where their controls are known.
    void dressExtraPage(QWidget* content)
    {
        const auto kind = QString::fromLatin1(content->metaObject()->className());
        if (kind == QLatin1String("AgentSettingsWidget")) {
            dressSshPage(content);
        } else if (kind == QLatin1String("SettingsWidgetKeeShare")) {
            dressSharingPage(content);
        } else if (kind == QLatin1String("SettingsWidgetFdoSecrets")) {
            dressLinuxAppsPage(content);
        }
    }
} // namespace Qafl::SettingsPages::detail
