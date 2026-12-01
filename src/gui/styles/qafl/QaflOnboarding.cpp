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

#include "QaflOnboarding.h"

#include "QaflType.h"
#include "QaflCards.h"
#include "QaflLayout.h"
#include "QaflMotion.h"
#include "QaflPalette.h"
#include "QaflSettings.h"
#include "ui_DatabaseOpenWidget.h"

#include "core/Config.h"
#include "core/Database.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "gui/DatabaseOpenWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/Icons.h"
#include "gui/WelcomeWidget.h"
#include "gui/entry/EntryView.h"

#include <QAction>
#include <QDir>
#include <QFileInfo>
#include <QKeyEvent>
#include <QPainter>
#include <QPointer>
#include <QScrollArea>
#include <QStyledItemDelegate>
#include <QTimer>

#include <algorithm>

namespace Qafl
{
    namespace
    {
        int recentRowHeight()
        {
            return qMax(44, QFontMetrics(Type::bodyStrong()).height() + QFontMetrics(Type::caption()).height() + 8);
        }

        QLabel* plainLabel(const QString& text, bool wrap = false)
        {
            auto label = new QLabel(text);
            label->setTextFormat(Qt::PlainText);
            label->setWordWrap(wrap);
            return label;
        }

        class PageButton : public QPushButton
        {
        public:
            using QPushButton::QPushButton;

            // The icon label is repainted from the action when the theme changes.
            void setIconLabel(QLabel* label, QAction* action)
            {
                m_iconLabel = label;
                m_action = action;
            }

        protected:
            void changeEvent(QEvent* event) override
            {
                QPushButton::changeEvent(event);
                if ((event->type() == QEvent::PaletteChange || event->type() == QEvent::StyleChange) && m_iconLabel
                    && m_action) {
                    m_iconLabel->setPixmap(m_action->icon().pixmap(QSize(24, 24), devicePixelRatioF()));
                }
            }

            void keyPressEvent(QKeyEvent* event) override
            {
                if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
                    click();
                    event->accept();
                    return;
                }
                QPushButton::keyPressEvent(event);
            }
      
        private:
            QPointer<QLabel> m_iconLabel;
            QPointer<QAction> m_action;
        };

        class RecentVaultDelegate : public QStyledItemDelegate
        {
        public:
            using QStyledItemDelegate::QStyledItemDelegate;

            QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override
            {
                return {0, recentRowHeight()};
            }

            void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
            {
                auto row = option;
                initStyleOption(&row, index);
                row.text.clear();
                const auto style = row.widget ? row.widget->style() : QApplication::style();
                style->drawControl(QStyle::CE_ItemViewItem, &row, painter, row.widget);

                const QFileInfo file(index.data().toString());
                const auto bounds = row.rect.adjusted(12, 4, -12, -4);
                const auto tokens = current();
                painter->save();
                painter->setFont(Type::bodyStrong());
                painter->setPen(QColor::fromRgb(tokens.textPrimary));
                const auto name = painter->fontMetrics().elidedText(file.fileName(), Qt::ElideMiddle, bounds.width());
                const auto flags = QStyle::visualAlignment(row.direction, Qt::AlignLeading) | Qt::AlignVCenter;
                const auto captionFont = Type::caption();
                const int titleHeight = painter->fontMetrics().height();
                const int captionHeight = QFontMetrics(captionFont).height();
                const int top = bounds.top() + (bounds.height() - titleHeight - captionHeight) / 2;
                const QRect title(bounds.left(), top, bounds.width(), titleHeight);
                const QRect folder(bounds.left(), title.bottom() + 1, bounds.width(), captionHeight);
                painter->drawText(title, flags, name);
                painter->setFont(captionFont);
                painter->setPen(QColor::fromRgb(tokens.textSecondary));
                const auto path = QDir::toNativeSeparators(file.path());
                painter->drawText(folder, flags, painter->fontMetrics().elidedText(path, Qt::ElideMiddle, bounds.width()));
                painter->restore();
            }
        };

