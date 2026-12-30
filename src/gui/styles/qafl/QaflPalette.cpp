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

#include "gui/styles/qafl/QaflPalette.h"

#include "core/Config.h"
#include "gui/Application.h"
#include "gui/osutils/OSUtils.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/styles/StateColorPalette.h"
#include "gui/styles/base/BaseStyle.h"
#include "gui/styles/qafl/QaflIcons.h"
#include "gui/styles/qafl/QaflMenus.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflPainter.h"

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QColor>
#include <QComboBox>
#include <QDialog>
#include <QEvent>
#include <QHash>
#include <QLineEdit>
#include <QPointer>
#include <QRegularExpression>
#include <QScopedValueRollback>
#include <QScrollBar>
#include <QStandardPaths>
#include <QStyleHints>
#include <QTabBar>
#include <QFile>
#include <QFrame>
#include <QPainter>
#include <QPixmap>
#include <QToolButton>
#include <QMainWindow>
#include <QMenuBar>
#include <QSet>
#include <QToolBar>
#include <QWidget>

#include <initializer_list>
#include <utility>

#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
#include <QAccessibilityHints>
#endif
#ifdef Q_OS_WIN
#include <QAbstractNativeEventFilter>
#include <QMetaObject>
#include <qt_windows.h>
#endif

static void initThemeResources()
{
    Q_INIT_RESOURCE(styles);
}

namespace Qafl
{
    namespace
    {
        QString hex(QRgb c)
        {
            return QColor(c).name(QColor::HexRgb).toUpper();
        }
    } // namespace

    namespace
    {
        bool g_active = false;
        bool g_dark = false;
        bool g_highContrast = false;
        std::optional<bool> g_testSystemHighContrast;
        std::optional<bool> g_testSystemDark;
        auto g_neutrals = Settings::Neutrals::Warm;
        auto g_accent = Settings::Accent::Teal;
        int g_applyingTheme = 0;
        bool g_deliveringTheme = false;
        bool g_publishedActive = false;
        bool g_pendingIcons = false;
        quint64 g_themeGeneration = 0;
        QList<QPointer<QWidget>> g_pausedWindows;

        void repolishWidgetForTheme(QWidget* widget)
        {
            if (!widget || !widget->style()) {
                return;
            }
            widget->setProperty("qaflPalGen", g_themeGeneration);
            Qafl::repolish(widget);
        }

        // Only these widgets need an explicit repolish on a theme change. Everything else
        // repaints correctly from the palette change alone: custom painters read the current
        // tokens at paint time, and ThemeRefresh callbacks re-apply baked-color stylesheets.
        // Repolishing every visible widget used to dominate the theme-switch time.
        // Object names that the application stylesheet styles with an ID selector ("#name").
        // Qt resolves palette(...) in those rules once, at polish time, and paints plain widgets
        // (the list header, for one) straight from its rule cache, so they need a repolish too.
        const QSet<QString>& styledObjectNames()
        {
            static QString sheet;
            static QSet<QString> names;
            if (qApp && qApp->styleSheet() != sheet) {
                sheet = qApp->styleSheet();
                names.clear();
                static const QRegularExpression id(QStringLiteral(R"(#([A-Za-z_][A-Za-z0-9_-]*))"));
                auto it = id.globalMatch(sheet);
                while (it.hasNext()) {
                    names.insert(it.next().captured(1));
                }
            }
            return names;
        }

        bool needsThemeRepolish(const QWidget* widget)
        {
            if (widget->isWindow() || !widget->styleSheet().isEmpty()) {
                return true;
            }
            if (const auto name = widget->objectName(); !name.isEmpty() && styledObjectNames().contains(name)) {
                return true;
            }
            for (const auto& name : widget->dynamicPropertyNames()) {
                if (name != "qaflPalGen" && name.startsWith("qafl")) {
                    return true;
                }
            }
            return false;
        }

        class LazyThemeRepolish final : public QObject
        {
        public:
            explicit LazyThemeRepolish(QObject* parent)
                : QObject(parent)
            {
                qApp->installEventFilter(this);
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (event->type() == QEvent::Show && isActive() && g_themeGeneration > 0 && watched->isWidgetType()) {
                    auto* widget = static_cast<QWidget*>(watched);
                    const QVariant gen = widget->property("qaflPalGen");
                    if (!gen.isValid() || gen.toULongLong() != g_themeGeneration) {
                        repolishWidgetForTheme(widget);
                    }
                }
                return false;
            }
        };

        void ensureLazyRepolish()
        {
            [[maybe_unused]] static const bool installed = [] {
                new LazyThemeRepolish(qApp);
                return true;
            }();
        }

