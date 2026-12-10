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

#include "config-keepassx.h"
#include "gui/styles/qafl/QaflCards.h"
#include "gui/qafl/shell/QaflCockpit.h"
#include "gui/qafl/entry/QaflEdit.h"
#ifdef KPXC_FEATURE_BROWSER
#include "gui/qafl/entry/QaflEnrollTotp.h"
#endif
#include "gui/qafl/home/QaflHome.h"
#include "gui/styles/qafl/QaflIcons.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflMotion.h"
#include "gui/qafl/home/QaflNewItem.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/entry/QaflQrScanner.h"
#include "gui/qafl/safety/QaflSafetySummary.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/qafl/shell/QaflShell.h"
#include "gui/qafl/entry/QaflSiteLogos.h"
#include "gui/styles/qafl/QaflType.h"
#include "gui/qafl/entry/QaflTypeCards.h"
#include "gui/qafl/safety/QaflWatchtower.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/EntryAttributes.h"
#include "core/EntrySearcher.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "core/Totp.h"
#include "gui/Clipboard.h"
#include "gui/DatabaseWidget.h"
#include "gui/EntryPreviewWidget.h"
#include "gui/Icons.h"
#include "gui/entry/EntryView.h"
#include "gui/group/GroupModel.h"
#include "gui/group/GroupView.h"
#include "gui/tag/TagModel.h"
#include "gui/tag/TagView.h"
#include "ui_EntryPreviewWidget.h"

#include <QAbstractItemModel>
#include <QAbstractItemView>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QEasingCurve>
#include <QElapsedTimer>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QHash>
#include <QHeaderView>
#include <QIconEngine>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListView>
#include <QLocale>
#include <QMenu>
#include <QMouseEvent>
#include <QMimeData>
#include <QPainter>
#include <QPushButton>
#include <QRegularExpressionValidator>
#include <QScreen>
#include <QScopedValueRollback>
#include <QSet>
#include <QTimer>
#include <QScrollArea>
#include <QScrollBar>
#include <QStyleOption>
#include <QStyledItemDelegate>
#include <QStackedWidget>
#include <QTabBar>
#include <QTabWidget>
#include <QTextBlockFormat>
#include <QTextCursor>
#include <QTextEdit>
#include <QSplitter>
#include <QToolButton>
#include <QTreeView>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <array>
#include <functional>
#include <iterator>
#include <memory>
#include <vector>
#include <utility>

namespace Qafl::Layout
{
    namespace detail
    {
        void PreviewCard::updateHeading()
        {
            m_ui->entryTitleLabel->setRawText(m_active ? m_title : m_fullTitle);
            m_ui->entryTitleLabel->setToolTip(m_active ? m_title : QString());
            if (m_active) {
                m_ui->entryTitleLabel->setLayoutDirection(hasRtl(m_title) ? Qt::RightToLeft : Qt::LeftToRight);
                m_itemType->setText(m_entry ? NewItem::typeName(NewItem::detectType(m_entry)) : QString());
                m_itemType->hide();
                m_groupPath->setRawText(m_path);
                m_groupPath->setToolTip(m_path);
                const bool hasPath = !m_groupPath->rawText().isEmpty();
                m_folderIcon->setVisible(hasPath);
                m_groupPath->setVisible(true);
            } else {
                m_folderIcon->hide();
                m_groupPath->hide();
            }
        }

        void PreviewCard::rebuildMetaTags(const Entry* entry)
        {
            if (!m_metaTagsLayout) {
                return;
            }
            while (auto* item = m_metaTagsLayout->takeAt(0)) {
                delete item->widget();
                delete item;
            }
            const auto tags = entry ? previewTags(entry) : QStringList{};
            const int shown = qMin(3, tags.size());
            for (int i = 0; i < shown; ++i) {
                auto* chip = new MetaTagChip(m_metaTagsHost);
                chip->setText(tags.at(i));
                chip->setToolTip(tags.at(i));
                m_metaTagsLayout->addWidget(chip, 0, Qt::AlignVCenter);
            }
            if (tags.size() > shown) {
                auto* chip = new MetaTagChip(m_metaTagsHost);
                chip->setObjectName(QStringLiteral("qaflMetaTagOverflow"));
                chip->setText(QStringLiteral("+%1").arg(tags.size() - shown));
                chip->setToolTip(tags.join(QStringLiteral(", ")));
                m_metaTagsLayout->addWidget(chip, 0, Qt::AlignVCenter);
            }
            m_metaTagsHost->setVisible(shown > 0);
        }