        class RecentVaultKeys : public QObject
        {
        public:
            explicit RecentVaultKeys(WelcomeWidget* welcome, QListWidget* list)
                : QObject(list)
                , m_welcome(welcome)
            {
                list->installEventFilter(this);
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (event->type() == QEvent::KeyPress) {
                    const auto key = static_cast<QKeyEvent*>(event)->key();
                    if (key == Qt::Key_Delete || key == Qt::Key_Backspace) {
                        // The scroll area sits between the list and WelcomeWidget's existing handler.
                        QKeyEvent remove(QEvent::KeyPress, key, Qt::NoModifier);
                        QCoreApplication::sendEvent(m_welcome, &remove);
                        return true;
                    }
                }
                return QObject::eventFilter(watched, event);
            }

        private:
            WelcomeWidget* const m_welcome;
        };

        class WelcomePage
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::WelcomePage)

        public:
            static void install(WelcomeWidget* welcome, QAction* create, QAction* open, QAction* import)
            {
                auto logo = welcome->findChild<QLabel*>("iconLabel");
                auto title = welcome->findChild<QLabel*>("welcomeLabel");
                auto recentTitle = welcome->findChild<QLabel*>("recentLabel");
                auto recentList = welcome->findChild<QListWidget*>("recentListWidget");

                auto unused = new QWidget(welcome);
                unused->hide();
                welcome->findChild<QLabel*>("startLabel")->setParent(unused);
                for (const auto name : {"buttonNewDatabase", "buttonOpenDatabase"}) {
                    welcome->findChild<QPushButton*>(name)->setParent(unused);
                }
                delete welcome->layout();
                welcome->setMinimumWidth(0);
                welcome->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
                // The main window's side spacers would otherwise size the page to its contents.
                if (auto page = welcome->parentWidget(); page && page->layout()) {
                    for (int i = 0; i < page->layout()->count(); ++i) {
                        auto row = page->layout()->itemAt(i)->layout();
                        for (int j = 0; row && j < row->count(); ++j) {
                            if (auto spacer = row->itemAt(j)->spacerItem()) {
                                spacer->changeSize(0, 0, QSizePolicy::Fixed, QSizePolicy::Fixed);
                            }
                        }
                        if (row) {
                            row->invalidate();
                        }
                    }
                }

                auto layout = new QVBoxLayout(welcome);
                layout->setContentsMargins(0, 0, 0, 0);
                auto scroll = new QScrollArea(welcome);
                scroll->setWidgetResizable(true);
                scroll->setFrameShape(QFrame::NoFrame);
                scroll->setFocusPolicy(Qt::NoFocus);
                auto body = new QWidget;
                body->setObjectName("qaflWelcomeBody");
                scroll->setWidget(body);
                layout->addWidget(scroll);

                auto outer = new QVBoxLayout(body);
                outer->setContentsMargins(20, 20, 20, 20);
                outer->addStretch();
                auto column = new QWidget(body);
                column->setObjectName("qaflWelcomeColumn");
                column->setMaximumWidth(560);
                column->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
                auto centered = new QHBoxLayout;
                centered->addStretch();
                centered->addWidget(column, 100);
                centered->addStretch();
                outer->addLayout(centered);
                outer->addStretch();

                auto content = new QVBoxLayout(column);
                content->setContentsMargins(0, 0, 0, 0);
                content->setSpacing(8);
                logo->setPixmap(icons()->applicationIcon().pixmap(QSize(56, 56), welcome->devicePixelRatioF()));
                content->addWidget(logo, 0, Qt::AlignHCenter);
                title->setText(tr("Welcome to Qafl"));
                Type::apply(title, Type::display);
                content->addWidget(title);
                auto tagline = plainLabel(tr("Free, offline, no account needed. Your passwords stay on this computer."), true);
                tagline->setProperty("qaflSecondary", true);
                tagline->setAlignment(Qt::AlignCenter);
                content->addWidget(tagline);
                content->addSpacing(12);

                auto createCard = addChoice(content,
                                            create,
                                            "qaflWelcomeCreate",
                                            tr("Create a new vault"),
                                            tr("Start fresh in under a minute."));
                auto openCard = addChoice(content,
                                          open,
                                          "qaflWelcomeOpen",
                                          tr("Open an existing vault"),
                                          tr("Open a .kdbx file from KeePassXC, KeePassDX or Strongbox."));
                auto importCard = addChoice(content,
                                            import,
                                            "qaflWelcomeImport",
                                            tr("Import from another app"),
                                            tr("Bitwarden, 1Password, CSV or KeePass 1."));

                // The upstream import button stays reachable (and keeps its connections) as a small link row.
                auto moreImport = welcome->findChild<QPushButton*>("buttonImport");
                moreImport->setParent(column);
                moreImport->setIcon(QIcon());
                moreImport->setText(tr("More import options…"));
                moreImport->setProperty("qaflLinkButton", true);
                moreImport->setCursor(Qt::PointingHandCursor);
                moreImport->style()->unpolish(moreImport);
                moreImport->style()->polish(moreImport);
                content->addWidget(moreImport, 0, Qt::AlignHCenter);

                auto recents = new QWidget(column);
                auto recentLayout = new QVBoxLayout(recents);
                recentLayout->setContentsMargins(0, 12, 0, 0);
                recentLayout->setSpacing(6);
                recentTitle->setText(tr("Recent vaults"));
                Type::apply(recentTitle, Type::subtitle);
                recentLayout->addWidget(recentTitle);
                recentList->setItemDelegate(new RecentVaultDelegate(recentList));
                recentList->setFrameShape(QFrame::NoFrame);
                recentList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
                recentList->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
                recentList->setAccessibleName(recentTitle->text());
                new RecentVaultKeys(welcome, recentList);
                recentLayout->addWidget(recentList);
                content->addWidget(recents);
                auto updateRecents = [recentList, recents] {
                    const auto count = recentList->count();
                    for (int row = 0; row < count; ++row) {
                        auto item = recentList->item(row);
                        item->setToolTip(item->text());
                    }
                    recentList->setFixedHeight(qMin(count, 3) * recentRowHeight() + 2);
                    recents->setVisible(count > 0);
                };
                QObject::connect(recentList->model(), &QAbstractItemModel::rowsInserted, recents, updateRecents);
                QObject::connect(recentList->model(), &QAbstractItemModel::modelReset, recents, updateRecents);
                QObject::connect(config(), &Config::changed, welcome, [welcome](Config::ConfigKey key) {
                    if (key == Config::LastDatabases) {
                        welcome->refreshLastDatabases();
                    }
                });
                updateRecents();
                QWidget::setTabOrder(createCard, openCard);
                QWidget::setTabOrder(openCard, importCard);
                QWidget::setTabOrder(importCard, moreImport);
                QWidget::setTabOrder(moreImport, recentList);
            }

        private:
            static PageButton* addChoice(QVBoxLayout* layout,
                                         QAction* action,
                                         const char* name,
                                         const QString& title,
                                         const QString& caption)
            {
                auto button = new PageButton;
                button->setObjectName(name);
                button->setProperty("qaflWelcomeChoice", true);
                button->setAccessibleName(title);
                button->setAccessibleDescription(caption);
                button->setMinimumHeight(64);
                button->setCursor(Qt::PointingHandCursor);
                auto row = new QHBoxLayout(button);
                row->setContentsMargins(16, 9, 16, 9);
                row->setSpacing(14);
                auto icon = new QLabel(button);
                icon->setPixmap(action->icon().pixmap(QSize(24, 24), button->devicePixelRatioF()));
                icon->setAttribute(Qt::WA_TransparentForMouseEvents);
                button->setIconLabel(icon, action);
                row->addWidget(icon);
                auto text = new QVBoxLayout;
                text->setSpacing(3);
                auto heading = plainLabel(title, true);
                Type::apply(heading, Type::bodyStrong);
                heading->setAttribute(Qt::WA_TransparentForMouseEvents);
                text->addWidget(heading);
                auto subtitle = plainLabel(caption, true);
                subtitle->setProperty("qaflSecondary", true);
                subtitle->setAttribute(Qt::WA_TransparentForMouseEvents);
                text->addWidget(subtitle);
                row->addLayout(text, 1);
                QObject::connect(button, &QPushButton::clicked, action, &QAction::trigger);
                QObject::connect(action, &QAction::changed, button, [action, button] {
                    button->setEnabled(action->isEnabled());
                });
                button->setEnabled(action->isEnabled());
                layout->addWidget(button);
                return button;
            }
        };

        class UnlockCard
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::UnlockCard)

        public:
            static void setTitle(Ui::DatabaseOpenWidget& ui, const QString& path, const QString& publicName)
            {
                const auto name = publicName.isEmpty() ? QFileInfo(path).completeBaseName() : publicName;
                ui.labelHeadline->setText(tr("Unlock %1").arg(name));
                ui.labelHeadline->setToolTip(ui.labelHeadline->text());
                ui.fileNameLabel->setToolTip(path);
            }
        };

        bool hasVaultEntries(const Group* group, const Group* recycleBin)
        {
            if (!group || group == recycleBin) {
                return false;
            }
            if (!group->entries().isEmpty()) {
                return true;
            }
            const auto children = group->children();
            return std::any_of(children.cbegin(), children.cend(), [recycleBin](const Group* child) {
                return hasVaultEntries(child, recycleBin);
            });
        }

        class EmptyState : public QWidget
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::EmptyState)

        public:
            EmptyState(DatabaseWidget* database, EntryView* view, QLabel* searchBanner)
                : QWidget(view->viewport())
                , m_database(database)
                , m_view(view)
                , m_searchBanner(searchBanner)
            {
                setObjectName("qaflEmptyState");
                hide();
                auto layout = new QVBoxLayout(this);
                layout->setContentsMargins(16, 6, 16, 6);
                layout->setSpacing(8);
                layout->addStretch();
                m_icon = new QLabel(this);
                m_icon->setPixmap(icons()->icon("document-new").pixmap(QSize(32, 32), devicePixelRatioF()));
                layout->addWidget(m_icon, 0, Qt::AlignHCenter);
                m_title = plainLabel(tr("Your vault is empty"), true);
                m_title->setObjectName("qaflEmptyTitle");
                m_title->setAlignment(Qt::AlignCenter);
                Type::apply(m_title, Type::title);
                layout->addWidget(m_title);
                m_message = plainLabel({}, true);
                m_message->setObjectName("qaflEmptyMessage");
                m_message->setAlignment(Qt::AlignCenter);
                m_message->setProperty("qaflSecondary", true);
                layout->addWidget(m_message);
                m_create = addAction(layout, tr("Add your first login"), "qaflEmptyCreate", "actionEntryNew");
                m_create->setDefault(true);
                m_import = addAction(layout, tr("Import from another app"), "qaflEmptyImport", "actionImport");
                m_import->setProperty("qaflLinkButton", true);
                QWidget::setTabOrder(m_create, m_import);
                layout->addStretch();

                m_refresh.setSingleShot(true);
                connect(&m_refresh, &QTimer::timeout, this, &EmptyState::refresh);
                auto schedule = [this] { m_refresh.start(0); };
                auto entries = view->findChild<EntryModel*>();
                connect(entries, &QAbstractItemModel::modelReset, this, schedule);
                connect(entries, &QAbstractItemModel::rowsInserted, this, schedule);
                connect(entries, &QAbstractItemModel::rowsRemoved, this, schedule);
                connect(database, &DatabaseWidget::searchModeActivated, this, schedule);
                connect(database, &DatabaseWidget::listModeActivated, this, schedule);
                connect(database, &DatabaseWidget::currentModeChanged, this, schedule);
                connect(&Settings::changes(), &Settings::Changes::listStyleChanged, this, schedule);
                view->viewport()->installEventFilter(this);
                schedule();
            }

        protected:
            void changeEvent(QEvent* event) override
            {
                QWidget::changeEvent(event);
                if (m_icon && (event->type() == QEvent::PaletteChange || event->type() == QEvent::StyleChange)) {
                    m_icon->setPixmap(icons()->icon("document-new").pixmap(QSize(32, 32), devicePixelRatioF()));
                }
            }

            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (event->type() == QEvent::Resize || event->type() == QEvent::Show) {
                    setGeometry(m_view->viewport()->rect());
                    m_refresh.start(0);
                }
                return QWidget::eventFilter(watched, event);
            }

        private:
            PageButton* addAction(QVBoxLayout* layout, const QString& title, const char* name, const char* actionName)
            {
                auto button = new PageButton(title, this);
                button->setObjectName(name);
                button->setMinimumHeight(34);
                button->setCursor(Qt::PointingHandCursor);
                connect(button, &QPushButton::clicked, this, [this, actionName] {
                    if (auto action = window()->findChild<QAction*>(actionName)) {
                        action->trigger();
                    }
                });
                layout->addWidget(button, 0, Qt::AlignHCenter);
                return button;
            }

            void refresh()
            {
                const auto database = m_database->database();
                if (m_observed != database.data()) {
                    disconnect(m_databaseChanged);
                    m_observed = database.data();
                    if (database) {
                        m_databaseChanged = connect(database.data(), &Database::modified, this, [this] {
                            m_refresh.start(0);
                        });
                    }
                }
                if (!database || !m_database->isEntryViewActive() || !Cards::isEntryListActive(m_view)
                    || Cards::entryCount(m_view) != 0) {
                    hide();
                    return;
                }

                const bool search = m_database->isSearchActive();
                const auto query = m_database->getCurrentSearch();
                // Favorites already has its own empty message in the search banner.
                if (search && !Layout::emptySearchText(query, {}).isEmpty()) {
                    hide();
                    return;
                }
                const auto group = m_database->currentGroup();
                const bool firstRun = !search && group && !group->isRecycled()
                    && !hasVaultEntries(database->rootGroup(), database->metadata()->recycleBin());
                m_icon->setVisible(firstRun);
                m_title->setVisible(firstRun);
                m_create->setVisible(firstRun);
                m_import->setVisible(firstRun);
                if (search) {
                    m_searchBanner->hide();
                    m_message->setText(tr("No matches for “%1”").arg(query));
                } else if (firstRun) {
                    m_message->setText(tr("Add your first login. It stays encrypted on this computer."));
                } else {
                    m_message->setText(tr("No items in this group"));
                }
                setGeometry(m_view->viewport()->rect());
                show();
            }

            DatabaseWidget* const m_database;
            EntryView* const m_view;
            QLabel* const m_searchBanner;
            QLabel* m_icon = nullptr;
            QLabel* m_title;
            QLabel* m_message;
            PageButton* m_create;
            PageButton* m_import;
            QPointer<Database> m_observed;
            QMetaObject::Connection m_databaseChanged;
            QTimer m_refresh;
        };
    } // namespace

    namespace Onboarding
    {
        void installWelcome(WelcomeWidget* welcome, QAction* create, QAction* open, QAction* import)
        {
            WelcomePage::install(welcome, create, open, import);
        }

        void installUnlock(DatabaseOpenWidget* page, Ui::DatabaseOpenWidget& ui)
        {
            ui.formContainer->setProperty("qaflUnlockCard", true);
            ui.formContainer->setAttribute(Qt::WA_StyledBackground, true);
            ui.formContainer->setMaximumWidth(440);
            ui.formContainer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
            ui.verticalLayout->setContentsMargins(16, 16, 16, 16);
            ui.verticalLayout->removeWidget(ui.messageWidget);
            ui.horizontalLayout_3->setStretch(0, 1);
            ui.horizontalLayout_3->setStretch(1, 100);
            ui.horizontalLayout_3->setStretch(2, 1);
            ui.verticalLayout->insertStretch(0);
            ui.verticalLayout->addStretch();
            ui.verticalLayout_4->removeItem(ui.verticalSpacer_2);
            delete ui.verticalSpacer_2;
            ui.verticalLayout_4->removeItem(ui.verticalSpacer_3);
            delete ui.verticalSpacer_3;
            ui.verticalLayout_4->removeItem(ui.verticalSpacer);
            delete ui.verticalSpacer;
            ui.verticalLayout_4->setContentsMargins(24, 24, 24, 24);
            ui.verticalLayout_4->setSpacing(8);
            ui.verticalLayout_4->insertWidget(2, ui.messageWidget);
            ui.messageWidget->setProperty("qaflUnlockMessages", true);
            ui.messageWidget->setAnimate(false);
            ui.messageWidget->setWordWrap(true);
            ui.horizontalLayout->removeItem(ui.horizontalSpacer_2);
            delete ui.horizontalSpacer_2;
            Type::apply(ui.labelHeadline, Type::display);
            ui.labelHeadline->setTextFormat(Qt::PlainText);
            ui.labelHeadline->setWordWrap(true);
            ui.labelHeadline->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            Type::apply(ui.fileNameLabel, Type::caption);
            ui.fileNameLabel->setTextFormat(Qt::PlainText);
            ui.fileNameLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            ui.fileNameLabel->setProperty("qaflSecondary", true);

            ui.centralStack->setMinimumWidth(0);
            ui.verticalLayout_6->setContentsMargins(0, 8, 0, 0);
            ui.enterPasswordComponentLayout->setSpacing(4);
            ui.enterPasswordComponentLayout->setContentsMargins(0, 0, 0, 0);
            ui.selectKeyFileComponentLayout->setSpacing(4);
            ui.selectKeyFileComponentLayout->setContentsMargins(0, 0, 0, 0);
            auto edit = ui.editPassword->findChild<QLineEdit*>("passwordEdit");
            Type::applyMono(edit);
            Type::applyMono(ui.keyFileLineEdit->findChild<QLineEdit*>("passwordEdit"));
            edit->setMinimumHeight(40);
            QObject::connect(edit, &QLineEdit::textEdited, edit, [edit] {
                edit->setProperty("qaflUnlockError", false);
                edit->update();
            });

            // Use a separate row for the hardware slot so it fits beside the file controls in either direction.
            delete ui.addAdditionalKeysComponentLayout;
            auto keys = new QVBoxLayout(ui.addAdditionalKeysComponent);
            keys->setContentsMargins(0, 0, 0, 0);
            keys->setSpacing(4);
            keys->addWidget(ui.hardwareKeyComponent);
            auto links = new QHBoxLayout;
            links->setSpacing(6);
            ui.noHardwareKeysFoundLabel->setWordWrap(true);
            ui.noHardwareKeysFoundLabel->setProperty("qaflSecondary", true);
            links->addWidget(ui.refreshHardwareKeys);
            links->addWidget(ui.noHardwareKeysFoundLabel, 1);
            links->addStretch();
            links->addWidget(ui.addKeyFileLinkLabel);
            keys->addLayout(links);
            ui.hardwareKeyCombo->setMinimumWidth(0);
            ui.useHardwareKeyCheckBox->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Preferred);
            ui.dialogButtonsLayout->setContentsMargins(0, 8, 0, 0);
            ui.buttonBox->button(QDialogButtonBox::Ok)->setMinimumHeight(36);
            ui.buttonBox->button(QDialogButtonBox::Close)->setMinimumHeight(36);
            Motion::watchUnlockCard(page, ui.formContainer);
        }

        void setUnlockTitle(Ui::DatabaseOpenWidget& ui, const QString& path, const QString& publicName)
        {
            UnlockCard::setTitle(ui, path, publicName);
            auto edit = ui.editPassword->findChild<QLineEdit*>("passwordEdit");
            edit->setProperty("qaflUnlockError", false);
            edit->update();
        }

        void showUnlockFailure(Ui::DatabaseOpenWidget& ui)
        {
            if (ui.centralStack->currentWidget() == ui.mainPage) {
                auto edit = ui.editPassword->findChild<QLineEdit*>("passwordEdit");
                edit->setProperty("qaflUnlockError", true);
                edit->update();
            }
            Motion::shakeUnlockCard(ui.formContainer);
        }

        void installEmptyState(DatabaseWidget* database, EntryView* view, QLabel* searchBanner)
        {
            new EmptyState(database, view, searchBanner);
        }
    } // namespace Onboarding
} // namespace Qafl