        class ThemeRefresh final : public QObject
        {
        public:
            explicit ThemeRefresh(QWidget* widget)
                : QObject(widget)
            {
                setObjectName(QStringLiteral("qaflThemeRefresh"));
                widget->installEventFilter(this);
                const auto applied = [this] {
                    if (!g_deliveringTheme || m_generation != g_themeGeneration) {
                        m_generation = g_themeGeneration;
                        refresh();
                    }
                };
                connect(&Settings::changes(), &Settings::Changes::themeChanged, this, applied);
                connect(&Settings::changes(), &Settings::Changes::themeActiveChanged, this, applied);
            }

            QList<std::function<void()>> callbacks;

        protected:
            bool eventFilter(QObject*, QEvent* event) override
            {
                switch (event->type()) {
                case QEvent::Show:
                    // A refresh deferred while the widget was hidden runs now, before the
                    // first paint after the show, so the widget still paints in the new theme.
                    if (m_deferred) {
                        refresh();
                    }
                    break;
                case QEvent::StyleChange:
                case QEvent::ThemeChange:
                case QEvent::PaletteChange:
                case QEvent::ApplicationPaletteChange:
                    if (!g_applyingTheme && !g_deliveringTheme && !m_refreshing && !m_eventPending) {
                        // A standalone Qt change can deliver several events as it repolishes the widget.
                        m_eventPending = true;
                        QMetaObject::invokeMethod(this, [this] {
                            if (m_eventPending && !g_applyingTheme && !g_deliveringTheme) {
                                refresh();
                            }
                        }, Qt::QueuedConnection);
                    }
                    break;
                default:
                    break;
                }
                return false;
            }

        private:
            void refresh()
            {
                m_eventPending = false;
                if (m_refreshing) {
                    return;
                }
                // Hidden widgets (closed dialogs, inactive stacked pages, unused message
                // banners) do not need a refresh now: defer it to the Show event, which is
                // delivered before the first paint. This keeps theme switches from paying
                // for off-screen stylesheet rebuilds they would only repeat when shown.
                if (auto* host = qobject_cast<QWidget*>(parent())) {
                    if (!host->isVisible()) {
                        m_deferred = true;
                        return;
                    }
                }
                m_deferred = false;
                const QScopedValueRollback guard(m_refreshing, true);
                const auto currentCallbacks = callbacks;
                for (const auto& callback : currentCallbacks) {
                    callback();
                }
            }

            quint64 m_generation = 0;
            bool m_refreshing = false;
            bool m_eventPending = false;
            bool m_deferred = false;
        };

        QString readStyleSheet(const QString& resource)
        {
            QFile file(resource);
            if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
                qWarning("Failed to load stylesheet %s", qPrintable(resource));
                return {};
            }
            return QString::fromUtf8(file.readAll());
        }

        QString resolvedAppStyleSheet(bool)
        {
            const int key = (isHighContrast() ? 100000 : 0) + qRound(Metrics::zoomFactor() * 100.0);
            static QHash<int, QString> cache;
            const auto cached = cache.constFind(key);
            if (cached != cache.constEnd()) {
                return cached.value();
            }
            static const bool initialized = [] {
                initThemeResources();
                return true;
            }();
            Q_UNUSED(initialized);
            static const auto base = readStyleSheet(QStringLiteral(":/styles/base/basestyle.qss"));
            const auto sheet = adjustAppStyleSheet(base)
                               + QStringLiteral("\nQGroupBox { background-color: palette(light); }\n")
                               + styleSheet(false);
            cache.insert(key, sheet);
            return sheet;
        }

        class LiveStyle;
        QPointer<LiveStyle> g_liveStyle;

        class LiveStyle final : public BaseStyle
        {
        public:
            ~LiveStyle() override
            {
                if (g_liveStyle == this) {
                    g_liveStyle = nullptr;
                }
            }

            void syncPlatform()
            {
#ifdef Q_OS_MACOS
                m_drawNativeMacOsToolBar = isDark() == osUtils->isDarkMode();
#endif
            }

            QPalette standardPalette() const override
            {
                auto palette = BaseStyle::standardPalette();
                fillPalette(palette, isDark());
                return palette;
            }

            // Every label with more than one line comes through here.
            void drawItemText(QPainter* painter,
                              const QRect& rect,
                              int alignment,
                              const QPalette& palette,
                              bool enabled,
                              const QString& text,
                              QPalette::ColorRole role) const override
            {
                if (!(alignment & Qt::TextWordWrap) || role == QPalette::NoRole || !text.isRightToLeft()) {
                    BaseStyle::drawItemText(painter, rect, alignment, palette, enabled, text, role);
                    return;
                }
                const auto pen = painter->pen();
                painter->setPen(QPen(palette.brush(role), pen.widthF()));
                Painter::drawWrapped(painter, rect, alignment, text);
                painter->setPen(pen);
            }

