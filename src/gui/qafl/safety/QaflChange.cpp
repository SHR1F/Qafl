/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gui/qafl/safety/QaflChange.h"

#include "gui/qafl/safety/QaflWatchtower.h"
#include "gui/qafl/safety/QaflWatchtower_p.h"
#include "gui/qafl/shell/QaflCockpit.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/styles/qafl/QaflIcons.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflMotion.h"
#include "gui/styles/qafl/QaflNote.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflSmallWindow.h"
#include "gui/styles/qafl/QaflType.h"

#include "core/Clock.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/EntryAttributes.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "core/PassphraseGenerator.h"
#include "core/PasswordGenerator.h"
#include "gui/Clipboard.h"
#include "gui/DatabaseWidget.h"
#include "gui/Icons.h"

#include <QBoxLayout>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QLabel>
#include <QPainter>
#include <QPointer>
#include <QPushButton>

#include <array>

namespace Qafl::Change
{
    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::Change)
        };

        constexpr int YearInDays = 365;

        QPointer<const Entry> s_open; // the item whose window is up

        QString key()
        {
            return QString::fromLatin1(NewPasswordAttribute);
        }

        QString nameOf(const Entry* entry)
        {
            const auto title = entry ? entry->resolveMultiplePlaceholders(entry->title()).simplified() : QString();
            return title.isEmpty() ? Text::tr("this item") : isolateBidi(title);
        }

        // Also out of the versions that were kept while it waited.
        void forget(Entry* entry)
        {
            for (auto* old : entry->historyItems()) {
                if (old->attributes()->contains(key())) {
                    old->attributes()->remove(key());
                }
            }
            if (entry->attributes()->contains(key())) {
                entry->attributes()->remove(key());
            }
        }

        // Some sites refuse signs and some want few of them, so every press gives another kind.
        QString make(int kind)
        {
            constexpr int Length = 20;
            constexpr int Words = 5;
            if (kind % 3 == 2) {
                PassphraseGenerator generator;
                generator.setDefaultWordList();
                generator.setWordCount(Words);
                generator.setWordSeparator(QStringLiteral("-"));
                generator.setWordCase(PassphraseGenerator::TITLECASE);
                if (generator.isWordListValid()) {
                    return generator.generatePassphrase();
                }
            }
            PasswordGenerator generator;
            generator.setLength(Length);
            generator.setCharClasses(PasswordGenerator::DefaultCharset);
            if (kind % 3 == 0) {
                generator.setCustomCharacterSet(QStringLiteral("!#%*+-=?@_")); // the signs that sites agree on
            }
            generator.setFlags(PasswordGenerator::DefaultFlags);
            return generator.generatePassword();
        }

        // One of the three steps: its number, which turns into a tick, its words, and what helps with it.
        class Step final : public QWidget
        {
        public:
            enum class State
            {
                Next,
                Now,
                Done,
            };

            Step(int number, const QString& title, QWidget* parent)
                : QWidget(parent)
                , m_number(number)
                , m_title(new QLabel(title, this))
                , m_detail(new QLabel(this))
                , m_words(new QVBoxLayout)
                , m_line(new QHBoxLayout(this))
            {
                placeMargins();
                m_line->setSpacing(Metrics::s(4));
                m_words->setSpacing(Metrics::s(2));
                for (auto* label : {m_title, m_detail}) {
                    label->setTextFormat(Qt::PlainText);
                    label->setWordWrap(true);
                    label->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                    m_words->addWidget(label);
                }
                Type::apply(m_title, Type::bodyStrong);
                Type::apply(m_detail, Type::caption);
                m_detail->setProperty("qaflSecondary", true);
                m_detail->hide();
                m_line->addLayout(m_words, 1);
                setMinimumHeight(Metrics::s(56));
            }

            void setState(State state)
            {
                m_state = state;
                setAccessibleName(m_title->text());
                setAccessibleDescription(state == State::Done ? Text::tr("Done") : QString());
                update();
            }

            State state() const
            {
                return m_state;
            }

            void setDetail(const QString& text)
            {
                m_detail->setText(text);
                m_detail->setVisible(!text.isEmpty());
            }

            void addBelow(QWidget* widget)
            {
                m_words->addWidget(widget);
            }

            QPushButton* addButton(const char* name, const char* look)
            {
                auto* button = new QPushButton(this);
                button->setObjectName(QLatin1String(name));
                button->setProperty(look, true);
                button->setAutoDefault(false);
                Type::apply(button, Type::controlLabel);
                m_line->addWidget(button, 0, Qt::AlignVCenter);
                return button;
            }

        protected:
            void changeEvent(QEvent* event) override
            {
                QWidget::changeEvent(event);
                if (event->type() == QEvent::LayoutDirectionChange) {
                    placeMargins();
                }
            }

            void paintEvent(QPaintEvent*) override
            {
                const auto colors = current();
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                const qreal round = Metrics::sf(Metrics::RadiusContainer);
                const QRectF body = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
                if (m_state == State::Now) {
                    painter.setPen(isHighContrast() ? QPen(QColor(colors.accent), 1.5) : QPen(Qt::NoPen));
                    painter.setBrush(QColor(colors.bgSurfaceAlt));
                    painter.drawRoundedRect(body, round, round);
                }
                const qreal side = Metrics::sf(28);
                const qreal start = isRightToLeft() ? width() - Metrics::sf(14) - side : Metrics::sf(14);
                const QRectF circle(start, (height() - side) / 2.0, side, side);
                painter.setPen(isHighContrast() ? QPen(QColor(colors.borderStrong), 1.0) : QPen(Qt::NoPen));
                painter.setBrush(QColor(m_state == State::Now    ? colors.accent
                                        : m_state == State::Done ? colors.accentSubtle
                                                                 : colors.bgControl));
                painter.drawEllipse(circle);
                if (m_state == State::Done) {
                    const int glyph = Metrics::s(16);
                    QRect at(0, 0, glyph, glyph);
                    at.moveCenter(circle.center().toPoint());
                    icons()->icon(QStringLiteral("dialog-ok"), true, QColor(colors.accentSubtleText)).paint(&painter, at);
                } else {
                    painter.setFont(Type::captionStrong());
                    painter.setPen(QColor(m_state == State::Now ? colors.accentOn : colors.textSecondary));
                    painter.drawText(circle, Qt::AlignCenter, formatNumber(m_number));
                }
            }

        private:
            // The circle stands in the margin before the words.
            void placeMargins()
            {
                const int before = Metrics::s(14 + 28 + 12);
                const int after = Metrics::s(12);
                m_line->setContentsMargins(isRightToLeft() ? after : before, Metrics::s(11), isRightToLeft() ? before : after, Metrics::s(11));
            }

            const int m_number;
            State m_state = State::Next;
            QLabel* m_title;
            QLabel* m_detail;
            QVBoxLayout* m_words;
            QHBoxLayout* m_line;
        };

        class Window final : public SmallWindow
        {
        public:
            Window(DatabaseWidget* vault, Entry* entry)
                : SmallWindow(vault, Text::tr("A new password for %1").arg(nameOf(entry)), Width::Usual)
                , m_entry(entry)
                , m_password(waitingPassword(entry))
                , m_left(!m_password.isEmpty())
            {
                setObjectName(QStringLiteral("qaflChange"));
                setAttribute(Qt::WA_DeleteOnClose);
                findSite();
                if (!m_left) {
                    m_password = make(m_kind);
                }

                auto* steps = new QVBoxLayout;
                steps->setSpacing(Metrics::s(4));
                m_go = new Step(1, m_site.isValid() ? Text::tr("Open the site and sign in") : Text::tr("Sign in where you use it"), this);
                m_again = m_go->addButton("qaflChangeAgain", "qaflLinkButton");
                m_again->setText(m_site.isValid() ? Text::tr("Open it again") : Text::tr("Copy it again"));
                connect(m_again, &QPushButton::clicked, this, [this] { leave(); });

                m_set = new Step(2, Text::tr("Set this as the new one there"), this);
                m_shown = new QLabel(m_set);
                m_shown->setObjectName(QStringLiteral("qaflChangePassword"));
                m_shown->setWordWrap(true);
                m_shown->setTextInteractionFlags(Qt::TextSelectableByMouse);
                Type::apply(m_shown, Type::fieldValueMono);
                m_shown->setAlignment(Qt::AlignAbsolute | Qt::AlignVCenter | (isRightToLeft() ? Qt::AlignRight : Qt::AlignLeft));
                m_set->addBelow(m_shown);
                m_other = m_set->addButton("qaflChangeOther", "qaflSecondaryButton");
                m_other->setAccessibleName(Text::tr("Another kind of password"));
                m_other->setToolTip(m_other->accessibleName());
                m_other->setFixedSize(Metrics::size(34, 34));
                m_other->setIconSize(Metrics::size(16, 16));
                connect(m_other, &QPushButton::clicked, this, [this] { another(); });
                m_copy = m_set->addButton("qaflChangeCopy", "qaflSecondaryButton");
                m_copy->setText(Text::tr("Copy"));
                m_copy->setAccessibleName(Text::tr("Copy the new password"));
                connect(m_copy, &QPushButton::clicked, this, [this] { copyNew(); });

                m_back = new Step(3, Text::tr("Come back and confirm"), this);
                QString back = Text::tr("The old one stays in the earlier versions.");
                if (const auto date = renewedExpiry(entry, Clock::currentDateTimeUtc()); date.isValid()) {
                    back += QLatin1Char(' ') + Text::tr("The end date moves to %1.").arg(formatDate(date.toLocalTime()));
                }
                m_back->setDetail(back);
                for (auto* step : {m_go, m_set, m_back}) {
                    steps->addWidget(step);
                }
                body()->addLayout(steps);

                m_main = addMainButton({});
                m_main->setObjectName(QStringLiteral("qaflChangeMain"));
                connect(m_main, &QPushButton::clicked, this, [this] {
                    if (!m_left) {
                        leave();
                    } else if (confirm(m_entry)) {
                        accept();
                    }
                });
                m_second = addWordButton({});
                m_second->setObjectName(QStringLiteral("qaflChangeSecond"));
                connect(m_second, &QPushButton::clicked, this, [this] {
                    if (m_left) {
                        drop(m_entry);
                    }
                    reject();
                });
                closeWith(vault);
                connect(entry, &QObject::destroyed, this, &QDialog::reject);
                connect(this, &QDialog::finished, this, [this] {
                    wipe();
                    s_open.clear();
                    emit notifier()->changed();
                });
                const auto look = [this] {
                    m_other->setIcon(icons()->icon(QStringLiteral("refresh"), true, QColor(current().textSecondary)));
                    Cockpit::applySyntaxPassword(m_shown, m_password);
                };
                look();
                installThemeRefresh(this, look);
                refresh();
            }

            ~Window() override
            {
                wipe();
            }

        private:
            void findSite()
            {
                const auto address = m_entry->resolveMultiplePlaceholders(m_entry->url());
                const auto known = Watchtower::siteForWebsite(address);
                m_site = known.changePassword.isValid() ? known.changePassword
                         : known.security.isValid()     ? known.security
                                                        : Watchtower::websiteUrl(address);
            }

            void wipe()
            {
                for (auto* password : {&m_password, &m_made[0], &m_made[1], &m_made[2]}) {
                    password->fill(QChar());
                    password->clear();
                }
                m_shown->clear();
            }

            void keep()
            {
                if (m_entry && waitingPassword(m_entry) != m_password) {
                    m_entry->attributes()->set(key(), m_password, true);
                }
            }

            // From here on the site may already have the new password, so it is in the vault first.
            void leave()
            {
                if (!m_entry) {
                    return;
                }
                m_left = true;
                keep();
                clipboard()->setText(m_entry->resolveMultiplePlaceholders(m_entry->password()));
                refresh();
                if (m_site.isValid()) {
                    QDesktopServices::openUrl(m_site);
                }
                m_copy->setFocus();
            }

            // One password of each kind, round and round: the site may already have one that was copied and left.
            void another()
            {
                m_made[m_kind] = m_password;
                m_kind = (m_kind + 1) % int(m_made.size());
                m_password = m_made[m_kind].isEmpty() ? make(m_kind) : m_made[m_kind];
                m_copied = false;
                Cockpit::applySyntaxPassword(m_shown, m_password);
                if (m_left) {
                    keep();
                }
                refresh();
            }

            void copyNew()
            {
                m_copied = true;
                clipboard()->setText(m_password);
                Motion::showCopiedToast(parentWidget()->window(), Motion::CopiedField::Password);
                refresh();
                m_main->setFocus();
            }

            void refresh()
            {
                using State = Step::State;
                const bool site = m_site.isValid();
                m_go->setState(m_left ? State::Done : State::Now);
                m_go->setDetail(m_left ? Text::tr("The old password was copied for you.")
                                       : Text::tr("Qafl copies the old password for you."));
                m_again->setVisible(m_left);
                m_set->setState(!m_left ? State::Next : m_copied ? State::Done : State::Now);
                m_copy->setVisible(m_left);
                m_back->setState(m_left && m_copied ? State::Now : State::Next);
                m_main->setText(m_left ? Text::tr("It worked, save it")
                                : site ? Text::tr("Open the site")
                                       : Text::tr("Copy the old one"));
                m_second->setText(m_left ? Text::tr("It didn't, drop it") : Text::tr("Not now"));
                for (auto* button : {m_main, m_second}) {
                    button->setAccessibleName(button->text());
                }
            }

            QPointer<Entry> m_entry;
            QUrl m_site;
            QString m_password;
            std::array<QString, 3> m_made;
            int m_kind = 0;
            bool m_left = false; // for the site: the new password waits in the vault
            bool m_copied = false;
            Step* m_go = nullptr;
            Step* m_set = nullptr;
            Step* m_back = nullptr;
            QLabel* m_shown = nullptr;
            QPushButton* m_again = nullptr;
            QPushButton* m_other = nullptr;
            QPushButton* m_copy = nullptr;
            QPushButton* m_main = nullptr;
            QPushButton* m_second = nullptr;
        };
    } // namespace

    Notifier* notifier()
    {
        static auto* notifier = [] {
            auto* made = new Notifier;
            made->setParent(QCoreApplication::instance());
            return made;
        }();
        return notifier;
    }

    bool canChange(const Entry* entry)
    {
        return entry && !entry->isRecycled() && !entry->password().isEmpty()
               && !entry->isAttributeReference(EntryAttributes::PasswordKey);
    }

    QString waitingPassword(const Entry* entry)
    {
        const auto waiting = entry ? entry->attributes()->value(key()) : QString();
        return entry && waiting != entry->password() ? waiting : QString();
    }

    // Asked after every save while a page is open, so it walks the folders without making a list of the items.
    Entry* waitingIn(const Database* database)
    {
        const auto name = key();
        const auto* bin = database && database->metadata() ? database->metadata()->recycleBin() : nullptr;
        const auto search = [&](auto&& self, const Group* group) -> Entry* {
            if (group == bin) {
                return nullptr;
            }
            for (auto* entry : group->entries()) {
                if (entry->attributes()->contains(name) && entry != s_open && !waitingPassword(entry).isEmpty()) {
                    return entry;
                }
            }
            for (const auto* child : group->children()) {
                if (auto* found = self(self, child)) {
                    return found;
                }
            }
            return nullptr;
        };
        const auto* root = database ? database->rootGroup() : nullptr;
        return root ? search(search, root) : nullptr;
    }

    bool isOpenFor(const Entry* entry)
    {
        return entry && entry == s_open;
    }

    QDateTime renewedExpiry(const Entry* entry, const QDateTime& now)
    {
        const auto times = entry ? entry->timeInfo() : TimeInfo();
        const auto expiry = times.expiryTime();
        if (!times.expires() || expiry > now.addDays(Watchtower::ExpiringWithinDays)) {
            return {};
        }
        const auto span = Watchtower::passwordChangedAt(entry).daysTo(expiry);
        return now.addDays(span > Watchtower::ExpiringWithinDays ? span : YearInDays);
    }

    bool confirm(Entry* entry)
    {
        auto replacement = waitingPassword(entry);
        if (replacement.isEmpty()) {
            return false;
        }
        const auto expiry = renewedExpiry(entry, Clock::currentDateTimeUtc());
        forget(entry);
        entry->beginUpdate();
        entry->setPassword(replacement);
        if (expiry.isValid()) {
            entry->setExpiryTime(expiry);
        }
        entry->endUpdate();
        replacement.fill(QChar());
        return true;
    }

    void drop(Entry* entry)
    {
        if (entry) {
            forget(entry);
        }
    }

    void askIn(Note* note, const Entry* entry)
    {
        note->set(Note::Kind::Warning,
                  QStringLiteral("password-copy"),
                  Text::tr("Did the new password for %1 work?").arg(nameOf(entry)),
                  Text::tr("Qafl kept it for you. Confirm it, or go back to the old one."));
        note->setMainButton(Text::tr("It worked, save it"));
        note->setOtherButton(Text::tr("It didn't, drop it"));
    }

    void open(DatabaseWidget* vault, Entry* entry)
    {
        if (!vault || vault->isLocked() || !canChange(entry) || s_open) {
            return;
        }
        s_open = entry;
        auto* window = new Window(vault, entry);
        emit notifier()->changed();
        window->open();
    }
} // namespace Qafl::Change
