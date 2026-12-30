/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gui/qafl/vault/QaflKeyRows.h"
#include "gui/qafl/vault/QaflNewPassword.h"

#include "gui/databasekey/KeyFileEditWidget.h"
#include "gui/databasekey/PasswordEditWidget.h"
#include "gui/databasekey/YubiKeyEditWidget.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/qafl/settings/QaflSettingsPicks.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflRows.h"
#include "gui/styles/qafl/QaflType.h"

#include <QComboBox>
#include <QCoreApplication>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QStackedWidget>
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

        void polishForm(KeyComponentWidget* comp)
        {
            if (!comp) {
                return;
            }
            if (auto* password = qobject_cast<PasswordEditWidget*>(comp)) {
                NewPassword::dress(password, Text::tr("New password"), Text::tr("Once more"));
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
    } // namespace

    QString openingTimeWords(int tenths)
    {
        if (tenths == 5) {
            return Text::tr("Half a second");
        }
        return tenths % 10 == 0 ? Picks::durationWords(tenths / 10)
                                : Text::tr("%1 seconds").arg(Settings::uiLocale().toString(tenths / 10.0, 'f', 1));
    }

    KeyRows::KeyRows(QObject* parent)
        : QObject(parent)
    {
    }

    void KeyRows::addPassword(Section& section, QWidget* keys)
    {
        add(section,
            keys->findChild<PasswordEditWidget*>(),
            "password",
            Text::tr("Master password"),
            Text::tr("The one password you have to remember. Nobody can bring it back."));
    }

    void KeyRows::addOthers(Section& section, QWidget* keys)
    {
        add(section,
            keys->findChild<KeyFileEditWidget*>(),
            "keyfile",
            Text::tr("Key file"),
            Text::tr("A file you keep apart from the vault. Without it, the vault stays closed."));
        add(section,
            keys->findChild<YubiKeyEditWidget*>(),
            "hardware",
            Text::tr("Hardware key"),
            Text::tr("A YubiKey or OnlyKey that you plug in to open the vault."));
    }

    void KeyRows::refresh()
    {
        for (int i = 0; i < m_rows.size(); ++i) {
            show(i);
        }
    }

    bool KeyRows::isAdding() const
    {
        return std::any_of(m_rows.cbegin(), m_rows.cend(), [](const Row& one) {
            return one.widget && one.widget->visiblePage() == KeyComponentWidget::Page::Edit;
        });
    }

    int KeyRows::present() const
    {
        int kinds = 0;
        for (const auto& one : m_rows) {
            if (one.set) {
                kinds |= qobject_cast<PasswordEditWidget*>(one.widget)  ? Password
                         : qobject_cast<KeyFileEditWidget*>(one.widget) ? KeyFile
                                                                        : HardwareKey;
            }
        }
        return kinds;
    }

    // One row per key: its name, one button, and the form right under them while the key is being changed.
    void KeyRows::add(Section& section,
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
        const int index = m_rows.size();
        m_rows.append({widget, row, widget->visiblePage() == KeyComponentWidget::Page::LeaveOrRemove});
        connect(widget, &KeyComponentWidget::componentAddChanged, this, [this, index] { show(index); });
        connect(forms, &QStackedWidget::currentChanged, this, [this, index] { show(index); });
    }

    void KeyRows::show(int index)
    {
        auto& one = m_rows[index];
        const auto state = one.widget->visiblePage();
        const bool editing = state == KeyComponentWidget::Page::Edit;
        if (!editing) {
            one.set = state == KeyComponentWidget::Page::LeaveOrRemove;
        }
        const auto button = [&](const char* name) {
            return one.widget->findChild<QPushButton*>(QLatin1String(name));
        };
        button("addButton")->setVisible(!editing && !one.set);
        button("changeButton")->setVisible(!editing && one.set);
        button("removeButton")->setVisible(editing && one.set);
        one.widget->findChild<QStackedWidget*>(QStringLiteral("stackedWidget"))->setVisible(editing);
        // These layouts keep the height they had with the form when it goes away while the page is hidden.
        one.widget->findChild<QGroupBox*>(QStringLiteral("groupBox"))->layout()->invalidate();
        one.widget->layout()->invalidate();
        one.widget->updateGeometry();
        if (editing) {
            polishForm(one.widget);
            if (!one.open) {
                for (const auto* field : {"enterPasswordEdit", "keyFileLineEdit", "comboChallengeResponse"}) {
                    if (auto* first = one.widget->findChild<QWidget*>(QLatin1String(field))) {
                        first->setFocus(Qt::OtherFocusReason);
                    }
                }
            }
        }
        one.open = editing;
        if (changed) {
            changed();
        }
    }
} // namespace Qafl::VaultSettings
