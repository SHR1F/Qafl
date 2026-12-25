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
 */

#include "gui/qafl/quick/QaflQuickAccess.h"

#include "autotype/AutoType.h"
#include "autotype/AutoTypePlatform.h"
#include "core/Config.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/EntryAttributes.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "gui/Clipboard.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/Icons.h"
#include "gui/MainWindow.h"
#include "gui/PasswordWidget.h"
#include "gui/osutils/OSUtils.h"
#include "gui/qafl/safety/QaflWatchtower.h"
#include "gui/qafl/shell/QaflLayout.h"
#include "gui/styles/qafl/QaflIcons.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflMotion.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflType.h"

#include <QAction>
#include <QApplication>
#include <QCursor>
#include <QDesktopServices>
#include <QEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRegularExpression>
#include <QScreen>
#include <QScrollArea>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

namespace Qafl
{
    namespace
    {
        using Metrics::s;
        using Metrics::sf;

        const QString kShortcutName(QStringLiteral("quickaccess"));

        // Same normalisation the command palette search uses: case folding, NFD mark
        // stripping (Arabic vowels/hamzas) and Arabic letter variants, so an unvocalised
        // or alef-variant query still matches. Applied once per entry when indexing.
        QString normalizedSearchKey(const QString& text)
        {
            QString result;
            result.reserve(text.size());
            for (int i = 0; i < text.size();) {
                const QChar character = text.at(i);
                const int length =
                    character.isHighSurrogate() && i + 1 < text.size() && text.at(i + 1).isLowSurrogate() ? 2 : 1;
                if (character.unicode() < 128) {
                    result += character.toLower();
                    i += length;
                    continue;
                }
                const auto folded = text.mid(i, length).normalized(QString::NormalizationForm_D).toCaseFolded();
                for (auto part : folded) {
                    const auto category = part.category();
                    if (category == QChar::Mark_NonSpacing || category == QChar::Mark_SpacingCombining
                        || category == QChar::Mark_Enclosing) {
                        continue;
                    }
                    switch (part.unicode()) {
                    case 0x0629: // teh marbuta -> heh
                        part = QChar(0x0647);
                        break;
                    case 0x0649: // alef maksura -> yeh
                        part = QChar(0x064A);
                        break;
                    case 0x0622: // alef madda
                    case 0x0623: // alef hamza above
                    case 0x0625: // alef hamza below
                    case 0x0671: // alef wasla
                        part = QChar(0x0627);
                        break;
                    case 0x0640: // tatweel
                        continue;
                    default:
                        break;
                    }
                    result += part;
                }
                i += length;
            }
            return result;
        }

        bool isProtectedTitle(const Entry* entry)
        {
            if (!entry || !entry->attributes()) {
                return true;
            }
            const auto* database = entry->database();
            if (database && database->metadata() && database->metadata()->protectTitle()) {
                return true;
            }
            return entry->attributes()->isProtected(EntryAttributes::TitleKey);
        }

        QString publicAttribute(const Entry* entry, const QString& key, bool vaultProtected)
        {
            if (!entry || !entry->attributes()) {
                return {};
            }
            // The raw attribute is deliberate. Resolving a reference could read a password or another secret.
            const auto* attributes = entry->attributes();
            return vaultProtected || attributes->isProtected(key) ? QString{} : attributes->value(key);
        }

        QString urlHost(const QString& url)
        {
            if (url.isEmpty()) {
                return {};
            }
            if (!url.contains(QStringLiteral("://")) && !url.startsWith(QStringLiteral("//"))) {
                return QUrl(QStringLiteral("//") + url, QUrl::StrictMode).host();
            }
            return QUrl(url, QUrl::StrictMode).host();
        }

        QString visibleUsername(const Entry* entry)
        {
            if (!entry || !entry->attributes() || config()->get(Config::GUI_HideUsernames).toBool()) {
                return {};
            }
            const auto* database = entry->database();
            const bool vaultProtected = database && database->metadata() && database->metadata()->protectUsername();
            return publicAttribute(entry, EntryAttributes::UserNameKey, vaultProtected);
        }

        QString displayTitle(const Entry* entry)
        {
            if (!entry || isProtectedTitle(entry)) {
                return QaflQuickAccess::tr("(Protected)");
            }
            const QString title = entry->attributes()->value(EntryAttributes::TitleKey);
            return title.isEmpty() ? QCoreApplication::translate("Qafl::Home", "Untitled") : title;
        }

        QString hostFor(const Entry* entry)
        {
            if (!entry || !entry->attributes()) {
                return {};
            }
            const auto* database = entry->database();
            const bool vaultProtected = database && database->metadata() && database->metadata()->protectUrl();
            return urlHost(publicAttribute(entry, EntryAttributes::URLKey, vaultProtected));
        }

        QString elideTo40(const QString& text)
        {
            return text.size() > 40 ? text.left(39) + QChar(0x2026) : text;
        }

        QString hex(const QRgb color)
        {
            return QColor(color).name();
        }

        QString keycapStyleSheet()
        {
            const auto colors = current();
            return QStringLiteral("QLabel { background: %1; color: %2; border: 1px solid %3; border-radius: 5px; "
                                  "padding: 2px 6px; }")
                .arg(hex(colors.bgSurfaceAlt), hex(colors.textSecondary), hex(colors.borderSubtle));
        }

        QString actionButtonStyleSheet()
        {
            const auto colors = current();
            return QStringLiteral("QPushButton { background: %1; color: %2; border: 1px solid %3; "
                                  "border-radius: 6px; padding: 0px 10px; } "
                                  "QPushButton:hover { background: %4; } ")
                .arg(hex(colors.bgSurfaceAlt),
                     hex(colors.textPrimary),
                     hex(colors.borderSubtle),
                     hex(colors.bgControlHover));
        }

        QString secondaryButtonStyleSheet()
        {
            return actionButtonStyleSheet();
        }

        QString primaryButtonStyleSheet()
        {
            const auto colors = current();
            return QStringLiteral("QPushButton { background: %1; color: %2; border: none; border-radius: 6px; "
                                  "padding: 4px 16px; } "
                                  "QPushButton:hover { background: %3; }")
                .arg(hex(colors.accent), hex(colors.accentOn), hex(colors.accentHover));
        }

        // Quick Access buttons draw the shared keyboard focus ring (polish guide section B):
        // keyboard-only, 2 px, in accentOn on the teal primary button so it stays visible.
        class FocusRingButton final : public QPushButton
        {
        public:
            FocusRingButton(const QString& text, QWidget* parent, bool primary)
                : QPushButton(text, parent)
                , m_primary(primary)
            {
            }

        protected:
            void paintEvent(QPaintEvent* event) override
            {
                QPushButton::paintEvent(event);
                if (hasFocus() && Painter::shouldDrawFocusRing(this)) {
                    QPainter painter(this);
                    const auto colors = current();
                    Painter::drawFocusRing(painter,
                                           QRectF(rect()),
                                           Metrics::sf(6),
                                           false,
                                           m_primary ? QColor(colors.accentOn) : QColor(colors.accent));
                }
            }

        private:
            bool m_primary = false;
        };

        class CardFrame final : public QFrame
        {
        public:
            explicit CardFrame(QWidget* parent)
                : QFrame(parent)
            {
                setObjectName(QStringLiteral("qaflQuickCard"));
                setFrameShape(QFrame::NoFrame);
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                const auto colors = current();
                const qreal radius = sf(18);
                painter.setBrush(QColor(colors.bgElevated));
                painter.setPen(QPen(QColor(colors.borderSubtle), 1.0));
                painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);
            }
        };

        // The 32px rounded accent tile with the Qafl mark, as in the app icon/onboarding.
        class BrandMark final : public QWidget
        {
        public:
            explicit BrandMark(QWidget* parent)
                : QWidget(parent)
            {
                setObjectName(QStringLiteral("qaflQuickBrandMark"));
                setFixedSize(Metrics::s(32), Metrics::s(32));
                setFocusPolicy(Qt::NoFocus);
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                // The real app tile, never a letter typed in a font (DESIGN.md section 18).
                QPainter painter(this);
                IconTheme::appIcon().paint(&painter, rect());
            }
        };

        struct SearchTerm
        {
            QString text;
            int field = 0; // 0 any, 1 title, 2 username, 3 url, 4 tags
        };

        QList<SearchTerm> parseSearchTerms(const QString& rawQuery)
        {
            QList<SearchTerm> terms;
            const auto parts = rawQuery.split(QChar(' '), Qt::SkipEmptyParts);
            for (const auto& part : parts) {
                SearchTerm term;
                QString word = part;
                const auto lower = part.toCaseFolded();
                const auto stripPrefix = [&](const QString& prefix, int field, SearchTerm& out) {
                    if (lower.startsWith(prefix)) {
                        out.field = field;
                        word = part.mid(prefix.size());
                        return true;
                    }
                    return false;
                };
                if (!stripPrefix(QStringLiteral("title:"), 1, term)
                    && !stripPrefix(QStringLiteral("username:"), 2, term)
                    && !stripPrefix(QStringLiteral("user:"), 2, term) && !stripPrefix(QStringLiteral("url:"), 3, term)
                    && !stripPrefix(QStringLiteral("tag:"), 4, term)
                    && !stripPrefix(QStringLiteral("tags:"), 4, term)) {
                    term.field = 0;
                }
                term.text = normalizedSearchKey(word).remove(QLatin1Char('*'));
                if (!term.text.isEmpty()) {
                    terms.append(std::move(term));
                }
            }
            return terms;
        }

