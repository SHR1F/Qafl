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

#include "gui/qafl/settings/QaflSettingsPages.h"

#include "gui/styles/qafl/QaflDialogs.h"
#include "gui/styles/qafl/QaflIcons.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/qafl/shell/QaflLinks.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflMotion.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/qafl/entry/QaflSiteLogos.h"
#include "gui/styles/qafl/QaflType.h"

#include "autotype/AutoType.h"
#include "config-keepassx.h"
#include "core/Config.h"
#include "core/Database.h"
#include "core/Tools.h"
#include "gui/AboutDialog.h"
#include "gui/Application.h"
#include "gui/ApplicationSettingsWidget.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/EditWidget.h"
#include "gui/Icons.h"
#include "gui/MainWindow.h"
#include "quickunlock/QuickUnlockInterface.h"
#ifdef KPXC_FEATURE_NETWORK
#include "gui/qafl/vault/QaflOpenFromCloud.h"
#include "gui/qafl/updater/QaflUpdater.h"
#include "cloud/CloudSyncManager.h"
#include "cloud/DropboxProvider.h"
#include "cloud/GoogleDriveProvider.h"
#include "cloud/OAuthLoopback.h"
#include "cloud/SyncedFolderProvider.h"
#include "cloud/WebDavProvider.h"
#endif

#include <QAbstractButton>
#include <QAction>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QFutureWatcher>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHash>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QMetaObject>
#include <QMouseEvent>
#ifdef KPXC_FEATURE_NETWORK
#include <QNetworkAccessManager>
#endif
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QPushButton>
#include <QResizeEvent>
#include <QScopeGuard>
#include <QScrollArea>
#include <QSet>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpacerItem>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStringList>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QSvgRenderer>
#include <QTabWidget>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QUuid>
#include <QVBoxLayout>
#include <QVariantAnimation>
#include <QVector>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>
#include <array>
#include <functional>
#include <memory>
#include <utility>

#include "gui/qafl/settings/QaflSettingsPages_p.h"

