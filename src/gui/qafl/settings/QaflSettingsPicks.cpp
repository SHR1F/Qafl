/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gui/qafl/settings/QaflSettingsPicks.h"

#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflSmallWindow.h"

#include <QAbstractButton>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QEvent>
#include <QHBoxLayout>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>

#include <algorithm>

namespace Qafl::Picks
{
    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::Picks)
        };

        constexpr const char* StandsFor = "qaflStandsFor";
        constexpr int Minute = 60;
        constexpr int Hour = 60 * Minute;
        constexpr int Another = -1;
        constexpr int Off = -2;

        // An option that an organization manages, or that another option rules out, cannot be chosen here either.
        class Mirror final : public QObject
        {
        public:
            Mirror(QComboBox* pick, QWidget* original)
                : QObject(pick)
                , m_pick(pick)
            {
                original->installEventFilter(this);
                read(original);
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (event->type() == QEvent::EnabledChange || event->type() == QEvent::ToolTipChange) {
                    read(static_cast<QWidget*>(watched));
                }
                return QObject::eventFilter(watched, event);
            }

        private:
            void read(const QWidget* original)
            {
                m_pick->setEnabled(original->isEnabled());
                if (!original->toolTip().isEmpty()) {
                    m_pick->setToolTip(original->toolTip());
                }
            }

            QComboBox* const m_pick;
        };

        void standFor(QComboBox* pick, std::initializer_list<const QObject*> originals)
        {
            auto names = pick->property(StandsFor).toStringList();
            for (const auto* original : originals) {
                names.append(original->objectName());
            }
            pick->setProperty(StandsFor, names);
        }

        void readNumber(QComboBox* pick, const QCheckBox* check, const QSpinBox* spin, const Numbers& numbers)
        {
            const QSignalBlocker blocker(pick);
            auto offers = numbers.offers;
            if (check->isChecked() && !offers.contains(spin->value())) {
                offers.append(spin->value());
                std::sort(offers.begin(), offers.end());
            }
            pick->clear();
            for (const int offer : std::as_const(offers)) {
                pick->addItem(numbers.words(offer), offer);
            }
            pick->addItem(numbers.another, Another);
            pick->addItem(numbers.off, Off);
            pick->setItemData(pick->count() - 1, numbers.offInSentence, WordsRole);
            pick->setCurrentIndex(pick->findData(check->isChecked() ? spin->value() : Off));
            pick->updateGeometry();
            pick->update();
        }

        void askForNumber(QComboBox* pick, QCheckBox* check, QSpinBox* spin, const Numbers& numbers)
        {
            auto* sheet = new SmallWindow(pick->window(), pick->accessibleName(), SmallWindow::Width::Narrow);
            sheet->setObjectName(QStringLiteral("qaflAnotherNumber"));
            sheet->setAttribute(Qt::WA_DeleteOnClose);
            auto* line = new QHBoxLayout;
            line->setSpacing(Metrics::s(Metrics::Space2));
            auto* number = new QSpinBox(sheet);
            number->setObjectName(QStringLiteral("qaflAnotherNumberValue"));
            number->setAccessibleName(pick->accessibleName());
            auto* unit = new QComboBox(sheet);
            unit->setObjectName(QStringLiteral("qaflAnotherNumberUnit"));
            unit->setAccessibleName(Text::tr("Unit"));
            for (const auto& [name, size] : numbers.units) {
                unit->addItem(name, size);
                if (spin->value() % size == 0) {
                    unit->setCurrentIndex(unit->count() - 1);
                }
            }
            const auto fit = [=] {
                const int size = unit->currentData().toInt();
                number->setRange((spin->minimum() + size - 1) / size, spin->maximum() / size);
            };
            fit();
            number->setValue(spin->value() / unit->currentData().toInt());
            QObject::connect(unit, &QComboBox::currentIndexChanged, sheet, fit);
            line->addWidget(number, 1);
            line->addWidget(unit, 1);
            sheet->body()->addLayout(line);
            auto* save = sheet->addMainButton(Text::tr("Save"));
            save->setObjectName(QStringLiteral("qaflAnotherNumberSave"));
            QObject::connect(save, &QPushButton::clicked, sheet, [=] {
                number->interpretText();
                spin->setValue(number->value() * unit->currentData().toInt());
                check->setChecked(true);
                sheet->accept();
            });
            QObject::connect(sheet->addButton(Text::tr("Cancel")), &QPushButton::clicked, sheet, &QDialog::reject);
            sheet->open();
            number->setFocus();
            number->selectAll();
        }
    } // namespace

    QStringList standsFor(const QComboBox* pick)
    {
        return pick->property(StandsFor).toStringList();
    }

    void follow(QComboBox* pick, QCheckBox* check, const QString& on, const QString& off)
    {
        pick->addItem(on, true);
        pick->addItem(off, false);
        const auto read = [pick, check] {
            const QSignalBlocker blocker(pick);
            pick->setCurrentIndex(check->isChecked() ? 0 : 1);
            pick->updateGeometry();
            pick->update();
        };
        read();
        new Mirror(pick, check);
        standFor(pick, {check});
        QObject::connect(check, &QCheckBox::toggled, pick, read);
        QObject::connect(pick, &QComboBox::currentIndexChanged, check, [pick, check](int index) {
            check->setChecked(pick->itemData(index).toBool());
        });
    }

    void follow(QComboBox* pick, QComboBox* original)
    {
        const auto read = [pick, original] {
            const QSignalBlocker blocker(pick);
            pick->clear();
            for (int i = 0; i < original->count(); ++i) {
                pick->addItem(original->itemText(i), original->itemData(i));
            }
            pick->setCurrentIndex(original->currentIndex());
            pick->updateGeometry();
            pick->update();
        };
        read();
        new Mirror(pick, original);
        standFor(pick, {original});
        QObject::connect(original, &QComboBox::currentIndexChanged, pick, read);
        QObject::connect(pick, &QComboBox::currentIndexChanged, original, [original](int index) {
            original->setCurrentIndex(index);
        });
    }

    void follow(QComboBox* pick, QCheckBox* check, QSpinBox* spin, const Numbers& numbers)
    {
        const auto read = [=] { readNumber(pick, check, spin, numbers); };
        read();
        new Mirror(pick, check);
        standFor(pick, {check, spin});
        QObject::connect(check, &QCheckBox::toggled, pick, read);
        QObject::connect(spin, &QSpinBox::valueChanged, pick, read);
        QObject::connect(pick, &QComboBox::currentIndexChanged, check, [=](int index) {
            const int chosen = pick->itemData(index).toInt();
            if (chosen == Another) {
                read(); // the words stay true while the window asks
                askForNumber(pick, check, spin, numbers);
                return;
            }
            // Setting the number and the switch fills the list again, so the choice is read first.
            if (chosen != Off) {
                spin->setValue(chosen);
            }
            check->setChecked(chosen != Off);
        });
    }

    void follow(QComboBox* pick, QCheckBox* check, QAbstractButton* first, QAbstractButton* second)
    {
        pick->addItem(Text::tr("Stays open"));
        pick->addItem(first->text());
        pick->addItem(second->text());
        const auto read = [=] {
            const QSignalBlocker blocker(pick);
            pick->setCurrentIndex(!check->isChecked() ? 0 : first->isChecked() ? 1 : 2);
            pick->update();
        };
        read();
        new Mirror(pick, check);
        standFor(pick, {check, first, second});
        QObject::connect(check, &QCheckBox::toggled, pick, read);
        QObject::connect(first, &QAbstractButton::toggled, pick, read);
        QObject::connect(second, &QAbstractButton::toggled, pick, read);
        QObject::connect(pick, &QComboBox::currentIndexChanged, check, [=](int index) {
            if (index > 0) {
                (index == 1 ? first : second)->setChecked(true);
            }
            check->setChecked(index > 0);
        });
    }

    void follow(QComboBox* pick, const QList<QAbstractButton*>& buttons)
    {
        for (const auto* button : buttons) {
            pick->addItem(button->text());
            standFor(pick, {button});
        }
        const auto read = [=] {
            const QSignalBlocker blocker(pick);
            for (int i = 0; i < buttons.size(); ++i) {
                if (buttons.at(i)->isChecked()) {
                    pick->setCurrentIndex(i);
                }
            }
            pick->update();
        };
        read();
        new Mirror(pick, buttons.first());
        for (auto* button : buttons) {
            QObject::connect(button, &QAbstractButton::toggled, pick, read);
        }
        QObject::connect(pick, &QComboBox::currentIndexChanged, buttons.first(), [=](int index) {
            buttons.at(index)->setChecked(true);
        });
    }

    QString durationWords(int seconds)
    {
        const int hours = seconds / Hour;
        const int minutes = seconds % Hour / Minute;
        const int rest = seconds % Minute;
        QStringList parts;
        if (hours > 0) {
            parts.append(Text::tr("%n hour(s)", nullptr, hours));
        }
        if (minutes > 0) {
            parts.append(Text::tr("%n minute(s)", nullptr, minutes));
        }
        if (rest > 0 || parts.isEmpty()) {
            parts.append(Text::tr("%n second(s)", nullptr, rest));
        }
        return parts.join(QLatin1Char(' '));
    }

    Numbers times(const QList<int>& offers, const QString& off, const QString& offInSentence)
    {
        return {offers,
                durationWords,
                off,
                offInSentence,
                Text::tr("Another time…"),
                {{Text::tr("seconds"), 1}, {Text::tr("minutes"), Minute}, {Text::tr("hours"), Hour}}};
    }
} // namespace Qafl::Picks
