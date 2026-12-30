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

#ifndef QAFL_SETTINGSPAGES_H
#define QAFL_SETTINGSPAGES_H

#include <QString>
#include <QVariant>
#include <QVector>
#include <QWidget>

class ApplicationSettingsWidget;
class EditWidget;
class QAbstractButton;
class QCheckBox;
class QComboBox;
class QFrame;
class QGroupBox;
class QLabel;
class QLayout;
class QListWidget;
class QPushButton;
class QScrollArea;
class QSpinBox;
class QStackedWidget;
class QVBoxLayout;

namespace Qafl
{
    class ListRow;
    class Sentence;
} // namespace Qafl

namespace Qafl::SettingsPages
{
    constexpr int NavWidth = 245; // the vault's sidebar and the edge beside it
    constexpr int ColumnMaxWidth = 760;
    constexpr int ColumnMinWidth = 360;
    constexpr int HorizontalPadding = 24;
    constexpr int SectionSpacing = 20;
    constexpr int OptionSpacing = 12;
    constexpr int RowPadding = 14; // what a ListRow keeps at its sides
    constexpr int SwitchRoom = 5;
    constexpr int RowHeight = 44;
    constexpr int TallRowHeight = 54;
    constexpr int SubOptionIndent = 20;
    constexpr int CheckboxTextIndent = 24;
    constexpr int ToggleTextIndent = 44;
    constexpr int ComboMinWidth = 180;

    // Turns a check box into the switch used on every settings row.
    void makeToggleSwitch(QAbstractButton* control);

    struct CalmPage
    {
        QScrollArea* scroll = nullptr;
        QWidget* host = nullptr;
        QWidget* column = nullptr;
        QVBoxLayout* layout = nullptr;
        QVector<QWidget*> tabOrder;
    };

    struct Section
    {
        QWidget* widget = nullptr;
        QFrame* card = nullptr;
        QVBoxLayout* optionsLayout = nullptr;
        QObject* gaps = nullptr;
        int visibleOptions = 0;
    };

    template <typename T>
    T* findWidget(QWidget* primary, const char* name, QWidget* fallback = nullptr)
    {
        const auto key = QLatin1String(name);
        if (primary) {
            if (auto* found = primary->findChild<T*>(key)) {
                return found;
            }
        }
        return fallback ? fallback->findChild<T*>(key) : nullptr;
    }

    QString ltrIsolate(const QString& text);
    void styleProperty(QWidget* widget, const char* name, const QVariant& value);
    QLabel* makeCaption(QWidget* parent, const QString& text);
    void pruneEmptySubLayouts(QLayout* layout);
    void updateGroupBoxLayoutMargin(QGroupBox* group);
    void polishUpstreamWidgets(QWidget* root);
    void configureDialogChrome(EditWidget* dialog);
    void frameDialog(EditWidget* dialog, QStackedWidget* stack);
    // The way back, on top of the list of pages.
    QPushButton* addBackLine(QVBoxLayout* rail, QWidget* parent);
    void showBackArrow(QPushButton* back);
    void configureCategoryList(QListWidget* list);
    void updateSidebarWidth(QListWidget* list);

    CalmPage createScrollPage(QStackedWidget* stack, const char* scrollName, const char* columnName);
    Section addSection(CalmPage& page, const QString& title, const char* objectName = nullptr);
    // A section with no heading and no block around it.
    Section addPlainSection(CalmPage& page, const char* objectName);
    // The settings that matter most on a page, said in one line at its top.
    Sentence* addSentence(CalmPage& page, const char* objectName);
    void finalizeSection(Section& section);
    // Shows or hides a row for good. A search in progress still decides whether it shows right now.
    void setRowShown(QWidget* row, bool shown);
    namespace detail
    {
        void addOptionRow(Section& section, QWidget* row, bool indented, bool initiallyHidden = false);
    }
    void addSwitch(CalmPage& page,
                   Section& section,
                   QCheckBox* control,
                   const QString& title,
                   const QString& description,
                   bool indented = false);
    // A row with an empty list of choices at its end.
    QComboBox* addChoice(CalmPage& page,
                         Section& section,
                         const char* objectName,
                         const QString& title,
                         const QString& description);
    // A row that opens something.
    ListRow* addActionRow(CalmPage& page,
                          Section& section,
                          const char* objectName,
                          const QString& icon,
                          const QString& title,
                          const QString& description);
    QWidget* addSettingsRow(CalmPage& page,
                            Section& section,
                            const QString& title,
                            const QString& description,
                            QWidget* trailingControl,
                            bool indented = false,
                            bool initiallyHidden = false);
    void addCheckOption(CalmPage& page,
                        Section& section,
                        QAbstractButton* control,
                        const QString& description,
                        bool indented = false);
    void addCheckSpinOption(CalmPage& page,
                            Section& section,
                            QCheckBox* check,
                            QSpinBox* spin,
                            const QString& description,
                            bool indented = false);
    void addLabeledOption(CalmPage& page,
                          Section& section,
                          QLabel* label,
                          QWidget* control,
                          const QString& description,
                          bool forceLtr = false,
                          bool indented = false);
    void applyTabOrder(const QVector<QWidget*>& order, bool includeHidden = false);

    void install(ApplicationSettingsWidget* settings);
    void openGeneralBackups(ApplicationSettingsWidget* settings);
    void openSection(ApplicationSettingsWidget* settings, const QString& sectionId);
    QFrame* cloudSyncSlot(ApplicationSettingsWidget* settings);
} // namespace Qafl::SettingsPages

#endif // QAFL_SETTINGSPAGES_H