        // One result row, painted like the main item list (QaflCards): accentSelected pill with a
        // 3 px leading bar when selected, a light lift and teal tint on hover, 8 px radius.
        class QuickRowFrame final : public QFrame
        {
        public:
            explicit QuickRowFrame(QWidget* parent)
                : QFrame(parent)
            {
                setAttribute(Qt::WA_Hover);
                setAttribute(Qt::WA_StyledBackground, false);
                setFrameShape(QFrame::NoFrame);
            }

            void setSelected(bool selected)
            {
                m_selected = selected;
                update();
            }

        protected:
            bool event(QEvent* event) override
            {
                if (event->type() == QEvent::HoverEnter || event->type() == QEvent::HoverLeave) {
                    m_hovered = event->type() == QEvent::HoverEnter;
                    update();
                }
                return QFrame::event(event);
            }

            void paintEvent(QPaintEvent*) override
            {
                if (!m_selected && !m_hovered) {
                    return;
                }
                const auto tokens = current();
                const qreal radius = Metrics::sf(8);
                const QRectF pill = QRectF(rect()).adjusted(0, 1, 0, -1);
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                painter.setPen(Qt::NoPen);
                if (m_selected) {
                    painter.setBrush(QColor(tokens.accentSelected));
                    painter.drawRoundedRect(pill, radius, radius);
                    const QRect pr = pill.toRect();
                    const int insetV = Metrics::d(9, 7);
                    QRect bar(pr.left(), pr.top() + insetV, Metrics::s(3), qMax(Metrics::s(8), pr.height() - insetV * 2));
                    if (layoutDirection() == Qt::RightToLeft) {
                        bar.moveRight(pr.right());
                    }
                    painter.setBrush(QColor(tokens.accent));
                    painter.drawRoundedRect(QRectF(bar), Metrics::sf(1.5), Metrics::sf(1.5));
                    return;
                }
                const bool dark = isDark();
                const bool highContrast = isHighContrast();
                QColor lift(tokens.textPrimary);
                lift.setAlpha(dark ? 14 : 10);
                QColor tint(tokens.accent);
                tint.setAlpha(dark ? 30 : 22);
                painter.setBrush(lift);
                painter.drawRoundedRect(pill, radius, radius);
                painter.setBrush(tint);
                painter.drawRoundedRect(pill, radius, radius);
                QColor stroke(highContrast ? tokens.borderStrong : tokens.accent);
                stroke.setAlpha(highContrast ? 220 : (dark ? 65 : 55));
                painter.setPen(QPen(stroke, 1.0));
                painter.setBrush(Qt::NoBrush);
                painter.drawRoundedRect(pill.adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);
            }

        private:
            bool m_selected = false;
            bool m_hovered = false;
        };

    } // namespace
} // namespace Qafl

namespace Qafl
{
    QaflQuickAccess::QaflQuickAccess(MainWindow* window)
        : QWidget(window, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::NoDropShadowWindowHint)
        , m_window(window)
        , m_card(new CardFrame(this))
        , m_toastTimer(this)
    {
        setObjectName(QStringLiteral("qaflQuickAccess"));
        setAttribute(Qt::WA_TranslucentBackground);
        setFocusPolicy(Qt::NoFocus);
        hide();

        m_registrar = [](const QString& name, const QKeySequence& sequence, bool registerShortcut, QString* error) {
            if (!registerShortcut) {
                return osUtils->unregisterGlobalShortcut(name);
            }
            if (sequence.isEmpty()) {
                if (error) {
                    *error = QaflQuickAccess::tr("No shortcut is set");
                }
                return false;
            }
            const int code = sequence[0];
            const auto key = static_cast<Qt::Key>(code & ~static_cast<int>(Qt::KeyboardModifierMask));
            const auto modifiers = static_cast<Qt::KeyboardModifiers>(code & Qt::KeyboardModifierMask);
            return osUtils->registerGlobalShortcut(name, key, modifiers, error);
        };

        m_tabs = window ? window->findChild<DatabaseTabWidget*>() : nullptr;

        buildUi();
        applyStaticStyles();

        m_toastTimer.setSingleShot(true);
        connect(&m_toastTimer, &QTimer::timeout, this, [this] { hidePanel(); });

        connect(m_search, &QLineEdit::textChanged, this, [this] {
            if (m_showing) {
                m_selectedIndex = 0;
                rebuildResults();
            }
        });

        installThemeRefresh(this, [this] {
            applyStaticStyles();
            m_card->update();
            // Chip widths come from the fonts, which a zoom change alters: build them again.
            m_actionBarShape = -1;
            if (isVisible()) {
                m_resultsHost->setProperty("qaflBuiltKey", QString());
                rebuildResults();
            }
        });

        qApp->installEventFilter(this);
    }

    QaflQuickAccess::~QaflQuickAccess()
    {
        if (qApp) {
            qApp->removeEventFilter(this);
        }
        unregisterShortcut();
    }

    void QaflQuickAccess::setGlobalShortcutRegistrar(GlobalShortcutRegistrar registrar)
    {
        m_registrar = std::move(registrar);
    }

    bool QaflQuickAccess::registerWithRegistrar(const QKeySequence& sequence, QString* error)
    {
        QString localError;
        const bool ok = m_registrar ? m_registrar(kShortcutName, sequence, true, &localError) : false;
        if (ok) {
            m_registeredSequence = sequence;
            m_lastRegistrationError.clear();
            return true;
        }
        m_lastRegistrationError = localError;
        if (error) {
            *error = localError;
        }
        return false;
    }

    void QaflQuickAccess::unregisterShortcut()
    {
        QString ignored;
        if (m_registrar) {
            m_registrar(kShortcutName, {}, false, &ignored);
        }
        m_registeredSequence = QKeySequence();
    }

    bool QaflQuickAccess::refreshRegistration(QString* error)
    {
        const bool enabled = config()->get(Config::QuickAccess_Enabled).toBool();
        if (!enabled) {
            unregisterShortcut();
            m_lastRegistrationError.clear();
            return true;
        }
        const auto sequence = QKeySequence(config()->get(Config::QuickAccess_Shortcut).toString());
        if (!sequence.isEmpty() && sequence == m_registeredSequence) {
            m_lastRegistrationError.clear();
            return true;
        }
        const auto previous = m_registeredSequence;
        if (registerWithRegistrar(sequence, error)) {
            return true;
        }
        // Keep the previous shortcut working when the OS refuses the new one.
        if (!previous.isEmpty() && previous != sequence) {
            registerWithRegistrar(previous, nullptr);
        }
        return false;
    }

    bool QaflQuickAccess::applyShortcut(const QKeySequence& sequence, QString* error)
    {
        const auto previous = m_registeredSequence;
        if (registerWithRegistrar(sequence, error)) {
            return true;
        }
        if (!previous.isEmpty() && previous != sequence) {
            registerWithRegistrar(previous, nullptr);
        }
        return false;
    }

