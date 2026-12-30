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
#include "gui/qafl/onboarding/QaflDoorTrouble.h"
#include "gui/qafl/onboarding/QaflOnboarding.h"
#include "gui/qafl/onboarding/QaflVaultSign.h"
#include "gui/qafl/onboarding/QaflOnboarding_p.h"
#include "gui/styles/qafl/QaflMetrics.h"

#include "gui/styles/qafl/QaflIcons.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/styles/qafl/QaflCards.h"
#include "gui/qafl/shell/QaflLayout.h"
#include "gui/styles/qafl/QaflDoor.h"
#include "gui/styles/qafl/QaflMotion.h"
#ifdef KPXC_FEATURE_NETWORK
#include "gui/qafl/vault/QaflOpenFromCloud.h"
#include "cloud/CloudSyncManager.h"
#endif
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflTokens.h"
#include "gui/styles/qafl/QaflTrace.h"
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
#include <QMouseEvent>
#include <QLocale>
#include <QPainter>
#include <QtMath>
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
#include <optional>

namespace Qafl
{
    using namespace detail;

    namespace
    {
        constexpr int FieldHeight = 54;
        constexpr int GoSide = 42;

        // The big lock keeps its share of the door: a quarter of its height, never too small to read.
        class LockSpace final : public QWidget
        {
        public:
            LockSpace(QWidget* door, QWidget* parent)
                : QWidget(parent)
            {
                setObjectName(QStringLiteral("qaflUnlockCrest"));
                setAttribute(Qt::WA_TransparentForMouseEvents);
                setAttribute(Qt::WA_NoSystemBackground);
                door->installEventFilter(this);
                fit(door->height());
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (event->type() == QEvent::Resize) {
                    fit(static_cast<QResizeEvent*>(event)->size().height());
                }
                return QWidget::eventFilter(watched, event);
            }

        private:
            void fit(int doorHeight)
            {
                const int side = std::clamp(doorHeight * 28 / 100, Metrics::s(88), Metrics::s(208));
                if (height() != side || minimumHeight() != side) {
                    setFixedSize(side, side);
                }
            }
        };

        // One shape around the password, its icons and the arrow that opens: the bolt, on the door.
        class DoorField final : public QWidget
        {
        public:
            DoorField(QLineEdit* edit, QWidget* parent)
                : QWidget(parent)
                , m_edit(edit)
            {
                setObjectName(QStringLiteral("qaflUnlockField"));
                setFixedHeight(Metrics::s(FieldHeight));
                setCursor(Qt::IBeamCursor);
                edit->installEventFilter(this);
                connect(edit, &QLineEdit::textChanged, this, [this] { fitFont(); });
                fitFont();
                fitSide();
                installThemeRefresh(this, [this] { update(); });
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                switch (event->type()) {
                case QEvent::FontChange:
                    fitFont();
                    break;
                case QEvent::LayoutDirectionChange:
                    fitSide();
                    break;
                case QEvent::FocusIn:
                case QEvent::FocusOut:
                case QEvent::DynamicPropertyChange:
                case QEvent::EnabledChange:
                    update();
                    break;
                default:
                    break;
                }
                return QWidget::eventFilter(watched, event);
            }

            void mousePressEvent(QMouseEvent*) override
            {
                m_edit->setFocus(Qt::MouseFocusReason);
            }

            void paintEvent(QPaintEvent*) override
            {
                const auto t = current();
                const auto brand = brandTokens(isDark());
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                const bool wrong = m_edit->property("qaflUnlockError").toBool();
                const bool focus = m_edit->hasFocus();
                const QColor edge(wrong        ? Door::ink(Door::Ink::Error).rgb()
                                  : !focus     ? (isHighContrast() ? t.borderInput : brand.doorText)
                                  : isHighContrast() ? t.accent
                                                     : brand.bolt);
                const qreal width = wrong || focus ? Metrics::sf(3.0) : 1.0;
                painter.setPen(QPen(edge, width));
                painter.setBrush(QColor(t.bgSurface));
                const QRectF body = QRectF(rect()).adjusted(width / 2, width / 2, -width / 2, -width / 2);
                painter.drawPath(Painter::boltPath(body, Metrics::sf(14.0), Metrics::sf(27.0), isRightToLeft()));
            }

        private:
            // The empty field speaks in the interface's font; what is typed keeps the password font.
            void fitFont()
            {
                const QFont words = Type::body();
                if (m_edit->font() != words) {
                    m_secret = m_edit->font();
                }
                const QFont& wanted = m_edit->text().isEmpty() ? words : m_secret;
                if (m_edit->font() != wanted) {
                    m_edit->setFont(wanted);
                }
            }

            // A password is always written from left to right, but it stands at the side where reading starts.
            void fitSide()
            {
                m_edit->setAlignment((m_edit->isRightToLeft() ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignAbsolute);
            }

            QLineEdit* const m_edit;
            QFont m_secret;
        };

        // Owns the primary button caption, the Windows Hello primary mode and the busy
        // state. Hello mode is derived from the enrolled state reported through
        // setHelloAvailable(), the user's "Use password instead" choice, and whether a
        // Hello prompt has already failed or been cancelled for this vault load.
        class UnlockButtonController : public QObject
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::UnlockCard)

        public:
            UnlockButtonController(QDialogButtonBox* box,
                                   QPushButton* unlock,
                                   DatabaseOpenWidget* page,
                                   QWidget* centralStack,
                                   QWidget* enterComponent,
                                   QLineEdit* edit,
                                   QPushButton* usePasswordLink,
                                   QPushButton* moreLink,
                                   QWidget* methodsBox,
                                   Door::Surface* door,
                                   QLayout* inField,
                                   QLayout* wide)
                : QObject(box)
                , m_box(box)
                , m_unlock(unlock)
                , m_page(page)
                , m_centralStack(centralStack)
                , m_enterComponent(enterComponent)
                , m_edit(edit)
                , m_usePasswordLink(usePasswordLink)
                , m_moreLink(moreLink)
                , m_methodsBox(methodsBox)
                , m_door(door)
                , m_inField(inField)
                , m_wide(wide)
                , m_timer(this)
            {
                setObjectName(QStringLiteral("qaflUnlockButtonController"));
                box->installEventFilter(this);
                if (m_page) {
                    m_page->installEventFilter(this);
                    connect(m_page, &DatabaseOpenWidget::openOperationFinished, this, [this] { syncBusy(); });
                    connect(m_page, &DatabaseOpenWidget::dialogFinished, this, [this](bool) { syncBusy(); });
                }
                if (m_centralStack) {
                    m_centralStack->installEventFilter(this);
                }
                if (m_usePasswordLink) {
                    connect(m_usePasswordLink, &QPushButton::clicked, this, [this] {
                        m_passwordChosen = true;
                        if (m_page) {
                            m_page->suppressAutoPromptForCurrentLoad(false);
                        }
                        applyMode();
                        if (m_edit) {
                            m_edit->setFocus();
                        }
                    });
                }
                // In Hello-primary mode the accepted signal must start quick unlock,
                // not the password path connected upstream in the constructor.
                QObject::disconnect(m_box, SIGNAL(accepted()), m_page, SLOT(openDatabase()));
                connect(m_box, &QDialogButtonBox::accepted, this, [this] {
                    // Use upstream's authoritative flag: an Enter pressed right after a failed
                    // attempt must not be swallowed.
                    if (!m_page || m_page->unlockingDatabase()) {
                        return;
                    }
                    if (inHelloMode()) {
                        m_page->triggerQuickUnlock();
                    } else {
                        QMetaObject::invokeMethod(m_page.data(), "openDatabase", Qt::DirectConnection);
                    }
                    syncBusy();
                });
                m_timer.setObjectName(QStringLiteral("qaflUnlockSpinnerTimer"));
                m_timer.setInterval(50);
                connect(&m_timer, &QTimer::timeout, this, &UnlockButtonController::tickSpinner);
                applyMode();
                syncBusy();
            }

