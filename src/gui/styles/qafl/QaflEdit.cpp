/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "QaflEdit.h"

#include "QaflLayout.h"
#include "QaflNewItem.h"
#include "QaflPalette.h"
#include "QaflType.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/PasswordHealth.h"
#include "core/Totp.h"
#include "gui/DatabaseWidget.h"
#include "gui/MainWindow.h"
#include "gui/PasswordGeneratorWidget.h"
#include "gui/PasswordWidget.h"
#include "gui/TotpSetupDialog.h"
#include "gui/entry/EntryAttachmentsWidget.h"
#include "gui/entry/EntryView.h"
#include "gui/group/GroupView.h"
#include "gui/tag/TagsEdit.h"

#include <QAction>
#include <QApplication>
#include <QCoreApplication>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QScreen>
#include <QScopedValueRollback>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QStyle>
#include <QTextDocument>
#include <QTextEdit>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <memory>
#include <optional>

namespace Qafl::Edit
{
    namespace
    {
        constexpr auto CardProperty = "qaflEntryEditor";
        constexpr auto PreserveSearchProperty = "qaflPreserveSearchAfterEdit";
        DatabaseWidget* forwardingToFullEditor = nullptr;

        bool isTotpKey(const QString& key)
        {
            return key == Totp::ATTRIBUTE_OTP || key == Totp::ATTRIBUTE_SEED || key == Totp::ATTRIBUTE_SETTINGS
                   || key == Totp::KP2_TOTP_SECRET || key == Totp::KP2_TOTP_ALGORITHM || key == Totp::KP2_TOTP_LENGTH
                   || key == Totp::KP2_TOTP_PERIOD;
        }

        class Card : public QWidget
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::Edit::Card)