    void QaflQuickAccess::buildUi()
    {
        auto* cardLayout = new QVBoxLayout(m_card);
        cardLayout->setContentsMargins(0, 0, 0, 0);
        cardLayout->setSpacing(0);

        // Search row, s(68) tall with a hairline below.
        auto* searchRow = new QWidget(m_card);
        searchRow->setObjectName(QStringLiteral("qaflQuickSearchRow"));
        searchRow->setFixedHeight(Metrics::s(68));
        auto* searchLayout = new QHBoxLayout(searchRow);
        searchLayout->setContentsMargins(Metrics::margins(Metrics::Space4, 0));
        searchLayout->setSpacing(Metrics::s(Metrics::Space3));

        searchLayout->addWidget(new BrandMark(searchRow));

        m_search = new QLineEdit(searchRow);
        m_search->setObjectName(QStringLiteral("qaflQuickSearch"));
        m_search->setPlaceholderText(tr("Search your vault"));
        m_search->setAccessibleName(tr("Search your vault"));
        m_search->setFrame(false);
        m_search->installEventFilter(this);
        Type::apply(m_search, Type::display);
        searchLayout->addWidget(m_search, 1);

        m_vaultLabel = new QLabel(searchRow);
        m_vaultLabel->setObjectName(QStringLiteral("qaflQuickVaults"));
        Type::apply(m_vaultLabel, Type::caption);
        searchLayout->addWidget(m_vaultLabel, 0);

        cardLayout->addWidget(searchRow);

        auto* hairline1 = new QFrame(m_card);
        hairline1->setObjectName(QStringLiteral("qaflQuickSearchDivider"));
        hairline1->setFixedHeight(1);
        cardLayout->addWidget(hairline1);

        m_scroll = new QScrollArea(m_card);
        m_scroll->setObjectName(QStringLiteral("qaflQuickScroll"));
        m_scroll->setFrameShape(QFrame::NoFrame);
        m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_scroll->setWidgetResizable(true);
        m_scroll->viewport()->setAutoFillBackground(false);

        m_resultsHost = new QWidget(m_scroll);
        m_resultsHost->setObjectName(QStringLiteral("qaflQuickResults"));
        m_resultsLayout = new QVBoxLayout(m_resultsHost);
        m_resultsLayout->setContentsMargins(Metrics::margins(Metrics::Space2, Metrics::Space2));
        m_resultsLayout->setSpacing(Metrics::s(Metrics::Space2));
        m_scroll->setWidget(m_resultsHost);
        cardLayout->addWidget(m_scroll);

        auto* hairline2 = new QFrame(m_card);
        hairline2->setObjectName(QStringLiteral("qaflQuickFooterDivider"));
        hairline2->setFixedHeight(1);
        cardLayout->addWidget(hairline2);

        // Footer: keycap hints at the leading end, the opening shortcut at the trailing end.
        m_footer = new QWidget(m_card);
        m_footer->setObjectName(QStringLiteral("qaflQuickFooter"));
        auto* footerLayout = new QHBoxLayout(m_footer);
        footerLayout->setContentsMargins(Metrics::margins(20, Metrics::Space3));
        footerLayout->setSpacing(Metrics::s(Metrics::Space4));

        m_footerContent = new QWidget(m_footer);
        m_footerContent->setObjectName(QStringLiteral("qaflQuickFooterContent"));
        auto* hintLayout = new QHBoxLayout(m_footerContent);
        hintLayout->setContentsMargins(0, 0, 0, 0);
        hintLayout->setSpacing(Metrics::s(Metrics::Space1));

        const auto addHint = [this, hintLayout](const QString& keycap, const QString& label) {
            hintLayout->addWidget(makeKeycap(keycap));
            auto* text = new QLabel(label, m_footerContent);
            text->setObjectName(QStringLiteral("qaflQuickFooterHint"));
            Type::apply(text, Type::caption);
            hintLayout->addWidget(text);
            hintLayout->addSpacing(s(Metrics::Space3));
        };
        addHint(QStringLiteral("\u2191 \u2193"), tr("Move"));
        addHint(tr("Tab"), tr("More actions"));
        addHint(tr("Esc"), tr("Close"));

        footerLayout->addWidget(m_footerContent, 0);

        m_toast = new QLabel(m_footer);
        m_toast->setObjectName(QStringLiteral("qaflQuickToast"));
        m_toast->setText(tr("Copied"));
        Type::apply(m_toast, Type::bodyStrong);
        m_toast->hide();
        footerLayout->addWidget(m_toast, 0);

        footerLayout->addStretch(1);

        m_footerShortcut = new QLabel(m_footer);
        m_footerShortcut->setObjectName(QStringLiteral("qaflQuickFooterShortcut"));
        Type::apply(m_footerShortcut, Type::caption);
        footerLayout->addWidget(m_footerShortcut, 0);

        cardLayout->addWidget(m_footer);
        // The soft shadow is painted in paintEvent(); a QGraphicsDropShadowEffect on
        // this translucent tool window never settles under the offscreen platform.
    }

    void QaflQuickAccess::paintEvent(QPaintEvent* event)
    {
        QWidget::paintEvent(event);
        if (m_pendingActivation && m_showing) {
            // Activation requested before the platform window existed can be lost;
            // by the first paint it exists, so (re)issue activation and focus here.
            activateWindow();
            m_search->setFocus(Qt::PopupFocusReason);
            if (isActiveWindow()) {
                m_seenActive = true;
                m_pendingActivation = false;
            }
        }
        if (!m_card) {
            return;
        }
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const int totalAlpha = isDark() ? 89 : 46; // 35% dark / 18% light, 30px blur spread
        const QRectF cardRect = m_card->geometry();
        const qreal radius = sf(18);
        constexpr int layers = 8;
        for (int i = layers; i >= 1; --i) {
            const qreal t = qreal(i) / layers;
            const qreal spread = sf(30) * 0.5 * t;
            QColor shadow(0, 0, 0);
            shadow.setAlpha(qRound(totalAlpha * t / layers * 2.0));
            painter.setPen(Qt::NoPen);
            painter.setBrush(shadow);
            painter.drawRoundedRect(cardRect.adjusted(-spread, -spread * 0.6, spread, spread),
                                    radius + spread * 0.5,
                                    radius + spread * 0.5);
        }
    }

    void QaflQuickAccess::applyStaticStyles()
    {
        const quint64 generation = themeGeneration();
        if (generation == m_styledGeneration) {
            return;
        }
        m_styledGeneration = generation;
        const auto colors = current();
        m_card->update();
        update();

        for (auto* divider : findChildren<QFrame*>(QStringLiteral("qaflQuickSearchDivider"))) {
            divider->setStyleSheet(QStringLiteral("QFrame { background: %1; }").arg(hex(colors.borderSubtle)));
        }
        for (auto* divider : findChildren<QFrame*>(QStringLiteral("qaflQuickFooterDivider"))) {
            divider->setStyleSheet(QStringLiteral("QFrame { background: %1; }").arg(hex(colors.borderSubtle)));
        }

        auto searchPalette = m_search->palette();
        searchPalette.setColor(QPalette::Base, Qt::transparent);
        searchPalette.setColor(QPalette::Text, QColor(colors.textPrimary));
        searchPalette.setColor(QPalette::PlaceholderText, QColor(colors.textPlaceholder));
        m_search->setPalette(searchPalette);
        m_search->setStyleSheet(QStringLiteral("QLineEdit { background: transparent; border: none; }"));

        m_vaultLabel->setStyleSheet(QStringLiteral("QLabel { color: %1; }").arg(hex(colors.textSecondary)));
        m_footerShortcut->setStyleSheet(QStringLiteral("QLabel { color: %1; }").arg(hex(colors.textSecondary)));
        m_toast->setStyleSheet(QStringLiteral("QLabel { color: %1; }").arg(hex(colors.successText)));
        for (auto* keycap : findChildren<QLabel*>()) {
            if (keycap->property("qaflKeycap").toBool()) {
                keycap->setStyleSheet(keycapStyleSheet());
            }
        }
        for (auto* hint : findChildren<QLabel*>(QStringLiteral("qaflQuickFooterHint"))) {
            hint->setStyleSheet(QStringLiteral("QLabel { color: %1; }").arg(hex(colors.textSecondary)));
        }
        for (auto* button : findChildren<QPushButton*>()) {
            if (button->property("qaflQuickAction").toBool()) {
                button->setStyleSheet(actionButtonStyleSheet());
            }
        }

        const QString shortcut = config()->get(Config::QuickAccess_Shortcut).toString();
        const QString footerText = tr("Open anywhere with %1").arg(shortcut);
        if (m_footerShortcut->text() != footerText) {
            m_footerShortcut->setText(footerText);
        }
    }

    QString QaflQuickAccess::vaultNameFor(DatabaseWidget* widget) const
    {
        if (!widget || !widget->database()) {
            return {};
        }
        const QString name = widget->database()->metadata()->name();
        if (!name.isEmpty()) {
            return name;
        }
        const QString fileName = widget->displayFileName();
        return fileName.isEmpty() ? tr("New Database") : fileName;
    }

    void QaflQuickAccess::collectUnlocked()
    {
        m_unlockedDatabases.clear();
        m_unlockedWidgets.clear();
        if (!m_window) {
            return;
        }
        for (auto* widget : m_window->getOpenDatabases()) {
            if (widget && !widget->isLocked() && widget->database() && widget->database()->rootGroup()) {
                m_unlockedWidgets.append(widget);
                m_unlockedDatabases.append(widget->database());
            }
        }
        QStringList names;
        names.reserve(m_unlockedWidgets.size());
        for (auto* widget : m_unlockedWidgets) {
            names.append(vaultNameFor(widget));
        }
        m_vaultLabel->setText(names.join(QStringLiteral(" \u00b7 ")));
    }

    DatabaseWidget* QaflQuickAccess::firstUnlockedWidget() const
    {
        if (m_tabs && m_tabs->currentDatabaseWidget() && !m_tabs->currentDatabaseWidget()->isLocked()) {
            return m_tabs->currentDatabaseWidget();
        }
        return m_unlockedWidgets.isEmpty() ? nullptr : m_unlockedWidgets.first();
    }

    DatabaseWidget* QaflQuickAccess::firstLockedWidget() const
    {
        if (!m_window) {
            return nullptr;
        }
        for (auto* widget : m_window->getOpenDatabases()) {
            if (widget && widget->isLocked()) {
                return widget;
            }
        }
        return nullptr;
    }

