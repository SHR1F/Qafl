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
class QFrame;
class QGroupBox;
class QLabel;
class QLayout;
class QListWidget;
class QScrollArea;
class QSpinBox;
class QStackedWidget;
class QVBoxLayout;

namespace Qafl::SettingsPages
{
    constexpr int ColumnMaxWidth = 760;
    constexpr int ColumnMinWidth = 360;
    constexpr int HorizontalPadding = 24;
    constexpr int SectionSpacing = 20;
    constexpr int OptionSpacing = 12;
    constexpr int SubOptionIndent = 20;
    constexpr int CheckboxTextIndent = 24;
    constexpr int ToggleTextIndent = 44;
    constexpr int ComboMinWidth = 180;

    // Turns a check box into the animated pill switch used on every settings row.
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
    void configureCategoryList(QListWidget* list);
    void updateSidebarWidth(QListWidget* list);

    CalmPage createScrollPage(QStackedWidget* stack, const char* scrollName, const char* columnName);
    Section addSection(CalmPage& page, const QString& title, const char* objectName = nullptr);
    void finalizeSection(Section& section);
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
