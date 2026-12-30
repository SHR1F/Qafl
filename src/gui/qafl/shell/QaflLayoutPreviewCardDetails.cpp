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

#include "gui/qafl/shell/QaflLayout.h"
#include "gui/qafl/shell/QaflLayout_p.h"

namespace Qafl::Layout
{
    namespace detail
    {
        void PreviewCard::startGuidedRotation()
        {
            if (!m_active || !m_entry || m_entry->isRecycled()) {
                return;
            }
            auto* database = databaseWidget(m_preview);
            if (database && !canEditEntries(database)) {
                return;
            }
            if (m_rotationBar && m_rotationBar->entry() == m_entry) {
                m_rotationBar->show();
                m_rotationWrap->show();
                if (auto* copyNew = m_rotationBar->findChild<QPushButton*>(QStringLiteral("qaflRotateCopyNew"))) {
                    copyNew->setFocus(Qt::OtherFocusReason);
                }
                return;
            }
            closeGuidedRotation();
            m_rotationBar = new Cockpit::GuidedRotationBar(m_rotationWrap, m_entry.data(), database);
            m_rotationLayout->addWidget(m_rotationBar);
            m_rotationBar->show();
            m_rotationWrap->show();
            connect(m_rotationBar, &Cockpit::GuidedRotationBar::finished, this, [this](bool saved) {
                closeGuidedRotation();
                if (saved && m_entry) {
                    m_preview->refresh();
                }
            });
            if (auto* copyNew = m_rotationBar->findChild<QPushButton*>(QStringLiteral("qaflRotateCopyNew"))) {
                copyNew->setFocus(Qt::OtherFocusReason);
            }
        }

        void PreviewCard::closeGuidedRotation()
        {
            if (m_rotationBar) {
                auto* bar = m_rotationBar.data();
                if (auto* focused = QApplication::focusWidget();
                    focused && (focused == bar || bar->isAncestorOf(focused))) {
                    if (m_passwordRow && m_passwordRow->isVisible() && m_passwordRow->isEnabled()
                        && (m_passwordRow->focusPolicy() & Qt::TabFocus) != 0) {
                        m_passwordRow->setFocus(Qt::OtherFocusReason);
                    } else if (m_copyPassword && m_copyPassword->isVisible() && m_copyPassword->isEnabled()
                               && m_copyPassword->focusPolicy() != Qt::NoFocus) {
                        m_copyPassword->setFocus(Qt::OtherFocusReason);
                    } else if (m_edit && m_edit->isVisible() && m_edit->isEnabled()) {
                        m_edit->setFocus(Qt::OtherFocusReason);
                    } else {
                        m_preview->setFocus(Qt::OtherFocusReason);
                    }
                }
                m_rotationBar.clear();
                bar->disconnect(this);
                bar->wipeAndClose();
                m_rotationLayout->removeWidget(bar);
                bar->deleteLater();
            }
            if (m_rotationWrap) {
                m_rotationWrap->hide();
            }
        }

        QMenu* PreviewCard::findEntryContextMenu()
        {
            auto* window = m_preview->window();
            if (!window) {
                return nullptr;
            }
            auto* autoTypeAction = window->findChild<QAction*>(QStringLiteral("actionEntryAutoType"));
            if (!autoTypeAction) {
                return nullptr;
            }
            for (auto* menu : window->findChildren<QMenu*>()) {
                if (menu->parentWidget() == window && menu->actions().contains(autoTypeAction)) {
                    return menu;
                }
            }
            return nullptr;
        }

        void PreviewCard::augmentEntryContextMenu(QMenu* menu)
        {
            if (!menu || m_augmentedMenu == menu) {
                return;
            }
            unaugmentEntryContextMenu(menu);
            auto addMenuAction = [menu](QAction* action) {
                if (action && !menu->actions().contains(action)) {
                    menu->addAction(action);
                }
            };
            menu->addSeparator();
            addMenuAction(m_moreLargeTypeAction);
            addMenuAction(m_moreAttachAction);
            addMenuAction(m_moreAutoTypeAction);
            addMenuAction(m_moreAdvancedAction);
            m_augmentedMenu = menu;
            connect(menu, &QMenu::aboutToHide, this, [this, menu] { unaugmentEntryContextMenu(menu); });
        }

        void PreviewCard::unaugmentEntryContextMenu(QMenu* menu)
        {
            if (!menu) {
                return;
            }
            for (auto* action : {m_moreLargeTypeAction, m_moreAttachAction, m_moreAutoTypeAction, m_moreAdvancedAction}) {
                if (action) {
                    menu->removeAction(action);
                }
            }
            if (m_augmentedMenu == menu) {
                m_augmentedMenu.clear();
            }
        }

        void PreviewCard::clearRecoveryState()
        {
            {
                const QSignalBlocker blocked(m_recoveryReveal);
                m_recoveryReveal->setChecked(false);
            }
            for (auto& item : m_recoveryItems) {
                item.code.fill(QChar());
            }
            m_recoveryItems.clear();
            rebuildRecoveryRows();
        }