            void setHelloAvailable(bool available)
            {
                m_helloAvailable = available;
                applyMode();
            }

            void resetForNewVault()
            {
                m_passwordChosen = false;
                m_helloAttempted = false;
                m_helloAvailable = false;
                applyMode();
                syncBusy();
            }

            bool inHelloMode() const
            {
                if (!m_helloAvailable || m_passwordChosen) {
                    return false;
                }
                // After a failed or cancelled prompt the password field returns.
                return !(m_helloAttempted && m_page && !m_page->isQuickUnlockPromptActive()
                         && !m_page->unlockingDatabase());
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (watched == m_box) {
                    if (event->type() == QEvent::LayoutRequest || event->type() == QEvent::Show) {
                        apply();
                    } else if (event->type() == QEvent::StyleChange || event->type() == QEvent::LanguageChange) {
                        // QDialogButtonBox can rebuild its layout and relabel standard buttons. A new
                        // theme also means a new icon colour.
                        m_iconState = -1;
                        QTimer::singleShot(0, this, &UnlockButtonController::apply);
                    }
                } else if (watched == m_page.data()) {
                    if (event->type() == QEvent::KeyPress && static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape
                        && m_page && m_page->unlockingDatabase()) {
                        // Esc never cancels a running key derivation.
                        event->accept();
                        return true;
                    }
                    if (event->type() == QEvent::Show) {
                        syncBusy();
                        QTimer::singleShot(0, this, [this] {
                            if (m_page && m_page->isVisible() && !m_busy) {
                                if (inHelloMode()) {
                                    m_unlock->setFocus();
                                } else if (m_edit) {
                                    m_edit->setFocus();
                                }
                            }
                        });
                    } else if (event->type() == QEvent::Hide) {
                        m_timer.stop();
                        syncBusy();
                    }
                } else if (watched == m_centralStack.data() && event->type() == QEvent::EnabledChange) {
                    if (!m_centralStack->isEnabled() && m_page && m_page->isQuickUnlockPromptActive()) {
                        m_helloAttempted = true;
                    }
                    // setUserInteractionLock() toggles centralStack before updating m_unlockingDatabase,
                    // so sync immediately from the stack's own enabled state and confirm on the next turn.
                    const bool stackLocked = m_centralStack->parentWidget()
                                                 ? !m_centralStack->isEnabledTo(m_centralStack->parentWidget())
                                                 : !m_centralStack->isEnabled();
                    syncBusy(stackLocked);
                    QTimer::singleShot(0, this, [this] { syncBusy(); });
                }
                return QObject::eventFilter(watched, event);
            }

        private:
            QString desiredCaption() const
            {
                if (m_busy) {
                    return tr("Unlocking…");
                }
                return inHelloMode() ? tr("Unlock with Windows Hello") : tr("Unlock");
            }

            // With a password the button is the arrow inside the field. Windows Hello has no field, so there
            // it is the door's one main button. The whole button box moves; its buttons never leave it.
            void placeButton(bool hello)
            {
                auto* home = hello ? m_wide : m_inField;
                if (home->indexOf(m_box) < 0) {
                    home->addWidget(m_box);
                }
                Door::setButton(m_unlock, hello ? "main" : "go");
                if (hello) {
                    m_unlock->setMinimumSize(0, Metrics::s(44));
                    m_unlock->setMaximumSize(QWIDGETSIZE_MAX, Metrics::s(44));
                    m_box->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
                } else {
                    m_unlock->setFixedSize(Metrics::s(GoSide), Metrics::s(GoSide));
                    m_box->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
                }
                m_unlock->update();
            }

            void applyMode()
            {
                const bool hello = inHelloMode();
                placeButton(hello);
                if (m_enterComponent) {
                    m_enterComponent->setVisible(!hello);
                }
                if (m_usePasswordLink) {
                    m_usePasswordLink->setVisible(hello);
                }
                if (m_moreLink) {
                    m_moreLink->setVisible(!hello);
                }
                if (m_methodsBox) {
                    m_methodsBox->setVisible(!hello && m_moreLink && m_moreLink->isChecked());
                }
                apply();
                const bool changed = hello != m_appliedHello;
                m_appliedHello = hello;
                if (changed && m_page && m_page->isVisible() && !m_busy) {
                    if (hello) {
                        m_unlock->setFocus();
                    } else if (m_edit) {
                        m_edit->setFocus();
                    }
                }
            }

            void apply()
            {
                if (!m_unlock || !m_box) {
                    return;
                }
                const QString caption = desiredCaption();
                if (m_unlock->text() != caption) {
                    m_unlock->setText(caption);
                    m_unlock->setAccessibleName(caption);
                    m_unlock->setToolTip(inHelloMode() ? QString() : caption);
                }
                // setIcon() always requests a new layout, and a layout request calls apply()
                // again, so only touch the icon when the mode really changes.
                if (!m_busy) {
                    const int iconState = inHelloMode() ? 1 : 0;
                    if (iconState != m_iconState) {
                        m_iconState = iconState;
                        m_unlock->setIcon(iconState ? icons()->icon(QStringLiteral("fingerprint"), true, onButton()) : QIcon());
                    }
                }
                if (auto* close = m_box->button(QDialogButtonBox::Close)) {
                    // Its place is taken by the quiet button under the field; the box shows it again whenever
                    // it lays itself out.
                    if (!close->isHidden()) {
                        close->hide();
                    }
                    const QString closeText = QCoreApplication::translate("Qafl::Dialogs", "Close");
                    if (close->text() != closeText) {
                        close->setText(closeText);
                    }
                }
                auto row = qobject_cast<QBoxLayout*>(m_box->layout());
                if (!row) {
                    return;
                }
                row->setContentsMargins(0, 0, 0, 0);
                for (int i = 0; i < row->count(); ++i) {
                    const auto item = row->itemAt(i);
                    const int stretch = item->widget() == m_unlock ? 1 : 0;
                    if (row->stretch(i) != stretch) {
                        row->setStretch(i, stretch);
                    }
                    if (auto spacer = item->spacerItem(); spacer && spacer->expandingDirections()) {
                        spacer->changeSize(0, 0, QSizePolicy::Fixed, QSizePolicy::Fixed);
                        row->invalidate();
                    }
                }
            }