    void QaflQuickAccess::rebuildIndex()
    {
        m_index.clear();
        m_index.reserve(1024);
        const bool hideUsernames = config()->get(Config::GUI_HideUsernames).toBool();
        for (const auto& database : m_unlockedDatabases) {
            if (!database || !database->rootGroup()) {
                continue;
            }
            const auto* metadata = database->metadata();
            const bool protectTitle = metadata && metadata->protectTitle();
            const bool protectUsername = hideUsernames || (metadata && metadata->protectUsername());
            const bool protectUrl = metadata && metadata->protectUrl();
            for (auto* entry : database->rootGroup()->entriesRecursive()) {
                if (!entry || entry->isRecycled()) {
                    continue;
                }
                IndexedEntry item;
                item.entry = entry;
                item.titleKey = normalizedSearchKey(publicAttribute(entry, EntryAttributes::TitleKey, protectTitle));
                item.usernameKey =
                    normalizedSearchKey(publicAttribute(entry, EntryAttributes::UserNameKey, protectUsername));
                item.urlKey = normalizedSearchKey(urlHost(publicAttribute(entry, EntryAttributes::URLKey, protectUrl)));
                for (const auto& tag : entry->tagList()) {
                    item.tagKeys.append(normalizedSearchKey(tag));
                }
                m_index.append(std::move(item));
            }
        }
    }

    Entry* QaflQuickAccess::selectedEntry() const
    {
        return (m_selectedIndex >= 0 && m_selectedIndex < m_items.size()) ? m_items.at(m_selectedIndex).entry.data()
                                                                          : nullptr;
    }

    QStringList QaflQuickAccess::resultTitles() const
    {
        QStringList titles;
        titles.reserve(m_items.size());
        for (const auto& item : m_items) {
            titles.append(displayTitle(item.entry.data()));
        }
        return titles;
    }

    QLabel* QaflQuickAccess::makeKeycap(const QString& text, const QString& objectName)
    {
        auto* label = new QLabel(text, this);
        label->setObjectName(objectName.isEmpty() ? QStringLiteral("qaflQuickKeycap") : objectName);
        label->setProperty("qaflKeycap", true);
        label->setTextFormat(Qt::PlainText);
        label->setLayoutDirection(Qt::LeftToRight);
        label->setStyleSheet(keycapStyleSheet());
        label->setAlignment(Qt::AlignCenter);
        Type::apply(label, Type::keycap);
        label->setAttribute(Qt::WA_TransparentForMouseEvents);
        return label;
    }

