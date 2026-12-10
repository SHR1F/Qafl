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
#include <QGradient>
#include <QPainterPath>
#include <QPixmap>
#include <QPointer>
#include <QResizeEvent>
#include <QScrollArea>
#include <QScrollBar>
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
                const auto captionFont = Type::caption();
                const QFontMetrics captionMetrics(captionFont);
                // No last-opened timestamp is stored for recents; show the file's
                // modification date instead so the row still carries a date.
                QString timeText;
                if (file.exists() && file.lastModified().isValid()) {
                    timeText = Settings::uiLocale().toString(file.lastModified(), QLocale::ShortFormat);
                }
                const int timeGap = timeText.isEmpty() ? 0 : Metrics::s(8);
                const int timeWidth = timeText.isEmpty() ? 0 : captionMetrics.horizontalAdvance(timeText);
                painter->save();
                painter->setFont(Type::bodyStrong());
                painter->setPen(QColor::fromRgb(tokens.textPrimary));
                const int titleHeight = painter->fontMetrics().height();
                const int captionHeight = captionMetrics.height();
                const int top = bounds.top() + (bounds.height() - titleHeight - captionHeight) / 2;
                const QRect title(bounds.left(), top, bounds.width() - timeWidth - timeGap, titleHeight);
                const QRect folder(bounds.left(), title.bottom() + 1, bounds.width(), captionHeight);
                const auto name = painter->fontMetrics().elidedText(displayName, Qt::ElideMiddle, title.width());
                const auto flags = QStyle::visualAlignment(row.direction, Qt::AlignLeading) | Qt::AlignVCenter;
                painter->drawText(title, flags, nameIsPath ? isolateLtr(name) : isolateBidi(name));
                painter->setFont(captionFont);
                const auto secondaryPen = (row.state & QStyle::State_Selected) ? tokens.textSelectedSecondary
                                                                                : tokens.textSecondary;
                painter->setPen(QColor::fromRgb(secondaryPen));
                if (!timeText.isEmpty()) {
                    const QRect timeRect(bounds.right() - timeWidth + 1, top, timeWidth, titleHeight);
                    const auto timeFlags =
                        QStyle::visualAlignment(row.direction, Qt::AlignTrailing) | Qt::AlignVCenter;
                    painter->drawText(timeRect, timeFlags, timeText);
                }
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
                setFixedSize(Metrics::s(56), Metrics::s(56));
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                QPainter painter(this);
                if (Settings::neutrals() == Settings::Neutrals::Warm) {
                    painter.setRenderHint(QPainter::Antialiasing);
                    const QColor brass(current().favoriteStar);
                    painter.setPen(QPen(brass, 1.5));
                    const qreal side = Metrics::sf(53.5);
                    painter.drawRoundedRect(QRectF(Metrics::sf(1.25), Metrics::sf(1.25), side, side), Metrics::sf(14.0), Metrics::sf(14.0));
                }
                painter.drawPixmap(QPointF(Metrics::sf(6.0), Metrics::sf(6.0)),
                                   icons()->applicationIcon().pixmap(Metrics::size(44, 44), devicePixelRatioF()));
            }
        };


        class WelcomeCard final : public QWidget
        {
        public:
            explicit WelcomeCard(QWidget* parent)
                : QWidget(parent)
            {
                setAttribute(Qt::WA_StyledBackground, false);
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                const auto colors = current();
                const qreal radius = Metrics::sf(Metrics::RadiusContainer);
                painter.setBrush(QColor(colors.bgSurface));
                painter.setPen(QPen(QColor(colors.borderStrong), 1.0));
                painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);
            }
        };

        class WelcomeBackground final : public QWidget
        {
        public:
            explicit WelcomeBackground(QWidget* parent)
                : QWidget(parent)
            {
                setObjectName(QStringLiteral("qaflWelcomeBackground"));
                setAttribute(Qt::WA_OpaquePaintEvent);
                installThemeRefresh(this, [this] { update(); });
            }

            void setCard(QWidget* card)
            {
                m_card = card;
                if (m_card) {
                    m_card->installEventFilter(this);
                }
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (watched == m_card.data()) {
                    const auto type = event->type();
                    if (type == QEvent::Move || type == QEvent::Resize) {
                        // Repaint the card frame margin (shadow included) so the shadow
                        // follows geometry changes such as the recents list populating.
                        const QRect rect(m_card->mapTo(this, QPoint(0, 0)), m_card->size());
                        update(rect.adjusted(-Metrics::s(24), -Metrics::s(24), Metrics::s(24), Metrics::s(32)));
                    }
                }
                return QWidget::eventFilter(watched, event);
            }

            void paintEvent(QPaintEvent*) override
            {
                if (!isActive()) {
                    return;
                }
                const auto theme = current();
                QPainter painter(this);
                painter.fillRect(rect(), QColor(theme.bgWindow));
                if (!isHighContrast() && width() >= 600) {
                    painter.setRenderHint(QPainter::Antialiasing);
                    const qreal opacity = Onboarding::latticeOpacity(isDark());
                    const auto radius = 0.42 * std::hypot(width(), height());
                    QColor accent(theme.accent);
                    QRadialGradient fade(QRectF(rect()).center(), radius);
                    accent.setAlphaF(0);
                    fade.setColorAt(0, accent);
                    fade.setColorAt(0.5, accent);
                    accent.setAlphaF(static_cast<float>(opacity * 0.5));
                    fade.setColorAt(0.8, accent);
                    accent.setAlphaF(static_cast<float>(opacity));
                    fade.setColorAt(1, accent);
                    painter.fillPath(Onboarding::latticeStrokes(size()), fade);
                }
                if (m_card && !m_card->size().isEmpty()) {
                    const QPoint topLeft = m_card->mapTo(this, QPoint(0, 0));
                    const QRectF cardRect(QPointF(topLeft), QSizeF(m_card->size()));
                    if (cardRect.intersects(QRectF(rect()))) {
                        Painter::drawCardShadow(painter, cardRect, Metrics::sf(Metrics::RadiusContainer));
                    }
                }
            }

        private:
            QPointer<QWidget> m_card;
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
                for (const auto name : {"buttonNewDatabase", "buttonOpenDatabase", "buttonImport"}) {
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
                auto background = new WelcomeBackground(welcome);
                layout->addWidget(background);
                auto centered = new QGridLayout(background);
                centered->setContentsMargins(Metrics::margins(Metrics::Space4, Metrics::Space4));
                centered->setSpacing(0);
                // The scroll area takes the whole height; the body inside it centres the card,
                // so the card is never folded below a short viewport.
                centered->setRowStretch(1, 1);
                centered->setColumnStretch(0, 1);
                centered->setColumnStretch(1, 100);
                centered->setColumnStretch(2, 1);

                auto scroll = new QScrollArea(background);
                scroll->setWidgetResizable(true);
                // Expand to fill the grid cell; with the default Preferred policy the
                // viewport stays at its sizeHint height and the card bottom is folded away.
                scroll->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
                // The shadow is painted by the background from the card's mapped
                // geometry, so it must follow scrolling.
                QObject::connect(scroll->verticalScrollBar(), &QScrollBar::valueChanged, background, [background] {
                    background->update();
                });
                scroll->setFrameShape(QFrame::NoFrame);
                scroll->setFocusPolicy(Qt::NoFocus);
                scroll->viewport()->setAutoFillBackground(false);
                auto body = new QWidget;
                body->setObjectName("qaflWelcomeBody");
                body->setAttribute(Qt::WA_StyledBackground, false);
                body->setAutoFillBackground(false);
                scroll->setWidget(body);
                centered->addWidget(scroll, 1, 1);

                auto outer = new QVBoxLayout(body);
                outer->setContentsMargins(Metrics::margins(Metrics::Space4, Metrics::Space4));
                outer->addStretch();
                auto card = new WelcomeCard(background);
                card->setObjectName(QStringLiteral("qaflWelcomeCard"));
                card->setMaximumWidth(Metrics::s(400));
                card->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
                background->setCard(card);
                auto centeredRow = new QHBoxLayout;
                centeredRow->addStretch();
                centeredRow->addWidget(card, 100);
                centeredRow->addStretch();
                outer->addLayout(centeredRow);
                outer->addStretch();

                auto content = new QVBoxLayout(card);
                content->setContentsMargins(
                    Metrics::margins(Metrics::Space8, Metrics::Space8, Metrics::Space8, Metrics::Space6));
                content->setSpacing(0);
                content->addWidget(new WelcomeCrest(card), 0, Qt::AlignHCenter);
                content->addSpacing(Metrics::s(Metrics::Space3));
                title->setText(tr("Welcome to Qafl"));
                title->setAlignment(Qt::AlignCenter);
                Type::apply(title, Type::display);
                content->addWidget(title);
                content->addSpacing(Metrics::s(Metrics::Space2));
                auto tagline = plainLabel(tr("Free, offline, no account needed. Your passwords stay on this computer."), true);
                tagline->setProperty("qaflSecondary", true);
                tagline->setAlignment(Qt::AlignCenter);
                content->addWidget(tagline);
                content->addSpacing(Metrics::s(Metrics::Space4));

                const auto makeActionButton = [card](QAction* action, const char* name, const QString& text, bool primary) {
                    auto* button = new PageButton(text, card);
                    button->setObjectName(name);
                    button->setProperty(primary ? "qaflPrimaryButton" : "qaflSecondaryButton", true);
                    button->setFixedHeight(Metrics::s(40));
                    button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
                    button->setIcon(action->icon());
                    button->setIconSize(Metrics::size(16, 16));
                    Type::apply(button, Type::controlLabelRegular);
                    QObject::connect(button, &QPushButton::clicked, action, &QAction::trigger);
                    QObject::connect(action, &QAction::changed, button, [action, button] {
                        button->setEnabled(action->isEnabled());
                    });
                    button->setEnabled(action->isEnabled());
                    return button;
                };
                auto* createButton = makeActionButton(create, "qaflWelcomeCreate", tr("Create a new vault"), true);
                content->addWidget(createButton);
                content->addSpacing(Metrics::s(Metrics::Space2));
                auto* openButton = makeActionButton(open, "qaflWelcomeOpen", tr("Open a vault file\u2026"), false);
                content->addWidget(openButton);
                content->addSpacing(Metrics::s(Metrics::Space2));

                auto* importLink = new PageButton(tr("Import from another app"), card);
                importLink->setObjectName(QStringLiteral("qaflWelcomeImport"));
                styleWelcomeLink(importLink);
                QObject::connect(importLink, &QPushButton::clicked, import, &QAction::trigger);
                QObject::connect(import, &QAction::changed, importLink, [import, importLink] {
                    importLink->setEnabled(import->isEnabled());
                });
                importLink->setEnabled(import->isEnabled());
                content->addWidget(importLink, 0, Qt::AlignHCenter);

#ifdef KPXC_FEATURE_NETWORK
                content->addSpacing(Metrics::s(Metrics::Space1));
                auto* openCloud = new QPushButton(tr("Open a vault from Google Drive or Dropbox"), card);
                openCloud->setObjectName(QStringLiteral("qaflWelcomeOpenCloud"));
                openCloud->setAccessibleName(openCloud->text());
                openCloud->setIcon(IconTheme::outlineIcon(QStringLiteral("cloud")));
                openCloud->setIconSize(Metrics::size(16, 16));
                styleWelcomeLink(openCloud);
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

                auto recents = new QWidget(card);
                auto recentLayout = new QVBoxLayout(recents);
                recentLayout->setContentsMargins(0, Metrics::s(Metrics::Space4), 0, 0);
                recentLayout->setSpacing(Metrics::s(Metrics::Space2));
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
                auto updateRecents = [recentList, recents, card, body] {
                    const auto count = recentList->count();
                    for (int row = 0; row < count; ++row) {
                        auto item = recentList->item(row);
                        item->setToolTip(item->text());
                    }
                    const int visibleRows = qMin(count, 3);
                    recentList->setFixedHeight(visibleRows * recentRowHeight() + Metrics::s(2));
                    recents->setVisible(count > 0);
                    // Settle layouts synchronously so the card height includes the
                    // recents block at first paint instead of overflowing below it.
                    if (recents->layout()) {
                        recents->layout()->activate();
                    }
                    if (card->layout()) {
                        card->layout()->activate();
                    }
                    if (body->layout()) {
                        body->layout()->activate();
                    }
                };
                QObject::connect(recentList->model(), &QAbstractItemModel::rowsInserted, recents, updateRecents);
                QObject::connect(recentList->model(), &QAbstractItemModel::modelReset, recents, updateRecents);
                QObject::connect(config(), &Config::changed, welcome, [welcome](Config::ConfigKey key) {
                    if (key == Config::LastDatabases) {
                        welcome->refreshLastDatabases();
                    }
                });
                updateRecents();
                QWidget::setTabOrder(createButton, openButton);
                QWidget::setTabOrder(openButton, importLink);
#ifdef KPXC_FEATURE_NETWORK
                QWidget::setTabOrder(importLink, openCloud);
                QWidget::setTabOrder(openCloud, recentList);
#else
                QWidget::setTabOrder(importLink, recentList);
#endif
            }

        private:
            static void styleWelcomeLink(QPushButton* button)
            {
                button->setAutoDefault(false);
                button->setProperty("qaflLinkButton", true);
                button->setProperty("qaflUnlockLink", true);
                button->setCursor(Qt::PointingHandCursor);
                button->setStyleSheet(
                    QStringLiteral("QPushButton[qaflLinkButton=\"true\"] { background: transparent;"
                                   " border: 2px solid transparent; text-decoration: none; }"
                                   "QPushButton[qaflLinkButton=\"true\"]:hover { background: transparent;"
                                   " text-decoration: underline; }"
                                   "QPushButton[qaflLinkButton=\"true\"]:focus { border: %1px solid palette(highlight); }")
                        .arg(focusRingWidth()));
                Qafl::repolish(button);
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
