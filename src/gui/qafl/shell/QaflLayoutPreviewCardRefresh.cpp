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
        QWidget* PreviewCard::editorHost() const
        {
            return m_ui->pageEntry;
        }

        void PreviewCard::prepareForCreateEditor()
        {
            clearSecrets();
            m_previewWasHidden = m_preview->isHidden();
            m_ui->stackedWidget->setCurrentWidget(m_ui->pageEntry);
        }

        void PreviewCard::showEditor(QWidget* editor)
        {
            if (editor) {
                m_previewWasHidden = m_preview->isHidden();
                m_ui->verticalLayout_3->addWidget(editor, 1);
                m_preview->show();
            } else {
                if (m_editor) {
                    m_ui->verticalLayout_3->removeWidget(m_editor);
                }
                m_preview->setVisible(!m_previewWasHidden);
                // Closing the inline editor must not strand focus on the removed
                // editor or deactivate the main window; hand focus back to the
                // entry view so shortcuts (e.g. Ctrl+K) keep working.
                if (auto* database = databaseWidget(m_preview)) {
                    if (auto* view = database->entryView()) {
                        m_preview->window()->activateWindow();
                        view->setFocus(Qt::OtherFocusReason);
                    }
                }
            }
            m_editor = editor;
            syncHeaderActions(m_entry);
            m_ui->entryTabWidget->setVisible(!editor);
            if (editor) {
                closeGuidedRotation();
                maskPassword();
                if (m_typeCards) {
                    m_typeCards->clearSecrets();
                }
                editor->show();
            }
        }

        void PreviewCard::clearSecrets()
        {
            closeGuidedRotation();
            if (m_clipboardCountdown) {
                m_clipboardCountdown->clearCountdown();
            }
            m_totp->setEntry(nullptr);
            m_passkeyVisible = false;
            m_passkeyDetailLabel->clear();
            m_passkeyRow->hide();
            m_dividerBeforePasskey->hide();
            clearRecoveryState();
            m_linkedTargetUuid = QUuid();
            if (m_linkedLoginPill) {
                m_linkedLoginPill->setText({});
                m_linkedLoginPill->hide();
            }
            if (m_typeCards) {
                m_typeCards->clearSecrets();
            }
            m_handledAttributes.clear();
            clearDynamicRows();
            rebuildContextChips(nullptr);
            refreshSubtitle(nullptr);
            m_notesExpanded = false;
            m_title.clear();
            m_fullTitle.clear();
            m_path.clear();
            m_pathParts.clear();
            m_ui->entryTitleLabel->setRawText({});
        }

        void PreviewCard::setEntry(const Entry* entry)
        {
            if (m_rotationBar && m_rotationBar->entry() != entry) {
                closeGuidedRotation();
            }
            if (m_editor) {
                maskPassword();
            }
            m_fill->setEntry(entry);
            if (m_recoveryReveal) {
                const QSignalBlocker blocked(m_recoveryReveal);
                m_recoveryReveal->setChecked(false);
            }
            refreshFavoriteButton(m_preview, m_favorite, entry);
            syncHeaderActions(entry);
            refreshCopyButton(m_copyUsername, m_ui->entryUsernameLabel, !entry->username().isEmpty());
            refreshCopyButton(m_copyPassword, m_ui->entryPasswordLabel, !entry->password().isEmpty());
            refreshCopyButton(m_copyUrl, m_ui->entryUrlLabel, !entry->url().isEmpty());
            m_largeTypePassword->hide();
            updatePasswordActionChips();
            m_totp->setEntry(entry);
            m_safety->setEntry(entry);
            if (m_active) {
                refreshCardsSections(entry);
            }
        }

        void PreviewCard::apply(bool cards)
        {
            if (cards == m_active) {
                return;
            }
            m_active = cards;
            m_preview->setMinimumWidth(cards ? Metrics::s(Settings::MinimumCardWidth) : 0);
            m_preview->setAutoFillBackground(true);
            m_ui->verticalLayout_7->setContentsMargins(0, 0, 0, 0);
            m_ui->pageEntry->layout()->setContentsMargins(cards ? QMargins() : Metrics::margins(16, 16));
            m_ui->entryGeneralTab->layout()->setContentsMargins(
                cards ? QMargins()
                      : QMargins(
                            Metrics::s(Metrics::Space2), Metrics::s(Metrics::Space1), Metrics::s(Metrics::Space2), 0));
            m_ui->entryTabWidget->setDocumentMode(cards);
            m_ui->entryTabWidget->tabBar()->setVisible(!cards);
            m_ui->entryTabWidget->setFocusProxy(cards ? nullptr : m_ui->entryTabWidget->tabBar());
            if (cards) {
                m_ui->entryTabWidget->setCurrentIndex(0);
            }
            m_ui->groupTabWidget->setDocumentMode(cards);
            m_ui->entryIcon->setFixedSize(cards ? Metrics::s(56) : Metrics::s(24),
                                          cards ? Metrics::s(56) : Metrics::s(24));
            m_ui->groupIcon->setFixedSize(cards ? Metrics::s(32) : Metrics::s(24),
                                          cards ? Metrics::s(32) : Metrics::s(24));

            m_fill->setCardsMode(cards);
            m_fill->setEntry(m_entry);
            m_favorite->setFocusPolicy(Qt::TabFocus);
            m_favorite->setFixedSize(cards ? Metrics::s(32) : Metrics::s(24), cards ? Metrics::s(32) : Metrics::s(24));
            m_favorite->setIconSize(cards ? Metrics::size(17, 17) : Metrics::size(16, 16));

            for (auto* button : {m_copyUsername,
                                 m_copyPassword,
                                 m_copyUrl,
                                 m_ui->togglePasswordButton,
                                 m_ui->toggleUsernameButton,
                                 m_ui->toggleEntryNotesButton}) {
                button->setAutoRaise(true);
                button->setFocusPolicy(Qt::TabFocus);
                button->setFixedSize(cards ? Metrics::s(28) : Metrics::s(24), cards ? Metrics::s(28) : Metrics::s(24));
                button->setIconSize(Metrics::size(16, 16));
                if (button == m_ui->toggleUsernameButton || button == m_ui->toggleEntryNotesButton) {
                    button->setProperty("qaflGhostToggle", cards);
                }
            }
            for (auto* button : {m_copyUsername, m_copyPassword, m_copyUrl}) {
                button->setFocusPolicy(cards ? Qt::NoFocus : Qt::TabFocus);
                if (cards) {
                    button->setToolButtonStyle(Qt::ToolButtonIconOnly);
                    button->setFixedSize(Metrics::s(28), Metrics::s(28));
                }
            }
            if (!cards) {
                for (auto* button : {m_ui->togglePasswordButton, m_largeTypePassword, m_copyPassword}) {
                    button->setToolButtonStyle(Qt::ToolButtonIconOnly);
                    button->setText({});
                    button->setFixedSize(Metrics::s(24), Metrics::s(24));
                }
            }
            m_ui->entryTotpButton->setFocusPolicy(Qt::TabFocus);

            if (cards) {
                // Move header widgets into top bar and title block.
                m_ui->entryHorizontalLayout->removeWidget(m_fill);
                m_ui->entryHorizontalLayout->removeWidget(m_favorite);
                m_ui->entryCloseButton->hide();
                m_topBarActions->insertWidget(0, m_fill, 0, Qt::AlignVCenter);
                m_identityLayout->addWidget(m_favorite, 0, Qt::AlignVCenter);
                m_trailingActions->addWidget(m_more, 0, Qt::AlignVCenter);

                m_ui->horizontalLayout->removeWidget(m_ui->entryIcon);
                m_ui->horizontalLayout->removeWidget(m_ui->entryTitleLabel);
                m_ui->entryTitleLabel->setMinimumWidth(0);
                m_identityLayout->insertWidget(0, m_ui->entryIcon, 0, Qt::AlignVCenter);
                m_heroText->insertWidget(0, m_ui->entryTitleLabel);

                // Capture upstream grids and place fields into Cards containers.
                m_entryGrid.capture(m_ui->gridLayout);
                m_advancedGrid.capture(m_ui->gridLayout_1);
                m_autotypeGrid.capture(m_ui->gridLayout_3);
                m_ui->verticalLayout_4->removeWidget(m_ui->entryAutotypeTree);
                m_ui->gridLayout->setRowStretch(3, 0);

                m_ui->horizontalLayout_6->removeWidget(m_ui->toggleUsernameButton);
                m_ui->horizontalLayout_6->removeWidget(m_ui->entryUsernameLabel);
                m_ui->horizontalLayout_6->removeWidget(m_copyUsername);
                m_usernameCol->addWidget(m_ui->entryUsernameTitleLabel);
                m_usernameCol->addWidget(m_ui->entryUsernameLabel);
                m_usernameActions->addWidget(m_ui->toggleUsernameButton, 0, Qt::AlignVCenter);
                m_usernameActions->addWidget(m_copyUsername, 0, Qt::AlignVCenter);

                m_ui->horizontalLayout_7->removeWidget(m_ui->togglePasswordButton);
                m_ui->horizontalLayout_7->removeWidget(m_ui->passwordScrollArea);
                m_ui->horizontalLayout_7->removeWidget(m_copyPassword);
                m_passwordHeaderRow->insertWidget(0, m_ui->entryPasswordTitleLabel);
                m_passwordCol->addLayout(m_passwordHeaderRow);
                m_passwordCol->addWidget(m_ui->passwordScrollArea);
                m_passwordActions->addWidget(m_ui->togglePasswordButton, 0, Qt::AlignVCenter);
                m_passwordActions->addWidget(m_copyPassword, 0, Qt::AlignVCenter);
                m_largeTypePassword->hide();
                m_clipboardCountdown->setActive(true);

                m_websiteLayout->addWidget(m_ui->entryUrlTitleLabel);
                m_websiteLayout->addLayout(m_urlRow);

                repositionValue(m_ui->horizontalLayout_3, m_ui->entryNotesTextEdit, true);
                m_notesLayout->addWidget(m_ui->entryNotesTitleLabel);
                m_ui->entryNotesTitleLabel->hide();
                m_notesLayout->addLayout(m_ui->horizontalLayout_3);
                m_notesLayout->removeWidget(m_notesShowMoreBtn);
                m_notesLayout->addWidget(m_notesShowMoreBtn, 0, Qt::AlignLeading);

                m_tagsLayout->addWidget(m_ui->entryTagsTitleLabel);
                m_ui->entryTagsTitleLabel->hide();
                m_tagsLayout->addWidget(m_ui->entryTagsList);

                m_timestampsGrid->addWidget(m_ui->entryExpirationTitleLabel, 2, 0);
                m_timestampsGrid->addWidget(m_ui->entryExpirationLabel, 2, 1);

                m_attributesLayout->addWidget(m_ui->attributesTitleLabel);
                m_attributesLayout->addWidget(m_ui->entryAttributesTable);
                m_attachmentsLayout->addWidget(m_ui->attachmentsTitleLabel);
                m_attachmentsLayout->addWidget(m_ui->entryAttachmentsWidget);
                m_autotypeLayout->addWidget(m_ui->entrySequenceTitleLabel);
                m_autotypeLayout->addWidget(m_ui->entrySequenceLabel);
                m_autotypeLayout->addWidget(m_ui->entryAutotypeTree);

                m_ui->gridLayout->addWidget(m_cardsContainer, 0, 0, 1, m_ui->gridLayout->columnCount());
                m_cardsContainer->show();

                m_totp->setActive(true);
                if (auto* totpValue = m_preview->findChild<QLabel*>(QStringLiteral("qaflTotpValue"))) {
                    Type::apply(totpValue, Type::sectionHeading);
                }
                if (auto* totpProgress = m_preview->findChild<QWidget*>(QStringLiteral("entryTotpProgress"))) {
                    totpProgress->setFixedSize(Metrics::s(16), Metrics::s(16));
                }
                if (auto* totpCopy = m_preview->findChild<QToolButton*>(QStringLiteral("qaflCopyTotp"))) {
                    totpCopy->setToolButtonStyle(Qt::ToolButtonIconOnly);
                    totpCopy->setFixedSize(Metrics::s(28), Metrics::s(28));
                }
                m_safety->setAvailable(true);
                m_ui->entryUsernameLabel->setTextMargins(0, 0, 0, 0);
                m_ui->entryAttributesTable->setMaximumHeight(Metrics::s(160));
                m_ui->entryAttachmentsWidget->setMaximumHeight(Metrics::s(160));
                m_ui->entryAutotypeTree->setMaximumHeight(Metrics::s(120));
            } else {
                closeGuidedRotation();
                m_clipboardCountdown->setActive(false);
                m_largeTypePassword->hide();
                m_safety->setAvailable(false);
                m_totp->setActive(false);
                if (m_typeCards) {
                    m_typeCards->clearSecrets();
                    m_typeCards->hide();
                }
                m_handledAttributes.clear();
                syncAttributesDeduplication();
                m_showUsernameRow = true;
                m_showPasswordRow = true;
                m_showNoPasswordRow = false;
                m_showWebsiteRow = false;
                if (m_websiteLink) {
                    m_websiteLink->hide();
                }
                m_ui->entryUrlLabel->show();
                syncWebsiteCopyVisibility();
                m_totpVisible = false;
                updateFieldsCardVisibility();

                // Restore widgets back to original Designer layouts.
                m_ui->gridLayout->removeWidget(m_cardsContainer);
                m_cardsContainer->hide();

                m_usernameCol->removeWidget(m_ui->entryUsernameTitleLabel);
                m_usernameCol->removeWidget(m_ui->entryUsernameLabel);
                m_usernameActions->removeWidget(m_ui->toggleUsernameButton);
                m_usernameActions->removeWidget(m_copyUsername);
                m_ui->horizontalLayout_6->addWidget(m_ui->toggleUsernameButton);
                m_ui->horizontalLayout_6->addWidget(m_ui->entryUsernameLabel);
                m_ui->horizontalLayout_6->addWidget(m_copyUsername);

                m_passwordHeaderRow->removeWidget(m_ui->entryPasswordTitleLabel);
                m_passwordCol->removeItem(m_passwordHeaderRow);
                m_passwordCol->removeWidget(m_ui->passwordScrollArea);
                m_passwordActions->removeWidget(m_ui->togglePasswordButton);
                m_passwordActions->removeWidget(m_largeTypePassword);
                m_passwordActions->removeWidget(m_copyPassword);
                m_ui->horizontalLayout_7->addWidget(m_ui->togglePasswordButton);
                m_ui->horizontalLayout_7->addWidget(m_ui->passwordScrollArea);
                m_ui->horizontalLayout_7->addWidget(m_copyPassword);

                m_websiteLayout->removeWidget(m_ui->entryUrlTitleLabel);
                m_websiteLayout->removeItem(m_urlRow);
                m_urlRow->setParent(nullptr);
                m_notesLayout->removeWidget(m_ui->entryNotesTitleLabel);
                m_ui->entryNotesTitleLabel->show();
                m_notesLayout->removeItem(m_ui->horizontalLayout_3);
                m_ui->horizontalLayout_3->setParent(nullptr);
                repositionValue(m_ui->horizontalLayout_3, m_ui->entryNotesTextEdit, false);
                m_tagsLayout->removeWidget(m_ui->entryTagsTitleLabel);
                m_tagsLayout->removeWidget(m_ui->entryTagsList);
                m_timestampsGrid->removeWidget(m_ui->entryExpirationTitleLabel);
                m_timestampsGrid->removeWidget(m_ui->entryExpirationLabel);

                m_attributesLayout->removeWidget(m_ui->attributesTitleLabel);
                m_attributesLayout->removeWidget(m_ui->entryAttributesTable);
                m_attachmentsLayout->removeWidget(m_ui->attachmentsTitleLabel);
                m_attachmentsLayout->removeWidget(m_ui->entryAttachmentsWidget);
                m_autotypeLayout->removeWidget(m_ui->entrySequenceTitleLabel);
                m_autotypeLayout->removeWidget(m_ui->entrySequenceLabel);
                m_autotypeLayout->removeWidget(m_ui->entryAutotypeTree);

                m_ui->entryAttributesTable->setMaximumHeight(QWIDGETSIZE_MAX);
                m_ui->entryAttachmentsWidget->setMaximumHeight(QWIDGETSIZE_MAX);
                m_ui->entryAttachmentsWidget->show();
                m_ui->attachmentsTitleLabel->show();
                m_ui->entryAutotypeTree->setMaximumHeight(QWIDGETSIZE_MAX);

                m_entryGrid.restore();
                m_advancedGrid.restore();
                m_autotypeGrid.restore();
                m_ui->verticalLayout_4->addWidget(m_ui->entryAutotypeTree);
                m_ui->entryAutotypeTree->show();
                m_ui->gridLayout->setRowStretch(3, 1);

                m_topBar->hide();
                refreshSubtitle(nullptr);
                if (m_chipsHost) {
                    m_chipsHost->hide();
                }
                m_favorite->show();
                m_identityLayout->removeWidget(m_favorite);
                m_topBarActions->removeWidget(m_fill);
                m_trailingActions->removeWidget(m_more);
                m_identityLayout->removeWidget(m_ui->entryIcon);
                m_heroText->removeWidget(m_ui->entryTitleLabel);
                m_ui->horizontalLayout->addWidget(m_ui->entryIcon);
                m_ui->horizontalLayout->addWidget(m_ui->entryTitleLabel);
                m_ui->entryHorizontalLayout->insertWidget(
                    m_ui->entryHorizontalLayout->indexOf(m_ui->entryCloseButton), m_fill);
                m_ui->entryHorizontalLayout->insertWidget(
                    m_ui->entryHorizontalLayout->indexOf(m_ui->entryCloseButton), m_favorite);
                m_ui->entryCloseButton->show();
            }

            repositionValue(m_ui->horizontalLayout_4, m_ui->groupNotesTextEdit, cards);
            if (cards) {
                m_groupFields.stack();
            } else {
                m_groupFields.unstack();
            }

            setScrollable(m_ui->verticalLayout_5, m_ui->entryGeneralWidget, m_entryScroll, cards);
            setScrollable(m_ui->verticalLayout_8, m_ui->groupGeneralWidget, m_groupScroll, cards);
            syncHeaderActions(m_entry);
            applyTypography(cards);
            applyColors();
            refreshStaticText();
            if (cards && m_entry) {
                refreshCardsSections(m_entry);
            }
            updateEntryNotesHeight();
            m_ui->groupNotesTextEdit->setMaximumHeight(cards ? Metrics::s(128) : QWIDGETSIZE_MAX);
            updateHeading();
            alignText();
            m_preview->update();
        }

        void PreviewCard::setTitle(const QString& title, const QString& fullTitle, const Group* group)
        {
            // An item with no title reads "Untitled" with its folder path underneath, never the
            // path itself as the heading.
            const bool untitled = title.trimmed().isEmpty();
            m_title = untitled ? QCoreApplication::translate("Qafl::Home", "Untitled") : title;
            m_fullTitle = untitled ? m_title : fullTitle;
            m_pathParts = group ? group->hierarchy() : QStringList{};
            refreshBreadcrumb();
            updateHeading();
        }

        void PreviewCard::refreshBreadcrumb()
        {
            m_path = formatBreadcrumb(m_pathParts, m_preview->isRightToLeft());
        }

        bool PreviewCard::eventFilter(QObject* watched, QEvent* event)
        {
            if (watched == m_notesCard && (event->type() == QEvent::HoverEnter || event->type() == QEvent::HoverLeave)) {
                syncNotesCopyVisibility();
            }
            if (watched == m_cardsContainer && m_active && event->type() == QEvent::KeyPress) {
                const auto* key = static_cast<QKeyEvent*>(event);
                if (key->modifiers() == Qt::NoModifier) {
                    if (key->key() == Qt::Key_C && m_copyPassword
                        && m_copyPassword->property(CopyHasValueProperty).toBool()) {
                        m_copyPassword->click();
                        return true;
                    }
                    if (key->key() == Qt::Key_R && m_ui->togglePasswordButton->isVisible()) {
                        m_ui->togglePasswordButton->click();
                        return true;
                    }
                    if (key->key() == Qt::Key_L && m_entry && !m_entry->password().isEmpty()) {
                        showPasswordLargeType();
                        return true;
                    }
                    if (key->key() == Qt::Key_E && m_edit && m_edit->isVisible()) {
                        m_edit->click();
                        return true;
                    }
                }
            }
            switch (event->type()) {
            case QEvent::LayoutDirectionChange:
                if (m_active) {
                    refreshBreadcrumb();
                    updateHeading();
                    alignText();
                    m_lastEditedToggle->update();
                }
                break;
            case QEvent::StyleChange:
            case QEvent::ThemeChange:
                applyColors();
                refreshStaticIcons();
                if (m_entry && m_ui->togglePasswordButton->isChecked()) {
                    QMetaObject::invokeMethod(m_preview, "setPasswordVisible", Q_ARG(bool, true));
                }
                break;
            case QEvent::LanguageChange:
                refreshStaticText();
                refreshTimestamps();
                updateHeading();
                break;
            default:
                break;
            }
            return false;
        }

        void PreviewCard::syncHeaderActions(const Entry* entry)
        {
            if (!entry && m_preview) {
                if (const auto* db = databaseWidget(m_preview); db && db->numberOfSelectedEntries() == 1) {
                    entry = db->currentSelectedEntry();
                }
            }
            const bool hasActions = m_active && isActive() && entry;
            const bool recycled = hasActions && entry->isRecycled();
            m_fill->setEntry(entry);
            m_topBar->setVisible(hasActions && !m_editor);
            m_openSite->setVisible(hasActions && !recycled && !entry->url().isEmpty()
                                   && databaseWidget(m_preview));
            m_edit->setVisible(hasActions && canEditEntry(m_preview, entry));
            m_more->setVisible(hasActions);
            m_restore->setVisible(recycled);
            if (m_active) {
                m_favorite->setVisible(hasActions && !recycled);
            }
            if (recycled) {
                const auto* folder = entry->previousParentGroup();
                const auto label = folder && !folder->isRecycled() && !folder->name().isEmpty()
                                       ? EntryPreviewWidget::tr("Restore to %1").arg(folder->name())
                                       : EntryPreviewWidget::tr("Restore");
                m_restore->setText(m_restore->fontMetrics().elidedText(label, Qt::ElideRight, 205));
                m_restore->setAccessibleName(label);
                m_restore->setToolTip(label);
            }
        }

        void PreviewCard::maskPassword()
        {
            if (m_entry) {
                m_ui->togglePasswordButton->setChecked(false);
                QMetaObject::invokeMethod(m_preview, "setPasswordVisible", Q_ARG(bool, false));
            }
        }

        void PreviewCard::applyTypography(bool cards)
        {
            Type::apply(m_ui->entryTitleLabel, Type::title);
            Type::apply(m_ui->entryPasswordLabel, cards ? Type::fieldValueMono : Type::mono);
            Type::apply(m_ui->entryUsernameLabel, cards ? Type::fieldValue : Type::body);
            Type::apply(m_ui->entryUrlLabel, cards ? Type::fieldValue : Type::body);
            Type::apply(m_ui->entryExpirationLabel, cards ? Type::metaText : Type::body);
            const auto labelStyle = cards ? Type::fieldLabel : Type::bodyStrong;
            for (QLabel* label : {m_ui->entryUsernameTitleLabel,
                                  m_ui->entryPasswordTitleLabel,
                                  m_ui->entryUrlTitleLabel,
                                  m_ui->entryNotesTitleLabel,
                                  m_ui->entryTagsTitleLabel,
                                  m_ui->entryExpirationTitleLabel,
                                  m_ui->attributesTitleLabel,
                                  m_ui->attachmentsTitleLabel,
                                  m_ui->entrySequenceTitleLabel}) {
                Type::apply(label, labelStyle);
            }
        }

        void PreviewCard::applyColors()
        {
            if (!isActive()) {
                m_ui->passwordScrollArea->setPalette(QPalette());
                m_ui->passwordScrollArea->viewport()->setPalette(QPalette());
                m_lastEditedToggle->setPalette(QPalette());
                m_ui->entryExpirationLabel->setPalette(QPalette());
                m_ui->entryAttributesTable->setPalette(QPalette());
                return;
            }
            const auto colors = current();
            auto passwordPalette = m_ui->passwordScrollArea->palette();
            const QColor fieldBg(m_active ? colors.bgElevated : colors.bgSurface);
            passwordPalette.setColor(QPalette::All, QPalette::Window, fieldBg);
            passwordPalette.setColor(QPalette::All, QPalette::Base, fieldBg);
            m_ui->passwordScrollArea->setPalette(passwordPalette);
            m_ui->passwordScrollArea->viewport()->setPalette(passwordPalette);

            auto togglePalette = m_lastEditedToggle->palette();
            togglePalette.setColor(QPalette::All, QPalette::ButtonText, QColor(colors.textSecondary));
            togglePalette.setColor(QPalette::All, QPalette::WindowText, QColor(colors.textSecondary));
            m_lastEditedToggle->setPalette(togglePalette);

            auto expPalette = m_ui->entryExpirationLabel->palette();
            expPalette.setColor(QPalette::All, QPalette::WindowText,
                                QColor(m_active ? colors.textSecondary : colors.textPrimary));
            m_ui->entryExpirationLabel->setPalette(expPalette);

            auto tablePalette = m_ui->entryAttributesTable->palette();
            tablePalette.setColor(QPalette::All, QPalette::Base, QColor(colors.bgSurface));
            m_ui->entryAttributesTable->setPalette(tablePalette);
        }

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

        void PreviewCard::refreshStaticText()
        {
            m_totpTitleLabel->setText(EntryPreviewWidget::tr("One-time code"));
            m_passkeyTitleLabel->setText(EntryPreviewWidget::tr("Passkey"));
            const auto largeTypeText = EntryPreviewWidget::tr("Show in large type");
            m_largeTypePassword->setToolTip(largeTypeText);
            m_largeTypePassword->setAccessibleName(largeTypeText);
            m_createdTitleLabel->setText(EntryPreviewWidget::tr("Created"));
            m_modifiedTitleLabel->setText(EntryPreviewWidget::tr("Last modified"));
            if (m_recoveryTitleLabel) {
                m_recoveryTitleLabel->setText(EntryPreviewWidget::tr("Recovery codes"));
            }
            if (m_recoveryCopyNext) {
                const auto copyNextText = EntryPreviewWidget::tr("Copy next");
                m_recoveryCopyNext->setText(copyNextText);
                m_recoveryCopyNext->setToolTip(copyNextText);
            }
            updateRecoveryRevealText();
            updatePasswordActionChips();
            m_openSite->setLabel(EntryPreviewWidget::tr("Open site"));
            auto* window = m_preview->window();
            const auto* editAction = window->findChild<QAction*>(QStringLiteral("actionEntryEdit"));
            m_edit->setLabel(EntryPreviewWidget::tr("Edit"), editAction ? editAction->shortcut() : QKeySequence());
            const auto moreText = EntryPreviewWidget::tr("More actions");
            m_more->setToolTip(moreText);
            m_more->setAccessibleName(moreText);
            m_passkeyBadge->setText(EntryPreviewWidget::tr("Site-bound"));
            if (m_noTotpSetupBtn) {
                m_noTotpSetupBtn->setText(EntryPreviewWidget::tr("Add one-time code"));
            }
            if (m_noPasswordBtn) {
                m_noPasswordBtn->setText(EntryPreviewWidget::tr("Add password"));
            }
            if (m_historyLinkBtn) {
                m_historyLinkBtn->setText(EntryPreviewWidget::tr("History"));
            }
            if (m_moreAttachAction) {
                m_moreAttachAction->setText(EntryPreviewWidget::tr("Attach a file"));
            }
            if (m_moreAutoTypeAction) {
                m_moreAutoTypeAction->setText(EntryPreviewWidget::tr("Auto-Type"));
            }
            if (m_moreAdvancedAction) {
                m_moreAdvancedAction->setText(EntryPreviewWidget::tr("Advanced item properties"));
            }
            if (m_moreLargeTypeAction) {
                m_moreLargeTypeAction->setText(EntryPreviewWidget::tr("Show in large type"));
            }
            updateNotesCollapse();
            if (m_notesCard) {
                m_notesCard->setTitle(EntryPreviewWidget::tr("Notes"));
            }
            if (m_attachmentsCard) {
                m_attachmentsCard->setTitle(EntryPreviewWidget::tr("Attachments"));
                if (m_addAttachmentBtn) {
                    m_addAttachmentBtn->setText(EntryPreviewWidget::tr("+ Add file"));
                }
            }
            if (m_historyCard) {
                m_historyCard->setTitle(EntryPreviewWidget::tr("Item history"));
            }
            if (m_advancedCard) {
                m_advancedCard->setTitle(EntryPreviewWidget::tr("Advanced item properties"));
                if (m_changeLogoBtn) {
                    m_changeLogoBtn->setText(EntryPreviewWidget::tr("Change logo…"));
                }
                if (m_openClassicBtn) {
                    m_openClassicBtn->setText(EntryPreviewWidget::tr("Open in classic editor"));
                }
            }
            m_ui->entryUrlTitleLabel->setText(m_active ? EntryPreviewWidget::tr("Website") : m_originalUrlTitle);
        }

        void PreviewCard::refreshStaticIcons()
        {
            const auto colors = current();
            if (m_folderChipIcon) {
                m_folderChipIcon->setPixmap(
                    icons()->icon(QStringLiteral("folder"), true, QColor(colors.textSecondary))
                        .pixmap(m_folderChipIcon->size(), m_folderChipIcon->devicePixelRatioF()));
            }
            m_largeTypePassword->setIcon(
                icons()->icon(QStringLiteral("monitor"), true, QColor(colors.textSecondary)));
            if (m_passkeyPlate) {
                m_passkeyPlate->update();
            }
            if (m_noTotpIcon) {
                m_noTotpIcon->setPixmap(
                    icons()->icon(QStringLiteral("entry-new"), true, QColor(colors.accent))
                        .pixmap(m_noTotpIcon->size(), m_noTotpIcon->devicePixelRatioF()));
            }
            if (m_noPasswordIcon) {
                m_noPasswordIcon->setPixmap(
                    icons()->icon(QStringLiteral("entry-new"), true, QColor(colors.accent))
                        .pixmap(m_noPasswordIcon->size(), m_noPasswordIcon->devicePixelRatioF()));
            }
            if (m_recoveryReveal) {
                m_recoveryReveal->setIcon(
                    icons()->icon(QStringLiteral("password-show"), true, QColor(colors.textSecondary)));
            }
            if (m_recoveryCopyNext) {
                m_recoveryCopyNext->setIcon(
                    icons()->icon(QStringLiteral("attributes-copy"), true, QColor(colors.textSecondary)));
            }
            if (m_linkedLoginPill) {
                m_linkedLoginPill->setIcon(
                    icons()->icon(QStringLiteral("entry-clone"), true, QColor(colors.accent)));
            }
        }
    } // namespace detail
} // namespace Qafl::Layout
