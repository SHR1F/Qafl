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

#include <QAbstractTextDocumentLayout>
#include <QDesktopServices>
#include <QSaveFile>
#include <QTableView>
#include <QTextBlock>
#include <QTextLayout>

namespace Qafl::Layout
{
    namespace detail
    {
        namespace
        {
            QString timeAgo(const QDateTime& modified)
            {
            const auto now = QDateTime::currentDateTime();
            const auto start = modified.date();
            const auto end = now.date();
            int months = (end.year() - start.year()) * 12 + end.month() - start.month();
            if (months > 0 && modified.addMonths(months) > now) {
                --months;
            }
            if (months >= 12) {
                return QCoreApplication::translate("QaflMenus", "%n year(s) ago", nullptr, months / 12);
            } else if (months > 0) {
                return QCoreApplication::translate("QaflMenus", "%n month(s) ago", nullptr, months);
            } else {
                const auto minutes = modified.secsTo(now) / 60;
                if (minutes >= 24 * 60) {
                    return
                        QCoreApplication::translate("QaflMenus", "%n day(s) ago", nullptr, int(minutes / (24 * 60)));
                } else if (minutes >= 60) {
                    return QCoreApplication::translate("QaflMenus", "%n hour(s) ago", nullptr, int(minutes / 60));
                } else if (minutes > 0) {
                    return QCoreApplication::translate("QaflMenus", "%n minute(s) ago", nullptr, int(minutes));
                } else {
                    return QCoreApplication::translate("QaflMenus", "just now");
                }
            }
            }

            QString fileSize(qint64 bytes)
            {
                constexpr qint64 Kilo = 1024;
                if (bytes < Kilo) {
                    return EntryPreviewWidget::tr("%n bytes", nullptr, int(bytes));
                }
                return bytes < Kilo * Kilo
                           ? EntryPreviewWidget::tr("%1 KB").arg(qRound(bytes / double(Kilo)))
                           : EntryPreviewWidget::tr("%1 MB").arg(bytes / double(Kilo * Kilo), 0, 'f', 1);
            }

            // The rows stay and get new values, so moving through the list builds nothing.
            void fillRows(RowList* list,
                          QList<QPointer<ValueRow>>& rows,
                          const QList<ValueRow::Value>& values,
                          QWidget* before)
            {
                while (rows.size() > values.size()) {
                    list->removeRow(rows.takeLast());
                }
                for (qsizetype i = 0; i < values.size(); ++i) {
                    if (i == rows.size()) {
                        rows.append(new ValueRow(list));
                        list->insertRow(list->rows().indexOf(before), rows.last());
                    }
                    rows.at(i)->setValue(values.at(i));
                }
            }

            bool isTotpAttribute(const QString& key)
            {
                return key == Totp::ATTRIBUTE_OTP || key == Totp::ATTRIBUTE_SEED || key == Totp::ATTRIBUTE_SETTINGS
                       || key == Totp::KP2_TOTP_SECRET || key == Totp::KP2_TOTP_ALGORITHM
                       || key == Totp::KP2_TOTP_LENGTH || key == Totp::KP2_TOTP_PERIOD;
            }
        } // namespace

        void PreviewCard::refreshSections(const Entry* entry)
        {
            // Never leave another item's codes or files on screen while the new ones are being made.
            clearRecoveryState();
            for (const auto& row : std::exchange(m_fileRows, {})) {
                m_facts->removeRow(row);
            }

            m_usernameRow->setVisible(!entry->username().isEmpty());
            m_passwordRow->setVisible(!entry->password().isEmpty());
            refreshPassword();
            refreshTypeRows(entry);
            refreshPasskey(entry);
            refreshCustomRows(entry);
            m_notesExpanded = false;
            if (!config()->get(Config::GUI_MonospaceNotes).toBool()) {
                m_ui->entryNotesTextEdit->setFont(Type::noteText());
            }
            m_notesRow->setVisible(!entry->notes().isEmpty());
            m_copyNotes->setProperty(CopyHasValueProperty, !entry->notes().isEmpty());
            updateNotesHeight();
            refreshFacts(entry);
            refreshSiteLine(entry);

            // Keep Latin values left to right inside Arabic.
            m_ui->entryUsernameLabel->setLayoutDirection(
                hasRtl(m_ui->entryUsernameLabel->text()) ? Qt::RightToLeft : Qt::LeftToRight);
            m_ui->entryUrlLabel->setLayoutDirection(Qt::LeftToRight);
            m_ui->entryTitleLabel->setLayoutDirection(hasRtl(m_title) ? Qt::RightToLeft : Qt::LeftToRight);

            // Recovery codes and files make widgets. Someone running through the list does not wait for them.
            QMetaObject::invokeMethod(
                this,
                [this, wanted = QPointer<const Entry>(entry)] {
                    if (wanted && m_active && m_entry == wanted) {
                        refreshRecoveryCodes(wanted);
                        refreshFiles(wanted);
                    }
                },
                Qt::QueuedConnection);
        }

