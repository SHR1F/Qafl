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

#include <QComboBox>
#include <QCoreApplication>
#include <QEvent>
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

        // What the list of times holds besides times, which are tenths of a second.
        constexpr int AsItIs = -1;
        constexpr int ByHand = -2;

        QString opensWith(int credentials)
        {
            switch (credentials) {
            case KeyRows::Password:
                return Text::tr("It opens with your master password.");
            case KeyRows::Password | KeyRows::KeyFile:
                return Text::tr("It opens with your master password and a key file.");
            case KeyRows::Password | KeyRows::HardwareKey:
                return Text::tr("It opens with your master password and a hardware key.");
            case KeyRows::Password | KeyRows::KeyFile | KeyRows::HardwareKey:
                return Text::tr("It opens with your master password, a key file and a hardware key.");
            case KeyRows::KeyFile:
                return Text::tr("It opens with a key file, without a password.");
            case KeyRows::HardwareKey:
                return Text::tr("It opens with a hardware key, without a password.");
            case KeyRows::KeyFile | KeyRows::HardwareKey:
                return Text::tr("It opens with a key file and a hardware key, without a password.");
            default:
                return Text::tr("Nothing protects it yet. Add a password.");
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
        m_keys = new KeyRows(this);
        m_keys->changed = [this] { sayWhatOpensIt(); };
        m_keys->addPassword(credentials, keys);
        m_keys->addOthers(credentials, keys);
        finalizeSection(credentials);
        sayWhatOpensIt();

        addEncryption(page, encryption);
        registerPage(Text::tr("Opening"), "lock", page);
    }

    void Controller::sayWhatOpensIt()
    {
        m_opensWith->setText(opensWith(m_keys->present()));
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
            m_openingTime->addItem(openingTimeWords(tenths), tenths);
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
