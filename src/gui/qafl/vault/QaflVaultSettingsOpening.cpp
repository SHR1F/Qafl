/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// How a vault opens: the password, the key file and the hardware key, and how long guessing them takes.

#include "gui/qafl/settings/QaflSettings.h"
#include "gui/qafl/settings/QaflSettingsPages_p.h"
#include "gui/qafl/settings/QaflSettingsPicks.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/qafl/vault/QaflVaultSettings_p.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflRows.h"
#include "gui/styles/qafl/QaflType.h"

#include "gui/PasswordWidget.h"
#include "gui/databasekey/KeyComponentWidget.h"
#include "gui/databasekey/KeyFileEditWidget.h"
#include "gui/databasekey/PasswordEditWidget.h"
#include "gui/databasekey/YubiKeyEditWidget.h"
#include "gui/dbsettings/DatabaseSettingsDialog.h"
#include "gui/dbsettings/DatabaseSettingsWidgetDatabaseKey.h"
#include "gui/dbsettings/DatabaseSettingsWidgetEncryption.h"

#include <QCoreApplication>
#include <QComboBox>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTabWidget>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

namespace Qafl::VaultSettings
{
    using namespace SettingsPages;

    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::VaultSettings)
        };

        enum Credentials
        {
            Password = 1,
            KeyFile = 2,
            HardwareKey = 4,
        };

        // What the list of times holds besides times, which are tenths of a second.
        constexpr int AsItIs = -1;
        constexpr int ByHand = -2;

        QString timeWords(int tenths)
        {
            if (tenths == 5) {
                return Text::tr("Half a second");
            }
            return tenths % 10 == 0 ? Picks::durationWords(tenths / 10)
                                    : Text::tr("%1 seconds").arg(Settings::uiLocale().toString(tenths / 10.0, 'f', 1));
        }

        QString opensWith(int credentials)
        {
            switch (credentials) {
            case Password:
                return Text::tr("It opens with your master password.");
            case Password | KeyFile:
                return Text::tr("It opens with your master password and a key file.");
            case Password | HardwareKey:
                return Text::tr("It opens with your master password and a hardware key.");
            case Password | KeyFile | HardwareKey:
                return Text::tr("It opens with your master password, a key file and a hardware key.");
            case KeyFile:
                return Text::tr("It opens with a key file, without a password.");
            case HardwareKey:
                return Text::tr("It opens with a hardware key, without a password.");
            case KeyFile | HardwareKey:
                return Text::tr("It opens with a key file and a hardware key, without a password.");
            default:
                return Text::tr("Nothing protects it yet. Add a password.");
            }
        }

        void polishCredentialEditArea(KeyComponentWidget* comp)
        {
            if (!comp) {
                return;
            }
            if (qobject_cast<PasswordEditWidget*>(comp)) {
                auto* enterEdit = comp->findChild<PasswordWidget*>("enterPasswordEdit");
                auto* repeatEdit = comp->findChild<PasswordWidget*>("repeatPasswordEdit");
                if (auto* enterLabel = comp->findChild<QLabel*>("enterPasswordLabel"); enterLabel && enterEdit) {
                    enterLabel->setText(Text::tr("New password"));
                    Type::startWithLanguage(enterLabel);
                    enterLabel->setBuddy(enterEdit);
                }
                if (auto* repeatLabel = comp->findChild<QLabel*>("repeatPasswordLabel"); repeatLabel && repeatEdit) {
                    repeatLabel->setText(Text::tr("Once more"));
                    Type::startWithLanguage(repeatLabel);
                    repeatLabel->setBuddy(repeatEdit);
                }
                for (auto* pw : {enterEdit, repeatEdit}) {
                    if (!pw) {
                        continue;
                    }
                    pw->setMinimumWidth(Metrics::s(220));
                    if (auto* line = pw->findChild<QLineEdit*>("passwordEdit")) {
                        Type::applyMono(line);
                    }
                }
            } else if (qobject_cast<KeyFileEditWidget*>(comp)) {
                if (auto* line = comp->findChild<QLineEdit*>("keyFileLineEdit")) {
                    setLtrText(line);
                    if (line->accessibleName().isEmpty()) {
                        line->setAccessibleName(Text::tr("Key file path"));
                    }
                }
                if (auto* first = comp->findChild<QLabel*>("instructions")) {
                    first->setText(Text::tr("Choose a file, or make a new one."));
                }
                if (auto* second = comp->findChild<QLabel*>("instructions_2")) {
                    second->setText(Text::tr("It has to be a file that never changes. If it changes, the vault stays closed."));
                }
                for (const auto* name : {"instructions", "instructions_2"}) {
                    if (auto* label = comp->findChild<QLabel*>(QLatin1String(name))) {
                        Type::startWithLanguage(label, Qt::AlignTop);
                        label->setProperty("qaflSecondary", true);
                        Type::apply(label, Type::caption);
                        Qafl::repolish(label);
                    }
                }
                if (auto* create = comp->findChild<QPushButton*>("createKeyFileButton")) {
                    create->setText(Text::tr("Make a new one"));
                }
            } else if (qobject_cast<YubiKeyEditWidget*>(comp)) {
                if (auto* combo = comp->findChild<QComboBox*>("comboChallengeResponse")) {
                    combo->setMinimumWidth(qMax(combo->minimumWidth(), Metrics::s(ComboMinWidth)));
                }
            }
        }

        // Keeps a row in step with the control in it, which KeePassXC shows and hides itself.
        class RowFollowsControl final : public QObject
        {
        public:
            RowFollowsControl(QWidget* control, std::function<void()> changed)
                : QObject(control)
                , m_changed(std::move(changed))
            {
                control->installEventFilter(this);
            }

            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (event->type() == QEvent::ShowToParent || event->type() == QEvent::HideToParent) {
                    m_changed();
                }
                return QObject::eventFilter(watched, event);
            }

        private:
            const std::function<void()> m_changed;
        };
    } // namespace

    void Controller::buildOpeningPage(DatabaseSettingsWidgetDatabaseKey* keys, DatabaseSettingsWidgetEncryption* encryption)
    {
        auto page = createScrollPage(m_stack, "qaflVaultSecurityScroll", "qaflVaultSecurityPage");
        m_openingScroll = page.scroll;
        detail::makePageTitle(page, Text::tr("Opening this vault"));
        m_opensWith = new QLabel(page.column);
        m_opensWith->setObjectName(QStringLiteral("qaflVaultOpensWith"));
        m_opensWith->setTextFormat(Qt::PlainText);
        m_opensWith->setWordWrap(true);
        Type::startWithLanguage(m_opensWith, Qt::AlignTop);
        Type::apply(m_opensWith, Type::sentence);
        page.layout->addWidget(m_opensWith);

        auto credentials = addSection(page, {}, "qaflVaultSectionCredentials");
        addCredential(credentials,
                      keys->findChild<PasswordEditWidget*>(),
                      "password",
                      Text::tr("Master password"),
                      Text::tr("The one password you have to remember. Nobody can bring it back."));
        addCredential(credentials,
                      keys->findChild<KeyFileEditWidget*>(),
                      "keyfile",
                      Text::tr("Key file"),
                      Text::tr("A file you keep apart from the vault. Without it, the vault stays closed."));
        addCredential(credentials,
                      keys->findChild<YubiKeyEditWidget*>(),
                      "hardware",
                      Text::tr("Hardware key"),
                      Text::tr("A YubiKey or OnlyKey that you plug in to open the vault."));
        finalizeSection(credentials);
        for (int i = 0; i < m_credentials.size(); ++i) {
            showCredential(i);
        }

        addEncryption(page, encryption);
        registerPage(Text::tr("Opening"), "lock", page);
    }

    // One row per key: its name, one button, and the form right under them while the key is being changed.
    void Controller::addCredential(Section& section,
                                   KeyComponentWidget* widget,
                                   const char* name,
                                   const QString& title,
                                   const QString& detail)
    {
        auto* group = widget ? widget->findChild<QGroupBox*>(QStringLiteral("groupBox")) : nullptr;
        auto* forms = widget ? widget->findChild<QStackedWidget*>(QStringLiteral("stackedWidget")) : nullptr;
        if (!group || !forms) {
            return;
        }
        group->setStyleSheet({});
        group->setTitle({});
        styleProperty(group, "qaflFlatGroup", true);
        // As tall as what is in it, or the page's spare room goes between the keys.
        group->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Maximum);
        widget->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Maximum);
        auto* lines = static_cast<QVBoxLayout*>(group->layout());
        lines->setContentsMargins(0, 0, 0, 0);
        lines->setSpacing(0);
        widget->layout()->setSizeConstraint(QLayout::SetDefaultConstraint);
        forms->setContentsMargins(Metrics::margins(RowPadding, 2, RowPadding, 12));
        for (const auto* words : {"componentDescription", "changeOrRemoveLabel"}) {
            widget->findChild<QLabel*>(QLatin1String(words))->hide();
        }

        auto* row = new ListRow(group);
        row->setObjectName(QStringLiteral("qaflCredentialRow_%1").arg(QLatin1String(name)));
        row->setPressable(false);
        row->setWords(title, detail);
        auto* buttons = new QWidget(row);
        auto* buttonLine = new QHBoxLayout(buttons);
        buttonLine->setContentsMargins(0, 0, 0, 0);
        const auto prepare = [&](const char* button, const QString& words, const QString& description) {
            auto* found = widget->findChild<QPushButton*>(QLatin1String(button));
            found->setText(words);
            found->setAccessibleName(QStringLiteral("%1: %2").arg(title, words));
            found->setAccessibleDescription(description);
            found->setAutoDefault(false);
            return found;
        };
        buttonLine->addWidget(prepare("addButton", Text::tr("Add"), detail));
        buttonLine->addWidget(prepare("changeButton", Text::tr("Change"), detail));
        row->setControl(buttons);
        lines->insertWidget(0, row);

        auto* remove = prepare("removeButton", Text::tr("Take away"), Text::tr("The vault then opens without it."));
        styleProperty(remove, "qaflDialogAction", "ghost");
        prepare("cancelButton", Text::tr("Leave as it is"), Text::tr("Forgets what you typed here."));
        if (auto* line = widget->findChild<QHBoxLayout*>(QStringLiteral("horizontalLayout_2"))) {
            line->insertWidget(0, remove);
        }

        widget->show();
        detail::addOptionRow(section, widget, false);
        ++section.visibleOptions;
        const int index = m_credentials.size();
        m_credentials.append({widget, row, widget->visiblePage() == KeyComponentWidget::Page::LeaveOrRemove});
        connect(widget, &KeyComponentWidget::componentAddChanged, this, [this, index] { showCredential(index); });
        connect(forms, &QStackedWidget::currentChanged, this, [this, index] { showCredential(index); });
    }

    void Controller::showCredential(int index)
    {
        auto& credential = m_credentials[index];
        const auto state = credential.widget->visiblePage();
        const bool editing = state == KeyComponentWidget::Page::Edit;
        if (!editing) {
            credential.set = state == KeyComponentWidget::Page::LeaveOrRemove;
        }
        const auto button = [&](const char* name) {
            return credential.widget->findChild<QPushButton*>(QLatin1String(name));
        };
        button("addButton")->setVisible(!editing && !credential.set);
        button("changeButton")->setVisible(!editing && credential.set);
        button("removeButton")->setVisible(editing && credential.set);
        credential.widget->findChild<QStackedWidget*>(QStringLiteral("stackedWidget"))->setVisible(editing);
        // These layouts keep the height they had with the form when it goes away while the page is hidden.
        credential.widget->findChild<QGroupBox*>(QStringLiteral("groupBox"))->layout()->invalidate();
        credential.widget->layout()->invalidate();
        credential.widget->updateGeometry();
        if (editing) {
            polishCredentialEditArea(credential.widget);
        }
        sayWhatOpensIt();
    }

    void Controller::sayWhatOpensIt()
    {
        int credentials = 0;
        for (const auto& credential : std::as_const(m_credentials)) {
            if (credential.set) {
                credentials |= qobject_cast<PasswordEditWidget*>(credential.widget)  ? Password
                               : qobject_cast<KeyFileEditWidget*>(credential.widget) ? KeyFile
                                                                                     : HardwareKey;
            }
        }
        m_opensWith->setText(opensWith(credentials));
    }

    // KeePassXC has a slider on one tab and the numbers behind it on another, and saves what the tab in front
    // says. Here one choice stands for both.
    void Controller::addEncryption(CalmPage& page, DatabaseSettingsWidgetEncryption* encryption)
    {
        m_encryptionTabs = encryption->findChild<QTabWidget*>(QStringLiteral("encryptionSettingsTabWidget"));
        m_openingSlider = encryption->findChild<QSlider*>(QStringLiteral("decryptionTimeSlider"));
        m_encryption = addSection(page, Text::tr("Against guessing"), "qaflVaultSectionEncryption");
        m_openingTime = addChoice(page,
                                  m_encryption,
                                  "qaflVaultOpeningTime",
                                  Text::tr("Time to open"),
                                  Text::tr("On this computer, each time. Someone with a copy of the file waits as long "
                                           "for every password they try."));
        connect(m_openingTime, &QComboBox::currentIndexChanged, this, &Controller::chooseOpeningTime);
        addEncryptionNumbers(page, m_encryption);

        m_format = encryption->findChild<QComboBox*>(QStringLiteral("compatibilitySelection"));
        m_format->setAccessibleName(Text::tr("File format"));
        auto* row = addSettingsRow(page,
                                   m_encryption,
                                   Text::tr("File format"),
                                   Text::tr("KDBX 4, unless an old app has to open this vault."),
                                   m_format);
        m_formatWords = row->findChild<QLabel*>(QStringLiteral("qaflRowDescription"));
        m_format->setMinimumWidth(Metrics::s(ComboMinWidth));
        page.tabOrder.append(m_format);
        finalizeSection(m_encryption);
        encryption->hide();
    }

    void Controller::addEncryptionNumbers(CalmPage& page, Section& section)
    {
        const auto add = [&](const char* name, const QString& title, const QString& detail, QWidget* beside = nullptr) {
            auto* control = m_encryptionTabs->findChild<QWidget*>(QLatin1String(name));
            if (!control) {
                return;
            }
            control->setAccessibleName(title);
            control->setAccessibleDescription(detail);
            control->setMinimumWidth(Metrics::s(beside ? 120 : ComboMinWidth));
            control->setMaximumWidth(QWIDGETSIZE_MAX);
            if (beside) {
                page.tabOrder.append(beside);
            }
            page.tabOrder.append(control);
            auto* trailing = control;
            if (beside) {
                trailing = new QWidget(section.card);
                auto* line = new QHBoxLayout(trailing);
                line->setContentsMargins(0, 0, 0, 0);
                line->setSpacing(Metrics::s(Metrics::Space2));
                line->addWidget(beside);
                line->addWidget(control);
            }
            const bool hidden = control->isHidden();
            auto* row = addSettingsRow(page, section, title, detail, trailing, true, true);
            control->setHidden(hidden);
            m_numberRows.append(qMakePair(row, control));
            new RowFollowsControl(control, [this] { showNumbers(m_numbersShown); });
        };
        add("algorithmComboBox", Text::tr("Encryption"), Text::tr("What the vault is locked with."));
        add("kdfComboBox", Text::tr("Key derivation"), Text::tr("How the password becomes a key. Argon2 is the newer kind."));
        auto* measure = m_encryptionTabs->findChild<QToolButton*>(QStringLiteral("transformBenchmarkButton"));
        if (measure) {
            measure->setText(Text::tr("Measure one second"));
            measure->setAccessibleName(measure->text());
            measure->setAccessibleDescription(Text::tr("Finds the rounds that take one second on this computer."));
        }
        add("transformRoundsSpinBox", Text::tr("Rounds"), Text::tr("More rounds take longer to try."), measure);
        add("memorySpinBox", Text::tr("Memory"), Text::tr("Every device that opens the vault needs this much."));
        add("parallelismSpinBox", Text::tr("Threads"), Text::tr("How many the work is spread over."));
    }

    void Controller::readOpeningTime()
    {
        const bool numbers = m_encryptionTabs->currentWidget()->objectName() == QLatin1String("advancedTab");
        QList<int> times{5, 10, 20, 50};
        if (!numbers && !times.contains(m_openingSlider->value())) {
            times.append(m_openingSlider->value());
            std::sort(times.begin(), times.end());
        }
        const QSignalBlocker blocker(m_openingTime);
        m_openingTime->clear();
        if (numbers) {
            m_openingTime->addItem(Text::tr("As it is now"), AsItIs);
        }
        for (const int tenths : std::as_const(times)) {
            m_openingTime->addItem(timeWords(tenths), tenths);
        }
        m_openingTime->addItem(Text::tr("Set the numbers myself"), ByHand);
        m_openingTime->setCurrentIndex(m_openingTime->findData(numbers ? AsItIs : m_openingSlider->value()));
        showNumbers(false);
        m_formatWords->setText(m_format->isEnabled()
                                   ? Text::tr("KDBX 4, unless an old app has to open this vault.")
                                   : Text::tr("Something in this vault only fits in KDBX 4, so it stays."));
    }

    void Controller::chooseOpeningTime(int index)
    {
        const int chosen = m_openingTime->itemData(index).toInt();
        const bool time = chosen > 0;
        m_encryptionTabs->setCurrentWidget(
            m_encryptionTabs->findChild<QWidget*>(time ? QStringLiteral("basicTab") : QStringLiteral("advancedTab")));
        if (time) {
            m_openingSlider->setValue(chosen);
        }
        showNumbers(chosen == ByHand);
    }

    void Controller::showNumbers(bool shown)
    {
        m_numbersShown = shown;
        for (const auto& [row, control] : std::as_const(m_numberRows)) {
            setRowShown(row, shown && !control->isHidden());
        }
    }
} // namespace Qafl::VaultSettings
