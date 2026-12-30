/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "gui/qafl/entry/QaflEditCard_p.h"

#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/shell/QaflLayout.h"
#include "gui/qafl/home/QaflNewItem.h"
#include "gui/qafl/safety/QaflChange.h"
#include "gui/qafl/safety/QaflWatchtower.h"
#include "core/Entry.h"
#include "core/EntryAttachments.h"
#include "core/Group.h"
#include "core/PasswordHealth.h"
#include "gui/DatabaseWidget.h"
#include "gui/PasswordGeneratorWidget.h"
#include "gui/PasswordWidget.h"
#include "gui/TotpSetupDialog.h"
#include "gui/entry/EntryAttachmentsWidget.h"
#include "gui/entry/EntryView.h"
#include "gui/group/GroupView.h"

#include <QLabel>
#include <QLineEdit>
#include <QRegularExpression>
#include <QScopedValueRollback>
#include <QScrollArea>
#include <QTextEdit>
#include <QTimer>
#include <QToolButton>

#include <algorithm>

namespace Qafl::Edit::detail
{
    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::Edit::Card)
        };
    }

    bool Card::collectAttributes(EntryAttributes& attributes)
    {
        attributes.copyDataFrom(&m_originalAttributes);
        for (const auto& key : Layout::visibleCustomAttributes(&attributes)) {
            if (!isTotpKey(key) || m_totpDraft) {
                attributes.remove(key);
            }
        }
        if (m_totpDraft) {
            const auto* totp = m_totpDraft->attributes();
            for (const auto& key : totp->customKeys()) {
                if (isTotpKey(key)) {
                    attributes.set(key, totp->value(key), totp->isProtected(key));
                }
            }
        }
        if (m_recoveryEdit) {
            const QString recoveryKey = QString::fromLatin1(Watchtower::RecoveryCodesAttribute);
            const auto items = Watchtower::parseRecoveryCodes(recoveryRaw());
            if (items.isEmpty()) {
                attributes.remove(recoveryKey);
            } else {
                attributes.set(recoveryKey, Watchtower::serializeRecoveryCodes(items), true);
            }
        }
        if (!m_websiteFieldHost->isHidden()) {
            for (const auto& line : m_websites) {
                const auto address = line.edit->text().trimmed();
                if (address.isEmpty()) {
                    continue;
                }
                QString key = line.key;
                for (int number = 0; key.isEmpty() || (line.key.isEmpty() && attributes.contains(key)); ++number) {
                    const auto taken = number == 0 ? EntryAttributes::AdditionalUrlAttribute
                                                   : QStringLiteral("%1_%2").arg(EntryAttributes::AdditionalUrlAttribute).arg(number);
                    key = attributes.contains(taken) || m_originalAttributes.contains(taken) ? QString() : taken;
                }
                attributes.set(key, line.edit->text(), m_originalAttributes.isProtected(key));
            }
        }
        for (const auto& row : m_rows) {
            const auto key = row.nameValue();
            if (row.name && (key.isEmpty() || attributes.contains(key)
                             || EntryAttributes::isDefaultAttribute(key)
                             || EntryAttributes::isPasskeyAttribute(key) || isTotpKey(key)
                             || key == NewItem::TypeAttribute || key == QLatin1String(Change::NewPasswordAttribute))) {
                openFoldOf(row.name);
                row.name->setFocus(Qt::OtherFocusReason);
                m_scroll->ensureWidgetVisible(row.name);
                showProblem(key.isEmpty() ? tr("Give this field a name.")
                                          : tr("Another field is already called %1. Give this one its own name.")
                                                .arg(isolateBidi(key)));
                return false;
            }
            auto value = row.value();
            if (row.textValue && !row.textValue->document()->isModified() && m_originalAttributes.contains(row.key)) {
                value = original(row.key);
            }
            if (!row.name && !m_create && !m_originalAttributes.contains(key) && value.isEmpty()) {
                continue;
            }
            attributes.set(key, value, row.protectedValue);
        }
        return true;
    }

    bool Card::writeFormToEntry(bool commitUpdate)
    {
        EntryAttributes attributes;
        showProblem({});
        if (!checkSequences() || !collectAttributes(attributes) || !m_entry || m_retired) {
            return false;
        }
        static const QRegularExpression newline(QStringLiteral("(?:\\r?\\n|\\r)"));
        auto tags = m_tags->tags();
        auto* entry = m_entry.data();
        Layout::preserveFavoriteTag(entry, tags);
        tags.removeDuplicates();
        if (commitUpdate) {
            entry->beginUpdate();
        }
        entry->attributes()->copyCustomKeysFrom(&attributes);
        if (m_attachments) {
            entry->attachments()->copyDataFrom(m_attachments.get());
        }
        entry->setTitle(m_title->text().replace(newline, QStringLiteral(" ")));
        entry->setUsername(m_username->text().replace(newline, QStringLiteral(" ")));
        entry->setUrl(m_url->text().replace(newline, QStringLiteral(" ")));
        entry->setPassword(m_password->text());
        entry->setTags(tags.join(u';'));
        entry->setNotes(notes());
        writeRare(entry, rare());
        if (commitUpdate) {
            const bool changed = entry->endUpdate();
            if (changed && m_database->isSearchActive() && m_database->currentSelectedEntry() == entry) {
                m_database->setProperty(PreserveSearchProperty, true);
            }
        }
        return true;
    }

    bool Card::saveAndClose()
    {
        if (m_retired || m_committing || !m_entry) {
            return false;
        }
        if (!m_create && !isModified()) {
            retire();
            return true;
        }
        const QScopedValueRollback committing(m_committing, true);
        if (!writeFormToEntry(true)) {
            return false;
        }
        const QPointer<Entry> entry = m_entry;
        const QPointer<DatabaseWidget> database = m_database;
        const QPointer<Group> folder = rare().group != m_rareBefore.group ? chosenGroup() : nullptr;
        if (m_create && !m_createFinished) {
            m_createFinished = true;
            auto finishCb = std::move(m_finishCreate);
            retire();
            if (finishCb) {
                finishCb(true);
            }
        } else {
            retire();
        }
        moveTo(database, entry, folder);
        return true;
    }

    // An item that goes to another folder takes the person along when the list on screen no longer holds it.
    void Card::moveTo(DatabaseWidget* database, Entry* entry, Group* folder)
    {
        if (!database || !entry || !folder || entry->group() == folder) {
            return;
        }
        entry->setGroup(folder);
        if (!database->isSearchActive() && database->currentGroup() != folder && !database->entryView()->indexFromEntry(entry).isValid()) {
            database->groupView()->setCurrentGroup(folder);
        }
        database->entryView()->setCurrentEntry(entry);
    }

    void Card::updateStrength()
    {
        const auto value = m_password->text();
        const auto colors = current();
        if (value.isEmpty()) {
            m_strength->setValue(0);
            m_strength->setColor(colors.danger);
            m_strengthLabel->clear();
            m_strengthLabel->hide();
            if (m_siteHint) {
                m_siteHint->hide();
            }
            return;
        }
        const auto strength = Watchtower::strengthOf(PasswordHealth(value));
        int level = 1;
        QString word;
        QRgb color = colors.danger;
        switch (strength) {
        case Watchtower::Strength::VeryWeak:
            level = 1;
            word = tr("Very weak");
            color = colors.danger;
            break;
        case Watchtower::Strength::Weak:
            level = 2;
            word = tr("Weak");
            color = colors.danger;
            break;
        case Watchtower::Strength::Good:
            level = 3;
            word = tr("Good");
            color = colors.accent;
            break;
        case Watchtower::Strength::Excellent:
            level = 4;
            word = tr("Strong");
            color = colors.accent;
            break;
        }
        m_strength->setValue(level);
        m_strength->setColor(color);
        m_strengthLabel->setText(word);
        auto palette = m_strengthLabel->palette();
        palette.setColor(QPalette::All, QPalette::WindowText, QColor(color));
        m_strengthLabel->setPalette(palette);
        m_strengthLabel->show();
        updateSiteHint();
    }

    void Card::updateSiteHint()
    {
        if (!m_siteHint || !m_url || !m_password) {
            return;
        }
        const QString value = m_password->text();
        if (value.isEmpty()) {
            m_siteHint->hide();
            return;
        }
        const QUrl parsed = Watchtower::websiteUrl(m_url->text());
        if (!parsed.isValid()) {
            m_siteHint->hide();
            return;
        }
        QString host = parsed.host().toLower();
        if (host.startsWith(QLatin1String("www."))) {
            host.remove(0, 4);
        }
        auto hasUpper = std::any_of(value.cbegin(), value.cend(), [](QChar c) { return c.isUpper(); });
        auto hasLower = std::any_of(value.cbegin(), value.cend(), [](QChar c) { return c.isLower(); });
        auto hasDigit = std::any_of(value.cbegin(), value.cend(), [](QChar c) { return c.isDigit(); });
        auto hasSymbol = std::any_of(value.cbegin(), value.cend(), [](QChar c) { return !c.isLetterOrNumber(); });

        struct SiteRule
        {
            const char* domain;
            const char* label;
            std::function<bool()> matches;
        };
        const SiteRule rules[] = {
            {"apple.com", "Apple", [&] { return value.size() >= 8 && value.size() <= 64 && hasUpper && hasLower && hasDigit; }},
            {"icloud.com", "Apple", [&] { return value.size() >= 8 && value.size() <= 64 && hasUpper && hasLower && hasDigit; }},
            {"paypal.com", "PayPal", [&] { return value.size() >= 8 && value.size() <= 20 && (hasDigit || hasSymbol); }},
            {"github.com", "GitHub", [&] { return value.size() >= 15 || (value.size() >= 8 && hasLower && hasDigit); }},
            {"microsoft.com", "Microsoft", [&] { return value.size() >= 8 && (int(hasUpper) + int(hasLower) + int(hasDigit) + int(hasSymbol)) >= 2; }},
            {"live.com", "Microsoft", [&] { return value.size() >= 8 && (int(hasUpper) + int(hasLower) + int(hasDigit) + int(hasSymbol)) >= 2; }},
            {"outlook.com", "Microsoft", [&] { return value.size() >= 8 && (int(hasUpper) + int(hasLower) + int(hasDigit) + int(hasSymbol)) >= 2; }},
            {"google.com", "Google", [&] { return value.size() >= 8; }},
            {"gmail.com", "Google", [&] { return value.size() >= 8; }},
        };
        for (const auto& rule : rules) {
            const QLatin1String dom(rule.domain);
            if (host == dom || host.endsWith(QLatin1Char('.') + dom)) {
                const bool ok = rule.matches();
                m_siteHint->setText(ok ? tr("Fits %1 password rules").arg(QLatin1String(rule.label))
                                       : tr("May not meet %1 minimum length or character rules").arg(QLatin1String(rule.label)));
                applySecondaryColor(m_siteHint);
                m_siteHint->show();
                return;
            }
        }
        m_siteHint->hide();
    }

    void Card::openGenerator()
    {
        auto* generator = PasswordGeneratorWidget::popupGenerator(this);
        m_generator = generator;
        generator->setPasswordVisible(false);
        generator->setPasswordLength(m_password->text().size());
        connect(generator, &PasswordGeneratorWidget::appliedPassword, this, [this](const QString& password) {
            m_password->setText(password);
            m_password->setCursorPosition(0);
        });
        connect(generator, &PasswordGeneratorWidget::closed, this, [this, generator] {
            if (auto* field = generator->findChild<PasswordWidget*>(QStringLiteral("editNewPassword"))) {
                field->setShowPassword(false);
                field->clear();
            }
            generator->hide();
            m_generator.clear();
        });
    }

    void Card::openTotp()
    {
        if (!m_totpDraft) {
            m_totpDraft = std::make_unique<Entry>();
            for (const auto& key : m_originalAttributes.customKeys()) {
                if (isTotpKey(key)) {
                    m_totpDraft->attributes()->set(key, original(key), m_originalAttributes.isProtected(key));
                }
            }
        }
        // The upstream dialog uses these values to label the OTP URI.
        if (!m_originalAttributes.isProtected(EntryAttributes::TitleKey)) {
            m_totpDraft->setTitle(m_title->text());
        }
        if (!m_originalAttributes.isProtected(EntryAttributes::UserNameKey)) {
            m_totpDraft->setUsername(m_username->text());
        }
        auto* dialog = new TotpSetupDialog(this, m_totpDraft.get());
        m_totpDialog = dialog;
        if (auto* seed = dialog->findChild<QLineEdit*>(QStringLiteral("seedEdit"))) {
            seed->setEchoMode(QLineEdit::Password);
            connect(dialog, &QDialog::finished, seed, [seed] { seed->setText({}); });
        }
        connect(dialog, &QDialog::finished, this, [this] { refreshTotpStatus(); });
        dialog->open();
    }

    void Card::addAttachment()
    {
        if (!m_attachments) {
            m_attachments = std::make_unique<EntryAttachments>();
            m_attachments->copyDataFrom(m_entry->attachments());
        }
        auto* picker = new EntryAttachmentsWidget(this);
        picker->hide();
        picker->linkAttachments(m_attachments.get());
        connect(picker, &EntryAttachmentsWidget::errorOccurred, this, [this](const QString& error) {
            showProblem(error);
        });
        const QScopedValueRollback picking(m_pickingAttachment, true);
        QMetaObject::invokeMethod(picker, "insertAttachments");
        delete picker;
        if (m_entry && !m_retired) {
            refreshFiles();
            refreshFolds();
            rebuildTabOrder();
        }
    }

    void Card::closePopups()
    {
        if (m_generator) {
            m_generator->close();
        }
        if (m_totpDialog) {
            m_totpDialog->close();
        }
    }

    void Card::rebuildTabOrder()
    {
        const auto order = focusOrder();
        for (int index = 1; index < order.size(); ++index) {
            QWidget::setTabOrder(order[index - 1], order[index]);
        }
    }

    void Card::collectTabWidgets(QLayout* layout, QList<QWidget*>& order) const
    {
        for (int index = 0; index < layout->count(); ++index) {
            auto* item = layout->itemAt(index);
            if (auto* nested = item->layout()) {
                collectTabWidgets(nested, order);
            } else if (auto* widget = item->widget()) {
                if (widget == m_scroll) {
                    collectTabWidgets(m_body, order);
                } else if (widget->focusPolicy() & Qt::TabFocus) {
                    order.append(widget);
                    if (qobject_cast<QLineEdit*>(widget)) {
                        for (auto* child : widget->findChildren<QToolButton*>(QString(),
                                                                               Qt::FindDirectChildrenOnly)) {
                            if (child->focusPolicy() & Qt::TabFocus) {
                                order.append(child);
                            }
                        }
                    }
                } else if (widget->layout()) {
                    collectTabWidgets(widget->layout(), order);
                }
            }
        }
    }

    void Card::focusNextField(QWidget* current)
    {
        QList<QWidget*> order;
        collectTabWidgets(m_body, order);
        for (int index = order.indexOf(current) + 1; index < order.size(); ++index) {
            auto* next = order[index];
            if (next->isVisibleTo(this) && (qobject_cast<QLineEdit*>(next) || qobject_cast<QTextEdit*>(next)
                                            || next == m_tags)) {
                next->setFocus(Qt::TabFocusReason);
                m_scroll->ensureWidgetVisible(next);
                return;
            }
        }
        focusTitle();
    }
} // namespace Qafl::Edit::detail