        void PreviewCard::refreshTypeRows(const Entry* entry)
        {
            fillRows(m_fields, m_typeRows, TypeCards::valuesOf(entry), m_usernameRow);
            fillRows(m_fields, m_laterTypeRows, TypeCards::valuesOf(entry, true), m_wifiRow);
            const bool wifi = TypeCards::isWifi(entry);
            if (wifi) {
                m_wifiRow->setWords(EntryPreviewWidget::tr("Let a guest join"),
                                    EntryPreviewWidget::tr("Shows a code for a phone camera."));
            }
            m_wifiRow->setVisible(wifi);
        }

        void PreviewCard::refreshPasskey(const Entry* entry)
        {
            if (!entry->hasPasskey()) {
                m_passkeyRow->hide();
                return;
            }
            const auto* attributes = entry->attributes();
            const auto open = [attributes](const QString& key) {
                return attributes->isProtected(key) ? QString() : attributes->value(key).trimmed();
            };
            const auto site = open(EntryAttributes::KPEX_PASSKEY_RELYING_PARTY);
            auto user = open(EntryAttributes::KPEX_PASSKEY_USERNAME);
            if (user.isEmpty()) {
                user = open(EntryAttributes::KPXC_PASSKEY_USERNAME);
            }
            m_passkeyRow->setWords(EntryPreviewWidget::tr("Passkey"),
                                   EntryPreviewWidget::tr("Signs you in to %1 without a password. Stays in this vault.")
                                       .arg(site.isEmpty() ? m_title : isolateLtr(site)));
            // The account is only worth saying when it is not the one shown above.
            m_passkeyRow->setEndText(user == entry->username() ? QString() : user);
            m_passkeyRow->show();
        }

        void PreviewCard::refreshCustomRows(const Entry* entry)
        {
            QList<ValueRow::Value> values;
            const auto* attributes = entry->attributes();
            auto shownElsewhere = TypeCards::handledCustomAttributes(entry);
            shownElsewhere.append(QLatin1String(Watchtower::RecoveryCodesAttribute));
            for (const auto& key : visibleCustomAttributes(attributes)) {
                if (shownElsewhere.contains(key) || isTotpAttribute(key) || EntryAttributes::isPasskeyAttribute(key)
                    || key.startsWith(EntryAttributes::AdditionalUrlAttribute)) {
                    continue;
                }
                ValueRow::Value value;
                value.name = key;
                value.text = entry->resolveMultiplePlaceholders(attributes->value(key));
                value.secret = value.mono = value.leftToRight = attributes->isProtected(key);
                value.objectName = QStringLiteral("qaflCustomField");
                if (!value.text.isEmpty()) {
                    values.append(value);
                }
            }
            fillRows(m_fields, m_customRows, values, m_notesRow);
        }

        void PreviewCard::clearDynamicRows()
        {
            for (auto* rows : {&m_typeRows, &m_laterTypeRows, &m_customRows}) {
                fillRows(m_fields, *rows, {}, m_notesRow);
            }
            m_wifiRow->hide();
            for (auto* rows : {&m_addressRows, &m_fileRows}) {
                for (const auto& row : std::exchange(*rows, {})) {
                    m_facts->removeRow(row);
                }
            }
        }

