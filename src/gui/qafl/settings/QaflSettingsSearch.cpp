/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gui/qafl/settings/QaflSentence.h"
#include "gui/qafl/settings/QaflSettingsPages_p.h"
#include "gui/styles/qafl/QaflRows.h"

#include <QAbstractButton>
#include <QComboBox>
#include <QLabel>
#include <QListWidget>
#include <QScrollBar>
#include <QSet>
#include <QStackedWidget>

namespace Qafl::SettingsPages
{
    namespace
    {
        // Settings search folds case and Arabic spelling variants, so "اعدادات" finds "إعدادات"
        // and a word with or without short vowels matches the same row.
        QString foldForSearch(const QString& text)
        {
            QString folded = text.toCaseFolded();
            QString out;
            out.reserve(folded.size());
            for (const QChar ch : std::as_const(folded)) {
                const char16_t u = ch.unicode();
                if ((u >= 0x064B && u <= 0x0652) || u == 0x0640 || u == 0x0670) {
                    continue; // short vowels, tatweel, superscript alef
                }
                switch (u) {
                case 0x0622: case 0x0623: case 0x0625: case 0x0671: out.append(QChar(0x0627)); break; // alef forms
                case 0x0629: out.append(QChar(0x0647)); break; // taa marbuta -> haa
                case 0x0649: out.append(QChar(0x064A)); break; // alef maqsura -> yaa
                default: out.append(ch); break;
                }
            }
            return out;
        }

        bool is(const QWidget* widget, const char* property)
        {
            return widget->property(property).toBool();
        }

        void addWords(const QWidget* widget, QStringList& words)
        {
            if (const auto* button = qobject_cast<const QAbstractButton*>(widget)) {
                words << button->text();
            } else if (const auto* label = qobject_cast<const QLabel*>(widget)) {
                words << label->text();
            } else if (const auto* choice = qobject_cast<const QComboBox*>(widget)) {
                for (int i = 0; i < choice->count(); ++i) {
                    words << choice->itemText(i);
                }
            } else if (const auto* sentence = dynamic_cast<const Sentence*>(widget)) {
                words << sentence->words();
            }
            if (widget->focusPolicy() != Qt::NoFocus) {
                words << widget->accessibleName() << widget->accessibleDescription();
            }
        }

        // Everything that can be read in a widget. Rows answer for themselves, unless their words are wanted too.
        void addWordsIn(const QWidget* root, QStringList& words, bool withRows = false)
        {
            addWords(root, words);
            for (const auto* object : root->children()) {
                const auto* child = qobject_cast<const QWidget*>(object);
                if (child && (withRows || !is(child, "qaflSettingsRow"))) {
                    addWordsIn(child, words, withRows);
                }
            }
        }

        QString joined(const QStringList& words)
        {
            return foldForSearch(words.join(QLatin1Char('\n')));
        }
    } // namespace

    namespace detail
    {
        bool SettingsController::onExtraPage(const QWidget* widget) const
        {
            return std::any_of(m_advancedExtras.cbegin(), m_advancedExtras.cend(), [widget](const auto& extra) {
                return extra && extra->isAncestorOf(widget);
            });
        }

        void SettingsController::buildSearchIndex()
        {
            m_searchIndex.clear();
            for (int page = 0; page < m_stack->count() && page < m_categories->count(); ++page) {
                for (auto* section : m_stack->widget(page)->findChildren<QWidget*>()) {
                    // What is on a page behind a row is found through that row.
                    if (!is(section, "qaflSettingsSectionContainer") || onExtraPage(section)) {
                        continue;
                    }
                    const auto* heading = section->findChild<QLabel*>(QStringLiteral("qaflSettingsSectionHeading"),
                                                                      Qt::FindDirectChildrenOnly);
                    for (auto* row : section->findChildren<QWidget*>()) {
                        if (!is(row, "qaflSettingsRow")) {
                            continue;
                        }
                        QStringList words{heading ? heading->text() : QString()};
                        addWordsIn(row, words);
                        // A row that opens a page answers for what is on that page.
                        if (const auto* opened = qobject_cast<QWidget*>(row->property("qaflOpensPage").value<QObject*>())) {
                            addWordsIn(opened, words, true);
                        }
                        m_searchIndex.append({page, section, row, joined(words)});
                    }
                    QStringList words;
                    addWordsIn(section, words);
                    m_searchIndex.append({page, section, nullptr, joined(words)});
                }
            }
        }

        void SettingsController::applySearchFilter(const QString& rawQuery)
        {
            const QString query = foldForSearch(rawQuery.trimmed());
            const bool searching = !query.isEmpty();
            if (searching && !m_searching) {
                showAdvancedSubPage(nullptr, m_categories->item(AdvancedPage)->text());
                buildSearchIndex(); // when a search begins, because the words on some rows change
            }
            m_searching = searching;

            QSet<QWidget*> sections;
            QSet<int> pages;
            const auto find = [&](const SearchEntry& entry) {
                sections.insert(entry.section);
                pages.insert(entry.pageIndex);
                // Settings that wait for a switch are of no use without it.
                if (auto* needed = qobject_cast<QWidget*>(entry.section->property("qaflNeedsSection").value<QObject*>())) {
                    sections.insert(needed);
                }
            };
            for (const auto& entry : std::as_const(m_searchIndex)) {
                if (!entry.section || is(entry.section, "qaflBaseHidden")) {
                    continue;
                }
                const bool found = !searching || entry.words.contains(query)
                                   || foldForSearch(m_categories->item(entry.pageIndex)->text()).contains(query);
                if (!entry.row) {
                    if (found) {
                        find(entry);
                    }
                    continue;
                }
                const bool shown = found && !is(entry.row, "qaflBaseHidden");
                entry.row->setProperty("qaflFilteredOut", !found);
                entry.row->setVisible(shown);
                if (shown) {
                    find(entry);
                }
            }
            for (const auto& entry : std::as_const(m_searchIndex)) {
                if (entry.section && !entry.row && !is(entry.section, "qaflBaseHidden")) {
                    entry.section->setVisible(sections.contains(entry.section)
                                              && (searching || !is(entry.section, "qaflOnlyInSearch")));
                }
            }
            showFoundPages(searching, pages);
        }

        void SettingsController::showFoundPages(bool searching, const QSet<int>& pages)
        {
            int first = -1;
            for (int page = 0; page < m_categories->count(); ++page) {
                const bool shown = !searching || pages.contains(page);
                m_categories->item(page)->setHidden(!shown);
                first = first < 0 && shown ? page : first;
            }
            for (auto* widget : std::as_const(m_notInSearch)) {
                widget->setVisible(!searching);
            }
            m_searchEmptyLabel->setVisible(first < 0);
            m_stack->currentWidget()->setVisible(first >= 0); // no page, when none has what was asked for
            if (first >= 0 && m_categories->currentItem() && m_categories->currentItem()->isHidden()) {
                m_categories->setCurrentRow(first);
                m_stack->setCurrentIndex(first);
            }
        }
    } // namespace detail
} // namespace Qafl::SettingsPages