        void PreviewCard::showPasswordLargeType()
        {
            if (!m_active || !m_entry || m_entry->password().isEmpty()) {
                return;
            }
            const QString secret = m_entry->resolveMultiplePlaceholders(m_entry->password());
            if (!secret.isEmpty()) {
                Cockpit::showLargeType(m_preview, m_title, secret, databaseWidget(m_preview));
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

        void PreviewCard::arrangeHeaderActions()
        {
            const auto margins = m_topBarLayout->contentsMargins();
            const int usableWidth = m_topBar->width() - margins.left() - margins.right();
            const int inlineWidth = m_topBarActions->sizeHint().width() + m_trailingActions->sizeHint().width()
                                    + 2 * m_topBarLayout->horizontalSpacing();
            const bool stack = usableWidth < inlineWidth;
            if (stack == m_headerActionsStacked) {
                return;
            }
            m_headerActionsStacked = stack;
            m_topBarLayout->removeWidget(m_trailingActionsHost);
            if (stack) {
                m_topBarLayout->addWidget(m_trailingActionsHost, 1, 0, 1, 3, Qt::AlignTrailing);
            } else {
                m_topBarLayout->addWidget(m_trailingActionsHost, 0, 2, Qt::AlignTrailing);
            }
        }

        void PreviewCard::updatePasswordActionChips()
        {
            if (!m_active) {
                return;
            }
            const int btn = Metrics::s(28);
            auto styleGhost = [btn](QToolButton* button) {
                if (!button) {
                    return;
                }
                button->setAutoRaise(true);
                button->setToolButtonStyle(Qt::ToolButtonIconOnly);
                button->setIconSize(Metrics::size(16, 16));
                if (button->minimumSize() != QSize(btn, btn) || button->maximumSize() != QSize(btn, btn)) {
                    button->setFixedSize(btn, btn);
                }
            };
            styleGhost(m_ui->togglePasswordButton);
            styleGhost(m_copyPassword);
            styleGhost(m_copyUsername);
            styleGhost(m_copyUrl);
            for (auto* button : {m_copyPassword, m_copyUsername, m_copyUrl}) {
                if (auto* copyBtn = dynamic_cast<CopyActionButton*>(button)) {
                    copyBtn->setQuietStyle(true);
                }
            }
            if (m_largeTypePassword) {
                m_largeTypePassword->hide();
            }
            for (auto* row : {m_usernameRow, m_passwordRow, m_websiteBlock}) {
                if (auto* hoverRow = dynamic_cast<HoverCopyRow*>(row)) {
                    hoverRow->syncCopyVisibility();
                }
            }
        }

        void PreviewCard::clearRecoveryState()
        {
            if (m_recoveryReveal) {
                const QSignalBlocker blocked(m_recoveryReveal);
                m_recoveryReveal->setChecked(false);
                updateRecoveryRevealText();
            }
            for (auto& item : m_recoveryItems) {
                item.code.fill(QChar());
                item.code.clear();
            }
            m_recoveryItems.clear();
            if (m_recoveryListLayout) {
                while (auto* child = m_recoveryListLayout->takeAt(0)) {
                    delete child->widget();
                    delete child;
                }
            }
            if (m_recoveryCountLabel) {
                m_recoveryCountLabel->clear();
            }
            if (m_recoveryBlock) {
                m_recoveryBlock->hide();
            }
        }

        void PreviewCard::updateRecoveryRevealText()
        {
            if (!m_recoveryReveal) {
                return;
            }
            const auto label = m_recoveryReveal->isChecked() ? EntryPreviewWidget::tr("Hide")
                                                             : EntryPreviewWidget::tr("Reveal");
            m_recoveryReveal->setText(label);
            m_recoveryReveal->setToolTip(label);
        }

        void PreviewCard::refreshRecoveryCard(const Entry* entry)
        {
            clearRecoveryState();
            if (!m_recoveryBlock || !entry) {
                return;
            }
            const auto* attrs = entry->attributes();
            if (!attrs) {
                return;
            }
            const auto raw = attrs->value(QLatin1String(Watchtower::RecoveryCodesAttribute));
            if (raw.trimmed().isEmpty()) {
                return;
            }
            m_recoveryItems = Watchtower::parseRecoveryCodes(raw);
            if (m_recoveryItems.isEmpty()) {
                return;
            }
            int remaining = 0;
            int total = 0;
            Watchtower::recoveryCodeStats(entry, remaining, total);
            const auto colors = current();
            setColor(m_recoveryCountLabel,
                     remaining <= 2 ? &Tokens::warning : &Tokens::textSecondary,
                     {QPalette::WindowText});
            m_recoveryCountLabel->setText(EntryPreviewWidget::tr("%1 of %2 left").arg(remaining).arg(total));
            m_recoveryCopyNext->setEnabled(remaining > 0);
            m_recoveryBlock->show();
            rebuildRecoveryRows();
            Q_UNUSED(colors);
        }

        void PreviewCard::rebuildRecoveryRows()
        {
            if (!m_recoveryListLayout) {
                return;
            }
            while (auto* child = m_recoveryListLayout->takeAt(0)) {
                delete child->widget();
                delete child;
            }
            const bool revealed = m_recoveryReveal && m_recoveryReveal->isChecked();
            const auto* database = databaseWidget(m_preview);
            const bool editable = m_entry && !m_entry->isRecycled() && canEditEntries(database);
            const auto colors = current();
            for (int i = 0; i < m_recoveryItems.size(); ++i) {
                const auto& item = m_recoveryItems.at(i);
                auto* row = new QWidget(m_recoveryListContainer);
                auto* rowLayout = new QHBoxLayout(row);
                rowLayout->setContentsMargins(0, 0, 0, 0);
                rowLayout->setSpacing(Metrics::s(10));

                auto* check = new QCheckBox(EntryPreviewWidget::tr("Used"), row);
                check->setObjectName(QStringLiteral("qaflRecoveryItemCheck"));
                check->setChecked(item.used);
                check->setEnabled(editable);
                Type::apply(check, Type::metaText);
                connect(check, &QCheckBox::toggled, this, [this, i](bool checked) {
                    if (!m_entry || i < 0 || i >= m_recoveryItems.size()) {
                        return;
                    }
                    m_recoveryItems[i].used = checked;
                    auto* target = const_cast<Entry*>(m_entry.data());
                    const QString serialized = Watchtower::serializeRecoveryCodes(m_recoveryItems);
                    target->beginUpdate();
                    target->attributes()->set(
                        QLatin1String(Watchtower::RecoveryCodesAttribute), serialized, true);
                    target->endUpdate();
                    m_preview->refresh();
                });

                auto* codeLabel = new QLabel(row);
                codeLabel->setObjectName(QStringLiteral("qaflRecoveryItemCode"));
                codeLabel->setTextFormat(Qt::PlainText);
                codeLabel->setLayoutDirection(Qt::LeftToRight);
                codeLabel->setAlignment(
                    QStyle::visualAlignment(m_preview->layoutDirection(), Qt::AlignLeading) | Qt::AlignVCenter);
                Type::apply(codeLabel, Type::fieldValueMono);
                auto font = codeLabel->font();
                font.setStrikeOut(item.used);
                codeLabel->setFont(font);
                setColor(codeLabel,
                         item.used ? &Tokens::textSecondary : &Tokens::textPrimary,
                         {QPalette::WindowText});
                if (revealed) {
                    codeLabel->setText(item.code);
                } else {
                    const QString trimmed = item.code.trimmed();
                    const int maskLen = qBound(4, trimmed.size(), 12);
                    codeLabel->setText(QString(maskLen, QChar(0x2022)));
                }

                rowLayout->addWidget(check, 0, Qt::AlignVCenter);
                rowLayout->addWidget(codeLabel, 1, Qt::AlignVCenter);
                m_recoveryListLayout->addWidget(row);
            }
            Q_UNUSED(colors);
        }

        void PreviewCard::refreshLinkedLoginPill(const Entry* entry)
        {
            m_linkedTargetUuid = QUuid();
            if (!m_linkedLoginPill) {
                return;
            }
            m_linkedLoginPill->hide();
            m_linkedLoginPill->setText({});
            if (!entry || !entry->database() || !entry->attributes()) {
                return;
            }
            QUuid targetUuid;
            for (const QString& key : {EntryAttributes::PasswordKey, EntryAttributes::UserNameKey}) {
                if (entry->attributes()->isReference(key)) {
                    targetUuid = entry->attributes()->referenceUuid(key);
                    if (!targetUuid.isNull()) {
                        break;
                    }
                }
            }
            if (targetUuid.isNull() || targetUuid == entry->uuid()) {
                return;
            }
            const Entry* target = entry->database()->rootGroup()->findEntryByUuid(targetUuid);
            if (!target || target->title().isEmpty()) {
                return;
            }
            m_linkedTargetUuid = targetUuid;
            m_linkedLoginPill->setText(EntryPreviewWidget::tr("Sign in with %1").arg(target->title()));
            m_linkedLoginPill->show();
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
