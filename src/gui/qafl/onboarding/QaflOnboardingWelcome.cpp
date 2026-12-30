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
#include "gui/styles/qafl/QaflDoor.h"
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
                const QRect title = QStyle::visualRect(
                    row.direction, bounds, QRect(bounds.left(), top, bounds.width() - timeWidth - timeGap, titleHeight));
                const QRect folder(bounds.left(), title.bottom() + 1, bounds.width(), captionHeight);
                const auto name = painter->fontMetrics().elidedText(displayName, Qt::ElideMiddle, title.width());
                const auto flags = QStyle::visualAlignment(row.direction, Qt::AlignLeading) | Qt::AlignVCenter;
                painter->drawText(title, flags, nameIsPath ? isolateLtr(name) : isolateBidi(name));
                painter->setFont(captionFont);
                const auto secondaryPen = (row.state & QStyle::State_Selected) ? tokens.textSelectedSecondary
                                                                                : tokens.textSecondary;
                painter->setPen(QColor::fromRgb(secondaryPen));
                if (!timeText.isEmpty()) {
                    const QRect timeRect = QStyle::visualRect(
                        row.direction, bounds, QRect(bounds.right() - timeWidth + 1, top, timeWidth, titleHeight));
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

        // One way to start: an icon, what it does and one line about it. The first choice is the filled bolt,
        // the others share a panel.
        class ChoiceRow final : public PageButton
        {
        public:
            ChoiceRow(const char* icon, const QString& text, const QString& line, bool main, QWidget* parent)
                : PageButton(text, parent)
                , m_icon(QString::fromLatin1(icon))
                , m_line(line)
                , m_main(main)
            {
                setCursor(Qt::PointingHandCursor);
                setAttribute(Qt::WA_Hover);
                setFixedHeight(Metrics::s(main ? 72 : 60));
                setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
                setAccessibleDescription(line);
            }

            void setRule(bool rule)
            {
                m_rule = rule;
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                const auto t = current();
                const bool on = isEnabled();
                const bool rtl = isRightToLeft();
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                const auto visual = [this](const QRect& logical) {
                    return QStyle::visualRect(layoutDirection(), rect(), logical);
                };
                QColor title(on ? t.textPrimary : t.textDisabled);
                QColor line(on ? t.textSecondary : t.textDisabled);
                QColor mark(on ? t.accent : t.textDisabled);
                const bool lit = on && (underMouse() || isDown());
                const qreal ring = focusRingWidth();
                if (m_main) {
                    QRectF body(rect());
                    if (hasFocus()) {
                        painter.setPen(QPen(QColor(t.accent), ring));
                        painter.setBrush(Qt::NoBrush);
                        painter.drawPath(shape(body.adjusted(ring / 2, ring / 2, -ring / 2, -ring / 2), rtl));
                        const qreal inset = ring + Metrics::FocusRingOffset;
                        body.adjust(inset, inset, -inset, -inset);
                    }
                    painter.setPen(Qt::NoPen);
                    painter.setBrush(QColor(!on ? t.bgControl : lit ? t.accentHover : t.accent));
                    painter.drawPath(shape(body, rtl));
                    if (on) {
                        title = line = mark = QColor(t.accentOn);
                    }
                } else {
                    const QRectF pill = QRectF(rect()).adjusted(3, 3, -3, -3);
                    if (m_rule) {
                        const int inset = Metrics::s(TextStart);
                        painter.fillRect(visual(QRect(inset, 0, width() - inset - Metrics::s(16), 1)),
                                         QColor(t.borderSubtle));
                    }
                    if (lit) {
                        painter.setPen(Qt::NoPen);
                        painter.setBrush(QColor(isDown() ? t.accentSubtle : t.bgControlHover));
                        painter.drawRoundedRect(pill, Metrics::sf(Metrics::RadiusControl), Metrics::sf(Metrics::RadiusControl));
                    }
                    if (hasFocus()) {
                        painter.setPen(QPen(QColor(t.accent), ring));
                        painter.setBrush(Qt::NoBrush);
                        painter.drawRoundedRect(pill.adjusted(ring / 2, ring / 2, -ring / 2, -ring / 2),
                                                Metrics::sf(Metrics::RadiusControl),
                                                Metrics::sf(Metrics::RadiusControl));
                    }
                }
                const QSize side = Metrics::size(22, 22);
                painter.drawPixmap(visual(QRect(QPoint(Metrics::s(20), (height() - side.height()) / 2), side)),
                                   icons()->icon(m_icon, true, mark).pixmap(side, devicePixelRatioF()));

                const QFontMetrics titleMetrics(Type::bodyStrong());
                const QFontMetrics lineMetrics(Type::caption());
                const int gap = Metrics::s(2);
                const int total = titleMetrics.height() + (m_line.isEmpty() ? 0 : gap + lineMetrics.height());
                const int left = Metrics::s(TextStart);
                const int width = this->width() - left - Metrics::s(m_main ? 28 : 20);
                const auto flags = QStyle::visualAlignment(layoutDirection(), Qt::AlignLeading) | Qt::AlignVCenter;
                QRect row = visual(QRect(left, (height() - total) / 2, width, titleMetrics.height()));
                painter.setLayoutDirection(layoutDirection());
                painter.setFont(Type::bodyStrong());
                painter.setPen(title);
                painter.drawText(row, flags | Qt::TextSingleLine, titleMetrics.elidedText(text(), Qt::ElideRight, width));
                if (!m_line.isEmpty()) {
                    row = QRect(row.left(), row.bottom() + 1 + gap, row.width(), lineMetrics.height());
                    painter.setFont(Type::caption());
                    painter.setPen(line);
                    painter.drawText(row, flags | Qt::TextSingleLine, lineMetrics.elidedText(m_line, Qt::ElideRight, width));
                }
            }

        private:
            static constexpr int TextStart = 58;

            static QPainterPath shape(const QRectF& rect, bool rtl)
            {
                return Painter::boltPath(rect, Metrics::sf(14.0), rect.height() / 2, rtl);
            }

            const QString m_icon;
            const QString m_line;
            const bool m_main;
            bool m_rule = false;
        };

        // The panel that holds the other choices, and the vaults opened before.
        class ChoicePanel final : public QWidget
        {
        public:
            explicit ChoicePanel(QWidget* parent)
                : QWidget(parent)
            {
                installThemeRefresh(this, [this] { update(); });
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                const auto t = current();
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                const qreal radius = Metrics::sf(Metrics::RadiusContainer);
                painter.setBrush(QColor(t.bgSurface));
                painter.setPen(isHighContrast() ? QPen(QColor(t.borderStrong), 1.0) : QPen(Qt::NoPen));
                painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);
            }
        };

        // The door stands beside the choices, or above them once the window is too narrow for both.
        class WelcomeLayout final : public QObject
        {
        public:
            WelcomeLayout(QWidget* page, QBoxLayout* row, Door::Side* door)
                : QObject(page)
                , m_page(page)
                , m_row(row)
                , m_door(door)
            {
                page->installEventFilter(this);
                fit();
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (event->type() == QEvent::Resize) {
                    fit();
                } else if (event->type() == QEvent::Show && isActive() && !Settings::doorWritten()) {
                    Settings::setDoorWritten(true);
                    m_door->surface()->write();
                }
                return QObject::eventFilter(watched, event);
            }

        private:
            void fit()
            {
                const bool band = m_page->width() < Metrics::s(760);
                if (band != m_door->isBand() || !m_fitted) {
                    m_fitted = true;
                    m_door->setBand(band);
                    m_row->setDirection(band ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
                }
                if (band) {
                    m_door->setMinimumSize(0, Metrics::s(156));
                    m_door->setMaximumSize(QWIDGETSIZE_MAX, Metrics::s(156));
                } else {
                    // In steps, so that dragging the window edge does not redraw the door all the time.
                    const int step = Metrics::s(40);
                    const int width = std::clamp(m_page->width() * 2 / 5 / step * step, Metrics::s(320), Metrics::s(520));
                    m_door->setMinimumSize(width, 0);
                    m_door->setMaximumSize(width, QWIDGETSIZE_MAX);
                }
            }

            QWidget* const m_page;
            QBoxLayout* const m_row;
            Door::Side* const m_door;
            bool m_fitted = false;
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
                    page->layout()->setContentsMargins(0, 0, 0, 0);
                    page->layout()->setSpacing(0);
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

                auto layout = new QBoxLayout(QBoxLayout::LeftToRight, welcome);
                layout->setContentsMargins(0, 0, 0, 0);
                layout->setSpacing(0);
                auto* door = new Door::Side(tr("Your passwords, behind your own door"),
                                            tr("Free, offline, no account needed. Your passwords stay on this computer."),
                                            welcome);
                door->setObjectName(QStringLiteral("qaflWelcomeDoor"));
                layout->addWidget(door);

                auto scroll = new QScrollArea(welcome);
                scroll->setWidgetResizable(true);
                scroll->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
                scroll->setFrameShape(QFrame::NoFrame);
                scroll->setFocusPolicy(Qt::NoFocus);
                scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
                auto body = new QWidget;
                body->setObjectName("qaflWelcomeBody");
                scroll->setWidget(body);
                layout->addWidget(scroll, 1);
                new WelcomeLayout(welcome, layout, door);

                auto outer = new QVBoxLayout(body);
                outer->setContentsMargins(Metrics::margins(Metrics::Space8, Metrics::Space6));
                outer->addStretch(5);
                auto card = new QWidget(body);
                card->setObjectName(QStringLiteral("qaflWelcomeCard"));
                card->setMaximumWidth(Metrics::s(460));
                card->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
                auto centeredRow = new QHBoxLayout;
                centeredRow->addStretch();
                centeredRow->addWidget(card, 100);
                centeredRow->addStretch();
                outer->addLayout(centeredRow);
                outer->addStretch(6);

                auto content = new QVBoxLayout(card);
                content->setContentsMargins(0, 0, 0, 0);
                content->setSpacing(0);
                title->setText(tr("Welcome to Qafl"));
                title->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                Type::apply(title, Type::display);
                content->addWidget(title);
                auto lead = plainLabel(tr("How would you like to start?"), true);
                lead->setProperty("qaflSecondary", true);
                content->addWidget(lead);
                content->addSpacing(Metrics::s(Metrics::Space4));

                const auto follow = [](ChoiceRow* row, QAction* action) {
                    QObject::connect(row, &QPushButton::clicked, action, &QAction::trigger);
                    QObject::connect(action, &QAction::changed, row, [action, row] {
                        row->setEnabled(action->isEnabled());
                    });
                    row->setEnabled(action->isEnabled());
                };
                auto* createButton = new ChoiceRow(
                    "document-new", tr("Create a new vault"), tr("Takes about a minute."), true, card);
                createButton->setObjectName(QStringLiteral("qaflWelcomeCreate"));
                follow(createButton, create);
                content->addWidget(createButton);
                content->addSpacing(Metrics::s(Metrics::Space3));

                auto* others = new ChoicePanel(card);
                auto* othersLayout = new QVBoxLayout(others);
                othersLayout->setContentsMargins(0, 0, 0, 0);
                othersLayout->setSpacing(0);
                content->addWidget(others);
                auto* importLink = new ChoiceRow("document-import",
                                                 tr("Import from another app"),
                                                 tr("1Password, Bitwarden, a browser or a CSV file"),
                                                 false,
                                                 others);
                importLink->setObjectName(QStringLiteral("qaflWelcomeImport"));
                follow(importLink, import);
                othersLayout->addWidget(importLink);
                auto* openButton = new ChoiceRow(
                    "document-open", tr("Open a vault file\u2026"), tr("A .kdbx file on this computer"), false, others);
                openButton->setObjectName(QStringLiteral("qaflWelcomeOpen"));
                openButton->setRule(true);
                follow(openButton, open);
                othersLayout->addWidget(openButton);

#ifdef KPXC_FEATURE_NETWORK
                auto* openCloud = new ChoiceRow("cloud",
                                                tr("Open a vault from the cloud"),
                                                tr("Google Drive, Dropbox, WebDAV or a synced folder"),
                                                false,
                                                others);
                openCloud->setObjectName(QStringLiteral("qaflWelcomeOpenCloud"));
                openCloud->setRule(true);
                QObject::connect(openCloud, &QPushButton::clicked, welcome, [welcome] {
                    const QString path = Qafl::OpenFromCloud::promptAndDownloadVault(welcome->window());
                    if (!path.isEmpty()) {
                        emit welcome->openDatabaseFile(path);
                    }
                });
                othersLayout->addWidget(openCloud);
#endif

                auto recents = new QWidget(card);
                auto recentLayout = new QVBoxLayout(recents);
                recentLayout->setContentsMargins(0, Metrics::s(Metrics::Space6), 0, 0);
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
                QWidget::setTabOrder(createButton, importLink);
                QWidget::setTabOrder(importLink, openButton);
#ifdef KPXC_FEATURE_NETWORK
                QWidget::setTabOrder(openButton, openCloud);
                QWidget::setTabOrder(openCloud, recentList);
#else
                QWidget::setTabOrder(openButton, recentList);
#endif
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
