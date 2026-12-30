/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "QaflWindows.h"
#include "QaflWindows_p.h"

#include "gui/MessageBox.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/styles/qafl/QaflDoor.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflSheet.h"
#include "gui/styles/qafl/QaflType.h"
#include "gui/widgets/ShortcutWidget.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QLabel>
#include <QInputDialog>
#include <QLineEdit>
#include <QListView>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QTabBar>
#include <QTabWidget>
#include <QVBoxLayout>

namespace Qafl::Windows
{
    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::Windows)
        };

        bool leaves(const QDialogButtonBox* box, QAbstractButton* button)
        {
            const auto role = box->buttonRole(button);
            return button->property(WayOut).toBool() || role == QDialogButtonBox::RejectRole || role == QDialogButtonBox::NoRole
                   || role == QDialogButtonBox::HelpRole;
        }

        // Something is lost for good behind these, unless the same question also offers to save it.
        bool loses(const QDialogButtonBox* box, const QAbstractButton* button)
        {
            const auto answerOf = [](const QAbstractButton* of) { return of->property("qaflAnswer").toInt(); };
            const int answer = answerOf(button);
            if (button->property("qaflHarmless").toBool()) {
                return false;
            }
            if (button->property("qaflLosing").toBool()) {
                return true;
            }
            if (answer & MessageBox::Discard) {
                const auto buttons = box->buttons();
                return std::none_of(buttons.cbegin(), buttons.cend(), [&](const auto* other) { return answerOf(other) & MessageBox::Save; });
            }
            return answer & (MessageBox::Delete | MessageBox::Empty | MessageBox::Overwrite | MessageBox::Remove);
        }

        // Enter answers with what is safe when the other answer loses something.
        void neverByAccident(QMessageBox* question, const QDialogButtonBox* box)
        {
            QPushButton* safe = nullptr;
            bool danger = false;
            for (auto* button : box->buttons()) {
                auto* push = qobject_cast<QPushButton*>(button);
                danger = danger || (push && push->property("qaflDanger").toBool());
                if (push && !safe && leaves(box, button)) {
                    safe = push;
                }
            }
            if (danger && safe) {
                question->setDefaultButton(safe);
            }
        }

        // A question of Qt and of KeePassXC: the title asks, the text explains, and the icon has nothing to add.
        void arrangeQuestion(QMessageBox* box)
        {
            auto* buttons = box->findChild<QDialogButtonBox*>();
            auto* tick = box->checkBox();
            Form form(box);
            for (const auto* name : {"qt_msgbox_label", "qt_msgbox_informativelabel"}) {
                auto* text = box->findChild<QLabel*>(QLatin1String(name));
                if (!text || text->text().isEmpty()) {
                    continue;
                }
                Type::startWithLanguage(text, Qt::AlignTop);
                Type::apply(text, Type::body);
                text->setWordWrap(true);
                text->setIndent(0);
                text->setMargin(0);
                text->setContentsMargins(0, 0, 0, 0);
                text->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
                setQuiet(text);
                form.page().layout->addWidget(text);
            }
            if (tick) {
                form.add(tick);
            }
            form.endWith(buttons);
            box->setProperty("qaflSheetRoom", 420);
            neverByAccident(box, buttons);
        }

        // One line to fill in: what the browser is called, what a search is saved as.
        void oneLine(QWidget* window)
        {
            Form form(window, window->windowTitle().remove(QChar(0x2026))); // the menu it came from says "Rename…"
            const auto* asks = static_cast<QInputDialog*>(window);
            if (auto* save = window->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
                save && asks->okButtonText() == QInputDialog().okButtonText()) {
                save->setText(Text::tr("Save"));
            }
            QLabel* told = nullptr;
            for (auto* label : window->findChildren<QLabel*>()) {
                told = label->text() != window->windowTitle() ? label : told;
            }
            if (told) {
                Type::startWithLanguage(told, Qt::AlignTop);
                Type::apply(told, Type::body);
                told->setWordWrap(true);
                told->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
                setQuiet(told);
                form.add(told);
            }
            for (auto* field : window->findChildren<QWidget*>()) {
                auto* list = qobject_cast<QComboBox*>(field);
                auto* line = list ? list->lineEdit() : qobject_cast<QLineEdit*>(field);
                if ((line || list) && !field->isHidden()) { // it keeps the kinds it does not use, hidden
                    if (line) {
                        keepTextAtStart(line);
                    }
                    form.add(field);
                    break;
                }
            }
            form.endWith(window->findChild<QDialogButtonBox*>());
            window->setProperty("qaflSheetRoom", 420);
        }

        // What was added while the window opens is not on screen by itself.
        void showNew(QWidget* parent)
        {
            for (auto* child : parent->findChildren<QWidget*>(QString(), Qt::FindDirectChildrenOnly)) {
                if (child->isWindow() || child->isVisible()
                    || (child->testAttribute(Qt::WA_WState_ExplicitShowHide) && child->isHidden())) {
                    continue;
                }
                child->show();
            }
        }

        // The door on its own, for the browser, Auto-Type and everything else that needs a locked vault.
        void smallDoor(QWidget* window)
        {
            window->setProperty("qaflFillsSheet", true);
            window->setProperty("qaflFits", true);
            window->setProperty("qaflSheetRoom", 560);
            if (auto* vaults = window->findChild<QTabBar*>(QString(), Qt::FindDirectChildrenOnly)) {
                // More than one to open: their names stand clear of the round corners.
                auto* lines = static_cast<QVBoxLayout*>(window->layout());
                auto* names = new QHBoxLayout;
                names->setContentsMargins(Metrics::s(Metrics::Space4), 0, Metrics::s(Metrics::Space4), 0);
                lines->removeWidget(vaults);
                names->addWidget(vaults);
                lines->insertLayout(0, names);
                vaults->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
            }
            for (auto* door : window->findChildren<Door::Surface*>()) {
                door->setAttribute(Qt::WA_OpaquePaintEvent, false); // the shadow shows past its round corners
                door->parentWidget()->setAutoFillBackground(false);
            }
        }

        // The keys of one action.
        void newKeys(QWidget* window)
        {
            Form form(window);
            form.say(Text::tr("Press the new keys together."));
            form.add(window->findChild<ShortcutWidget*>());
            auto* buttons = window->findChild<QDialogButtonBox*>();
            form.endWith(buttons);
            // The system puts this one first. Here it stands away from the two that belong together.
            auto* usual = buttons->button(QDialogButtonBox::RestoreDefaults);
            usual->hide();
            auto* back = new QPushButton(Text::tr("Back to the usual keys"), window);
            setLook(back, Look::Words);
            QObject::connect(back, &QPushButton::clicked, usual, &QPushButton::click);
            form.lastLine()->addWidget(back);
            window->setProperty("qaflSheetRoom", 500);
        }

        // Small pictures to choose one from.
        void onePicture(QWidget* window)
        {
            Form form(window, Text::tr("Choose an icon for this vault"));
            auto* pictures = window->findChild<QListView*>();
            pictures->setSpacing(Metrics::s(Metrics::Space1));
            pictures->setFixedHeight(Metrics::s(248));
            pictures->setAccessibleName(window->windowTitle());
            SettingsPages::styleProperty(pictures, "qaflFieldFrame", true);
            form.add(pictures);
            auto* buttons = window->findChild<QDialogButtonBox*>();
            buttons->button(QDialogButtonBox::Ok)->setText(Text::tr("Use it"));
            form.endWith(buttons);
            window->setProperty("qaflSheetRoom", 500);
        }

        // Work that goes on, and a way to stop it.
        void takesAWhile(QWidget* window)
        {
            auto* told = window->findChild<QLabel*>(QString(), Qt::FindDirectChildrenOnly);
            auto* bar = window->findChild<QProgressBar*>();
            auto* stop = window->findChild<QPushButton*>();
            Form form(window);
            told->setVisible(told->text() != window->windowTitle());
            Type::startWithLanguage(told);
            Type::apply(told, Type::body);
            setQuiet(told);
            form.add(told);
            makeThin(bar);
            form.add(bar);
            form.endWith(nullptr, {stop}, nullptr);
            window->setProperty("qaflSheetRoom", 420);
        }

        // Its parts are arranged where it is made, because the main window has it as a page too.
        void newPassword(QWidget* window)
        {
            SettingsPages::polishUpstreamWidgets(window);
            if (auto* tabs = window->findChild<QTabWidget*>()) {
                for (int i = 0; i < tabs->count(); ++i) {
                    tabs->widget(i)->layout()->setContentsMargins(0, Metrics::s(Metrics::Space3), 0, 0);
                }
            }
        }

        void arrange(QWidget* window)
        {
            static const auto known = [] {
                QHash<QString, Arrange> windows;
                windows.insert(QStringLiteral("DatabaseOpenDialog"), smallDoor);
                windows.insert(QStringLiteral("PasswordGeneratorWidget"), newPassword);
                windows.insert(QStringLiteral("QInputDialog"), oneLine);
                windows.insert(QStringLiteral("QProgressDialog"), takesAWhile);
                addItemWindows(windows);
                addBrowserWindows(windows);
                return windows;
            }();
            for (auto* box : window->findChildren<QDialogButtonBox*>()) {
                if (auto* question = qobject_cast<QMessageBox*>(window)) {
                    sayAnswers(question, box);
                }
                arrangeButtons(box);
            }
            const auto kind = QString::fromLatin1(window->metaObject()->className());
            if (auto* question = qobject_cast<QMessageBox*>(window)) {
                arrangeQuestion(question);
                showNew(window);
            } else if (const auto own = known.value(kind)) {
                own(window);
                showNew(window);
            } else if (window->findChild<ShortcutWidget*>()) { // these two have no name of their own
                newKeys(window);
                showNew(window);
            } else if (window->findChild<QListView*>() && !window->property("qaflFits").toBool()) {
                onePicture(window);
                showNew(window);
            } else if (!window->property("qaflFits").toBool()) { // Qafl's own come in order
                SettingsPages::polishUpstreamWidgets(window);
            }
        }
    } // namespace

    void install()
    {
        Sheet::dressDialogs(arrange);
    }

    void arrangeButtons(QDialogButtonBox* box)
    {
        const auto buttons = box->buttons();
        QAbstractButton* main = nullptr;
        for (auto* button : buttons) {
            const auto* push = qobject_cast<QPushButton*>(button);
            if (button->property(MainAnswer).toBool()) {
                main = button;
                break;
            }
            if (!push || leaves(box, button) || button->isHidden()) {
                continue;
            }
            if (!main || push->isDefault()) {
                main = button;
            }
        }
        if (!main && buttons.size() == 1) {
            main = buttons.first();
        }
        for (auto* button : buttons) {
            auto* push = qobject_cast<QPushButton*>(button);
            if (!push) {
                continue;
            }
            setLook(push,
                    button == main ? (loses(box, button) ? Look::Danger : Look::Main)
                    : leaves(box, button) ? Look::Words
                                                      : Look::Other);
        }
        // What the question is about stands first, whatever the system's order of buttons is.
        if (auto* question = qobject_cast<QMessageBox*>(box->window()); question && main && buttons.size() > 1) {
            auto* first = qobject_cast<QPushButton*>(main);
            const bool usual = first && first->isDefault();
            const bool leave = leaves(box, main);
            for (auto* other : buttons) {
                if (other != main && box->buttonRole(other) == QDialogButtonBox::YesRole) {
                    box->removeButton(other);
                    box->addButton(other, QDialogButtonBox::AcceptRole);
                }
            }
            box->removeButton(main);
            box->addButton(main, QDialogButtonBox::YesRole);
            if (usual) {
                first->setDefault(true);
            }
            if (leave) {
                question->setEscapeButton(main);
            }
        }
        box->setCenterButtons(false);
        if (auto* parent = box->parentWidget(); parent && parent->layout()) {
            const std::function<bool(QLayout*)> align = [&](QLayout* layout) {
                if (layout->setAlignment(box, Qt::AlignLeading)) {
                    return true;
                }
                for (int i = 0; i < layout->count(); ++i) {
                    if (auto* inner = layout->itemAt(i)->layout(); inner && align(inner)) {
                        return true;
                    }
                }
                return false;
            };
            align(parent->layout());
        }
    }
} // namespace Qafl::Windows
