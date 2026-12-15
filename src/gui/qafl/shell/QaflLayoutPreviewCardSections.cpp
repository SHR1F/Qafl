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
#include <QTextBlock>
#include <QTextBlockFormat>
#include <QTextLayout>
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
        void PreviewCard::updateFieldsCardVisibility()
        {
            if (!m_fieldsCard || !m_fieldsLayout) {
                return;
            }
            m_usernameRow->setVisible(m_showUsernameRow);
            m_passwordRow->setVisible(m_showPasswordRow);
            if (m_noPasswordRow) {
                m_noPasswordRow->setVisible(m_showNoPasswordRow && !m_showPasswordRow);
            }
            m_websiteBlock->setVisible(m_showWebsiteRow);
            if (m_totpRow) {
                m_totpRow->setVisible(m_totpVisible);
            }
            if (m_noTotpRow) {
                m_noTotpRow->setVisible(m_showNoTotpRow && !m_totpVisible);
            }
            m_passkeyRow->setVisible(m_passkeyVisible);
            // The safety line explains the rows above it, so it never keeps the card open on its own
            // (a Wi-Fi or API key card shows its secret, and its safety note, in the type card instead).
            bool anyVisible = m_showUsernameRow || m_showPasswordRow || m_showNoPasswordRow || m_showWebsiteRow
                              || m_totpVisible || m_passkeyVisible || (m_noTotpRow && !m_noTotpRow->isHidden())
                              || !m_customRows.isEmpty() || !m_extraUrlRows.isEmpty();
            m_fieldsCard->setVisible(anyVisible);
            // Dividers follow each row's own shown/hidden state (isHidden), not isVisible(): the
            // item pane is often refreshed while it is hidden, and then every row reads as invisible.
            bool havePreviousRow = false;
            QList<HairlineDivider*> pending;
            for (int i = 0; i < m_fieldsLayout->count(); ++i) {
                auto* widget = m_fieldsLayout->itemAt(i)->widget();
                if (!widget) {
                    continue;
                }
                if (auto* divider = dynamic_cast<HairlineDivider*>(widget)) {
                    pending.append(divider);
                    continue;
                }
                if (widget->isHidden()) {
                    // A hidden row keeps the dividers around it pending for the next shown row.
                    continue;
                }
                // Exactly one hairline between two shown rows: the one nearest the lower row.
                for (qsizetype d = 0; d < pending.size(); ++d) {
                    pending[d]->setVisible(havePreviousRow && d == pending.size() - 1);
                }
                pending.clear();
                havePreviousRow = true;
            }
            for (auto* divider : pending) {
                divider->setVisible(false);
            }
            if (m_verificationBlock) {
                m_verificationBlock->hide();
            }
        }

        void PreviewCard::refreshWebsiteLink(const Entry* entry)
        {
            if (!m_websiteLink) {
                return;
            }
            if (m_useHttpsBtn) {
                auto* database = databaseWidget(m_preview);
                m_useHttpsBtn->setVisible(m_active && entry && !entry->isRecycled() && database
                                          && canEditEntries(database) && Watchtower::usesPlainHttp(entry->url()));
            }
            const QString full = (m_active && entry) ? entry->displayUrl().trimmed() : QString();
            if (full.isEmpty()) {
                m_websiteLink->setRawText({});
                m_websiteLink->setToolTip({});
                m_websiteLink->hide();
                m_ui->entryUrlLabel->setVisible(!m_active);
                syncWebsiteCopyVisibility();
                return;
            }
            // The domain when the address has one; otherwise (a file path, cmd://, a bare word) the text as stored.
            QString shown = subtitleDomain(entry);
            if (shown.isEmpty()) {
                shown = full;
            }
            m_websiteLink->setRawText(isolateLtr(shown));
            m_websiteLink->setToolTip(full);
            m_websiteLink->setAccessibleName(EntryPreviewWidget::tr("Open %1").arg(shown));
            m_websiteLink->setAccessibleDescription(full);
            m_ui->entryUrlLabel->hide();
            m_websiteLink->show();
            syncWebsiteCopyVisibility();
        }

        void PreviewCard::syncWebsiteCopyVisibility()
        {
            if (!m_copyUrl) {
                return;
            }
            const bool shown = (m_websiteLink && m_websiteLink->isVisible()) || m_ui->entryUrlLabel->isVisible();
            m_copyUrl->setProperty("qaflValueVisible", shown);
            if (auto* hoverRow = hoverCopyRowFor(m_copyUrl)) {
                hoverRow->syncCopyVisibility();
            } else {
                m_copyUrl->setVisible(shown && m_copyUrl->property(CopyHasValueProperty).toBool());
            }
        }

        void PreviewCard::clearDynamicRows()
        {
            auto clearRows = [this](QList<QPointer<QWidget>>& rows) {
                for (auto& row : rows) {
                    if (row) {
                        m_fieldsLayout->removeWidget(row.data());
                        delete row.data();
                    }
                }
                rows.clear();
            };
            clearRows(m_customRows);
            clearRows(m_extraUrlRows);
        }

        void PreviewCard::rebuildCustomRows(const Entry* entry)
        {
            auto clearRows = [this](QList<QPointer<QWidget>>& rows) {
                for (auto& row : rows) {
                    if (row) {
                        m_fieldsLayout->removeWidget(row.data());
                        delete row.data();
                    }
                }
                rows.clear();
            };
            clearRows(m_customRows);
            if (!entry || !entry->attributes() || !m_active) {
                m_extraRowsSignature.clear();
                return;
            }
            const auto* attrs = entry->attributes();
            const int addIndex = m_fieldsLayout->indexOf(m_dividerBeforeAddTotp);
            int insertAt = addIndex;
            for (const auto& key : visibleCustomAttributes(attrs)) {
                const bool isTotp = key == Totp::ATTRIBUTE_OTP || key == Totp::ATTRIBUTE_SEED
                                    || key == Totp::ATTRIBUTE_SETTINGS || key == Totp::KP2_TOTP_SECRET
                                    || key == Totp::KP2_TOTP_ALGORITHM || key == Totp::KP2_TOTP_LENGTH
                                    || key == Totp::KP2_TOTP_PERIOD;
                if (m_handledAttributes.contains(key) || isTotp
                    || key.startsWith(EntryAttributes::AdditionalUrlAttribute)
                    || EntryAttributes::isPasskeyAttribute(key)) {
                    continue;
                }
                const QString value = entry->resolveMultiplePlaceholders(attrs->value(key));
                if (value.isEmpty()) {
                    continue;
                }
                const bool protect = attrs->isProtected(key);
                auto* divider = new HairlineDivider(m_fieldsCard);
                auto* row = new HoverCopyRow(m_fieldsCard);
                row->setObjectName(QStringLiteral("qaflCustomFieldRow"));
                row->setAccessibleName(key);
                row->setMinimumHeight(Metrics::detailFieldMinHeight());
                auto* rowLayout = new QHBoxLayout(row);
                rowLayout->setContentsMargins(
                    Metrics::s(Metrics::Space4), Metrics::s(7), Metrics::s(14), Metrics::s(7));
                rowLayout->setSpacing(Metrics::s(Metrics::Space3));
                auto* col = new QVBoxLayout;
                col->setContentsMargins(0, 0, 0, 0);
                col->setSpacing(Metrics::s(2));
                auto* label = new QLabel(key, row);
                label->setTextFormat(Qt::PlainText);
                label->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                Type::apply(label, Type::caption);
                setColor(label, &Tokens::textSecondary, {QPalette::WindowText});
                auto* valueLabel = new QLabel(row);
                valueLabel->setTextFormat(Qt::PlainText);
                // The value keeps its own reading direction (Latin stays LTR) but sits on the UI's
                // leading side, so rows mirror in Arabic.
                valueLabel->setLayoutDirection(hasRtl(value) ? Qt::RightToLeft : Qt::LeftToRight);
                valueLabel->setAlignment(Qt::AlignAbsolute | Qt::AlignVCenter
                                         | (m_preview->layoutDirection() == Qt::RightToLeft ? Qt::AlignRight
                                                                                              : Qt::AlignLeft));
                Type::apply(valueLabel, protect ? Type::fieldValueMono : Type::fieldValue);
                setColor(valueLabel, &Tokens::textPrimary, {QPalette::WindowText});
                valueLabel->setText(protect ? QString(8, QChar(0x2022)) : value);
                col->addWidget(label);
                col->addWidget(valueLabel);
                auto* actions = new QHBoxLayout;
                actions->setContentsMargins(0, 0, 0, 0);
                actions->setSpacing(Metrics::s(Metrics::Space1));
                if (protect) {
                    auto* eye = new QToolButton(row);
                    eye->setObjectName(QStringLiteral("qaflCustomFieldReveal"));
                    eye->setCheckable(true);
                    eye->setAutoRaise(true);
                    eye->setFocusPolicy(Qt::TabFocus);
                    eye->setFixedSize(Metrics::s(28), Metrics::s(28));
                    eye->setIconSize(Metrics::size(16, 16));
                    eye->setIcon(icons()->icon(QStringLiteral("password-show-off"), true, QColor(current().textSecondary)));
                    const auto masked = valueLabel->text();
                    const auto revealedText = value;
                    connect(eye, &QToolButton::toggled, this, [eye, valueLabel, masked, revealedText](bool checked) {
                        valueLabel->setText(checked ? revealedText : masked);
                        eye->setIcon(icons()->icon(checked ? QStringLiteral("password-show-on")
                                                           : QStringLiteral("password-show-off"),
                                                   true,
                                                   QColor(current().textSecondary)));
                    });
                    actions->addWidget(eye, 0, Qt::AlignVCenter);
                }
                auto* copyBtn = new CopyActionButton(row);
                copyBtn->setObjectName(QStringLiteral("qaflCustomFieldCopy"));
                copyBtn->setQuietStyle(true);
                copyBtn->setToolButtonStyle(Qt::ToolButtonIconOnly);
                copyBtn->setFixedSize(Metrics::s(28), Metrics::s(28));
                copyBtn->setIconSize(Metrics::size(16, 16));
                copyBtn->setIcon(icons()->icon(QStringLiteral("attributes-copy"), true, QColor(current().textSecondary)));
                copyBtn->setToolTip(EntryPreviewWidget::tr("Copy"));
                copyBtn->setAccessibleName(EntryPreviewWidget::tr("Copy %1").arg(key));
                copyBtn->setProperty(CopyHasValueProperty, true);
                connect(copyBtn, &QToolButton::clicked, this, [this, copyBtn, value] {
                    clipboard()->setText(value);
                    copyBtn->setProperty("qaflCopied", true);
                    copyBtn->setIcon(icons()->icon(QStringLiteral("dialog-ok"), true, QColor(current().success)));
                    QPointer<CopyActionButton> guard(copyBtn);
                    QTimer::singleShot(1400, this, [guard] {
                        if (guard) {
                            guard->setProperty("qaflCopied", false);
                            guard->setIcon(icons()->icon(QStringLiteral("attributes-copy"),
                                                         true,
                                                         QColor(current().textSecondary)));
                            guard->update();
                        }
                    });
                });
                actions->addWidget(copyBtn, 0, Qt::AlignVCenter);
                row->setCopyButton(copyBtn);
                rowLayout->addLayout(col, 1);
                rowLayout->addLayout(actions);
                m_fieldsLayout->insertWidget(insertAt++, divider);
                m_customRows.append(divider);
                m_fieldsLayout->insertWidget(insertAt++, row);
                m_customRows.append(row);
            }
            updateFieldsCardVisibility();
        }

        void PreviewCard::rebuildExtraUrlRows(const Entry* entry)
        {
            auto clearRows = [this](QList<QPointer<QWidget>>& rows) {
                for (auto& row : rows) {
                    if (row) {
                        m_fieldsLayout->removeWidget(row.data());
                        delete row.data();
                    }
                }
                rows.clear();
            };
            clearRows(m_extraUrlRows);
            if (!entry || !m_active) {
                m_extraRowsSignature.clear();
                return;
            }
            const auto urls = entry->getAdditionalUrls();
            if (urls.isEmpty()) {
                return;
            }
            int insertAt = m_fieldsLayout->indexOf(m_dividerBeforePasskey);
            const auto websiteTitle = m_ui->entryUrlTitleLabel->text();
            for (const auto& url : urls) {
                auto* divider = new HairlineDivider(m_fieldsCard);
                auto* row = new HoverCopyRow(m_fieldsCard);
                row->setObjectName(QStringLiteral("qaflExtraUrlRow"));
                row->setAccessibleName(websiteTitle);
                row->setMinimumHeight(Metrics::detailFieldMinHeight());
                auto* rowLayout = new QHBoxLayout(row);
                rowLayout->setContentsMargins(
                    Metrics::s(Metrics::Space4), Metrics::s(7), Metrics::s(14), Metrics::s(7));
                rowLayout->setSpacing(Metrics::s(Metrics::Space3));
                auto* col = new QVBoxLayout;
                col->setContentsMargins(0, 0, 0, 0);
                col->setSpacing(Metrics::s(2));
                auto* label = new QLabel(websiteTitle, row);
                label->setTextFormat(Qt::PlainText);
                label->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                Type::apply(label, Type::caption);
                setColor(label, &Tokens::textSecondary, {QPalette::WindowText});
                auto* valueLabel = new QLabel(row);
                valueLabel->setTextFormat(Qt::RichText);
                valueLabel->setOpenExternalLinks(true);
                valueLabel->setTextInteractionFlags(Qt::LinksAccessibleByMouse);
                // Web addresses read LTR but sit on the UI's leading side.
                valueLabel->setLayoutDirection(Qt::LeftToRight);
                valueLabel->setAlignment(Qt::AlignAbsolute | Qt::AlignVCenter
                                         | (m_preview->layoutDirection() == Qt::RightToLeft ? Qt::AlignRight
                                                                                              : Qt::AlignLeft));
                const QUrl linkUrl = QUrl::fromUserInput(url);
                valueLabel->setText(QStringLiteral("<a href=\"%1\">%2</a>")
                                        .arg(linkUrl.toString(QUrl::FullyEncoded).toHtmlEscaped(), url.toHtmlEscaped()));
                Type::apply(valueLabel, Type::fieldValue);
                setColor(valueLabel, &Tokens::textPrimary, {QPalette::WindowText});
                col->addWidget(label);
                col->addWidget(valueLabel);
                auto* copyBtn = new CopyActionButton(row);
                copyBtn->setObjectName(QStringLiteral("qaflExtraUrlCopy"));
                copyBtn->setQuietStyle(true);
                copyBtn->setToolButtonStyle(Qt::ToolButtonIconOnly);
                copyBtn->setFixedSize(Metrics::s(28), Metrics::s(28));
                copyBtn->setIconSize(Metrics::size(16, 16));
                copyBtn->setIcon(icons()->icon(QStringLiteral("attributes-copy"), true, QColor(current().textSecondary)));
                copyBtn->setToolTip(EntryPreviewWidget::tr("Copy URL"));
                copyBtn->setAccessibleName(EntryPreviewWidget::tr("Copy URL"));
                copyBtn->setProperty(CopyHasValueProperty, true);
                connect(copyBtn, &QToolButton::clicked, this, [this, copyBtn, url] {
                    clipboard()->setText(url);
                    copyBtn->setProperty("qaflCopied", true);
                    copyBtn->setIcon(icons()->icon(QStringLiteral("dialog-ok"), true, QColor(current().success)));
                    QPointer<CopyActionButton> guard(copyBtn);
                    QTimer::singleShot(1400, this, [guard] {
                        if (guard) {
                            guard->setProperty("qaflCopied", false);
                            guard->setIcon(icons()->icon(QStringLiteral("attributes-copy"),
                                                         true,
                                                         QColor(current().textSecondary)));
                            guard->update();
                        }
                    });
                });
                row->setCopyButton(copyBtn);
                auto* actions = new QHBoxLayout;
                actions->setContentsMargins(0, 0, 0, 0);
                actions->setSpacing(Metrics::s(Metrics::Space1));
                actions->addWidget(copyBtn, 0, Qt::AlignVCenter);
                rowLayout->addLayout(col, 1);
                rowLayout->addLayout(actions);
                m_fieldsLayout->insertWidget(insertAt++, divider);
                m_extraUrlRows.append(divider);
                m_fieldsLayout->insertWidget(insertAt++, row);
                m_extraUrlRows.append(row);
            }
            updateFieldsCardVisibility();
        }

        void PreviewCard::syncNotesCopyVisibility()
        {
            if (!m_notesCopyBtn || !m_notesCard) {
                return;
            }
            auto* focus = QApplication::focusWidget();
            const bool reveal = m_notesCard->underMouse() || (focus && m_notesCard->isAncestorOf(focus));
            const bool want = reveal && m_active && m_entry && !m_entry->notes().isEmpty();
            if (m_notesCopyBtn->isVisible() != want) {
                m_notesCopyBtn->setVisible(want);
            }
        }

        void PreviewCard::updateNotesCollapse()
        {
            if (!m_notesShowMoreBtn) {
                return;
            }
            m_notesShowMoreBtn->setText(m_notesExpanded ? EntryPreviewWidget::tr("Show less")
                                                         : EntryPreviewWidget::tr("Show more"));
            m_notesShowMoreBtn->setVisible(m_notesLong);
        }

        void PreviewCard::syncAttributesDeduplication()
        {
            auto* table = m_attributesTable.data();
            if (!table || !m_attributesBlock) {
                return;
            }
            if (!m_active) {
                for (int row = 0; row < table->rowCount(); ++row) {
                    table->setRowHidden(row, false);
                }
                return;
            }
            for (int row = 0; row < table->rowCount(); ++row) {
                const auto* keyItem = table->item(row, 0);
                table->setRowHidden(row, !keyItem || m_handledAttributes.contains(keyItem->text()));
            }
            // The table is repopulated after the details refresh. Use the current entry's
            // keys so leftover rows from the previous entry cannot expose an empty section.
            const auto keys = m_entry ? visibleCustomAttributes(m_entry->attributes()) : QStringList{};
            m_attributesBlock->setVisible(std::any_of(keys.cbegin(), keys.cend(), [this](const QString& key) {
                return !m_handledAttributes.contains(key);
            }));
        }

        void PreviewCard::refreshCardsSections(const Entry* entry)
        {
            // Below-the-fold cards (recovery codes, attachments, history) rebuild
            // widgets on every selection. Defer them to the next event-loop turn;
            // a rapid re-selection supersedes the pending entry. The synchronous
            // section visibility below still reflects the new entry immediately.
            // Never leave another entry's recovery codes, history or attachment rows on screen (or clickable)
            // while the deferred rebuild is pending: clear them now; only the rebuild is deferred.
            if (m_deferredShownEntry.data() != entry) {
                m_deferredShownEntry.clear();
                clearRecoveryState();
                if (m_recoveryBlock) {
                    m_recoveryBlock->hide();
                }
                if (m_historyCard) {
                    m_historyCard->hide();
                }
                for (auto* rows : {m_historyListLayout, m_attachmentsRowsLayout}) {
                    while (rows) {
                        auto* item = rows->takeAt(0);
                        if (!item) {
                            break;
                        }
                        delete item->widget();
                        delete item;
                    }
                }
            }
            m_deferredEntry = entry;
            ++m_deferredGeneration;
            const auto generation = m_deferredGeneration;
            QPointer<PreviewCard> guard(this);
            QMetaObject::invokeMethod(
                m_preview,
                [guard, generation] {
                    if (!guard || guard->m_deferredGeneration != generation) {
                        return;
                    }
                    const auto* deferred = guard->m_deferredEntry.data();
                    if (deferred && guard->m_active && guard->m_entry.data() == deferred) {
                        guard->refreshDeferredSections(deferred);
                    }
                },
                Qt::QueuedConnection);
            if (m_typeCards) {
                m_typeCards->setEntry(entry, databaseWidget(m_preview));
            }

            const bool hasPasskey = entry && entry->hasPasskey();
            m_passkeyVisible = hasPasskey;
            refreshLinkedLoginPill(entry);
            if (hasPasskey) {
                const auto* attrs = entry->attributes();
                QStringList parts;
                const auto rp = attrs->isProtected(EntryAttributes::KPEX_PASSKEY_RELYING_PARTY)
                                    ? QString()
                                    : attrs->value(EntryAttributes::KPEX_PASSKEY_RELYING_PARTY).trimmed();
                QString pkUser;
                if (!attrs->isProtected(EntryAttributes::KPEX_PASSKEY_USERNAME)) {
                    pkUser = attrs->value(EntryAttributes::KPEX_PASSKEY_USERNAME).trimmed();
                }
                if (pkUser.isEmpty() && !attrs->isProtected(EntryAttributes::KPXC_PASSKEY_USERNAME)) {
                    pkUser = attrs->value(EntryAttributes::KPXC_PASSKEY_USERNAME).trimmed();
                }
                if (!rp.isEmpty()) {
                    parts.append(isolateLtr(rp));
                }
                if (!pkUser.isEmpty()) {
                    parts.append(isolateLtr(pkUser));
                }
                m_passkeyDetailLabel->setText(parts.isEmpty() ? EntryPreviewWidget::tr("Saved on this device")
                                                              : parts.join(QStringLiteral(" · ")));
                if (m_passkeySubtitleLabel) {
                    const QString site = rp.isEmpty() ? m_title : isolateLtr(rp);
                    m_passkeySubtitleLabel->setText(
                        EntryPreviewWidget::tr("Signs you in to %1 without a password. Stays in this vault.")
                            .arg(site));
                    m_passkeySubtitleLabel->setVisible(!site.isEmpty());
                }
            } else {
                m_passkeyDetailLabel->clear();
                if (m_passkeySubtitleLabel) {
                    m_passkeySubtitleLabel->clear();
                    m_passkeySubtitleLabel->hide();
                }
            }

            const auto& itemType = NewItem::detectType(entry);
            const bool isLogin = QLatin1String(itemType.id) == QLatin1String("login");
            // View mode shows only fields that have a value. A Login without a password gets one
            // "Add password" link where it helps: not for passkey logins, the Recycle Bin or read-only vaults.
            m_showUsernameRow = !entry->username().isEmpty();
            m_showPasswordRow = !entry->password().isEmpty() && !TypeCards::handlesPassword(entry);
            m_showNoPasswordRow = isLogin && entry->password().isEmpty() && !TypeCards::handlesPassword(entry)
                                  && !m_passkeyVisible && !entry->isRecycled() && canEditEntry(m_preview, entry);
            m_showWebsiteRow = !entry->url().isEmpty();
            refreshWebsiteLink(entry);
            m_showNoTotpRow = isLogin && !entry->hasTotp() && !entry->isRecycled();
            if (m_noTotpSetupBtn) {
                m_noTotpSetupBtn->setEnabled(canEditEntry(m_preview, entry));
            }
            rebuildContextChips(entry);
            refreshSubtitle(entry);
            updateFieldsCardVisibility();
            const bool hasNotes = !entry->notes().isEmpty();
            m_notesExpanded = false;
            m_notesBlock->setVisible(hasNotes);
            if (m_notesCard) {
                m_notesCard->setVisible(hasNotes);
                if (hasNotes) {
                    m_notesCard->setExpanded(true);
                }
            }
            updateEntryNotesHeight();
            syncNotesCopyVisibility();
            m_tagsBlock->setVisible(false);

            const auto handled = TypeCards::handledCustomAttributes(entry);
            m_handledAttributes = QSet<QString>(handled.cbegin(), handled.cend());
            m_handledAttributes.insert(QLatin1String(Watchtower::RecoveryCodesAttribute));
            const bool hasAttachments = !entry->attachments()->isEmpty();
            const bool hasAutoType = !entry->defaultAutoTypeSequence().isEmpty()
                                     || !entry->autoTypeAssociations()->getAll().isEmpty();
            syncAttributesDeduplication();
            // Rebuilding these rows tears down widgets. Do it only when the item, its last edit,
            // the language direction, zoom or theme changed since they were built.
            const QString extraRowsSignature =
                QStringLiteral("%1|%2|%3|%4|%5|%6")
                    .arg(entry->uuidToHex(),
                         QString::number(entry->timeInfo().lastModificationTime().toMSecsSinceEpoch()),
                         QString::number(int(m_preview->layoutDirection())),
                         QString::number(Metrics::zoomFactor()),
                         QString::number(int(isDark())),
                         QString::number(m_handledAttributes.size()));
            const bool rowsAlive = std::all_of(m_customRows.cbegin(), m_customRows.cend(), [](const auto& row) { return !row.isNull(); })
                                   && std::all_of(m_extraUrlRows.cbegin(), m_extraUrlRows.cend(), [](const auto& row) { return !row.isNull(); });
            // Values with placeholders can resolve through other items, so always rebuild those.
            bool hasPlaceholders = false;
            if (const auto* attrs = entry->attributes()) {
                for (const auto& key : attrs->keys()) {
                    if (!EntryAttributes::isDefaultAttribute(key) && attrs->value(key).contains(QLatin1Char('{'))) {
                        hasPlaceholders = true;
                        break;
                    }
                }
            }
            if (hasPlaceholders || !rowsAlive || extraRowsSignature != m_extraRowsSignature) {
                rebuildExtraUrlRows(entry);
                rebuildCustomRows(entry);
                m_extraRowsSignature = extraRowsSignature;
            }
            m_attachmentsBlock->setVisible(hasAttachments);
            if (m_attachmentsCard) {
                // Card visibility is synchronous; only its rows are deferred.
                m_attachmentsCard->setVisible(hasAttachments);
                if (hasAttachments) {
                    m_attachmentsCard->setCountText(QString::number(entry->attachments()->keys().size()));
                }
            }
            m_autotypeBlock->setVisible(hasAutoType);
            if (m_advancedCard) {
                m_advancedCard->setVisible(false);
                const bool editable = canEditEntry(m_preview, entry);
                if (m_changeLogoBtn) {
                    m_changeLogoBtn->setEnabled(editable);
                }
                if (m_openClassicBtn) {
                    m_openClassicBtn->setEnabled(editable);
                }
            }

            // Keep LTR values left-to-right inside RTL locales (equivalent to <bdi>).
            m_ui->entryUsernameLabel->setLayoutDirection(
                hasRtl(m_ui->entryUsernameLabel->text()) ? Qt::RightToLeft : Qt::LeftToRight);
            m_ui->entryPasswordLabel->setLayoutDirection(Qt::LeftToRight);
            m_ui->entryUrlLabel->setLayoutDirection(Qt::LeftToRight);
            m_ui->entryTitleLabel->setLayoutDirection(hasRtl(m_title) ? Qt::RightToLeft : Qt::LeftToRight);

            refreshTimestamps();
            refreshFooterMeta(entry);
        }

        void PreviewCard::refreshDeferredSections(const Entry* entry)
        {
            m_deferredShownEntry = entry;
            refreshRecoveryCard(entry);
            refreshAttachmentsCard(entry);
            refreshHistoryCard(entry);
        }

        void PreviewCard::refreshAttachmentsCard(const Entry* entry)
        {
            if (!m_attachmentsCard || !m_attachmentsRowsLayout) {
                return;
            }
            const auto* attachments = entry ? entry->attachments() : nullptr;
            const QStringList keys = attachments ? attachments->keys() : QStringList{};
            if (keys.isEmpty()) {
                if (m_attachmentsRowsLayout->count() > 0) {
                    while (auto* item = m_attachmentsRowsLayout->takeAt(0)) {
                        delete item->widget();
                        delete item;
                    }
                }
                if (!m_attachmentsCard->isHidden()) {
                    m_attachmentsCard->hide();
                }
                return;
            }
            while (auto* item = m_attachmentsRowsLayout->takeAt(0)) {
                delete item->widget();
                delete item;
            }
            m_attachmentsCard->setCountText(QString::number(keys.size()));
            m_attachmentsCard->show();
            m_attachmentsCard->setExpanded(true);
            if (m_addAttachmentBtn) {
                m_addAttachmentBtn->setEnabled(canEditEntry(m_preview, entry));
            }
            const auto colors = current();
            for (const QString& key : keys) {
                const QByteArray data = attachments->value(key);
                auto* row = new QWidget(m_attachmentsRowsHost);
                auto* rowLayout = new QHBoxLayout(row);
                rowLayout->setContentsMargins(Metrics::margins(0, 2));
                rowLayout->setSpacing(Metrics::s(Metrics::Space2));
                auto* iconLbl = new QLabel(row);
                iconLbl->setFixedSize(Metrics::s(16), Metrics::s(16));
                iconLbl->setPixmap(
                    icons()->icon(QStringLiteral("paperclip"), true, QColor(colors.textSecondary))
                        .pixmap({16, 16}, m_preview->devicePixelRatioF()));
                auto* nameLbl = new QLabel(key, row);
                nameLbl->setTextFormat(Qt::PlainText);
                nameLbl->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                Type::apply(nameLbl, Type::body);
                setColor(nameLbl, &Tokens::textPrimary, {QPalette::WindowText});
                auto* sizeLbl = new QLabel(Settings::uiLocale().formattedDataSize(data.size()), row);
                sizeLbl->setTextFormat(Qt::PlainText);
                Type::apply(sizeLbl, Type::caption);
                setColor(sizeLbl, &Tokens::textSecondary, {QPalette::WindowText});
                auto* saveBtn = new QPushButton(EntryPreviewWidget::tr("Save as…"), row);
                saveBtn->setProperty("qaflSecondaryButton", true);
                saveBtn->setAutoDefault(false);
                saveBtn->setFixedHeight(Metrics::buttonHeightSmall());
                Type::apply(saveBtn, Type::captionStrong);
                connect(saveBtn, &QPushButton::clicked, this, [this, key] {
                    if (!m_entry || !m_entry->attachments()->hasKey(key)) {
                        return;
                    }
                    const QString dest =
                        QFileDialog::getSaveFileName(m_preview, EntryPreviewWidget::tr("Save attachment"), key);
                    if (!dest.isEmpty()) {
                        QFile out(dest);
                        if (out.open(QIODevice::WriteOnly)) {
                            out.write(m_entry->attachments()->value(key));
                        }
                    }
                });
                rowLayout->addWidget(iconLbl, 0, Qt::AlignVCenter);
                rowLayout->addWidget(nameLbl, 1, Qt::AlignVCenter);
                rowLayout->addWidget(sizeLbl, 0, Qt::AlignVCenter);
                rowLayout->addWidget(saveBtn, 0, Qt::AlignVCenter);
                m_attachmentsRowsLayout->addWidget(row);
            }
            // Keep upstream attachment widget hidden inside Cards mode since custom rows render cleanly.
            m_ui->entryAttachmentsWidget->hide();
            m_ui->attachmentsTitleLabel->hide();
        }

        void PreviewCard::refreshHistoryCard(const Entry* entry)
        {
            if (!m_historyCard || !m_historyListLayout) {
                return;
            }
            const auto history = entry ? entry->historyItems() : QList<Entry*>{};
            if (history.isEmpty()) {
                if (m_historyListLayout->count() > 0) {
                    while (auto* item = m_historyListLayout->takeAt(0)) {
                        delete item->widget();
                        delete item;
                    }
                }
                if (!m_historyCard->isHidden()) {
                    m_historyCard->hide();
                }
                return;
            }
            while (auto* item = m_historyListLayout->takeAt(0)) {
                delete item->widget();
                delete item;
            }
            m_historyCard->setCountText(QString::number(history.size()));
            m_historyCard->hide();
            const bool editable = canEditEntry(m_preview, entry);
            // Show most recent history snapshots first (capped at 10 inline).
            const int startIdx = static_cast<int>(history.size()) - 1;
            const int minIdx = (std::max)(0, startIdx - 9);
            for (int idx = startIdx; idx >= minIdx; --idx) {
                const Entry* hist = history.at(idx);
                if (!hist) {
                    continue;
                }
                QStringList changes;
                if (hist->password() != entry->password()) {
                    changes.append(EntryPreviewWidget::tr("Password changed"));
                }
                if (hist->username() != entry->username()) {
                    changes.append(EntryPreviewWidget::tr("Username changed"));
                }
                if (hist->url() != entry->url()) {
                    changes.append(EntryPreviewWidget::tr("Website changed"));
                }
                if (hist->notes() != entry->notes()) {
                    changes.append(EntryPreviewWidget::tr("Notes updated"));
                }
                if (changes.isEmpty()) {
                    changes.append(EntryPreviewWidget::tr("Item updated"));
                }
                auto* row = new QWidget(m_historyListHost);
                auto* rowLayout = new QHBoxLayout(row);
                rowLayout->setContentsMargins(Metrics::margins(0, 2));
                rowLayout->setSpacing(Metrics::s(10));
                auto* textCol = new QVBoxLayout;
                textCol->setContentsMargins(0, 0, 0, 0);
                textCol->setSpacing(1);
                auto* summaryLbl = new QLabel(changes.join(QStringLiteral(" · ")), row);
                summaryLbl->setTextFormat(Qt::PlainText);
                summaryLbl->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                Type::apply(summaryLbl, Type::body);
                setColor(summaryLbl, &Tokens::textPrimary, {QPalette::WindowText});
                auto* dateLbl = new QLabel(formatDateTime(hist->timeInfo().lastModificationTime()), row);
                dateLbl->setTextFormat(Qt::PlainText);
                dateLbl->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                Type::apply(dateLbl, Type::caption);
                setColor(dateLbl, &Tokens::textSecondary, {QPalette::WindowText});
                textCol->addWidget(summaryLbl);
                textCol->addWidget(dateLbl);
                rowLayout->addLayout(textCol, 1);

                auto* restoreBtn = new QPushButton(EntryPreviewWidget::tr("Restore this version"), row);
                restoreBtn->setObjectName(QStringLiteral("qaflHistoryRestoreBtn"));
                restoreBtn->setProperty("qaflSecondaryButton", true);
                restoreBtn->setAutoDefault(false);
                restoreBtn->setFixedHeight(Metrics::buttonHeightSmall());
                restoreBtn->setEnabled(editable);
                Type::apply(restoreBtn, Type::captionStrong);
                connect(restoreBtn, &QPushButton::clicked, this, [this, idx] {
                    if (!m_entry || !canEditEntry(m_preview, m_entry)) {
                        return;
                    }
                    auto* mutableEntry = const_cast<Entry*>(m_entry.data());
                    const auto items = mutableEntry->historyItems();
                    if (idx >= 0 && idx < items.size()) {
                        mutableEntry->beginUpdate();
                        mutableEntry->copyDataFrom(items.at(idx));
                        mutableEntry->endUpdate();
                        m_preview->refresh();
                    }
                });
                rowLayout->addWidget(restoreBtn, 0, Qt::AlignVCenter);
                m_historyListLayout->addWidget(row);
            }
        }

        void PreviewCard::refreshFooterMeta(const Entry* entry)
        {
            if (!m_footerMetaLabel) {
                return;
            }
            if (!entry || !m_active) {
                m_footerMetaLabel->clear();
                if (m_editedHost) {
                    m_editedHost->hide();
                }
                return;
            }
            const auto modified = entry->timeInfo().lastModificationTime();
            QString relative;
            if (modified.isValid()) {
                const auto now = QDateTime::currentDateTime();
                const auto start = modified.date();
                const auto end = now.date();
                int months = (end.year() - start.year()) * 12 + end.month() - start.month();
                if (months > 0 && modified.addMonths(months) > now) {
                    --months;
                }
                if (months >= 12) {
                    relative = QCoreApplication::translate("QaflMenus", "%n year(s) ago", nullptr, months / 12);
                } else if (months > 0) {
                    relative = QCoreApplication::translate("QaflMenus", "%n month(s) ago", nullptr, months);
                } else {
                    const auto minutes = modified.secsTo(now) / 60;
                    if (minutes >= 24 * 60) {
                        relative =
                            QCoreApplication::translate("QaflMenus", "%n day(s) ago", nullptr, int(minutes / (24 * 60)));
                    } else if (minutes >= 60) {
                        relative = QCoreApplication::translate("QaflMenus", "%n hour(s) ago", nullptr, int(minutes / 60));
                    } else if (minutes > 0) {
                        relative = QCoreApplication::translate("QaflMenus", "%n minute(s) ago", nullptr, int(minutes));
                    } else {
                        relative = QCoreApplication::translate("QaflMenus", "just now");
                    }
                }
            }
            const QString metaText = EntryPreviewWidget::tr("Edited %1").arg(relative);
            if (m_footerMetaLabel->text() != metaText) {
                m_footerMetaLabel->setText(metaText);
            }
            if (m_historyLinkBtn) {
                m_historyLinkBtn->setVisible(!entry->historyItems().isEmpty());
            }
            if (m_editedHost) {
                // The relative line stays hidden; the "Last edited" line carries the date.
                m_editedHost->hide();
            }
        }

        void PreviewCard::refreshTimestamps()
        {
            if (!m_active || !m_entry) {
                m_lastEditedToggle->setText({});
                m_createdValueLabel->clear();
                m_modifiedValueLabel->clear();
                return;
            }
            const auto& time = m_entry->timeInfo();
            const auto modifiedText = formatDateTime(time.lastModificationTime());
            const auto toggleText = EntryPreviewWidget::tr("Last edited %1").arg(modifiedText);
            m_lastEditedToggle->setText(toggleText);
            m_lastEditedToggle->setAccessibleName(toggleText);
            if (time.expires()) {
                m_ui->entryExpirationLabel->setText(formatDateTime(time.expiryTime()));
            }
            if (m_lastEditedToggle->isChecked()) {
                m_createdValueLabel->setText(formatDateTime(time.creationTime()));
                m_modifiedValueLabel->setText(modifiedText);
            } else {
                m_createdValueLabel->clear();
                m_modifiedValueLabel->clear();
            }
        }

        void PreviewCard::updateEntryNotesHeight()
        {
            constexpr int MinNotesHeight = 80;
            constexpr int MaxNotesHeight = 480;
            const auto notes = m_ui->entryNotesTextEdit;
            if (!m_active) {
                if (notes->minimumHeight() != 0) {
                    notes->setMinimumHeight(0);
                }
                if (notes->maximumHeight() != QWIDGETSIZE_MAX) {
                    notes->setMaximumHeight(QWIDGETSIZE_MAX);
                }
                if (notes->verticalScrollBarPolicy() != Qt::ScrollBarAsNeeded) {
                    notes->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
                }
                return;
            }
            auto* doc = notes->document();
            if (doc->isEmpty()) {
                m_notesLong = false;
                updateNotesCollapse();
                if (notes->minimumHeight() != 0) {
                    notes->setMinimumHeight(0);
                }
                if (notes->maximumHeight() != 0) {
                    notes->setMaximumHeight(0);
                }
                if (notes->verticalScrollBarPolicy() != Qt::ScrollBarAlwaysOff) {
                    notes->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
                }
                return;
            }
            {
                const QSignalBlocker blockEdit(notes);
                const QSignalBlocker blockDoc(doc);
                if (qFuzzyCompare(doc->documentMargin(), 4.0) == false) {
                    doc->setDocumentMargin(Metrics::sf(4.0));
                }
                QTextCursor cursor(doc);
                cursor.select(QTextCursor::Document);
                QTextBlockFormat fmt = cursor.blockFormat();
                if (fmt.lineHeightType() != QTextBlockFormat::ProportionalHeight
                    || std::abs(fmt.lineHeight() - 145.0) > 0.5) {
                    fmt.setLineHeight(145.0, QTextBlockFormat::ProportionalHeight);
                    cursor.mergeBlockFormat(fmt);
                }
            }
            const int availW = notes->viewport()->width() > 60
                                   ? notes->viewport()->width()
                                   : (m_notesCard && m_notesCard->width() > 60 ? m_notesCard->width() - 36 : 360);
            if (qAbs(doc->textWidth() - availW) > 0.5) {
                doc->setTextWidth(static_cast<qreal>(availW));
            }
            const int docH = static_cast<int>(std::ceil(doc->size().height())) + Metrics::s(14);
            int totalLines = 0;
            for (auto block = doc->begin(); block.isValid(); block = block.next()) {
                const auto* layout = block.layout();
                if (layout) {
                    totalLines += layout->lineCount();
                }
            }
            const qreal lineHeight = notes->fontMetrics().lineSpacing() > 0
                                         ? static_cast<qreal>(notes->fontMetrics().lineSpacing()) * 1.45
                                         : 0;
            const int collapsedH =
                static_cast<int>(std::ceil(qMin(totalLines, 8) * lineHeight)) + Metrics::s(14);
            m_notesLong = totalLines > 8;
            updateNotesCollapse();
            const int wantedH = (!m_notesExpanded && m_notesLong) ? collapsedH : docH;
            const int targetH = std::clamp(wantedH, Metrics::s(MinNotesHeight), Metrics::s(MaxNotesHeight));
            if (notes->minimumHeight() != targetH) {
                notes->setMinimumHeight(targetH);
            }
            if (notes->maximumHeight() != targetH) {
                notes->setMaximumHeight(targetH);
            }
            const auto policy = (m_notesExpanded && docH > Metrics::s(MaxNotesHeight)) ? Qt::ScrollBarAsNeeded
                                                                                         : Qt::ScrollBarAlwaysOff;
            if (notes->verticalScrollBarPolicy() != policy) {
                notes->setVerticalScrollBarPolicy(policy);
            }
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
                // Username and domain hold Latin text in an LTR isolate. Align them by the UI's
                // direction with an absolute side, or QLabel would align by the text's own direction.
                const auto absoluteLeading =
                    Qt::AlignAbsolute
                    | (m_preview->layoutDirection() == Qt::RightToLeft ? Qt::AlignRight : Qt::AlignLeft);
                if (m_subtitleUsername) {
                    m_subtitleUsername->setAlignment(Qt::AlignVCenter | absoluteLeading);
                }
                if (m_subtitleDomain) {
                    m_subtitleDomain->setAlignment(Qt::AlignVCenter | absoluteLeading);
                }
                if (m_subtitleFolder) {
                    m_subtitleFolder->setAlignment(Qt::AlignVCenter | leading);
                }
                m_totpTitleLabel->setAlignment(Qt::AlignVCenter | leading);
                m_passkeyTitleLabel->setAlignment(Qt::AlignVCenter | leading);
                m_passkeyDetailLabel->setAlignment(Qt::AlignVCenter | leading);
                if (m_passkeySubtitleLabel) {
                    m_passkeySubtitleLabel->setAlignment(Qt::AlignVCenter | leading);
                }
                if (m_recoveryTitleLabel) {
                    m_recoveryTitleLabel->setAlignment(Qt::AlignVCenter | leading);
                }
                if (m_footerMetaLabel) {
                    m_footerMetaLabel->setAlignment(Qt::AlignVCenter | leading);
                }
                m_createdTitleLabel->setAlignment(Qt::AlignVCenter | leading);
                m_createdValueLabel->setAlignment(Qt::AlignVCenter | leading);
                m_modifiedTitleLabel->setAlignment(Qt::AlignVCenter | leading);
                m_modifiedValueLabel->setAlignment(Qt::AlignVCenter | leading);
                m_ui->entryPasswordLabel->setLayoutDirection(Qt::LeftToRight);
                m_ui->entryUrlLabel->setLayoutDirection(Qt::LeftToRight);
                m_ui->entryTitleLabel->setLayoutDirection(hasRtl(m_title) ? Qt::RightToLeft : Qt::LeftToRight);
                if (auto* totpValue = m_totpRow->findChild<QLabel*>(QStringLiteral("qaflTotpValue"))) {
                    // The code reads LTR but sits on the UI's leading side.
                    totpValue->setAlignment(Qt::AlignVCenter | Qt::AlignAbsolute
                                            | (m_preview->layoutDirection() == Qt::RightToLeft ? Qt::AlignRight
                                                                                                 : Qt::AlignLeft));
                }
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
                    setColor(scroll, &Tokens::bgSurface, {QPalette::Window, QPalette::Base});
                    scroll->setStyleSheet(QStringLiteral("*[blendIn=\"true\"] { background-color: transparent; }"));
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