            // The field of a list that can be typed in leaves room for the whole ring around the two.
            QRect subControlRect(ComplexControl control,
                                 const QStyleOptionComplex* option,
                                 SubControl part,
                                 const QWidget* widget) const override
            {
                const auto rect = BaseStyle::subControlRect(control, option, part, widget);
                const auto* list = control == CC_ComboBox && part == SC_ComboBoxEditField
                                       ? qstyleoption_cast<const QStyleOptionComboBox*>(option)
                                       : nullptr;
                const int ring = focusRingWidth() - 1;
                return list && list->editable ? rect.adjusted(ring, ring, -ring, -ring) : rect;
            }

            void polish(QWidget* widget) override
            {
                // Stamp the generation this widget was polished with, so LazyThemeRepolish does
                // not repolish (unpolish+polish) every newly created widget again on first show.
                // Widgets repolished by a theme switch already carry the next generation (set by
                // applyApplicationStyle before repolishing), which this leaves untouched.
                if (widget && !widget->property("qaflPalGen").isValid()) {
                    widget->setProperty("qaflPalGen", g_themeGeneration);
                }
                polishWidget(widget, isDark());
                BaseStyle::polish(widget);
            }

            void polish(QApplication* app) override
            {
                if (!app) {
                    return;
                }
                const auto sheet = resolvedAppStyleSheet(isDark());
                if (app->styleSheet() != sheet) {
                    app->setStyleSheet(sheet);
                }
                QCommonStyle::polish(app);
            }
        };

        bool systemHighContrast()
        {
            if (g_testSystemHighContrast.has_value()) {
                return *g_testSystemHighContrast;
            }
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
            if (QGuiApplication::styleHints()->accessibility()->contrastPreference()
                == Qt::ContrastPreference::HighContrast) {
                return true;
            }
#endif
#ifdef Q_OS_WIN
            return winUtils()->isHighContrastMode();
#else
            return false;
#endif
        }

        bool systemDark(bool fallback)
        {
            if (g_testSystemDark.has_value()) {
                return *g_testSystemDark;
            }
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
            const auto scheme = QGuiApplication::styleHints()->colorScheme();
            if (scheme != Qt::ColorScheme::Unknown) {
                return scheme == Qt::ColorScheme::Dark;
            }
#endif
            return fallback;
        }

        void refreshSystemTheme()
        {
            auto* app = kpxcApp;
            if (!app || !isActive() || config()->get(Config::GUI_ApplicationTheme).toString() != QLatin1String("auto")
                || Settings::themeOverride() != Settings::ThemeOverride::None) {
                return;
            }
            const bool highContrast = systemHighContrast();
            if (highContrast != isHighContrast() || systemDark(osUtils->isDarkMode()) != isDark()) {
                app->applyTheme();
            }
        }

#ifdef Q_OS_WIN
        // Observe Windows contrast changes through Qt, including versions without an accessibility hint.
        class ContrastWatcher : public QObject, public QAbstractNativeEventFilter
        {
        public:
            explicit ContrastWatcher(QObject* parent)
                : QObject(parent)
            {
                qApp->installNativeEventFilter(this);
            }

            bool nativeEventFilter(const QByteArray& eventType, void* message, qintptr*) override
            {
                if (!eventType.startsWith("windows")) {
                    return false;
                }
                const auto& msg = *static_cast<MSG*>(message);
                if (msg.message == WM_SYSCOLORCHANGE
                    || (msg.message == WM_SETTINGCHANGE && msg.wParam == SPI_SETHIGHCONTRAST)) {
                    QMetaObject::invokeMethod(this, refreshSystemTheme, Qt::QueuedConnection);
                }
                return false;
            }
        };
#endif