            QColor onButton() const
            {
                return QColor(inHelloMode() ? brandTokens(isDark()).boltText : current().accentOn);
            }

            QPixmap spinnerPixmap() const
            {
                const QSize logical = Metrics::size(16, 16);
                const qreal dpr = m_unlock ? m_unlock->devicePixelRatioF() : 1.0;
                QPixmap pm(qMax(1, qRound(logical.width() * dpr)), qMax(1, qRound(logical.height() * dpr)));
                pm.setDevicePixelRatio(dpr);
                pm.fill(Qt::transparent);
                QPainter painter(&pm);
                painter.setRenderHint(QPainter::Antialiasing);
                const qreal inset = Metrics::sf(2.0);
                painter.setPen(QPen(onButton(), Metrics::sf(2.0), Qt::SolidLine, Qt::RoundCap));
                painter.setBrush(Qt::NoBrush);
                const int start = Motion::enabled() ? m_angle * 16 : 0;
                painter.drawArc(QRectF(inset, inset, logical.width() - inset * 2, logical.height() - inset * 2),
                                start,
                                270 * 16);
                return pm;
            }

            void syncBusy(std::optional<bool> busyOverride = std::nullopt)
            {
                if (!m_page || !m_unlock) {
                    m_timer.stop();
                    return;
                }
                const bool busy = busyOverride.has_value() ? *busyOverride : m_page->unlockingDatabase();
                if (busy != m_busy) {
                    m_busy = busy;
                    m_unlock->setProperty("qaflUnlockBusy", busy);
                    if (m_edit) {
                        m_edit->setReadOnly(busy);
                    }
                    if (busy) {
                        // A new try starts clean.
                        if (m_edit) {
                            m_edit->setProperty("qaflUnlockError", false);
                        }
                        if (auto* error = m_page->findChild<QLabel*>(QStringLiteral("qaflUnlockErrorLabel"))) {
                            error->hide();
                        }
                        m_angle = 0;
                        m_unlock->setIcon(spinnerPixmap());
                        m_door->wait();
                    } else {
                        // A wrong key and an opened vault move the pins themselves. Anything else, such as a
                        // cancelled prompt, puts them back.
                        QTimer::singleShot(0, this, [this] {
                            if (!m_busy && m_door->isWaiting()) {
                                m_door->rest();
                            }
                        });
                    }
                    m_iconState = -1;
                    apply();
                }
                const bool shouldAnimate = m_busy && m_page->isVisible() && Motion::enabled();
                if (shouldAnimate) {
                    if (!m_timer.isActive()) {
                        m_timer.start();
                    }
                } else if (m_timer.isActive()) {
                    m_timer.stop();
                }
            }

            void tickSpinner()
            {
                if (!m_page || !m_unlock || !m_page->isVisible() || !m_page->unlockingDatabase()
                    || !Motion::enabled()) {
                    syncBusy();
                    return;
                }
                m_angle = (m_angle + 30) % 360;
                m_unlock->setIcon(spinnerPixmap());
            }

            QDialogButtonBox* const m_box;
            QPushButton* const m_unlock;
            QPointer<DatabaseOpenWidget> m_page;
            QPointer<QWidget> m_centralStack;
            QPointer<QWidget> m_enterComponent;
            QPointer<QLineEdit> m_edit;
            QPointer<QPushButton> m_usePasswordLink;
            QPointer<QPushButton> m_moreLink;
            QPointer<QWidget> m_methodsBox;
            Door::Surface* const m_door;
            QLayout* const m_inField;
            QLayout* const m_wide;
            QTimer m_timer;
            bool m_helloAvailable = false;
            bool m_passwordChosen = false;
            bool m_helloAttempted = false;
            bool m_busy = false;
            int m_iconState = -1;
            bool m_appliedHello = false;
            int m_angle = 0;
        };

        // The room between a message and the field, there only while the message is.
        class MessageGap final : public QWidget
        {
        public:
            MessageGap(QWidget* message, QWidget* parent)
                : QWidget(parent)
            {
                setAttribute(Qt::WA_TransparentForMouseEvents);
                setFixedHeight(Metrics::s(Metrics::Space3));
                message->installEventFilter(this);
                setVisible(!message->isHidden());
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (event->type() == QEvent::ShowToParent || event->type() == QEvent::HideToParent) {
                    setVisible(!static_cast<QWidget*>(watched)->isHidden());
                }
                return QWidget::eventFilter(watched, event);
            }
        };

        class HardwareAvailability : public QObject
        {
        public:
            HardwareAvailability(QWidget* selector, QLabel* status)
                : QObject(status)
                , m_status(status)
            {
                selector->installEventFilter(this);
                m_status->setVisible(selector->isHidden());
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (event->type() == QEvent::ShowToParent || event->type() == QEvent::HideToParent) {
                    m_status->setVisible(static_cast<QWidget*>(watched)->isHidden());
                }
                return QObject::eventFilter(watched, event);
            }

        private:
            QLabel* const m_status;
        };


#ifdef Q_OS_WIN
        QString activeKeyboardLanguageCode(HKL hklOverride = nullptr)
        {
            const HKL hkl = hklOverride ? hklOverride : GetKeyboardLayout(0);
            const LANGID langId = LOWORD(reinterpret_cast<quintptr>(hkl));
            const WORD primary = PRIMARYLANGID(langId);
            if (primary == LANG_ARABIC) {
                return QStringLiteral("\u0639");
            }
            if (primary == LANG_ENGLISH) {
                return QStringLiteral("EN");
            }
            wchar_t iso[16] = {};
            const LCID lcid = MAKELCID(langId, SORT_DEFAULT);
            if (GetLocaleInfoW(lcid, LOCALE_SISO639LANGNAME, iso, static_cast<int>(std::size(iso))) > 0) {
                return QString::fromWCharArray(iso).toUpper();
            }
            return {};
        }

        bool isCapsLockToggled()
        {
            if (const auto override = Onboarding::capsLockOverrideForTesting(); override.has_value()) {
                return *override;
            }
            return (GetKeyState(VK_CAPITAL) & 0x0001) != 0;
        }
#else
        QString activeKeyboardLanguageCode()
        {
            const auto locale = QGuiApplication::inputMethod() ? QGuiApplication::inputMethod()->locale() : QLocale();
            if (locale.language() == QLocale::Arabic) {
                return QStringLiteral("\u0639");
            }
            if (locale.language() == QLocale::English) {
                return QStringLiteral("EN");
            }
            const auto code = QLocale::languageToCode(locale.language()).toUpper();
            return code;
        }