        void PreviewCard::updateNotesHeight()
        {
            constexpr int ClosedLines = 8;
            constexpr int TallestNotes = 480;
            auto* notes = m_ui->entryNotesTextEdit;
            if (!m_active) {
                notes->setMinimumHeight(0);
                notes->setMaximumHeight(QWIDGETSIZE_MAX);
                notes->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
                return;
            }
            auto* document = notes->document();
            {
                const QSignalBlocker blockEdit(notes);
                const QSignalBlocker blockDocument(document);
                if (document->documentMargin() > 0.0) {
                    document->setDocumentMargin(0.0);
                }
                QTextCursor cursor(document);
                cursor.select(QTextCursor::Document);
                auto format = cursor.blockFormat();
                if (format.lineHeightType() != QTextBlockFormat::ProportionalHeight
                    || std::abs(format.lineHeight() - 145.0) > 0.5) {
                    format.setLineHeight(145.0, QTextBlockFormat::ProportionalHeight);
                    cursor.mergeBlockFormat(format);
                }
            }
            const int width = notes->viewport()->width();
            if (width > 60 && qAbs(document->textWidth() - width) > 0.5) {
                document->setTextWidth(width);
            }
            int lines = 0;
            qreal closed = 0.0;
            for (auto block = document->begin(); block.isValid(); block = block.next()) {
                const auto* layout = block.layout();
                for (int i = 0; layout && i < layout->lineCount(); ++i) {
                    if (++lines == ClosedLines) {
                        closed = document->documentLayout()->blockBoundingRect(block).top() + layout->lineAt(i).y()
                                 + layout->lineAt(i).height();
                    }
                }
            }
            // The last line's own spacing would only be a hole at the end of the row.
            const int whole = lines == 0 ? 0 : qCeil(document->size().height() - notes->fontMetrics().height() * 0.4);
            m_notesLong = lines > ClosedLines;
            const int wanted = m_notesLong && !m_notesExpanded ? qCeil(closed) + 2 : whole;
            const int height = document->isEmpty() ? 0 : qMin(wanted, Metrics::s(TallestNotes));
            notes->setFixedHeight(height);
            notes->setVerticalScrollBarPolicy(m_notesExpanded && whole > height ? Qt::ScrollBarAsNeeded
                                                                               : Qt::ScrollBarAlwaysOff);
            m_notesMore->setText(m_notesExpanded ? EntryPreviewWidget::tr("Show less")
                                                 : EntryPreviewWidget::tr("Show more"));
            m_notesMore->setVisible(m_notesLong);
        }

