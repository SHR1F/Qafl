/*
 *  Copyright (C) 2014 Felix Geyer <debfx@fobos.de>
 *  Copyright (C) 2020 KeePassXC Team <team@keepassxc.org>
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

#include "PasswordWidget.h"
#include "ui_PasswordWidget.h"

#include "core/Config.h"
#include "core/PasswordHealth.h"
#include "gui/Font.h"
#include "gui/Icons.h"
#include "gui/PasswordGeneratorWidget.h"
#include "gui/osutils/OSUtils.h"
#include "gui/styles/StateColorPalette.h"

#include <QEvent>
#include <QLineEdit>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QTimer>
#include <QToolTip>

PasswordWidget::PasswordWidget(QWidget* parent)
    : QWidget(parent)
    , m_ui(new Ui::PasswordWidget())
{
    m_ui->setupUi(this);
    setFocusProxy(m_ui->passwordEdit);
    m_ui->passwordEdit->installEventFilter(this);

    const QIcon errorIcon = icons()->icon("dialog-error");
    m_errorAction = m_ui->passwordEdit->addAction(errorIcon, QLineEdit::TrailingPosition);
    m_errorAction->setVisible(false);
    m_errorAction->setToolTip(tr("Passwords do not match"));

    const QIcon correctIcon = icons()->icon("dialog-ok");
    m_correctAction = m_ui->passwordEdit->addAction(correctIcon, QLineEdit::TrailingPosition);
    m_correctAction->setVisible(false);
    m_correctAction->setToolTip(tr("Passwords match so far"));

    setEchoMode(QLineEdit::Password);

    // Prevent conflicts with global Mac shortcuts (force Control on all platforms)
#ifdef Q_OS_MACOS
    constexpr auto modifier = Qt::MetaModifier;
#else
    constexpr auto modifier = Qt::ControlModifier;
#endif

    m_toggleVisibleAction = new QAction(
        icons()->onOffIcon("password-show", false),
        tr("Toggle Password (%1)").arg(QKeySequence(modifier + Qt::Key_H).toString(QKeySequence::NativeText)),
        this);
    m_toggleVisibleAction->setCheckable(true);
    m_toggleVisibleAction->setShortcut(modifier + Qt::Key_H);
    m_toggleVisibleAction->setShortcutContext(Qt::WidgetShortcut);
    m_ui->passwordEdit->addAction(m_toggleVisibleAction, QLineEdit::TrailingPosition);
    connect(m_toggleVisibleAction, &QAction::triggered, this, &PasswordWidget::setShowPassword);

    m_passwordGeneratorAction = new QAction(
        icons()->icon("password-generator"),
        tr("Generate Password (%1)").arg(QKeySequence(modifier + Qt::Key_G).toString(QKeySequence::NativeText)),
        this);
    m_passwordGeneratorAction->setShortcut(modifier + Qt::Key_G);
    m_passwordGeneratorAction->setShortcutContext(Qt::WidgetShortcut);
    m_ui->passwordEdit->addAction(m_passwordGeneratorAction, QLineEdit::TrailingPosition);
    m_passwordGeneratorAction->setVisible(false);

    m_capslockAction =
        new QAction(icons()->icon("dialog-warning", true, StateColorPalette().color(StateColorPalette::Error)),
                    tr("Warning: Caps Lock enabled!"),
                    this);
    m_ui->passwordEdit->addAction(m_capslockAction, QLineEdit::LeadingPosition);
    m_capslockAction->setVisible(false);

    // Reset the password strength bar, hidden by default
    m_ui->qualityProgressBar->setValue(0);
    m_ui->qualityProgressBar->setToolTip(QString());
    m_ui->qualityProgressBar->setVisible(false);

    auto* strengthTimer = new QTimer(this);
    strengthTimer->setObjectName(QStringLiteral("qaflStrengthDebounce"));
    strengthTimer->setSingleShot(true);
    strengthTimer->setInterval(90);
    connect(strengthTimer, &QTimer::timeout, this, [this] {
        if (m_ui->qualityProgressBar->isHidden()) {
            return;
        }
        const QString pwd = m_ui->passwordEdit->text();
        QString resolvedPwd = pwd;
        emit requestPlaceholderResolution(pwd, resolvedPwd);
        updatePasswordStrength(resolvedPwd);
    });

    connect(m_ui->passwordEdit, &QLineEdit::textChanged, this, [this, strengthTimer](const QString& pwd) {
        if (!m_ui->qualityProgressBar->isHidden()) {
            if (pwd.isEmpty()) {
                strengthTimer->stop();
                updatePasswordStrength(QString());
            } else {
                strengthTimer->start();
            }
        }
        emit textChanged(pwd);
    });
}

PasswordWidget::~PasswordWidget()
{
}

void PasswordWidget::setQualityVisible(bool state)
{
    m_ui->qualityProgressBar->setVisible(state);
    if (state) {
        const QString pwd = m_ui->passwordEdit->text();
        QString resolvedPwd = pwd;
        emit requestPlaceholderResolution(pwd, resolvedPwd);
        updatePasswordStrength(resolvedPwd);
    } else if (auto* timer = findChild<QTimer*>(QStringLiteral("qaflStrengthDebounce"), Qt::FindDirectChildrenOnly)) {
        timer->stop();
    }
}

QString PasswordWidget::text()
{
    return m_ui->passwordEdit->text();
}

void PasswordWidget::setText(const QString& text)
{
    m_ui->passwordEdit->setText(text);
}

void PasswordWidget::setEchoMode(QLineEdit::EchoMode mode)
{
    m_ui->passwordEdit->setEchoMode(mode);
}

void PasswordWidget::clear()
{
    m_ui->passwordEdit->clear();
}

void PasswordWidget::setClearButtonEnabled(bool enabled)
{
    m_ui->passwordEdit->setClearButtonEnabled(enabled);
}

void PasswordWidget::selectAll()
{
    m_ui->passwordEdit->selectAll();
}

void PasswordWidget::setReadOnly(bool state)
{
    m_ui->passwordEdit->setReadOnly(state);
}

void PasswordWidget::setRepeatPartner(PasswordWidget* repeatPartner)
{
    m_repeatPasswordWidget = repeatPartner;
    m_repeatPasswordWidget->setParentPasswordEdit(this);

    connect(m_ui->passwordEdit, SIGNAL(textChanged(QString)), m_repeatPasswordWidget, SLOT(updateRepeatStatus()));
}

void PasswordWidget::setParentPasswordEdit(PasswordWidget* parent)
{
    m_parentPasswordWidget = parent;
    // Hide actions
    m_toggleVisibleAction->setVisible(false);
    m_passwordGeneratorAction->setVisible(false);
    connect(m_ui->passwordEdit, SIGNAL(textChanged(QString)), this, SLOT(updateRepeatStatus()));
}

void PasswordWidget::enablePasswordGenerator()
{
    if (!m_passwordGeneratorAction->isVisible()) {
        m_passwordGeneratorAction->setVisible(true);
        connect(m_passwordGeneratorAction, &QAction::triggered, this, &PasswordWidget::popupPasswordGenerator);
    }
}

void PasswordWidget::setShowPassword(bool show)
{
    const auto targetMode = show ? QLineEdit::Normal : QLineEdit::Password;
    if (m_ui->passwordEdit->echoMode() != targetMode) {
        setEchoMode(targetMode);
    }
    m_toggleVisibleAction->setIcon(icons()->onOffIcon("password-show", show));
    if (m_toggleVisibleAction->isChecked() != show) {
        const QSignalBlocker blocker(m_toggleVisibleAction);
        m_toggleVisibleAction->setChecked(show);
    }

    if (m_repeatPasswordWidget && m_repeatPasswordWidget->isPasswordVisible() != show) {
        m_repeatPasswordWidget->setEchoMode(targetMode);
    }
}

bool PasswordWidget::isPasswordVisible() const
{
    return m_ui->passwordEdit->echoMode() == QLineEdit::Normal;
}

void PasswordWidget::popupPasswordGenerator()
{
    auto generator = PasswordGeneratorWidget::popupGenerator(this);
    generator->setPasswordVisible(isPasswordVisible());
    generator->setPasswordLength(text().length());

    connect(generator, SIGNAL(appliedPassword(QString)), SLOT(setText(QString)));
    if (m_repeatPasswordWidget) {
        connect(generator, SIGNAL(appliedPassword(QString)), m_repeatPasswordWidget, SLOT(setText(QString)));
    }
}

void PasswordWidget::updateRepeatStatus()
{
    static const auto stylesheetTemplate = QStringLiteral("QLineEdit { background: %1; }");
    if (!m_parentPasswordWidget) {
        return;
    }
    if (property("qaflSaysItself").toBool()) return; // QAFL-HOOK: a line under the field says whether it is the same

    const auto otherPassword = m_parentPasswordWidget->text();
    const auto password = text();
    if (otherPassword != password) {
        bool isCorrect = false;
        StateColorPalette statePalette;
        QColor color = statePalette.color(StateColorPalette::ColorRole::Error);
        if (!password.isEmpty() && otherPassword.startsWith(password)) {
            color = statePalette.color(StateColorPalette::ColorRole::Incomplete);
            isCorrect = true;
        }
        setStyleSheet(stylesheetTemplate.arg(color.name()));
        m_correctAction->setVisible(isCorrect);
        m_errorAction->setVisible(!isCorrect);
    } else {
        m_correctAction->setVisible(false);
        m_errorAction->setVisible(false);
        setStyleSheet("");
    }
}

bool PasswordWidget::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_ui->passwordEdit) {
        auto type = event->type();
        if (isVisible() && (type == QEvent::KeyPress || type == QEvent::KeyRelease || type == QEvent::FocusIn)) {
            checkCapslockState();
        }
        if (type == QEvent::FocusIn || type == QEvent::FocusOut || type == QEvent::Hide) {
            osUtils->setUserInputProtection(type == QEvent::FocusIn);
        }
    }
    // Continue with normal operations
    return false;
}

void PasswordWidget::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);

    // use a monospace font for the password field
    QFont passwordFont = Font::fixedFont();
    passwordFont.setLetterSpacing(QFont::PercentageSpacing, 110);
    m_ui->passwordEdit->setFont(passwordFont);
}

void PasswordWidget::checkCapslockState()
{
    if (m_parentPasswordWidget || property("qaflSuppressCapsWarning").toBool()) { // QAFL-HOOK: suppress redundant Caps Lock popup when Qafl unlock badge is shown
        return;
    }

    bool newCapslockState = osUtils->isCapslockEnabled();
    if (newCapslockState != m_capslockState) {
        m_capslockState = newCapslockState;
        m_capslockAction->setVisible(newCapslockState);

        // Force repaint to avoid rendering glitches of QLineEdit contents
        repaint();

        if (newCapslockState) {
            QTimer::singleShot(
                150, [this] { QToolTip::showText(mapToGlobal(rect().bottomLeft()), m_capslockAction->text()); });
        } else if (QToolTip::isVisible()) {
            QToolTip::hideText();
        }
    }
}

void PasswordWidget::updatePasswordStrength(const QString& password)
{
    if (m_ui->qualityProgressBar->isHidden()) {
        return;
    }

    if (password.isEmpty()) {
        m_ui->qualityProgressBar->setValue(0);
        m_ui->qualityProgressBar->setToolTip(QString());
        if (m_ui->qualityProgressBar->property("strengthTier").toString() != QStringLiteral("empty")) {
            m_ui->qualityProgressBar->setProperty("strengthTier", QStringLiteral("empty"));
        }
        return;
    }

    PasswordHealth health(password);

    m_ui->qualityProgressBar->setValue(std::min(int(health.entropy()), m_ui->qualityProgressBar->maximum()));

    QString tier;
    QString tooltip;
    StateColorPalette::ColorRole colorRole = StateColorPalette::HealthCritical;

    switch (health.quality()) {
    case PasswordHealth::Quality::Bad:
    case PasswordHealth::Quality::Poor:
        tier = QStringLiteral("poor");
        colorRole = StateColorPalette::HealthCritical;
        tooltip = tr("Quality: %1").arg(tr("Poor", "Password quality"));
        break;

    case PasswordHealth::Quality::Weak:
        tier = QStringLiteral("weak");
        colorRole = StateColorPalette::HealthBad;
        tooltip = tr("Quality: %1").arg(tr("Weak", "Password quality"));
        break;

    case PasswordHealth::Quality::Good:
        tier = QStringLiteral("good");
        colorRole = StateColorPalette::HealthOk;
        tooltip = tr("Quality: %1").arg(tr("Good", "Password quality"));
        break;

    case PasswordHealth::Quality::Excellent:
        tier = QStringLiteral("excellent");
        colorRole = StateColorPalette::HealthExcellent;
        tooltip = tr("Quality: %1").arg(tr("Excellent", "Password quality"));
        break;
    }

    m_ui->qualityProgressBar->setToolTip(tooltip);

    if (m_ui->qualityProgressBar->property("strengthTier").toString() != tier) {
        m_ui->qualityProgressBar->setProperty("strengthTier", tier);
        static const QRegularExpression re(
            QStringLiteral("(QProgressBar::chunk\\s*\\{.*?background-color:)[^;]+;"),
            QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption);
        QString style = m_ui->qualityProgressBar->styleSheet();
        if (!style.isEmpty()) {
            style.replace(re, QStringLiteral("\\1 %1;"));
            StateColorPalette qualityPalette;
            m_ui->qualityProgressBar->setStyleSheet(style.arg(qualityPalette.color(colorRole).name()));
        }
    }
}
