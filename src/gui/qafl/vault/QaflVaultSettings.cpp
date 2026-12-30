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

#include "gui/qafl/vault/QaflVaultSettings.h"

#include "gui/qafl/entry/QaflEdit.h"
#include "gui/qafl/settings/QaflSettingsPicks.h"
#include "gui/qafl/settings/QaflSettingsPages_p.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/styles/qafl/QaflTrace.h"
#include "gui/qafl/vault/QaflVaultSettings_p.h"
#include "gui/styles/qafl/QaflIcons.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflSmallWindow.h"
#include "gui/styles/qafl/QaflType.h"

#include "core/Database.h"
#include "core/Metadata.h"
#include "gui/DatabaseWidget.h"
#include "gui/Icons.h"
#include "gui/databasekey/KeyComponentWidget.h"
#include "gui/dbsettings/DatabaseSettingsDialog.h"
#include "gui/dbsettings/DatabaseSettingsWidgetDatabaseKey.h"
#include "gui/dbsettings/DatabaseSettingsWidgetEncryption.h"

#include <QCoreApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QScopedValueRollback>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStandardItem>
#include <QTabWidget>
#include <QVBoxLayout>

namespace Qafl::VaultSettings
{
    using namespace SettingsPages;

    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::VaultSettings)
        };

        constexpr int FieldMinWidth = 140;
        constexpr int FieldMaxWidth = 280;

        class StoredBrowserKeyItem final : public QStandardItem
        {
        public:
            using QStandardItem::QStandardItem;

            QVariant data(int role) const override
            {
                if (role == Qt::DisplayRole || role == Qt::AccessibleTextRole) {
                    return QStringLiteral("••••••••");
                }
                return QStandardItem::data(role);
            }
        };

        // A row whose control grows with the page, up to the width of a comfortable field.
        void addField(CalmPage& page, Section& section, QLineEdit* edit, const QString& title, const QString& detail)
        {
            if (!edit) {
                return;
            }
            edit->setAccessibleName(title);
            edit->setAccessibleDescription(detail);
            edit->setMinimumWidth(Metrics::s(FieldMinWidth));
            edit->setMaximumWidth(Metrics::s(FieldMaxWidth));
            auto* row = addSettingsRow(page, section, title, detail, edit);
            static_cast<QBoxLayout*>(row->layout())->setStretchFactor(edit, 1);
            page.tabOrder.append(edit);
        }

        // A picture or a color that a window lets you choose, and the way back to none.
        void addPicture(CalmPage& page,
                        Section& section,
                        QPushButton* choose,
                        QPushButton* clear,
                        const QString& title,
                        const QString& detail)
        {
            if (!choose || !clear) {
                return;
            }
            auto* both = new QWidget(section.card);
            auto* line = new QHBoxLayout(both);
            line->setContentsMargins(0, 0, 0, 0);
            line->setSpacing(Metrics::s(Metrics::Space2));
            clear->setText(Text::tr("Take away"));
            choose->setText(Text::tr("Choose…"));
            choose->setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
            choose->setIconSize(Metrics::size(18, 18));
            for (auto* button : {clear, choose}) {
                button->setAccessibleName(QStringLiteral("%1: %2").arg(title, button->text()));
                button->setAccessibleDescription(detail);
                button->setMinimumHeight(Metrics::s(32));
                button->setAutoDefault(false);
                Type::apply(button, Type::controlLabelRegular);
                line->addWidget(button);
                page.tabOrder.append(button);
            }
            addSettingsRow(page, section, title, detail, both);
        }

        Picks::Numbers counts(const QList<int>& offers, const QString& off, std::function<QString(int)> words, const QString& unit)
        {
            return {offers, std::move(words), off, off, Text::tr("Another number…"), {{unit, 1}}};
        }

        Controller* controllerOf(DatabaseSettingsDialog* dialog)
        {
            return dialog ? static_cast<Controller*>(dialog->findChild<QObject*>(
                                QStringLiteral("qaflVaultSettingsController"), Qt::FindDirectChildrenOnly))
                          : nullptr;
        }
    } // namespace

    Controller::Controller(DatabaseSettingsDialog* dialog)
        : QObject(dialog)
        , m_dialog(dialog)
        , m_categories(dialog->findChild<QListWidget*>(QStringLiteral("categoryList")))
        , m_stack(dialog->findChild<QStackedWidget*>(QStringLiteral("stackedWidget")))
    {
        setObjectName(QStringLiteral("qaflVaultSettingsController"));
        m_dialog->installEventFilter(this);
        frameDialog(m_dialog, m_stack);
        configureCategoryList(m_categories);
        m_categories->setProperty("qaflVaultSettingsCategories", true);
        m_categories->setFrameShape(QFrame::NoFrame);
        m_categories->viewport()->setAutoFillBackground(false);
        prepareButtons();
        // The pages are made when they are first shown, because every open vault makes this dialog.
    }

    bool Controller::eventFilter(QObject* watched, QEvent* event)
    {
        if (watched == m_dialog) {
            switch (event->type()) {
            case QEvent::Show:
                buildPages();
                readOpeningTime();
                for (int i = 0; i < m_credentials.size(); ++i) {
                    showCredential(i);
                }
                listConnections();
                m_before = choices();
                break;
            case QEvent::LayoutDirectionChange:
                if (m_back) {
                    showBackArrow(m_back);
                }
                break;
            default:
                break;
            }
        }
        return QObject::eventFilter(watched, event);
    }

    // KeePassXC's own Save and Cancel, except that Cancel does not lose what was changed without a word.
    void Controller::prepareButtons()
    {
        auto* buttons = m_dialog->findChild<QDialogButtonBox*>(QStringLiteral("buttonBox"));
        buttons->setContentsMargins(Metrics::margins(Metrics::Space2, Metrics::Space2, Metrics::Space2, 0));
        if (auto* apply = buttons->button(QDialogButtonBox::Apply)) {
            apply->hide();
        }
        disconnect(buttons, SIGNAL(rejected()), m_dialog, SIGNAL(rejected()));
        connect(buttons, &QDialogButtonBox::rejected, this, &Controller::leave);
    }

    void Controller::buildNavigation()
    {
        auto* rail = m_categories->parentWidget();
        auto* lines = rail ? qobject_cast<QVBoxLayout*>(rail->layout()) : nullptr;
        if (!lines) {
            return;
        }
        m_back = addBackLine(lines, rail);
        m_back->setObjectName(QStringLiteral("qaflVaultSettingsBack"));
        connect(m_back, &QPushButton::clicked, this, &Controller::leave);

        auto* heading = m_dialog->headlineLabel();
        heading->setWordWrap(true);
        heading->setProperty("qaflSecondary", true);
        heading->setContentsMargins(Metrics::s(13), Metrics::s(Metrics::Space2), Metrics::s(13), Metrics::s(6));
        Type::apply(heading, Type::captionStrong);
        lines->insertWidget(1, heading);
    }

    void Controller::registerPage(const QString& title, const char* icon, const CalmPage& page)
    {
        applyTabOrder(page.tabOrder, true);
        m_stack->addWidget(page.scroll);
        m_categories->addItem(new QListWidgetItem(icons()->icon(QLatin1String(icon)), title));
    }

    void Controller::buildPages()
    {
        if (m_built) {
            return;
        }
        m_built = true;
        const QSignalBlocker stackBlocker(m_stack);
        const QSignalBlocker listBlocker(m_categories);

        QHash<QString, QWidget*> parts;
        while (m_stack->count() > 0) {
            auto* stacked = m_stack->widget(0);
            m_stack->removeWidget(stacked);
            auto* wrapper = qobject_cast<QScrollArea*>(stacked);
            auto* part = wrapper && wrapper->widget() ? wrapper->takeWidget() : stacked;
            part->setParent(m_dialog);
            part->hide();
            parts.insert(part->objectName(), part);
            if (part != stacked) {
                delete wrapper;
            }
        }
        m_categories->clear();

        buildNavigation();
        buildVaultPage(parts.value(QStringLiteral("DatabaseSettingsWidgetGeneral")));
        auto* keys = m_dialog->findChild<DatabaseSettingsWidgetDatabaseKey*>();
        auto* encryption = m_dialog->findChild<DatabaseSettingsWidgetEncryption*>();
        buildOpeningPage(keys, encryption);
        buildMorePage(parts.value(QStringLiteral("DatabaseSettingsWidgetBrowser")),
                      parts.value(QStringLiteral("DatabaseSettingsWidgetMaintenance")),
                      parts.value(QStringLiteral("DatabaseSettingsWidgetRemote")),
                      parts.value(QStringLiteral("DatabaseSettingsWidgetKeeShare")),
                      parts.value(QStringLiteral("DatabaseSettingsWidgetFdoSecrets")));

        m_categories->setCurrentRow(VaultPage);
        m_stack->setCurrentIndex(VaultPage);
        updateSidebarWidth(m_categories);
    }

    void Controller::buildVaultPage(QWidget* general)
    {
        auto page = createScrollPage(m_stack, "qaflVaultGeneralScroll", "qaflVaultGeneralPage");
        detail::makePageTitle(page, Text::tr("This vault"));

        auto names = addSection(page, {}, "qaflVaultSectionDetails");
        addField(page,
                 names,
                 findWidget<QLineEdit>(general, "dbNameEdit"),
                 Text::tr("Name"),
                 Text::tr("What you see at the top of the window."));
        addField(page,
                 names,
                 findWidget<QLineEdit>(general, "dbDescriptionEdit"),
                 Text::tr("Description"),
                 Text::tr("A note to yourself about what it is for."));
        addField(page,
                 names,
                 findWidget<QLineEdit>(general, "defaultUsernameEdit"),
                 Text::tr("Username for new items"),
                 Text::tr("Written for you when you add a login."));
        finalizeSection(names);

        addAtTheDoor(page, general);
        addOldVersions(page, general);
        registerPage(Text::tr("This vault"), "preferences-other", page);
    }

    void Controller::addAtTheDoor(CalmPage& page, QWidget* general)
    {
        auto door = addSection(page, Text::tr("Before it is open"), "qaflVaultSectionPublic");
        addField(page,
                 door,
                 findWidget<QLineEdit>(general, "dbPublicName"),
                 Text::tr("Name on the lock screen"),
                 Text::tr("Not a secret: whoever has the file can read it, and the two below."));
        addPicture(page,
                   door,
                   findWidget<QPushButton>(general, "dbPublicColorButton"),
                   findWidget<QPushButton>(general, "dbPublicColorClearButton"),
                   Text::tr("Color"),
                   Text::tr("A small sign over the name, to tell your vaults apart."));
        addPicture(page,
                   door,
                   findWidget<QPushButton>(general, "dbPublicIconButton"),
                   findWidget<QPushButton>(general, "dbPublicIconClearButton"),
                   Text::tr("Icon"),
                   Text::tr("In the middle of the sign."));
        finalizeSection(door);
    }

    void Controller::addOldVersions(CalmPage& page, QWidget* general)
    {
        auto kept = addSection(page, Text::tr("Deleted items and old versions"), "qaflVaultSectionHistory");
        addSwitch(page,
                  kept,
                  findWidget<QCheckBox>(general, "recycleBinEnabledCheckBox"),
                  Text::tr("Keep deleted items"),
                  Text::tr("In the recycle bin, until you empty it. Off, deleting is for good."));
        auto* versions = addChoice(page,
                                   kept,
                                   "qaflVaultOldVersions",
                                   Text::tr("Old versions of an item"),
                                   Text::tr("Each change keeps the item as it was before."));
        Picks::follow(versions,
                      findWidget<QCheckBox>(general, "historyMaxItemsCheckBox"),
                      findWidget<QSpinBox>(general, "historyMaxItemsSpinBox"),
                      counts({5, 10, 20, 50},
                             Text::tr("All of them"),
                             [](int count) { return Text::tr("%n version(s)", nullptr, count); },
                             Text::tr("versions")));
        auto* room = addChoice(page,
                               kept,
                               "qaflVaultOldVersionsRoom",
                               Text::tr("Room for old versions"),
                               Text::tr("For each item. The oldest go first when it runs out."));
        Picks::follow(room,
                      findWidget<QCheckBox>(general, "historyMaxSizeCheckBox"),
                      findWidget<QSpinBox>(general, "historyMaxSizeSpinBox"),
                      counts({6, 20, 50, 100},
                             Text::tr("No limit"),
                             [](int size) { return Text::tr("%1 MB").arg(formatNumber(size)); },
                             Text::tr("MB")));
        finalizeSection(kept);

        auto saving = addSection(page, Text::tr("Saving"), "qaflVaultSectionStorage");
        auto* wait = addChoice(page,
                               saving,
                               "qaflVaultSaveDelay",
                               Text::tr("Wait before saving"),
                               Text::tr("Several quick changes become one save, when Qafl saves by itself."));
        Picks::follow(wait,
                      findWidget<QCheckBox>(general, "autosaveDelayCheckBox"),
                      findWidget<QSpinBox>(general, "autosaveDelaySpinBox"),
                      counts({1, 5, 15},
                             Text::tr("Don't wait"),
                             [](int minutes) { return Picks::durationWords(minutes * 60); },
                             Text::tr("minutes")));
        addSwitch(page,
                  saving,
                  findWidget<QCheckBox>(general, "compressionCheckbox"),
                  Text::tr("Make the file smaller"),
                  Text::tr("Nothing is lost by it. Quicker to sync."));
        finalizeSection(saving);
    }

    // What is chosen on all pages, to know whether anything was changed. The commands ask for themselves.
    QVariantList Controller::choices() const
    {
        QVariantList all;
        for (const auto* widget : m_dialog->findChildren<QWidget*>()) {
            if (m_commandsPage && m_commandsPage->isAncestorOf(widget)) {
                continue;
            }
            if (const auto* text = qobject_cast<const QLineEdit*>(widget)) {
                all.append(text->text());
            } else if (const auto* button = qobject_cast<const QAbstractButton*>(widget)) {
                all.append(button->isChecked());
                all.append(button->property("color"));
                all.append(button->property("iconIndex"));
            } else if (const auto* number = qobject_cast<const QSpinBox*>(widget)) {
                all.append(number->value());
            } else if (const auto* choice = qobject_cast<const QComboBox*>(widget)) {
                all.append(choice->currentText());
            } else if (const auto* key = qobject_cast<const KeyComponentWidget*>(widget)) {
                all.append(int(key->visiblePage()));
            }
        }
        all.append(m_openingSlider ? m_openingSlider->value() : 0);
        return all;
    }

    void Controller::leave()
    {
        if (m_asking) {
            return;
        }
        if (choices() == m_before) {
            emit m_dialog->rejected();
            return;
        }
        const QScopedValueRollback asking(m_asking, true);
        const QPointer<Controller> self(this);
        SmallWindow question(m_dialog, Text::tr("Keep what you changed here?"), SmallWindow::Width::Narrow);
        question.setObjectName(QStringLiteral("qaflVaultSettingsUnsaved"));
        question.addText(Text::tr("It is not saved yet."));
        enum Answer
        {
            Stay = QDialog::Rejected,
            Save,
            Drop,
        };
        connect(question.addMainButton(Text::tr("Save")), &QPushButton::clicked, &question, [&] { question.done(Save); });
        connect(question.addButton(Text::tr("Drop it")), &QPushButton::clicked, &question, [&] { question.done(Drop); });
        connect(question.addWordButton(Text::tr("Go on here")), &QPushButton::clicked, &question, &QDialog::reject);
        for (auto* parent = m_dialog->parentWidget(); parent; parent = parent->parentWidget()) {
            if (auto* vault = qobject_cast<DatabaseWidget*>(parent)) {
                question.closeWith(vault);
                break;
            }
        }
        const int answer = question.exec();
        if (!self || !m_dialog->isVisible()) {
            return;
        }
        if (answer == Save) {
            emit m_dialog->accepted();
        } else if (answer == Drop) {
            emit m_dialog->rejected();
        }
    }

    void Controller::showOpening()
    {
        buildPages();
        m_dialog->setCurrentPage(OpeningPage);
        m_openingScroll->verticalScrollBar()->setValue(0);
    }

    void Controller::showEncryption()
    {
        showOpening();
        m_openingScroll->ensureWidgetVisible(m_encryption.widget, 0, Metrics::s(40));
    }

    void install(DatabaseSettingsDialog* dialog)
    {
        const Qafl::Trace::Scope trace("cold-vaultsettings-install");
        if (!dialog) {
            return;
        }
        SettingsPages::configureDialogChrome(dialog);
        new Controller(dialog);
    }

    void setHeading(DatabaseSettingsDialog* dialog, const Database& database)
    {
        const auto canonicalPath = database.canonicalFilePath();
        const auto path = canonicalPath.isEmpty() ? database.filePath() : canonicalPath;
        const auto name = database.metadata()->name().trimmed();
        const auto title = name.isEmpty() ? QFileInfo(path).completeBaseName() : name;
        const auto displayName = dialog->isRightToLeft() ? isolateBidi(title) : title;
        dialog->setHeadline(title.isEmpty() ? Text::tr("Vault settings")
                                            : Text::tr("%1 · Vault settings").arg(displayName));
        dialog->headlineLabel()->setToolTip(path);
    }

    void setPublicColorPreview(QPushButton* button, const QColor& color)
    {
        button->setStyleSheet({});
        const qreal scale = button->devicePixelRatioF();
        QPixmap swatch(qRound(18 * scale), qRound(18 * scale));
        swatch.setDevicePixelRatio(scale);
        swatch.fill(Qt::transparent);
        {
            QPainter painter(&swatch);
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setPen(QColor(current().borderInput));
            if (color.isValid()) {
                painter.setBrush(color);
            }
            painter.drawRoundedRect(QRectF(1.5, 1.5, 15, 15), Metrics::sf(3), Metrics::sf(3));
            if (!color.isValid()) {
                painter.drawLine(QPointF(4, 14), QPointF(14, 4));
            }
        }
        button->setIcon(QIcon(swatch));
    }

    QStandardItem* storedBrowserKeyItem(const QString& value)
    {
        return new StoredBrowserKeyItem(value);
    }

    void showSecurityPage(DatabaseSettingsDialog* dialog, int index)
    {
        if (auto* controller = controllerOf(dialog)) {
            index == 1 ? controller->showEncryption() : controller->showOpening();
        }
    }

    void showRemoteSection(DatabaseSettingsDialog* dialog)
    {
        if (auto* controller = controllerOf(dialog)) {
            controller->showCommands();
        }
    }
} // namespace Qafl::VaultSettings
