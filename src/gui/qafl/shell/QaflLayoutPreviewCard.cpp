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
            , m_openSite(new DetailsActionButton(ui->pageEntry, "qaflOpenSiteButton", "external-link"))
            , m_edit(new DetailsActionButton(ui->pageEntry, "qaflEditButton", "entry-edit"))
            , m_favorite(addFavoriteButton(preview, ui, entry))
            , m_more(new QToolButton(ui->pageEntry))
            , m_copyUsername(addCopyButton(ui->horizontalLayout_6, ui->entryUsernameLabel, "qaflCopyUsername",
                                           EntryPreviewWidget::tr("Copy username"), &DatabaseWidget::copyUsername))
            , m_copyPassword(addCopyButton(ui->horizontalLayout_7, ui->entryPasswordLabel, "qaflCopyPassword",
                                           EntryPreviewWidget::tr("Copy password"), &DatabaseWidget::copyPassword))
            , m_copyUrl(addCopyButton(urlRow, ui->entryUrlLabel, "qaflCopyUrl",
                                     EntryPreviewWidget::tr("Copy URL"), &DatabaseWidget::copyURL))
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

            // The Cards action bar sits under the hero, with item controls on the trailing edge.
            m_topBar = new QWidget(ui->pageEntry);
            m_topBar->setObjectName(QStringLiteral("qaflDetailsTopBar"));
            m_topBar->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            m_topBarLayout = new QGridLayout(m_topBar);
            m_topBarLayout->setContentsMargins(0, Metrics::s(Metrics::Space3), 0, Metrics::s(Metrics::Space4));
            m_topBarLayout->setHorizontalSpacing(6);
            m_topBarLayout->setVerticalSpacing(4);
            m_topBarLayout->setColumnStretch(1, 1);
            m_topBarActionsHost = new QWidget(m_topBar);
            m_topBarActions = new QHBoxLayout(m_topBarActionsHost);
            m_topBarActions->setContentsMargins(0, 0, 0, 0);
            m_topBarActions->setSpacing(Metrics::s(Metrics::Space2));
            m_topBarActions->addWidget(m_openSite);
            m_topBarActions->addWidget(m_edit);
            m_trailingActionsHost = new QWidget(m_topBar);
            m_trailingActions = new QHBoxLayout(m_trailingActionsHost);
            m_trailingActions->setContentsMargins(0, 0, 0, 0);
            m_trailingActions->setSpacing(Metrics::s(Metrics::Space2));
            m_clipboardCountdown = new Cockpit::ClipboardCountdownButton(m_trailingActionsHost);
            m_trailingActions->addWidget(m_clipboardCountdown, 0, Qt::AlignVCenter);
            if (auto* database = databaseWidget(preview)) {
                connect(database, &DatabaseWidget::databaseLockRequested, m_clipboardCountdown,
                        &Cockpit::ClipboardCountdownButton::clearCountdown);
                connect(database, &DatabaseWidget::databaseLocked, m_clipboardCountdown,
                        &Cockpit::ClipboardCountdownButton::clearCountdown);
            }
            m_restore = new QPushButton(m_topBarActionsHost);
            m_restore->setObjectName(QStringLiteral("qaflRestoreButton"));
            m_restore->setProperty("qaflPrimaryButton", true);
            m_restore->setAutoDefault(false);
            m_restore->setFixedHeight(Metrics::s(32));
            m_restore->setIcon(icons()->icon("entry-restore"));
            Type::apply(m_restore, Type::bodyStrong);
            m_topBarActions->addWidget(m_restore);
            m_restore->hide();
            connect(m_restore, &QPushButton::clicked, this, [this] {
                if (auto* database = databaseWidget(m_preview); database && Edit::allowLeaving(database)) {
                    restoreRecycledEntry(database, m_entry);
                }
            });
            m_topBarLayout->addWidget(m_topBarActionsHost, 0, 0, Qt::AlignLeading);
            m_topBarLayout->addWidget(m_trailingActionsHost, 0, 2, Qt::AlignTrailing);
            new WidgetObserver(m_topBar, [this](QEvent::Type event) {
                if (event == QEvent::Resize || event == QEvent::Show || event == QEvent::LayoutRequest) {
                    arrangeHeaderActions();
                }
            });
            m_topBar->hide();

            connect(m_openSite, &QPushButton::clicked, this, [this] {
                if (auto* database = databaseWidget(m_preview);
                    isActive() && m_active && database && m_entry && !m_entry->isRecycled()
                    && !m_entry->url().isEmpty()) {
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
            m_more->setFixedSize(Metrics::s(32), Metrics::s(32));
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
            new WidgetObserver(preview, [this](QEvent::Type event) {
                if (event == QEvent::ParentChange || event == QEvent::Show) {
                    syncHeaderActions(m_entry);
                }
            });

            // Unified scrollable body container (Cards mode), created once and reused across selections.
            m_cardsContainer = new QWidget(ui->entryGeneralWidget);
            m_cardsContainer->setObjectName(QStringLiteral("qaflDetailsBody"));
            m_cardsBody = new QVBoxLayout(m_cardsContainer);
            m_cardsBody->setContentsMargins(
                Metrics::s(Metrics::Space6), Metrics::s(14), Metrics::s(Metrics::Space6), Metrics::s(18));
            // Polish guide D: the item pane's content is centred and at most 720 px wide, so a wide
            // window does not stretch fields into long lines. Wider panes get even side margins.
            new WidgetObserver(m_cardsContainer, [this](QEvent::Type event) {
                if (event != QEvent::Resize && event != QEvent::Show) {
                    return;
                }
                const int base = Metrics::s(Metrics::Space6);
                const int extra = qMax(0, m_cardsContainer->width() - Metrics::s(720) - base * 2) / 2;
                const auto margins = m_cardsBody->contentsMargins();
                if (margins.left() != base + extra || margins.right() != base + extra) {
                    m_cardsBody->setContentsMargins(base + extra, margins.top(), base + extra, margins.bottom());
                }
            });
            m_cardsBody->setSpacing(0);

            // Identity row (tile, title/subtitle, favourite) above the context chips.
            m_titleWidget = new QWidget(m_cardsContainer);
            m_titleWidget->setObjectName(QStringLiteral("qaflTitleBlock"));
            m_titleLayout = new QVBoxLayout(m_titleWidget);
            m_titleLayout->setContentsMargins(0, 0, 0, 0);
            m_titleLayout->setSpacing(0);
            m_identityRow = new QWidget(m_titleWidget);
            m_identityRow->setObjectName(QStringLiteral("qaflIdentityRow"));
            m_identityLayout = new QHBoxLayout(m_identityRow);
            m_identityLayout->setContentsMargins(0, 0, 0, 0);
            m_identityLayout->setSpacing(Metrics::s(Metrics::Space3));
            m_heroText = new QVBoxLayout;
            m_heroText->setContentsMargins(0, 0, 0, 0);
            m_heroText->setSpacing(Metrics::s(3));
            m_subtitleHost = new QWidget(m_titleWidget);
            m_subtitleHost->setObjectName(QStringLiteral("qaflSubtitle"));
            auto* subtitleLayout = new QHBoxLayout(m_subtitleHost);
            subtitleLayout->setContentsMargins(0, 0, 0, 0);
            subtitleLayout->setSpacing(Metrics::s(Metrics::Space1));
            m_subtitleUsername = new SubtitleLinkLabel(m_subtitleHost);
            m_subtitleUsername->setObjectName(QStringLiteral("qaflSubtitleUsername"));
            Type::apply(m_subtitleUsername, Type::body);
            setColor(m_subtitleUsername, &Tokens::textSecondary, {QPalette::WindowText});
            m_subtitleUsername->setActivateCallback([this] {
                if (m_active && m_entry && !visibleSubtitleUsername(m_entry).isEmpty() && m_copyUsername) {
                    m_copyUsername->click();
                }
            });
            m_subtitleSeparator = new QLabel(QStringLiteral("·"), m_subtitleHost);
            m_subtitleSeparator->setObjectName(QStringLiteral("qaflSubtitleSeparator"));
            m_subtitleSeparator->setTextFormat(Qt::PlainText);
            Type::apply(m_subtitleSeparator, Type::body);
            setColor(m_subtitleSeparator, &Tokens::textSecondary, {QPalette::WindowText});
            // The username label asks for 3px of slack after its text (see SubtitleLinkLabel::sizeHint).
            // The same 3px after the dot keeps the space even on both sides of it, in both directions.
            m_subtitleSeparator->setAlignment(Qt::AlignTrailing | Qt::AlignVCenter);
            m_subtitleSeparator->setIndent(3);
            m_subtitleDomain = new SubtitleLinkLabel(m_subtitleHost);
            m_subtitleDomain->setObjectName(QStringLiteral("qaflSubtitleDomain"));
            Type::apply(m_subtitleDomain, Type::body);
            setColor(m_subtitleDomain, &Tokens::textSecondary, {QPalette::WindowText});
            m_subtitleDomain->setActivateCallback([this] {
                if (m_openSite) {
                    m_openSite->click();
                }
            });
            m_subtitleFolder = new QLabel(m_subtitleHost);
            m_subtitleFolder->setObjectName(QStringLiteral("qaflSubtitleFolder"));
            m_subtitleFolder->setTextFormat(Qt::PlainText);
            m_subtitleFolder->setTextInteractionFlags(Qt::NoTextInteraction);
            m_subtitleFolder->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
            m_subtitleFolder->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
            Type::apply(m_subtitleFolder, Type::body);
            setColor(m_subtitleFolder, &Tokens::textSecondary, {QPalette::WindowText});
            // Natural widths, then a spacer: the parts sit together and only shrink (eliding) when tight.
            subtitleLayout->addWidget(m_subtitleUsername, 0);
            subtitleLayout->addWidget(m_subtitleSeparator, 0, Qt::AlignVCenter);
            subtitleLayout->addWidget(m_subtitleDomain, 0);
            subtitleLayout->addWidget(m_subtitleFolder, 0);
            subtitleLayout->addStretch(1);
            m_subtitleHost->hide();
            m_heroText->addWidget(m_subtitleHost);
            m_tagsBlock = new QWidget(m_titleWidget);
            m_tagsBlock->setObjectName(QStringLiteral("qaflTagsBlock"));
            m_tagsLayout = new QVBoxLayout(m_tagsBlock);
            m_tagsLayout->setContentsMargins(0, 0, 0, 0);
            m_tagsBlock->hide();
            m_heroText->addWidget(m_tagsBlock);
            m_identityLayout->addLayout(m_heroText, 1);
            QWidget::setTabOrder(m_more, m_subtitleUsername);
            QWidget::setTabOrder(m_subtitleUsername, m_subtitleDomain);
            m_titleLayout->addWidget(m_identityRow);
            m_chipsHost = new QWidget(m_titleWidget);
            m_chipsHost->setObjectName(QStringLiteral("qaflContextChips"));
            m_chipsHost->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
            m_chipsLayout = new FlowLayout(m_chipsHost, Metrics::s(Metrics::Space2), Metrics::s(Metrics::Space2));
            m_chipsLayout->setContentsMargins(0, Metrics::s(Metrics::Space2), 0, 0);
            m_chipsHost->hide();
            m_titleLayout->addWidget(m_chipsHost);
            m_cardsBody->addWidget(m_titleWidget);
            m_cardsBody->addWidget(m_topBar);

            // Inline 3-step Guided Password Rotation container pinned above fields card when active.
            m_rotationWrap = new QWidget(m_cardsContainer);
            m_rotationWrap->setObjectName(QStringLiteral("qaflRotationWrap"));
            m_rotationLayout = new QVBoxLayout(m_rotationWrap);
            m_rotationLayout->setContentsMargins(0, 0, 0, Metrics::s(Metrics::Space3));
            m_rotationLayout->setSpacing(0);
            m_rotationWrap->hide();
            m_cardsBody->addWidget(m_rotationWrap);

            // Type-aware visual card host (Payment Card, Wi-Fi QR, API Key, non-login templates).
            m_typeCards = new TypeCards::VisualHost(m_cardsContainer);
            m_cardsBody->addWidget(m_typeCards);

            // Bordered fields card (10px radius, bg.elevated, 1px border.subtle)
            m_fieldsCard = new FieldsCard(m_cardsContainer);
            m_fieldsLayout = new QVBoxLayout(m_fieldsCard);
            m_fieldsLayout->setContentsMargins(0, 0, 0, 0);
            m_fieldsLayout->setSpacing(0);
            auto* fieldsLayout = m_fieldsLayout;

            auto* usernameHoverRow = new HoverCopyRow(m_fieldsCard);
            usernameHoverRow->setCopyButton(m_copyUsername);
            m_usernameRow = usernameHoverRow;
            m_usernameRow->setObjectName(QStringLiteral("qaflUsernameRow"));
            m_usernameRow->setAccessibleName(EntryPreviewWidget::tr("Username"));
            m_usernameRow->setMinimumHeight(Metrics::detailFieldMinHeight());
            auto* usernameRowLayout = new QHBoxLayout(m_usernameRow);
            usernameRowLayout->setContentsMargins(
                Metrics::s(Metrics::Space4), Metrics::s(7), Metrics::s(14), Metrics::s(7));
            usernameRowLayout->setSpacing(Metrics::s(Metrics::Space3));
            m_usernameCol = new QVBoxLayout;
            m_usernameCol->setContentsMargins(0, 0, 0, 0);
            m_usernameCol->setSpacing(Metrics::s(2));
            m_usernameActions = new QHBoxLayout;
            m_usernameActions->setContentsMargins(0, 0, 0, 0);
            m_usernameActions->setSpacing(Metrics::s(Metrics::Space1));
            usernameRowLayout->addLayout(m_usernameCol, 1);
            usernameRowLayout->addLayout(m_usernameActions);
            fieldsLayout->addWidget(m_usernameRow);

            m_dividerAfterUsername = new HairlineDivider(m_fieldsCard);
            fieldsLayout->addWidget(m_dividerAfterUsername);

            auto* passwordHoverRow = new HoverCopyRow(m_fieldsCard);
            passwordHoverRow->setCopyButton(m_copyPassword);
            m_passwordRow = passwordHoverRow;
            m_passwordRow->setObjectName(QStringLiteral("qaflPasswordRow"));
            m_passwordRow->setAccessibleName(EntryPreviewWidget::tr("Password"));
            m_passwordRow->setContextMenuPolicy(Qt::CustomContextMenu);
            connect(m_passwordRow, &QWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
                QMenu menu(m_passwordRow);
                menu.setObjectName(QStringLiteral("qaflPasswordRowMenu"));
                menu.addAction(icons()->icon(QStringLiteral("attributes-copy")),
                               EntryPreviewWidget::tr("Copy password"),
                               this,
                               [this] {
                                   if (m_copyPassword) {
                                       m_copyPassword->click();
                                   }
                               });
                menu.addAction(icons()->icon(QStringLiteral("monitor")),
                               EntryPreviewWidget::tr("Show in large type"),
                               this,
                               [this] { showPasswordLargeType(); });
                menu.exec(m_passwordRow->mapToGlobal(pos));
            });
            m_passwordRow->setMinimumHeight(Metrics::detailFieldMinHeight());
            auto* passwordRowLayout = new QHBoxLayout(m_passwordRow);
            passwordRowLayout->setContentsMargins(
                Metrics::s(Metrics::Space4), Metrics::s(7), Metrics::s(14), Metrics::s(7));
            passwordRowLayout->setSpacing(Metrics::s(Metrics::Space3));
            m_passwordCol = new QVBoxLayout;
            m_passwordCol->setContentsMargins(0, 0, 0, 0);
            m_passwordCol->setSpacing(Metrics::s(3));
            m_passwordHeaderRow = new QHBoxLayout;
            m_passwordHeaderRow->setContentsMargins(0, 0, 0, 0);
            m_passwordHeaderRow->setSpacing(Metrics::s(6));
            m_passwordBadgeSlot = new QHBoxLayout;
            m_passwordBadgeSlot->setContentsMargins(0, 0, 0, 0);
            m_passwordBadgeSlot->setSpacing(0);
            m_passwordHeaderRow->addLayout(m_passwordBadgeSlot);
            m_passwordHeaderRow->addStretch(1);
            m_passwordActions = new QHBoxLayout;
            m_passwordActions->setContentsMargins(0, 0, 0, 0);
            m_passwordActions->setSpacing(Metrics::s(Metrics::Space1));
            m_largeTypePassword = new QToolButton(m_passwordRow);
            m_largeTypePassword->setObjectName(QStringLiteral("qaflLargeTypePassword"));
            m_largeTypePassword->setAutoRaise(true);
            m_largeTypePassword->setFocusPolicy(Qt::TabFocus);
            m_largeTypePassword->setFixedSize(Metrics::s(28), Metrics::s(28));
            m_largeTypePassword->setIconSize(Metrics::size(16, 16));
            m_largeTypePassword->hide();
            connect(m_largeTypePassword, &QToolButton::clicked, this, [this] {
                if (!m_active || !m_entry) {
                    return;
                }
                const QString secret = m_entry->resolveMultiplePlaceholders(m_entry->password());
                if (!secret.isEmpty()) {
                    Cockpit::showLargeType(m_preview, m_title, secret, databaseWidget(m_preview));
                }
            });
            passwordRowLayout->addLayout(m_passwordCol, 1);
            passwordRowLayout->addLayout(m_passwordActions);
            fieldsLayout->addWidget(m_passwordRow);
            new WidgetObserver(m_passwordRow, [this](QEvent::Type event) {
                if (event == QEvent::Resize || event == QEvent::Show) {
                    updatePasswordActionChips();
                }
            });
            connect(m_ui->togglePasswordButton, &QAbstractButton::toggled, this, [this](bool) {
                updatePasswordActionChips();
            });

            // A Login without a password (and without a passkey) shows one quiet "Add password"
            // link instead of an empty Password row. Empty fields are never shown in view mode.
            m_noPasswordRow = new QWidget(m_fieldsCard);
            m_noPasswordRow->setObjectName(QStringLiteral("qaflNoPasswordRow"));
            m_noPasswordRow->setMinimumHeight(Metrics::detailFieldMinHeight());
            auto* noPasswordLayout = new QHBoxLayout(m_noPasswordRow);
            noPasswordLayout->setContentsMargins(
                Metrics::s(Metrics::Space4), Metrics::s(7), Metrics::s(14), Metrics::s(7));
            noPasswordLayout->setSpacing(Metrics::s(Metrics::Space1));
            m_noPasswordIcon = new QLabel(m_noPasswordRow);
            m_noPasswordIcon->setObjectName(QStringLiteral("qaflNoPasswordIcon"));
            m_noPasswordIcon->setFixedSize(Metrics::s(16), Metrics::s(16));
            m_noPasswordBtn = new QPushButton(EntryPreviewWidget::tr("Add password"), m_noPasswordRow);
            m_noPasswordBtn->setObjectName(QStringLiteral("qaflNoPasswordBtn"));
            m_noPasswordBtn->setProperty("qaflLinkButton", true);
            m_noPasswordBtn->setProperty("qaflAfterIcon", true);
            m_noPasswordBtn->setAutoDefault(false);
            m_noPasswordBtn->setCursor(Qt::PointingHandCursor);
            Type::apply(m_noPasswordBtn, Type::bodyStrong);
            connect(m_noPasswordBtn, &QPushButton::clicked, this, [this] {
                if (m_edit && m_edit->isEnabled()) {
                    m_edit->click();
                }
            });
            noPasswordLayout->addWidget(m_noPasswordIcon, 0, Qt::AlignVCenter);
            noPasswordLayout->addWidget(m_noPasswordBtn, 0, Qt::AlignVCenter);
            noPasswordLayout->addStretch(1);
            m_noPasswordRow->hide();
            auto* dividerBeforeAddPassword = new HairlineDivider(m_fieldsCard);
            dividerBeforeAddPassword->hide();
            fieldsLayout->addWidget(dividerBeforeAddPassword);
            fieldsLayout->addWidget(m_noPasswordRow);

            m_dividerBeforeWebsite = new HairlineDivider(m_fieldsCard);
            fieldsLayout->addWidget(m_dividerBeforeWebsite);
            auto* websiteHoverRow = new HoverCopyRow(m_fieldsCard);
            websiteHoverRow->setCopyButton(m_copyUrl);
            websiteHoverRow->setCopyOnClick(false);
            m_websiteBlock = websiteHoverRow;
            m_websiteBlock->setObjectName(QStringLiteral("qaflWebsiteBlock"));
            m_websiteBlock->setAccessibleName(EntryPreviewWidget::tr("Website"));
            m_websiteBlock->setMinimumHeight(Metrics::detailFieldMinHeight());
            m_websiteLayout = new QVBoxLayout(m_websiteBlock);
            m_websiteLayout->setContentsMargins(
                Metrics::s(Metrics::Space4), Metrics::s(7), Metrics::s(14), Metrics::s(7));
            m_websiteLayout->setSpacing(Metrics::s(2));
            fieldsLayout->addWidget(m_websiteBlock);
            // The website value reads as a quiet link: the domain in the link colour, underlined only on
            // hover or keyboard focus, the full address in the tooltip (identity C link style).
            m_websiteLink = new SubtitleLinkLabel(m_websiteBlock);
            m_websiteLink->setObjectName(QStringLiteral("qaflWebsiteLink"));
            Type::apply(m_websiteLink, Type::fieldValue);
            setColor(m_websiteLink, &Tokens::accentSubtleText, {QPalette::WindowText});
            m_websiteLink->setActivateCallback([this] {
                if (m_active && m_entry && !m_ui->entryUrlLabel->url().isEmpty()) {
                    emit m_ui->entryUrlLabel->linkActivated(m_ui->entryUrlLabel->url());
                }
            });
            m_websiteLink->hide();
            m_urlRow->insertWidget(0, m_websiteLink, 1);
            // A public website saved with http:// gets one quiet link to switch it to https://.
            // The change goes through a normal item update, so the old address stays in its history.
            m_useHttpsBtn = new QPushButton(EntryPreviewWidget::tr("Use https"), m_websiteBlock);
            m_useHttpsBtn->setObjectName(QStringLiteral("qaflUseHttpsBtn"));
            m_useHttpsBtn->setProperty("qaflLinkButton", true);
            m_useHttpsBtn->setAutoDefault(false);
            m_useHttpsBtn->setCursor(Qt::PointingHandCursor);
            m_useHttpsBtn->setToolTip(EntryPreviewWidget::tr("This website is saved with http://. Switch it to https://."));
            Type::apply(m_useHttpsBtn, Type::caption);
            m_useHttpsBtn->hide();
            m_urlRow->insertWidget(1, m_useHttpsBtn, 0, Qt::AlignVCenter);
            connect(m_useHttpsBtn, &QPushButton::clicked, this, [this] {
                auto* database = databaseWidget(m_preview);
                if (!database || !m_entry || m_entry->isRecycled() || !canEditEntries(database)
                    || database->currentSelectedEntry() != m_entry) {
                    return;
                }
                const QString secure = Watchtower::httpsVersion(m_entry->url());
                if (secure.isEmpty()) {
                    return;
                }
                m_entry->beginUpdate();
                m_entry->setUrl(secure);
                m_entry->endUpdate();
                Motion::showToast(m_preview->window(), EntryPreviewWidget::tr("Website now uses https"));
            });
            // Copy URL follows whichever of the two labels shows the address.
            new WidgetObserver(m_websiteLink, [this](QEvent::Type event) {
                if (event == QEvent::Show || event == QEvent::Hide) {
                    syncWebsiteCopyVisibility();
                }
            });
            m_cardsBody->addWidget(m_fieldsCard);

            m_verificationBlock = new QWidget(m_cardsContainer);
            auto* verificationWrap = new QVBoxLayout(m_verificationBlock);
            verificationWrap->setContentsMargins(0, Metrics::s(Metrics::Space3), 0, 0);
            auto* verificationCard = new FieldsCard(m_verificationBlock);
            verificationCard->setObjectName(QStringLiteral("qaflVerificationCard"));
            verificationWrap->addWidget(verificationCard);
            m_verificationBlock->hide();

            m_totpRow = new QWidget(verificationCard);
            m_totpRow->setObjectName(QStringLiteral("qaflTotpRow"));
            m_totpRow->setMinimumHeight(Metrics::detailFieldMinHeight());
            auto* totpRowLayout = new QHBoxLayout(m_totpRow);
            totpRowLayout->setContentsMargins(
                Metrics::s(Metrics::Space4), Metrics::s(10), Metrics::s(14), Metrics::s(10));
            totpRowLayout->setSpacing(Metrics::s(Metrics::Space3));
            m_totpCol = new QVBoxLayout;
            m_totpCol->setContentsMargins(0, 0, 0, 0);
            m_totpCol->setSpacing(Metrics::s(2));
            m_totpTitleLabel = new QLabel(m_totpRow);
            m_totpTitleLabel->setObjectName(QStringLiteral("qaflTotpTitleLabel"));
            m_totpTitleLabel->setTextFormat(Qt::PlainText);
            Type::apply(m_totpTitleLabel, Type::fieldLabel);
            setColor(m_totpTitleLabel, &Tokens::textSecondary, {QPalette::WindowText});
            m_totpCol->addWidget(m_totpTitleLabel);
            m_totpActions = new QHBoxLayout;
            m_totpActions->setContentsMargins(0, 0, 0, 0);
            m_totpActions->setSpacing(Metrics::s(6));
            totpRowLayout->addLayout(m_totpCol, 1);
            totpRowLayout->addLayout(m_totpActions);
            m_totpRow->setAccessibleName(EntryPreviewWidget::tr("One-time code"));
            m_totpRow->hide();
            m_dividerBeforeTotp = new HairlineDivider(m_fieldsCard);
            m_dividerBeforeTotp->hide();
            {
                const int websiteIndex = fieldsLayout->indexOf(m_dividerBeforeWebsite);
                fieldsLayout->insertWidget(websiteIndex, m_dividerBeforeTotp);
                fieldsLayout->insertWidget(websiteIndex + 1, m_totpRow);
            }

            // Quiet last-row link for Login items without a one-time code.
            m_noTotpRow = new HoverCopyRow(m_fieldsCard);
            m_noTotpRow->setObjectName(QStringLiteral("qaflNoTotpRow"));
            m_noTotpRow->setAccessibleName(EntryPreviewWidget::tr("Add one-time code"));
            m_noTotpRow->setFocusPolicy(Qt::NoFocus);
            m_noTotpRow->setMinimumHeight(Metrics::detailFieldMinHeight());
            auto* noTotpLayout = new QHBoxLayout(m_noTotpRow);
            noTotpLayout->setContentsMargins(Metrics::s(Metrics::Space4), Metrics::s(7), Metrics::s(14), Metrics::s(7));
            noTotpLayout->setSpacing(Metrics::s(Metrics::Space1));
            m_noTotpIcon = new QLabel(m_noTotpRow);
            m_noTotpIcon->setObjectName(QStringLiteral("qaflNoTotpIcon"));
            m_noTotpIcon->setFixedSize(Metrics::s(16), Metrics::s(16));
            m_noTotpSetupBtn = new QPushButton(EntryPreviewWidget::tr("Add one-time code"), m_noTotpRow);
            m_noTotpSetupBtn->setObjectName(QStringLiteral("qaflNoTotpSetupBtn"));
            m_noTotpSetupBtn->setProperty("qaflLinkButton", true);
            m_noTotpSetupBtn->setProperty("qaflAfterIcon", true);
            m_noTotpSetupBtn->setAutoDefault(false);
            m_noTotpSetupBtn->setCursor(Qt::PointingHandCursor);
            Type::apply(m_noTotpSetupBtn, Type::bodyStrong);
            connect(m_noTotpSetupBtn, &QPushButton::clicked, this, [this] {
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

                QMenu menu(m_noTotpSetupBtn);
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

                const QPoint anchor = m_noTotpSetupBtn->layoutDirection() == Qt::RightToLeft
                                          ? m_noTotpSetupBtn->mapToGlobal(m_noTotpSetupBtn->rect().bottomRight())
                                          : m_noTotpSetupBtn->mapToGlobal(m_noTotpSetupBtn->rect().bottomLeft());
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
            });
            noTotpLayout->addWidget(m_noTotpIcon, 0, Qt::AlignVCenter);
            noTotpLayout->addWidget(m_noTotpSetupBtn, 0, Qt::AlignVCenter);
            noTotpLayout->addStretch(1);
            m_noTotpRow->hide();
            m_dividerBeforeAddTotp = new HairlineDivider(m_fieldsCard);
            m_dividerBeforeAddTotp->hide();
            fieldsLayout->addWidget(m_dividerBeforeAddTotp);
            fieldsLayout->addWidget(m_noTotpRow);

            m_dividerBeforePasskey = new HairlineDivider(m_fieldsCard);
            m_dividerBeforePasskey->hide();

            m_passkeyRow = new QWidget(verificationCard);
            m_passkeyRow->setObjectName(QStringLiteral("qaflPasskeyRow"));
            m_passkeyRow->setMinimumHeight(Metrics::detailFieldMinHeight());
            auto* passkeyRowLayout = new QHBoxLayout(m_passkeyRow);
            passkeyRowLayout->setContentsMargins(
                Metrics::s(Metrics::Space4), Metrics::s(10), Metrics::s(14), Metrics::s(10));
            passkeyRowLayout->setSpacing(Metrics::s(Metrics::Space3));
            m_passkeyPlate = new PasskeyPlate(m_passkeyRow);
            auto* passkeyCol = new QVBoxLayout;
            passkeyCol->setContentsMargins(0, 0, 0, 0);
            passkeyCol->setSpacing(Metrics::s(2));
            m_passkeyTitleLabel = new QLabel(m_passkeyRow);
            m_passkeyTitleLabel->setObjectName(QStringLiteral("qaflPasskeyTitleLabel"));
            m_passkeyTitleLabel->setTextFormat(Qt::PlainText);
            Type::apply(m_passkeyTitleLabel, Type::fieldLabel);
            setColor(m_passkeyTitleLabel, &Tokens::textSecondary, {QPalette::WindowText});
            m_passkeyDetailLabel = new QLabel(m_passkeyRow);
            m_passkeyDetailLabel->setObjectName(QStringLiteral("qaflPasskeyDetailLabel"));
            m_passkeyDetailLabel->setTextFormat(Qt::PlainText);
            m_passkeyDetailLabel->setLayoutDirection(Qt::LeftToRight);
            Type::apply(m_passkeyDetailLabel, Type::fieldValue);
            setColor(m_passkeyDetailLabel, &Tokens::textPrimary, {QPalette::WindowText});
            m_passkeySubtitleLabel = new QLabel(m_passkeyRow);
            m_passkeySubtitleLabel->setObjectName(QStringLiteral("qaflPasskeySubtitleLabel"));
            m_passkeySubtitleLabel->setTextFormat(Qt::PlainText);
            m_passkeySubtitleLabel->setWordWrap(true);
            Type::apply(m_passkeySubtitleLabel, Type::caption);
            setColor(m_passkeySubtitleLabel, &Tokens::textSecondary, {QPalette::WindowText});
            passkeyCol->addWidget(m_passkeyTitleLabel);
            passkeyCol->addWidget(m_passkeyDetailLabel);
            passkeyCol->addWidget(m_passkeySubtitleLabel);
            m_passkeyBadge = new PasskeyBadge(m_passkeyRow);
            setColor(m_passkeyBadge, &Tokens::successText, {QPalette::WindowText});
            passkeyRowLayout->addWidget(m_passkeyPlate, 0, Qt::AlignVCenter);
            passkeyRowLayout->addLayout(passkeyCol, 1);
            passkeyRowLayout->addWidget(m_passkeyBadge, 0, Qt::AlignVCenter);
            m_passkeyRow->setAccessibleName(EntryPreviewWidget::tr("Passkey"));
            m_passkeyRow->hide();
            {
                const int addIndex = fieldsLayout->indexOf(m_dividerBeforeAddTotp);
                fieldsLayout->insertWidget(addIndex, m_passkeyRow);
                fieldsLayout->insertWidget(addIndex, m_dividerBeforePasskey);
            }

            m_linkedLoginPill = new QPushButton(m_cardsContainer);
            m_linkedLoginPill->setObjectName(QStringLiteral("qaflLinkedLoginPill"));
            m_linkedLoginPill->setProperty("qaflSoftButton", true);
            m_linkedLoginPill->setAutoDefault(false);
            m_linkedLoginPill->setCursor(Qt::PointingHandCursor);
            Type::apply(m_linkedLoginPill, Type::captionStrong);
            m_linkedLoginPill->setVisible(false);
            m_cardsBody->addWidget(m_linkedLoginPill, 0, Qt::AlignLeading);
            connect(m_linkedLoginPill, &QPushButton::clicked, this, [this] {
                auto* database = databaseWidget(m_preview);
                if (!database || !database->database() || m_linkedTargetUuid.isNull()) {
                    return;
                }
                if (Entry* target = database->database()->rootGroup()->findEntryByUuid(m_linkedTargetUuid)) {
                    database->entryView()->setCurrentEntry(target);
                }
            });

            m_recoveryBlock = new QWidget(m_cardsContainer);
            m_recoveryBlock->setObjectName(QStringLiteral("qaflRecoveryBlock"));
            auto* recoveryWrapLayout = new QVBoxLayout(m_recoveryBlock);
            recoveryWrapLayout->setContentsMargins(0, Metrics::s(Metrics::Space3), 0, 0);
            recoveryWrapLayout->setSpacing(0);
            auto* recoveryCard = new FieldsCard(m_recoveryBlock);
            recoveryCard->setObjectName(QStringLiteral("qaflRecoveryCard"));
            auto* recoveryCardLayout = new QVBoxLayout(recoveryCard);
            recoveryCardLayout->setContentsMargins(Metrics::margins(16, 12));
            recoveryCardLayout->setSpacing(Metrics::s(Metrics::Space2));
            auto* recoveryHeader = new QHBoxLayout;
            recoveryHeader->setContentsMargins(0, 0, 0, 0);
            recoveryHeader->setSpacing(Metrics::s(Metrics::Space2));
            m_recoveryTitleLabel = new QLabel(recoveryCard);
            m_recoveryTitleLabel->setObjectName(QStringLiteral("qaflRecoveryTitleLabel"));
            m_recoveryTitleLabel->setTextFormat(Qt::PlainText);
            Type::apply(m_recoveryTitleLabel, Type::fieldLabel);
            setColor(m_recoveryTitleLabel, &Tokens::textSecondary, {QPalette::WindowText});
            m_recoveryCountLabel = new QLabel(recoveryCard);
            m_recoveryCountLabel->setObjectName(QStringLiteral("qaflRecoveryCount"));
            m_recoveryCountLabel->setTextFormat(Qt::PlainText);
            Type::apply(m_recoveryCountLabel, Type::captionStrong);
            m_recoveryReveal = new QToolButton(recoveryCard);
            m_recoveryReveal->setObjectName(QStringLiteral("qaflRecoveryReveal"));
            m_recoveryReveal->setCheckable(true);
            m_recoveryReveal->setAutoRaise(true);
            m_recoveryReveal->setFocusPolicy(Qt::TabFocus);
            m_recoveryReveal->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
            m_recoveryReveal->setFixedHeight(Metrics::s(26));
            m_recoveryReveal->setIconSize(Metrics::size(15, 15));
            Type::apply(m_recoveryReveal, Type::metaText);
            m_recoveryCopyNext = new QToolButton(recoveryCard);
            m_recoveryCopyNext->setObjectName(QStringLiteral("qaflRecoveryCopyNext"));
            m_recoveryCopyNext->setAutoRaise(true);
            m_recoveryCopyNext->setFocusPolicy(Qt::TabFocus);
            m_recoveryCopyNext->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
            m_recoveryCopyNext->setFixedHeight(Metrics::s(26));
            m_recoveryCopyNext->setIconSize(Metrics::size(15, 15));
            Type::apply(m_recoveryCopyNext, Type::metaText);
            recoveryHeader->addWidget(m_recoveryTitleLabel);
            recoveryHeader->addWidget(m_recoveryCountLabel);
            recoveryHeader->addStretch(1);
            recoveryHeader->addWidget(m_recoveryReveal, 0, Qt::AlignVCenter);
            recoveryHeader->addWidget(m_recoveryCopyNext, 0, Qt::AlignVCenter);
            recoveryCardLayout->addLayout(recoveryHeader);
            m_recoveryListContainer = new QWidget(recoveryCard);
            m_recoveryListLayout = new QVBoxLayout(m_recoveryListContainer);
            m_recoveryListLayout->setContentsMargins(0, Metrics::s(2), 0, 0);
            m_recoveryListLayout->setSpacing(Metrics::s(6));
            recoveryCardLayout->addWidget(m_recoveryListContainer);
            recoveryWrapLayout->addWidget(recoveryCard);
            m_recoveryBlock->hide();
            m_cardsBody->addWidget(m_recoveryBlock);

            connect(m_recoveryReveal, &QAbstractButton::toggled, this, [this](bool) {
                updateRecoveryRevealText();
                rebuildRecoveryRows();
            });
            connect(m_recoveryCopyNext, &QAbstractButton::clicked, this, [this] {
                for (const auto& item : m_recoveryItems) {
                    if (!item.used && !item.code.trimmed().isEmpty()) {
                        clipboard()->setText(item.code.trimmed());
                        break;
                    }
                }
            });

            m_totp = new Cards::TotpPreview(preview,
                                            {ui->entryHorizontalLayout,
                                             ui->verticalLayout_2,
                                             ui->entryTotpLabel,
                                             ui->entryTotpProgress,
                                             ui->entryTotpButton,
                                             m_totpRow,
                                             m_totpCol,
                                             m_totpActions,
                                             [this](bool visible) {
                                                 m_totpVisible = visible;
                                                 updateFieldsCardVisibility();
                                             }},
                                            locked);

            // Notes card (caption-strong header, ghost copy on hover/focus, collapse past 8 lines).
            m_notesCard = new CollapsibleCard("qaflNotesCard",
                                              QStringLiteral("document-edit"),
                                              EntryPreviewWidget::tr("Notes"),
                                              m_cardsContainer,
                                              true);
            m_notesCard->setDisclosureEnabled(false);
            m_notesCard->setAttribute(Qt::WA_Hover, true);
            m_notesCard->installEventFilter(this);
            auto* copyNotesBtn = new CopyActionButton(m_notesCard);
            m_notesCopyBtn = copyNotesBtn;
            copyNotesBtn->setObjectName(QStringLiteral("qaflCopyNotes"));
            copyNotesBtn->setQuietStyle(true);
            copyNotesBtn->setToolButtonStyle(Qt::ToolButtonIconOnly);
            copyNotesBtn->setFixedSize(Metrics::s(28), Metrics::s(28));
            copyNotesBtn->setIconSize(Metrics::size(14, 14));
            copyNotesBtn->hide();
            copyNotesBtn->setIcon(icons()->icon(QStringLiteral("attributes-copy"), true, QColor(current().textSecondary)));
            connect(copyNotesBtn, &QToolButton::clicked, this, [this, copyNotesBtn] {
                if (!m_entry) {
                    return;
                }
                const QString text = m_entry->resolveMultiplePlaceholders(m_entry->notes());
                if (!text.isEmpty()) {
                    clipboard()->setText(text);
                    copyNotesBtn->setProperty("qaflCopied", true);
                    copyNotesBtn->setIcon(icons()->icon(QStringLiteral("dialog-ok"), true, QColor(current().success)));
                    QPointer<CopyActionButton> guard(copyNotesBtn);
                    QTimer::singleShot(1400, this, [guard] {
                        if (guard) {
                            guard->setProperty("qaflCopied", false);
                            guard->setIcon(icons()->icon(QStringLiteral("attributes-copy"),
                                                         true,
                                                         QColor(current().textSecondary)));
                            guard->update();
                        }
                    });
                }
            });
            m_notesCard->headerActions()->addWidget(copyNotesBtn);
            m_notesBlock = new QWidget(m_notesCard);
            m_notesBlock->setObjectName(QStringLiteral("qaflNotesBlock"));
            m_notesLayout = new QVBoxLayout(m_notesBlock);
            m_notesLayout->setContentsMargins(0, 0, 0, 0);
            m_notesLayout->setSpacing(Metrics::s(2));
            m_notesShowMoreBtn = new QPushButton(m_notesBlock);
            m_notesShowMoreBtn->setObjectName(QStringLiteral("qaflNotesShowMore"));
            m_notesShowMoreBtn->setProperty("qaflLinkButton", true);
            m_notesShowMoreBtn->setAutoDefault(false);
            m_notesShowMoreBtn->setCursor(Qt::PointingHandCursor);
            m_notesShowMoreBtn->hide();
            connect(m_notesShowMoreBtn, &QPushButton::clicked, this, [this] {
                m_notesExpanded = !m_notesExpanded;
                updateNotesCollapse();
                updateEntryNotesHeight();
            });
            m_notesLayout->addWidget(m_notesShowMoreBtn, 0, Qt::AlignLeading);
            m_notesCard->bodyLayout()->addWidget(m_notesBlock);
            m_cardsBody->addWidget(m_notesCard);
            new WidgetObserver(m_notesCard, [this](QEvent::Type event) {
                if (event == QEvent::Resize || event == QEvent::Show) {
                    updateEntryNotesHeight();
                }
            });

            m_safety = new SafetySummary::Section(m_fieldsCard, m_passwordBadgeSlot);
            connect(m_safety, &SafetySummary::Section::rotatePasswordRequested, this, &PreviewCard::startGuidedRotation);
            connect(m_safety, &SafetySummary::Section::moveNoteSecretRequested, this, &PreviewCard::moveDetectedNoteSecret);
            connect(m_safety, &SafetySummary::Section::setupTotpRequested, this, [this] {
                if (auto* database = databaseWidget(m_preview);
                    database && m_entry && canEditEntries(database) && database->currentSelectedEntry() == m_entry) {
                    database->setupTotp();
                }
            });
            connect(m_safety, &SafetySummary::Section::historyRequested, this, [this] {
                if (auto* database = databaseWidget(m_preview);
                    database && m_entry && canEditEntries(database) && !m_entry->historyItems().isEmpty()) {
                    Edit::openFullEditor(database, EditEntryWidget::Page::History);
                }
            });
            fieldsLayout->insertWidget(0, m_safety);
            // The safety line shows and hides on its own (after its analysis); keep the dividers in step.
            new WidgetObserver(m_safety, [this](QEvent::Type event) {
                if (m_active && (event == QEvent::ShowToParent || event == QEvent::HideToParent)) {
                    updateFieldsCardVisibility();
                }
            });
            m_dividerAfterSafety = new HairlineDivider(m_fieldsCard);
            m_dividerAfterSafety->hide();
            fieldsLayout->insertWidget(1, m_dividerAfterSafety);

            // Collapsed "Last edited <date>" disclosure expanding Created / Modified / Expires.
            m_timestampsBlock = new QWidget(m_cardsContainer);
            m_timestampsBlock->setObjectName(QStringLiteral("qaflTimestampsBlock"));
            auto* tsLayout = new QVBoxLayout(m_timestampsBlock);
            tsLayout->setContentsMargins(
                Metrics::s(Metrics::Space1), Metrics::s(Metrics::Space3), Metrics::s(Metrics::Space1), Metrics::s(2));
            tsLayout->setSpacing(Metrics::s(6));
            m_lastEditedToggle = new DisclosureButton(m_timestampsBlock);
            m_lastEditedToggle->setObjectName(QStringLiteral("qaflLastEditedToggle"));
            // One line: the disclosure, then the History link (added below).
            auto* tsRow = new QHBoxLayout();
            tsRow->setObjectName(QStringLiteral("qaflTimestampsRow"));
            tsRow->setContentsMargins(0, 0, 0, 0);
            tsRow->setSpacing(Metrics::s(Metrics::Space2));
            tsRow->addWidget(m_lastEditedToggle, 0, Qt::AlignVCenter);
            tsRow->addStretch(1);
            tsLayout->addLayout(tsRow);

            m_timestampsDetails = new QWidget(m_timestampsBlock);
            m_timestampsDetails->setObjectName(QStringLiteral("qaflTimestampsDetails"));
            m_timestampsGrid = new QGridLayout(m_timestampsDetails);
            m_timestampsGrid->setContentsMargins(Metrics::s(20), 0, 0, 0);
            m_timestampsGrid->setHorizontalSpacing(12);
            m_timestampsGrid->setVerticalSpacing(4);
            m_timestampsGrid->setColumnStretch(1, 1);
            m_createdTitleLabel = new QLabel(m_timestampsDetails);
            m_createdTitleLabel->setObjectName(QStringLiteral("qaflCreatedTitleLabel"));
            m_createdTitleLabel->setTextFormat(Qt::PlainText);
            Type::apply(m_createdTitleLabel, Type::fieldLabel);
            setColor(m_createdTitleLabel, &Tokens::textSecondary, {QPalette::WindowText});
            m_createdValueLabel = new QLabel(m_timestampsDetails);
            m_createdValueLabel->setObjectName(QStringLiteral("qaflCreatedLabel"));
            m_createdValueLabel->setTextFormat(Qt::PlainText);
            Type::apply(m_createdValueLabel, Type::metaText);
            setColor(m_createdValueLabel, &Tokens::textSecondary, {QPalette::WindowText});
            m_modifiedTitleLabel = new QLabel(m_timestampsDetails);
            m_modifiedTitleLabel->setObjectName(QStringLiteral("qaflModifiedTitleLabel"));
            m_modifiedTitleLabel->setTextFormat(Qt::PlainText);
            Type::apply(m_modifiedTitleLabel, Type::fieldLabel);
            setColor(m_modifiedTitleLabel, &Tokens::textSecondary, {QPalette::WindowText});
            m_modifiedValueLabel = new QLabel(m_timestampsDetails);
            m_modifiedValueLabel->setObjectName(QStringLiteral("qaflModifiedLabel"));
            m_modifiedValueLabel->setTextFormat(Qt::PlainText);
            Type::apply(m_modifiedValueLabel, Type::metaText);
            setColor(m_modifiedValueLabel, &Tokens::textSecondary, {QPalette::WindowText});
            m_timestampsGrid->addWidget(m_createdTitleLabel, 0, 0);
            m_timestampsGrid->addWidget(m_createdValueLabel, 0, 1);
            m_timestampsGrid->addWidget(m_modifiedTitleLabel, 1, 0);
            m_timestampsGrid->addWidget(m_modifiedValueLabel, 1, 1);
            m_timestampsDetails->hide();
            tsLayout->addWidget(m_timestampsDetails);
            connect(m_lastEditedToggle, &QToolButton::toggled, this, [this](bool expanded) {
                m_timestampsDetails->setVisible(expanded);
                refreshTimestamps();
            });
            m_cardsBody->addWidget(m_timestampsBlock);

            // Collapsible Attachments card (clean rows + Save as… + Add file).
            m_attachmentsCard = new CollapsibleCard("qaflAttachmentsCard",
                                                    QStringLiteral("paperclip"),
                                                    EntryPreviewWidget::tr("Attachments"),
                                                    m_cardsContainer,
                                                    true);
            m_attachmentsBlock = new QWidget(m_attachmentsCard);
            m_attachmentsBlock->setObjectName(QStringLiteral("qaflAttachmentsBlock"));
            m_attachmentsLayout = new QVBoxLayout(m_attachmentsBlock);
            m_attachmentsLayout->setContentsMargins(0, 0, 0, 0);
            m_attachmentsLayout->setSpacing(Metrics::s(6));
            m_attachmentsRowsHost = new QWidget(m_attachmentsBlock);
            m_attachmentsRowsLayout = new QVBoxLayout(m_attachmentsRowsHost);
            m_attachmentsRowsLayout->setContentsMargins(0, 0, 0, 0);
            m_attachmentsRowsLayout->setSpacing(Metrics::s(6));
            m_attachmentsLayout->addWidget(m_attachmentsRowsHost);
            m_addAttachmentBtn = new QPushButton(EntryPreviewWidget::tr("+ Add file"), m_attachmentsCard);
            m_addAttachmentBtn->setObjectName(QStringLiteral("qaflAddAttachmentButton"));
            m_addAttachmentBtn->setProperty("qaflSecondaryButton", true);
            m_addAttachmentBtn->setAutoDefault(false);
            m_addAttachmentBtn->setFixedHeight(Metrics::buttonHeightSmall());
            Type::apply(m_addAttachmentBtn, Type::captionStrong);
            connect(m_addAttachmentBtn, &QPushButton::clicked, this, [this] {
                if (auto* database = databaseWidget(m_preview); database && m_entry && canEditEntry(m_preview, m_entry)) {
                    Edit::openFullEditor(database, EditEntryWidget::Page::Advanced);
                }
            });
            m_addAttachmentBtn->hide();
            m_attachmentsCard->bodyLayout()->addWidget(m_attachmentsBlock);
            m_attachmentsCard->hide();
            m_cardsBody->addWidget(m_attachmentsCard);

            // Collapsible Item History card (inline timeline + Restore this version).
            m_historyCard = new CollapsibleCard("qaflHistoryCard",
                                                QStringLiteral("view-history"),
                                                EntryPreviewWidget::tr("Item history"),
                                                m_cardsContainer,
                                                false);
            m_historyListHost = new QWidget(m_historyCard);
            m_historyListLayout = new QVBoxLayout(m_historyListHost);
            m_historyListLayout->setContentsMargins(0, 0, 0, 0);
            m_historyListLayout->setSpacing(Metrics::s(Metrics::Space2));
            m_historyCard->bodyLayout()->addWidget(m_historyListHost);
            m_historyCard->hide();

            // Collapsible Advanced Item Properties card (collapsed by default unless unhandled custom fields exist).
            m_advancedCard = new CollapsibleCard("qaflAdvancedCard",
                                                 QStringLiteral("hammer-wrench"),
                                                 EntryPreviewWidget::tr("Advanced item properties"),
                                                 m_cardsContainer,
                                                 false);
            m_attributesBlock = new QWidget(m_advancedCard);
            m_attributesBlock->setObjectName(QStringLiteral("qaflAttributesBlock"));
            m_attributesLayout = new QVBoxLayout(m_attributesBlock);
            m_attributesLayout->setContentsMargins(0, 0, 0, 0);
            m_attributesLayout->setSpacing(Metrics::s(Metrics::Space1));
            m_attributesBlock->hide();
            m_advancedCard->bodyLayout()->addWidget(m_attributesBlock);

            m_autotypeBlock = new QWidget(m_advancedCard);
            m_autotypeBlock->setObjectName(QStringLiteral("qaflAutotypeBlock"));
            m_autotypeLayout = new QVBoxLayout(m_autotypeBlock);
            m_autotypeLayout->setContentsMargins(0, Metrics::s(Metrics::Space1), 0, 0);
            m_autotypeLayout->setSpacing(Metrics::s(Metrics::Space1));
            m_autotypeBlock->hide();
            m_advancedCard->bodyLayout()->addWidget(m_autotypeBlock);

            auto* advancedActionsRow = new QHBoxLayout;
            advancedActionsRow->setContentsMargins(0, Metrics::s(Metrics::Space1), 0, 0);
            advancedActionsRow->setSpacing(Metrics::s(Metrics::Space2));
            m_changeLogoBtn = new QPushButton(EntryPreviewWidget::tr("Change logo…"), m_advancedCard);
            m_changeLogoBtn->setObjectName(QStringLiteral("qaflChangeLogoButton"));
            m_changeLogoBtn->setProperty("qaflSecondaryButton", true);
            m_changeLogoBtn->setAutoDefault(false);
            m_changeLogoBtn->setFixedHeight(Metrics::buttonHeightSmall());
            Type::apply(m_changeLogoBtn, Type::captionStrong);
            connect(m_changeLogoBtn, &QPushButton::clicked, this, [this] {
                if (auto* database = databaseWidget(m_preview); database && m_entry && canEditEntry(m_preview, m_entry)) {
                    Edit::openFullEditor(database, EditEntryWidget::Page::Icon);
                }
            });
            m_openClassicBtn = new QPushButton(EntryPreviewWidget::tr("Open in classic editor"), m_advancedCard);
            m_openClassicBtn->setObjectName(QStringLiteral("qaflOpenClassicEditorButton"));
            m_openClassicBtn->setProperty("qaflSecondaryButton", true);
            m_openClassicBtn->setAutoDefault(false);
            m_openClassicBtn->setFixedHeight(Metrics::buttonHeightSmall());
            Type::apply(m_openClassicBtn, Type::captionStrong);
            connect(m_openClassicBtn, &QPushButton::clicked, this, [this] {
                if (auto* database = databaseWidget(m_preview); database && m_entry && canEditEntry(m_preview, m_entry)) {
                    Edit::openFullEditor(database, EditEntryWidget::Page::Main);
                }
            });
            advancedActionsRow->addWidget(m_changeLogoBtn, 0);
            advancedActionsRow->addWidget(m_openClassicBtn, 0);
            advancedActionsRow->addStretch(1);
            m_advancedCard->bodyLayout()->addLayout(advancedActionsRow);
            m_advancedCard->hide();

            // Footer line: "Edited <relative time>" plus a History link.
            m_editedHost = new QWidget(m_cardsContainer);
            m_editedHost->setObjectName(QStringLiteral("qaflEditedHost"));
            auto* editedLayout = new QHBoxLayout(m_editedHost);
            editedLayout->setContentsMargins(
                Metrics::s(Metrics::Space1), Metrics::s(Metrics::Space6), Metrics::s(Metrics::Space1), 0);
            editedLayout->setSpacing(Metrics::s(Metrics::Space2));
            m_footerMetaLabel = new QLabel(m_editedHost);
            m_footerMetaLabel->setObjectName(QStringLiteral("qaflFooterMeta"));
            m_footerMetaLabel->setTextFormat(Qt::PlainText);
            Type::apply(m_footerMetaLabel, Type::caption);
            setColor(m_footerMetaLabel, &Tokens::textSecondary, {QPalette::WindowText});
            editedLayout->addWidget(m_footerMetaLabel, 0, Qt::AlignVCenter);
            m_historyLinkBtn = new QPushButton(EntryPreviewWidget::tr("History"), m_editedHost);
            m_historyLinkBtn->setObjectName(QStringLiteral("qaflHistoryLink"));
            m_historyLinkBtn->setProperty("qaflLinkButton", true);
            m_historyLinkBtn->setAutoDefault(false);
            m_historyLinkBtn->setCursor(Qt::PointingHandCursor);
            Type::apply(m_historyLinkBtn, Type::caption);
            connect(m_historyLinkBtn, &QPushButton::clicked, this, [this] {
                if (auto* database = databaseWidget(m_preview);
                    database && m_entry && canEditEntries(database) && !m_entry->historyItems().isEmpty()) {
                    Edit::openFullEditor(database, EditEntryWidget::Page::History);
                }
            });
            // The History link sits on the "Last edited" line so the date is shown once.
            if (auto* row = m_timestampsBlock->findChild<QHBoxLayout*>(QStringLiteral("qaflTimestampsRow"))) {
                row->insertWidget(1, m_historyLinkBtn, 0, Qt::AlignVCenter);
            } else {
                editedLayout->addWidget(m_historyLinkBtn, 0, Qt::AlignVCenter);
            }
            editedLayout->addStretch(1);
            m_cardsBody->addWidget(m_editedHost);

            m_moreAttachAction = new QAction(icons()->icon(QStringLiteral("paperclip")),
                                             EntryPreviewWidget::tr("Attach a file"),
                                             this);
            m_moreAttachAction->setObjectName(QStringLiteral("qaflMoreAttachFile"));
            connect(m_moreAttachAction, &QAction::triggered, this, [this] {
                if (auto* database = databaseWidget(m_preview); database && m_entry && canEditEntry(m_preview, m_entry)) {
                    Edit::openFullEditor(database, EditEntryWidget::Page::Advanced);
                }
            });
            m_moreAutoTypeAction = new QAction(icons()->icon(QStringLiteral("auto-type")),
                                               EntryPreviewWidget::tr("Auto-Type"),
                                               this);
            m_moreAutoTypeAction->setObjectName(QStringLiteral("qaflMoreAutoType"));
            connect(m_moreAutoTypeAction, &QAction::triggered, this, [this] {
                if (auto* database = databaseWidget(m_preview); database && m_entry && canEditEntry(m_preview, m_entry)) {
                    Edit::openFullEditor(database, EditEntryWidget::Page::AutoType);
                }
            });
            m_moreAdvancedAction = new QAction(icons()->icon(QStringLiteral("hammer-wrench")),
                                               EntryPreviewWidget::tr("Advanced item properties"),
                                               this);
            m_moreAdvancedAction->setObjectName(QStringLiteral("qaflMoreAdvancedProperties"));
            connect(m_moreAdvancedAction, &QAction::triggered, this, [this] {
                if (auto* database = databaseWidget(m_preview); database && m_entry && canEditEntry(m_preview, m_entry)) {
                    Edit::openFullEditor(database, EditEntryWidget::Page::Advanced);
                }
            });
            m_moreLargeTypeAction = new QAction(icons()->icon(QStringLiteral("monitor")),
                                                EntryPreviewWidget::tr("Show in large type"),
                                                this);
            m_moreLargeTypeAction->setObjectName(QStringLiteral("qaflMoreLargeType"));
            connect(m_moreLargeTypeAction, &QAction::triggered, this, [this] { showPasswordLargeType(); });

            connect(qApp, &QApplication::focusChanged, this, [this](QWidget*, QWidget*) { syncNotesCopyVisibility(); });

            for (auto* btn : {m_ui->togglePasswordButton, m_largeTypePassword, m_copyPassword, m_copyUsername, m_copyUrl}) {
                if (btn) {
                    Type::apply(btn, Type::metaText);
                }
            }

            // Keyboard-first detail navigation (c=copy password, r=reveal, l=large type, e=edit).
            m_cardsContainer->installEventFilter(this);

            const auto refreshDetailMetrics = [this] {
                const int rowH = Metrics::detailFieldMinHeight();
                for (auto* row : {m_usernameRow, m_passwordRow, m_websiteBlock, m_totpRow, m_noTotpRow, m_noPasswordRow, m_passkeyRow}) {
                    if (row) {
                        row->setMinimumHeight(rowH);
                    }
                }
                updatePasswordActionChips();
            };
            connect(&Settings::changes(), &Settings::Changes::uiZoomChanged, this, refreshDetailMetrics);
            connect(&Settings::changes(), &Settings::Changes::densityChanged, this, refreshDetailMetrics);

            m_cardsBody->addStretch(1);
            m_cardsContainer->hide();

            connect(ui->entryNotesTextEdit, &QTextEdit::textChanged, this, &PreviewCard::updateEntryNotesHeight);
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
            m_attributesTable = ui->entryAttributesTable;
            if (auto* attrModel = ui->entryAttributesTable->model()) {
                const auto syncRows = [this] { syncAttributesDeduplication(); };
                connect(attrModel, &QAbstractItemModel::modelReset, this, syncRows, Qt::QueuedConnection);
                connect(attrModel, &QAbstractItemModel::rowsInserted, this, syncRows, Qt::QueuedConnection);
                connect(attrModel, &QAbstractItemModel::rowsRemoved, this, syncRows, Qt::QueuedConnection);
                connect(attrModel, &QAbstractItemModel::dataChanged, this, syncRows, Qt::QueuedConnection);
            }
            preview->installEventFilter(this);
            installThemeRefresh(preview, [this] {
                applyColors();
                if (isActive()) {
                    refreshStaticIcons();
                    if (m_entry && m_ui->togglePasswordButton->isChecked()) {
                        QMetaObject::invokeMethod(m_preview, "setPasswordVisible", Q_ARG(bool, true));
                    }
                }
                m_preview->update();
            });
            refreshStaticText();
            refreshStaticIcons();
        }
    } // namespace detail
} // namespace Qafl::Layout