        void PreviewCard::refreshFacts(const Entry* entry)
        {
            for (const auto& row : std::exchange(m_addressRows, {})) {
                m_facts->removeRow(row);
            }
            if (!entry) {
                m_linkedTargetUuid = QUuid();
                for (auto* row : {m_websiteRow, m_httpsRow, m_linkedRow, m_folderRow, m_expiryRow, m_historyRow,
                                  m_addPasswordRow, m_addTotpRow}) {
                    row->setWords({});
                    row->hide();
                }
                return;
            }
            const bool recycled = entry->isRecycled();
            const bool editable = !recycled && canEditEntry(m_preview, entry);
            const bool login = QLatin1String(NewItem::detectType(entry).id) == QLatin1String("login");

            const auto address = entry->displayUrl().trimmed();
            if (!address.isEmpty()) {
                // A file, a command or a bare word has no domain and is shown as it was saved.
                const auto site = subtitleDomain(entry);
                m_websiteRow->setWords(site.isEmpty() ? address : site, EntryPreviewWidget::tr("Website"));
                m_websiteRow->setToolTip(address);
                m_websiteRow->setPressable(!recycled);
            }
            m_websiteRow->setVisible(!address.isEmpty());
            m_httpsRow->setWords(EntryPreviewWidget::tr("Use https"),
                                 EntryPreviewWidget::tr("This website is saved with http, which others on the network can read."));
            m_httpsRow->setVisible(editable && Watchtower::usesPlainHttp(entry->url()));

            for (const auto& url : entry->getAdditionalUrls()) {
                // A passkey brings its own site along, which is usually the one above.
                const QUrl parsed = QUrl::fromUserInput(url);
                if (parsed.path().size() <= 1 && parsed.host() == QUrl::fromUserInput(address).host()) {
                    continue;
                }
                auto* row = new ListRow(m_facts);
                row->setObjectName(QStringLiteral("qaflExtraUrlRow"));
                row->setGlyph(QStringLiteral("web"));
                row->setLeftToRight(true, false);
                row->setWords(url, EntryPreviewWidget::tr("Another website"));
                row->setEnd(ListRow::End::Outside);
                row->setPressable(!recycled);
                auto* copy = new CopyWord(row);
                copy->setObjectName(QStringLiteral("qaflExtraUrlCopy"));
                copy->setIconOnly(true);
                copy->setToolTip(EntryPreviewWidget::tr("Copy URL"));
                copy->setAccessibleName(EntryPreviewWidget::tr("Copy URL"));
                row->setHoverControl(copy);
                connect(row, &QAbstractButton::clicked, this, [url] {
                    QDesktopServices::openUrl(QUrl::fromUserInput(url));
                });
                connect(copy, &QToolButton::clicked, copy, [copy, url] {
                    clipboard()->setText(url);
                    copy->showCopied();
                });
                m_facts->insertRow(m_facts->rows().indexOf(m_linkedRow), row);
                m_addressRows.append(row);
            }

            refreshLinkedLogin(entry);

            const auto folder = leafFolderName(entry);
            const auto tags = previewTags(entry);
            QStringList tagWords;
            for (const auto& tag : tags) {
                tagWords.append(isolateBidi(tag));
            }
            const auto tagLine = tagWords.isEmpty()
                                     ? QString()
                                     : EntryPreviewWidget::tr("Tags: %1").arg(tagWords.join(m_preview->isRightToLeft() ? QStringLiteral("\u060C ") : QStringLiteral(", ")));
            m_folderRow->setGlyph(folder.isEmpty() ? QStringLiteral("tag") : QStringLiteral("folder"));
            m_folderRow->setWords(folder.isEmpty() ? tagLine : EntryPreviewWidget::tr("In %1").arg(isolateBidi(folder)),
                                  folder.isEmpty() ? QString() : tagLine);
            m_folderRow->setToolTip(m_path);
            m_folderRow->setPressable(!folder.isEmpty() && !recycled);
            m_folderRow->setVisible(!folder.isEmpty() || !tagLine.isEmpty());

            refreshDates(entry);

            m_addPasswordRow->setWords(EntryPreviewWidget::tr("Add password"));
            m_addPasswordRow->setVisible(login && editable && entry->password().isEmpty() && !entry->hasPasskey());
            m_addTotpRow->setWords(EntryPreviewWidget::tr("Add one-time code"),
                                   EntryPreviewWidget::tr("The six digits a site asks for after the password."));
            m_addTotpRow->setVisible(login && editable && !entry->hasTotp());
        }

        void PreviewCard::refreshDates(const Entry* entry)
        {
            const auto& time = entry->timeInfo();
            if (time.expires()) {
                const auto date = formatDate(time.expiryTime());
                m_expiryRow->setWords((entry->isExpired() ? EntryPreviewWidget::tr("Expired on %1")
                                                          : EntryPreviewWidget::tr("Expires on %1"))
                                          .arg(date));
            }
            m_expiryRow->setVisible(time.expires());

            const auto earlier = int(entry->historyItems().size());
            QStringList detail{EntryPreviewWidget::tr("Added on %1.").arg(formatDate(time.creationTime()))};
            if (earlier > 0) {
                detail.append(EntryPreviewWidget::tr("%n earlier version(s) kept.", nullptr, earlier));
            }
            m_historyRow->setWords(EntryPreviewWidget::tr("Edited %1").arg(timeAgo(time.lastModificationTime())),
                                   detail.join(QLatin1Char(' ')));
            m_historyRow->setToolTip(formatDateTime(time.lastModificationTime()));
            m_historyRow->setPressable(earlier > 0 && canEditEntry(m_preview, entry));
            m_historyRow->show();
        }