        public:
            Card(DatabaseWidget* database, QWidget* host, Entry* entry, std::function<void()> openFullEditor)
                : QWidget(host)
                , m_database(database)
                , m_entry(entry)
                , m_group(database->currentGroup())
                , m_openFullEditor(std::move(openFullEditor))
                , m_originalTags(entry->tagList())
            {
                setObjectName("qaflEditCard");
                setAccessibleName(tr("Edit item"));
                m_originalAttributes.copyDataFrom(entry->attributes());

                auto* layout = new QVBoxLayout(this);
                layout->setContentsMargins(0, 0, 0, 0);
                layout->setSpacing(0);

                auto* bar = new QWidget(this);
                bar->setObjectName("qaflEditingBar");
                auto* barLayout = new QHBoxLayout(bar);
                barLayout->setContentsMargins(16, 8, 16, 8);
                barLayout->setSpacing(6);
                auto* heading = new QLabel(tr("Editing"), bar);
                Type::apply(heading, Type::bodyStrong);
                const auto colors = current();
                heading->setStyleSheet(QStringLiteral("color: %1").arg(QColor(colors.accentSubtleText).name()));
                auto barPalette = bar->palette();
                barPalette.setColor(QPalette::Window, QColor(colors.accentSubtle));
                barPalette.setColor(QPalette::WindowText, QColor(colors.accentSubtleText));
                bar->setPalette(barPalette);
                bar->setAutoFillBackground(true);
                barLayout->addWidget(heading, 1);
                auto* cancel = button(tr("Cancel"), "qaflEditCancel", bar);
                auto* save = button(tr("Save"), "qaflEditSave", bar);
                save->setProperty("qaflPrimaryButton", true);
                barLayout->addWidget(cancel);
                barLayout->addWidget(save);
                layout->addWidget(bar);
                connect(cancel, &QPushButton::clicked, this, &Card::retire);
                connect(save, &QPushButton::clicked, this, [this] { saveAndClose(); });

                m_scroll = new QScrollArea(this);
                m_scroll->setFrameShape(QFrame::NoFrame);
                m_scroll->setWidgetResizable(true);
                m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
                m_scroll->setFocusPolicy(Qt::NoFocus);
                m_scroll->viewport()->setAutoFillBackground(false);
                layout->addWidget(m_scroll, 1);

                auto* body = new QWidget(m_scroll);
                auto bodyPalette = body->palette();
                bodyPalette.setColor(QPalette::Window, QColor(colors.bgSurface));
                body->setPalette(bodyPalette);
                body->setAutoFillBackground(true);
                m_scroll->setWidget(body);
                m_body = new QVBoxLayout(body);
                m_body->setContentsMargins(24, 12, 24, 14);
                m_body->setSpacing(8);

                m_title = standardField(tr("Title"), "qaflEditTitle", EntryAttributes::TitleKey);
                Type::apply(m_title, Type::detailTitle);
                m_title->setMinimumHeight(48);

                m_username = standardField(tr("Username"), "qaflEditUsername", EntryAttributes::UserNameKey, true);
                auto* passwordRow = new QHBoxLayout;
                m_password = line(tr("Password"), "qaflEditPassword", entry->password(), true);
                Type::apply(m_password, Type::fieldValueMono);
                passwordRow->addWidget(m_password, 1);
                addReveal(passwordRow, m_password);
                auto* generate = button(tr("Generate"), "qaflEditGenerate", body);
                passwordRow->addWidget(generate);
                m_body->addLayout(field(tr("Password"), m_password, passwordRow));
                connect(generate, &QPushButton::clicked, this, &Card::openGenerator);
                m_strength = new QProgressBar(body);
                m_strength->setObjectName("qaflEditStrength");
                m_strength->setAccessibleName(tr("Password strength"));
                m_strength->setRange(0, 5);
                m_strength->setTextVisible(false);
                m_strength->setFixedHeight(5);
                m_body->addWidget(m_strength);
                connect(m_password, &QLineEdit::textChanged, this, &Card::updateStrength);
                updateStrength();

                m_url = standardField(tr("Website"), "qaflEditWebsite", EntryAttributes::URLKey, true);
                addNotes();

                auto* tagsRow = new QHBoxLayout;
                m_tags = new TagsEdit(body);
                m_tags->setObjectName("qaflEditTags");
                m_tags->setAccessibleName(tr("Tags"));
                m_tags->setMinimumHeight(32);
                m_tags->setMaximumHeight(74);
                m_tags->setProperty("qaflCardTags", isRightToLeft());
                m_tags->tags(m_originalTags);
                m_tags->completion(database->database()->tagList());
                auto* addTag = button(tr("+ Add tag"), "qaflEditAddTag", body);
                tagsRow->addWidget(m_tags, 1);
                tagsRow->addWidget(addTag);
                m_body->addLayout(field(tr("Tags"), m_tags, tagsRow));
                connect(addTag, &QPushButton::clicked, this, [this] {
                    m_tags->setFocus(Qt::OtherFocusReason);
                    m_tags->tags(m_tags->tags());
                });

                m_attributes = new QVBoxLayout;
                m_attributes->setSpacing(8);
                m_body->addLayout(m_attributes);
                for (const auto& key : Layout::visibleCustomAttributes(&m_originalAttributes)) {
                    // TOTP seed and configuration belong to the dedicated setup dialog.
                    if (!isTotpKey(key)) {
                        addAttribute(key, m_originalAttributes.value(key), m_originalAttributes.isProtected(key), false);
                    }
                }

                m_pendingAttachments = new QLabel(body);
                m_pendingAttachments->setTextFormat(Qt::PlainText);
                m_pendingAttachments->setWordWrap(true);
                m_pendingAttachments->hide();
                m_body->addWidget(m_pendingAttachments);

                auto* add = button(tr("Add a field"), "qaflEditAddField", body);
                auto* menu = new QMenu(add);
                menu->setObjectName("qaflEditFieldMenu");
                for (const auto& item : {qMakePair(tr("Text"), false),
                                         qMakePair(tr("Hidden text"), true),
                                         qMakePair(tr("URL"), false),
                                         qMakePair(tr("Email"), false),
                                         qMakePair(tr("Phone"), false),
                                         qMakePair(tr("Date"), false)}) {
                    menu->addAction(item.first, this, [this, item] { addNewAttribute(item.first, item.second); });
                }
                menu->addAction(tr("One-time code (2FA)"), this, &Card::openTotp);
                menu->addAction(tr("Password"), this, [this] { addNewAttribute(tr("Password"), true); });
                menu->addAction(tr("Attach a file"), this, &Card::addAttachment);
                connect(add, &QPushButton::clicked, this, [add, menu] {
                    menu->ensurePolished();
                    const int offset = add->isRightToLeft() ? add->width() - menu->sizeHint().width() : 0;
                    auto position = add->mapToGlobal(QPoint(offset, add->height()));
                    if (position.y() + menu->sizeHint().height() > add->screen()->availableGeometry().bottom()) {
                        position.setY(add->mapToGlobal(QPoint()).y() - menu->sizeHint().height());
                    }
                    menu->popup(position);
                });
                m_body->addWidget(add, 0, Qt::AlignLeading);

                const auto moreText = tr("More: Auto-Type, attachments, history, expiry");
                auto* more = new QLabel(QStringLiteral("<a href=\"editor\">%1</a>").arg(moreText.toHtmlEscaped()), body);
                more->setObjectName("qaflEditMore");
                more->setAccessibleName(moreText);
                more->setTextInteractionFlags(Qt::LinksAccessibleByKeyboard | Qt::LinksAccessibleByMouse);
                more->setFocusPolicy(Qt::StrongFocus);
                more->setWordWrap(true);
                more->setMinimumHeight(28);
                m_body->addWidget(more);
                m_body->addStretch(1);
                connect(more, &QLabel::linkActivated, this, [this] {
                    auto open = m_openFullEditor;
                    const auto database = m_database;
                    if (m_entry && allowLeaving() && m_entry) {
                        const QScopedValueRollback forward(forwardingToFullEditor, database);
                        open();
                    }
                });
                connect(database, &DatabaseWidget::databaseLockRequested, this, &Card::closePopups);
                connect(database, &QStackedWidget::currentChanged, this, [this] {
                    if (!m_database->isEntryViewActive()) {
                        retire();
                    }
                });
                connect(entry, &QObject::destroyed, this, &Card::retire);
                qApp->installEventFilter(this);
                rebuildTabOrder();
            }

