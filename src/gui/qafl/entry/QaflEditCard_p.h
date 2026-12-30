/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include "gui/qafl/entry/QaflEditWidgets_p.h"

#include "core/AutoTypeAssociations.h"
#include "core/Entry.h"
#include "core/EntryAttributes.h"
#include "gui/styles/qafl/QaflRows.h"

#include <QComboBox>
#include <QDateTime>
#include <QList>
#include <QPointer>
#include <QStringList>
#include <QTextEdit>
#include <QTimer>
#include <QUuid>
#include <QWidget>

#include <functional>
#include <memory>
#include <optional>

class DatabaseWidget;
class EntryAttachments;
class Group;
struct IconStruct;
class PasswordGeneratorWidget;
class TotpSetupDialog;

class QDateTimeEdit;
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

    // What sits behind the rows under the form, as the person sees it. Two of these tell what changed.
    struct Rare
    {
        QUuid group;
        bool expires = false;
        QDateTime expiry; // UTC and whole seconds, only while it expires
        bool excluded = false;
        bool autoType = true;
        QString sequence;
        QList<AutoTypeAssociations::Association> windows;
        // No value where the folder decides, or where the browser is off.
        std::optional<bool> hidden;
        std::optional<bool> noSubmit;
        std::optional<int> basicSignIn;
        QUuid iconUuid;
        int iconNumber = 0;

        bool operator==(const Rare& other) const = default;
    };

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
        void resizeEvent(QResizeEvent* event) override;
        bool eventFilter(QObject* watched, QEvent* event) override;

    private:
        // One of the rows under the form and what it opens.
        struct Fold
        {
            ListRow* row = nullptr;
            QWidget* body = nullptr;
            QVBoxLayout* layout = nullptr;
        };

        struct WebsiteLine
        {
            QWidget* widget;
            QString key;
            QLineEdit* edit;
        };

        struct WindowLine
        {
            QWidget* widget;
            QComboBox* window;
            QLineEdit* sequence;
        };

        struct AttributeRow
        {
            QWidget* widget;
            QVBoxLayout* host;
            QString key;
            QLineEdit* name;
            QLineEdit* lineValue;
            QTextEdit* textValue;
            QComboBox* comboValue;
            bool protectedValue;
            QString atStart; // what a choice stood on before anyone touched it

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
        void buildPasswordField(const QString& label);
        void buildBar(QVBoxLayout* page);
        bool hasTotpConfigured() const;
        void addTotpSection(QVBoxLayout* into);
        bool takeOtpText(const QString& raw);
        void scanOtp();
        void refreshTotpStatus();
        void addRecoverySection(QVBoxLayout* into);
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
        void removeAttribute(QWidget* widget);
        void openFieldActions(QWidget* widget, QWidget* anchor);
        void addWebsiteLine(const QString& key, const QString& address);
        bool websitesChanged() const;

        // QaflEditCardRare.cpp: the rows under the form.
        Fold addFold(const char* name, const QString& glyph, const QString& title);
        void setFoldOpen(const Fold& fold, bool open);
        void openFoldOf(const QWidget* widget);
        void addPlaceFold();
        void addExtrasFold();
        void addFillingFold();
#ifdef KPXC_FEATURE_BROWSER
        void addBrowserFilling(QWidget* body);
#endif
        void addFieldMenu(QVBoxLayout* into);
        void addWindowLine(const AutoTypeAssociations::Association& association);
        void refreshFolds();
        void refreshFiles();
        void refreshExpiry(int months);
        void refreshFolderRules();
        Group* chosenGroup() const;
        Rare rare() const;
        void writeRare(Entry* entry, const Rare& wanted) const;
        bool checkSequences();
        QStringList changedNames() const;
        void openPicture();
        void refreshPicture();
        void fitPage();
        void showProblem(const QString& text);
        bool nameAvailable(const QString& key) const;
        bool attributesChanged() const;
        bool collectAttributes(EntryAttributes& attributes);
        bool writeFormToEntry(bool commitUpdate);
        bool saveAndClose();
        static void moveTo(DatabaseWidget* database, Entry* entry, Group* folder);
        void updateStrength();
        void updateSiteHint();
        void openGenerator();
        void openTotp();
        void addAttachment();
        void closePopups();
        void openFull();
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
        QList<WebsiteLine> m_websites;
        QList<WindowLine> m_windows;
        Rare m_rareBefore;
        QUuid m_iconUuid;
        int m_iconNumber = 0;
        QString m_sequencesToldOff;
        PictureButton* m_picture = nullptr;
        QLabel* m_problem = nullptr;
        RowList* m_folds = nullptr;
        Fold m_codeFold;
        Fold m_placeFold;
        Fold m_extrasFold;
        Fold m_fillingFold;
        QComboBox* m_folder = nullptr;
        QComboBox* m_expires = nullptr;
        QDateTimeEdit* m_expiryDate = nullptr;
        QCheckBox* m_excluded = nullptr;
        QCheckBox* m_offer = nullptr;
        QCheckBox* m_submit = nullptr;
        QComboBox* m_basicSignIn = nullptr;
        QLabel* m_folderDecides = nullptr;
        QCheckBox* m_autoType = nullptr;
        QComboBox* m_order = nullptr;
        QLineEdit* m_sequence = nullptr;
        QVBoxLayout* m_windowLines = nullptr;
        QVBoxLayout* m_fileLines = nullptr;
        QVBoxLayout* m_websiteLines = nullptr;
        QWidget* m_extrasHost = nullptr;
        QVBoxLayout* m_extras = nullptr;
        QWidget* m_bar = nullptr;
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
        QTimer m_strengthTimer;
        bool m_typingStrengthDebounce = false;
        bool m_prompt = false;
        bool m_retired = false;
        bool m_committing = false;
        bool m_pickingAttachment = false;
        bool m_autoTitle = false;
        bool m_ready = false; // the page is built, so its rows and picture can follow the fields
    };

    // "Work / Clients": the way to a folder, without the vault's own name in front of every one.
    QString pathOf(const Group* group);
    bool isInside(const Group* group, const Group* ancestor);

    // A picture for an item, or for a folder where there is no `address`.
    void choosePicture(DatabaseWidget* database,
                       const QUuid& owner,
                       const IconStruct& now,
                       const std::optional<QString>& address,
                       const std::function<void(const IconStruct&)>& chosen);
} // namespace Qafl::Edit::detail