    QLabel* QaflQuickAccess::makeTile(const ResultItem& item, int side)
    {
        auto* label = new QLabel(m_resultsHost);
        label->setObjectName(QStringLiteral("qaflQuickTile"));
        label->setFixedSize(side, side);
        label->setAlignment(Qt::AlignCenter);
        if (item.entry) {
            QPixmap pixmap;
            if (isProtectedTitle(item.entry.data())) {
                pixmap = Icons::entryIconPixmap(item.entry.data(), IconSize::Default);
            } else {
                pixmap = IconTheme::entryIconPixmap(item.entry.data(), IconSize::Default, label, side);
            }
            if (!pixmap.isNull()) {
                const auto size = pixmap.deviceIndependentSize().toSize();
                if (size != QSize(side, side)) {
                    pixmap = pixmap.scaled(side, side, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                }
                if (!item.entry->iconUuid().isNull()) {
                    // Custom icons get the same 8 px rounded clip as the main list.
                    const qreal dpr = pixmap.devicePixelRatio();
                    QPixmap clipped(pixmap.size());
                    clipped.setDevicePixelRatio(dpr);
                    clipped.fill(Qt::transparent);
                    QPainter painter(&clipped);
                    painter.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
                    QPainterPath clip;
                    const QSizeF logical = QSizeF(pixmap.size()) / dpr;
                    clip.addRoundedRect(QRectF(QPointF(0, 0), logical), Metrics::sf(8), Metrics::sf(8));
                    painter.setClipPath(clip);
                    painter.drawPixmap(0, 0, pixmap);
                    painter.end();
                    pixmap = clipped;
                }
                label->setPixmap(pixmap);
            }
        }
        return label;
    }

    QWidget* QaflQuickAccess::makeSectionLabel(const QString& text)
    {
        auto* label = new QLabel(text, m_resultsHost);
        label->setObjectName(QStringLiteral("qaflQuickSection"));
        Type::apply(label, Type::captionStrong);
        const auto colors = current();
        label->setStyleSheet(QStringLiteral("QLabel { color: %1; }").arg(hex(colors.textSecondary)));
        return label;
    }

    // A title in another script (an Arabic title in the English app, or the other way round)
    // stays on the same side as the rest of the row instead of following its own direction.
    void QaflQuickAccess::alignWithUi(QLabel* label) const
    {
        const auto side = layoutDirection() == Qt::RightToLeft ? Qt::AlignRight : Qt::AlignLeft;
        label->setAlignment(Qt::AlignAbsolute | side | Qt::AlignVCenter);
    }

    QWidget* QaflQuickAccess::makeRow(const ResultItem& item, int itemIndex, bool selected, bool best)
    {
        // Same row design as the main item list (QaflCards): density row height, 32 px tile with
        // an 8 px clip, listTitle/listSecondary type, favourite star, TOTP and safety indicators.
        const auto colors = current();
        auto* row = new QuickRowFrame(m_resultsHost);
        row->setObjectName(best ? QStringLiteral("qaflQuickBestCard") : QStringLiteral("qaflQuickRow"));
        row->setProperty("qaflQuickIndex", itemIndex);
        row->setProperty("qaflQuickSelected", selected);
        row->setSelected(selected);
        row->setFixedHeight(Metrics::listRowHeight());
        row->installEventFilter(this);
        Entry* entry = item.entry.data();

        auto* layout = new QHBoxLayout(row);
        layout->setContentsMargins(Metrics::margins(12, 0));
        layout->setSpacing(Metrics::s(12));

        layout->addWidget(makeTile(item, Metrics::listIconTileSize()), 0, Qt::AlignVCenter);

        auto* textLayout = new QVBoxLayout();
        textLayout->setContentsMargins(0, 0, 0, 0);
        textLayout->setSpacing(0);

        auto* titleRow = new QHBoxLayout();
        titleRow->setContentsMargins(0, 0, 0, 0);
        titleRow->setSpacing(Metrics::s(6));
        auto* title = new QLabel(displayTitle(entry), row);
        title->setObjectName(best ? QStringLiteral("qaflQuickBestTitle") : QStringLiteral("qaflQuickResultTitle"));
        title->setTextFormat(Qt::PlainText);
        alignWithUi(title);
        Type::apply(title, selected ? Type::listTitleSelected : Type::listTitle);
        title->setStyleSheet(QStringLiteral("QLabel { color: %1; background: transparent; }")
                                 .arg(hex(colors.textPrimary)));
        titleRow->addWidget(title, 0);
        if (entry && Layout::isFavorite(entry)) {
            auto* star = new QLabel(row);
            star->setObjectName(QStringLiteral("qaflQuickFavorite"));
            const int side = Metrics::s(12);
            star->setFixedSize(side, side);
            star->setPixmap(IconTheme::favoriteStar(true).pixmap(QSize(side, side), devicePixelRatioF()));
            star->setAccessibleName(tr("Favourite"));
            titleRow->addWidget(star, 0, Qt::AlignVCenter);
        }
        titleRow->addStretch(1);
        textLayout->addLayout(titleRow);

        const QString username = visibleUsername(entry);
        QString subtitleText = username;
        if (best) {
            const QString host = hostFor(entry);
            if (!username.isEmpty() && !host.isEmpty()) {
                subtitleText = QStringLiteral("%1 \u00b7 %2").arg(username, host);
            } else if (username.isEmpty()) {
                subtitleText = host;
            }
        }
        if (!subtitleText.isEmpty()) {
            auto* subtitle = new QLabel(subtitleText, row);
            subtitle->setObjectName(best ? QStringLiteral("qaflQuickBestSubtitle")
                                         : QStringLiteral("qaflQuickResultUsername"));
            subtitle->setTextFormat(Qt::PlainText);
            alignWithUi(subtitle);
            Type::apply(subtitle, Type::listSecondary);
            subtitle->setStyleSheet(QStringLiteral("QLabel { color: %1; background: transparent; }")
                                        .arg(hex(selected ? colors.textSelectedSecondary : colors.textSecondary)));
            textLayout->addWidget(subtitle);
        }
        layout->addLayout(textLayout, 1);

        const int indicator = Metrics::s(16);
        const auto addIndicator = [&](const QString& objectName, const QIcon& icon, const QString& name) {
            auto* label = new QLabel(row);
            label->setObjectName(objectName);
            label->setFixedSize(indicator, indicator);
            label->setPixmap(icon.pixmap(QSize(indicator, indicator), devicePixelRatioF()));
            label->setAccessibleName(name);
            label->setToolTip(name);
            layout->addWidget(label, 0, Qt::AlignVCenter);
        };
        if (entry && entry->hasValidTotp()) {
            addIndicator(QStringLiteral("qaflQuickTotpIndicator"), icons()->icon(QStringLiteral("totp")),
                         tr("Has a one-time code"));
        }
        if (entry) {
            const auto* safety = Watchtower::Analysis::cachedReport(entry->database());
            if (safety && safety->affectedEntries.contains(entry->uuid())) {
                addIndicator(QStringLiteral("qaflQuickSafetyIndicator"),
                             icons()->icon(QStringLiteral("shield-alert"), true, QColor(colors.warningIcon)),
                             tr("Needs attention in Safety check"));
            }
        }

        if (best && selected) {
            auto* fillLayout = new QHBoxLayout();
            fillLayout->setContentsMargins(0, 0, 0, 0);
            fillLayout->setSpacing(Metrics::s(Metrics::Space2));
            auto* fillText = new QLabel(tr("Fill"), row);
            fillText->setObjectName(QStringLiteral("qaflQuickFillText"));
            Type::apply(fillText, Type::captionStrong);
            fillText->setStyleSheet(
                QStringLiteral("QLabel { color: %1; background: transparent; }").arg(hex(colors.accentSubtleText)));
            fillLayout->addWidget(fillText);
            fillLayout->addWidget(makeKeycap(tr("Enter"), QStringLiteral("qaflQuickFillKeycap")), 0, Qt::AlignVCenter);
            layout->addLayout(fillLayout, 0);
        }
        return row;
    }

    QWidget* QaflQuickAccess::makeBestCard(const ResultItem& item, int itemIndex, bool selected)
    {
        return makeRow(item, itemIndex, selected, true);
    }

    QWidget* QaflQuickAccess::makeResultRow(const ResultItem& item, int itemIndex, bool selected)
    {
        return makeRow(item, itemIndex, selected, false);
    }

    QPushButton* QaflQuickAccess::makeActionButton(const QString& objectName,
                                                   const QString& text,
                                                   const QString& keycap,
                                                   const std::function<void()>& activate)
    {
        auto* button = new FocusRingButton(QString(), m_resultsHost, false);
        button->setObjectName(objectName);
        button->setProperty("qaflQuickAction", true);
        button->setFixedHeight(Metrics::s(32));
        button->setFocusPolicy(Qt::TabFocus);
        button->setCursor(Qt::PointingHandCursor);
        button->setStyleSheet(actionButtonStyleSheet());
        button->setAccessibleName(text);
        button->installEventFilter(this);

        auto* layout = new QHBoxLayout(button);
        layout->setContentsMargins(Metrics::margins(Metrics::Space2, 0));
        layout->setSpacing(Metrics::s(Metrics::Space2));
        auto* label = new QLabel(text, button);
        label->setObjectName(QStringLiteral("qaflQuickActionLabel"));
        Type::apply(label, Type::captionStrong);
        label->setAttribute(Qt::WA_TransparentForMouseEvents);
        layout->addWidget(label);
        auto* cap = makeKeycap(keycap);
        // Centred at its own height: stretched to the chip's height, the keycap's border ran along the
        // chip's own border and read as a second, broken outline (desktop audit 2026-12, finding 18).
        layout->addWidget(cap, 0, Qt::AlignVCenter);
        layout->addStretch(0);
        // A QPushButton sizes itself from its own (empty) text, not its child layout:
        // take the layout's width once the label and keycap styles are applied.
        label->ensurePolished();
        cap->ensurePolished();
        button->setMinimumWidth(layout->sizeHint().width());

        connect(button, &QPushButton::clicked, this, activate);
        return button;
    }

    QWidget* QaflQuickAccess::makeActionButtons(const ResultItem& item)
    {
        Entry* entry = item.entry.data();
        const auto* attributes = entry ? entry->attributes() : nullptr;
        const bool hasCode = entry && entry->hasValidTotp();
        const bool hasSite = attributes && !attributes->value(EntryAttributes::URLKey).isEmpty();
        // Offer a copy chip only for a field the item has; the password is checked for presence only.
        const bool hasPassword = entry && !entry->password().isEmpty();
        const bool hasUsername = attributes && !attributes->value(EntryAttributes::UserNameKey).isEmpty();
        const int shape = (entry ? 1 : 0) | (hasCode ? 2 : 0) | (hasSite ? 4 : 0)
                          | (layoutDirection() == Qt::RightToLeft ? 8 : 0) | (hasPassword ? 16 : 0)
                          | (hasUsername ? 32 : 0);
        // The chips act on the selected item when pressed, so the same chips serve any item
        // that needs the same set of them.
        if (m_actionBar && m_actionBarShape == shape) {
            m_actionBar->show();
            return m_actionBar;
        }
        if (m_actionBar) {
            m_actionBar->hide();
            m_actionBar->deleteLater();
        }

        auto* host = new QWidget(m_resultsHost);
        m_actionBar = host;
        m_actionBarShape = shape;
        host->setObjectName(QStringLiteral("qaflQuickActions"));
        auto* layout = new QHBoxLayout(host);
        const int indent = s(Metrics::Space3 + 40 + Metrics::Space3);
        if (layoutDirection() == Qt::RightToLeft) {
            layout->setContentsMargins(0, 0, indent, 0);
        } else {
            layout->setContentsMargins(indent, 0, 0, 0);
        }
        layout->setSpacing(Metrics::s(Metrics::Space2));

        if (!entry) {
            return host;
        }

        if (hasPassword) {
            layout->addWidget(makeActionButton(
                QStringLiteral("qaflQuickCopyPasswordButton"), tr("Copy password"), QKeySequence(Qt::CTRL | Qt::Key_C).toString(QKeySequence::NativeText), [this] {
                    copyFromSelected(QStringLiteral("password"));
                }));
        }
        if (hasUsername) {
            layout->addWidget(makeActionButton(
                QStringLiteral("qaflQuickCopyUsernameButton"), tr("Copy username"), QKeySequence(Qt::CTRL | Qt::Key_B).toString(QKeySequence::NativeText), [this] {
                    copyFromSelected(QStringLiteral("username"));
                }));
        }
        if (hasCode) {
            layout->addWidget(makeActionButton(
                QStringLiteral("qaflQuickCopyCodeButton"), tr("Copy code"), QKeySequence(Qt::CTRL | Qt::Key_T).toString(QKeySequence::NativeText), [this] {
                    copyFromSelected(QStringLiteral("totp"));
                }));
        }
        if (hasSite) {
            layout->addWidget(makeActionButton(
                QStringLiteral("qaflQuickOpenSiteButton"), tr("Open site"), QKeySequence(Qt::CTRL | Qt::Key_O).toString(QKeySequence::NativeText), [this] {
                    openSelectedUrl();
                }));
        }
        layout->addStretch(1);
        return host;
    }

    void QaflQuickAccess::clearResultsLayout()
    {
        while (auto* child = m_resultsLayout->takeAt(0)) {
            if (auto* widget = child->widget()) {
                // Hide first so a pending deferred deletion can neither be focused
                // nor picked up by the tab-order/focus scans below.
                widget->hide();
                if (widget != m_actionBar) {
                    widget->deleteLater();
                }
            }
            delete child;
        }
    }

    void QaflQuickAccess::rebuildResults()
    {
        const QString query = m_search->text().trimmed();
        const bool typing = !query.isEmpty();

        // Build the selectable item list first; widget building is skipped when nothing changed.
        QList<ResultItem> items;
        m_bestMode = false;

        if (m_unlockedDatabases.isEmpty()) {
            m_items = items;
            m_selectedIndex = -1;
        } else if (!typing) {
            if (!m_windowMatches.isEmpty()) {
                m_bestMode = true;
                for (const auto& match : m_windowMatches) {
                    if (match.first) {
                        items.append({match.first, match.second});
                        if (items.size() >= 9) {
                            break;
                        }
                    }
                }
            }
            if (items.isEmpty()) {
                // With nothing typed and no match for the window, show the items used most recently.
                std::vector<Entry*> recent;
                recent.reserve(m_index.size());
                for (const auto& indexed : m_index) {
                    if (indexed.entry) {
                        recent.push_back(indexed.entry.data());
                    }
                }
                const auto count = std::min<std::size_t>(recent.size(), 8);
                std::partial_sort(recent.begin(), recent.begin() + count, recent.end(), [](Entry* a, Entry* b) {
                    return a->timeInfo().lastAccessTime() > b->timeInfo().lastAccessTime();
                });
                for (std::size_t i = 0; i < count; ++i) {
                    items.append({recent.at(i), recent.at(i)->effectiveAutoTypeSequence()});
                }
            }
            m_items = items;
        } else {
            const auto terms = parseSearchTerms(query);
            struct Scored
            {
                const IndexedEntry* indexed = nullptr;
                int score = 0;
                int order = 0;
            };
            std::vector<Scored> scored;
            scored.reserve(m_index.size());
            for (int i = 0; i < m_index.size(); ++i) {
                const auto& indexed = m_index.at(i);
                int score = 0;
                bool matches = true;
                for (const auto& term : terms) {
                    int best = -1;
                    const auto fieldScore = [&best](bool hit, int value) {
                        if (hit) {
                            best = qMax(best, value);
                        }
                    };
                    if (term.field == 0 || term.field == 1) {
                        fieldScore(indexed.titleKey.startsWith(term.text), 120);
                        fieldScore(indexed.titleKey.contains(term.text), 100);
                    }
                    if (term.field == 0 || term.field == 2) {
                        fieldScore(indexed.usernameKey.contains(term.text), 60);
                    }
                    if (term.field == 0 || term.field == 3) {
                        fieldScore(indexed.urlKey.contains(term.text), 40);
                    }
                    if (term.field == 0 || term.field == 4) {
                        for (const auto& tag : indexed.tagKeys) {
                            fieldScore(tag.contains(term.text), 30);
                        }
                    }
                    if (best < 0) {
                        matches = false;
                        break;
                    }
                    score += best;
                }
                if (matches) {
                    scored.push_back({&indexed, score, i});
                }
            }
            std::stable_sort(scored.begin(), scored.end(), [](const Scored& a, const Scored& b) {
                return a.score != b.score ? a.score > b.score : a.order < b.order;
            });
            const auto windowSequence = [this](Entry* entry) {
                for (const auto& match : m_windowMatches) {
                    if (match.first == entry) {
                        return match.second;
                    }
                }
                return entry ? entry->effectiveAutoTypeSequence() : QString();
            };
            for (const auto& entry : scored) {
                if (entry.indexed && entry.indexed->entry) {
                    items.append({entry.indexed->entry, windowSequence(entry.indexed->entry.data())});
                    if (items.size() >= 8) {
                        break;
                    }
                }
            }
            m_items = items;
        }

        if (!m_items.isEmpty()) {
            m_selectedIndex = qBound(0, m_selectedIndex, m_items.size() - 1);
        }

        // Skip rebuilding identical content on every keystroke (keeps 10k-item typing fast).
        QString builtKey = query;
        builtKey += QLatin1Char('|');
        builtKey += QString::number(m_selectedIndex);
        builtKey += QLatin1Char('|');
        for (const auto& item : m_items) {
            builtKey += item.entry ? item.entry->uuid().toString(QUuid::WithoutBraces) : QStringLiteral("-");
            builtKey += QLatin1Char(',');
        }
        if (builtKey == m_resultsHost->property("qaflBuiltKey").toString() && m_resultsLayout->count() > 0) {
            return;
        }
        m_resultsHost->setProperty("qaflBuiltKey", builtKey);

        const bool hadFocusInActions = focusWidget() && focusWidget()->property("qaflQuickAction").toBool();
        const int focusedActionIndex =
            hadFocusInActions ? findChildren<QPushButton*>().indexOf(qobject_cast<QPushButton*>(focusWidget())) : -1;

        clearResultsLayout();

        if (m_unlockedDatabases.isEmpty()) {
            auto* label = new QLabel(tr("Unlock a vault to search"), m_resultsHost);
            label->setObjectName(QStringLiteral("qaflQuickUnlockLabel"));
            Type::apply(label, Type::body);
            const auto colors = current();
            label->setStyleSheet(QStringLiteral("QLabel { color: %1; }").arg(hex(colors.textSecondary)));
            m_resultsLayout->addWidget(label);

            auto* unlock = new FocusRingButton(tr("Unlock"), m_resultsHost, true);
            unlock->setObjectName(QStringLiteral("qaflQuickUnlockButton"));
            unlock->setStyleSheet(primaryButtonStyleSheet());
            unlock->setFixedHeight(Metrics::s(32));
            connect(unlock, &QPushButton::clicked, this, [this] {
                auto* locked = firstLockedWidget();
                hidePanel();
                if (m_window) {
                    m_window->bringToFront();
                }
                if (locked && m_tabs) {
                    const int index = m_tabs->indexOf(locked);
                    if (index >= 0) {
                        m_tabs->setCurrentIndex(index);
                    }
                    auto* page = locked->currentWidget();
                    if (page) {
                        if (auto* field = page->findChild<PasswordWidget*>(QStringLiteral("editPassword"))) {
                            field->setFocus(Qt::OtherFocusReason);
                        } else if (auto* button = page->findChild<QWidget*>(QStringLiteral("quickUnlockButton"))) {
                            button->setFocus(Qt::OtherFocusReason);
                        }
                    }
                }
            });
            auto* buttonRow = new QWidget(m_resultsHost);
            auto* buttonLayout = new QHBoxLayout(buttonRow);
            buttonLayout->setContentsMargins(0, 0, 0, 0);
            buttonLayout->addWidget(unlock, 0);
            buttonLayout->addStretch(1);
            m_resultsLayout->addWidget(buttonRow);
            m_resultsLayout->addStretch(1);
        } else if (typing && m_items.isEmpty()) {
            auto* label = new QLabel(tr("No items match \"%1\"").arg(query), m_resultsHost);
            label->setObjectName(QStringLiteral("qaflQuickNoResults"));
            Type::apply(label, Type::body);
            const auto colors = current();
            label->setStyleSheet(QStringLiteral("QLabel { color: %1; }").arg(hex(colors.textSecondary)));
            m_resultsLayout->addWidget(label);

            auto* create = new FocusRingButton(tr("Create item"), m_resultsHost, true);
            create->setObjectName(QStringLiteral("qaflQuickCreateButton"));
            create->setStyleSheet(secondaryButtonStyleSheet());
            create->setFixedHeight(Metrics::s(32));
            connect(create, &QPushButton::clicked, this, [this, query] {
                auto* target = firstUnlockedWidget();
                hidePanel();
                if (!target || !m_window) {
                    return;
                }
                m_window->bringToFront();
                if (m_tabs) {
                    const int index = m_tabs->indexOf(target);
                    if (index >= 0) {
                        m_tabs->setCurrentIndex(index);
                    }
                }
                if (auto* action = m_window->findChild<QAction*>(QStringLiteral("actionEntryNew"))) {
                    action->trigger();
                } else {
                    target->createEntry();
                }
                if (target->isEntryEditActive()) {
                    auto* titleEdit = target->findChild<QLineEdit*>(QStringLiteral("qaflEditTitle"));
                    if (!titleEdit) {
                        titleEdit = target->currentWidget()
                                        ? target->currentWidget()->findChild<QLineEdit*>(QStringLiteral("titleEdit"))
                                        : nullptr;
                    }
                    if (titleEdit) {
                        const QSignalBlocker blocker(titleEdit);
                        titleEdit->setText(query);
                        titleEdit->setCursorPosition(query.size());
                    }
                }
            });
            auto* buttonRow = new QWidget(m_resultsHost);
            auto* buttonLayout = new QHBoxLayout(buttonRow);
            buttonLayout->setContentsMargins(0, 0, 0, 0);
            buttonLayout->addWidget(create, 0);
            buttonLayout->addStretch(1);
            m_resultsLayout->addWidget(buttonRow);
            m_resultsLayout->addStretch(1);
        } else {
            int firstOther = 0;
            if (m_bestMode && !m_items.isEmpty()) {
                m_resultsLayout->addWidget(
                    makeSectionLabel(tr("Best match \u00b7 for %1").arg(elideTo40(m_windowTitle))));
                const bool bestSelected = m_selectedIndex == 0;
                m_resultsLayout->addWidget(makeBestCard(m_items.at(0), 0, bestSelected));
                if (bestSelected) {
                    m_resultsLayout->addWidget(makeActionButtons(m_items.at(0)));
                }
                firstOther = 1;
            }

            const int otherCount = m_items.size() - firstOther;
            if (otherCount > 0) {
                if (!typing && m_bestMode) {
                    m_resultsLayout->addWidget(makeSectionLabel(tr("Other items")));
                } else if (typing) {
                    m_resultsLayout->addWidget(makeSectionLabel(tr("Results")));
                } else {
                    m_resultsLayout->addWidget(makeSectionLabel(tr("Recently used")));
                }
                for (int i = firstOther; i < m_items.size(); ++i) {
                    const bool selected = i == m_selectedIndex;
                    m_resultsLayout->addWidget(makeResultRow(m_items.at(i), i, selected));
                    if (selected) {
                        m_resultsLayout->addWidget(makeActionButtons(m_items.at(i)));
                    }
                }
            } else if (!typing && !m_bestMode && m_items.isEmpty()) {
                auto* label = new QLabel(tr("No items yet"), m_resultsHost);
                label->setObjectName(QStringLiteral("qaflQuickEmptyVault"));
                Type::apply(label, Type::body);
                const auto colors = current();
                label->setStyleSheet(QStringLiteral("QLabel { color: %1; }").arg(hex(colors.textSecondary)));
                m_resultsLayout->addWidget(label);
            }
            m_resultsLayout->addStretch(1);
        }

        // Tab order: search field first, then the visible action buttons in order.
        // Use isHidden() rather than isVisible(): on the first show this rebuild runs
        // before the panel itself is shown, when every child reports not-visible.
        QWidget* previous = m_search;
        for (auto* button : findChildren<QPushButton*>()) {
            if (button->property("qaflQuickAction").toBool() && !button->isHidden()) {
                QWidget::setTabOrder(previous, button);
                previous = button;
            }
        }

        updateGeometryForScreen();

        if (hadFocusInActions && focusedActionIndex >= 0) {
            const auto buttons = findChildren<QPushButton*>();
            int seen = -1;
            for (auto* button : buttons) {
                if (!button->property("qaflQuickAction").toBool() || !button->isVisible()) {
                    continue;
                }
                if (++seen == focusedActionIndex) {
                    button->setFocus(Qt::OtherFocusReason);
                    break;
                }
            }
        }
    }

    void QaflQuickAccess::updateGeometryForScreen()
    {
        const auto* screen = QApplication::screenAt(QCursor::pos());
        if (!screen) {
            screen = QApplication::primaryScreen();
        }
        if (!screen) {
            return;
        }
        const QRect available = screen->availableGeometry();
        const int shadowX = s(24);
        const int shadowTop = s(12);
        const int shadowBottom = s(30);
        // Round 2 #12: at 150% on a small screen the panel must stay on screen. Clamp the width,
        // keep at least three result rows by giving up the footer and the 60% cap first, and pull
        // the panel up when it would run past the bottom edge.
        const int edge = s(8);
        const int cardWidth = qMax(qMin(s(360), available.width()),
                                   qMin(s(680), available.width() - shadowX * 2 - edge * 2));
        const int screenRoom = qMax(s(120), available.height() - shadowTop - shadowBottom - edge * 2);
        int maxCardHeight = qMin(screenRoom, qMax(s(120), qRound(available.height() * 0.6)));

        if (m_card->layout()) {
            m_card->layout()->activate();
        }
        m_resultsLayout->activate();
        const int idealResultsHeight = m_resultsLayout->sizeHint().height();
        const int minimumRows = qMin(idealResultsHeight, Metrics::listRowHeight() * 3 + s(28));
        const int searchChrome = s(68) + 1 + 1;
        bool showFooter = true;
        int chromeHeight = searchChrome + m_footer->sizeHint().height();
        if (maxCardHeight - chromeHeight < minimumRows) {
            maxCardHeight = screenRoom;
        }
        if (maxCardHeight - chromeHeight < minimumRows) {
            showFooter = false;
            chromeHeight = searchChrome;
        }
        m_footer->setVisible(showFooter);
        const int shownResultsHeight = qMin(idealResultsHeight, qMax(0, maxCardHeight - chromeHeight));
        const int cardHeight = chromeHeight + shownResultsHeight;

        m_resultsHost->setFixedWidth(cardWidth);
        m_resultsHost->setMinimumHeight(idealResultsHeight);
        m_scroll->setFixedHeight(shownResultsHeight);
        m_card->resize(cardWidth, cardHeight);
        m_card->move(shadowX, shadowTop);

        const int panelWidth = cardWidth + shadowX * 2;
        const int panelHeight = cardHeight + shadowTop + shadowBottom;
        const int x = available.left() + qMax(0, (available.width() - panelWidth) / 2);
        int y = available.top() + qRound(available.height() * 0.22) - shadowTop;
        y = qMax(available.top() - shadowTop, qMin(y, available.bottom() + 1 + shadowBottom - panelHeight));
        setGeometry(x, y, panelWidth, panelHeight);
        update();
    }

    void QaflQuickAccess::showForActiveWindow()
    {
        QString title;
        WId window = 0;
        if (autoType() && autoType()->platform()) {
            window = autoType()->platform()->activeWindow();
            title = autoType()->platform()->activeWindowTitle();
        }
        showForWindowTitle(title, window);
    }

    void QaflQuickAccess::showForWindowTitle(const QString& windowTitle, WId window)
    {
        m_windowTitle = windowTitle;
        m_windowId = window;
        if (auto* active = QApplication::activeWindow(); active && active != this) {
            m_previousWindow = active;
        }

        // Focus returns to the captured window on close/Fill; remember the pre-panel widget.
        if (auto* focused = QApplication::focusWidget()) {
            if (focused->window() && focused->window() != this) {
                m_previousWindow = focused->window();
                m_previousFocusWidget = focused;
            }
        }

        collectUnlocked();
        m_windowMatches.clear();
        if (!m_unlockedDatabases.isEmpty() && autoType()) {
            m_windowMatches = autoType()->matchesForWindowTitle(m_unlockedDatabases, m_windowTitle);
        }
        rebuildIndex();

        {
            const QSignalBlocker blocker(m_search);
            m_search->clear();
        }
        m_toastTimer.stop();
        m_toast->hide();
        m_footerContent->show();
        m_footerShortcut->show();
        m_resultsHost->setProperty("qaflBuiltKey", QString());
        m_selectedIndex = 0;
        m_showing = true;
        m_seenActive = false;
        m_pendingActivation = true;
        m_showTimer.start();
        ++m_activationGeneration; // invalidate any pending deferred-deactivation check

        if (layoutDirection() != (m_window ? m_window->layoutDirection() : QApplication::layoutDirection())) {
            setLayoutDirection(m_window ? m_window->layoutDirection() : QApplication::layoutDirection());
        }
        {
            const QString shortcutText =
                tr("Open anywhere with %1").arg(config()->get(Config::QuickAccess_Shortcut).toString());
            if (m_footerShortcut->text() != shortcutText) {
                m_footerShortcut->setText(shortcutText);
            }
        }
        applyStaticStyles();
        rebuildResults();
        updateGeometryForScreen();

        show();
        activateWindow();
        if (isActiveWindow()) {
            m_seenActive = true;
        }
        m_search->setFocus(Qt::PopupFocusReason);
        updateGeometryForScreen();
    }

    void QaflQuickAccess::showEvent(QShowEvent* event)
    {
        QWidget::showEvent(event);
        updateGeometryForScreen();
        if (m_showing) {
            // Activation requested before the window was exposed can be lost on
            // some platforms; re-issue it (and the search focus) once visible.
            activateWindow();
            if (isActiveWindow()) {
                m_seenActive = true;
            }
            m_search->setFocus(Qt::PopupFocusReason);
        }
    }

    void QaflQuickAccess::changeEvent(QEvent* event)
    {
        QWidget::changeEvent(event);
        if (event->type() != QEvent::ActivationChange) {
            return;
        }
        ++m_activationGeneration;
        if (isActiveWindow()) {
            m_seenActive = true;
            m_pendingActivation = false;
            return;
        }
        // Ignore the transient deactivation during show(), before activation settles
        // (asynchronous on some platforms); only a deactivation after the panel has
        // actually been active counts as losing focus. Defer the decision one event
        // loop turn so queued activation changes from window setup can settle first.
        if (!m_seenActive || !m_showing || !isVisible() || QApplication::activeWindow() == this
            || QGuiApplication::focusWindow() == windowHandle()) {
            return;
        }
        const int generation = m_activationGeneration;
        QTimer::singleShot(0, this, [this, generation] {
            // The short settle window right after show() must not close a freshly
            // opened panel: queued activations from the previous close's focus
            // restore can still be delivered during it.
            if (m_showTimer.elapsed() < 150) {
                return;
            }
            // A main-window activation landing on exactly the widget the previous
            // close restored focus to is that restore's queued activation arriving
            // late, not the user switching away: re-assert the panel instead.
            if (m_window && QApplication::activeWindow() == m_window.data() && m_previousFocusWidget
                && QApplication::focusWidget() == m_previousFocusWidget) {
                activateWindow();
                m_search->setFocus(Qt::PopupFocusReason);
                return;
            }
            if (generation == m_activationGeneration && m_seenActive && m_showing && isVisible() && !isActiveWindow()
                && QApplication::activeWindow() != this && QGuiApplication::focusWindow() != windowHandle()) {
                hideAndRestoreFocus();
            }
        });
    }

    void QaflQuickAccess::restoreCapturedWindow()
    {
        if (m_windowId != 0 && autoType() && autoType()->platform()) {
            autoType()->platform()->raiseWindow(m_windowId);
            return;
        }
        if (!m_previousWindow) {
            return;
        }
        if (m_previousWindow == m_window) {
            // The main window was active before the panel. Activating it synchronously
            // re-enters through QApplication::applicationActivated -> bringToFront ->
            // activateWindow, so hand focus back to the previous widget instead.
            if (m_previousFocusWidget && m_previousFocusWidget->window() == m_window) {
                m_previousFocusWidget->setFocus(Qt::OtherFocusReason);
                return;
            }
            QPointer<MainWindow> window = m_window;
            QTimer::singleShot(0, this, [window] {
                if (window) {
                    window->activateWindow();
                }
            });
            return;
        }
        // Defer: activating another window from inside key-event dispatch (or a
        // activation-change handler) can re-enter activation handling synchronously.
        QPointer<QWidget> previous = m_previousWindow;
        QTimer::singleShot(0, this, [previous] {
            if (previous) {
                previous->activateWindow();
            }
        });
    }

    void QaflQuickAccess::hideAndRestoreFocus()
    {
        if (!isVisible()) {
            return;
        }
        m_showing = false;
        ++m_activationGeneration;
        m_toastTimer.stop();
        hide();
        restoreCapturedWindow();
    }

    void QaflQuickAccess::hidePanel()
    {
        hideAndRestoreFocus();
    }

    void QaflQuickAccess::moveSelection(int offset)
    {
        if (m_items.isEmpty()) {
            return;
        }
        const bool focusInActions = focusWidget() && focusWidget()->property("qaflQuickAction").toBool();
        const int next = qBound(0, m_selectedIndex + offset, m_items.size() - 1);
        if (next == m_selectedIndex) {
            return;
        }
        m_selectedIndex = next;
        rebuildResults();
        if (focusInActions) {
            for (auto* button : findChildren<QPushButton*>()) {
                if (button->property("qaflQuickAction").toBool() && button->isVisible()) {
                    button->setFocus(Qt::OtherFocusReason);
                    break;
                }
            }
        }
    }

    void QaflQuickAccess::fillSelected()
    {
        Entry* entry = selectedEntry();
        if (!entry || m_selectedIndex < 0 || m_selectedIndex >= m_items.size()) {
            return;
        }
        const QString sequence = m_items.at(m_selectedIndex).sequence;
        m_showing = false;
        m_toastTimer.stop();
        hide();
        restoreCapturedWindow();
        // Same execution entry point DatabaseWidget uses for a chosen sequence; the panel
        // is hidden and the captured window focused first, exactly as after dialog accept
        // (where the match is delivered over a queued connection). Deferring also keeps
        // the typing delays out of the key-event dispatch that triggered Fill.
        const QPointer<Entry> entryGuard(entry);
        QTimer::singleShot(0, this, [entryGuard, sequence] {
            if (entryGuard && autoType()) {
                autoType()->performAutoTypeWithSequence(entryGuard.data(), sequence);
            }
        });
    }

    void QaflQuickAccess::copyFromSelected(const QString& kind)
    {
        Entry* entry = selectedEntry();
        if (!entry) {
            return;
        }
        QString value;
        if (kind == QStringLiteral("password")) {
            value = entry->resolveMultiplePlaceholders(entry->password());
        } else if (kind == QStringLiteral("username")) {
            value = entry->resolveMultiplePlaceholders(entry->username());
        } else if (kind == QStringLiteral("totp")) {
            if (!entry->hasValidTotp()) {
                return;
            }
            value = entry->totp();
        }
        if (value.isEmpty()) {
            return;
        }
        clipboard()->setText(value);
        showCopiedToast(kind == QStringLiteral("password")   ? Motion::CopiedField::Password
                        : kind == QStringLiteral("username") ? Motion::CopiedField::Username
                                                             : Motion::CopiedField::OneTimeCode);
    }

    void QaflQuickAccess::openSelectedUrl()
    {
        Entry* entry = selectedEntry();
        if (!entry) {
            return;
        }
        const QString raw = entry->resolveMultiplePlaceholders(entry->url());
        if (raw.isEmpty()) {
            return;
        }
        // A command or another vault: the vault view asks first and opens it, as everywhere else.
        if (raw.startsWith(QLatin1String("cmd://")) || raw.startsWith(QLatin1String("kdbx://"))) {
            for (auto* widget : m_window ? m_window->getOpenDatabases() : QList<DatabaseWidget*>()) {
                if (widget && widget->database().data() == entry->database()) {
                    const QPointer<DatabaseWidget> owner(widget);
                    const QPointer<Entry> entryGuard(entry);
                    hidePanel();
                    QTimer::singleShot(0, this, [owner, entryGuard] {
                        if (owner && entryGuard && !owner->isLocked()) {
                            owner->openUrlForEntry(entryGuard.data());
                        }
                    });
                    break;
                }
            }
            return;
        }
        QUrl url(raw);
        // "nas.local:5001" has a port, but parses as a scheme.
        static const QRegularExpression hostAndPort(QStringLiteral(R"(^[^/:]+:\d{1,5}(?:[/?#]|$))"));
        if (url.scheme().isEmpty() || hostAndPort.match(raw).hasMatch()) {
            url = QUrl(QStringLiteral("https://") + raw);
        }
        hidePanel();
        // Launch after this key event has been dispatched and focus restored.
        QTimer::singleShot(0, this, [url] { QDesktopServices::openUrl(url); });
    }

    void QaflQuickAccess::showCopiedToast(Motion::CopiedField field)
    {
        m_toast->setText(Motion::copiedText(field));
        // The footer can be dropped on a small screen at 150%; the copy feedback still shows.
        m_footer->show();
        m_footerContent->hide();
        m_footerShortcut->hide();
        m_toast->show();
        m_toastTimer.start(1000);
    }

    bool QaflQuickAccess::eventFilter(QObject* watched, QEvent* event)
    {
        if (!isVisible() || !m_showing) {
            return false;
        }
        auto* watchedWidget = qobject_cast<QWidget*>(watched);
        const bool ours = watchedWidget && (watchedWidget == this || isAncestorOf(watchedWidget));
        if (!ours) {
            // Clicks/dblclicks on result rows arrive on the row widgets themselves.
            if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonDblClick) {
                auto* mouse = static_cast<QMouseEvent*>(event);
                if (mouse->button() == Qt::LeftButton && watchedWidget) {
                    for (QWidget* widget = watchedWidget; widget; widget = widget->parentWidget()) {
                        const int index = widget->property("qaflQuickIndex").toInt();
                        const bool hasIndex = widget->property("qaflQuickIndex").isValid();
                        if (hasIndex && index >= 0 && index < m_items.size()) {
                            m_selectedIndex = index;
                            m_resultsHost->setProperty("qaflBuiltKey", QString());
                            if (event->type() == QEvent::MouseButtonDblClick) {
                                fillSelected();
                            } else {
                                rebuildResults();
                                m_search->setFocus(Qt::OtherFocusReason);
                            }
                            return true;
                        }
                        if (widget == m_resultsHost) {
                            break;
                        }
                    }
                }
            }
            return false;
        }

        if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonDblClick) {
            auto* mouse = static_cast<QMouseEvent*>(event);
            if (mouse->button() == Qt::LeftButton && watchedWidget) {
                for (QWidget* widget = watchedWidget; widget; widget = widget->parentWidget()) {
                    if (!widget->property("qaflQuickIndex").isValid()) {
                        if (widget == m_resultsHost) {
                            break;
                        }
                        continue;
                    }
                    const int index = widget->property("qaflQuickIndex").toInt();
                    if (index < 0 || index >= m_items.size()) {
                        break;
                    }
                    m_selectedIndex = index;
                    m_resultsHost->setProperty("qaflBuiltKey", QString());
                    if (event->type() == QEvent::MouseButtonDblClick) {
                        fillSelected();
                    } else {
                        rebuildResults();
                        m_search->setFocus(Qt::OtherFocusReason);
                    }
                    return true;
                }
            }
            return false;
        }

