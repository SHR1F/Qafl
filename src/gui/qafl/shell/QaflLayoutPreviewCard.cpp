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
        namespace
        {
            constexpr int Tile = 64;
            constexpr int EyeSide = 30;
        } // namespace

        PreviewCard::PreviewCard(EntryPreviewWidget* preview,
                                 Ui::EntryPreviewWidget* ui,
                                 QHBoxLayout* urlRow,
                                 const QPointer<Entry>& entry,
                                 const bool& locked)
            : QObject(preview)
            , m_preview(preview)
            , m_ui(ui)
            , m_urlRow(urlRow)
            , m_entry(entry)
            , m_fill(addFillButton(preview, ui))
            , m_openSite(new HeaderButton(ui->pageEntry, "qaflOpenSiteButton", "external-link", true))
            , m_edit(new HeaderButton(ui->pageEntry, "qaflEditButton", "entry-edit", false))
            , m_favorite(addFavoriteButton(preview, ui, entry))
            , m_more(new QToolButton(ui->pageEntry))
            , m_copyUsername(addCopyButton(ui->horizontalLayout_6,
                                           ui->entryUsernameLabel,
                                           "qaflCopyUsername",
                                           EntryPreviewWidget::tr("Copy username"),
                                           &DatabaseWidget::copyUsername))
            , m_copyPassword(addCopyButton(ui->horizontalLayout_7,
                                           ui->entryPasswordLabel,
                                           "qaflCopyPassword",
                                           EntryPreviewWidget::tr("Copy password"),
                                           &DatabaseWidget::copyPassword))
            , m_copyUrl(addCopyButton(urlRow,
                                      ui->entryUrlLabel,
                                      "qaflCopyUrl",
                                      EntryPreviewWidget::tr("Copy URL"),
                                      &DatabaseWidget::copyURL))
            , m_groupFields(ui->gridLayout_2,
                            {{ui->groupSearchingTitleLabel, ui->groupSearchingLabel},
                             {ui->groupAutotypeTitleLabel, ui->groupAutotypeLabel},
                             {ui->groupExpirationTitleLabel, ui->groupExpirationLabel},
                             {ui->groupNotesTitleLabel, nullptr, ui->horizontalLayout_4}})
            , m_usernameAlignment(ui->entryUsernameLabel->alignment())
            , m_originalUrlTitle(ui->entryUrlTitleLabel->text())
        {
            m_groupFields.rememberLabelAlignments(m_labelAlignments);
            for (QLabel* label : QList<QLabel*>{ui->entryTitleLabel,
                                                ui->groupTitleLabel,
                                                ui->entryUsernameTitleLabel,
                                                ui->entryPasswordTitleLabel,
                                                ui->entryPasswordLabel,
                                                ui->entryUrlTitleLabel,
                                                ui->entryUrlLabel,
                                                ui->entryNotesTitleLabel,
                                                ui->entryTagsTitleLabel,
                                                ui->entryExpirationTitleLabel,
                                                ui->entryExpirationLabel,
                                                ui->attributesTitleLabel,
                                                ui->attachmentsTitleLabel,
                                                ui->entrySequenceTitleLabel,
                                                ui->entrySequenceLabel}) {
                m_labelAlignments.insert(label, label->alignment());
            }

            // One scrolling page, made once and used for every item.
            m_page = new QWidget(ui->entryGeneralWidget);
            m_page->setObjectName(QStringLiteral("qaflDetailsBody"));
            m_pageLayout = new QVBoxLayout(m_page);
            m_pageLayout->setSpacing(Metrics::s(Metrics::Space4));
            // Lines stay readable in a wide window: the page keeps its width and the rest stays empty.
            const auto fitWidth = [this] {
                const bool narrow = isNarrow();
                const int side = pageSide();
                const int rest = qMax(0, m_page->width() - Metrics::s(PreviewCard::PageWidth) - 2 * side);
                const QMargins wanted = m_page->isRightToLeft()
                                            ? QMargins(side + rest, Metrics::s(narrow ? 20 : 26), side, Metrics::s(30))
                                            : QMargins(side, Metrics::s(narrow ? 20 : 26), side + rest, Metrics::s(30));
                if (m_pageLayout->contentsMargins() != wanted) {
                    m_pageLayout->setContentsMargins(wanted);
                }
            };
            new WidgetObserver(m_page, [fitWidth](QEvent::Type event) {
                if (event == QEvent::Resize || event == QEvent::Show || event == QEvent::LayoutDirectionChange) {
                    fitWidth();
                }
            });
            m_parking = new QWidget(m_page);
            m_parkingLayout = new QVBoxLayout(m_parking);
            m_parking->hide();

            buildHeader();
            buildFields(locked);
            buildRecoveryCodes();
            buildFacts();
            m_pageLayout->addStretch(1);
            m_page->hide();
            buildMenuActions();

            // Keyboard-first detail navigation (c=copy password, r=reveal, l=large type, e=edit).
            m_page->installEventFilter(this);
            const auto refreshRowHeights = [this] {
                for (auto* row : m_fields->findChildren<FieldRow*>()) {
                    row->setMinimumHeight(Metrics::detailFieldMinHeight());
                }
            };
            connect(&Settings::changes(), &Settings::Changes::uiZoomChanged, this, refreshRowHeights);
            connect(&Settings::changes(), &Settings::Changes::densityChanged, this, refreshRowHeights);
            connect(ui->entryNotesTextEdit, &QTextEdit::textChanged, this, &PreviewCard::updateNotesHeight);
            connect(ui->entryUsernameLabel, &QLineEdit::textChanged, this, [this](const QString& text) {
                if (m_active) {
                    m_ui->entryUsernameLabel->setLayoutDirection(hasRtl(text) ? Qt::RightToLeft : Qt::LeftToRight);
                }
            });
            connect(ui->entryTabWidget, &QTabWidget::currentChanged, this, [this](int index) {
                if (m_active && index != 0) {
                    m_ui->entryTabWidget->setCurrentIndex(0);
                }
            });
            preview->installEventFilter(this);
            installThemeRefresh(preview, [this] {
                applyColors();
                if (isActive() && m_entry && m_ui->togglePasswordButton->isChecked()) {
                    QMetaObject::invokeMethod(m_preview, "setPasswordVisible", Q_ARG(bool, true));
                }
                m_preview->update();
            });
            refreshStaticText();
        }

        void PreviewCard::buildHeader()
        {
            m_header = new QWidget(m_page);
            m_header->setObjectName(QStringLiteral("qaflTitleBlock"));
            m_headerLayout = new QVBoxLayout(m_header);
            m_headerLayout->setContentsMargins(0, 0, 0, 0);
            m_headerLayout->setSpacing(Metrics::s(Metrics::Space4));
            auto* identity = new QWidget(m_header);
            identity->setObjectName(QStringLiteral("qaflIdentityRow"));
            m_identity = new QHBoxLayout(identity);
            m_identity->setContentsMargins(0, 0, 0, 0);
            m_identity->setSpacing(Metrics::s(Metrics::Space4));
            m_nameLayout = new QVBoxLayout;
            m_nameLayout->setContentsMargins(0, 0, 0, 0);
            m_nameLayout->setSpacing(Metrics::s(2));
            m_siteLink = new SubtitleLinkLabel(identity);
            m_siteLink->setObjectName(QStringLiteral("qaflSubtitleDomain"));
            Type::apply(m_siteLink, Type::body);
            setColor(m_siteLink, &Tokens::accentSubtleText, {QPalette::WindowText});
            m_siteLink->setActivateCallback([this] { m_openSite->click(); });
            m_siteLink->hide();
            m_kind = new QLabel(identity);
            m_kind->setObjectName(QStringLiteral("qaflItemKind"));
            m_kind->setTextFormat(Qt::PlainText);
            Type::apply(m_kind, Type::body);
            setColor(m_kind, &Tokens::textSecondary, {QPalette::WindowText});
            m_kind->hide();
            // The website keeps its own width, so the empty part of the line is not a link.
            auto* underName = new QHBoxLayout;
            underName->setContentsMargins(0, 0, 0, 0);
            underName->setSpacing(0);
            underName->addWidget(m_siteLink);
            underName->addWidget(m_kind);
            underName->addStretch(1);
            m_nameLayout->addStretch(1);
            m_nameLayout->addLayout(underName);
            m_nameLayout->addStretch(1);
            m_identity->addLayout(m_nameLayout, 1);

            m_actionsHost = new QWidget(m_header);
            m_actionsHost->setObjectName(QStringLiteral("qaflItemActions"));
            m_actions = new QHBoxLayout(m_actionsHost);
            m_actions->setContentsMargins(0, 0, 0, 0);
            m_actions->setSpacing(Metrics::s(Metrics::Space1));
            m_restore = new QPushButton(m_actionsHost);
            m_restore->setObjectName(QStringLiteral("qaflRestoreButton"));
            m_restore->setProperty("qaflPrimaryButton", true);
            m_restore->setAutoDefault(false);
            m_restore->setFixedHeight(Metrics::s(HeaderButton::Side));
            m_restore->setIcon(icons()->icon("entry-restore"));
            Type::apply(m_restore, Type::controlLabel);
            m_restore->hide();
            connect(m_restore, &QPushButton::clicked, this, [this] {
                if (auto* database = databaseWidget(m_preview); database && Edit::allowLeaving(database)) {
                    restoreRecycledEntry(database, m_entry);
                }
            });
            m_actions->addWidget(m_restore);
            m_actions->addWidget(m_openSite);
            m_actions->addSpacing(Metrics::s(2));
            m_actions->addWidget(m_edit);
            m_identity->addWidget(m_actionsHost, 0, Qt::AlignVCenter);
            m_headerLayout->addWidget(identity);
            m_pageLayout->addWidget(m_header);
            connectHeader();
            buildNotices();
        }

        void PreviewCard::connectHeader()
        {
            new WidgetObserver(m_header, [this](QEvent::Type event) {
                if (event == QEvent::Resize || event == QEvent::Show || event == QEvent::LayoutRequest) {
                    arrangeHeaderActions();
                }
            });

            connect(m_openSite, &QPushButton::clicked, this, [this] {
                if (auto* database = databaseWidget(m_preview); isActive() && m_active && database && m_entry
                                                                && !m_entry->isRecycled() && !m_entry->url().isEmpty()) {
                    database->openUrlForEntry(m_entry);
                }
            });
            connect(m_edit, &QPushButton::clicked, this, [this] {
                if (!isActive() || !m_active || !canEditEntry(m_preview, m_entry)) {
                    return;
                }
                auto* database = databaseWidget(m_preview);
                const QPointer<Entry> current = m_entry;
                if (database->currentSelectedEntry() != current) {
                    database->entryView()->setCurrentEntry(current);
                }
                if (current && database->currentSelectedEntry() != current && current->group()) {
                    database->groupView()->setCurrentGroup(current->group());
                    database->entryView()->setCurrentEntry(current);
                }
                if (current && database->currentSelectedEntry() == current) {
                    database->switchToEntryEdit();
                }
            });

            m_more->setObjectName(QStringLiteral("qaflItemMoreButton"));
            m_more->setAutoRaise(true);
            m_more->setToolButtonStyle(Qt::ToolButtonIconOnly);
            m_more->setFixedSize(Metrics::size(HeaderButton::Side, HeaderButton::Side));
            m_more->setIconSize(Metrics::size(18, 18));
            m_more->setIcon(QIcon(new ItemMoreIconEngine()));
            m_more->setFocusPolicy(Qt::TabFocus);
            m_more->hide();
            connect(m_more, &QToolButton::clicked, this, [this] {
                if (!isActive()) {
                    return;
                }
                if (auto* database = databaseWidget(m_preview)) {
                    if (auto* menu = findEntryContextMenu()) {
                        augmentEntryContextMenu(menu);
                    }
                    const auto anchor = m_more->mapToGlobal(
                        m_more->isRightToLeft() ? m_more->rect().bottomRight() : m_more->rect().bottomLeft());
                    emit database->entryContextMenuRequested(anchor);
                }
            });
            new WidgetObserver(m_preview, [this](QEvent::Type event) {
                if (event == QEvent::ParentChange || event == QEvent::Show) {
                    syncHeaderActions(m_entry);
                }
            });
        }

        void PreviewCard::buildNotices()
        {
            // At most one thing worth looking at, right under the name.
            m_safety = new SafetySummary::Section(m_page);
            m_pageLayout->addWidget(m_safety);
            connect(m_safety, &SafetySummary::Section::rotatePasswordRequested, this, &PreviewCard::startGuidedChange);
            connect(m_safety, &SafetySummary::Section::moveNoteSecretRequested, this, &PreviewCard::moveDetectedNoteSecret);

            m_changing = new Note(m_page);
            m_changing->setObjectName(QStringLiteral("qaflItemChanging"));
            m_changing->hide();
            m_pageLayout->insertWidget(m_pageLayout->indexOf(m_safety), m_changing);
            connect(m_changing->mainButton(), &QPushButton::clicked, this, [this] { Change::confirm(m_entry); });
            connect(m_changing->otherButton(), &QPushButton::clicked, this, [this] { Change::drop(m_entry); });
            connect(Change::notifier(), &Change::Notifier::changed, this, &PreviewCard::askAboutChange);
        }

        FieldRow* PreviewCard::addFieldRow(const char* objectName, QVBoxLayout*& words, QHBoxLayout*& name, QHBoxLayout*& end)
        {
            auto* row = new FieldRow(m_fields);
            row->setObjectName(QLatin1String(objectName));
            auto* line = new QHBoxLayout(row);
            line->setContentsMargins(Metrics::s(Metrics::Space4), Metrics::s(9), Metrics::s(Metrics::Space3), Metrics::s(9));
            line->setSpacing(Metrics::s(Metrics::Space2));
            words = new QVBoxLayout;
            words->setContentsMargins(0, 0, 0, 0);
            words->setSpacing(Metrics::s(2));
            name = new QHBoxLayout;
            name->setContentsMargins(0, 0, 0, 0);
            name->setSpacing(Metrics::s(Metrics::Space2));
            name->addStretch(1);
            words->addStretch(1);
            words->addLayout(name);
            words->addStretch(1);
            end = new QHBoxLayout;
            end->setContentsMargins(0, 0, 0, 0);
            end->setSpacing(Metrics::s(Metrics::Space1));
            line->addLayout(words, 1);
            line->addLayout(end);
            m_fields->addRow(row);
            return row;
        }

        void PreviewCard::buildFields(const bool& locked)
        {
            m_fields = new RowList(m_page);
            m_fields->setObjectName(QStringLiteral("qaflFieldsCard"));
            m_pageLayout->addWidget(m_fields);

            m_usernameRow = addFieldRow("qaflUsernameRow", m_usernameWords, m_usernameName, m_usernameEnd);
            m_usernameRow->setCopyButton(m_copyUsername);
            m_passwordRow = addFieldRow("qaflPasswordRow", m_passwordWords, m_passwordName, m_passwordEnd);
            m_passwordRow->setCopyButton(m_copyPassword);
            m_passwordRow->setContextMenuPolicy(Qt::CustomContextMenu);
            connect(m_passwordRow, &QWidget::customContextMenuRequested, this, [this](const QPoint& position) {
                QMenu menu(m_passwordRow);
                menu.setObjectName(QStringLiteral("qaflPasswordRowMenu"));
                menu.addAction(icons()->icon(QStringLiteral("attributes-copy")),
                               EntryPreviewWidget::tr("Copy password"),
                               this,
                               [this] { m_copyPassword->click(); });
                menu.addAction(icons()->icon(QStringLiteral("monitor")),
                               EntryPreviewWidget::tr("Show in large type"),
                               this,
                               &PreviewCard::showPasswordLargeType);
                menu.exec(m_passwordRow->mapToGlobal(position));
            });
            m_safety->setStrengthSlot(m_passwordName);
            // Shows a long password whole, on as many lines as it takes. The original label keeps deciding
            // whether it is hidden and stays out of sight.
            m_passwordText = new ValueText(m_passwordRow);
            m_passwordText->setObjectName(QStringLiteral("qaflPasswordValue"));
            m_passwordText->setMono(true);
            m_passwordText->setMasked(true);
            m_passwordWords->insertWidget(2, m_passwordText);
            connect(m_ui->togglePasswordButton, &QAbstractButton::toggled, this, &PreviewCard::refreshPassword);

            m_wifiRow = new ListRow(m_fields);
            m_wifiRow->setObjectName(QStringLiteral("qaflWifiRow"));
            m_wifiRow->setGlyph(QStringLiteral("qrcode"));
            m_wifiRow->setEnd(ListRow::End::Arrow);
            m_wifiRow->hide();
            m_fields->addRow(m_wifiRow);
            connect(m_wifiRow, &QAbstractButton::clicked, this, [this] {
                TypeCards::showWifiCode(m_preview, m_entry, databaseWidget(m_preview));
            });

            QVBoxLayout* totpWords = nullptr;
            QHBoxLayout* totpName = nullptr;
            QHBoxLayout* totpEnd = nullptr;
            m_totpRow = addFieldRow("qaflTotpRow", totpWords, totpName, totpEnd);
            m_totpTitle = new QLabel(m_totpRow);
            m_totpTitle->setObjectName(QStringLiteral("qaflTotpTitleLabel"));
            m_totpTitle->setTextFormat(Qt::PlainText);
            Type::apply(m_totpTitle, Type::fieldLabel);
            setColor(m_totpTitle, &Tokens::textSecondary, {QPalette::WindowText});
            totpName->insertWidget(0, m_totpTitle);
            auto* code = new QVBoxLayout;
            // The bar has its own strip under the digits.
            code->setContentsMargins(0, 0, 0, Metrics::s(5));
            totpWords->insertLayout(2, code);
            auto* bar = new TimeBar(m_totpRow);
            bar->setObjectName(QStringLiteral("qaflTotpBar"));
            // The bar runs along the row's lower edge, under the code and its buttons.
            new WidgetObserver(m_totpRow, [row = m_totpRow, bar](QEvent::Type event) {
                if (event == QEvent::Resize || event == QEvent::Show) {
                    const int side = Metrics::s(Metrics::Space4);
                    bar->setGeometry(side, row->height() - Metrics::s(4) - bar->height(), row->width() - 2 * side, bar->height());
                }
            });
            m_totp = new Cards::TotpPreview(m_preview,
                                            {m_ui->entryHorizontalLayout,
                                             m_ui->verticalLayout_2,
                                             m_ui->entryTotpLabel,
                                             m_ui->entryTotpProgress,
                                             m_ui->entryTotpButton,
                                             m_totpRow,
                                             totpName,
                                             code,
                                             totpEnd,
                                             bar},
                                            locked);

            m_passkeyRow = new ListRow(m_fields);
            m_passkeyRow->setObjectName(QStringLiteral("qaflPasskeyRow"));
            m_passkeyRow->setGlyph(QStringLiteral("passkey"));
            m_passkeyRow->setPressable(false);
            m_passkeyRow->hide();
            m_fields->addRow(m_passkeyRow);

            // Notes are for reading: pressing them does nothing, only the word copies them.
            m_notesRow = addFieldRow("qaflNotesRow", m_notesWords, m_notesName, m_notesEnd);
            m_notesRow->setCopyOnClick(false);
            m_notesRow->setCursor(Qt::ArrowCursor);
            m_copyNotes = new CopyWord(m_notesRow);
            m_copyNotes->setObjectName(QStringLiteral("qaflCopyNotes"));
            m_notesEnd->addWidget(m_copyNotes, 0, Qt::AlignTop);
            m_notesRow->setCopyButton(m_copyNotes);
            connect(m_copyNotes, &QToolButton::clicked, this, [this] {
                if (m_entry && !m_entry->notes().isEmpty()) {
                    clipboard()->setText(m_entry->resolveMultiplePlaceholders(m_entry->notes()));
                    m_copyNotes->showCopied();
                }
            });
            m_notesMore = new QPushButton(m_notesRow);
            m_notesMore->setObjectName(QStringLiteral("qaflNotesShowMore"));
            m_notesMore->setProperty("qaflLinkButton", true);
            m_notesMore->setAutoDefault(false);
            m_notesMore->setCursor(Qt::PointingHandCursor);
            m_notesMore->hide();
            connect(m_notesMore, &QPushButton::clicked, this, [this] {
                m_notesExpanded = !m_notesExpanded;
                updateNotesHeight();
            });
            m_notesWords->insertWidget(2, m_notesMore, 0, Qt::AlignLeading);
            new WidgetObserver(m_notesRow, [this](QEvent::Type event) {
                if (event == QEvent::Resize || event == QEvent::Show) {
                    updateNotesHeight();
                }
            });
        }

        void PreviewCard::buildRecoveryCodes()
        {
            m_recovery = new RowList(m_page);
            m_recovery->setObjectName(QStringLiteral("qaflRecoveryCard"));
            m_pageLayout->addWidget(m_recovery);
            auto* head = new QWidget(m_recovery);
            head->setObjectName(QStringLiteral("qaflRecoveryHead"));
            auto* line = new QHBoxLayout(head);
            line->setContentsMargins(Metrics::s(Metrics::Space4), Metrics::s(9), Metrics::s(Metrics::Space3), Metrics::s(9));
            line->setSpacing(Metrics::s(Metrics::Space2));
            m_recoveryTitle = new QLabel(head);
            m_recoveryTitle->setObjectName(QStringLiteral("qaflRecoveryTitleLabel"));
            m_recoveryTitle->setTextFormat(Qt::PlainText);
            Type::apply(m_recoveryTitle, Type::listTitle);
            setColor(m_recoveryTitle, &Tokens::textPrimary, {QPalette::WindowText});
            m_recoveryCount = new QLabel(head);
            m_recoveryCount->setObjectName(QStringLiteral("qaflRecoveryCount"));
            m_recoveryCount->setTextFormat(Qt::PlainText);
            Type::apply(m_recoveryCount, Type::listSecondary);
            m_recoveryCopyNext = new CopyWord(head);
            m_recoveryCopyNext->setObjectName(QStringLiteral("qaflRecoveryCopyNext"));
            m_recoveryReveal = new QToolButton(head);
            m_recoveryReveal->setObjectName(QStringLiteral("qaflRecoveryReveal"));
            m_recoveryReveal->setCheckable(true);
            m_recoveryReveal->setAutoRaise(true);
            m_recoveryReveal->setProperty("qaflGhostToggle", true);
            m_recoveryReveal->setFocusPolicy(Qt::TabFocus);
            m_recoveryReveal->setFixedSize(Metrics::size(EyeSide, EyeSide));
            m_recoveryReveal->setIconSize(Metrics::size(18, 18));
            line->addWidget(m_recoveryTitle);
            line->addWidget(m_recoveryCount);
            line->addStretch(1);
            line->addWidget(m_recoveryCopyNext, 0, Qt::AlignVCenter);
            line->addWidget(m_recoveryReveal, 0, Qt::AlignVCenter);
            head->setMinimumHeight(Metrics::groupHeadMinHeight());
            m_recovery->addRow(head);
            head->hide();
            connect(m_recoveryReveal, &QAbstractButton::toggled, this, &PreviewCard::rebuildRecoveryRows);
            connect(m_recoveryCopyNext, &QAbstractButton::clicked, this, [this] {
                for (const auto& item : std::as_const(m_recoveryItems)) {
                    if (!item.used && !item.code.trimmed().isEmpty()) {
                        clipboard()->setText(item.code.trimmed());
                        m_recoveryCopyNext->showCopied();
                        break;
                    }
                }
            });
        }

        ListRow* PreviewCard::addFact(const char* objectName, const QString& glyph)
        {
            auto* row = new ListRow(m_facts);
            row->setObjectName(QLatin1String(objectName));
            row->setGlyph(glyph);
            row->hide();
            m_facts->addRow(row);
            return row;
        }

        void PreviewCard::buildFacts()
        {
            m_facts = new RowList(m_page);
            m_facts->setObjectName(QStringLiteral("qaflItemFacts"));
            m_pageLayout->addWidget(m_facts);

            m_websiteRow = addFact("qaflWebsiteRow", QStringLiteral("web"));
            m_websiteRow->setEnd(ListRow::End::Outside);
            m_websiteRow->setLeftToRight(true, false);
            m_copyWebsite = new CopyWord(m_websiteRow);
            m_copyWebsite->setObjectName(QStringLiteral("qaflCopyWebsite"));
            m_copyWebsite->setIconOnly(true);
            m_websiteRow->setHoverControl(m_copyWebsite);
            connect(m_websiteRow, &QAbstractButton::clicked, m_openSite, &QAbstractButton::click);
            connect(m_copyWebsite, &QToolButton::clicked, this, [this] {
                if (auto* database = databaseWidget(m_preview)) {
                    database->copyURL();
                    m_copyWebsite->showCopied();
                }
            });
            // A public website saved with http:// can be switched to https:// in one press.
            m_httpsRow = addFact("qaflUseHttpsRow", QStringLiteral("lock"));
            connect(m_httpsRow, &QAbstractButton::clicked, this, &PreviewCard::useHttps);
            m_linkedRow = addFact("qaflLinkedLogin", QStringLiteral("entry-clone"));
            m_linkedRow->setEnd(ListRow::End::Arrow);
            connect(m_linkedRow, &QAbstractButton::clicked, this, [this] {
                auto* database = databaseWidget(m_preview);
                if (!database || !database->database() || m_linkedTargetUuid.isNull()) {
                    return;
                }
                if (Entry* target = database->database()->rootGroup()->findEntryByUuid(m_linkedTargetUuid)) {
                    database->entryView()->setCurrentEntry(target);
                }
            });
            m_folderRow = addFact("qaflFolderRow", QStringLiteral("folder"));
            connect(m_folderRow, &QAbstractButton::clicked, this, [this] {
                if (auto* database = databaseWidget(m_preview);
                    m_active && m_entry && m_entry->group() && database && !database->isLocked() && database->groupView()) {
                    database->groupView()->setCurrentGroup(m_entry->group());
                }
            });
            m_expiryRow = addFact("qaflExpiryRow", QStringLiteral("entry-expire"));
            m_expiryRow->setPressable(false);
            m_historyRow = addFact("qaflHistoryRow", QStringLiteral("view-history"));
            m_historyRow->setEnd(ListRow::End::Arrow);
            connect(m_historyRow, &QAbstractButton::clicked, this, [this] {
                if (m_entry && !m_entry->historyItems().isEmpty()) {
                    openEditor(EditEntryWidget::Page::History);
                }
            });
            m_addPasswordRow = addFact("qaflNoPasswordRow", QStringLiteral("entry-new"));
            connect(m_addPasswordRow, &QAbstractButton::clicked, m_edit, &QAbstractButton::click);
            m_addTotpRow = addFact("qaflNoTotpRow", QStringLiteral("entry-new"));
            connect(m_addTotpRow, &QAbstractButton::clicked, this, &PreviewCard::addOneTimeCode);
        }

        void PreviewCard::buildMenuActions()
        {
            const auto add = [this](const char* objectName, const char* iconName, auto run) {
                auto* action = new QAction(icons()->icon(QLatin1String(iconName)), {}, this);
                action->setObjectName(QLatin1String(objectName));
                connect(action, &QAction::triggered, this, run);
                return action;
            };
            m_moreLargeTypeAction = add("qaflMoreLargeType", "monitor", [this] { showPasswordLargeType(); });
            m_moreAttachAction =
                add("qaflMoreAttachFile", "paperclip", [this] { openEditor(EditEntryWidget::Page::Advanced); });
            m_moreAutoTypeAction =
                add("qaflMoreAutoType", "auto-type", [this] { openEditor(EditEntryWidget::Page::AutoType); });
            m_moreAdvancedAction = add(
                "qaflMoreAdvancedProperties", "hammer-wrench", [this] { openEditor(EditEntryWidget::Page::Advanced); });
        }
    } // namespace detail
} // namespace Qafl::Layout
