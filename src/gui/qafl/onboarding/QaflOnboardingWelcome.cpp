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

#include "config-keepassx.h"
#include "gui/qafl/onboarding/QaflOnboarding.h"
#include "gui/qafl/onboarding/QaflOnboarding_p.h"
#include "gui/styles/qafl/QaflMetrics.h"

#include "gui/styles/qafl/QaflIcons.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/styles/qafl/QaflCards.h"
#include "gui/qafl/shell/QaflLayout.h"
#include "gui/styles/qafl/QaflMotion.h"
#ifdef KPXC_FEATURE_NETWORK
#include "gui/qafl/vault/QaflOpenFromCloud.h"
#include "cloud/CloudSyncManager.h"
#endif
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/styles/qafl/QaflType.h"
#include "ui_DatabaseOpenWidget.h"

#include "core/Config.h"
#include "core/Database.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "gui/DatabaseOpenWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/Icons.h"
#include "gui/SearchWidget.h"
#include "gui/WelcomeWidget.h"
#include "gui/entry/EntryView.h"
#ifndef Q_OS_WIN
#include "gui/osutils/OSUtils.h"
#endif

#include <QAbstractNativeEventFilter>
#include <QAction>
#include <QDir>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QGuiApplication>
#include <QInputMethod>
#include <QKeyEvent>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPointer>
#include <QResizeEvent>
#include <QScrollArea>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QToolButton>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

#include <algorithm>
#include <cmath>
#include <iterator>

namespace Qafl
{
    using namespace detail;

    namespace
    {
        int recentRowHeight()
        {
            return qMax(Metrics::s(44),
                        QFontMetrics(Type::bodyStrong()).height() + QFontMetrics(Type::caption()).height()
                            + Metrics::s(8));
        }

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

                const QString rawPath = index.data().toString();
                const QFileInfo file(rawPath);
                QString displayName = file.fileName();
                QString displayLocation = QDir::toNativeSeparators(file.path());
                bool nameIsPath = true;
                bool locationIsPath = true;
#ifdef KPXC_FEATURE_NETWORK
                if (const auto* cloudMgr = Cloud::CloudSyncManager::instance()) {
                    if (cloudMgr->profileForVault(rawPath).has_value()) {
                        const QString friendlyName = cloudMgr->displayNameForVaultPath(rawPath);
                        const QString friendlyLoc = cloudMgr->displayLocationForVaultPath(rawPath);
                        if (!friendlyName.isEmpty()) {
                            displayName = friendlyName;
                            nameIsPath = false;
                        }
                        if (!friendlyLoc.isEmpty()) {
                            displayLocation = friendlyLoc;
                            locationIsPath = false;
                        }
                    }
                }
#endif
                const auto bounds = row.rect.adjusted(Metrics::s(12), Metrics::s(4), Metrics::s(-12), Metrics::s(-4));
                const auto tokens = current();
                painter->save();
                painter->setFont(Type::bodyStrong());
                painter->setPen(QColor::fromRgb(tokens.textPrimary));
                const auto name = painter->fontMetrics().elidedText(displayName, Qt::ElideMiddle, bounds.width());
                const auto flags = QStyle::visualAlignment(row.direction, Qt::AlignLeading) | Qt::AlignVCenter;
                const auto captionFont = Type::caption();
                const int titleHeight = painter->fontMetrics().height();
                const int captionHeight = QFontMetrics(captionFont).height();
                const int top = bounds.top() + (bounds.height() - titleHeight - captionHeight) / 2;
                const QRect title(bounds.left(), top, bounds.width(), titleHeight);
                const QRect folder(bounds.left(), title.bottom() + 1, bounds.width(), captionHeight);
                painter->drawText(title, flags, nameIsPath ? isolateLtr(name) : isolateBidi(name));
                painter->setFont(captionFont);
                painter->setPen(QColor::fromRgb((row.state & QStyle::State_Selected) ? tokens.textSelectedSecondary
                                                                                  : tokens.textSecondary));
                const auto elidedLoc =
                    painter->fontMetrics().elidedText(displayLocation, Qt::ElideMiddle, bounds.width());
                painter->drawText(folder, flags, locationIsPath ? isolateLtr(elidedLoc) : isolateBidi(elidedLoc));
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