        if (event->type() != QEvent::KeyPress && event->type() != QEvent::ShortcutOverride) {
            return false;
        }
        auto* keyEvent = static_cast<QKeyEvent*>(event);
        const int key = keyEvent->key();
        const auto modifiers = keyEvent->modifiers() & ~Qt::KeypadModifier;
        const bool actionFocused = focusWidget() && focusWidget()->property("qaflQuickAction").toBool();

        // ShortcutOverride must be accepted (not just consumed) or QShortcutMap still
        // dispatches the key to window actions (e.g. Ctrl+O -> Open Database dialog).
        // The action itself runs only on the following KeyPress.
        const bool overrideOnly = event->type() == QEvent::ShortcutOverride;
        const bool repeat = keyEvent->isAutoRepeat();

        if (modifiers == Qt::ControlModifier) {
            switch (key) {
            case Qt::Key_C:
                if (!overrideOnly && !repeat) {
                    copyFromSelected(QStringLiteral("password"));
                }
                event->accept();
                return true;
            case Qt::Key_B:
                if (!overrideOnly && !repeat) {
                    copyFromSelected(QStringLiteral("username"));
                }
                event->accept();
                return true;
            case Qt::Key_T:
                if (!overrideOnly && !repeat) {
                    copyFromSelected(QStringLiteral("totp"));
                }
                event->accept();
                return true;
            case Qt::Key_O:
                if (!overrideOnly && !repeat) {
                    openSelectedUrl();
                }
                event->accept();
                return true;
            default:
                break;
            }
        }