        void PreviewCard::refreshLinkedLogin(const Entry* entry)
        {
            m_linkedTargetUuid = QUuid();
            m_linkedRow->hide();
            QUuid targetUuid;
            for (const auto& key : {EntryAttributes::PasswordKey, EntryAttributes::UserNameKey}) {
                if (targetUuid.isNull() && entry->attributes()->isReference(key)) {
                    targetUuid = entry->attributes()->referenceUuid(key);
                }
            }
            if (targetUuid.isNull() || targetUuid == entry->uuid() || !entry->database()) {
                return;
            }
            const Entry* target = entry->database()->rootGroup()->findEntryByUuid(targetUuid);
            if (!target || target->title().isEmpty()) {
                return;
            }
            m_linkedTargetUuid = targetUuid;
            m_linkedRow->setWords(EntryPreviewWidget::tr("Sign in with %1").arg(isolateBidi(target->title())),
                                  EntryPreviewWidget::tr("This item uses that login."));
            m_linkedRow->show();
        }

        void PreviewCard::refreshFiles(const Entry* entry)
        {
            for (const auto& row : std::exchange(m_fileRows, {})) {
                m_facts->removeRow(row);
            }
            const auto* files = entry->attachments();
            for (const auto& name : files->keys()) {
                auto* row = new ListRow(m_facts);
                row->setObjectName(QStringLiteral("qaflAttachmentRow"));
                row->setGlyph(QStringLiteral("paperclip"));
                row->setLeftToRight(!hasRtl(name), false);
                row->setWords(name, fileSize(files->value(name).size()));
                auto* save = new QToolButton(row);
                save->setObjectName(QStringLiteral("qaflAttachmentSave"));
                save->setAutoRaise(true);
                save->setFocusPolicy(Qt::TabFocus);
                save->setFixedSize(Metrics::size(32, 32));
                save->setIconSize(Metrics::size(18, 18));
                save->setProperty("qaflGhostToggle", true);
                const auto paint = [save] {
                    save->setIcon(icons()->icon(QStringLiteral("document-save-as"), true, QColor(current().textSecondary)));
                };
                paint();
                installThemeRefresh(save, paint);
                const auto label = EntryPreviewWidget::tr("Save a copy of %1").arg(name);
                save->setToolTip(label);
                save->setAccessibleName(label);
                row->setControl(save);
                connect(row, &QAbstractButton::clicked, this, [this, name] { openFile(name); });
                connect(save, &QToolButton::clicked, this, [this, name] { saveFile(name); });
                m_facts->insertRow(m_facts->rows().indexOf(m_linkedRow), row);
                m_fileRows.append(row);
            }
        }

        void PreviewCard::openFile(const QString& name)
        {
            // The original page's own list knows how to show, open and save a file.
            auto* view = m_ui->entryAttachmentsWidget->findChild<QTableView*>();
            auto* model = view ? view->model() : nullptr;
            for (int row = 0; model && row < model->rowCount(); ++row) {
                if (model->index(row, 0).data().toString() == name) {
                    view->setCurrentIndex(model->index(row, 0));
                    view->selectRow(row);
                    QMetaObject::invokeMethod(m_ui->entryAttachmentsWidget, "previewSelectedAttachment");
                    return;
                }
            }
        }

        void PreviewCard::saveFile(const QString& name)
        {
            if (!m_entry || !m_entry->attachments()->hasKey(name)) {
                return;
            }
            const auto data = m_entry->attachments()->value(name);
            const auto path =
                QFileDialog::getSaveFileName(m_preview, EntryPreviewWidget::tr("Save attachment"), name);
            if (path.isEmpty()) {
                return;
            }
            QSaveFile file(path);
            const bool saved = file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit();
            Motion::showToast(m_preview->window(),
                              saved ? EntryPreviewWidget::tr("A copy was saved")
                                    : EntryPreviewWidget::tr("The copy could not be saved. %1").arg(file.errorString()));
        }

        void PreviewCard::openEditor(EditEntryWidget::Page page)
        {
            if (auto* database = databaseWidget(m_preview); database && m_entry && canEditEntry(m_preview, m_entry)) {
                Edit::openFullEditor(database, page);
            }
        }

        void PreviewCard::useHttps()
        {
            auto* database = databaseWidget(m_preview);
            if (!database || !m_entry || m_entry->isRecycled() || !canEditEntries(database)
                || database->currentSelectedEntry() != m_entry) {
                return;
            }
            const auto secure = Watchtower::httpsVersion(m_entry->url());
            if (secure.isEmpty()) {
                return;
            }
            // A normal update, so the old address stays in the item's history.
            m_entry->beginUpdate();
            m_entry->setUrl(secure);
            m_entry->endUpdate();
            Motion::showToast(m_preview->window(), EntryPreviewWidget::tr("Website now uses https"));
        }

