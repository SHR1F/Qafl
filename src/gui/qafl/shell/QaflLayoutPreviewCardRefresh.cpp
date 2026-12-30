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
                clearDynamicRows();
                editor->show();
            }
        }

        void PreviewCard::clearSecrets()
        {
            closeGuidedRotation();
            m_totp->setEntry(nullptr);
            m_passkeyRow->setWords({});
            m_passkeyRow->hide();
            clearRecoveryState();
            clearDynamicRows();
            m_passwordText->wipe();
            m_passwordText->setMasked(true);
            refreshFacts(nullptr);
            refreshSiteLine(nullptr);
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
            for (auto* copy : {m_copyUsername, m_copyPassword, m_copyUrl, m_copyNotes, m_copyWebsite, m_recoveryCopyNext}) {
                copy->reset();
            }
            refreshFavoriteButton(m_preview, m_favorite, entry);
            syncHeaderActions(entry);
            refreshCopyButton(m_copyUsername, m_ui->entryUsernameLabel, !entry->username().isEmpty());
            refreshCopyButton(m_copyPassword, m_ui->entryPasswordLabel, !entry->password().isEmpty());
            refreshCopyButton(m_copyUrl, m_ui->entryUrlLabel, !entry->url().isEmpty());
            m_totp->setEntry(entry);
            m_safety->setEntry(entry);
            if (m_active) {
                refreshSections(entry);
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
            // Spec 1.6: a 64 px item tile and a 24 px title head the item pane.
            m_ui->entryIcon->setFixedSize(cards ? Metrics::s(64) : Metrics::s(24),
                                          cards ? Metrics::s(64) : Metrics::s(24));
            m_ui->groupIcon->setFixedSize(cards ? Metrics::s(32) : Metrics::s(24),
                                          cards ? Metrics::s(32) : Metrics::s(24));

            m_fill->setCardsMode(cards);
            m_fill->setEntry(m_entry);
            const int headerSide = cards ? Metrics::s(HeaderButton::Side) : Metrics::s(24);
            m_favorite->setFocusPolicy(Qt::TabFocus);
            m_favorite->setFixedSize(headerSide, headerSide);
            m_favorite->setIconSize(cards ? Metrics::size(18, 18) : Metrics::size(16, 16));
            const int eyeSide = cards ? Metrics::s(30) : Metrics::s(24);
            for (auto* button :
                 {m_ui->togglePasswordButton, m_ui->toggleUsernameButton, m_ui->toggleEntryNotesButton}) {
                button->setAutoRaise(true);
                button->setFocusPolicy(Qt::TabFocus);
                button->setFixedSize(eyeSide, eyeSide);
                button->setIconSize(cards ? Metrics::size(18, 18) : Metrics::size(16, 16));
                button->setProperty("qaflGhostToggle", cards);
            }
            for (auto* button : {m_copyUsername, m_copyPassword, m_copyUrl}) {
                button->setIconOnly(!cards);
                button->setFocusPolicy(cards ? Qt::NoFocus : Qt::TabFocus);
            }
            m_ui->entryTotpButton->setFocusPolicy(Qt::TabFocus);

            const QList<QWidget*> parked{m_ui->entryUrlTitleLabel,
                                         m_ui->entryTagsTitleLabel,
                                         m_ui->entryTagsList,
                                         m_ui->entryExpirationTitleLabel,
                                         m_ui->entryExpirationLabel,
                                         m_ui->attributesTitleLabel,
                                         m_ui->entryAttributesTable,
                                         m_ui->attachmentsTitleLabel,
                                         m_ui->entryAttachmentsWidget,
                                         m_ui->entrySequenceTitleLabel,
                                         m_ui->entrySequenceLabel,
                                         m_ui->entryAutotypeTree,
                                         m_ui->passwordScrollArea};
            if (cards) {
                m_ui->entryHorizontalLayout->removeWidget(m_fill);
                m_ui->entryHorizontalLayout->removeWidget(m_favorite);
                m_ui->entryCloseButton->hide();
                const int afterOpen = m_actions->indexOf(m_openSite) + 1;
                m_actions->insertWidget(afterOpen, m_fill);
                m_actions->addWidget(m_favorite);
                m_actions->addWidget(m_more);
                m_ui->horizontalLayout->removeWidget(m_ui->entryIcon);
                m_ui->horizontalLayout->removeWidget(m_ui->entryTitleLabel);
                m_ui->entryTitleLabel->setMinimumWidth(0);
                m_identity->insertWidget(0, m_ui->entryIcon, 0, Qt::AlignVCenter);
                m_nameLayout->insertWidget(1, m_ui->entryTitleLabel);

                // The original grids give their widgets away and get them back in their old places later.
                m_entryGrid.capture(m_ui->gridLayout);
                m_advancedGrid.capture(m_ui->gridLayout_1);
                m_autotypeGrid.capture(m_ui->gridLayout_3);
                m_ui->verticalLayout_4->removeWidget(m_ui->entryAutotypeTree);
                m_ui->gridLayout->setRowStretch(3, 0);

                m_ui->horizontalLayout_6->removeWidget(m_ui->toggleUsernameButton);
                m_ui->horizontalLayout_6->removeWidget(m_ui->entryUsernameLabel);
                m_ui->horizontalLayout_6->removeWidget(m_copyUsername);
                m_usernameName->insertWidget(0, m_ui->entryUsernameTitleLabel);
                m_usernameWords->insertWidget(2, m_ui->entryUsernameLabel);
                m_usernameEnd->addWidget(m_copyUsername, 0, Qt::AlignVCenter);
                m_usernameEnd->addWidget(m_ui->toggleUsernameButton, 0, Qt::AlignVCenter);

                m_ui->horizontalLayout_7->removeWidget(m_ui->togglePasswordButton);
                m_ui->horizontalLayout_7->removeWidget(m_ui->passwordScrollArea);
                m_ui->horizontalLayout_7->removeWidget(m_copyPassword);
                m_passwordName->insertWidget(0, m_ui->entryPasswordTitleLabel);
                m_passwordEnd->addWidget(m_copyPassword, 0, Qt::AlignVCenter);
                m_passwordEnd->addWidget(m_ui->togglePasswordButton, 0, Qt::AlignVCenter);

                m_ui->horizontalLayout_3->removeWidget(m_ui->toggleEntryNotesButton);
                m_ui->horizontalLayout_3->removeWidget(m_ui->entryNotesTextEdit);
                m_notesName->insertWidget(0, m_ui->entryNotesTitleLabel);
                m_notesWords->insertWidget(2, m_ui->entryNotesTextEdit);
                m_notesEnd->addWidget(m_ui->toggleEntryNotesButton, 0, Qt::AlignTop);

                for (auto* widget : parked) {
                    m_parkingLayout->addWidget(widget);
                }
                m_parkingLayout->addLayout(m_urlRow);

                m_ui->gridLayout->addWidget(m_page, 0, 0, 1, m_ui->gridLayout->columnCount());
                m_page->show();
                m_totp->setActive(true);
                m_safety->setAvailable(true);
                m_ui->entryUsernameLabel->setTextMargins(-2, 0, -2, 0);
            } else {
                closeGuidedRotation();
                m_safety->setAvailable(false);
                m_totp->setActive(false);
                clearDynamicRows();
                clearRecoveryState();
                refreshFacts(nullptr);
                m_passkeyRow->hide();
                refreshSiteLine(nullptr);

                // Everything back to its place in the original page.
                m_ui->gridLayout->removeWidget(m_page);
                m_page->hide();
                m_usernameName->removeWidget(m_ui->entryUsernameTitleLabel);
                m_usernameWords->removeWidget(m_ui->entryUsernameLabel);
                m_usernameEnd->removeWidget(m_copyUsername);
                m_usernameEnd->removeWidget(m_ui->toggleUsernameButton);
                m_ui->horizontalLayout_6->addWidget(m_ui->toggleUsernameButton);
                m_ui->horizontalLayout_6->addWidget(m_ui->entryUsernameLabel);
                m_ui->horizontalLayout_6->addWidget(m_copyUsername);

                m_passwordName->removeWidget(m_ui->entryPasswordTitleLabel);
                m_passwordEnd->removeWidget(m_copyPassword);
                m_passwordEnd->removeWidget(m_ui->togglePasswordButton);
                m_ui->horizontalLayout_7->addWidget(m_ui->togglePasswordButton);
                m_ui->horizontalLayout_7->addWidget(m_ui->passwordScrollArea);
                m_ui->horizontalLayout_7->addWidget(m_copyPassword);

                m_notesName->removeWidget(m_ui->entryNotesTitleLabel);
                m_notesWords->removeWidget(m_ui->entryNotesTextEdit);
                m_notesEnd->removeWidget(m_ui->toggleEntryNotesButton);
                m_ui->horizontalLayout_3->addWidget(m_ui->toggleEntryNotesButton);
                m_ui->horizontalLayout_3->addWidget(m_ui->entryNotesTextEdit);

                for (auto* widget : parked) {
                    m_parkingLayout->removeWidget(widget);
                }
                m_parkingLayout->removeItem(m_urlRow);
                m_urlRow->setParent(nullptr);

                m_entryGrid.restore();
                m_advancedGrid.restore();
                m_autotypeGrid.restore();
                m_ui->verticalLayout_4->addWidget(m_ui->entryAutotypeTree);
                m_ui->entryAutotypeTree->show();
                m_ui->gridLayout->setRowStretch(3, 1);

                m_actions->removeWidget(m_fill);
                m_actions->removeWidget(m_favorite);
                m_actions->removeWidget(m_more);
                m_identity->removeWidget(m_ui->entryIcon);
                m_nameLayout->removeWidget(m_ui->entryTitleLabel);
                m_ui->horizontalLayout->addWidget(m_ui->entryIcon);
                m_ui->horizontalLayout->addWidget(m_ui->entryTitleLabel);
                m_ui->entryHorizontalLayout->insertWidget(
                    m_ui->entryHorizontalLayout->indexOf(m_ui->entryCloseButton), m_fill);
                m_ui->entryHorizontalLayout->insertWidget(
                    m_ui->entryHorizontalLayout->indexOf(m_ui->entryCloseButton), m_favorite);
                m_favorite->show();
                m_ui->entryCloseButton->show();
                for (auto* button : {m_copyUsername, m_copyPassword, m_copyUrl}) {
                    button->setVisible(button->property("qaflValueVisible").toBool()
                                       && button->property(CopyHasValueProperty).toBool());
                }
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
                refreshSections(m_entry);
            }
            updateNotesHeight();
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
            if (watched == m_page && m_active && event->type() == QEvent::KeyPress) {
                const auto* key = static_cast<QKeyEvent*>(event);
                if (key->modifiers() == Qt::NoModifier) {
                    if (key->key() == Qt::Key_C && m_copyPassword->property(CopyHasValueProperty).toBool()) {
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
                    if (key->key() == Qt::Key_E && m_edit->isVisible()) {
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
                }
                break;
            case QEvent::StyleChange:
            case QEvent::ThemeChange:
                applyColors();
                if (m_entry && m_ui->togglePasswordButton->isChecked()) {
                    QMetaObject::invokeMethod(m_preview, "setPasswordVisible", Q_ARG(bool, true));
                }
                break;
            case QEvent::LanguageChange:
                refreshStaticText();
                updateHeading();
                if (m_active && m_entry) {
                    refreshSections(m_entry);
                }
                break;
            default:
                break;
            }
            return false;
        }

        void PreviewCard::syncHeaderActions(const Entry* entry)
        {
            if (!entry) {
                if (const auto* db = databaseWidget(m_preview); db && db->numberOfSelectedEntries() == 1) {
                    entry = db->currentSelectedEntry();
                }
            }
            const bool hasActions = m_active && isActive() && entry;
            const bool recycled = hasActions && entry->isRecycled();
            m_fill->setEntry(entry);
            // Signing in is what a login is for; a card or a key only keeps its website as a fact.
            const bool login = hasActions && QLatin1String(NewItem::detectType(entry).id) == QLatin1String("login");
            m_openSite->setVisible(login && !recycled && !entry->url().isEmpty() && databaseWidget(m_preview));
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
                m_restore->setText(m_restore->fontMetrics().elidedText(label, Qt::ElideRight, Metrics::s(205)));
                m_restore->setAccessibleName(label);
                m_restore->setToolTip(label);
            }
            arrangeHeaderActions();
        }

        // The page's width as if the scroll bar were always there. What the page looks like must not depend on
        // the bar: a shorter shape would hide it, the wider page would bring the taller shape and the bar back,
        // and the two would chase each other for ever.
        int PreviewCard::steadyWidth() const
        {
            if (!m_active || !m_entryScroll) {
                return m_page->width();
            }
            return m_entryScroll->width() - m_entryScroll->verticalScrollBar()->sizeHint().width();
        }

        bool PreviewCard::isNarrow() const
        {
            return steadyWidth() < Metrics::s(NarrowPage);
        }

        int PreviewCard::pageSide() const
        {
            return Metrics::s(isNarrow() ? 20 : 30);
        }

        void PreviewCard::arrangeHeaderActions()
        {
            // The name keeps a readable width; the buttons take a line of their own when there is no room beside it.
            const int tile = m_ui->entryIcon->maximumWidth();
            const int gaps = 2 * m_identity->spacing();
            const auto* title = m_ui->entryTitleLabel;
            const int name = qMin(Metrics::s(220), title->fontMetrics().horizontalAdvance(title->rawText()) + Metrics::s(4));
            // Added up here, because asking the layout to measure again asks for this arrangement again too.
            int buttons = 0;
            for (int i = 0; i < m_actions->count(); ++i) {
                const auto* item = m_actions->itemAt(i);
                if (!item->widget() || !item->widget()->isHidden()) {
                    buttons += item->sizeHint().width() + (item->widget() ? m_actions->spacing() : 0);
                }
            }
            const bool below = m_active
                               && qMin(Metrics::s(PageWidth), steadyWidth() - 2 * pageSide())
                                      < tile + gaps + name + buttons;
            if (below == m_actionsBelow) {
                return;
            }
            m_actionsBelow = below;
            if (below) {
                m_identity->removeWidget(m_actionsHost);
                m_headerLayout->addWidget(m_actionsHost, 0, Qt::AlignLeading);
            } else {
                m_headerLayout->removeWidget(m_actionsHost);
                m_identity->addWidget(m_actionsHost, 0, Qt::AlignVCenter);
            }
            m_actionsHost->show(); // a new parent hides it until the next turn of the event loop
        }

        void PreviewCard::updateHeading()
        {
            m_ui->entryTitleLabel->setRawText(m_active ? m_title : m_fullTitle);
            m_ui->entryTitleLabel->setToolTip(m_active ? m_title : QString());
            if (m_active) {
                m_ui->entryTitleLabel->setLayoutDirection(hasRtl(m_title) ? Qt::RightToLeft : Qt::LeftToRight);
                refreshSiteLine(m_entry.data());
            } else {
                refreshSiteLine(nullptr);
            }
        }

        void PreviewCard::refreshSiteLine(const Entry* entry)
        {
            const bool login = entry && QLatin1String(NewItem::detectType(entry).id) == QLatin1String("login");
            const QString site = m_active && login ? subtitleDomain(entry) : QString();
            m_siteLink->setRawText(site.isEmpty() ? QString() : isolateLtr(site));
            m_siteLink->setToolTip(site.isEmpty() ? QString() : entry->displayUrl());
            m_siteLink->setAccessibleName(site.isEmpty() ? QString() : EntryPreviewWidget::tr("Open %1").arg(site));
            m_siteLink->setEnabled(entry && !entry->isRecycled());
            m_siteLink->updateGeometry();
            m_siteLink->setVisible(!site.isEmpty());
            const QString kind = m_active && entry && site.isEmpty() ? TypeCards::kindLine(entry) : QString();
            m_kind->setText(kind);
            m_kind->setVisible(!kind.isEmpty());
        }

        void PreviewCard::maskPassword()
        {
            if (m_entry) {
                m_ui->togglePasswordButton->setChecked(false);
                QMetaObject::invokeMethod(m_preview, "setPasswordVisible", Q_ARG(bool, false));
            }
        }

        void PreviewCard::refreshPassword()
        {
            const bool shown = m_active && m_entry
                               && (m_ui->togglePasswordButton->isChecked()
                                   || !config()->get(Config::Security_HidePasswordPreviewPanel).toBool());
            m_passwordText->wipe();
            m_passwordText->setMasked(!shown);
            if (shown) {
                m_passwordText->setValue(m_entry->resolveMultiplePlaceholders(m_entry->password()), true, true);
            }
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

        void PreviewCard::applyTypography(bool cards)
        {
            Type::apply(m_ui->entryTitleLabel, cards ? Type::detailTitle : Type::title);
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
                for (auto* widget : QList<QWidget*>{m_ui->passwordScrollArea,
                                                    m_ui->passwordScrollArea->viewport(),
                                                    m_ui->entryExpirationLabel,
                                                    m_ui->entryAttributesTable}) {
                    widget->setPalette(QPalette());
                }
                return;
            }
            const auto colors = current();
            auto passwordPalette = m_ui->passwordScrollArea->palette();
            const QColor ground(colors.bgSurface);
            passwordPalette.setColor(QPalette::All, QPalette::Window, ground);
            passwordPalette.setColor(QPalette::All, QPalette::Base, ground);
            m_ui->passwordScrollArea->setPalette(passwordPalette);
            m_ui->passwordScrollArea->viewport()->setPalette(passwordPalette);
            auto expiryPalette = m_ui->entryExpirationLabel->palette();
            expiryPalette.setColor(QPalette::All, QPalette::WindowText, QColor(colors.textPrimary));
            m_ui->entryExpirationLabel->setPalette(expiryPalette);
            auto tablePalette = m_ui->entryAttributesTable->palette();
            tablePalette.setColor(QPalette::All, QPalette::Base, QColor(colors.bgSurface));
            m_ui->entryAttributesTable->setPalette(tablePalette);
        }

        void PreviewCard::refreshStaticText()
        {
            m_totpTitle->setText(EntryPreviewWidget::tr("One-time code"));
            m_usernameRow->setAccessibleName(EntryPreviewWidget::tr("Username"));
            m_passwordRow->setAccessibleName(EntryPreviewWidget::tr("Password"));
            m_totpRow->setAccessibleName(EntryPreviewWidget::tr("One-time code"));
            m_notesRow->setAccessibleName(EntryPreviewWidget::tr("Notes"));
            m_copyNotes->setAccessibleName(EntryPreviewWidget::tr("Copy notes"));
            m_copyNotes->setToolTip(EntryPreviewWidget::tr("Copy notes"));
            m_copyWebsite->setAccessibleName(EntryPreviewWidget::tr("Copy URL"));
            m_copyWebsite->setToolTip(EntryPreviewWidget::tr("Copy URL"));
            m_recoveryTitle->setText(EntryPreviewWidget::tr("Recovery codes"));
            m_recoveryCopyNext->setAccessibleName(EntryPreviewWidget::tr("Copy next"));
            m_recoveryCopyNext->setToolTip(EntryPreviewWidget::tr("Copy the next unused code"));
            m_openSite->setLabel(EntryPreviewWidget::tr("Open site"));
            const auto* editAction = m_preview->window()->findChild<QAction*>(QStringLiteral("actionEntryEdit"));
            m_edit->setLabel(EntryPreviewWidget::tr("Edit"), editAction ? editAction->shortcut() : QKeySequence());
            const auto moreText = EntryPreviewWidget::tr("More actions");
            m_more->setToolTip(moreText);
            m_more->setAccessibleName(moreText);
            m_moreAttachAction->setText(EntryPreviewWidget::tr("Attach a file"));
            m_moreAutoTypeAction->setText(EntryPreviewWidget::tr("Auto-Type"));
            m_moreAdvancedAction->setText(EntryPreviewWidget::tr("Advanced item properties"));
            m_moreLargeTypeAction->setText(EntryPreviewWidget::tr("Show in large type"));
            m_ui->entryUrlTitleLabel->setText(m_active ? EntryPreviewWidget::tr("Website") : m_originalUrlTitle);
            updateNotesHeight();
        }

        void PreviewCard::alignText()
        {
            const auto leading = QStyle::visualAlignment(m_preview->layoutDirection(), Qt::AlignLeading);
            for (auto it = m_labelAlignments.cbegin(); it != m_labelAlignments.cend(); ++it) {
                it.key()->setAlignment(m_active ? (it.value() & Qt::AlignVertical_Mask) | leading : it.value());
            }
            const auto userLeading = (m_usernameAlignment & Qt::AlignVertical_Mask) | leading;
            m_ui->entryUsernameLabel->setAlignment(m_active ? userLeading : m_usernameAlignment);
            if (m_active) {
                m_totpTitle->setAlignment(Qt::AlignVCenter | leading);
                m_kind->setAlignment(Qt::AlignVCenter | leading);
                m_ui->entryPasswordLabel->setLayoutDirection(Qt::LeftToRight);
                m_ui->entryUrlLabel->setLayoutDirection(Qt::LeftToRight);
                m_ui->entryTitleLabel->setLayoutDirection(hasRtl(m_title) ? Qt::RightToLeft : Qt::LeftToRight);
            } else {
                m_ui->entryUsernameLabel->unsetLayoutDirection();
                m_ui->entryPasswordLabel->unsetLayoutDirection();
                m_ui->entryUrlLabel->unsetLayoutDirection();
                m_ui->entryTitleLabel->unsetLayoutDirection();
            }
            for (auto notes : {m_ui->entryNotesTextEdit, m_ui->groupNotesTextEdit}) {
                auto option = notes->document()->defaultTextOption();
                option.setAlignment(m_active ? leading : Qt::AlignLeft);
                notes->document()->setDefaultTextOption(option);
            }
            auto tags = m_ui->entryTagsList;
            tags->setProperty(CardTagsProperty, m_active && m_preview->isRightToLeft());
            tags->tags(tags->tags());
        }

        void PreviewCard::repositionValue(QHBoxLayout* row, QWidget* value, bool cards)
        {
            auto item = row->takeAt(row->indexOf(value));
            row->insertItem(cards ? 0 : 1, item);
        }

        void PreviewCard::setScrollable(QVBoxLayout* layout, QWidget* contents, QScrollArea*& scroll, bool cards)
        {
            if (cards) {
                if (!scroll) {
                    scroll = new QScrollArea(layout->parentWidget());
                    scroll->setObjectName(contents->objectName() + QStringLiteral("Scroll"));
                    scroll->setFrameShape(QFrame::NoFrame);
                    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
                    scroll->setWidgetResizable(true);
                    scroll->setFocusPolicy(Qt::NoFocus); // Clicks in the details card keep focus in the item list.
                    scroll->viewport()->setAutoFillBackground(false);
                    scroll->setProperty("qaflOnSurface", true); // for the scroll bar's track
                    setColor(scroll, &Tokens::bgSurface, {QPalette::Window, QPalette::Base});
                }
                layout->removeWidget(contents);
                scroll->setWidget(contents);
                contents->setAutoFillBackground(false);
                layout->addWidget(scroll);
                scroll->show();
            } else {
                layout->removeWidget(scroll);
                scroll->hide();
                scroll->takeWidget();
                contents->setAutoFillBackground(false);
                layout->addWidget(contents);
                contents->show();
            }
        }
    } // namespace detail
} // namespace Qafl::Layout