        class WelcomeCrest final : public QWidget
        {
        public:
            explicit WelcomeCrest(QWidget* parent = nullptr)
                : QWidget(parent)
            {
                setObjectName(QStringLiteral("qaflWelcomeCrest"));
                setFixedSize(Metrics::s(84), Metrics::s(84));
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                QPainter painter(this);
                if (Settings::neutrals() == Settings::Neutrals::Warm) {
                    painter.setRenderHint(QPainter::Antialiasing);
                    const QColor brass(current().favoriteStar);
                    painter.setPen(QPen(brass, 1.5));
                    painter.drawRoundedRect(QRectF(1.25, 1.25, 81.5, 81.5), Metrics::sf(21.25), Metrics::sf(21.25));
                }
                painter.drawPixmap(QPointF(8, 8),
                                   icons()->applicationIcon().pixmap(Metrics::size(68, 68), devicePixelRatioF()));
            }
        };

        class ResponsiveChoices final : public QWidget
        {
        public:
            explicit ResponsiveChoices(QWidget* parent = nullptr)
                : QWidget(parent)
                , m_grid(new QGridLayout(this))
            {
                m_grid->setContentsMargins(0, 0, 0, 0);
                m_grid->setHorizontalSpacing(12);
                m_grid->setVerticalSpacing(12);
            }

            void addCard(PageButton* card)
            {
                card->setParent(this);
                m_cards.append(card);
                relayout(width() >= 560 || width() == 0);
            }

        protected:
            void resizeEvent(QResizeEvent* event) override
            {
                QWidget::resizeEvent(event);
                const bool threeCol = event->size().width() >= 560;
                if (threeCol != m_threeColumns) {
                    relayout(threeCol);
                }
            }

        private:
            void relayout(bool threeColumns)
            {
                m_threeColumns = threeColumns;
                while (m_grid->count() > 0) {
                    m_grid->takeAt(0);
                }
                for (int col = 0; col < 3; ++col) {
                    m_grid->setColumnStretch(col, 0);
                }
                for (int i = 0; i < m_cards.size(); ++i) {
                    if (threeColumns) {
                        m_grid->addWidget(m_cards[i], 0, i);
                        m_grid->setColumnStretch(i, 1);
                    } else {
                        m_grid->addWidget(m_cards[i], i, 0);
                    }
                }
                if (!threeColumns) {
                    m_grid->setColumnStretch(0, 1);
                }
            }

            QGridLayout* const m_grid;
            QList<PageButton*> m_cards;
            bool m_threeColumns = true;
        };

        class WelcomePage
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::WelcomePage)