        bool isCapsLockToggled()
        {
            if (const auto override = Onboarding::capsLockOverrideForTesting(); override.has_value()) {
                return *override;
            }
            return osUtils && osUtils->isCapslockEnabled();
        }
#endif

        class UnlockInputStatusWatcher : public QObject
#ifdef Q_OS_WIN
            , public QAbstractNativeEventFilter
#endif
        {
        public:
            UnlockInputStatusWatcher(DatabaseOpenWidget* page,
                                     PasswordWidget* passwordWidget,
                                     QLineEdit* edit,
                                     QAction* langAction,
                                     QLabel* capsHint)
                : QObject(page)
                , m_edit(edit)
                , m_langAction(langAction)
                , m_capsHint(capsHint)
            {
                page->installEventFilter(this);
                passwordWidget->installEventFilter(this);
                edit->installEventFilter(this);
#ifdef Q_OS_WIN
                if (qApp) {
                    qApp->installNativeEventFilter(this);
                }
#endif
                refresh();
            }

            ~UnlockInputStatusWatcher() override
            {
#ifdef Q_OS_WIN
                if (qApp) {
                    qApp->removeNativeEventFilter(this);
                }
#endif
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                switch (event->type()) {
                case QEvent::FocusIn:
                case QEvent::FocusOut:
                case QEvent::KeyPress:
                case QEvent::KeyRelease:
                case QEvent::WindowActivate:
                case QEvent::ActivationChange:
                case QEvent::Show:
                    refresh(false);
                    break;
                case QEvent::LanguageChange:
                    refresh(true);
                    break;
                default:
                    break;
                }
                return QObject::eventFilter(watched, event);
            }

#ifdef Q_OS_WIN
            bool nativeEventFilter(const QByteArray& eventType, void* message, qintptr*) override
            {
                if (!eventType.startsWith("windows")) {
                    return false;
                }
                const auto& msg = *static_cast<MSG*>(message);
                if (msg.message == WM_INPUTLANGCHANGE) {
                    const auto hkl = reinterpret_cast<HKL>(msg.lParam);
                    QMetaObject::invokeMethod(this, [this, hkl]() { refresh(false, hkl); }, Qt::QueuedConnection);
                }
                return false;
            }
#endif

        private:
            void refresh(
                bool force = false
#ifdef Q_OS_WIN
                , HKL hklOverride = nullptr
#endif
            )
            {
                if (!m_langAction || !m_capsHint) {
                    return;
                }
#ifdef Q_OS_WIN
                const QString langCode = activeKeyboardLanguageCode(hklOverride);
#else
                const QString langCode = activeKeyboardLanguageCode();
#endif
                const bool capsOn = isCapsLockToggled();

                if (!m_initialized || force || langCode != m_lastLangCode) {
                    m_lastLangCode = langCode;
                    m_langAction->setText(langCode);
                    m_langAction->setVisible(!langCode.isEmpty());
                    const QString langTip = QCoreApplication::translate("Qafl::UnlockCard", "Keyboard language");
                    m_langAction->setToolTip(langTip);
                    if (m_edit) {
                        if (auto* langButton = m_edit->findChild<QToolButton*>("qaflUnlockLangButton")) {
                            langButton->setToolTip(langTip);
                            langButton->setAccessibleName(
                                QCoreApplication::translate("Qafl::UnlockCard", "Keyboard language: %1")
                                    .arg(langCode));
                        }
                    }
                }

                m_lastCapsOn = capsOn;
                m_capsHint->setVisible(capsOn && m_edit && m_edit->hasFocus());

                m_initialized = true;
            }

            QPointer<QLineEdit> m_edit;
            QPointer<QAction> m_langAction;
            QPointer<QLabel> m_capsHint;
            QString m_lastLangCode;
            bool m_lastCapsOn = false;
            bool m_initialized = false;
        };

