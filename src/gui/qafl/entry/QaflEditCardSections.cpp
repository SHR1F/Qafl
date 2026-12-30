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
#include "gui/qafl/safety/QaflWatchtower.h"
#include "core/Entry.h"
#include "core/Totp.h"
#include "gui/Icons.h"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QMap>
#include <QMenu>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QTextEdit>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

namespace Qafl::Edit::detail
{
    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::Edit::Card)
        };
    }

    bool Card::hasTotpConfigured() const
    {
        if (m_totpDraft) {
            return m_totpDraft->hasTotp();
        }
        for (const auto& key : m_originalAttributes.customKeys()) {
            if (isTotpKey(key) && !original(key).isEmpty()) {
                return true;
            }
        }
        return false;
    }

    void Card::addTotpSection(QVBoxLayout* into)
    {
        auto* host = new QWidget(m_codeFold.body);
        host->setObjectName(QStringLiteral("qaflEditTotpRow"));
        auto* col = new QVBoxLayout(host);
        col->setContentsMargins(0, 0, 0, 0);
        col->setSpacing(Metrics::s(Metrics::Space1));

        m_totpFieldLabel = new QLabel(tr("One-time code"), host);
        m_totpFieldLabel->setProperty("qaflEditFieldLabel", true);
        m_totpFieldLabel->setObjectName(QStringLiteral("qaflEditTotpLabel"));
        m_totpFieldLabel->setTextFormat(Qt::PlainText);
        m_totpFieldLabel->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
        Type::apply(m_totpFieldLabel, Type::captionStrong);
        applySecondaryColor(m_totpFieldLabel);
        col->addWidget(m_totpFieldLabel);

        auto* pasteRow = new QHBoxLayout;
        pasteRow->setContentsMargins(0, 0, 0, 0);
        pasteRow->setSpacing(Metrics::s(Metrics::Space1));
        m_otpPaste = line(tr("One-time code"), "qaflEditOtpPaste", {}, true, host);
        m_totpFieldLabel->setBuddy(m_otpPaste);
        m_otpPaste->setPlaceholderText(tr("Paste a setup key or otpauth:// link"));
        auto* scanBtn = new GhostButton(m_otpPaste, [] {
            return icons()->icon(QStringLiteral("qrcode"), true, QColor(current().textSecondary));
        });
        scanBtn->setObjectName(QStringLiteral("qaflEditTotpScanQr"));
        scanBtn->setAccessibleName(tr("Scan QR code"));
        scanBtn->setToolTip(tr("Scan QR code"));
        m_totpScanBtn = scanBtn;
        InlineButtons::of(m_otpPaste)->add(scanBtn);
        pasteRow->addWidget(m_otpPaste, 1);
        col->addLayout(pasteRow);

        const auto applyOtpString = [this](const QString& raw) -> bool {
            const QString trimmed = raw.trimmed();
            if (trimmed.isEmpty()) {
                return false;
            }
            QSharedPointer<Totp::Settings> settings;
            if (trimmed.startsWith(QLatin1String("otpauth://"), Qt::CaseInsensitive)) {
                settings = Totp::parseSettings(trimmed);
            } else if (trimmed.size() >= 16) {
                settings = Totp::createSettings(trimmed);
            }
            if (settings && Totp::checkValidSettings(settings).isEmpty()) {
                if (!m_totpDraft) {
                    m_totpDraft = std::make_unique<Entry>();
                }
                m_totpDraft->setTotp(settings);
                {
                    const QSignalBlocker b(m_otpPaste);
                    m_otpPaste->clear();
                }
                refreshTotpStatus();
                return true;
            }
            return false;
        };
        connect(m_otpPaste, &QLineEdit::textEdited, this, [applyOtpString](const QString& raw) {
            applyOtpString(raw);
        });
        connect(scanBtn, &QToolButton::clicked, this, [this, applyOtpString] {
            if (auto* top = window()) {
                if (auto* scanAction = top->findChild<QAction*>(QStringLiteral("qaflActionScanQr"))) {
                    scanAction->setProperty("qaflOtpTarget", QVariant::fromValue(static_cast<QObject*>(m_otpPaste)));
                    scanAction->trigger();
                    return;
                }
            }
            if (const auto* clip = QApplication::clipboard()) {
                const QString clipText = clip->text().trimmed();
                if (clipText.startsWith(QLatin1String("otpauth://"), Qt::CaseInsensitive)
                    && applyOtpString(clipText)) {
                    return;
                }
            }
            openTotp();
        });

        m_totpStepLink = new QLabel(
            QStringLiteral("<a href=\"setup\">%1</a>").arg(tr("Set up step by step").toHtmlEscaped()), host);
        m_totpStepLink->setObjectName(QStringLiteral("qaflEditTotpSetup"));
        m_totpStepLink->setTextFormat(Qt::RichText);
        m_totpStepLink->setTextInteractionFlags(Qt::LinksAccessibleByMouse | Qt::LinksAccessibleByKeyboard);
        m_totpStepLink->setFocusPolicy(Qt::TabFocus);
        Type::apply(m_totpStepLink, Type::caption);
        connect(m_totpStepLink, &QLabel::linkActivated, this, [this] { openTotp(); });
        col->addWidget(m_totpStepLink);

        auto* savedRow = new QHBoxLayout;
        savedRow->setContentsMargins(0, 0, 0, 0);
        savedRow->setSpacing(Metrics::s(Metrics::Space2));
        m_totpStatus = new QLabel(host);
        m_totpStatus->setObjectName(QStringLiteral("qaflEditTotpStatus"));
        m_totpStatus->setTextFormat(Qt::PlainText);
        m_totpStatus->setText(tr("One-time code saved"));
        Type::apply(m_totpStatus, Type::body);
        m_totpChangeLink = new QLabel(
            QStringLiteral("<a href=\"change\">%1</a>").arg(tr("Change").toHtmlEscaped()), host);
        m_totpChangeLink->setObjectName(QStringLiteral("qaflEditTotpChange"));
        m_totpChangeLink->setTextFormat(Qt::RichText);
        m_totpChangeLink->setTextInteractionFlags(Qt::LinksAccessibleByMouse | Qt::LinksAccessibleByKeyboard);
        m_totpChangeLink->setFocusPolicy(Qt::TabFocus);
        Type::apply(m_totpChangeLink, Type::caption);
        connect(m_totpChangeLink, &QLabel::linkActivated, this, [this] { openTotp(); });
        savedRow->addWidget(m_totpStatus, 0, Qt::AlignVCenter);
        savedRow->addWidget(m_totpChangeLink, 0, Qt::AlignVCenter);
        savedRow->addStretch(1);
        col->addLayout(savedRow);

        into->addWidget(host);
        refreshTotpStatus();
    }

    void Card::refreshTotpStatus()
    {
        const bool active = hasTotpConfigured();
        const bool showPaste = !active;
        if (m_otpPaste) {
            m_otpPaste->setVisible(showPaste);
        }
        if (m_totpFieldLabel) {
            m_totpFieldLabel->setVisible(showPaste);
        }
        if (m_totpStepLink) {
            m_totpStepLink->setVisible(showPaste);
        }
        if (m_totpStatus) {
            m_totpStatus->setVisible(active);
        }
        if (m_totpChangeLink) {
            m_totpChangeLink->setVisible(active);
        }
        if (active && m_codeFold.row) {
            m_codeFold.row->show();
        }
        refreshFolds();
    }


    void Card::addRecoverySection(QVBoxLayout* into)
    {
        const QString key = QString::fromLatin1(Watchtower::RecoveryCodesAttribute);
        const QString existing = original(key);
        auto* host = new QWidget(m_codeFold.body);
        host->setObjectName(QStringLiteral("qaflEditRecoverySection"));
        auto* row = new QHBoxLayout;
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(Metrics::s(Metrics::Space1));
        const bool maskedInitial = !existing.trimmed().isEmpty();
        m_recoveryEdit = textEdit(tr("Recovery codes"), "qaflEditRecoveryCodes", maskedInitial ? QString() : existing, host);
        row->addWidget(m_recoveryEdit, 1);
        const auto resizeRecovery = [this] {
            const int lineHeight = m_recoveryEdit->fontMetrics().lineSpacing();
            m_recoveryEdit->setFixedHeight(
                qBound(Metrics::s(48),
                       (m_recoveryEdit->document()->blockCount() + 1) * lineHeight + Metrics::s(10),
                       Metrics::s(140)));
        };
        connect(m_recoveryEdit, &QTextEdit::textChanged, this, resizeRecovery);
        connect(m_recoveryEdit, &QTextEdit::textChanged, this, &Card::refreshFolds);
        resizeRecovery();

        if (maskedInitial) {
            auto* show = new GhostButton(host, [this] {
                const bool visible = !m_recoveryEdit->isReadOnly();
                return icons()->icon(visible ? QStringLiteral("password-show-on")
                                             : QStringLiteral("password-show-off"),
                                     true,
                                     QColor(current().textSecondary));
            });
            show->setObjectName(QStringLiteral("qaflEditRecoveryReveal"));
            show->setCheckable(true);
            const auto initialLabel = tr("Show recovery codes");
            show->setAccessibleName(initialLabel);
            show->setToolTip(initialLabel);
            row->addWidget(show, 0, Qt::AlignTop);
            m_recoveryEdit->setPlaceholderText(QStringLiteral("••••-••••"));
            m_recoveryEdit->setReadOnly(true);
            show->refreshIcon();
            connect(show, &QToolButton::toggled, this, [this, show, key](bool visible) {
                if (visible) {
                    m_recoveryEdit->setPlainText(m_hiddenRecovery ? *m_hiddenRecovery : original(key));
                } else {
                    m_hiddenRecovery = m_recoveryEdit->toPlainText();
                    m_recoveryEdit->setPlainText({});
                }
                m_recoveryEdit->setReadOnly(!visible);
                show->refreshIcon();
                const auto label = visible ? tr("Hide recovery codes") : tr("Show recovery codes");
                show->setAccessibleName(label);
                show->setToolTip(label);
            });
        } else {
            m_recoveryEdit->setPlaceholderText(tr("One backup/recovery code per line"));
        }
        auto* box = new QVBoxLayout(host);
        box->setContentsMargins(0, 0, 0, 0);
        box->addLayout(field(tr("Recovery codes"), m_recoveryEdit, row));
        m_recoveryHost = host;
        into->addWidget(host);
    }

    QString Card::recoveryRaw() const
    {
        if (!m_recoveryEdit) {
            return {};
        }
        const QString key = QString::fromLatin1(Watchtower::RecoveryCodesAttribute);
        return m_recoveryEdit->isReadOnly() ? (m_hiddenRecovery ? *m_hiddenRecovery : original(key))
                                            : m_recoveryEdit->toPlainText();
    }

    bool Card::recoveryCodesModified() const
    {
        if (!m_recoveryEdit) {
            return false;
        }
        const QString key = QString::fromLatin1(Watchtower::RecoveryCodesAttribute);
        const auto orig = Watchtower::serializeRecoveryCodes(Watchtower::parseRecoveryCodes(original(key)));
        const auto curr = Watchtower::serializeRecoveryCodes(Watchtower::parseRecoveryCodes(recoveryRaw()));
        return orig != curr;
    }

    GhostButton* Card::addInlineReveal(QLineEdit* edit,
                                       const char* objectName,
                                       std::function<QString()> showLabel,
                                       std::function<QString()> hideLabel)
    {
        edit->setEchoMode(QLineEdit::Password);
        auto* reveal = new GhostButton(edit, [edit] {
            const bool visible = edit->echoMode() == QLineEdit::Normal;
            return icons()->icon(visible ? QStringLiteral("password-show-on")
                                         : QStringLiteral("password-show-off"),
                                 true,
                                 QColor(current().textSecondary));
        });
        if (objectName) {
            reveal->setObjectName(QString::fromLatin1(objectName));
        }
        reveal->setCheckable(true);
        const auto updateLabels = [reveal, showLabel = std::move(showLabel), hideLabel = std::move(hideLabel)](bool visible) {
            const QString text = visible ? hideLabel() : showLabel();
            reveal->setAccessibleName(text);
            reveal->setToolTip(text);
        };
        updateLabels(false);
        InlineButtons::of(edit)->add(reveal);
        connect(reveal, &QToolButton::toggled, edit, [reveal, edit, updateLabels](bool visible) {
            edit->setEchoMode(visible ? QLineEdit::Normal : QLineEdit::Password);
            reveal->refreshIcon();
            updateLabels(visible);
        });
        return reveal;
    }

    QTextEdit* Card::textEdit(const QString& label, const char* name, const QString& text, QWidget* parent)
    {
        auto* edit = new QTextEdit(parent ? parent : m_bodyWidget);
        edit->setObjectName(QString::fromLatin1(name));
        edit->setAccessibleName(label);
        edit->setAcceptRichText(false);
        edit->setTabChangesFocus(true);
        edit->setPlainText(text);
        edit->setStyleSheet(textEditStyle());
        return edit;
    }

    void Card::addNotes(int minHeight)
    {
        auto* row = new QHBoxLayout;
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(Metrics::s(Metrics::Space1));
        const bool protectedNotes = m_originalAttributes.isProtected(EntryAttributes::NotesKey);
        m_notes = textEdit(tr("Notes"), "qaflEditNotes", protectedNotes ? QString() : originalNotes());
        row->addWidget(m_notes, 1);
        const auto resizeNotes = [this, minHeight] {
            const int lineHeight = m_notes->fontMetrics().lineSpacing();
            m_notes->setFixedHeight(qBound(
                minHeight, (m_notes->document()->blockCount() + 1) * lineHeight + Metrics::s(10), Metrics::s(220)));
        };
        connect(m_notes, &QTextEdit::textChanged, this, resizeNotes);
        resizeNotes();
        if (protectedNotes) {
            auto* show = new GhostButton(m_notes->parentWidget(), [this] {
                const bool visible = !m_notes->isReadOnly();
                return icons()->icon(visible ? QStringLiteral("password-show-on")
                                             : QStringLiteral("password-show-off"),
                                     true,
                                     QColor(current().textSecondary));
            });
            show->setCheckable(true);
            const auto initialLabel = tr("Show %1").arg(tr("Notes"));
            show->setAccessibleName(initialLabel);
            show->setToolTip(initialLabel);
            row->addWidget(show, 0, Qt::AlignTop);
            m_notes->setPlaceholderText(QStringLiteral("••••••"));
            m_notes->setReadOnly(true);
            show->refreshIcon();
            connect(show, &QToolButton::toggled, this, [this, show](bool visible) {
                if (visible) {
                    m_notes->setPlainText(m_hiddenNotes ? *m_hiddenNotes : originalNotes());
                } else {
                    m_hiddenNotes = m_notes->toPlainText();
                    m_notes->setPlainText({});
                }
                m_notes->setReadOnly(!visible);
                show->refreshIcon();
                const auto label = (visible ? tr("Hide %1") : tr("Show %1")).arg(tr("Notes"));
                show->setAccessibleName(label);
                show->setToolTip(label);
            });
        }
        m_body->addLayout(field(tr("Notes"), m_notes, row));
    }

    QString Card::originalNotes() const
    {
        auto value = original(EntryAttributes::NotesKey);
        return value.replace(QStringLiteral("\r\n"), QStringLiteral("\n")).replace(u'\r', u'\n');
    }

    QString Card::notes() const
    {
        return m_notes->isReadOnly() ? (m_hiddenNotes ? *m_hiddenNotes : originalNotes())
                                    : m_notes->toPlainText();
    }

    /// Adds one custom field row (key, value, protection toggle) to the editor.
    void Card::addAttribute(const QString& key, const QString& value, bool protect, bool newField, bool useSecurityCombo)
    {
        // What a type is made of stands on the page, what a person added waits under its row.
        const bool own = newField || !m_templateFields.contains(key);
        auto* list = own ? m_extras : m_attributes;
        auto* widget = new QWidget(list->parentWidget());
        auto* fields = new QVBoxLayout(widget);
        fields->setContentsMargins(0, 0, 0, 0);
        fields->setSpacing(Metrics::s(Metrics::Space1));
        auto* valueRow = new QHBoxLayout;
        valueRow->setContentsMargins(0, 0, 0, 0);
        valueRow->setSpacing(Metrics::s(Metrics::Space1));
        QLineEdit* name = nullptr;
        if (newField) {
            name = line(tr("Field name"), "qaflEditAttributeName", key, false, widget);
            fields->addWidget(name);
        }
        const QString displayKey = newField ? key : translatedFieldLabel(key);
        const auto fieldName = [name, displayKey] { return name ? name->text().trimmed() : displayKey; };
        QLineEdit* lineValue = nullptr;
        QTextEdit* textValue = nullptr;
        QComboBox* comboValue = nullptr;
        QWidget* valueWidget = nullptr;
        GhostButton* reveal = nullptr;
        if (useSecurityCombo) {
            comboValue = new QComboBox(widget);
            comboValue->setObjectName(QStringLiteral("qaflEditWifiSecurity"));
            comboValue->setAccessibleName(displayKey);
            comboValue->setMinimumHeight(Metrics::s(36));
            if (!m_create && !m_originalAttributes.contains(key)) {
                comboValue->addItem(QString(), QString());
            }
            comboValue->addItem(QStringLiteral("WPA3"), QStringLiteral("WPA3"));
            comboValue->addItem(QStringLiteral("WPA2"), QStringLiteral("WPA2"));
            comboValue->addItem(QStringLiteral("WEP"), QStringLiteral("WEP"));
            comboValue->addItem(tr("Open"), QStringLiteral("Open"));
            const QString clean = value.trimmed();
            if (!clean.isEmpty()) {
                const int idx = comboValue->findData(clean, Qt::UserRole, Qt::MatchFixedString);
                if (idx >= 0) {
                    comboValue->setCurrentIndex(idx);
                } else {
                    comboValue->insertItem(0, clean, clean);
                    comboValue->setCurrentIndex(0);
                }
            } else if (m_create) {
                comboValue->setCurrentIndex(0);
            }
            valueWidget = comboValue;
            valueRow->addWidget(comboValue, 1);
        } else if (protect || !value.contains(u'\n')) {
            lineValue = line(displayKey.isEmpty() ? tr("Field value") : displayKey,
                             "qaflEditAttributeValue",
                             value,
                             false,
                             widget);
            valueWidget = lineValue;
            valueRow->addWidget(lineValue, 1);
            if (protect) {
                Type::apply(lineValue, Type::fieldValueMono);
                reveal = addInlineReveal(
                    lineValue,
                    "qaflEditAttributeReveal",
                    [fieldName] {
                        const auto currentName = fieldName();
                        return tr("Show %1").arg(currentName.isEmpty() ? tr("Field value") : currentName);
                    },
                    [fieldName] {
                        const auto currentName = fieldName();
                        return tr("Hide %1").arg(currentName.isEmpty() ? tr("Field value") : currentName);
                    });
            }
        } else {
            textValue = textEdit(tr("Field value"), "qaflEditAttributeValue", value, widget);
            textValue->setFixedHeight(Metrics::s(54));
            valueWidget = textValue;
            valueRow->addWidget(textValue, 1);
        }
        QToolButton* more = nullptr;
        if (own) {
            more = new GhostButton(widget, [] {
                return icons()->icon(QStringLiteral("ellipsis"), true, QColor(current().textSecondary));
            });
            more->setObjectName(QStringLiteral("qaflEditFieldMore"));
            const auto updateActionNames = [more, reveal, fieldName] {
                const auto currentName = fieldName();
                const auto target = currentName.isEmpty() ? tr("this field") : currentName;
                more->setAccessibleName(tr("More for %1").arg(target));
                more->setToolTip(tr("More for %1").arg(target));
                if (reveal) {
                    const auto label = (reveal->isChecked() ? tr("Hide %1") : tr("Show %1")).arg(target);
                    reveal->setAccessibleName(label);
                    reveal->setToolTip(label);
                }
            };
            updateActionNames();
            if (name) {
                connect(name, &QLineEdit::textChanged, more, updateActionNames);
            }
            valueRow->addWidget(more, 0, textValue ? Qt::AlignTop : Qt::AlignVCenter);
            connect(more, &QToolButton::clicked, this, [this, widget, more] { openFieldActions(widget, more); });
        }
        if (newField) {
            fields->addLayout(valueRow);
        } else {
            fields->addLayout(field(displayKey, valueWidget, valueRow));
        }
        list->addWidget(widget);
        m_rows.append({widget, list, key, name, lineValue, textValue, comboValue, protect, {}});
        m_rows.last().atStart = m_rows.constLast().value();
        list->parentWidget()->show();
        refreshFolds();
        if (name) {
            openFoldOf(widget);
            widget->show(); // a layout shows it a turn later, too late for the focus
            rebuildTabOrder();
            name->setFocus(Qt::OtherFocusReason);
            name->selectAll();
            m_scroll->ensureWidgetVisible(name);
        }
    }

    // Rename, hide or show, remove: the three things a field of one's own can still need.
    void Card::openFieldActions(QWidget* widget, QWidget* anchor)
    {
        const auto at = std::find_if(
            m_rows.cbegin(), m_rows.cend(), [widget](const AttributeRow& row) { return row.widget == widget; });
        if (at == m_rows.cend()) {
            return;
        }
        const auto row = *at;
        auto* menu = new QMenu(anchor);
        menu->setObjectName(QStringLiteral("qaflEditFieldActions"));
        menu->setAttribute(Qt::WA_DeleteOnClose);
        const auto add = [this, menu](const char* name, const QString& icon, const QString& text, auto run) {
            auto* action = menu->addAction(icons()->icon(icon), text);
            action->setObjectName(QString::fromLatin1(name));
            // The menu closes first: what runs here may take its button away.
            connect(action, &QAction::triggered, this, run, Qt::QueuedConnection);
        };
        // A field is made again with its new shape: a hidden value and a shown one are different controls.
        const auto remake = [this, widget, row](bool rename, bool protect) {
            const auto index = row.host->indexOf(widget);
            const QString value = row.value();
            const bool isNew = row.name && !m_originalAttributes.contains(row.key);
            const QString name = row.nameValue();
            removeAttribute(widget);
            addAttribute(isNew ? name : row.key, value, protect, rename || row.name);
            auto& made = m_rows.last();
            if (made.textValue) {
                // Untouched text is saved from the original, line ends and all; this text may have been edited.
                made.textValue->document()->setModified(true);
            }
            if (made.name) {
                made.name->setText(name);
                made.key = row.key;
            }
            row.host->removeWidget(made.widget);
            row.host->insertWidget(index, made.widget);
            made.widget->show();
            if (rename && made.name) {
                made.name->setFocus(Qt::OtherFocusReason);
                made.name->selectAll();
            }
            rebuildTabOrder();
        };
        if (!row.name) {
            add("qaflEditRenameAttribute", QStringLiteral("entry-edit"), tr("Rename"), [remake, row] {
                remake(true, row.protectedValue);
            });
        }
        if (row.protectedValue) {
            add("qaflEditShowAttribute", QStringLiteral("password-show-on"), tr("Always show it"), [remake] {
                remake(false, false);
            });
        } else {
            add("qaflEditHideAttribute", QStringLiteral("password-show-off"), tr("Keep it hidden"), [remake] {
                remake(false, true);
            });
        }
        add("qaflEditRemoveAttribute", QStringLiteral("trash"), tr("Remove"), [this, widget] { removeAttribute(widget); });
        menu->popup(anchor->mapToGlobal(
            QPoint(anchor->isRightToLeft() ? 0 : anchor->width() - menu->sizeHint().width(), anchor->height())));
    }

    void Card::removeAttribute(QWidget* widget)
    {
        const auto at = std::find_if(
            m_rows.begin(), m_rows.end(), [widget](const AttributeRow& row) { return row.widget == widget; });
        if (at == m_rows.end()) {
            return;
        }
        const auto row = *at;
        m_rows.erase(at);
        widget->hide();
        if (row.lineValue) {
            row.lineValue->setText({});
        }
        if (row.textValue) {
            row.textValue->setPlainText({});
        }
        row.host->parentWidget()->setVisible(std::any_of(
            m_rows.cbegin(), m_rows.cend(), [&row](const AttributeRow& other) { return other.host == row.host; }));
        widget->deleteLater();
        refreshFolds();
        rebuildTabOrder();
    }

    // Another address of the same login, kept the way the browser part of the app reads it.
    void Card::addWebsiteLine(const QString& key, const QString& address)
    {
        auto* line = new QWidget(m_websiteFieldHost);
        auto* row = new QHBoxLayout(line);
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(Metrics::s(Metrics::Space1));
        auto* edit = this->line(tr("Another website"), "qaflEditMoreWebsite", address, true, line);
        edit->setPlaceholderText(tr("Another website"));
        row->addWidget(edit, 1);
        auto* remove = new GhostButton(line, [] {
            return icons()->icon(QStringLiteral("trash"), true, QColor(current().textSecondary));
        });
        remove->setObjectName(QStringLiteral("qaflEditRemoveWebsite"));
        remove->setAccessibleName(tr("Remove this website"));
        remove->setToolTip(tr("Remove this website"));
        row->addWidget(remove);
        m_websiteLines->addWidget(line);
        line->show();
        m_websites.append({line, key, edit});
        connect(remove, &QToolButton::clicked, this, [this, line] {
            m_websites.removeIf([line](const WebsiteLine& one) { return one.widget == line; });
            line->hide();
            line->deleteLater();
            rebuildTabOrder();
        });
        rebuildTabOrder();
    }

    bool Card::websitesChanged() const
    {
        if (m_websiteFieldHost->isHidden()) {
            return false;
        }
        QMap<QString, QString> before;
        for (const auto& key : m_originalAttributes.customKeys()) {
            if (key.startsWith(EntryAttributes::AdditionalUrlAttribute)) {
                before.insert(key, original(key));
            }
        }
        for (const auto& line : m_websites) {
            const bool known = !line.key.isEmpty();
            if (known ? before.take(line.key) != line.edit->text() : !line.edit->text().trimmed().isEmpty()) {
                return true;
            }
        }
        return !before.isEmpty();
    }

    void Card::addNewAttribute(const QString& label, bool protect)
    {
        QString key = label;
        for (int suffix = 2; !nameAvailable(key); ++suffix) {
            key = tr("%1 %2").arg(label).arg(suffix);
        }
        addAttribute(key, {}, protect, true);
    }

    bool Card::nameAvailable(const QString& key) const
    {
        return !m_originalAttributes.contains(key)
               && std::none_of(m_rows.cbegin(), m_rows.cend(), [&key](const AttributeRow& row) {
                      return row.nameValue() == key;
                  });
    }

    bool Card::attributesChanged() const
    {
        int originalCount = 0;
        for (const auto& key : Layout::visibleCustomAttributes(&m_originalAttributes)) {
            if (isTotpKey(key)) {
                if (m_totpDraft && (m_totpDraft->attributes()->contains(key) != m_originalAttributes.contains(key)
                                    || m_totpDraft->attributes()->value(key) != original(key))) {
                    return true;
                }
            } else if (!(m_recoveryEdit && key == QLatin1String(Watchtower::RecoveryCodesAttribute))
                       && !(!m_websiteFieldHost->isHidden() && key.startsWith(EntryAttributes::AdditionalUrlAttribute))) {
                ++originalCount;
            }
        }
        if (m_totpDraft) {
            for (const auto& key : m_totpDraft->attributes()->customKeys()) {
                if (isTotpKey(key) && !m_originalAttributes.contains(key)) {
                    return true;
                }
            }
        }
        int presentRows = 0;
        for (const auto& row : m_rows) {
            const bool existed = m_originalAttributes.contains(row.key);
            if (row.name && (!existed || row.nameValue() != row.key)) {
                return true;
            }
            if (existed && row.protectedValue != m_originalAttributes.isProtected(row.key)) {
                return true;
            }
            if (existed) {
                ++presentRows;
            }
            if (row.comboValue && row.value() == row.atStart) {
                continue;
            }
            auto value = original(row.key);
            if (row.textValue) {
                value.replace(QStringLiteral("\r\n"), QStringLiteral("\n")).replace(u'\r', u'\n');
            }
            if (existed ? (row.value() != value) : !row.value().isEmpty()) {
                return true;
            }
        }
        return originalCount != presentRows;
    }
} // namespace Qafl::Edit::detail
