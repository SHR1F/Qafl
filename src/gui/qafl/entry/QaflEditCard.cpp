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
#include "gui/styles/qafl/QaflType.h"
#include "gui/qafl/entry/QaflTypeCards.h"
#include "gui/qafl/safety/QaflWatchtower.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/Totp.h"
#include "gui/DatabaseWidget.h"
#include "gui/Icons.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QComboBox>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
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

        m_bar = new QWidget(this);
        m_bar->setObjectName("qaflEditingBar");
        auto* barLayout = new QHBoxLayout(m_bar);
        barLayout->setContentsMargins(Metrics::margins(16, 8));
        barLayout->setSpacing(Metrics::s(6));
        auto* heading = new QLabel(
            m_create ? tr("New %1").arg(NewItem::typeName(detectedType)) : tr("Edit item"),
            m_bar);
        Type::apply(heading, Type::sectionHeading);
        heading->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
        m_bar->setAutoFillBackground(true);
        barLayout->addWidget(heading, 1);
        auto* cancel = button(tr("Cancel"), "qaflEditCancel", m_bar);
        auto* save = button(tr("Save"), "qaflEditSave", m_bar);
        save->setProperty("qaflPrimaryButton", true);
        const auto saveShortcut = QKeySequence(QKeySequence::Save).toString(QKeySequence::NativeText);
        save->setToolTip(tr("Save (%1)").arg(saveShortcut));
        barLayout->addWidget(cancel);
        barLayout->addWidget(save);
        layout->addWidget(m_bar);
        m_barDivider = new QWidget(this);
        m_barDivider->setFixedHeight(1);
        m_barDivider->setAutoFillBackground(true);
        layout->addWidget(m_barDivider);
        connect(cancel, &QPushButton::clicked, this, &Card::retire);
        connect(save, &QPushButton::clicked, this, [this] { saveAndClose(); });

        m_scroll = new QScrollArea(this);
        m_scroll->setFrameShape(QFrame::NoFrame);
        m_scroll->setWidgetResizable(true);
        m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_scroll->setFocusPolicy(Qt::NoFocus);
        m_scroll->viewport()->setAutoFillBackground(false);
        layout->addWidget(m_scroll, 1);

        m_bodyWidget = new QWidget(m_scroll);
        m_bodyWidget->setAutoFillBackground(true);
        m_scroll->setWidget(m_bodyWidget);
        m_body = new QVBoxLayout(m_bodyWidget);
        m_body->setContentsMargins(Metrics::s(Metrics::Space6),
                                   Metrics::s(Metrics::Space4),
                                   Metrics::s(Metrics::Space6),
                                   Metrics::s(Metrics::Space6));
        m_body->setSpacing(Metrics::s(Metrics::Space4));

        // Prepare field hosts so each item type shows only meaningful typed controls.
        m_websiteFieldHost = new QWidget(m_bodyWidget);
        auto* websiteHostLayout = new QVBoxLayout(m_websiteFieldHost);
        websiteHostLayout->setContentsMargins(0, 0, 0, 0);
        m_url = line(isApiKey ? tr("Endpoint URL") : tr("Website"), "qaflEditWebsite", original(EntryAttributes::URLKey), true, m_websiteFieldHost);
        websiteHostLayout->addLayout(field(isApiKey ? tr("Endpoint URL") : tr("Website"), m_url, rowFor(m_url, EntryAttributes::URLKey, isApiKey ? tr("Endpoint URL") : tr("Website"))));
        m_websiteFieldHost->setVisible(showUrlField);

        const QString titleLabel = isCard ? tr("Card name") : (isWifi ? tr("Wi-Fi name") : tr("Title"));
        m_title = standardField(titleLabel, "qaflEditTitle", EntryAttributes::TitleKey);
        Type::apply(m_title, Type::bodyStrong);

        m_usernameFieldHost = new QWidget(m_bodyWidget);
        auto* usernameHostLayout = new QVBoxLayout(m_usernameFieldHost);
        usernameHostLayout->setContentsMargins(0, 0, 0, 0);
        m_username = line(tr("Username"), "qaflEditUsername", original(EntryAttributes::UserNameKey), true, m_usernameFieldHost);
        usernameHostLayout->addLayout(field(tr("Username"), m_username, rowFor(m_username, EntryAttributes::UserNameKey, tr("Username"))));
        m_usernameFieldHost->setVisible(showUsernameField);
        m_body->addWidget(m_usernameFieldHost);

        m_passwordFieldHost = new QWidget(m_bodyWidget);
        auto* passwordHostLayout = new QVBoxLayout(m_passwordFieldHost);
        passwordHostLayout->setContentsMargins(0, 0, 0, 0);
        auto* passwordGroup = new QVBoxLayout;
        passwordGroup->setContentsMargins(0, 0, 0, 0);
        passwordGroup->setSpacing(Metrics::s(6));
        const QString passwordLabel = isWifi ? tr("Passphrase") : (isApiKey ? tr("Secret / Token") : tr("Password"));
        m_password = line(passwordLabel, "qaflEditPassword", entry->password(), true, m_passwordFieldHost);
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
        passwordHostLayout->addLayout(field(passwordLabel, m_password, passwordGroup));
        m_passwordFieldHost->setVisible(showPasswordField);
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

        m_body->addWidget(m_websiteFieldHost);
        m_autoTitle = isLogin && !m_originalAttributes.isProtected(EntryAttributes::TitleKey)
                      && original(EntryAttributes::TitleKey).trimmed().isEmpty();
        connect(m_title, &QLineEdit::textEdited, this, [this] { m_autoTitle = false; });
        connect(m_url, &QLineEdit::textChanged, this, [this](const QString& text) {
            if (m_autoTitle) {
                m_title->setText(suggestTitleFromUrl(text));
            }
            updateSiteHint();
        });

        // Place typed custom attributes right above Notes for non-login items (e.g. Payment Card, Wi-Fi, API Key).
        m_attributesHost = new QWidget(m_bodyWidget);
        m_attributes = new QVBoxLayout(m_attributesHost);
        m_attributes->setContentsMargins(0, 0, 0, 0);
        m_attributes->setSpacing(Metrics::s(Metrics::Space4));
        m_attributesHost->hide();
        if (!isLogin) {
            m_body->addWidget(m_attributesHost);
        }

        if (isLogin) {
            addTotpSection();
        }

        addNotes(isNote ? Metrics::s(120) : Metrics::s(54));

        m_moreOptions = new MoreOptionsButton(m_bodyWidget);
        m_moreOptions->setText(tr("More options"));
        m_moreOptions->setAccessibleName(tr("More options"));
        m_body->addWidget(m_moreOptions);
        m_moreOptionsBody = new QWidget(m_bodyWidget);
        m_moreOptionsBody->setObjectName(QStringLiteral("qaflEditMoreOptionsBody"));
        m_moreOptionsLayout = new QVBoxLayout(m_moreOptionsBody);
        m_moreOptionsLayout->setContentsMargins(0, 0, 0, 0);
        m_moreOptionsLayout->setSpacing(Metrics::s(Metrics::Space4));
        m_body->addWidget(m_moreOptionsBody);
        connect(m_moreOptions, &QToolButton::toggled, this, [this](bool open) { setMoreOptionsOpen(open); });
        if (isLogin) {
            addRecoverySection();
        }
        setMoreOptionsOpen(false);

        auto* tagsRow = new QHBoxLayout;
        tagsRow->setContentsMargins(0, 0, 0, 0);
        m_tags = new EditTags(m_bodyWidget);
        m_tags->setAccessibleName(tr("Tags"));
        m_tags->setPlaceholderText(tr("Add tag"));
        m_tags->setProperty("qaflCardTags", isRightToLeft());
        m_tags->tags(m_originalTags);
        auto tags = database->database()->tagList();
        tags.removeIf([](const QString& tag) { return Layout::isFavoriteTag(tag); });
        m_tags->completion(tags);
        tagsRow->addWidget(m_tags, 1);
        m_moreOptionsLayout->addLayout(field(tr("Tags"), m_tags, tagsRow));

        if (isLogin) {
            if (m_recoveryHost) {
                m_moreOptionsLayout->addWidget(m_recoveryHost);
            }
            m_moreOptionsLayout->addWidget(m_attributesHost);
        }
        const auto recoveryKey = QString::fromLatin1(Watchtower::RecoveryCodesAttribute);
        for (const auto& key : Layout::visibleCustomAttributes(&m_originalAttributes)) {
            // TOTP config and Recovery Codes belong to their dedicated sections on logins.
            if (!isTotpKey(key) && !(isLogin && key == recoveryKey)) {
                addAttribute(key,
                             m_originalAttributes.value(key),
                             m_originalAttributes.isProtected(key),
                             false,
                             isWifi && key == QLatin1String("Security type"));
            }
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

        m_pendingAttachments = new QLabel(m_bodyWidget);
        m_pendingAttachments->setTextFormat(Qt::PlainText);
        m_pendingAttachments->setWordWrap(true);
        m_pendingAttachments->hide();
        m_moreOptionsLayout->addWidget(m_pendingAttachments);

        auto* add = button(tr("Add a field"), "qaflEditAddField", m_bodyWidget);
        auto* menu = new QMenu(add);
        menu->setObjectName("qaflEditFieldMenu");
        struct FieldChoice
        {
            QString label;
            QIcon icon;
            bool protect;
        };
        const QList<FieldChoice> choices{
            {tr("Text"), IconTheme::outlineIcon(QStringLiteral("notepad-text")), false},
            {tr("Hidden text"), icons()->icon(QStringLiteral("password-show-off")), true},
            {tr("URL"), icons()->icon(QStringLiteral("web")), false},
            {tr("Email"), IconTheme::outlineIcon(QStringLiteral("mail-open")), false},
            {tr("Phone"), IconTheme::outlineIcon(QStringLiteral("tablet-smartphone")), false},
            {tr("Date"), icons()->icon(QStringLiteral("entry-expire")), false},
        };
        for (const auto& item : choices) {
            menu->addAction(item.icon, item.label, this, [this, label = item.label, protect = item.protect] {
                addNewAttribute(label, protect);
            });
        }
        menu->addAction(icons()->icon(QStringLiteral("totp")), tr("One-time code (2FA)"), this, &Card::openTotp);
        menu->addAction(icons()->icon(QStringLiteral("database-change-key")),
                        tr("Password"),
                        this,
                        [this] { addNewAttribute(tr("Password"), true); });
        connect(add, &QPushButton::clicked, this, [add, menu] {
            menu->ensurePolished();
            const int offset = add->isRightToLeft() ? add->width() - menu->sizeHint().width() : 0;
            auto position = add->mapToGlobal(QPoint(offset, add->height()));
            if (position.y() + menu->sizeHint().height() > add->screen()->availableGeometry().bottom()) {
                position.setY(add->mapToGlobal(QPoint()).y() - menu->sizeHint().height());
            }
            menu->popup(position);
        });
        m_moreOptionsLayout->addWidget(add, 0, Qt::AlignLeading);

        auto* attach = button(tr("Attach a file"), "qaflEditAttachFile", m_bodyWidget);
        connect(attach, &QPushButton::clicked, this, &Card::addAttachment);
        m_moreOptionsLayout->addWidget(attach, 0, Qt::AlignLeading);

        const auto moreText = tr("Advanced: Auto-Type, history, expiry");
        auto* more = new QLabel(QStringLiteral("<a href=\"editor\">%1</a>").arg(moreText.toHtmlEscaped()),
                                        m_bodyWidget);
        more->setObjectName("qaflEditMore");
        more->setAccessibleName(moreText);
        more->setTextInteractionFlags(Qt::LinksAccessibleByKeyboard | Qt::LinksAccessibleByMouse);
        more->setFocusPolicy(Qt::StrongFocus);
        more->setWordWrap(true);
        more->setMinimumHeight(Metrics::s(28));
        m_moreOptionsLayout->addWidget(more);
        m_body->addStretch(1);

        {
            const QString recoveryKey = QString::fromLatin1(Watchtower::RecoveryCodesAttribute);
            bool hasCustom = false;
            for (const auto& key : Layout::visibleCustomAttributes(&m_originalAttributes)) {
                if (!isTotpKey(key) && key != recoveryKey) {
                    hasCustom = true;
                    break;
                }
            }
            const bool hasRecovery = !original(recoveryKey).trimmed().isEmpty();
            const bool hasAttachments = entry && entry->attachments() && !entry->attachments()->isEmpty();
            setMoreOptionsOpen(!m_originalTags.isEmpty() || hasRecovery || hasCustom || hasAttachments);
        }
        applyColors();
        installThemeRefresh(this, [this] {
            applyColors();
            updateStrength();
        });
        connect(more, &QLabel::linkActivated, this, [this] {
            auto open = m_openFullEditor;
            const auto database = m_database;
            if (!m_entry) {
                return;
            }
            if (m_create) {
                if (!writeFormToEntry(false)) {
                    return;
                }
                m_forwardingToFull = true;
                retire();
                const QScopedValueRollback forward(forwardingToFullEditor, database);
                open();
            } else if (allowLeaving() && m_entry) {
                const QScopedValueRollback forward(forwardingToFullEditor, database);
                open();
            }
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
            retire();
        });
        qApp->installEventFilter(this);
        rebuildTabOrder();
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
    }

    void Card::setMoreOptionsOpen(bool open)
    {
        if (m_moreOptions) {
            const QSignalBlocker blocked(m_moreOptions);
            m_moreOptions->setChecked(open);
            m_moreOptions->refreshIcon();
        }
        if (m_moreOptionsBody) {
            m_moreOptionsBody->setVisible(open);
        }
        rebuildTabOrder();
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
                           || recoveryCodesModified()
                           || m_tags->tags() != m_originalTags || attributesChanged()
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

        const auto title = m_originalAttributes.isProtected(EntryAttributes::TitleKey)
                               ? QString()
                               : original(EntryAttributes::TitleKey);
        const QString question = title.isEmpty() ? tr("Save changes to this item?")
                                                 : tr("Save changes to %1?").arg(title);
        UnsavedSheet prompt(question, m_database);
        connect(m_database, &DatabaseWidget::databaseLockRequested, &prompt, &QDialog::reject);
        const QScopedValueRollback prompting(m_prompt, true);
        prompt.exec();
        if (prompt.choice() == UnsavedSheet::Choice::Save) {
            return saveAndClose();
        }
        if (prompt.choice() == UnsavedSheet::Choice::Discard) {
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
        m_pendingAttachments->clear();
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
        }
    }

    bool Card::eventFilter(QObject* watched, QEvent* event)
    {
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
            m_barDivider->setPalette(QPalette());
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
        auto dividerPalette = m_barDivider->palette();
        dividerPalette.setColor(QPalette::Window, QColor(colors.borderSubtle));
        m_barDivider->setPalette(dividerPalette);
        auto bodyPalette = m_bodyWidget->palette();
        bodyPalette.setColor(QPalette::Window, QColor(colors.bgSurface));
        m_bodyWidget->setPalette(bodyPalette);
        for (auto* label : m_bodyWidget->findChildren<QLabel*>()) {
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
            edit->setLayoutDirection(Qt::LeftToRight);
            edit->setAlignment(Qt::AlignLeft);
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

    QLineEdit* Card::standardField(const QString& label, const char* name, const QString& key, bool ltr)
    {
        auto* edit = line(label, name, original(key), ltr);
        m_body->addLayout(field(label, edit, rowFor(edit, key, label)));
        return edit;
    }
} // namespace Qafl::Edit::detail
