/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gui/qafl/vault/QaflNewPassword.h"

#include "core/PassphraseGenerator.h"
#include "core/PasswordHealth.h"
#include "gui/PasswordWidget.h"
#include "gui/databasekey/PasswordEditWidget.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/qafl/windows/QaflWindowForm.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflType.h"

#include <QAccessible>
#include <QAccessibleEvent>
#include <QAction>
#include <QCoreApplication>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QStyle>
#include <QVBoxLayout>

#include <cmath>

namespace Qafl
{
    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::NewPassword)
        };

        constexpr int Bars = 4;
        constexpr int SuggestedWords = 6;
        constexpr int MostWords = 9;
        // Someone with a copy of the file and ten thousand computers. Each guess takes one of them a second.
        constexpr double GuessesPerSecond = 10000.0;

        QString easyWords(double entropy)
        {
            const double seconds = std::pow(2.0, entropy - 1) / GuessesPerSecond;
            constexpr double Minute = 60;
            constexpr double Hour = 60 * Minute;
            constexpr double Day = 24 * Hour;
            return seconds < Minute     ? Text::tr("Guessed in seconds. Make it longer.")
                   : seconds < Hour     ? Text::tr("Guessed in minutes. Make it longer.")
                   : seconds < Day      ? Text::tr("Guessed in hours. Make it longer.")
                   : seconds < 60 * Day ? Text::tr("Guessed in days. Make it longer.")
                                        : Text::tr("Guessed in months. Make it longer.");
        }
    } // namespace

    Guess guess(const QString& password)
    {
        if (password.isEmpty()) {
            return {};
        }
        const PasswordHealth health(password);
        switch (health.quality()) {
        case PasswordHealth::Quality::Bad:
        case PasswordHealth::Quality::Poor:
            return {1, false, easyWords(health.entropy())};
        case PasswordHealth::Quality::Weak:
            return {2, false, Text::tr("Almost. One or two more words.")};
        case PasswordHealth::Quality::Good:
            return {3, true, Text::tr("Strong: centuries to guess")};
        case PasswordHealth::Quality::Excellent:
            break;
        }
        return {Bars, true, Text::tr("Very strong: centuries to guess")};
    }

    QString suggestPassword()
    {
        PassphraseGenerator words;
        words.setDefaultWordList();
        words.setWordCase(PassphraseGenerator::LOWERCASE);
        words.setWordSeparator(QStringLiteral(" "));
        QString password;
        for (int count = SuggestedWords; count <= MostWords; ++count) {
            words.setWordCount(count);
            password = words.generatePassphrase();
            if (guess(password).strong) {
                break;
            }
        }
        return password;
    }

    // Four short bars and a few words: how long the password holds.
    class StrengthLine final : public QWidget
    {
    public:
        explicit StrengthLine(QWidget* parent)
            : QWidget(parent)
        {
            setObjectName(QStringLiteral("qaflStrengthLine"));
            setFixedHeight(QFontMetrics(Type::caption()).height() + Metrics::s(4));
        }

        void say(const Guess& guess)
        {
            if (guess.bars == m_guess.bars && guess.words == m_guess.words) {
                return;
            }
            m_guess = guess;
            setAccessibleName(guess.words);
            QAccessibleEvent event(this, QAccessible::NameChanged);
            QAccessible::updateAccessibility(&event);
            update();
        }

    protected:
        void paintEvent(QPaintEvent*) override
        {
            const auto colors = current();
            QPainter painter(this);
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setPen(Qt::NoPen);
            const int bar = Metrics::s(28);
            const int gap = Metrics::s(4);
            const int thick = Metrics::s(4);
            const auto visual = [this](const QRect& logical) {
                return QStyle::visualRect(layoutDirection(), rect(), logical);
            };
            const QColor on(m_guess.bars == 1 ? colors.danger : m_guess.bars == 2 ? colors.warningIcon : colors.accent);
            for (int i = 0; i < Bars; ++i) {
                painter.setBrush(i < m_guess.bars ? on : QColor(colors.bgControl));
                painter.drawRoundedRect(
                    visual(QRect(i * (bar + gap), (height() - thick) / 2, bar, thick)), thick / 2.0, thick / 2.0);
            }
            const int text = Bars * (bar + gap) + Metrics::s(6);
            painter.setFont(Type::caption());
            painter.setPen(QColor(colors.textSecondary));
            painter.drawText(visual(QRect(text, 0, width() - text, height())),
                             QStyle::visualAlignment(layoutDirection(), Qt::AlignLeading) | Qt::AlignVCenter,
                             painter.fontMetrics().elidedText(m_guess.words, Qt::ElideRight, width() - text));
        }

    private:
        Guess m_guess;
    };

    NewPassword* NewPassword::dress(PasswordEditWidget* form, const QString& name, const QString& again)
    {
        auto* first = form ? form->findChild<PasswordWidget*>(QStringLiteral("enterPasswordEdit")) : nullptr;
        auto* second = form ? form->findChild<PasswordWidget*>(QStringLiteral("repeatPasswordEdit")) : nullptr;
        if (!first || !second) {
            return nullptr;
        }
        const auto known = QStringLiteral("qaflNewPassword");
        if (auto* there = first->findChild<QObject*>(known, Qt::FindDirectChildrenOnly)) {
            return static_cast<NewPassword*>(there);
        }
        auto* made = new NewPassword(first, second, name, again);
        made->setObjectName(known);
        return made;
    }

    NewPassword::NewPassword(PasswordWidget* first, PasswordWidget* second, const QString& name, const QString& again)
        : QObject(first)
        , m_first(first)
        , m_second(second)
    {
        auto* place = first->parentWidget();
        const auto label = [place](const char* object, const QString& text, PasswordWidget* field) {
            auto* above = place->findChild<QLabel*>(QLatin1String(object));
            above->setText(text);
            above->setBuddy(field);
            Type::startWithLanguage(above);
            Type::apply(above, Type::fieldLabel);
            Windows::setQuiet(above, false);
            return above;
        };
        auto* firstName = label("enterPasswordLabel", name, first);
        auto* secondName = label("repeatPasswordLabel", again, second);

        auto* offer = new QPushButton(Text::tr("Suggest one"), place);
        offer->setObjectName(QStringLiteral("qaflSuggestPassword"));
        offer->setAccessibleDescription(Text::tr("Random words that are easy to remember."));
        offer->setAutoDefault(false);
        Windows::setLook(offer, Windows::Look::Words);
        offer->setMinimumHeight(0);
        offer->setFixedHeight(QFontMetrics(offer->font()).height() + Metrics::s(10));
        connect(offer, &QPushButton::clicked, this, &NewPassword::suggest);
        m_strength = new StrengthLine(place);
        m_same = new QLabel(place);
        m_same->setObjectName(QStringLiteral("qaflSamePassword"));
        Type::startWithLanguage(m_same);
        Type::apply(m_same, Type::caption);
        m_same->setMinimumHeight(QFontMetrics(Type::caption()).height() + Metrics::s(2));
        installThemeRefresh(m_same, [this] { inkSame(); });

        // KeePassXC puts the names beside the fields. Here each is above its own.
        delete place->layout();
        auto* lines = new QVBoxLayout(place);
        lines->setContentsMargins(0, 0, 0, 0);
        lines->setSpacing(Metrics::s(5));
        auto* head = new QHBoxLayout;
        head->setSpacing(Metrics::s(Metrics::Space2));
        head->addWidget(firstName, 1);
        head->addWidget(offer);
        lines->addLayout(head);
        lines->addWidget(first);
        lines->addWidget(m_strength);
        lines->addSpacing(Metrics::s(6));
        lines->addWidget(secondName);
        lines->addWidget(second);
        lines->addWidget(m_same);

        first->setQualityVisible(false);
        second->setProperty("qaflSaysItself", true);
        const QList<QPair<PasswordWidget*, QString>> fields{{first, name}, {second, again}};
        for (const auto& [field, words] : fields) {
            field->setAccessibleName(words);
            field->setMinimumWidth(0);
            auto* line = field->findChild<QLineEdit*>(QStringLiteral("passwordEdit"));
            line->setAccessibleName(words);
            setLtrText(line);
            Type::apply(line, Type::mono);
            connect(field, &PasswordWidget::textChanged, this, [this] { m_pause.start(); });
        }
        // The offer beside the name takes the place of the whole generator.
        for (auto* action : first->findChild<QLineEdit*>(QStringLiteral("passwordEdit"))->actions()) {
            if (action->shortcut()[0].key() == Qt::Key_G) {
                action->setVisible(false);
            }
        }
        QWidget::setTabOrder(offer, first);
        QWidget::setTabOrder(first, second);

        m_pause.setSingleShot(true);
        m_pause.setInterval(220);
        connect(&m_pause, &QTimer::timeout, this, &NewPassword::check);
        check();
    }

    bool NewPassword::isEmpty() const
    {
        return m_first->text().isEmpty();
    }

    bool NewPassword::isStrong() const
    {
        return guess(m_first->text()).strong;
    }

    bool NewPassword::isTwice() const
    {
        return !isEmpty() && m_first->text() == m_second->text();
    }

    void NewPassword::check()
    {
        const auto first = m_first->text();
        const auto second = m_second->text();
        m_strength->say(guess(first));
        if (second.isEmpty()) {
            sayAgain({}, false);
        } else if (first == second) {
            sayAgain(Text::tr("The same"), false);
        } else if (first.startsWith(second)) {
            sayAgain({}, false); // so far, so good
        } else {
            sayAgain(Text::tr("Not the same yet"), true);
        }
        if (changed) {
            changed();
        }
    }

    void NewPassword::sayAgain(const QString& words, bool wrong)
    {
        m_same->setText(words);
        m_wrong = wrong;
        inkSame();
    }

    void NewPassword::inkSame()
    {
        auto palette = m_same->palette();
        palette.setColor(QPalette::All, QPalette::WindowText, QColor(m_wrong ? current().danger : current().textSecondary));
        m_same->setPalette(palette);
    }

    void NewPassword::askFor(const QString& what)
    {
        m_strength->say({0, false, what});
        m_first->setFocus(Qt::OtherFocusReason);
    }

    void NewPassword::askAgain()
    {
        sayAgain(m_second->text().isEmpty() ? Text::tr("Type it once more, to be sure of it.") : Text::tr("Not the same yet"), true);
        m_second->setFocus(Qt::OtherFocusReason);
        m_second->selectAll();
    }

    void NewPassword::suggest()
    {
        m_second->clear();
        m_first->setText(suggestPassword());
        // To be read, written down and typed once more.
        m_first->setShowPassword(true);
        m_first->setFocus(Qt::OtherFocusReason);
        m_pause.stop();
        check();
    }
} // namespace Qafl
