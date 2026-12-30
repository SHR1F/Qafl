/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "gui/qafl/entry/QaflEditCard_p.h"
#include "gui/styles/qafl/QaflMetrics.h"

#include "gui/styles/qafl/QaflIcons.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/qafl/shell/QaflLayout.h"
#include "gui/qafl/home/QaflNewItem.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflSmallWindow.h"
#include "gui/styles/qafl/QaflType.h"
#include "gui/qafl/entry/QaflTypeCards.h"
#include "gui/qafl/safety/QaflWatchtower.h"
#include "core/Config.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/EntryAttachments.h"
#include "core/Totp.h"
#include "gui/DatabaseWidget.h"
#include "gui/Icons.h"

#include <QAbstractItemView>
#include <QAccessible>
#include <QApplication>
#include <QComboBox>
#include <QCompleter>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QScopedValueRollback>
#include <QStackedWidget>
#include <QTextEdit>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

namespace Qafl::Edit::detail
{
    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::Edit::Card)
        };
    }

    /// Creates the in-place entry editor for one entry, with its sections, validation and save/discard handling.
    Card::Card(DatabaseWidget* database,
               QWidget* host,
               Entry* entry,
               std::function<void()> openFullEditor,
               bool create,
               std::function<void(bool)> finishCreate)
        : QWidget(host)
        , m_database(database)
        , m_entry(entry)
        , m_group(entry && entry->group() ? entry->group() : database->currentGroup())
        , m_openFullEditor(std::move(openFullEditor))
        , m_finishCreate(std::move(finishCreate))
        , m_create(create)
        , m_originalTags(Layout::previewTags(entry))
        , m_templateFields(TypeCards::handledCustomAttributes(entry))
    {
        setObjectName("qaflEditCard");
        setAccessibleName(m_create ? tr("New item") : tr("Edit item"));
        m_originalAttributes.copyDataFrom(entry->attributes());

        const auto& detectedType = NewItem::detectType(entry);
        const auto typeId = QLatin1String(detectedType.id);
        const bool isLogin = (typeId == QLatin1String("login"));
        const bool isCard = (typeId == QLatin1String("card"));
        const bool isNote = (typeId == QLatin1String("secure-note"));
        const bool isWifi = (typeId == QLatin1String("wifi"));
        const bool isApiKey = (typeId == QLatin1String("api-key"));
        const bool showUrlField = isLogin || isApiKey || (!m_create && !original(EntryAttributes::URLKey).isEmpty());
        const bool showUsernameField = isLogin || (!m_create && !original(EntryAttributes::UserNameKey).isEmpty());
        const bool showPasswordField = isLogin || isWifi || isApiKey || (!m_create && !original(EntryAttributes::PasswordKey).isEmpty());

        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(0);

        m_scroll = new QScrollArea(this);
        m_scroll->setFrameShape(QFrame::NoFrame);
        m_scroll->setWidgetResizable(true);
        m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_scroll->setFocusPolicy(Qt::NoFocus);
        m_scroll->setProperty("qaflOnSurface", true);
        m_scroll->viewport()->setAutoFillBackground(false);
        layout->addWidget(m_scroll, 1);

        m_bodyWidget = new QWidget(m_scroll);
        m_bodyWidget->setAutoFillBackground(true);
        m_scroll->setWidget(m_bodyWidget);
        m_body = new QVBoxLayout(m_bodyWidget);
        m_body->setSpacing(Metrics::s(Metrics::Space4));

        if (m_create) {
            // An item that does not exist yet has no picture or name to know it by.
            auto* heading = new QLabel(tr("New %1").arg(NewItem::typeName(detectedType)), m_bodyWidget);
            heading->setObjectName(QStringLiteral("qaflEditHeading"));
            heading->setTextFormat(Qt::PlainText);
            heading->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
            Type::apply(heading, Type::sectionHeading);
            m_body->addWidget(heading);
        }

        // The picture and the name.
        m_picture = new PictureButton(m_bodyWidget);
        m_picture->setObjectName(QStringLiteral("qaflEditPicture"));
        m_picture->setAccessibleName(tr("Change picture"));
        m_picture->setToolTip(tr("Change picture"));
        connect(m_picture, &QAbstractButton::clicked, this, &Card::openPicture);
        const QString titleLabel = isCard ? tr("Card name") : (isWifi ? tr("Wi-Fi name") : tr("Title"));
        m_title = line(titleLabel, "qaflEditTitle", original(EntryAttributes::TitleKey));
        Type::apply(m_title, Type::bodyStrong);
        auto* head = new QHBoxLayout;
        head->setContentsMargins(0, 0, 0, 0);
        head->setSpacing(Metrics::s(18));
        head->addWidget(m_picture, 0, Qt::AlignVCenter);
        auto* name = field(titleLabel, m_title, rowFor(m_title, EntryAttributes::TitleKey, titleLabel));
        head->addLayout(name, 1);
        m_body->addLayout(head);

        // A card's number or a network's name is the item itself, so it comes first. What a person added to an
        // item is rarer and waits under its row.
        m_attributesHost = new QWidget(m_bodyWidget);
        m_attributes = new QVBoxLayout(m_attributesHost);
        m_attributes->setContentsMargins(0, 0, 0, 0);
        m_attributes->setSpacing(Metrics::s(Metrics::Space4));
        m_attributesHost->hide();
        m_body->addWidget(m_attributesHost);

        // Every field exists for every type, so nothing an item holds can get lost; only the ones that mean
        // something for this type show.
        m_usernameFieldHost = new QWidget(m_bodyWidget);
        auto* usernameHostLayout = new QVBoxLayout(m_usernameFieldHost);
        usernameHostLayout->setContentsMargins(0, 0, 0, 0);
        m_username = line(tr("Username"), "qaflEditUsername", original(EntryAttributes::UserNameKey), true, m_usernameFieldHost);
        if (config()->get(Config::AutocompleteSuggestions).toBool()) {
            auto* known = new QCompleter(database->database()->commonUsernames(), m_username);
            known->setCaseSensitivity(Qt::CaseInsensitive);
            known->setCompletionMode(QCompleter::PopupCompletion);
            m_username->setCompleter(known);
        }
        usernameHostLayout->addLayout(field(tr("Username"), m_username, rowFor(m_username, EntryAttributes::UserNameKey, tr("Username"))));
        m_usernameFieldHost->setVisible(showUsernameField);
        m_body->addWidget(m_usernameFieldHost);

        buildPasswordField(isWifi ? tr("Passphrase") : (isApiKey ? tr("Secret / Token") : tr("Password")));
        m_passwordFieldHost->setVisible(showPasswordField);

        const QString websiteLabel = isApiKey ? tr("Endpoint URL") : tr("Website");
        m_websiteFieldHost = new QWidget(m_bodyWidget);
        auto* websiteHostLayout = new QVBoxLayout(m_websiteFieldHost);
        websiteHostLayout->setContentsMargins(0, 0, 0, 0);
        websiteHostLayout->setSpacing(Metrics::s(6));
        m_url = line(websiteLabel, "qaflEditWebsite", original(EntryAttributes::URLKey), true, m_websiteFieldHost);
        auto* another = new GhostButton(m_url, [] {
            return icons()->icon(QStringLiteral("entry-new"), true, QColor(current().textSecondary));
        });
        another->setObjectName(QStringLiteral("qaflEditAddWebsite"));
        another->setAccessibleName(tr("Add another website"));
        another->setToolTip(tr("Add another website"));
        InlineButtons::of(m_url)->add(another);
        connect(another, &QToolButton::clicked, this, [this] {
            addWebsiteLine({}, {});
            m_websites.constLast().edit->setFocus(Qt::OtherFocusReason);
        });
        websiteHostLayout->addLayout(field(websiteLabel, m_url, rowFor(m_url, EntryAttributes::URLKey, websiteLabel)));
        m_websiteLines = new QVBoxLayout;
        m_websiteLines->setContentsMargins(0, 0, 0, 0);
        m_websiteLines->setSpacing(Metrics::s(6));
        websiteHostLayout->addLayout(m_websiteLines);
        m_websiteFieldHost->setVisible(showUrlField);
        m_body->addWidget(m_websiteFieldHost);

        m_autoTitle = isLogin && !m_originalAttributes.isProtected(EntryAttributes::TitleKey)
                      && original(EntryAttributes::TitleKey).trimmed().isEmpty();
        connect(m_title, &QLineEdit::textEdited, this, [this] { m_autoTitle = false; });
        connect(m_title, &QLineEdit::textChanged, this, &Card::refreshPicture);
        connect(m_url, &QLineEdit::textChanged, this, [this](const QString& text) {
            if (m_autoTitle) {
                m_title->setText(suggestTitleFromUrl(text));
            }
            updateSiteHint();
            refreshPicture();
        });

        addNotes(isNote ? Metrics::s(120) : Metrics::s(54));

        m_folds = new RowList(m_bodyWidget);
        m_folds->setObjectName(QStringLiteral("qaflEditFolds"));
        m_body->addWidget(m_folds);
        m_codeFold = addFold("qaflEditCode", QStringLiteral("totp"), tr("One-time code"));
        addTotpSection(m_codeFold.layout);
        if (isLogin) {
            addRecoverySection(m_codeFold.layout);
        }
        addPlaceFold();
        addExtrasFold();
        addFillingFold();

        const auto recoveryKey = QString::fromLatin1(Watchtower::RecoveryCodesAttribute);
        for (const auto& key : Layout::visibleCustomAttributes(&m_originalAttributes)) {
            // The one-time code, recovery codes and other websites have places of their own.
            if (isTotpKey(key) || (isLogin && key == recoveryKey)) {
                continue;
            }
            if (showUrlField && key.startsWith(EntryAttributes::AdditionalUrlAttribute)) {
                addWebsiteLine(key, m_originalAttributes.value(key));
                continue;
            }
            addAttribute(key,
                         m_originalAttributes.value(key),
                         m_originalAttributes.isProtected(key),
                         false,
                         isWifi && key == QLatin1String("Security type"));
        }
        // Backfill standard template fields for legacy typed entries missing them.
        if (isCard) {
            for (const char* k : {"Cardholder name", "Card number", "Expiry date", "Security code", "PIN"}) {
                const auto keyStr = QString::fromLatin1(k);
                if (!m_originalAttributes.contains(keyStr)) {
                    const bool protect = (keyStr == QLatin1String("Card number")
                                          || keyStr == QLatin1String("Security code")
                                          || keyStr == QLatin1String("PIN"));
                    addAttribute(keyStr, {}, protect, false, false);
                }
            }
        } else if (isWifi) {
            for (const char* k : {"Network name", "Security type"}) {
                const auto keyStr = QString::fromLatin1(k);
                if (!m_originalAttributes.contains(keyStr)) {
                    addAttribute(keyStr, {}, false, false, keyStr == QLatin1String("Security type"));
                }
            }
        }
        m_codeFold.row->setVisible(isLogin || hasTotpConfigured());
        m_fillingFold.row->setVisible(showUsernameField || showPasswordField);

        // History, colours and an SSH key keep their page.
        auto* more = new ListRow(m_folds);
        more->setObjectName(QStringLiteral("qaflEditMore"));
        more->setGlyph(QStringLiteral("view-history"));
        more->setWords(tr("History, colors, SSH key"), tr("On a page of their own"));
        more->setEnd(ListRow::End::Arrow);
        connect(more, &QAbstractButton::clicked, this, &Card::openFull);
        m_folds->addRow(more);
        m_body->addStretch(1);

        buildBar(layout);
        m_iconUuid = entry->iconUuid();
        m_iconNumber = entry->iconNumber();
        m_rareBefore = rare();
        m_ready = true;
        refreshFolds();
        refreshPicture();
        fitPage();

        applyColors();
        installThemeRefresh(this, [this] {
            applyColors();
            updateStrength();
            refreshPicture();
        });
        connect(database, &DatabaseWidget::databaseLockRequested, this, &Card::closePopups);
        connect(database, &QObject::destroyed, this, [this, database] {
            m_retired = true;
            disconnect(database, nullptr, this, nullptr);
            qApp->removeEventFilter(this);
        });
        connect(database, &QStackedWidget::currentChanged, this, [this] {
            if (!m_retired && m_database && !m_database->isEntryViewActive()) {
                retire();
            }
        });
        connect(entry, &QObject::destroyed, this, [this] {
            m_createFinished = true;
            // The app closes with a new item open: the vault's page is going too, and has nothing to show again.
            if (m_database && !m_database->database()) {
                m_database = nullptr;
            }
            retire();
        });
        qApp->installEventFilter(this);
        rebuildTabOrder();
    }

    // The password, its two buttons, and under it how strong it is and whether the site would take it.
    void Card::buildPasswordField(const QString& label)
    {
        m_passwordFieldHost = new QWidget(m_bodyWidget);
        auto* passwordHostLayout = new QVBoxLayout(m_passwordFieldHost);
        passwordHostLayout->setContentsMargins(0, 0, 0, 0);
        auto* passwordGroup = new QVBoxLayout;
        passwordGroup->setContentsMargins(0, 0, 0, 0);
        passwordGroup->setSpacing(Metrics::s(6));
        m_password = line(label, "qaflEditPassword", m_entry->password(), true, m_passwordFieldHost);
        Type::apply(m_password, Type::fieldValueMono);
        addInlineReveal(
            m_password,
            "qaflEditPasswordReveal",
            [] { return tr("Show password"); },
            [] { return tr("Hide password"); });
        auto* generate = new GhostButton(m_password, [] {
            return icons()->icon(QStringLiteral("password-generator"), true, QColor(current().textSecondary));
        });
        generate->setObjectName(QStringLiteral("qaflEditGenerate"));
        generate->setAccessibleName(tr("Generate password"));
        generate->setToolTip(tr("Generate password"));
        InlineButtons::of(m_password)->add(generate);
        connect(generate, &QToolButton::clicked, this, &Card::openGenerator);
        passwordGroup->addWidget(m_password);

        auto* strengthRow = new QHBoxLayout;
        strengthRow->setContentsMargins(0, 0, 0, 0);
        strengthRow->setSpacing(Metrics::s(Metrics::Space2));
        m_strength = new StrengthBar(m_passwordFieldHost);
        m_strength->setAccessibleName(tr("Password strength"));
        m_strengthLabel = new QLabel(m_passwordFieldHost);
        m_strengthLabel->setObjectName(QStringLiteral("qaflEditStrengthLabel"));
        m_strengthLabel->setTextFormat(Qt::PlainText);
        Type::apply(m_strengthLabel, Type::caption);
        strengthRow->addWidget(m_strength, 1, Qt::AlignVCenter);
        strengthRow->addWidget(m_strengthLabel, 0, Qt::AlignVCenter);
        passwordGroup->addLayout(strengthRow);
        m_siteHint = new QLabel(m_passwordFieldHost);
        m_siteHint->setObjectName(QStringLiteral("qaflPasswordSiteHint"));
        m_siteHint->setTextFormat(Qt::PlainText);
        m_siteHint->setWordWrap(true);
        Type::apply(m_siteHint, Type::caption);
        m_siteHint->hide();
        passwordGroup->addWidget(m_siteHint);
        passwordHostLayout->addLayout(field(label, m_password, passwordGroup));
        m_body->addWidget(m_passwordFieldHost);

        m_strengthTimer.setSingleShot(true);
        m_strengthTimer.setInterval(90);
        connect(&m_strengthTimer, &QTimer::timeout, this, &Card::updateStrength);
        connect(m_password, &QLineEdit::textEdited, this, [this](const QString& text) {
            m_typingStrengthDebounce = true;
            if (text.isEmpty()) {
                m_strengthTimer.stop();
                updateStrength();
            } else {
                m_strengthTimer.start();
            }
        });
        connect(m_password, &QLineEdit::textChanged, this, [this] {
            if (m_typingStrengthDebounce) {
                m_typingStrengthDebounce = false;
                return;
            }
            m_strengthTimer.stop();
            updateStrength();
        });
        updateStrength();
    }

    // Save and Cancel stay in view under the page, with what is wrong right above them.
    void Card::buildBar(QVBoxLayout* page)
    {
        m_bar = new QWidget(this);
        m_bar->setObjectName(QStringLiteral("qaflEditingBar"));
        m_bar->setAutoFillBackground(true);
        auto* lines = new QVBoxLayout(m_bar);
        lines->setSpacing(Metrics::s(Metrics::Space2));
        m_problem = new QLabel(m_bar);
        m_problem->setObjectName(QStringLiteral("qaflEditProblem"));
        m_problem->setTextFormat(Qt::PlainText);
        m_problem->setWordWrap(true);
        Type::apply(m_problem, Type::captionStrong);
        m_problem->hide();
        lines->addWidget(m_problem);

        auto* buttons = new QHBoxLayout;
        buttons->setContentsMargins(0, 0, 0, 0);
        buttons->setSpacing(Metrics::s(Metrics::Space2));
        const auto saveShortcut = QKeySequence(QKeySequence::Save).toString(QKeySequence::NativeText);
        auto* save = button(tr("Save"), "qaflEditSave", m_bar);
        save->setProperty("qaflSecondaryButton", {});
        save->setProperty("qaflPrimaryButton", true);
        save->setToolTip(tr("Save (%1)").arg(saveShortcut));
        auto* cancel = button(tr("Cancel"), "qaflEditCancel", m_bar);
        buttons->addWidget(save);
        buttons->addWidget(cancel);
        buttons->addStretch(1);
        auto* keys = new QLabel(isolateLtr(saveShortcut), m_bar);
        keys->setObjectName(QStringLiteral("qaflEditKeys"));
        keys->setProperty("qaflEditFieldLabel", true);
        keys->setAccessibleName({});
        Type::apply(keys, Type::caption);
        buttons->addWidget(keys);
        lines->addLayout(buttons);
        page->addWidget(m_bar);
        connect(cancel, &QPushButton::clicked, this, &Card::allowLeaving);
        connect(save, &QPushButton::clicked, this, [this] { saveAndClose(); });
        // A line above the buttons says that the page goes on under them.
        connect(m_scroll->verticalScrollBar(), &QScrollBar::valueChanged, m_bar, qOverload<>(&QWidget::update));
        connect(m_scroll->verticalScrollBar(), &QScrollBar::rangeChanged, m_bar, qOverload<>(&QWidget::update));
        m_bar->installEventFilter(this);
    }

    // The same measure as the item's own page, so its name does not jump when editing starts.
    void Card::fitPage()
    {
        constexpr int PageWidth = 680;
        constexpr int NarrowPage = 460;
        const bool narrow = width() < Metrics::s(NarrowPage);
        const int side = Metrics::s(narrow ? 20 : 30);
        const int bar = m_scroll->verticalScrollBar()->isVisible() ? m_scroll->verticalScrollBar()->width() : 0;
        const int rest = qMax(0, width() - bar - Metrics::s(PageWidth) - 2 * side);
        const QMargins body = isRightToLeft() ? QMargins(side + rest, Metrics::s(narrow ? 20 : 26), side, Metrics::s(24))
                                              : QMargins(side, Metrics::s(narrow ? 20 : 26), side + rest, Metrics::s(24));
        if (m_body->contentsMargins() != body) {
            m_body->setContentsMargins(body);
        }
        const QMargins under = isRightToLeft() ? QMargins(side + bar + rest, Metrics::s(14), side, Metrics::s(14))
                                               : QMargins(side, Metrics::s(14), side + bar + rest, Metrics::s(14));
        if (m_bar->layout()->contentsMargins() != under) {
            m_bar->layout()->setContentsMargins(under);
        }
        m_picture->setVisible(!narrow);
    }

    void Card::resizeEvent(QResizeEvent* event)
    {
        QWidget::resizeEvent(event);
        fitPage();
    }

    void Card::showProblem(const QString& text)
    {
        m_problem->setText(text);
        m_problem->setVisible(!text.isEmpty());
        if (!text.isEmpty()) {
            QAccessibleEvent told(m_problem, QAccessible::Alert);
            QAccessible::updateAccessibility(&told);
        }
    }

    void Card::openFull()
    {
        auto open = m_openFullEditor;
        const auto vault = m_database;
        if (!m_entry) {
            return;
        }
        if (m_create) {
            if (!writeFormToEntry(false)) {
                return;
            }
            m_forwardingToFull = true;
            retire();
            const QScopedValueRollback forward(forwardingToFullEditor, vault);
            open();
        } else if (allowLeaving() && m_entry) {
            const QScopedValueRollback forward(forwardingToFullEditor, vault);
            open();
        }
    }

    Entry* Card::entry() const
    {
        return m_entry;
    }

    Group* Card::group() const
    {
        return m_group;
    }

    bool Card::isCreating() const
    {
        return m_create;
    }

    void Card::focusTitle()
    {
        m_title->setFocus(Qt::OtherFocusReason);
        m_title->end(false); // typing goes on where the name ends
    }

    QList<QWidget*> Card::focusOrder() const
    {
        QList<QWidget*> order;
        collectTabWidgets(layout(), order);
        return order;
    }

    bool Card::isModified() const
    {
        return m_entry && (m_title->text() != original(EntryAttributes::TitleKey)
                           || m_username->text() != original(EntryAttributes::UserNameKey)
                           || m_password->text() != original(EntryAttributes::PasswordKey)
                           || m_url->text() != original(EntryAttributes::URLKey) || notes() != originalNotes()
                           || recoveryCodesModified() || websitesChanged()
                           || m_tags->tags() != m_originalTags || attributesChanged() || rare() != m_rareBefore
                           || (m_attachments && *m_attachments != *m_entry->attachments()));
    }

    bool Card::allowLeaving()
    {
        if (m_prompt || m_committing || m_pickingAttachment) {
            return false;
        }
        if (!isModified()) {
            retire();
            return true;
        }

        const auto title = m_originalAttributes.isProtected(EntryAttributes::TitleKey) ? QString()
                           : m_create                                                 ? m_title->text().trimmed()
                                                      : original(EntryAttributes::TitleKey);
        const QPointer<Card> self(this);
        SmallWindow prompt(m_database,
                           m_create          ? tr("Keep the new item?")
                           : title.isEmpty() ? tr("Keep the changes to this item?")
                                             : tr("Keep the changes to %1?").arg(isolateBidi(title)),
                           SmallWindow::Width::Narrow);
        prompt.setObjectName(QStringLiteral("qaflEditUnsavedSheet"));
        prompt.addText(m_create ? tr("It is not saved yet.")
                                : tr("You changed: %1.").arg(changedNames().join(isRightToLeft() ? QStringLiteral("، ")
                                                                                                 : QStringLiteral(", "))));
        enum Answer
        {
            Keep = QDialog::Rejected,
            Save,
            Drop,
        };
        auto* save = prompt.addMainButton(tr("Save"));
        save->setObjectName(QStringLiteral("qaflEditUnsavedSave"));
        connect(save, &QPushButton::clicked, &prompt, [&prompt] { prompt.done(Save); });
        auto* drop = prompt.addButton(m_create ? tr("Drop it") : tr("Drop them"));
        drop->setObjectName(QStringLiteral("qaflEditUnsavedDiscard"));
        connect(drop, &QPushButton::clicked, &prompt, [&prompt] { prompt.done(Drop); });
        auto* keep = prompt.addWordButton(tr("Keep editing"));
        keep->setObjectName(QStringLiteral("qaflEditUnsavedCancel"));
        connect(keep, &QPushButton::clicked, &prompt, &QDialog::reject);
        prompt.closeWith(m_database);
        const QScopedValueRollback prompting(m_prompt, true);
        const int answer = prompt.exec();
        if (!self || m_retired) {
            return false;
        }
        if (answer == Save) {
            return saveAndClose();
        }
        if (answer == Drop) {
            retire();
            return true;
        }
        if (m_lastEditorFocus && !m_retired) {
            m_lastEditorFocus->setFocus(Qt::OtherFocusReason);
        }
        return false;
    }

    void Card::retire()
    {
        if (m_retired) {
            return;
        }
        m_retired = true;
        const bool finishCancel = m_create && !m_createFinished && !m_forwardingToFull;
        if (finishCancel) {
            m_createFinished = true;
        }
        auto finishCb = std::move(m_finishCreate);
        setObjectName({});
        for (auto* child : findChildren<QWidget*>()) {
            child->setObjectName({});
        }
        if (m_database) {
            m_database->setProperty(CardProperty, {});
        }
        qApp->removeEventFilter(this);
        hide();
        closePopups();
        for (auto* edit : findChildren<QLineEdit*>()) {
            edit->setEchoMode(QLineEdit::Password);
            edit->setText({});
        }
        for (auto* edit : findChildren<QTextEdit*>()) {
            edit->setPlainText({});
        }
        m_originalAttributes.clear();
        m_hiddenNotes.reset();
        m_hiddenRecovery.reset();
        m_totpDraft.reset();
        if (m_attachments) {
            m_attachments->clear();
        }
        m_tags->tags({});
        if (m_database) {
            Layout::showEntryEditor(m_database, nullptr);
        }
        deleteLater();
        if (finishCancel && finishCb) {
            finishCb(false);
        }
    }

    void Card::changeEvent(QEvent* event)
    {
        QWidget::changeEvent(event);
        if (event->type() == QEvent::StyleChange || event->type() == QEvent::ThemeChange) {
            applyColors();
            updateStrength();
        } else if (event->type() == QEvent::LayoutDirectionChange) {
            fitPage();
        }
    }

    bool Card::eventFilter(QObject* watched, QEvent* event)
    {
        if (watched == m_bar && event->type() == QEvent::Paint) {
            const auto* bar = m_scroll->verticalScrollBar();
            if (isActive() && bar->value() < bar->maximum()) {
                QPainter painter(m_bar);
                painter.fillRect(0, 0, m_bar->width(), 1, QColor(current().borderSubtle));
            }
            return false;
        }
        if (m_retired || !isVisible() || m_prompt) {
            return false;
        }
        auto* widget = qobject_cast<QWidget*>(watched);
        if (event->type() == QEvent::FocusIn && widget && isAncestorOf(widget) && widget->window() == window()) {
            m_lastEditorFocus = widget;
            if (m_scroll->isAncestorOf(widget)) {
                m_scroll->ensureWidgetVisible(widget);
            }
        }
        if (event->type() != QEvent::ShortcutOverride && event->type() != QEvent::KeyPress) {
            return false;
        }
        if (!widget || widget->window() != window() || QApplication::activeModalWidget()) {
            return false;
        }
        const auto* key = static_cast<QKeyEvent*>(event);
        const bool save = key->matches(QKeySequence::Save);
        if (auto* popup = QApplication::activePopupWidget()) {
            // Ctrl+S still saves while the tag suggestions are open; every other key belongs to the popup.
            if (!save || !qobject_cast<QAbstractItemView*>(popup)) {
                return false;
            }
            if (event->type() == QEvent::KeyPress) {
                popup->hide();
            }
        }
        const bool cancel = key->key() == Qt::Key_Escape && key->modifiers() == Qt::NoModifier;
        const bool next = (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter)
                          && isAncestorOf(widget) && qobject_cast<QLineEdit*>(widget);
        if (!(save || cancel || next)) {
            return false;
        }
        event->accept();
        if (event->type() == QEvent::KeyPress) {
            if (save) {
                saveAndClose();
            } else if (cancel) {
                allowLeaving();
            } else {
                focusNextField(widget);
            }
        }
        return true;
    }

    QString Card::original(const QString& key) const
    {
        return m_originalAttributes.value(key);
    }

    QPushButton* Card::button(const QString& text, const char* name, QWidget* parent)
    {
        auto* control = new QPushButton(text, parent);
        if (name) {
            control->setObjectName(QString::fromLatin1(name));
        }
        control->setAccessibleName(text);
        control->setProperty("qaflSecondaryButton", true);
        return control;
    }

    void Card::applyColors()
    {
        if (!isActive()) {
            m_bar->setPalette(QPalette());
            m_bodyWidget->setPalette(QPalette());
            for (auto* edit : m_bodyWidget->findChildren<QTextEdit*>()) {
                edit->setStyleSheet({});
            }
            return;
        }
        const auto colors = current();
        if (m_totpScanBtn) {
            m_totpScanBtn->setIcon(icons()->icon(QStringLiteral("qrcode"), true, QColor(colors.textSecondary)));
        }
        auto barPalette = m_bar->palette();
        barPalette.setColor(QPalette::Window, QColor(colors.bgSurface));
        barPalette.setColor(QPalette::WindowText, QColor(colors.textPrimary));
        m_bar->setPalette(barPalette);
        auto bodyPalette = m_bodyWidget->palette();
        bodyPalette.setColor(QPalette::Window, QColor(colors.bgSurface));
        m_bodyWidget->setPalette(bodyPalette);
        auto problemPalette = m_problem->palette();
        problemPalette.setColor(QPalette::All, QPalette::WindowText, QColor(colors.danger));
        m_problem->setPalette(problemPalette);
        for (auto* label : findChildren<QLabel*>()) {
            if (label->property("qaflEditFieldLabel").toBool()) {
                applySecondaryColor(label);
            }
        }
        const auto editStyle = textEditStyle();
        for (auto* edit : m_bodyWidget->findChildren<QTextEdit*>()) {
            edit->setStyleSheet(editStyle);
        }
    }

    QLineEdit* Card::line(const QString& label,
                          const char* name,
                          const QString& text,
                          bool ltr,
                          QWidget* parent)
    {
        auto* edit = new QLineEdit(parent ? parent : m_bodyWidget);
        edit->setObjectName(QString::fromLatin1(name));
        edit->setAccessibleName(label);
        edit->setText(text);
        edit->setCursorPosition(0);
        edit->setMinimumHeight(Metrics::s(36));
        if (ltr) {
            setLtrText(edit);
        }
        return edit;
    }

    QString Card::translatedFieldLabel(const QString& key)
    {
        if (key == QLatin1String("Cardholder name")) return tr("Cardholder name");
        if (key == QLatin1String("Card number")) return tr("Card number");
        if (key == QLatin1String("Expiry date")) return tr("Expiry date");
        if (key == QLatin1String("Security code")) return tr("Security code");
        if (key == QLatin1String("PIN")) return tr("PIN");
        if (key == QLatin1String("Network name")) return tr("Network name");
        if (key == QLatin1String("Security type")) return tr("Security type");
        if (key == QLatin1String("Key ID")) return tr("Key ID");
        if (key == QLatin1String("First name")) return tr("First name");
        if (key == QLatin1String("Last name")) return tr("Last name");
        if (key == QLatin1String("Email")) return tr("Email");
        if (key == QLatin1String("Phone")) return tr("Phone");
        if (key == QLatin1String("Address")) return tr("Address");
        if (key == QLatin1String("Date of birth")) return tr("Date of birth");
        if (key == QLatin1String("Account holder")) return tr("Account holder");
        if (key == QLatin1String("Account number")) return tr("Account number");
        if (key == QLatin1String("IBAN")) return tr("IBAN");
        if (key == QLatin1String("SWIFT/BIC")) return tr("SWIFT/BIC");
        if (key == QLatin1String("Full name")) return tr("Full name");
        if (key == QLatin1String("Passport number")) return tr("Passport number");
        if (key == QLatin1String("Country")) return tr("Country");
        if (key == QLatin1String("Issue date")) return tr("Issue date");
        if (key == QLatin1String("Hostname")) return tr("Hostname");
        if (key == QLatin1String("Port")) return tr("Port");
        if (key == QLatin1String("Licensed to")) return tr("Licensed to");
        if (key == QLatin1String("Licence key")) return tr("Licence key");
        if (key == QLatin1String("Version")) return tr("Version");
        return key;
    }

    QVBoxLayout* Card::field(const QString& text, QWidget* value, QLayout* row)
    {
        auto* layout = new QVBoxLayout;
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(Metrics::s(Metrics::Space1));
        auto* label = new QLabel(text, value->parentWidget());
        label->setProperty("qaflEditFieldLabel", true);
        label->setTextFormat(Qt::PlainText);
        label->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
        label->setBuddy(value);
        Type::apply(label, Type::captionStrong);
        applySecondaryColor(label);
        layout->addWidget(label);
        layout->addLayout(row);
        return layout;
    }

    QHBoxLayout* Card::rowFor(QLineEdit* edit, const QString& key, const QString& label)
    {
        auto* row = new QHBoxLayout;
        row->setContentsMargins(0, 0, 0, 0);
        row->addWidget(edit, 1);
        if (m_originalAttributes.isProtected(key)) {
            addInlineReveal(
                edit,
                nullptr,
                [label] { return tr("Show %1").arg(label); },
                [label] { return tr("Hide %1").arg(label); });
        }
        return row;
    }
} // namespace Qafl::Edit::detail