        class UnlockCard
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::UnlockCard)

        public:
            static void install(DatabaseOpenWidget* page, Ui::DatabaseOpenWidget& ui)
            {
                auto card = ui.formContainer;
                delete page->layout();
                delete card->layout();
                auto door = new Door::Surface(page);
                door->setObjectName(QStringLiteral("qaflUnlockBackground"));
                auto pageLayout = new QVBoxLayout(page);
                pageLayout->setContentsMargins(0, 0, 0, 0);
                pageLayout->addWidget(door);
                auto centered = new QGridLayout(door);
                centered->setContentsMargins(Metrics::margins(Metrics::Space6, Metrics::Space4));
                centered->setSpacing(0);
                // A little above the middle, where the eye expects it.
                centered->setRowStretch(0, 5);
                centered->setRowStretch(2, 6);
                centered->setColumnStretch(0, 1);
                centered->setColumnStretch(1, 100);
                centered->setColumnStretch(2, 1);
                card->setProperty("qaflUnlockCard", true);
                card->setAttribute(Qt::WA_StyledBackground, false);
                card->setAttribute(Qt::WA_NoSystemBackground);
                card->setAutoFillBackground(false);
                card->setMaximumWidth(Metrics::s(400));
                card->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
                centered->addWidget(card, 1, 1);

                auto content = new QVBoxLayout(card);
                content->setContentsMargins(0, 0, 0, 0);
                content->setSpacing(0);
                auto unused = new QWidget(card);
                unused->hide();
                ui.dbIconLabel->setParent(unused);
                ui.addKeyFileLinkLabel->setParent(unused);
                auto* lock = new LockSpace(door, card);
                content->addWidget(lock, 0, Qt::AlignHCenter);
                door->setLockSpace(lock);
                door->setWords(card);
                if (auto* vault = qobject_cast<DatabaseWidget*>(page->parentWidget())) {
                    QObject::connect(vault, &DatabaseWidget::databaseAboutToUnlock, door, &Door::Surface::remember);
                }
                content->addSpacing(Metrics::s(Metrics::Space1));
                content->addWidget(new VaultSign(card), 0, Qt::AlignHCenter);
                ui.labelHeadline->setTextFormat(Qt::PlainText);
                ui.labelHeadline->setWordWrap(true);
                ui.labelHeadline->setAlignment(Qt::AlignCenter);
                ui.labelHeadline->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
                Type::apply(ui.labelHeadline, Type::title);
                Door::setInk(ui.labelHeadline, Door::Ink::Bright);
                content->addWidget(ui.labelHeadline);
                ui.fileNameLabel->setTextFormat(Qt::PlainText);
                ui.fileNameLabel->setLayoutDirection(Qt::LeftToRight);
                ui.fileNameLabel->setAlignment(Qt::AlignCenter);
                ui.fileNameLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
                Type::apply(ui.fileNameLabel, Type::caption);
                Door::setInk(ui.fileNameLabel, Door::Ink::Soft);
                content->addWidget(ui.fileNameLabel);
                content->addSpacing(Metrics::s(Metrics::Space4));
                ui.messageWidget->setProperty("qaflUnlockMessages", true);
                ui.messageWidget->setAnimate(false);
                ui.messageWidget->setWordWrap(true);
                content->addWidget(ui.messageWidget);
                content->addWidget(new MessageGap(ui.messageWidget, card));
                ui.centralStack->setMinimumWidth(0);
                content->addWidget(ui.centralStack);

                auto openAnother = new PageButton(tr("Open another vault"), ui.mainPage);
                openAnother->setObjectName("qaflUnlockOpenAnother");
                styleQuiet(openAnother);
                if (auto action = page->window()->findChild<QAction*>("actionDatabaseOpen")) {
                    QObject::connect(openAnother, &QPushButton::clicked, action, &QAction::trigger);
                    QObject::connect(action, &QAction::changed, openAnother, [openAnother, action] {
                        openAnother->setEnabled(action->isEnabled());
                    });
                    openAnother->setEnabled(action->isEnabled());
                } else {
                    openAnother->hide();
                }

                installMainPage(page, ui, openAnother, door);
                installQuickUnlockPage(ui);

                auto* trouble = new DoorTrouble(page, ui.centralStack, ui.messageWidget, door);
                content->addWidget(trouble);
                QObject::connect(trouble, &DoorTrouble::openAgain, page, [page, &ui] {
                    if (ui.editPassword->text().isEmpty() && page->canPerformQuickUnlock()) {
                        page->triggerQuickUnlock();
                    } else {
                        QMetaObject::invokeMethod(page, "openDatabase");
                    }
                });
            }

            static void setTitle(Ui::DatabaseOpenWidget& ui, const QString& path, const QString& publicName)
            {
                QString name = publicName.isEmpty() ? QFileInfo(path).completeBaseName() : publicName;
                const auto nativePath = QDir::toNativeSeparators(path);
                const auto fileName = QFileInfo(path).fileName();
                QString displayFile = fileName.isEmpty() ? nativePath : fileName;
                QString tooltipPath = nativePath;
#ifdef KPXC_FEATURE_NETWORK
                if (const auto* cloudMgr = Cloud::CloudSyncManager::instance()) {
                    if (cloudMgr->profileForVault(path).has_value()) {
                        const QString friendlyName = cloudMgr->displayNameForVaultPath(path);
                        const QString friendlyLoc = cloudMgr->displayLocationForVaultPath(path);
                        if (publicName.isEmpty() && !friendlyName.isEmpty()) {
                            name = friendlyName;
                        }
                        if (!friendlyLoc.isEmpty()) {
                            displayFile = friendlyLoc;
                            tooltipPath = friendlyLoc;
                        }
                    }
                }
#endif
                ui.labelHeadline->setText(name);
                ui.labelHeadline->setToolTip(tooltipPath);
                ui.fileNameLabel->setRawText(displayFile.isRightToLeft() ? QStringLiteral("\u200E") + displayFile
                                                                         : displayFile);
                ui.fileNameLabel->setToolTip(tooltipPath);
                ui.fileNameLabel->setVisible(Onboarding::shouldShowUnlockFileName(name, displayFile));
                if (auto* errorLabel = ui.mainPage->findChild<QLabel*>("qaflUnlockErrorLabel")) {
                    errorLabel->hide();
                }
                const auto more = ui.mainPage->findChild<QPushButton*>("qaflUnlockMore");
                const bool remembered = config()->get(Config::RememberLastKeyFiles).toBool()
                    && (!config()->get(Config::LastKeyFiles).toHash().value(path).toString().isEmpty()
                        || config()->get(Config::LastChallengeResponse).toHash().contains(path));
                more->setChecked(remembered);
                if (auto* controller = primaryController(ui)) {
                    controller->resetForNewVault();
                }
                if (auto* trouble = ui.formContainer->findChild<DoorTrouble*>(QStringLiteral("qaflDoorTrouble"))) {
                    trouble->lookAt(path);
                }
            }

            static void setQuickUnlockState(Ui::DatabaseOpenWidget& ui, bool helloAvailable, const QString& hintText)
            {
                if (auto* edit = ui.editPassword->findChild<QLineEdit*>("passwordEdit")) {
                    if (auto* helloAction = edit->findChild<QAction*>("qaflUnlockHelloAction")) {
                        helloAction->setIcon(icons()->icon("fingerprint"));
                        helloAction->setVisible(helloAvailable);
                    }
                    if (auto* helloBtn = edit->findChild<QToolButton*>("qaflUnlockHelloButton")) {
                        helloBtn->setVisible(helloAvailable);
                    }
                }
                if (auto* hint = ui.mainPage->findChild<QLabel*>("qaflUnlockHelloHint")) {
                    hint->setText(hintText);
                    hint->setVisible(!hintText.isEmpty());
                }
                if (auto* controller = primaryController(ui)) {
                    controller->setHelloAvailable(helloAvailable);
                }
            }

        private:
            static UnlockButtonController* primaryController(Ui::DatabaseOpenWidget& ui)
            {
                return static_cast<UnlockButtonController*>(
                    ui.buttonBox->property("qaflUnlockController").value<void*>());
            }

            // Words on the door, with a soft shape under the pointer.
            static void styleQuiet(QPushButton* button)
            {
                button->setAutoDefault(false);
                button->setFixedHeight(Metrics::s(36));
                Type::apply(button, Type::controlLabelRegular);
                Door::setButton(button, "quiet");
            }

            static void styleLink(QPushButton* button)
            {
                button->setAutoDefault(false);
                button->setProperty("qaflLinkButton", true);
                button->setProperty("qaflUnlockLink", true);
                button->setCursor(Qt::PointingHandCursor);
                // Quiet text link: underlined on hover only, with a visible focus ring.
                button->setStyleSheet(
                    QStringLiteral("QPushButton[qaflLinkButton=\"true\"] { background: transparent;"
                                   " border: 2px solid transparent; text-decoration: none; }"
                                   "QPushButton[qaflLinkButton=\"true\"]:hover { background: transparent;"
                                   " text-decoration: underline; }"
                                   "QPushButton[qaflLinkButton=\"true\"]:focus { border: %1px solid palette(highlight); }"
                                   "QPushButton[qaflLinkButton=\"true\"]:disabled { color: palette(window-text); }")
                        .arg(focusRingWidth()));
                Qafl::repolish(button);
            }

            static QHBoxLayout* keyRow(QVBoxLayout* layout, QLabel* label, const QString& text, const QString& icon)
            {
                auto row = new QHBoxLayout;
                row->setSpacing(Metrics::s(Metrics::Space2));
                auto glyph = new QLabel;
                const auto size = Metrics::size(16, 16);
                glyph->setPixmap(icons()->icon(icon).pixmap(size, label->devicePixelRatioF()));
                glyph->setFixedSize(size);
                row->addWidget(glyph);
                label->setText(text);
                row->addWidget(label);
                layout->addLayout(row);
                return row;
            }

            static QPushButton* installKeyFileRow(QVBoxLayout* layout, Ui::DatabaseOpenWidget& ui)
            {
                auto row = keyRow(layout, ui.selectKeyFileLabel, tr("Key file"), "database-change-key");
                auto choice = ui.buttonBrowseFile;
                choice->setText(tr("Choose…"));
                ui.selectKeyFileLabel->setBuddy(choice);
                styleLink(choice);

                auto selected = ui.selectKeyFileComponent;
                delete selected->layout();
                auto selectedLayout = new QHBoxLayout(selected);
                selectedLayout->setContentsMargins(0, 0, 0, 0);
                selectedLayout->setSpacing(0);
                auto nameButton = new PageButton(selected);
                nameButton->setObjectName("qaflUnlockEditKeyFile");
                nameButton->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
                styleLink(nameButton);
                auto nameLayout = new QHBoxLayout(nameButton);
                nameLayout->setContentsMargins(Metrics::margins(6, 4));
                auto name = new ElidedLabel(nameButton);
                name->setObjectName("qaflUnlockKeyFileName");
                name->setTextFormat(Qt::PlainText);
                name->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
                name->setAttribute(Qt::WA_TransparentForMouseEvents);
                nameLayout->addWidget(name);
                nameButton->setMinimumHeight(name->sizeHint().height() + Metrics::s(8));
                selectedLayout->addWidget(nameButton);
                auto field = ui.keyFileLineEdit;
                if (auto* pathEdit = qobject_cast<QLineEdit*>(field->focusProxy())) {
                    pathEdit->setAccessibleName(field->accessibleName());
                    setLtrText(pathEdit);
                }
                field->hide();
                selectedLayout->addWidget(field);
                QObject::connect(nameButton, &QPushButton::clicked, field, [field, nameButton] {
                    nameButton->hide();
                    field->show();
                    field->setShowPassword(true);
                    field->setFocus();
                });
                QObject::connect(field,
                                 &PasswordWidget::textChanged,
                                 nameButton,
                                 [field, nameButton, name, choice](const QString& path) {
                                     const auto fileName = QFileInfo(path).fileName();
                                     name->setRawText(fileName);
                                     nameButton->setAccessibleName(fileName);
                                     nameButton->setToolTip(path);
                                     if (path.isEmpty()) {
                                         if (field->hasFocus()) {
                                             choice->setFocus();
                                         }
                                         field->hide();
                                         nameButton->show();
                                     }
                                 });
                row->addWidget(selected, 1);
                // Keep an expanding item here when upstream hides its empty key-file component.
                row->addStretch();
                row->addWidget(choice);
                return nameButton;
            }

            static void installHardwareRow(QVBoxLayout* layout, Ui::DatabaseOpenWidget& ui)
            {
                delete ui.hardwareKeyComponent->layout();
                auto selector = new QVBoxLayout(ui.hardwareKeyComponent);
                selector->setContentsMargins(0, 0, 0, 0);
                selector->setSpacing(Metrics::s(Metrics::Space1));
                selector->addWidget(ui.useHardwareKeyCheckBox);
                selector->addWidget(ui.hardwareKeyCombo);
                ui.hardwareKeyCombo->setMinimumWidth(0);
                ui.hardwareKeyCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);

                auto label = plainLabel({});
                auto row = keyRow(layout, label, tr("Security key"), "passkey");
                auto disconnected = plainLabel(tr("Not connected"));
                disconnected->setObjectName("qaflUnlockHardwareStatus");
                disconnected->setProperty("qaflSecondary", true);
                row->addStretch();
                row->addWidget(disconnected);
                row->addWidget(ui.hardwareKeyComponent);
                ui.refreshHardwareKeys->setStyleSheet({});
                ui.refreshHardwareKeys->setProperty("qaflDialogAction", "ghost");
                row->addWidget(ui.refreshHardwareKeys);
                new HardwareAvailability(ui.hardwareKeyComponent, disconnected);
                ui.noHardwareKeysFoundLabel->setWordWrap(true);
                ui.noHardwareKeysFoundLabel->setProperty("qaflSecondary", true);
                layout->addWidget(ui.noHardwareKeysFoundLabel);
            }

            static void installMainPage(DatabaseOpenWidget* page,
                                        Ui::DatabaseOpenWidget& ui,
                                        QPushButton* openAnother,
                                        Door::Surface* door)
            {
                delete ui.mainPage->layout();
                auto content = new QVBoxLayout(ui.mainPage);
                content->setContentsMargins(0, 0, 0, 0);
                content->setSpacing(0);
                ui.enterPasswordComponentLayout->setSpacing(Metrics::s(6));
                ui.enterPasswordComponentLayout->setContentsMargins(0, 0, 0, 0);
                ui.editPassword->setProperty("qaflSuppressCapsWarning", true);
                auto edit = ui.editPassword->findChild<QLineEdit*>("passwordEdit");
                // The field says what it is for; a label above it would say it twice.
                ui.passwordLabel->hide();
                edit->setPlaceholderText(tr("Master password"));
                edit->setAccessibleName(tr("Master password"));
                edit->setFixedHeight(Metrics::s(40));
                edit->setProperty("qaflUnlockPassword", true);
                setLtrText(edit);
                ui.enterPasswordComponentLayout->removeWidget(ui.passwordLabel);
                ui.enterPasswordComponentLayout->removeWidget(ui.editPassword);
                auto* field = new DoorField(edit, ui.enterPasswordComponent);
                auto* inField = new QHBoxLayout(field);
                inField->setContentsMargins(Metrics::margins(6, 6));
                inField->setSpacing(Metrics::s(4));
                inField->addSpacing(Metrics::s(4));
                inField->addWidget(ui.editPassword, 1);
                ui.enterPasswordComponentLayout->insertWidget(0, field);

                // Keyboard-language indicator inside the field, before the reveal (eye) button.
                QAction* eyeAction = nullptr;
                for (auto* button : edit->findChildren<QToolButton*>(QString(), Qt::FindDirectChildrenOnly)) {
                    if (button->defaultAction() && button->defaultAction()->isCheckable()) {
                        eyeAction = button->defaultAction();
                        break;
                    }
                }
                auto* langAction = new QAction(edit);
                langAction->setObjectName(QStringLiteral("qaflUnlockLangAction"));
                langAction->setToolTip(tr("Keyboard language"));
                if (eyeAction) {
                    edit->removeAction(eyeAction);
                    edit->addAction(langAction, QLineEdit::TrailingPosition);
                    edit->addAction(eyeAction, QLineEdit::TrailingPosition);
                } else {
                    edit->addAction(langAction, QLineEdit::TrailingPosition);
                }
                QToolButton* eye = nullptr;
                for (auto* button : edit->findChildren<QToolButton*>(QString(), Qt::FindDirectChildrenOnly)) {
                    if (button->defaultAction() == langAction) {
                        button->setObjectName(QStringLiteral("qaflUnlockLangButton"));
                        button->setFocusPolicy(Qt::NoFocus);
                        button->setCursor(Qt::ArrowCursor);
                    } else if (eyeAction && button->defaultAction() == eyeAction) {
                        eye = button;
                        eye->setObjectName("qaflUnlockEye");
                        eye->setFocusPolicy(Qt::TabFocus);
                        eye->setAccessibleName(eyeAction->text());
                    }
                }

                auto* capsHint = plainLabel(tr("Caps Lock is on"));
                capsHint->setObjectName(QStringLiteral("qaflUnlockCapsHint"));
                capsHint->setAlignment(Qt::AlignCenter);
                capsHint->setAccessibleName(tr("Caps Lock is on"));
                Type::apply(capsHint, Type::caption);
                capsHint->hide();
                // One line stays free under the field, so nothing moves when it has something to say.
                auto* notes = new QWidget(ui.enterPasswordComponent);
                notes->setMinimumHeight(Metrics::s(24));
                auto* notesLayout = new QVBoxLayout(notes);
                notesLayout->setContentsMargins(0, 0, 0, 0);
                notesLayout->setSpacing(0);
                notesLayout->addWidget(capsHint);
                ui.enterPasswordComponentLayout->addWidget(notes);

                auto* errorLabel = plainLabel({}, true);
                errorLabel->setObjectName(QStringLiteral("qaflUnlockErrorLabel"));
                errorLabel->setAlignment(Qt::AlignCenter);
                Type::apply(errorLabel, Type::body);
                errorLabel->hide();
                notesLayout->addWidget(errorLabel);

                Door::setInk(capsHint, Door::Ink::Warning);
                Door::setInk(errorLabel, Door::Ink::Error);

                new UnlockInputStatusWatcher(page, ui.editPassword, edit, langAction, capsHint);
                QObject::connect(edit, &QLineEdit::textEdited, edit, [edit, errorLabel = QPointer<QLabel>(errorLabel)] {
                    edit->setProperty("qaflUnlockError", false);
                    edit->update();
                    if (errorLabel) {
                        errorLabel->hide();
                    }
                });
                auto* helloAction = new QAction(icons()->icon("fingerprint"), tr("Unlock with Windows Hello"), edit);
                helloAction->setObjectName(QStringLiteral("qaflUnlockHelloAction"));
                helloAction->setToolTip(tr("Unlock with Windows Hello"));
                helloAction->setVisible(false);
                edit->addAction(helloAction, QLineEdit::TrailingPosition);
                QObject::connect(helloAction, &QAction::triggered, page, [page] { page->triggerQuickUnlock(); });
                QToolButton* helloBtn = nullptr;
                for (auto button : edit->findChildren<QToolButton*>(QString(), Qt::FindDirectChildrenOnly)) {
                    if (button->defaultAction() == helloAction) {
                        helloBtn = button;
                        helloBtn->setObjectName(QStringLiteral("qaflUnlockHelloButton"));
                        helloBtn->setFocusPolicy(Qt::TabFocus);
                        helloBtn->setAccessibleName(tr("Unlock with Windows Hello"));
                        helloBtn->setToolTip(tr("Unlock with Windows Hello"));
                        helloBtn->setCursor(Qt::PointingHandCursor);
                        helloBtn->setVisible(false);
                        break;
                    }
                }
                content->addWidget(ui.enterPasswordComponent);

                auto* helloHint = plainLabel({}, true);
                helloHint->setObjectName(QStringLiteral("qaflUnlockHelloHint"));
                helloHint->setAlignment(Qt::AlignCenter);
                Type::apply(helloHint, Type::caption);
                Door::setInk(helloHint, Door::Ink::Soft);
                helloHint->hide();
                content->addSpacing(Metrics::s(Metrics::Space1));
                content->addWidget(helloHint);

                auto unlock = ui.buttonBox->button(QDialogButtonBox::Ok);
                auto close = ui.buttonBox->button(QDialogButtonBox::Close);
                Type::apply(unlock, Type::controlLabel);
                // Keep the original button box and its accepted/rejected signals.
                ui.buttonBox->setFocusPolicy(Qt::NoFocus);
                unlock->setFocusPolicy(Qt::StrongFocus);
                auto* wide = new QHBoxLayout;
                wide->setContentsMargins(0, 0, 0, 0);
                content->addLayout(wide);
                content->addSpacing(Metrics::s(Metrics::Space2));

                auto* others = new QHBoxLayout;
                others->setContentsMargins(0, 0, 0, 0);
                others->setSpacing(Metrics::s(Metrics::Space1));
                others->addStretch();
                auto* usePasswordLink = new PageButton(tr("Use password instead"), ui.mainPage);
                usePasswordLink->setObjectName(QStringLiteral("qaflUnlockUsePassword"));
                styleQuiet(usePasswordLink);
                usePasswordLink->hide();
                others->addWidget(usePasswordLink);
                auto more = new PageButton(tr("More ways to unlock"), ui.mainPage);
                more->setObjectName("qaflUnlockMore");
                more->setCheckable(true);
                styleQuiet(more);
                others->addWidget(more);
                others->addWidget(openAnother);
                if (close) {
                    close->setText(QCoreApplication::translate("Qafl::Dialogs", "Close"));
                    close->hide();
                    if (openAnother->isHidden()) {
                        // A window of its own (a browser or Auto-Type asked) can be left without unlocking.
                        auto* leave = new PageButton(close->text(), ui.mainPage);
                        leave->setObjectName(QStringLiteral("qaflUnlockClose"));
                        styleQuiet(leave);
                        QObject::connect(leave, &QPushButton::clicked, close, &QPushButton::click);
                        others->addWidget(leave);
                    }
                }
                others->addStretch();
                content->addLayout(others);
                content->addSpacing(Metrics::s(Metrics::Space2));
                auto box = ui.addAdditionalKeysComponent;
                delete box->layout();
                box->setObjectName("qaflUnlockMethods");
                box->setAttribute(Qt::WA_StyledBackground);
                // These are ordinary controls, so they stand on the page's own surface.
                box->setAutoFillBackground(false);
                auto methods = new QVBoxLayout(box);
                methods->setContentsMargins(Metrics::margins(14, 12));
                methods->setSpacing(Metrics::s(Metrics::Space2));
                auto keyFileName = installKeyFileRow(methods, ui);
                installHardwareRow(methods, ui);
                content->addWidget(box);
                box->hide();
                QObject::connect(more, &QPushButton::toggled, box, &QWidget::setVisible);

                auto* controller = new UnlockButtonController(ui.buttonBox,
                                                              unlock,
                                                              page,
                                                              ui.centralStack,
                                                              ui.enterPasswordComponent,
                                                              edit,
                                                              usePasswordLink,
                                                              more,
                                                              box,
                                                              door,
                                                              inField,
                                                              wide);
                ui.buttonBox->setProperty("qaflUnlockController", QVariant::fromValue<void*>(controller));
                QList<QWidget*> focusOrder{edit,
                                          unlock,
                                          usePasswordLink,
                                          more,
                                          keyFileName,
                                          ui.keyFileLineEdit->focusProxy(),
                                          ui.buttonBrowseFile,
                                          ui.useHardwareKeyCheckBox,
                                          ui.hardwareKeyCombo,
                                          ui.refreshHardwareKeys,
                                          openAnother};
                if (eye) {
                    focusOrder.insert(1, eye);
                }
                if (helloBtn) {
                    focusOrder.insert(1, helloBtn);
                }
                for (qsizetype i = 1; i < focusOrder.size(); ++i) {
                    QWidget::setTabOrder(focusOrder[i - 1], focusOrder[i]);
                }
            }

            static void installQuickUnlockPage(Ui::DatabaseOpenWidget& ui)
            {
                if (!ui.quickUnlockPage || !ui.quickUnlockButton || !ui.resetQuickUnlockButton) {
                    return;
                }
                delete ui.quickUnlockPage->layout();
                auto* layout = new QVBoxLayout(ui.quickUnlockPage);
                layout->setContentsMargins(0, 0, 0, 0);
                layout->setSpacing(Metrics::s(Metrics::Space1));
                ui.quickUnlockButton->setMinimumHeight(Metrics::s(40));
                ui.quickUnlockButton->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
                Door::setButton(ui.quickUnlockButton, "main");
                ui.quickUnlockButton->setIconSize(Metrics::size(20, 20));
                Type::apply(ui.quickUnlockButton, Type::controlLabelRegular);
                layout->addWidget(ui.quickUnlockButton);
                ui.resetQuickUnlockButton->setMinimumHeight(Metrics::s(40));
                ui.resetQuickUnlockButton->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
                styleQuiet(ui.resetQuickUnlockButton);
                layout->addWidget(ui.resetQuickUnlockButton, 0, Qt::AlignHCenter);
            }
        };
    } // namespace

    namespace Onboarding
    {
        void installUnlock(DatabaseOpenWidget* page, Ui::DatabaseOpenWidget& ui)
        {
            const Qafl::Trace::Scope trace("cold-onboarding-unlock");
            UnlockCard::install(page, ui);
        }

        void setUnlockTitle(Ui::DatabaseOpenWidget& ui, const QString& path, Database& database)
        {
            if (!ui.formContainer->property("qaflUnlockCard").toBool()) {
                return;
            }
            UnlockCard::setTitle(ui, path, database.publicName());
            static_cast<VaultSign*>(ui.formContainer->findChild<QWidget*>(QStringLiteral("qaflVaultSign")))
                ->show(QColor(database.publicColor()), database.publicIcon());
            auto edit = ui.editPassword->findChild<QLineEdit*>("passwordEdit");
            edit->setProperty("qaflUnlockError", false);
            edit->update();
        }

        void setUnlockQuickUnlockState(Ui::DatabaseOpenWidget& ui, bool helloAvailable, const QString& hintText)
        {
            if (!ui.formContainer->property("qaflUnlockCard").toBool()) {
                return;
            }
            UnlockCard::setQuickUnlockState(ui, helloAvailable, hintText);
        }

        namespace
        {
            Door::Surface* doorOf(QWidget* page)
            {
                return page ? page->findChild<Door::Surface*>(QStringLiteral("qaflUnlockBackground")) : nullptr;
            }
        } // namespace

        void openDoor(QWidget* database, QWidget* logo)
        {
            Door::open(doorOf(database), logo);
        }

        void closeDoor(QWidget* database)
        {
            Door::finishOpening(database->window());
            if (auto* door = doorOf(database)) {
                door->shut();
            }
        }

        bool isCredentialError(const QString& error)
        {
            if (error.isEmpty()) {
                return false;
            }
            if (error.contains(QLatin1String("Invalid credentials"), Qt::CaseInsensitive)
                || error.contains(QLatin1String("HMAC mismatch"), Qt::CaseInsensitive)
                || error.contains(QLatin1String("may be corrupt"), Qt::CaseInsensitive)) {
                return true;
            }
            const QString translatedHmac = QCoreApplication::translate("Kdbx4Reader", "(HMAC mismatch)");
            if (!translatedHmac.isEmpty() && error.contains(translatedHmac, Qt::CaseInsensitive)) {
                return true;
            }
            for (const char* ctx : {"Kdbx4Reader", "Kdbx3Reader", "KeePass1Reader"}) {
                const QString translatedInvalid = QCoreApplication::translate(
                    ctx,
                    "Invalid credentials were provided, please try again.\n"
                    "If this reoccurs, then your database file may be corrupt.");
                if (!translatedInvalid.isEmpty() && error.contains(translatedInvalid, Qt::CaseInsensitive)) {
                    return true;
                }
            }
            return false;
        }

        bool isFileTrouble(const QString& path, const QString& error)
        {
            return DoorTrouble::isAbout(path, error);
        }

        void showFileTrouble(DatabaseOpenWidget* page, const QString& error, const QSharedPointer<const CompositeKey>& key)
        {
            if (auto* trouble = page->findChild<DoorTrouble*>(QStringLiteral("qaflDoorTrouble"))) {
                trouble->take(error, key);
            }
        }

        void showUnlockFailure(Ui::DatabaseOpenWidget& ui, const QString& error)
        {
            auto edit = ui.editPassword->findChild<QLineEdit*>("passwordEdit");
            if (isCredentialError(error)) {
                // Wrong password: inline error under the field, focus kept, text selected.
                ui.messageWidget->hideMessage();
                if (auto* errorLabel = ui.mainPage->findChild<QLabel*>("qaflUnlockErrorLabel")) {
                    errorLabel->setText(QCoreApplication::translate("Qafl::UnlockCard", "Wrong password. Check Caps Lock and try again."));
                    errorLabel->setVisible(true);
                }
            } else if (!error.isEmpty()) {
                ui.messageWidget->showMessage(error, MessageWidget::MessageType::Error);
            }
            if (ui.centralStack->currentWidget() == ui.mainPage && edit) {
                edit->setReadOnly(false);
                // Only a wrong password marks the field.
                edit->setProperty("qaflUnlockError", isCredentialError(error));
                edit->update();
                if (isCredentialError(error)) {
                    edit->selectAll();
                    edit->setFocus();
                }
            }
            if (auto* door = doorOf(ui.formContainer->parentWidget()->parentWidget())) {
                door->refuse();
            }
        }
    } // namespace Onboarding
} // namespace Qafl