        void PreviewCard::refreshRecoveryCodes(const Entry* entry)
        {
            clearRecoveryState();
            const auto raw = entry && entry->attributes()
                                 ? entry->attributes()->value(QLatin1String(Watchtower::RecoveryCodesAttribute))
                                 : QString();
            m_recoveryItems = raw.trimmed().isEmpty() ? QList<Watchtower::RecoveryCodeItem>()
                                                      : Watchtower::parseRecoveryCodes(raw);
            if (m_recoveryItems.isEmpty()) {
                return;
            }
            int remaining = 0;
            int total = 0;
            Watchtower::recoveryCodeStats(entry, remaining, total);
            setColor(m_recoveryCount,
                     remaining <= 2 ? &Tokens::warning : &Tokens::textSecondary,
                     {QPalette::WindowText});
            m_recoveryCount->setText(EntryPreviewWidget::tr("%1 of %2 left").arg(remaining).arg(total));
            m_recoveryCopyNext->setEnabled(remaining > 0);
            rebuildRecoveryRows();
        }

        void PreviewCard::rebuildRecoveryRows()
        {
            for (const auto& row : std::exchange(m_recoveryRows, {})) {
                m_recovery->removeRow(row);
            }
            m_recovery->rows().constFirst()->setVisible(!m_recoveryItems.isEmpty());
            const bool revealed = m_recoveryReveal->isChecked();
            m_recoveryReveal->setIcon(
                icons()->icon(revealed ? QStringLiteral("password-show-on") : QStringLiteral("password-show-off"),
                              true,
                              QColor(current().textSecondary)));
            const auto eye = revealed ? EntryPreviewWidget::tr("Hide") : EntryPreviewWidget::tr("Reveal");
            m_recoveryReveal->setAccessibleName(eye);
            m_recoveryReveal->setToolTip(eye);
            const bool editable =
                m_entry && !m_entry->isRecycled() && canEditEntries(databaseWidget(m_preview));
            for (int i = 0; i < m_recoveryItems.size(); ++i) {
                const auto& item = m_recoveryItems.at(i);
                auto* row = new QWidget(m_recovery);
                auto* line = new QHBoxLayout(row);
                line->setContentsMargins(Metrics::s(Metrics::Space4), Metrics::s(6), Metrics::s(Metrics::Space4), Metrics::s(6));
                line->setSpacing(Metrics::s(Metrics::Space3));
                auto* code = new ValueText(row);
                code->setObjectName(QStringLiteral("qaflRecoveryItemCode"));
                code->setMono(true);
                code->setValue(item.code, true);
                code->setMasked(!revealed, 8);
                code->setCrossedOut(item.used);
                auto* used = new QCheckBox(EntryPreviewWidget::tr("Used"), row);
                used->setObjectName(QStringLiteral("qaflRecoveryItemCheck"));
                used->setChecked(item.used);
                used->setEnabled(editable);
                Type::apply(used, Type::listSecondary);
                connect(used, &QCheckBox::toggled, this, [this, i](bool checked) {
                    if (!m_entry || i >= m_recoveryItems.size()) {
                        return;
                    }
                    m_recoveryItems[i].used = checked;
                    auto* target = m_entry.data();
                    const QString serialized = Watchtower::serializeRecoveryCodes(m_recoveryItems);
                    target->beginUpdate();
                    target->attributes()->set(QLatin1String(Watchtower::RecoveryCodesAttribute), serialized, true);
                    target->endUpdate();
                    m_preview->refresh();
                });
                line->addWidget(code, 1, Qt::AlignVCenter);
                line->addWidget(used, 0, Qt::AlignVCenter);
                m_recovery->addRow(row);
                m_recoveryRows.append(row);
            }
        }

        void PreviewCard::moveDetectedNoteSecret()
        {
            auto* database = databaseWidget(m_preview);
            if (!m_entry || m_entry->isRecycled() || !canEditEntries(database)) {
                return;
            }
            auto match = SafetySummary::detectNoteSecret(m_entry->notes(), true);
            if (!match.found || match.secretValue.isEmpty() || match.matchStart < 0 || match.matchLength <= 0) {
                return;
            }
            auto* target = const_cast<Entry*>(m_entry.data());
            QString baseName = match.fieldName.trimmed();
            if (baseName.isEmpty()) {
                baseName = EntryPreviewWidget::tr("Secret");
            }
            QString attrName = baseName;
            int suffix = 2;
            const auto existingKeys = target->attributes()->keys();
            while (existingKeys.contains(attrName)) {
                attrName = QStringLiteral("%1 %2").arg(baseName).arg(suffix++);
            }
            QString updatedNotes = target->notes();
            if (match.matchStart + match.matchLength <= updatedNotes.size()) {
                updatedNotes.replace(
                    match.matchStart, match.matchLength, EntryPreviewWidget::tr("[moved to protected field]"));
            }
            target->beginUpdate();
            target->attributes()->set(attrName, match.secretValue, true);
            target->setNotes(updatedNotes);
            target->endUpdate();
            match.secretValue.fill(QChar());
            match.secretValue.clear();
            m_preview->refresh();
        }
    } // namespace detail
} // namespace Qafl::Layout