            Entry* entry() const
            {
                return m_entry;
            }

            Group* group() const
            {
                return m_group;
            }

            void focusTitle()
            {
                m_title->setFocus(Qt::OtherFocusReason);
            }

            bool moveFocus(bool next)
            {
                auto* focused = QApplication::focusWidget();
                if (!focused || !isAncestorOf(focused)) {
                    return false;
                }
                QList<QWidget*> order;
                collectTabWidgets(layout(), order);
                const auto index = order.indexOf(focused);
                if (index < 0) {
                    return false;
                }
                for (auto pos = index + (next ? 1 : -1); pos >= 0 && pos < order.size(); pos += next ? 1 : -1) {
                    auto* candidate = order[pos];
                    if (candidate->isVisible() && candidate->isEnabled()) {
                        candidate->setFocus(next ? Qt::TabFocusReason : Qt::BacktabFocusReason);
                        return true;
                    }
                }
                return false;
            }

            bool isModified() const
            {
                return m_entry && (m_title->text() != original(EntryAttributes::TitleKey)
                                   || m_username->text() != original(EntryAttributes::UserNameKey)
                                   || m_password->text() != original(EntryAttributes::PasswordKey)
                                   || m_url->text() != original(EntryAttributes::URLKey) || notes() != originalNotes()
                                   || m_tags->tags() != m_originalTags || attributesChanged()
                                   || (m_attachments && *m_attachments != *m_entry->attachments()));
            }

            bool allowLeaving()
            {
                if (m_prompt || m_committing || m_pickingAttachment) {
                    return false;
                }
                if (!isModified()) {
                    retire();
                    return true;
                }

                QMessageBox prompt(QMessageBox::Question,
                                   tr("Unsaved changes"),
                                   {},
                                   QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel,
                                   m_database);
                prompt.setObjectName("qaflEditUnsaved");
                prompt.setTextFormat(Qt::PlainText);
                const auto colors = current();
                prompt.setStyleSheet(QStringLiteral("QMessageBox#qaflEditUnsaved { background-color: %1;"
                                                    " border: 1px solid %2; border-radius: 10px; }")
                                         .arg(QColor(colors.bgSurface).name(), QColor(colors.borderStrong).name()));
                const auto title = m_originalAttributes.isProtected(EntryAttributes::TitleKey)
                                       ? QString()
                                       : original(EntryAttributes::TitleKey);
                prompt.setText(title.isEmpty() ? tr("Save changes to this item?")
                                               : tr("Save changes to %1?").arg(title));
                prompt.setDefaultButton(QMessageBox::Save);
                prompt.setEscapeButton(QMessageBox::Cancel);
                connect(m_database, &DatabaseWidget::databaseLockRequested, &prompt, &QDialog::reject);
                const QScopedValueRollback prompting(m_prompt, true);
                const auto result = prompt.exec();
                if (result == QMessageBox::Save) {
                    return saveAndClose();
                }
                if (result == QMessageBox::Discard) {
                    retire();
                    return true;
                }
                if (m_lastEditorFocus && !m_retired) {
                    m_lastEditorFocus->setFocus(Qt::OtherFocusReason);
                }
                return false;
            }

