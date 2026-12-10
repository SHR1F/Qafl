/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include "gui/qafl/entry/QaflEditWidgets_p.h"

#include "core/Entry.h"
#include "core/EntryAttributes.h"

#include <QComboBox>
#include <QList>
#include <QPointer>
#include <QStringList>
#include <QTextEdit>
#include <QTimer>
#include <QWidget>

#include <functional>
#include <memory>
#include <optional>

class DatabaseWidget;
class EntryAttachments;
class Group;
class PasswordGeneratorWidget;
class TotpSetupDialog;

class QComboBox;
class QLayout;
class QLineEdit;
class QPushButton;
class QScrollArea;
class QTextEdit;
class QVBoxLayout;

namespace Qafl::Edit::detail
{
    inline constexpr auto CardProperty = "qaflEntryEditor";
    inline constexpr auto PreserveSearchProperty = "qaflPreserveSearchAfterEdit";
    extern DatabaseWidget* forwardingToFullEditor;

    class Card : public QWidget
    {
        Q_DECLARE_TR_FUNCTIONS(Qafl::Edit::Card)

    public:
        Card(DatabaseWidget* database,
             QWidget* host,
             Entry* entry,
             std::function<void()> openFullEditor,
             bool create = false,
             std::function<void(bool)> finishCreate = {});

        Entry* entry() const;
        Group* group() const;
        bool isCreating() const;
        void focusTitle();
        QList<QWidget*> focusOrder() const;
        bool isModified() const;
        bool allowLeaving();
        void retire();

    protected:
        void changeEvent(QEvent* event) override;
        bool eventFilter(QObject* watched, QEvent* event) override;

    private:
        struct AttributeRow
        {
            QWidget* widget;
            QString key;
            QLineEdit* name;
            QLineEdit* lineValue;
            QTextEdit* textValue;
            QComboBox* comboValue;
            bool protectedValue;

            QString nameValue() const
            {
                return name ? name->text().trimmed() : key;
            }

            QString value() const
            {
                if (lineValue) {
                    return lineValue->text();
                }
                if (comboValue) {
                    const QVariant data = comboValue->currentData();
                    return data.isValid() ? data.toString() : comboValue->currentText();
                }
                return textValue ? textValue->toPlainText() : QString();
            }
        };

        QString original(const QString& key) const;
        static QPushButton* button(const QString& text, const char* name, QWidget* parent);
        void applyColors();
        QLineEdit* line(const QString& label,
                        const char* name,
                        const QString& text,
                        bool ltr = false,
                        QWidget* parent = nullptr);
        static QString translatedFieldLabel(const QString& key);
        static QVBoxLayout* field(const QString& text, QWidget* value, QLayout* row);
        QHBoxLayout* rowFor(QLineEdit* edit, const QString& key, const QString& label);
        QLineEdit* standardField(const QString& label, const char* name, const QString& key, bool ltr = false);
        bool hasTotpConfigured() const;
        void addTotpSection();
        void refreshTotpStatus();
        void setMoreOptionsOpen(bool open);
        void addRecoverySection();
        QString recoveryRaw() const;
        bool recoveryCodesModified() const;
        static GhostButton* addInlineReveal(QLineEdit* edit,
                                            const char* objectName,
                                            std::function<QString()> showLabel,
                                            std::function<QString()> hideLabel);
        QTextEdit* textEdit(const QString& label, const char* name, const QString& text, QWidget* parent = nullptr);
        void addNotes(int minHeight = 54);
        QString originalNotes() const;
        QString notes() const;
        void addAttribute(const QString& key, const QString& value, bool protect, bool newField, bool useSecurityCombo = false);
        void addNewAttribute(const QString& label, bool protect);
        bool nameAvailable(const QString& key) const;
        bool attributesChanged() const;
        bool collectAttributes(EntryAttributes& attributes);
        bool writeFormToEntry(bool commitUpdate);
        bool saveAndClose();
        void updateStrength();
        void updateSiteHint();
        void openGenerator();
        void openTotp();
        void addAttachment();
        void closePopups();
        void rebuildTabOrder();
        void collectTabWidgets(QLayout* layout, QList<QWidget*>& order) const;
        void focusNextField(QWidget* current);

        DatabaseWidget* const m_database;
        const QPointer<Entry> m_entry;
        const QPointer<Group> m_group;
        const std::function<void()> m_openFullEditor;
        std::function<void(bool)> m_finishCreate;
        const bool m_create = false;
        bool m_createFinished = false;
        bool m_forwardingToFull = false;
        EntryAttributes m_originalAttributes;
        const QStringList m_originalTags;
        const QStringList m_templateFields;
        std::optional<QString> m_hiddenNotes;
        std::optional<QString> m_hiddenRecovery;
        std::unique_ptr<Entry> m_totpDraft;
        std::unique_ptr<EntryAttachments> m_attachments;
        QPointer<PasswordGeneratorWidget> m_generator;
        QPointer<TotpSetupDialog> m_totpDialog;
        QPointer<QWidget> m_lastEditorFocus;
        QList<AttributeRow> m_rows;
        QWidget* m_bar = nullptr;
        QWidget* m_barDivider = nullptr;
        QScrollArea* m_scroll = nullptr;
        QWidget* m_bodyWidget = nullptr;
        QVBoxLayout* m_body = nullptr;
        QWidget* m_websiteFieldHost = nullptr;
        QWidget* m_usernameFieldHost = nullptr;
        QWidget* m_passwordFieldHost = nullptr;
        QLabel* m_totpStatus = nullptr;
        QLabel* m_totpFieldLabel = nullptr;
        QLabel* m_totpStepLink = nullptr;
        QLabel* m_totpChangeLink = nullptr;
        QToolButton* m_totpScanBtn = nullptr;
        QLineEdit* m_otpPaste = nullptr;
        QTextEdit* m_recoveryEdit = nullptr;
        QWidget* m_recoveryHost = nullptr;
        MoreOptionsButton* m_moreOptions = nullptr;
        QWidget* m_moreOptionsBody = nullptr;
        QVBoxLayout* m_moreOptionsLayout = nullptr;
        QWidget* m_attributesHost = nullptr;
        QVBoxLayout* m_attributes = nullptr;
        QLineEdit* m_title = nullptr;
        QLineEdit* m_username = nullptr;
        QLineEdit* m_password = nullptr;
        QLineEdit* m_url = nullptr;
        QTextEdit* m_notes = nullptr;
        EditTags* m_tags = nullptr;
        StrengthBar* m_strength = nullptr;
        QLabel* m_strengthLabel = nullptr;
        QLabel* m_siteHint = nullptr;
        QLabel* m_pendingAttachments = nullptr;
        QTimer m_strengthTimer;
        bool m_typingStrengthDebounce = false;
        bool m_prompt = false;
        bool m_retired = false;
        bool m_committing = false;
        bool m_pickingAttachment = false;
        bool m_autoTitle = false;
    };
} // namespace Qafl::Edit::detail
