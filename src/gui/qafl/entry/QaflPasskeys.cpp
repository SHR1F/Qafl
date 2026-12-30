/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "gui/qafl/entry/QaflPasskeys.h"

#include "core/Database.h"
#include "core/Entry.h"
#include "core/EntryAttributes.h"
#include "core/Group.h"
#include "gui/DatabaseWidget.h"
#include "gui/Icons.h"
#include "gui/MainWindow.h"
#include "gui/passkeys/PasskeyExporter.h"
#include "gui/passkeys/PasskeyImporter.h"
#include "gui/qafl/entry/QaflEditWidgets_p.h"
#include "gui/qafl/shell/QaflCommandPalette.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/qafl/windows/QaflWindowForm.h"
#include "gui/styles/qafl/QaflIcons.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflNote.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflRows.h"
#include "gui/styles/qafl/QaflSheet.h"

#include <QCoreApplication>
#include <QDialog>
#include <QPointer>
#include <QPushButton>
#include <QVBoxLayout>

#include <algorithm>

namespace Qafl::Passkeys
{
    using Edit::detail::GhostButton;

    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::Passkeys)
        };

        class Window final : public QDialog
        {
        public:
            explicit Window(DatabaseWidget* vault)
                : QDialog(vault->window())
                , m_vault(vault)
            {
                setObjectName(QStringLiteral("qaflPasskeys"));
                Sheet::deleteAfterUse(this);
                setProperty("qaflSheetRoom", 500);
                Windows::Form form(this, Text::tr("Passkeys"));
                m_told = form.say({});
                m_told->setObjectName(QStringLiteral("qaflPasskeysTold"));

                m_rows = new RowList(this);
                form.add(m_rows);
                auto* note = new Note(this);
                note->set(Note::Kind::Warning,
                          QStringLiteral("dialog-warning"),
                          Text::tr("A copy of a passkey can sign in as you"),
                          Text::tr("Keep the file only as long as you need it."));
                m_note = note;
                form.add(note);

                auto* close = new QPushButton(Text::tr("Close"), this);
                connect(close, &QPushButton::clicked, this, &QDialog::accept);
                form.endWith(nullptr, {close}, nullptr);

                connect(vault, &DatabaseWidget::databaseLockRequested, this, &QDialog::reject);
                connect(vault, &DatabaseWidget::databaseModified, this, &Window::refresh);
                refresh();
            }

        private:
            void refresh()
            {
                if (!m_vault || m_vault->isLocked()) {
                    return;
                }
                m_rows->clearRows();
                const auto found = all(m_vault->database().data());
                m_told->setText(found.isEmpty() ? Text::tr("No passkeys yet. When a website offers one, Qafl can keep it for you.")
                                                : Text::tr("They sign you in without a password. %n saved here.", nullptr, int(found.size())));
                m_note->setVisible(!found.isEmpty());
                for (auto* entry : found) {
                    addRow(entry);
                }
                auto* import = new ListRow(m_rows);
                import->setObjectName(QStringLiteral("qaflPasskeysImport"));
                import->setGlyph(QStringLiteral("document-import"));
                import->setWords(Text::tr("Bring a passkey from a file"));
                import->setEnd(ListRow::End::Arrow);
                connect(import, &QAbstractButton::clicked, this, [this] {
                    // The vault owns what opens from here, so locking closes it too.
                    if (m_vault) {
                        auto vault = m_vault->database();
                        PasskeyImporter(m_vault).importPasskey(vault);
                    }
                });
                m_rows->addRow(import);
            }

            void addRow(Entry* entry)
            {
                auto* row = new ListRow(m_rows);
                row->setObjectName(QStringLiteral("qaflPasskeyRow"));
                row->setPicture(IconTheme::entryIconPixmap(entry, IconSize::Large, row, Metrics::s(32)));
                const auto site = entry->attributes()->value(EntryAttributes::KPEX_PASSKEY_RELYING_PARTY);
                const auto name = entry->attributes()->value(EntryAttributes::KPEX_PASSKEY_USERNAME);
                row->setWords(entry->title().isEmpty() ? site : entry->title(),
                              name.isEmpty() ? isolateLtr(site) : isolateLtr(site) + QStringLiteral(" · ") + isolateLtr(name));
                auto* copy = new GhostButton(row, [] {
                    return icons()->icon(QStringLiteral("document-export"), true, QColor(current().textSecondary));
                });
                copy->setObjectName(QStringLiteral("qaflPasskeyCopy"));
                copy->setToolTip(Text::tr("Save a copy as a file"));
                copy->setAccessibleName(Text::tr("Save a copy of %1 as a file").arg(isolateBidi(entry->title())));
                row->setControl(copy);
                connect(copy, &QToolButton::clicked, this, [this, entry = QPointer<Entry>(entry)] {
                    if (entry && m_vault) {
                        PasskeyExporter(m_vault).showExportDialog({entry.data()});
                    }
                });
                connect(row, &QAbstractButton::clicked, this, [this, entry = QPointer<Entry>(entry)] {
                    accept();
                    if (entry && m_vault) {
                        QaflCommandPalette::showItem(qobject_cast<MainWindow*>(m_vault->window()), m_vault, entry);
                    }
                });
                m_rows->addRow(row);
            }

            QPointer<DatabaseWidget> m_vault;
            QLabel* m_told = nullptr;
            RowList* m_rows = nullptr;
            Note* m_note = nullptr;
        };
    } // namespace

    QList<Entry*> all(const Database* vault)
    {
        QList<Entry*> found;
        if (vault && vault->rootGroup()) {
            for (auto* entry : vault->rootGroup()->entriesRecursive()) {
                if (entry->hasPasskey() && !entry->isRecycled()) {
                    found.append(entry);
                }
            }
        }
        std::sort(found.begin(), found.end(), [](const Entry* left, const Entry* right) {
            return QString::localeAwareCompare(left->title(), right->title()) < 0;
        });
        return found;
    }

    void open(DatabaseWidget* vault)
    {
        if (vault && !vault->isLocked()) {
            (new Window(vault))->open();
        }
    }
} // namespace Qafl::Passkeys