            void retire()
            {
                if (m_retired) {
                    return;
                }
                m_retired = true;
                m_database->setProperty(CardProperty, {});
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
                m_totpDraft.reset();
                if (m_attachments) {
                    m_attachments->clear();
                }
                m_pendingAttachments->clear();
                m_tags->tags({});
                Layout::showEntryEditor(m_database, nullptr);
                deleteLater();
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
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
                if (!widget || widget->window() != window() || QApplication::activeModalWidget()
                    || QApplication::activePopupWidget()) {
                    return false;
                }
                const auto* key = static_cast<QKeyEvent*>(event);
                const bool save = key->matches(QKeySequence::Save);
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

        private:
            struct AttributeRow
            {
                QWidget* widget;
                QString key;
                QLineEdit* name;
                QLineEdit* lineValue;
                QTextEdit* textValue;
                bool protectedValue;

                QString nameValue() const
                {
                    return name ? name->text().trimmed() : key;
                }

                QString value() const
                {
                    return lineValue ? lineValue->text() : textValue->toPlainText();
                }
            };

            QString original(const QString& key) const
            {
                return m_originalAttributes.value(key);
            }

            static QPushButton* button(const QString& text, const char* name, QWidget* parent)
            {
                auto* control = new QPushButton(text, parent);
                if (name) {
                    control->setObjectName(QString::fromLatin1(name));
                }
                control->setAccessibleName(text);
                control->setProperty("qaflSecondaryButton", true);
                return control;
            }

            QLineEdit* line(const QString& label, const char* name, const QString& text, bool ltr = false)
            {
                auto* edit = new QLineEdit(m_body->parentWidget());
                edit->setObjectName(QString::fromLatin1(name));
                edit->setAccessibleName(label);
                edit->setText(text);
                edit->setMinimumHeight(30);
                if (ltr) {
                    edit->setLayoutDirection(Qt::LeftToRight);
                    edit->setAlignment(Qt::AlignLeft);
                }
                return edit;
            }

            static QVBoxLayout* field(const QString& text, QWidget* value, QLayout* row)
            {
                auto* layout = new QVBoxLayout;
                layout->setSpacing(3);
                auto* label = new QLabel(text, value->parentWidget());
                label->setTextFormat(Qt::PlainText);
                label->setAlignment(Qt::AlignVCenter | Qt::AlignAbsolute
                                    | (label->isRightToLeft() ? Qt::AlignRight : Qt::AlignLeft));
                label->setBuddy(value);
                Type::apply(label, Type::fieldLabel);
                layout->addWidget(label);
                layout->addLayout(row);
                return layout;
            }

            QLineEdit* standardField(const QString& label, const char* name, const QString& key, bool ltr = false)
            {
                auto* edit = line(label, name, original(key), ltr);
                auto* row = new QHBoxLayout;
                row->addWidget(edit, 1);
                if (m_originalAttributes.isProtected(key)) {
                    addReveal(row, edit);
                }
                m_body->addLayout(field(label, edit, row));
                return edit;
            }

            static void addReveal(QHBoxLayout* row, QLineEdit* edit)
            {
                edit->setEchoMode(QLineEdit::Password);
                auto* show = button(tr("Show"), nullptr, edit->parentWidget());
                show->setCheckable(true);
                show->setAccessibleName(tr("Show %1").arg(edit->accessibleName()));
                row->addWidget(show);
                connect(show, &QPushButton::toggled, edit, [show, edit](bool visible) {
                    edit->setEchoMode(visible ? QLineEdit::Normal : QLineEdit::Password);
                    show->setText(visible ? tr("Hide") : tr("Show"));
                    show->setAccessibleName((visible ? tr("Hide %1") : tr("Show %1")).arg(edit->accessibleName()));
                });
            }

            QTextEdit* textEdit(const QString& label, const char* name, const QString& text)
            {
                auto* edit = new QTextEdit(m_body->parentWidget());
                edit->setObjectName(QString::fromLatin1(name));
                edit->setAccessibleName(label);
                edit->setAcceptRichText(false);
                edit->setTabChangesFocus(true);
                edit->setPlainText(text);
                const auto colors = current();
                edit->setStyleSheet(QStringLiteral("QTextEdit { border: 1px solid %1; border-radius: 5px;"
                                                  " background: %2; padding: 3px; }"
                                                  "QTextEdit:focus { border: 2px solid %3; padding: 2px; }")
                                        .arg(QColor(colors.borderInput).name(),
                                             QColor(colors.bgSurface).name(),
                                             QColor(colors.accent).name()));
                return edit;
            }

            void addNotes()
            {
                auto* row = new QHBoxLayout;
                const bool protectedNotes = m_originalAttributes.isProtected(EntryAttributes::NotesKey);
                m_notes = textEdit(tr("Notes"), "qaflEditNotes", protectedNotes ? QString() : originalNotes());
                row->addWidget(m_notes, 1);
                const auto resizeNotes = [this] {
                    const int lineHeight = m_notes->fontMetrics().lineSpacing();
                    m_notes->setFixedHeight(qBound(54, (m_notes->document()->blockCount() + 1) * lineHeight + 10, 160));
                };
                connect(m_notes, &QTextEdit::textChanged, this, resizeNotes);
                resizeNotes();
                if (protectedNotes) {
                    auto* show = button(tr("Show"), nullptr, m_notes->parentWidget());
                    show->setAccessibleName(tr("Show %1").arg(tr("Notes")));
                    show->setCheckable(true);
                    row->addWidget(show, 0, Qt::AlignTop);
                    m_notes->setPlaceholderText(QStringLiteral("••••••"));
                    m_notes->setReadOnly(true);
                    connect(show, &QPushButton::toggled, this, [this, show](bool visible) {
                        if (visible) {
                            m_notes->setPlainText(m_hiddenNotes ? *m_hiddenNotes : originalNotes());
                        } else {
                            m_hiddenNotes = m_notes->toPlainText();
                            m_notes->setPlainText({});
                        }
                        m_notes->setReadOnly(!visible);
                        show->setText(visible ? tr("Hide") : tr("Show"));
                        show->setAccessibleName((visible ? tr("Hide %1") : tr("Show %1")).arg(tr("Notes")));
                    });
                }
                m_body->addLayout(field(tr("Notes"), m_notes, row));
            }

            QString originalNotes() const
            {
                auto value = original(EntryAttributes::NotesKey);
                return value.replace(QStringLiteral("\r\n"), QStringLiteral("\n")).replace(u'\r', u'\n');
            }

            QString notes() const
            {
                return m_notes->isReadOnly() ? (m_hiddenNotes ? *m_hiddenNotes : originalNotes())
                                            : m_notes->toPlainText();
            }

            void addAttribute(const QString& key, const QString& value, bool protect, bool newField)
            {
                auto* widget = new QWidget(m_body->parentWidget());
                auto* row = new QHBoxLayout(widget);
                row->setContentsMargins(0, 0, 0, 0);
                auto* fields = new QVBoxLayout;
                fields->setSpacing(3);
                auto* valueRow = new QHBoxLayout;
                QLineEdit* name = nullptr;
                if (newField) {
                    name = line(tr("Field name"), "qaflEditAttributeName", key);
                    fields->addWidget(name);
                }
                QLineEdit* lineValue = nullptr;
                QTextEdit* textValue = nullptr;
                QWidget* valueWidget = nullptr;
                if (protect || !value.contains(u'\n')) {
                    lineValue = line(tr("Field value"), "qaflEditAttributeValue", value);
                    valueWidget = lineValue;
                    valueRow->addWidget(lineValue, 1);
                    if (protect) {
                        Type::apply(lineValue, Type::fieldValueMono);
                        addReveal(valueRow, lineValue);
                    }
                } else {
                    textValue = textEdit(tr("Field value"), "qaflEditAttributeValue", value);
                    textValue->setFixedHeight(54);
                    valueWidget = textValue;
                    valueRow->addWidget(textValue, 1);
                }
                if (newField) {
                    fields->addLayout(valueRow);
                } else {
                    fields->addLayout(field(key, valueWidget, valueRow));
                }
                auto* remove = button(QStringLiteral("✕"), "qaflEditRemoveAttribute", widget);
                remove->setAccessibleName(tr("Remove field"));
                remove->setToolTip(tr("Remove field"));
                row->addLayout(fields, 1);
                row->addWidget(remove, 0, Qt::AlignBottom);
                m_attributes->addWidget(widget);
                m_rows.append({widget, key, name, lineValue, textValue, protect});
                connect(remove, &QPushButton::clicked, this, [this, widget, lineValue, textValue] {
                    m_rows.removeIf([widget](const AttributeRow& row) { return row.widget == widget; });
                    widget->hide();
                    if (lineValue) {
                        lineValue->setText({});
                    }
                    if (textValue) {
                        textValue->setPlainText({});
                    }
                    widget->deleteLater();
                    rebuildTabOrder();
                });
                if (name) {
                    rebuildTabOrder();
                    name->setFocus(Qt::OtherFocusReason);
                    name->selectAll();
                    m_scroll->ensureWidgetVisible(name);
                }
            }

            void addNewAttribute(const QString& label, bool protect)
            {
                QString key = label;
                for (int suffix = 2; !nameAvailable(key); ++suffix) {
                    key = tr("%1 %2").arg(label).arg(suffix);
                }
                addAttribute(key, {}, protect, true);
            }

            bool nameAvailable(const QString& key) const
            {
                return !m_originalAttributes.contains(key)
                       && std::none_of(m_rows.cbegin(), m_rows.cend(), [&key](const AttributeRow& row) {
                              return row.nameValue() == key;
                          });
            }

            bool attributesChanged() const
            {
                int originalCount = 0;
                for (const auto& key : Layout::visibleCustomAttributes(&m_originalAttributes)) {
                    if (isTotpKey(key)) {
                        if (m_totpDraft && (m_totpDraft->attributes()->contains(key) != m_originalAttributes.contains(key)
                                            || m_totpDraft->attributes()->value(key) != original(key))) {
                            return true;
                        }
                    } else {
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
                return originalCount != m_rows.size()
                       || std::any_of(m_rows.cbegin(), m_rows.cend(), [this](const AttributeRow& row) {
                              auto value = original(row.key);
                              if (row.textValue) {
                                  value.replace(QStringLiteral("\r\n"), QStringLiteral("\n")).replace(u'\r', u'\n');
                              }
                              return row.name || row.value() != value;
                          });
            }

            bool collectAttributes(EntryAttributes& attributes)
            {
                attributes.copyDataFrom(&m_originalAttributes);
                for (const auto& key : Layout::visibleCustomAttributes(&attributes)) {
                    if (!isTotpKey(key) || m_totpDraft) {
                        attributes.remove(key);
                    }
                }
                if (m_totpDraft) {
                    const auto* totp = m_totpDraft->attributes();
                    for (const auto& key : totp->customKeys()) {
                        if (isTotpKey(key)) {
                            attributes.set(key, totp->value(key), totp->isProtected(key));
                        }
                    }
                }
                for (const auto& row : m_rows) {
                    const auto key = row.nameValue();
                    if (row.name && (key.isEmpty() || attributes.contains(key)
                                     || EntryAttributes::isDefaultAttribute(key)
                                     || EntryAttributes::isPasskeyAttribute(key) || isTotpKey(key)
                                     || key == NewItem::TypeAttribute)) {
                        row.name->setFocus(Qt::OtherFocusReason);
                        m_scroll->ensureWidgetVisible(row.name);
                        QMessageBox::warning(this, tr("Field name"), tr("Enter a unique field name."));
                        return false;
                    }
                    auto value = row.value();
                    if (row.textValue && !row.textValue->document()->isModified()) {
                        value = original(row.key);
                    }
                    attributes.set(key, value, row.protectedValue);
                }
                return true;
            }

            bool saveAndClose()
            {
                if (m_retired || m_committing || !m_entry) {
                    return false;
                }
                if (!isModified()) {
                    retire();
                    return true;
                }
                const QScopedValueRollback committing(m_committing, true);
                EntryAttributes attributes;
                if (!collectAttributes(attributes) || !m_entry || m_retired) {
                    return false;
                }
                static const QRegularExpression newline(QStringLiteral("(?:\\r?\\n|\\r)"));
                auto tags = m_tags->tags();
                tags.removeDuplicates();
                auto* entry = m_entry.data();
                entry->beginUpdate();
                entry->attributes()->copyCustomKeysFrom(&attributes);
                if (m_attachments) {
                    entry->attachments()->copyDataFrom(m_attachments.get());
                }
                entry->setTitle(m_title->text().replace(newline, QStringLiteral(" ")));
                entry->setUsername(m_username->text().replace(newline, QStringLiteral(" ")));
                entry->setUrl(m_url->text().replace(newline, QStringLiteral(" ")));
                entry->setPassword(m_password->text());
                entry->setTags(tags.join(u';'));
                entry->setNotes(notes());
                const bool changed = entry->endUpdate();
                if (changed && m_database->isSearchActive() && m_database->currentSelectedEntry() == entry) {
                    m_database->setProperty(PreserveSearchProperty, true);
                }
                retire();
                return true;
            }

            void updateStrength()
            {
                const auto value = m_password->text();
                const auto quality = PasswordHealth(value).quality();
                const auto colors = current();
                const auto strengthColor = quality >= PasswordHealth::Quality::Good
                                               ? colors.success
                                               : (quality == PasswordHealth::Quality::Weak ? colors.warning : colors.danger);
                m_strength->setValue(value.isEmpty() ? 0 : static_cast<int>(quality) + 1);
                m_strength->setStyleSheet(
                    QStringLiteral("QProgressBar { border: 0; border-radius: 2px; background: %1; }"
                                   "QProgressBar::chunk { border-radius: 2px; background: %2; }")
                        .arg(QColor(colors.bgControl).name(), QColor(strengthColor).name()));
            }

            void openGenerator()
            {
                auto* generator = PasswordGeneratorWidget::popupGenerator(this);
                m_generator = generator;
                generator->setPasswordVisible(false);
                generator->setPasswordLength(m_password->text().size());
                connect(generator, &PasswordGeneratorWidget::appliedPassword, this, [this](const QString& password) {
                    m_password->setText(password);
                });
                connect(generator, &PasswordGeneratorWidget::closed, this, [this, generator] {
                    if (auto* field = generator->findChild<PasswordWidget*>(QStringLiteral("editNewPassword"))) {
                        field->setShowPassword(false);
                        field->clear();
                    }
                    generator->hide();
                    m_generator.clear();
                });
            }

            void openTotp()
            {
                if (!m_totpDraft) {
                    m_totpDraft = std::make_unique<Entry>();
                    for (const auto& key : m_originalAttributes.customKeys()) {
                        if (isTotpKey(key)) {
                            m_totpDraft->attributes()->set(key, original(key), m_originalAttributes.isProtected(key));
                        }
                    }
                }
                // The upstream dialog uses these values to label the OTP URI.
                if (!m_originalAttributes.isProtected(EntryAttributes::TitleKey)) {
                    m_totpDraft->setTitle(m_title->text());
                }
                if (!m_originalAttributes.isProtected(EntryAttributes::UserNameKey)) {
                    m_totpDraft->setUsername(m_username->text());
                }
                auto* dialog = new TotpSetupDialog(this, m_totpDraft.get());
                m_totpDialog = dialog;
                if (auto* seed = dialog->findChild<QLineEdit*>(QStringLiteral("seedEdit"))) {
                    seed->setEchoMode(QLineEdit::Password);
                    connect(dialog, &QDialog::finished, seed, [seed] { seed->setText({}); });
                }
                dialog->open();
            }

            void addAttachment()
            {
                if (!m_attachments) {
                    m_attachments = std::make_unique<EntryAttachments>();
                    m_attachments->copyDataFrom(m_entry->attachments());
                }
                auto* picker = new EntryAttachmentsWidget(this);
                picker->hide();
                picker->linkAttachments(m_attachments.get());
                connect(picker, &EntryAttachmentsWidget::errorOccurred, this, [this](const QString& error) {
                    QMessageBox::warning(this, tr("Attach a file"), error);
                });
                const QScopedValueRollback picking(m_pickingAttachment, true);
                QMetaObject::invokeMethod(picker, "insertAttachments");
                delete picker;
                if (m_entry && !m_retired && *m_attachments != *m_entry->attachments()) {
                    m_pendingAttachments->setText(tr("Attachments will be saved with this item."));
                    m_pendingAttachments->show();
                }
            }

            void closePopups()
            {
                if (m_generator) {
                    m_generator->close();
                }
                if (m_totpDialog) {
                    m_totpDialog->close();
                }
            }

            void rebuildTabOrder()
            {
                QList<QWidget*> order;
                collectTabWidgets(layout(), order);
                for (int index = 1; index < order.size(); ++index) {
                    QWidget::setTabOrder(order[index - 1], order[index]);
                }
            }

            void collectTabWidgets(QLayout* layout, QList<QWidget*>& order) const
            {
                for (int index = 0; index < layout->count(); ++index) {
                    auto* item = layout->itemAt(index);
                    if (auto* nested = item->layout()) {
                        collectTabWidgets(nested, order);
                    } else if (auto* widget = item->widget()) {
                        if (widget == m_scroll) {
                            collectTabWidgets(m_body, order);
                        } else if (widget->focusPolicy() & Qt::TabFocus) {
                            order.append(widget);
                        } else if (widget->layout()) {
                            collectTabWidgets(widget->layout(), order);
                        }
                    }
                }
            }

            void focusNextField(QWidget* current)
            {
                QList<QWidget*> order;
                collectTabWidgets(m_body, order);
                for (int index = order.indexOf(current) + 1; index < order.size(); ++index) {
                    auto* next = order[index];
                    if (next->isVisibleTo(this) && (qobject_cast<QLineEdit*>(next) || qobject_cast<QTextEdit*>(next)
                                                    || next == m_tags)) {
                        next->setFocus(Qt::TabFocusReason);
                        m_scroll->ensureWidgetVisible(next);
                        return;
                    }
                }
                focusTitle();
            }

            DatabaseWidget* const m_database;
            const QPointer<Entry> m_entry;
            const QPointer<Group> m_group;
            const std::function<void()> m_openFullEditor;
            EntryAttributes m_originalAttributes;
            const QStringList m_originalTags;
            std::optional<QString> m_hiddenNotes;
            std::unique_ptr<Entry> m_totpDraft;
            std::unique_ptr<EntryAttachments> m_attachments;
            QPointer<PasswordGeneratorWidget> m_generator;
            QPointer<TotpSetupDialog> m_totpDialog;
            QPointer<QWidget> m_lastEditorFocus;
            QList<AttributeRow> m_rows;
            QScrollArea* m_scroll = nullptr;
            QVBoxLayout* m_body = nullptr;
            QVBoxLayout* m_attributes = nullptr;
            QLineEdit* m_title = nullptr;
            QLineEdit* m_username = nullptr;
            QLineEdit* m_password = nullptr;
            QLineEdit* m_url = nullptr;
            QTextEdit* m_notes = nullptr;
            TagsEdit* m_tags = nullptr;
            QProgressBar* m_strength = nullptr;
            QLabel* m_pendingAttachments = nullptr;
            bool m_prompt = false;
            bool m_retired = false;
            bool m_committing = false;
            bool m_pickingAttachment = false;
        };

        Card* editor(const DatabaseWidget* database)
        {
            return database ? static_cast<Card*>(database->property(CardProperty).value<QObject*>()) : nullptr;
        }
    }

    bool beginInPlace(DatabaseWidget* database, Entry* entry, std::function<void()> openFullEditor)
    {
        if (forwardingToFullEditor == database || !database->isEntryViewActive()) {
            return false;
        }
        if (auto* card = editor(database)) {
            if (card->entry() == entry) {
                card->focusTitle();
                return true;
            }
            if (!card->allowLeaving()) {
                return true;
            }
        }
        database->entryView()->setCurrentEntry(entry);
        if (database->currentSelectedEntry() != entry) {
            return false;
        }
        if (auto* host = Layout::entryEditorHost(database, entry)) {
            auto* card = new Card(database, host, entry, std::move(openFullEditor));
            database->setProperty(CardProperty, QVariant::fromValue(static_cast<QObject*>(card)));
            Layout::showEntryEditor(database, card);
            card->focusTitle();
            return true;
        }
        return false;
    }

    bool isEditing(const DatabaseWidget* database)
    {
        return editor(database);
    }

    bool isModified(const DatabaseWidget* database)
    {
        const auto* card = editor(database);
        return card && card->isModified();
    }

    bool deferSearchRefresh(DatabaseWidget* database)
    {
        const bool preserveSelection = database->property(PreserveSearchProperty).toBool();
        if (preserveSelection) {
            database->setProperty(PreserveSearchProperty, {});
        }
        return isEditing(database) || preserveSelection;
    }

    bool moveFocus(DatabaseWidget* database, bool next)
    {
        auto* card = editor(database);
        return card && card->moveFocus(next);
    }

    bool allowLeaving(DatabaseWidget* database)
    {
        auto* card = editor(database);
        return !card || card->allowLeaving();
    }

    bool allowEntrySelection(DatabaseWidget* database, Entry* entry)
    {
        auto* card = editor(database);
        if (!card || entry == card->entry()) {
            return true;
        }
        if (!card->entry() || card->allowLeaving()) {
            return true;
        }
        auto* view = database->entryView();
        const QSignalBlocker blocked(view->selectionModel());
        view->setCurrentEntry(card->entry());
        view->viewport()->update();
        return false;
    }

    bool allowGroupSelection(DatabaseWidget* database)
    {
        auto* card = editor(database);
        if (!card) {
            return true;
        }
        if (database->currentGroup() != card->group() && card->allowLeaving()) {
            return true;
        }
        auto* view = database->groupView();
        const QSignalBlocker blocked(view->selectionModel());
        view->setCurrentGroup(card->group());
        view->viewport()->update();
        return false;
    }

    bool allowSettings(DatabaseWidget* database, MainWindow* window)
    {
        if (allowLeaving(database)) {
            return true;
        }
        if (auto* action = window->findChild<QAction*>(QStringLiteral("actionSettings"))) {
            const QSignalBlocker blocker(action);
            action->setChecked(false);
        }
        return false;
    }

    void clear(DatabaseWidget* database)
    {
        database->setProperty(PreserveSearchProperty, {});
        if (auto* card = editor(database)) {
            card->retire();
        }
    }
}