        void watchSystemTheme()
        {
            [[maybe_unused]] static const bool watching = [] {
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
                const auto hints = QGuiApplication::styleHints();
                QObject::connect(hints, &QStyleHints::colorSchemeChanged, qApp, refreshSystemTheme, Qt::QueuedConnection);
#endif
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
                QObject::connect(hints->accessibility(),
                                 &QAccessibilityHints::contrastPreferenceChanged,
                                 qApp,
                                 refreshSystemTheme,
                                 Qt::QueuedConnection);
#endif
#ifdef Q_OS_WIN
                new ContrastWatcher(qApp);
#endif
                return true;
            }();
        }
    } // namespace

    AccentTokens accentTokens(Settings::Accent accent, bool dark)
    {
        const auto& presets = dark ? DarkAccentPresets : LightAccentPresets;
        const auto index = static_cast<size_t>(accent);
        return presets[index < presets.size() ? index : 0];
    }

    Tokens tokens(bool dark)
    {
        if (isHighContrast()) {
            return dark ? HighContrastDarkTokens : HighContrastLightTokens;
        }
        Tokens t = (g_neutrals == Settings::Neutrals::Cool) ? (dark ? CoolDarkTokens : CoolLightTokens)
                                                            : (dark ? NightDarkTokens : WarmLightTokens);
        if (g_accent != Settings::Accent::Teal) {
            const AccentTokens a = accentTokens(g_accent, dark);
            t.accent = a.accent;
            t.accentHover = a.accentHover;
            t.accentOn = a.accentOn;
            t.accentSubtle = a.accentSubtle;
            t.accentSubtleText = a.accentSubtleText;
            t.accentSelected = a.accentSelected;
            t.chipBg = a.chipBg;
        }
        return t;
    }

    void resolveTheme(QString& baseTheme)
    {
        const auto configured = config()->get(Config::GUI_ApplicationTheme).toString();
        const bool automatic = configured == QLatin1String("auto");
        const bool active = automatic || baseTheme == QLatin1String("light") || baseTheme == QLatin1String("dark");
        const auto override = active ? Settings::themeOverride() : Settings::ThemeOverride::None;
        const bool highContrast = override != Settings::ThemeOverride::None || (automatic && systemHighContrast());
        bool dark = baseTheme == QLatin1String("dark");
        if (override != Settings::ThemeOverride::None) {
            dark = override == Settings::ThemeOverride::HighContrastDark;
        } else if (automatic) {
            dark = systemDark(osUtils->isDarkMode());
        }
        setTheme(active, dark, highContrast);
        if (isActive()) {
            watchSystemTheme();
            baseTheme = isDark() ? QStringLiteral("dark") : QStringLiteral("light");
        }
    }

    void setTheme(bool active, bool dark, bool highContrast)
    {
        const auto neutrals = active ? Settings::neutrals() : g_neutrals;
        const auto accent = active ? Settings::accent() : g_accent;
        const bool activeChanged = active != g_active;
        const bool changed = activeChanged
                             || (active && (dark != g_dark || highContrast != g_highContrast || neutrals != g_neutrals
                                            || accent != g_accent));
        g_active = active;
        g_dark = dark;
        g_highContrast = highContrast;
        g_neutrals = neutrals;
        g_accent = accent;
        if (changed) {
            g_pendingIcons = true;
            if (!g_applyingTheme) {
                notifyThemeApplied();
            }
        }
    }

    ThemeApplyScope::ThemeApplyScope()
    {
        if (g_applyingTheme == 0 && qApp) {
            g_pausedWindows.clear();
            for (auto* widget : qApp->topLevelWidgets()) {
                if (widget && widget->isVisible() && widget->updatesEnabled()) {
                    widget->setUpdatesEnabled(false);
                    g_pausedWindows.append(widget);
                }
            }
        }
        ++g_applyingTheme;
    }

    ThemeApplyScope::~ThemeApplyScope()
    {
        --g_applyingTheme;
        if (g_applyingTheme == 0) {
            const auto windows = std::exchange(g_pausedWindows, {});
            for (const auto& widget : windows) {
                if (widget) {
                    widget->setUpdatesEnabled(true);
                    widget->update();
                }
            }
        }
    }

    void notifyThemeApplied()
    {
        if (g_applyingTheme > 1 || g_deliveringTheme) {
            return;
        }
        const QScopedValueRollback delivering(g_deliveringTheme, true);
        ++g_themeGeneration;
        auto& changes = Settings::changes();
        if (std::exchange(g_pendingIcons, false)) {
            IconTheme::clearLetterTiles();
            emit changes.databaseIconsChanged();
            emit changes.letterTilesChanged();
        }
        if (g_publishedActive != isActive()) {
            g_publishedActive = isActive();
            Menus::setActive(g_publishedActive);
            emit changes.themeActiveChanged(g_publishedActive);
        }
        emit changes.themeChanged();
    }

    void applyThemeMode(const QString& mode)
    {
        auto* app = kpxcApp;
        if (!app || (mode != QLatin1String("light") && mode != QLatin1String("dark")
                     && mode != QLatin1String("auto") && mode != QLatin1String("classic"))) {
            return;
        }
        const auto currentMode = config()->get(Config::GUI_ApplicationTheme).toString();
        const bool noOverrideChange = mode == QLatin1String("classic")
                                      || Settings::themeOverride() == Settings::ThemeOverride::None;
        const bool activeMatches = isActive() == (mode != QLatin1String("classic"));
        if (currentMode == mode && noOverrideChange && activeMatches) {
            return;
        }
        config()->set(Config::GUI_ApplicationTheme, mode);
        if (mode != QLatin1String("classic")) {
            Settings::setThemeOverride(Settings::ThemeOverride::None);
        }
        app->applyTheme();
    }

    void installThemeRefresh(QWidget* widget, std::function<void()> refresh)
    {
        auto* helper = static_cast<ThemeRefresh*>(
            widget->findChild<QObject*>(QStringLiteral("qaflThemeRefresh"), Qt::FindDirectChildrenOnly));
        if (!helper) {
            helper = new ThemeRefresh(widget);
        }
        helper->callbacks.append(std::move(refresh));
    }

    void applyApplicationStyle()
    {
        if (g_liveStyle) {
            ensureLazyRepolish();
            g_liveStyle->syncPlatform();
            const auto oldPalette = qApp->palette();
            const auto palette = g_liveStyle->standardPalette();
            const auto sheet = resolvedAppStyleSheet(isDark());
            if (qApp->styleSheet() != sheet) {
                qApp->setStyleSheet(sheet);
            }
            if (oldPalette != palette) {
                // Both sets are load-bearing: widgets that captured the "QWidget" class
                // palette (e.g. the sidebar) do not follow the application palette alone.
                qApp->setPalette(palette);
                qApp->setPalette(palette, "QWidget");
                QCoreApplication::sendPostedEvents(nullptr, QEvent::ApplicationPaletteChange);
                QEvent paletteEvent(QEvent::ApplicationPaletteChange);
                for (auto* tl : qApp->topLevelWidgets()) {
                    if (tl) {
                        QCoreApplication::sendEvent(tl, &paletteEvent);
                    }
                }
                constexpr QPalette::ColorRole trackedRoles[] = {
                    QPalette::Window,
                    QPalette::WindowText,
                    QPalette::Base,
                    QPalette::AlternateBase,
                    QPalette::Text,
                    QPalette::Button,
                    QPalette::ButtonText,
                    QPalette::BrightText,
                    QPalette::Light,
                    QPalette::Midlight,
                    QPalette::Mid,
                    QPalette::Dark,
                    QPalette::Shadow,
                    QPalette::Highlight,
                    QPalette::HighlightedText,
                    QPalette::Link,
                    QPalette::LinkVisited,
                    QPalette::ToolTipBase,
                    QPalette::ToolTipText,
                    QPalette::PlaceholderText,
                };
                constexpr QPalette::ColorGroup groups[] = {
                    QPalette::Active,
                    QPalette::Disabled,
                    QPalette::Inactive,
                };
                const quint64 nextGen = g_themeGeneration + 1;
                for (auto* widget : qApp->allWidgets()) {
                    if (!widget) {
                        continue;
                    }
                    // A brush that still holds the old theme's colour means someone styled this
                    // widget from a cached palette: most often a stylesheet rule with palette(...),
                    // which Qt resolves once at polish time and keeps in its rule cache.
                    bool styledFromOldTheme = false;
                    const QPalette wp = widget->palette();
                    if (wp.resolveMask() != 0) {
                        bool anyStale = false;
                        bool anyCustom = false;
                        QPalette updated = palette;
                        updated.setResolveMask(0);
                        for (const auto group : groups) {
                            for (const auto role : trackedRoles) {
                                if (!wp.isBrushSet(group, role)) {
                                    continue;
                                }
                                if (wp.color(group, role) == oldPalette.color(group, role)) {
                                    anyStale = true;
                                } else {
                                    anyCustom = true;
                                    updated.setBrush(group, role, wp.brush(group, role));
                                }
                            }
                        }
                        if (anyStale) {
                            widget->setPalette(anyCustom ? updated : QPalette());
                            styledFromOldTheme = true;
                        }
                    }
                    if (widget->isVisible() && widget->style()) {
                        // Application::applyTheme wraps this in ThemeApplyScope, which disables
                        // updates on top-level windows until the switch completes, so the
                        // repolishes above are batched into a single repaint per top-level.
                        const bool themeRepolish = styledFromOldTheme || needsThemeRepolish(widget);
                        widget->setProperty("qaflPalGen", nextGen);
                        if (themeRepolish) {
                            Qafl::repolish(widget);
                        }
                    }
                }
            }
            return;
        }
        ensureLazyRepolish();
        auto* style = new LiveStyle;
        g_liveStyle = style;
        style->syncPlatform();
        qApp->setPalette(style->standardPalette());
        qApp->setStyle(style);
    }

    bool isActive()
    {
        return g_active;
    }

    bool isDark()
    {
        return g_dark;
    }

    bool isHighContrast()
    {
        return isActive() && g_highContrast;
    }

    Settings::Accent activeAccent()
    {
        return g_accent;
    }

    quint64 themeGeneration()
    {
        return g_themeGeneration;
    }

    int focusRingWidth()
    {
        return isHighContrast() ? 3 : 2;
    }

    qreal focusRingWidth(qreal standardWidth)
    {
        return isHighContrast() ? focusRingWidth() : standardWidth;
    }

    void setSystemHighContrastForTesting(std::optional<bool> enabled, std::optional<bool> dark)
    {
        if (QStandardPaths::isTestModeEnabled()) {
            g_testSystemHighContrast = enabled;
            g_testSystemDark = dark;
            refreshSystemTheme();
        }
    }

    QBrush chipBrush(const QBrush& upstream)
    {
        return isActive() ? QBrush(QColor(current().chipBg)) : upstream;
    }

    QBrush chipCloseBackground(const QBrush& upstream)
    {
        return isActive() ? QBrush(Qt::NoBrush) : upstream;
    }

    QBrush chipCloseGlyph(const QBrush& upstream)
    {
        return isActive() ? QBrush(QColor(current().accentSubtleText)) : upstream;
    }

    QString adjustAppStyleSheet(const QString& qss)
    {
        if (!isActive()) {
            return qss;
        }
        static QHash<QString, QString> cache;
        const auto cached = cache.constFind(qss);
        if (cached != cache.constEnd()) {
            return cached.value();
        }
        // Buttons and popup menus are painted by the Qafl styles.
        // Comments are removed first so a commented brace can't confuse the match.
        QString clean = qss;
        clean.remove(QRegularExpression(QStringLiteral(R"(/\*.*?\*/)"),
                                        QRegularExpression::DotMatchesEverythingOption));
        // The upstream qss has no nested braces, so each "selectors { body }" is one rule.
        static const QRegularExpression rule(QStringLiteral(R"(([^{}]*)\{([^}]*)\})"));
        QString out;
        auto it = rule.globalMatch(clean);
        while (it.hasNext()) {
            const auto m = it.next();
            const auto selectors = m.captured(1).trimmed();
            if (!selectors.startsWith(QLatin1String("QPushButton")) && selectors != QLatin1String("QMenu")
                && !selectors.startsWith(QLatin1String("QMenu::"))) {
                out += m.captured(0) + QLatin1Char('\n');
            }
        }
        cache.insert(qss, out);
        return out;
    }

    void fillPalette(QPalette& p, bool dark)
    {
        const Tokens t = tokens(dark);
        auto all = [&p](QPalette::ColorRole role, QRgb c) { p.setColor(QPalette::All, role, QColor(c)); };

        // Calm, modern look: inactive windows keep the same colors as active ones.
        all(QPalette::Window, t.bgWindow);
        all(QPalette::WindowText, t.textPrimary);
        all(QPalette::Base, t.bgSurface);
        all(QPalette::AlternateBase, t.bgSurfaceAlt);
        all(QPalette::Text, t.textPrimary);
        all(QPalette::PlaceholderText, t.textPlaceholder);
        all(QPalette::BrightText, t.accentSubtle);
        all(QPalette::Button, t.bgControl);
        all(QPalette::ButtonText, t.textPrimary);
        all(QPalette::ToolTipBase, t.bgTooltip);
        all(QPalette::ToolTipText, t.textPrimary);

        // Strong accent for controls (checked boxes, default buttons, focus). List rows use the
        // subtle accent in QaflPainter / CardDelegate.
        all(QPalette::Highlight, t.accent);
        all(QPalette::HighlightedText, t.accentOn);
        all(QPalette::Link, t.accentSubtleText);
        all(QPalette::LinkVisited, t.textSecondary);
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
        all(QPalette::Accent, t.accentHover);
#endif

        // Bevel roles, mapped onto surfaces and borders (no 3D look).
        all(QPalette::Light, t.bgElevated);
        all(QPalette::Midlight, t.bgControlHover);
        all(QPalette::Mid, t.borderSubtle);
        all(QPalette::Dark, t.borderStrong);
        all(QPalette::Shadow, t.borderInput);

        // Disabled state.
        for (auto role : {QPalette::WindowText,
                          QPalette::Text,
                          QPalette::ButtonText,
                          QPalette::PlaceholderText,
                          QPalette::Link,
                          QPalette::LinkVisited}) {
            p.setColor(QPalette::Disabled, role, QColor(t.textDisabled));
        }
        p.setColor(QPalette::Disabled, QPalette::Base, QColor(t.bgWindow));
        p.setColor(QPalette::Disabled, QPalette::Button, QColor(t.bgWindow));
        p.setColor(QPalette::Disabled, QPalette::Highlight, QColor(isHighContrast() ? t.accentSelected : t.borderStrong));
        p.setColor(QPalette::Disabled, QPalette::HighlightedText, QColor(t.textDisabled));
    }

    QString styleSheet(bool)
    {
        const bool rtl = QGuiApplication::isRightToLeft();
        const int key =
            (isHighContrast() ? 100000 : 0) + (rtl ? 200000 : 0) + qRound(Metrics::zoomFactor() * 100.0);
        static QHash<int, QString> cache;
        const auto cached = cache.constFind(key);
        if (cached != cache.constEnd()) {
            return cached.value();
        }
        static const auto source = readStyleSheet(QStringLiteral(":/styles/qafl/qafl.qss"));
        QString qss = source;
        // Qt caps a corner at half the height, so 17 px is a full round end on a 34 px button.
        const QString starts = rtl ? QStringLiteral("right") : QStringLiteral("left");
        const QString ends = rtl ? QStringLiteral("left") : QStringLiteral("right");
        qss.replace(QStringLiteral("${bolt-corners}"),
                    QStringLiteral("border-top-%1-radius: 9px; border-bottom-%1-radius: 9px;"
                                   " border-top-%2-radius: 16px; border-bottom-%2-radius: 16px;")
                        .arg(starts, ends));
        if (isHighContrast()) {
            qss += QStringLiteral(R"(
QFrame[qaflNote="info"], QFrame[qaflNote="warning"],
QFrame[qaflSettingsCallout="info"], QFrame[qaflSettingsCallout="warning"] {
    border: 1px solid palette(shadow);
}
QAbstractSpinBox {
    background: palette(base);
    border: 1px solid palette(shadow);
    border-radius: 6px;
}
QAbstractSpinBox:focus, QSlider:focus, QAbstractButton[qaflLinkButton="true"][qaflUsesKeys="false"]:focus {
    border: ${focus.width}px solid palette(highlight);
}
QAbstractSpinBox::up-button, QAbstractSpinBox::down-button {
    background: palette(button);
    border: 1px solid palette(shadow);
}
QAbstractSpinBox::up-button:hover, QAbstractSpinBox::down-button:hover {
    background: palette(midlight);
}
QAbstractButton[qaflGeneratorPill="true"]:checked {
    border-color: palette(highlight);
}
)");
        }

        // Scale every pixel size with the UI zoom (1 px hairlines stay put). The
        // ${...} templates carry no digits before "px", so they are untouched here
        // and substituted right after.
        static const QRegularExpression pixelSize(QStringLiteral(R"((-?\d+)px)"));
        QString scaledQss;
        int copiedUpTo = 0;
        auto pixelIterator = pixelSize.globalMatch(qss);
        while (pixelIterator.hasNext()) {
            const auto match = pixelIterator.next();
            scaledQss += qss.mid(copiedUpTo, match.capturedStart() - copiedUpTo);
            const int pixels = match.captured(1).toInt();
            scaledQss +=
                QStringLiteral("%1px").arg(pixels == 0 || pixels == 1 || pixels == -1 ? pixels : Metrics::s(pixels));
            copiedUpTo = match.capturedEnd();
        }
        scaledQss += qss.mid(copiedUpTo);
        qss = scaledQss;

        qss.replace(QStringLiteral("${focus.width}"), QString::number(focusRingWidth()));
        qss.replace(QStringLiteral("${focus.border-width}"), QString::number(focusRingWidth()));
        if (qss.contains(QStringLiteral("${"))) {
            qWarning("Qafl stylesheet has an unknown token.");
        }
        cache.insert(key, qss);
        return qss;
    }

    bool polishWidget(QWidget* widget, bool)
    {
        if (!widget) {
            return false;
        }
        // Hover states (and, later, hover animations) need hover events.
        if (qobject_cast<QAbstractButton*>(widget) || qobject_cast<QComboBox*>(widget)
            || qobject_cast<QLineEdit*>(widget) || qobject_cast<QScrollBar*>(widget)
            || qobject_cast<QTabBar*>(widget)) {
            widget->setAttribute(Qt::WA_Hover, true);
        }
        if (auto view = qobject_cast<QAbstractItemView*>(widget)) {
            view->viewport()->setAttribute(Qt::WA_Hover, true);
        }
        if (widget->property("qaflSettingsCallout").toString() == QLatin1String("warning")
            || widget->property("qaflNote").toString() == QLatin1String("warning")) {
            QPointer<QWidget> guard(widget);
            auto syncWarningCallout = [guard] {
                if (!guard) {
                    return;
                }
                if (!isActive()) {
                    guard->setPalette(QPalette());
                    return;
                }
                const Tokens t = current();
                QPalette pal;
                pal.setColor(QPalette::All, QPalette::AlternateBase, QColor(t.bannerWarning));
                pal.setColor(QPalette::All, QPalette::Mid, QColor(isHighContrast() ? t.warning : t.borderStrong));
                guard->setPalette(pal);
            };
            syncWarningCallout();
            if (!widget->property("qaflWarningCalloutBound").toBool()) {
                widget->setProperty("qaflWarningCalloutBound", true);
                installThemeRefresh(widget, [guard, syncWarningCallout] {
                    if (!guard) {
                        return;
                    }
                    syncWarningCallout();
                    Qafl::repolish(guard);
                });
            }
        }
        return isActive()
               && (qobject_cast<QMainWindow*>(widget) || qobject_cast<QDialog*>(widget)
                   || qobject_cast<QMenuBar*>(widget) || qobject_cast<QToolBar*>(widget));
    }

    void fillStateColors(StateColorPalette& p, bool dark)
    {
        using R = StateColorPalette::ColorRole;
        const Tokens t = tokens(dark);
        // Error / Warning / Info / Incomplete are used as *backgrounds* behind normal text
        // (invalid URL, mismatching password), so they get the soft banner tints.
        p.setColor(R::Error, QColor(t.bannerDanger));
        p.setColor(R::Warning, QColor(t.bannerWarning));
        p.setColor(R::Info, QColor(t.bannerInfo));
        p.setColor(R::Incomplete, QColor(t.bannerWarning));

        p.setColor(R::HealthCritical, QColor(t.healthCritical));
        p.setColor(R::HealthBad, QColor(t.healthBad));
        p.setColor(R::HealthPoor, QColor(t.healthBad));
        p.setColor(R::HealthWeak, QColor(t.healthWeak));
        p.setColor(R::HealthOk, QColor(t.healthOk));
        p.setColor(R::HealthExcellent, QColor(t.healthExcellent));

        // True / False are used as *text* colors.
        p.setColor(R::True, QColor(t.success));
        p.setColor(R::False, QColor(t.danger));
    }
    void styleMessageBanner(QFrame* content, QToolButton* closeButton, int type, const QPixmap& closeIcon, int margin)
    {
        if (!isActive() || !content || !closeButton) {
            return;
        }
        const Tokens t = current();
        // KMessageWidget::MessageType: Positive, Information, Warning, Error.
        QColor bg, status;
        switch (type) {
        case 0:
            bg = QColor(t.bannerSuccess);
            status = QColor(t.success);
            break;
        case 2:
            bg = QColor(t.bannerWarning);
            status = QColor(t.warning);
            break;
        case 3:
            bg = QColor(t.bannerDanger);
            status = QColor(t.danger);
            break;
        default:
            bg = QColor(t.bannerInfo);
            status = QColor(t.info);
            break;
        }
        auto mix = [](const QColor& a, const QColor& b, qreal f) {
            return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * f,
                                    a.greenF() + (b.greenF() - a.greenF()) * f,
                                    a.blueF() + (b.blueF() - a.blueF()) * f);
        };
        const bool unlockError = type == 3 && content->parentWidget()->property("qaflUnlockMessages").toBool();
        const QColor text(unlockError ? t.danger : t.textPrimary);

        QPixmap icon = closeIcon;
        if (!icon.isNull()) {
            QPainter p(&icon);
            p.setCompositionMode(QPainter::CompositionMode_SourceIn);
            p.fillRect(icon.rect(), text);
        }
        closeButton->setIcon(icon);
        const bool highContrast = isHighContrast();
        const auto hover = highContrast ? QColor(t.bgControlHover) : mix(bg, status, 0.18);
        const auto border = highContrast ? status : bg;
        auto closeStyle = QStringLiteral("QToolButton { background: transparent; border: none; border-radius: %1px; }"
                                         "QToolButton:hover, QToolButton:focus { background: %2; }"
                                         "QToolButton:focus { border: %3px solid %4; }")
                              .arg(Metrics::s(Metrics::RadiusSmall))
                              .arg(hover.name())
                              .arg(focusRingWidth())
                              .arg(hex(t.accent));
        closeButton->setStyleSheet(closeStyle);
        content->setStyleSheet(
            QStringLiteral(".QFrame { background-color: %1; border: 1px solid %2; border-radius: %5px;"
                           " margin: %3px; padding: %6px; }"
                           ".QLabel { color: %4; }")
                .arg(bg.name(), border.name())
                .arg(Metrics::s(margin))
                .arg(text.name())
                .arg(Metrics::s(Metrics::RadiusContainer))
                .arg(Metrics::s(5)));
    }
} // namespace Qafl