        void PreviewCard::addOneTimeCode()
        {
            auto* database = databaseWidget(m_preview);
            if (!database || !m_entry || !canEditEntries(database) || database->currentSelectedEntry() != m_entry) {
                return;
            }
            const QPointer<Entry> target = m_entry;
            const auto applyScannedPayload = [this, database, target](const QString& payload) {
                if (payload.trimmed().isEmpty() || !database || database->isLocked() || !target) {
                    return;
                }
#ifdef KPXC_FEATURE_BROWSER
                if (EnrollTotp::enrollFromUri(m_preview, database, payload, {}, target)) {
                    Motion::showToast(m_preview->window(), EntryPreviewWidget::tr("One-time code saved"));
                    if (m_entry) {
                        setEntry(m_entry);
                    }
                }
#else
                if (Entry* editable = database->currentSelectedEntry(); editable && editable == m_entry) {
                    const auto parsed = Totp::parseSettings(payload);
                    if (parsed && !parsed->key.isEmpty()) {
                        editable->setTotp(parsed);
                        Motion::showToast(m_preview->window(), EntryPreviewWidget::tr("One-time code saved"));
                        setEntry(m_entry);
                        return;
                    }
                }
                database->setupTotp();
#endif
            };

            QMenu menu(m_addTotpRow);
            menu.setObjectName(QStringLiteral("qaflNoTotpSetupMenu"));
            const bool canDecode = QrScanner::isDecoderAvailable();
            auto* screenAct = menu.addAction(icons()->icon(QStringLiteral("monitor")),
                                             EntryPreviewWidget::tr("Scan QR from screen"));
            auto* clipAct = menu.addAction(icons()->icon(QStringLiteral("clipboard-text")),
                                           EntryPreviewWidget::tr("Read QR from clipboard"));
            auto* fileAct = menu.addAction(icons()->icon(QStringLiteral("document-open")),
                                           EntryPreviewWidget::tr("Import QR image…"));
            menu.addSeparator();
            auto* manualAct = menu.addAction(icons()->icon(QStringLiteral("totp-edit")),
                                             EntryPreviewWidget::tr("Enter setup key manually"));
            screenAct->setEnabled(canDecode);
            clipAct->setEnabled(canDecode);
            fileAct->setEnabled(canDecode);

            const QPoint anchor = m_addTotpRow->isRightToLeft()
                                      ? m_addTotpRow->mapToGlobal(m_addTotpRow->rect().bottomRight())
                                      : m_addTotpRow->mapToGlobal(m_addTotpRow->rect().bottomLeft());
            QAction* chosen = menu.exec(anchor);
            if (!chosen) {
                return;
            }
            if (chosen == manualAct) {
                database->setupTotp();
            } else if (chosen == screenAct) {
                auto* overlay = new QrScanner::ScreenSnipOverlay();
                connect(overlay, &QrScanner::ScreenSnipOverlay::qrDecoded, this,
                        [overlay, applyScannedPayload](const QString& payload) {
                            applyScannedPayload(payload);
                            overlay->deleteLater();
                        });
                connect(overlay, &QrScanner::ScreenSnipOverlay::scanFailed, this,
                        [this, overlay](const QString& err) {
                            Motion::showToast(m_preview->window(), err);
                            overlay->deleteLater();
                        });
                connect(overlay, &QrScanner::ScreenSnipOverlay::canceled, overlay, &QObject::deleteLater);
                overlay->startCapture();
            } else if (chosen == clipAct) {
                const auto res = QrScanner::scanFromClipboard();
                if (res.ok) {
                    applyScannedPayload(res.payload);
                } else if (!res.error.isEmpty()) {
                    Motion::showToast(m_preview->window(), res.error);
                }
            } else if (chosen == fileAct) {
                const auto res = QrScanner::scanFromFile(m_preview);
                if (res.ok) {
                    applyScannedPayload(res.payload);
                } else if (!res.error.isEmpty()) {
                    Motion::showToast(m_preview->window(), res.error);
                }
            }
        }
    } // namespace detail
} // namespace Qafl::Layout
