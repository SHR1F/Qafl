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

    void Card::addTotpSection()
    {
        auto* host = new QWidget(m_bodyWidget);
        host->setObjectName(QStringLiteral("qaflEditTotpRow"));
        auto* col = new QVBoxLayout(host);
        col->setContentsMargins(0, 0, 0, 0);
        col->setSpacing(Metrics::s(6));

        auto* row = new QHBoxLayout;
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(Metrics::s(Metrics::Space2));

        m_totpStatus = new QLabel(host);
        m_totpStatus->setObjectName(QStringLiteral("qaflEditTotpStatus"));
        m_totpStatus->setTextFormat(Qt::PlainText);
        Type::apply(m_totpStatus, Type::body);
        auto* setupBtn = button(tr("Set up"), "qaflEditTotpSetup", host);
        setupBtn->setAutoDefault(false);
        connect(setupBtn, &QPushButton::clicked, this, &Card::openTotp);
        auto* scanQrBtn = button(tr("Scan QR…"), "qaflEditTotpScanQr", host);
        scanQrBtn->setAutoDefault(false);
        scanQrBtn->setIcon(icons()->icon(QStringLiteral("qrcode")));
        scanQrBtn->setIconSize(Metrics::size(14, 14));
        m_scanQrBtn = scanQrBtn;
        row->addWidget(m_totpStatus, 1, Qt::AlignVCenter);
        row->addWidget(scanQrBtn, 0, Qt::AlignVCenter);
        row->addWidget(setupBtn, 0, Qt::AlignVCenter);

        m_otpPaste = line(tr("Paste otpauth:// link"), "qaflEditOtpPaste", {}, true, host);
        m_otpPaste->setPlaceholderText(tr("Paste otpauth:// link or setup key"));
        const auto applyOtpString = [this, setupBtn](const QString& raw) -> bool {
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
                refreshTotpStatus(setupBtn);
                return true;
            }
            return false;
        };
        connect(m_otpPaste, &QLineEdit::textEdited, this, [applyOtpString](const QString& raw) {
            applyOtpString(raw);
        });
        connect(scanQrBtn, &QPushButton::clicked, this, [this, applyOtpString] {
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

        col->addLayout(field(tr("One-time code (2FA)"), m_otpPaste, row));
        col->addWidget(m_otpPaste);
        m_body->addWidget(host);
        refreshTotpStatus(setupBtn);
    }

    void Card::refreshTotpStatus(QPushButton* setupBtn)
    {
        const bool active = hasTotpConfigured();
        if (m_totpStatus) {
            m_totpStatus->setText(active ? tr("2FA code configured") : tr("No 2FA code set up"));
        }
        if (setupBtn) {
            setupBtn->setText(active ? tr("Change") : tr("Set up"));
        }
    }

    void Card::addRecoverySection()
    {
        const QString key = QString::fromLatin1(Watchtower::RecoveryCodesAttribute);
        const QString existing = original(key);
        auto* host = new QWidget(m_bodyWidget);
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
        m_body->addWidget(host);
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
        auto* widget = new QWidget(m_attributesHost);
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
        if (newField || !m_templateFields.contains(key)) {
            auto* remove = new GhostButton(widget, [] {
                return icons()->icon(QStringLiteral("trash"), true, QColor(current().textSecondary));
            });
            remove->setObjectName(QStringLiteral("qaflEditRemoveAttribute"));
            const auto updateActionNames = [remove, reveal, fieldName] {
                const auto currentName = fieldName();
                const auto removeLabel =
                    currentName.isEmpty() ? tr("Remove field") : tr("Remove %1").arg(currentName);
                remove->setAccessibleName(removeLabel);
                remove->setToolTip(removeLabel);
                if (reveal) {
                    const auto target = currentName.isEmpty() ? tr("Field value") : currentName;
                    const auto label = (reveal->isChecked() ? tr("Hide %1") : tr("Show %1")).arg(target);
                    reveal->setAccessibleName(label);
                    reveal->setToolTip(label);
                }
            };
            updateActionNames();
            if (name) {
                connect(name, &QLineEdit::textChanged, remove, updateActionNames);
            }
            valueRow->addWidget(remove, 0, textValue ? Qt::AlignTop : Qt::AlignVCenter);
            connect(remove, &QToolButton::clicked, this, [this, widget, lineValue, textValue] {
                m_rows.removeIf([widget](const AttributeRow& row) { return row.widget == widget; });
                widget->hide();
                if (lineValue) {
                    lineValue->setText({});
                }
                if (textValue) {
                    textValue->setPlainText({});
                }
                m_attributesHost->setVisible(!m_rows.isEmpty());
                widget->deleteLater();
                rebuildTabOrder();
            });
        }
        if (newField) {
            fields->addLayout(valueRow);
        } else {
            fields->addLayout(field(displayKey, valueWidget, valueRow));
        }
        m_attributes->addWidget(widget);
        m_rows.append({widget, key, name, lineValue, textValue, comboValue, protect});
        m_attributesHost->show();
        if (name) {
            rebuildTabOrder();
            name->setFocus(Qt::OtherFocusReason);
            name->selectAll();
            m_scroll->ensureWidgetVisible(name);
        }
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
            } else if (!(m_recoveryEdit && key == QLatin1String(Watchtower::RecoveryCodesAttribute))) {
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
            if (row.name) {
                return true;
            }
            const bool existed = m_originalAttributes.contains(row.key);
            if (existed) {
                ++presentRows;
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
