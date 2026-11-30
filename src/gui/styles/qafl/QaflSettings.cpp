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

#include "QaflSettings.h"

#include "QaflPalette.h"
#include "core/Config.h"
#include "gui/ApplicationSettingsWidget.h"

#include <QComboBox>
#include <QDir>
#include <QFileInfo>
#include <QGridLayout>
#include <QLabel>
#include <QSettings>

#include <memory>

namespace Qafl::Settings
{
    namespace
    {
        constexpr auto ListStyleKey = "MainWindow/ListStyle";
        constexpr auto CardWidthKey = "MainWindow/CardWidth";
        constexpr auto TagsExpandedKey = "MainWindow/TagsExpanded";
        constexpr auto ControlName = "qaflListStyle";
        constexpr auto LabelName = "qaflListStyleLabel";
        constexpr int DefaultCardWidth = 360;

        QSettings& store()
        {
            static std::unique_ptr<QSettings> settings;
            const auto fileName = QFileInfo(config()->getFileName()).absoluteDir().filePath(QStringLiteral("qafl.ini"));
            if (!settings || settings->fileName() != fileName) {
                settings = std::make_unique<QSettings>(fileName, QSettings::IniFormat);
            }
            return *settings;
        }
    } // namespace

    ListStyle listStyle()
    {
        return store().value(QLatin1String(ListStyleKey)).toString() == QLatin1String("columns")
                   ? ListStyle::Columns
                   : ListStyle::Cards;
    }

    void setListStyle(ListStyle style)
    {
        const auto previous = listStyle();
        auto& settings = store();
        settings.setValue(QLatin1String(ListStyleKey),
                          style == ListStyle::Cards ? QStringLiteral("cards") : QStringLiteral("columns"));
        if (previous != style) {
            emit changes().listStyleChanged();
        }
    }

    Changes& changes()
    {
        static Changes notifier;
        return notifier;
    }

    int cardWidth()
    {
        bool ok;
        const int width = store().value(QLatin1String(CardWidthKey), DefaultCardWidth).toInt(&ok);
        return ok ? qMax(MinimumCardWidth, width) : DefaultCardWidth;
    }

    void setCardWidth(int width)
    {
        store().setValue(QLatin1String(CardWidthKey), qMax(MinimumCardWidth, width));
    }

    bool tagsExpanded()
    {
        return store().value(QLatin1String(TagsExpandedKey), true).toBool();
    }

    void setTagsExpanded(bool expanded)
    {
        if (tagsExpanded() != expanded) {
            store().setValue(QLatin1String(TagsExpandedKey), expanded);
            emit changes().tagsExpandedChanged(expanded);
        }
    }

    void addListStyleControl(QGridLayout* interfaceLayout)
    {
        if (!isActive()) {
            return;
        }

        auto combo = new QComboBox(interfaceLayout->parentWidget());
        combo->setObjectName(QLatin1String(ControlName));
        combo->addItem(ApplicationSettingsWidget::tr("Cards"), int(ListStyle::Cards));
        combo->addItem(ApplicationSettingsWidget::tr("Columns"), int(ListStyle::Columns));

        auto label = new QLabel(ApplicationSettingsWidget::tr("List style:"), combo->parentWidget());
        label->setObjectName(QLatin1String(LabelName));
        label->setBuddy(combo);
        label->setAlignment(Qt::AlignTrailing | Qt::AlignVCenter);
        // The theme selector lives in View > Theme. Place the list style with the General appearance controls.
        const int row = interfaceLayout->rowCount();
        interfaceLayout->addWidget(label, row, 0);
        interfaceLayout->addWidget(combo, row, 1);
    }

    void loadListStyleControl(QGridLayout* interfaceLayout)
    {
        if (auto combo = interfaceLayout->parentWidget()->findChild<QComboBox*>(QLatin1String(ControlName))) {
            combo->setCurrentIndex(combo->findData(int(listStyle())));
            combo->setVisible(isActive());
            combo->setEnabled(isActive());
            interfaceLayout->parentWidget()->findChild<QLabel*>(QLatin1String(LabelName))->setVisible(isActive());
        }
    }

    void saveListStyleControl(QGridLayout* interfaceLayout)
    {
        auto combo = interfaceLayout->parentWidget()->findChild<QComboBox*>(QLatin1String(ControlName));
        if (isActive() && combo) {
            setListStyle(static_cast<ListStyle>(combo->currentData().toInt()));
        }
    }
} // namespace Qafl::Settings