        public:
            /// Replaces the stock welcome screen content with the Qafl welcome page, wiring its buttons
            /// to the existing create, open and import actions.
            static void install(WelcomeWidget* welcome, QAction* create, QAction* open, QAction* import)
            {
                auto logo = welcome->findChild<QLabel*>("iconLabel");
                auto title = welcome->findChild<QLabel*>("welcomeLabel");
                auto recentTitle = welcome->findChild<QLabel*>("recentLabel");
                auto recentList = welcome->findChild<QListWidget*>("recentListWidget");

                auto unused = new QWidget(welcome);
                unused->hide();
                welcome->findChild<QLabel*>("startLabel")->setParent(unused);
                logo->setParent(unused);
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
                outer->setContentsMargins(Metrics::margins(24, 24));
                outer->addStretch();
                auto column = new QWidget(body);
                column->setObjectName("qaflWelcomeColumn");
                column->setMaximumWidth(Metrics::s(760));
                column->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
                auto centered = new QHBoxLayout;
                centered->addStretch();
                centered->addWidget(column, 100);
                centered->addStretch();
                outer->addLayout(centered);
                outer->addStretch();

                auto content = new QVBoxLayout(column);
                content->setContentsMargins(0, 0, 0, 0);
                content->setSpacing(Metrics::s(10));
                content->addWidget(new WelcomeCrest(column), 0, Qt::AlignHCenter);
                content->addSpacing(6);
                title->setText(tr("Welcome to Qafl"));
                title->setAlignment(Qt::AlignCenter);
                Type::apply(title, Type::display);
                content->addWidget(title);
                auto tagline = plainLabel(tr("Free, offline, no account needed. Your passwords stay on this computer."), true);
                tagline->setProperty("qaflSecondary", true);
                tagline->setAlignment(Qt::AlignCenter);
                content->addWidget(tagline);
                content->addSpacing(14);

                auto* choices = new ResponsiveChoices(column);
                choices->setObjectName(QStringLiteral("qaflWelcomeChoices"));
                auto createCard = makeChoice(create,
                                             "qaflWelcomeCreate",
                                             tr("Create a new vault"),
                                             tr("Start fresh in under a minute."));
                auto openCard = makeChoice(open,
                                           "qaflWelcomeOpen",
                                           tr("Open an existing vault"),
                                           tr("Open a .kdbx file from KeePassXC, KeePassDX or Strongbox."));
                auto importCard = makeChoice(import,
                                             "qaflWelcomeImport",
                                             tr("Import from another app"),
                                             tr("Bitwarden, 1Password, CSV or KeePass 1."));
                choices->addCard(createCard);
                choices->addCard(openCard);
                choices->addCard(importCard);
                content->addWidget(choices);

#ifdef KPXC_FEATURE_NETWORK
                auto* openCloud = new QPushButton(tr("Open a vault from Google Drive or Dropbox"), column);
                openCloud->setObjectName(QStringLiteral("qaflWelcomeOpenCloud"));
                openCloud->setAccessibleName(openCloud->text());
                openCloud->setIcon(IconTheme::outlineIcon(QStringLiteral("cloud")));
                openCloud->setIconSize(Metrics::size(16, 16));
                openCloud->setProperty("qaflLinkButton", true);
                openCloud->setCursor(Qt::PointingHandCursor);
                openCloud->setAutoDefault(false);
                Type::apply(openCloud, Type::body);
                installThemeRefresh(openCloud, [openCloud = QPointer<QPushButton>(openCloud)] {
                    if (openCloud) {
                        openCloud->setIcon(IconTheme::outlineIcon(QStringLiteral("cloud")));
                    }
                });
                QObject::connect(openCloud, &QPushButton::clicked, welcome, [welcome] {
                    const QString path = Qafl::OpenFromCloud::promptAndDownloadVault(welcome->window());
                    if (!path.isEmpty()) {
                        emit welcome->openDatabaseFile(path);
                    }
                });
                content->addWidget(openCloud, 0, Qt::AlignHCenter);
#endif

                // The upstream import button stays reachable (and keeps its connections) as a small link row.
                auto moreImport = welcome->findChild<QPushButton*>("buttonImport");
                moreImport->setParent(column);
                moreImport->setIcon(QIcon());
                moreImport->setText(tr("More import options…"));
                moreImport->setProperty("qaflLinkButton", true);
                moreImport->setCursor(Qt::PointingHandCursor);
                Qafl::repolish(moreImport);
                content->addWidget(moreImport, 0, Qt::AlignHCenter);

                auto recents = new QWidget(column);
                auto recentLayout = new QVBoxLayout(recents);
                recentLayout->setContentsMargins(0, Metrics::s(Metrics::Space3), 0, 0);
                recentLayout->setSpacing(Metrics::s(6));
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
#ifdef KPXC_FEATURE_NETWORK
                QWidget::setTabOrder(importCard, openCloud);
                QWidget::setTabOrder(openCloud, moreImport);
#else
                QWidget::setTabOrder(importCard, moreImport);
#endif
                QWidget::setTabOrder(moreImport, recentList);
            }

        private:
            static PageButton* makeChoice(QAction* action,
                                          const char* name,
                                          const QString& title,
                                          const QString& caption)
            {
                auto button = new PageButton;
                button->setObjectName(name);
                button->setProperty("qaflWelcomeChoice", true);
                button->setAccessibleName(title);
                button->setAccessibleDescription(caption);
                button->setMinimumHeight(Metrics::s(112));
                button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
                button->setCursor(Qt::PointingHandCursor);
                auto col = new QVBoxLayout(button);
                col->setContentsMargins(Metrics::margins(16, 16));
                col->setSpacing(Metrics::s(Metrics::Space2));
                auto icon = new QLabel(button);
                icon->setPixmap(action->icon().pixmap(Metrics::size(24, 24), button->devicePixelRatioF()));
                icon->setAttribute(Qt::WA_TransparentForMouseEvents);
                button->setIconLabel(icon, action);
                col->addWidget(icon, 0, Qt::AlignLeading);
                auto heading = plainLabel(title, true);
                Type::apply(heading, Type::bodyStrong);
                heading->setAttribute(Qt::WA_TransparentForMouseEvents);
                col->addWidget(heading);
                auto subtitle = plainLabel(caption, true);
                subtitle->setProperty("qaflSecondary", true);
                subtitle->setAttribute(Qt::WA_TransparentForMouseEvents);
                col->addWidget(subtitle);
                col->addStretch(1);
                QObject::connect(button, &QPushButton::clicked, action, &QAction::trigger);
                QObject::connect(action, &QAction::changed, button, [action, button] {
                    button->setEnabled(action->isEnabled());
                });
                button->setEnabled(action->isEnabled());
                return button;
            }
        };
    } // namespace

    namespace Onboarding
    {
        void installWelcome(WelcomeWidget* welcome, QAction* create, QAction* open, QAction* import)
        {
            WelcomePage::install(welcome, create, open, import);
        }
    } // namespace Onboarding
} // namespace Qafl