namespace Qafl::SettingsPages
{
    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::SettingsPages)
        };

        class ThemePreviewCard final : public QAbstractButton
        {
        public:
            ThemePreviewCard(const char* objectName, const QString& mode, const QString& label, QWidget* parent)
                : QAbstractButton(parent)
                , m_mode(mode)
            {
                setObjectName(QLatin1String(objectName));
                setText(label);
                setAccessibleName(label);
                setCheckable(true);
                setFocusPolicy(Qt::StrongFocus);
                setCursor(Qt::PointingHandCursor);
                setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
                setMinimumHeight(Metrics::s(98));
                Type::apply(this, Type::captionStrong);
                installThemeRefresh(this, [this] { update(); });
                connect(&Settings::changes(), &Settings::Changes::accentChanged, this, [this] { update(); });
                connect(&Settings::changes(), &Settings::Changes::uiZoomChanged, this, [this] {
                    setMinimumHeight(Metrics::s(98));
                    updateGeometry();
                });
            }

            const QString& mode() const
            {
                return m_mode;
            }

            QSize sizeHint() const override
            {
                return {Metrics::s(164), Metrics::s(98)};
            }

        protected:
            /// Paints a miniature preview of the theme in its accent colour, with rounded corners.
            void paintEvent(QPaintEvent*) override
            {
                const auto colors = current();
                const bool active = isChecked();
                const bool hover = isEnabled() && underMouse();
                const bool rtl = isRightToLeft();

                QPainter p(this);
                p.setRenderHint(QPainter::Antialiasing);

                const QRectF outer = QRectF(rect()).adjusted(1.0, 1.0, -1.0, -1.0);
                p.setBrush(QColor(active ? colors.accentSubtle : (hover ? colors.bgSurface2 : colors.bgSurface)));
                p.setPen(QPen(QColor(active ? colors.accent : (hover ? colors.borderStrong : colors.borderSubtle)),
                              active ? 2.0 : 1.0));
                p.drawRoundedRect(outer, Metrics::sf(9.0), Metrics::sf(9.0));

                const qreal miniH = outer.height() - 36.0;
                const QRectF mini(
                    outer.left() + 8.0, outer.top() + 8.0, outer.width() - 16.0, qMax<qreal>(44.0, miniH));
                QPainterPath clip;
                clip.addRoundedRect(mini, 6.0, 6.0);
                p.save();
                p.setClipPath(clip);

                const Tokens lightT = tokens(false);
                const Tokens darkT = tokens(true);

                auto drawMiniHalf = [&](const QRectF& area, const Tokens& tk) {
                    p.save();
                    p.setClipRect(area, Qt::IntersectClip);
                    const qreal railW = mini.width() * 0.28;
                    const qreal railX = rtl ? (mini.right() - railW) : mini.left();
                    const qreal divX = rtl ? railX : (mini.left() + railW);
                    p.fillRect(mini, QColor(tk.bgSurface));
                    p.fillRect(QRectF(railX, mini.top(), railW, mini.height()), QColor(tk.bgWindow));
                    p.fillRect(QRectF(divX, mini.top(), 1.0, mini.height()), QColor(tk.borderSubtle));

                    p.setPen(Qt::NoPen);
                    p.setBrush(QColor(tk.accent));
                    p.drawRoundedRect(
                        QRectF(railX + 6.0, mini.top() + 9.0, railW - 12.0, 6.0), Metrics::sf(3.0), Metrics::sf(3.0));
                    p.setBrush(QColor(tk.borderStrong));
                    p.drawRoundedRect(
                        QRectF(railX + 6.0, mini.top() + 20.0, railW - 14.0, 5.0), Metrics::sf(2.5), Metrics::sf(2.5));
                    p.drawRoundedRect(
                        QRectF(railX + 6.0, mini.top() + 30.0, railW - 16.0, 5.0), Metrics::sf(2.5), Metrics::sf(2.5));

                    const qreal cw = mini.width() - railW - 18.0;
                    const qreal contentLeft = rtl ? (mini.left() + 9.0) : (mini.left() + railW + 9.0);
                    auto lineRect = [&](qreal y, qreal frac, qreal h) {
                        const qreal w = cw * frac;
                        const qreal x = rtl ? (contentLeft + cw - w) : contentLeft;
                        return QRectF(x, mini.top() + y, w, h);
                    };
                    p.setBrush(QColor(tk.borderStrong));
                    p.drawRoundedRect(lineRect(10.0, 0.68, 6.0), Metrics::sf(3.0), Metrics::sf(3.0));
                    p.setBrush(QColor(tk.borderSubtle));
                    p.drawRoundedRect(lineRect(22.0, 0.48, 5.0), Metrics::sf(2.5), Metrics::sf(2.5));
                    p.setBrush(QColor(tk.accent));
                    p.drawRoundedRect(lineRect(34.0, 0.34, 8.0),
                                      Metrics::sf(Metrics::RadiusSmall),
                                      Metrics::sf(Metrics::RadiusSmall));
                    p.restore();
                };

                if (m_mode == QLatin1String("light")) {
                    drawMiniHalf(mini, lightT);
                } else if (m_mode == QLatin1String("dark")) {
                    drawMiniHalf(mini, darkT);
                } else {
                    const QRectF leftHalf(mini.left(), mini.top(), mini.width() * 0.5, mini.height());
                    const QRectF rightHalf(
                        mini.left() + mini.width() * 0.5, mini.top(), mini.width() * 0.5, mini.height());
                    drawMiniHalf(rtl ? rightHalf : leftHalf, lightT);
                    drawMiniHalf(rtl ? leftHalf : rightHalf, darkT);
                    p.setPen(QPen(QColor(colors.borderStrong), 1.0));
                    p.drawLine(QPointF(mini.center().x(), mini.top()), QPointF(mini.center().x(), mini.bottom()));
                }
                p.restore();

                p.setPen(QPen(QColor(colors.borderSubtle), 1.0));
                p.setBrush(Qt::NoBrush);
                p.drawRoundedRect(mini, Metrics::sf(Metrics::RadiusControl), Metrics::sf(Metrics::RadiusControl));

                if (active) {
                    const qreal badge = 16.0;
                    const qreal bx = rtl ? (mini.left() + 5.0) : (mini.right() - badge - 5.0);
                    const QRectF badgeRect(bx, mini.top() + 5.0, badge, badge);
                    p.setPen(Qt::NoPen);
                    p.setBrush(QColor(colors.accent));
                    p.drawEllipse(badgeRect);
                    QPainterPath check;
                    check.moveTo(badgeRect.left() + 4.2, badgeRect.top() + 8.3);
                    check.lineTo(badgeRect.left() + 7.0, badgeRect.top() + 11.0);
                    check.lineTo(badgeRect.left() + 12.0, badgeRect.top() + 5.4);
                    p.setPen(QPen(QColor(colors.accentOn), 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                    p.setBrush(Qt::NoBrush);
                    p.drawPath(check);
                }

                const QRectF labelRect(outer.left() + 6.0,
                                       mini.bottom() + 4.0,
                                       outer.width() - 12.0,
                                       outer.bottom() - mini.bottom() - 6.0);
                p.setFont(font());
                p.setPen(QColor(active ? colors.accentSubtleText : colors.textPrimary));
                p.drawText(labelRect, Qt::AlignCenter | Qt::TextSingleLine, text());

                if (hasFocus() && (Settings::alwaysShowFocusRings() || focusPolicy() != Qt::NoFocus)) {
                    const qreal ring = focusRingWidth(2.0);
                    p.setPen(QPen(QColor(colors.accent), ring));
                    p.setBrush(Qt::NoBrush);
                    p.drawRoundedRect(QRectF(rect()).adjusted(ring / 2.0, ring / 2.0, -ring / 2.0, -ring / 2.0),
                                      Metrics::sf(9.0),
                                      Metrics::sf(9.0));
                }
            }

        private:
            QString m_mode;
        };
    } // namespace

    namespace detail
    {
            void SettingsController::buildAppearancePage(QWidget* generalWidget, QWidget* generalContents)
            {
                auto page = createScrollPage(m_stack, "qaflSettingsAppearanceScroll", "qaflSettingsAppearancePage");
                makePageTitle(page, Text::tr("Appearance"));

                // Section 1: Theme
                auto themeSection = addSection(page, Text::tr("Theme"), "qaflSectionTheme");

                auto* previewRow = new QWidget(themeSection.card);
                previewRow->setObjectName(QStringLiteral("qaflThemePreviewCards"));
                auto* previewLayout = new QHBoxLayout(previewRow);
                previewLayout->setContentsMargins(Metrics::margins(0, 4));
                previewLayout->setSpacing(Metrics::s(10));
                auto* cardLight = new ThemePreviewCard(
                    "qaflThemeCardLight", QStringLiteral("light"), MainWindow::tr("Light"), previewRow);
                cardLight->setAccessibleDescription(Text::tr("Use the light appearance."));
                auto* cardDark =
                    new ThemePreviewCard("qaflThemeCardDark", QStringLiteral("dark"), MainWindow::tr("Dark"), previewRow);
                cardDark->setAccessibleDescription(Text::tr("Use the dark appearance."));
                auto* cardAuto =
                    new ThemePreviewCard("qaflThemeCardAuto", QStringLiteral("auto"), Text::tr("System"), previewRow);
                cardAuto->setAccessibleDescription(Text::tr("Follow your system appearance."));
                const std::array<ThemePreviewCard*, 3> themeCards{cardLight, cardDark, cardAuto};
                for (auto* card : themeCards) {
                    previewLayout->addWidget(card, 1);
                    connect(card, &QAbstractButton::clicked, this, [mode = card->mode()] { Qafl::applyThemeMode(mode); });
                    page.tabOrder.append(card);
                }
                auto syncThemeCards = [themeCards] {
                    const auto mode = config()->get(Config::GUI_ApplicationTheme).toString();
                    const bool noOverride = Settings::themeOverride() == Settings::ThemeOverride::None;
                    for (auto* card : themeCards) {
                        const QSignalBlocker blocker(card);
                        card->setChecked(noOverride && card->mode() == mode);
                        card->update();
                    }
                };
                syncThemeCards();
                connect(&Settings::changes(), &Settings::Changes::themeChanged, previewRow, syncThemeCards);
                connect(&Settings::changes(), &Settings::Changes::themeOverrideChanged, previewRow, syncThemeCards);
                connect(config(), &Config::changed, previewRow, [syncThemeCards](Config::ConfigKey key) {
                    if (key == Config::GUI_ApplicationTheme) {
                        syncThemeCards();
                    }
                });
                addOptionRow(themeSection, previewRow, false);
                ++themeSection.visibleOptions;

                // Theme dropdown (keeps System/Light/Dark/High-contrast/Classic contract intact).
                auto* themeCombo = new QComboBox(themeSection.card);
                themeCombo->setObjectName(QStringLiteral("qaflTheme"));
                auto* themeLabel = new QLabel(Text::tr("Theme"), themeSection.card);
                themeLabel->setObjectName(QStringLiteral("qaflThemeLabel"));
                themeCombo->addItem(Text::tr("System"), QStringLiteral("auto"));
                themeCombo->addItem(MainWindow::tr("Light"), QStringLiteral("light"));
                themeCombo->addItem(MainWindow::tr("Dark"), QStringLiteral("dark"));
                themeCombo->addItem(Text::tr("High contrast light"), QStringLiteral("high-contrast-light"));
                themeCombo->addItem(Text::tr("High contrast dark"), QStringLiteral("high-contrast-dark"));
                if (qobject_cast<MainWindow*>(m_dialog->window())) {
                    themeCombo->addItem(MainWindow::tr("Classic (Platform-native)"), QStringLiteral("classic"));
                }
                auto loadTheme = [themeCombo] {
                    const QSignalBlocker blocker(themeCombo);
                    auto value = config()->get(Config::GUI_ApplicationTheme).toString();
                    if (value != QLatin1String("classic")) {
                        switch (Settings::themeOverride()) {
                        case Settings::ThemeOverride::HighContrastLight:
                            value = QStringLiteral("high-contrast-light");
                            break;
                        case Settings::ThemeOverride::HighContrastDark:
                            value = QStringLiteral("high-contrast-dark");
                            break;
                        case Settings::ThemeOverride::None:
                            break;
                        }
                    }
                    themeCombo->setCurrentIndex(themeCombo->findData(value));
                };
                loadTheme();
                connect(&Settings::changes(), &Settings::Changes::themeOverrideChanged, themeCombo, loadTheme);
                connect(config(), &Config::changed, themeCombo, [loadTheme](Config::ConfigKey key) {
                    if (key == Config::GUI_ApplicationTheme) {
                        loadTheme();
                    }
                });
                connect(themeCombo, &QComboBox::activated, this, [this, themeCombo](int index) {
                    const auto value = themeCombo->itemData(index);
                    if (value == QStringLiteral("high-contrast-light") || value == QStringLiteral("high-contrast-dark")) {
                        Settings::setThemeOverride(value == QStringLiteral("high-contrast-light")
                                                       ? Settings::ThemeOverride::HighContrastLight
                                                       : Settings::ThemeOverride::HighContrastDark);
                        if (auto* app = kpxcApp) {
                            app->applyTheme();
                        }
                        return;
                    }
                    Settings::setThemeOverride(Settings::ThemeOverride::None);
                    if (auto* menu = m_dialog->window()->findChild<QMenu*>(QStringLiteral("menuTheme"))) {
                        for (auto* action : menu->actions()) {
                            if (action->data() == value) {
                                action->trigger();
                                return;
                            }
                        }
                    }
                    if (value != QStringLiteral("classic") && kpxcApp) {
                        config()->set(Config::GUI_ApplicationTheme, value);
                        kpxcApp->applyTheme();
                    }
                });
                addLabeledOption(
                    page, themeSection, themeLabel, themeCombo, Text::tr("Follow your system, or choose light, dark or a high-contrast theme."));

                // Accent color swatches (Teal, Blue, Indigo, Slate — WCAG 2.1 AA verified).
                auto* swatchWrap = new QWidget(themeSection.card);
                swatchWrap->setObjectName(QStringLiteral("qaflAccentSwatches"));
                auto* swatchLayout = new QHBoxLayout(swatchWrap);
                swatchLayout->setContentsMargins(0, 0, 0, 0);
                swatchLayout->setSpacing(Metrics::s(6));
                auto* swatchGroup = new QButtonGroup(swatchWrap);
                swatchGroup->setExclusive(true);
                struct SwatchSpec
            {
                    const char* objectName;
                    Settings::Accent accent;
                    QString label;
                };
                const std::array<SwatchSpec, 4> specs{{
                    {"qaflAccentTeal", Settings::Accent::Teal, Text::tr("Teal")},
                    {"qaflAccentBlue", Settings::Accent::Blue, Text::tr("Blue")},
                    {"qaflAccentIndigo", Settings::Accent::Indigo, Text::tr("Indigo")},
                    {"qaflAccentSlate", Settings::Accent::Slate, Text::tr("Slate")},
                }};
                for (const auto& spec : specs) {
                    auto* btn = new AccentSwatchButton(spec.objectName,
                                                       spec.accent,
                                                       spec.label,
                                                       Text::tr("Use %1 as the Qafl accent color.").arg(spec.label),
                                                       swatchWrap);
                    swatchGroup->addButton(btn);
                    swatchLayout->addWidget(btn);
                    m_accentButtons.append(btn);
                    connect(btn, &QAbstractButton::clicked, this, [accent = spec.accent] { Settings::setAccent(accent); });
                    page.tabOrder.append(btn);
                }
                auto* accentRow = addSettingsRow(page,
                                                themeSection,
                                                Text::tr("Accent color"),
                                                Text::tr("The colour of buttons, links and selected items."),
                                                swatchWrap);
                m_accentCaption = accentRow ? accentRow->findChild<QLabel*>(QStringLiteral("qaflRowDescription")) : nullptr;
                syncAccentState();

                // Neutrals (Warm sand / Night teal vs Cool grey / Charcoal).
                m_neutrals = new QComboBox(themeSection.card);
                m_neutrals->setObjectName(QStringLiteral("qaflNeutrals"));
                auto* neutralsLabel = new QLabel(Text::tr("Surface style"), themeSection.card);
                neutralsLabel->setObjectName(QStringLiteral("qaflNeutralsLabel"));
                m_neutrals->addItem(ApplicationSettingsWidget::tr("Warm sand / Night teal"), int(Settings::Neutrals::Warm));
                m_neutrals->addItem(ApplicationSettingsWidget::tr("Cool grey / Charcoal"), int(Settings::Neutrals::Cool));
                m_neutrals->setCurrentIndex(m_neutrals->findData(int(Settings::neutrals())));
                connect(m_neutrals, &QComboBox::currentIndexChanged, this, [this](int index) {
                    Settings::setNeutrals(static_cast<Settings::Neutrals>(m_neutrals->itemData(index).toInt()));
                });
                addLabeledOption(page,
                                 themeSection,
                                 neutralsLabel,
                                 m_neutrals,
                                 Text::tr("The colour of backgrounds and panels behind your items."));

                // Density segmented pill (Comfortable | Balanced | Compact). Balanced is the default.
                m_densitySeg = new SettingsSegmented(themeSection.card);
                m_densitySeg->setObjectName(QStringLiteral("qaflDensitySegmented"));
                auto* comfBtn = m_densitySeg->addSegment(QStringLiteral("qaflDensityComfortable"),
                                                         Text::tr("Comfortable"),
                                                         int(Settings::Density::Comfortable),
                                                         Text::tr("Use two-line item rows with generous spacing."));
                auto* balBtn = m_densitySeg->addSegment(QStringLiteral("qaflDensityBalanced"),
                                                        Text::tr("Balanced"),
                                                        int(Settings::Density::Balanced),
                                                        Text::tr("Use two-line item rows with calm, even spacing."));
                auto* compBtn = m_densitySeg->addSegment(QStringLiteral("qaflDensityCompact"),
                                                         Text::tr("Compact"),
                                                         int(Settings::Density::Compact),
                                                         Text::tr("Show more items on screen with tighter spacing."));
                connect(comfBtn, &QToolButton::clicked, this, [] { Settings::setDensity(Settings::Density::Comfortable); });
                connect(balBtn, &QToolButton::clicked, this, [] { Settings::setDensity(Settings::Density::Balanced); });
                connect(compBtn, &QToolButton::clicked, this, [] { Settings::setDensity(Settings::Density::Compact); });
                connect(&Settings::changes(), &Settings::Changes::densityChanged, m_densitySeg, [this] {
                    m_densitySeg->setCurrentValue(int(Settings::density()));
                });
                m_densitySeg->setCurrentValue(int(Settings::density()));
                addSettingsRow(page,
                               themeSection,
                               Text::tr("Density"),
                               Text::tr("How much space rows get. Compact shows more items at once."),
                               m_densitySeg);
                page.tabOrder.append(comfBtn);
                page.tabOrder.append(balBtn);
                page.tabOrder.append(compBtn);

                // Interface Zoom / Text Size (85%..150% live slider + -/+ + Reset).
                m_appearanceZoom = new ZoomControl(QStringLiteral("qaflZoom"), themeSection.card);
                addSettingsRow(page,
                               themeSection,
                               Text::tr("Interface zoom"),
                               Text::tr("Make everything in Qafl bigger or smaller."),
                               m_appearanceZoom);
                m_appearanceZoom->appendToTabOrder(page.tabOrder);
                finalizeSection(themeSection);
                buildDisplaySection(page, generalContents);

                buildLanguageSection(page, generalWidget, generalContents);
                buildAccessibilitySection(page);

                recordTabOrder(page.tabOrder);
                registerPage(Text::tr("Appearance"), "preferences-desktop-icons", page.scroll);
            }

            void SettingsController::buildDisplaySection(CalmPage& page, QWidget* generalContents)
            {
                auto textSection = addSection(page, Text::tr("Text"), "qaflSectionDisplay");
                auto listSection = addSection(page, Text::tr("Item list"), "qaflSectionItemList");
                if (auto* fontMode = findWidget<QComboBox>(generalContents, "qaflFontMode")) {
                    connect(fontMode, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [fontMode](int idx) {
                        if (idx >= 0) {
                            Settings::setFontMode(static_cast<Settings::FontMode>(fontMode->itemData(idx).toInt()));
                        }
                    });
                    auto* fontModeLabel = findWidget<QLabel>(generalContents, "qaflFontModeLabel");
                    if (fontModeLabel) {
                        fontModeLabel->setText(Text::tr("Font family"));
                    }
                    addLabeledOption(page,
                                     textSection,
                                     fontModeLabel,
                                     fontMode,
                                     Text::tr("Use Qafl's bundled font, or your system font."));
                }
                auto* fontSizeLabel = findWidget<QLabel>(generalContents, "fontSizeLabel");
                if (fontSizeLabel) {
                    fontSizeLabel->setText(Text::tr("Font size"));
                }
                addLabeledOption(page,
                                 textSection,
                                 fontSizeLabel,
                                 findWidget<QComboBox>(generalContents, "fontSizeComboBox"),
                                 Text::tr("Make all text in Qafl larger or smaller."));
                if (auto* listStyle = findWidget<QComboBox>(generalContents, "qaflListStyle")) {
                    connect(listStyle, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [listStyle](int idx) {
                        if (idx >= 0) {
                            Settings::setListStyle(static_cast<Settings::ListStyle>(listStyle->itemData(idx).toInt()));
                        }
                    });
                    auto* listStyleLabel = findWidget<QLabel>(generalContents, "qaflListStyleLabel");
                    if (listStyleLabel) {
                        listStyleLabel->setText(Text::tr("List style"));
                    }
                    addLabeledOption(page,
                                     listSection,
                                     listStyleLabel,
                                     listStyle,
                                     Text::tr("Cards with a details panel, or classic columns."));
                }
                if (auto* iconStyle = findWidget<QComboBox>(generalContents, "qaflIconStyle")) {
                    connect(iconStyle, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [iconStyle](int idx) {
                        if (idx >= 0) {
                            Settings::setIconStyle(static_cast<Settings::IconStyle>(iconStyle->itemData(idx).toInt()));
                        }
                    });
                    auto* iconStyleLabel = findWidget<QLabel>(generalContents, "qaflIconStyleLabel");
                    if (iconStyleLabel) {
                        iconStyleLabel->setText(Text::tr("Icon style"));
                    }
                    addLabeledOption(page,
                                     listSection,
                                     iconStyleLabel,
                                     iconStyle,
                                     Text::tr("Qafl outline icons, or classic coloured icons."));
                }
                if (auto* letterTiles = findWidget<QComboBox>(generalContents, "qaflLetterTiles")) {
                    connect(letterTiles, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [letterTiles](int idx) {
                        if (idx >= 0) {
                            Settings::setLetterTiles(
                                static_cast<Settings::LetterTiles>(letterTiles->itemData(idx).toInt()));
                        }
                    });
                    auto* letterTilesLabel = findWidget<QLabel>(generalContents, "qaflLetterTilesLabel");
                    if (letterTilesLabel) {
                        letterTilesLabel->setText(Text::tr("Letter tiles"));
                    }
                    addLabeledOption(page,
                                     listSection,
                                     letterTilesLabel,
                                     letterTiles,
                                     Text::tr("Show letter tiles for items without a custom icon."));
                }
                auto* customFolderIcons = new QCheckBox(Text::tr("Show custom folder icons"), listSection.card);
                customFolderIcons->setObjectName(QStringLiteral("qaflShowCustomFolderIcons"));
                customFolderIcons->setChecked(Settings::showCustomFolderIcons());
                connect(customFolderIcons, &QCheckBox::toggled, this, &Settings::setShowCustomFolderIcons);
                connect(
                    &Settings::changes(), &Settings::Changes::folderIconsChanged, customFolderIcons, [customFolderIcons] {
                        const QSignalBlocker blocker(customFolderIcons);
                        customFolderIcons->setChecked(Settings::showCustomFolderIcons());
                    });
                addCheckOption(page,
                               listSection,
                               customFolderIcons,
                               Text::tr("Use imported folder icons instead of outline folders."));
                if (auto* colorPasswords = findWidget<QCheckBox>(generalContents, "colorPasswordsCheckBox")) {
                    colorPasswords->setText(Text::tr("Colour password characters"));
                    addCheckOption(page,
                                   textSection,
                                   colorPasswords,
                                   Text::tr("Highlight letters, digits and symbols in different colours."));
                }
                if (auto* monospaceNotes = findWidget<QCheckBox>(generalContents, "monospaceNotesCheckBox")) {
                    monospaceNotes->setText(Text::tr("Monospace notes"));
                    addCheckOption(page, textSection, monospaceNotes, Text::tr("Show notes in a fixed-width font."));
                }
                auto* classicSearches = new QCheckBox(Text::tr("Built-in saved searches"), listSection.card);
                classicSearches->setObjectName(QStringLiteral("qaflClassicSidebarSearches"));
                classicSearches->setChecked(Settings::classicSidebarSearches());
                connect(classicSearches, &QCheckBox::toggled, this, &Settings::setClassicSidebarSearches);
                addCheckOption(
                    page, listSection, classicSearches, Text::tr("Show built-in saved searches in the sidebar."));
                finalizeSection(textSection);
                finalizeSection(listSection);
            }

            void SettingsController::syncAccentState()
            {
                const bool hc = isHighContrast();
                const auto currentAccent = Settings::accent();
                for (const auto& btn : std::as_const(m_accentButtons)) {
                    if (!btn) {
                        continue;
                    }
                    const QSignalBlocker blocker(btn.data());
                    btn->setChecked(btn->accent() == currentAccent);
                    btn->setEnabled(!hc);
                    btn->update();
                }
                if (m_accentCaption) {
                    m_accentCaption->setText(hc ? Text::tr("High contrast themes use their own accessible accent color.")
                                                : Text::tr("The colour of buttons, links and selected items."));
                }
            }
    } // namespace detail
} // namespace Qafl::SettingsPages