        if (key == Qt::Key_Escape && modifiers == Qt::NoModifier) {
            if (!overrideOnly) {
                hideAndRestoreFocus();
            }
            event->accept();
            return true;
        }
        if ((key == Qt::Key_Left || key == Qt::Key_Right) && actionFocused) {
            if (!overrideOnly) {
                const bool rtl = layoutDirection() == Qt::RightToLeft;
                int delta = (key == Qt::Key_Right) != rtl ? 1 : -1;
                QList<QPushButton*> buttons;
                for (auto* button : findChildren<QPushButton*>()) {
                    if (button->property("qaflQuickAction").toBool() && button->isVisible()) {
                        buttons.append(button);
                    }
                }
                const int current = buttons.indexOf(qobject_cast<QPushButton*>(focusWidget()));
                if (current >= 0 && !buttons.isEmpty()) {
                    const int next = qBound(0, current + delta, buttons.size() - 1);
                    buttons.at(next)->setFocus(Qt::OtherFocusReason);
                }
            }
            event->accept();
            return true;
        }
        if (key == Qt::Key_Up && modifiers == Qt::NoModifier) {
            if (!overrideOnly) {
                moveSelection(-1);
            }
            event->accept();
            return true;
        }
        if (key == Qt::Key_Down && modifiers == Qt::NoModifier) {
            if (!overrideOnly) {
                moveSelection(1);
            }
            event->accept();
            return true;
        }
        if ((key == Qt::Key_Return || key == Qt::Key_Enter) && modifiers == Qt::NoModifier && !actionFocused) {
            if (!overrideOnly) {
                fillSelected();
            }
            event->accept();
            return true;
        }
        return false;
    }
} // namespace Qafl
