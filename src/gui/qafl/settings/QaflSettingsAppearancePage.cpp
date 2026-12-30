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

        constexpr int CardHeight = 116;
        constexpr int CardWidth = 164;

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
                setMinimumHeight(Metrics::s(CardHeight));
                Type::apply(this, Type::captionStrong);
                installThemeRefresh(this, [this] { update(); });
                connect(&Settings::changes(), &Settings::Changes::accentChanged, this, [this] { update(); });
                connect(&Settings::changes(), &Settings::Changes::uiZoomChanged, this, [this] {
                    setMinimumHeight(Metrics::s(CardHeight));
                    updateGeometry();
                });
            }

            const QString& mode() const
            {
                return m_mode;
            }

            QSize sizeHint() const override
            {
                return {Metrics::s(CardWidth), Metrics::s(CardHeight)};
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                const auto colors = current();
                const bool chosen = isChecked();
                const bool hot = isEnabled() && (underMouse() || isDown());
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);

                const qreal line = chosen ? 2.0 : 1.0;
                const QRectF outer = QRectF(rect()).adjusted(line / 2 + 1, line / 2 + 1, -line / 2 - 1, -line / 2 - 1);
                painter.setPen(QPen(QColor(chosen ? colors.accent : hot ? colors.borderStrong : colors.borderSubtle), line));
                painter.setBrush(QColor(hot && !chosen ? colors.bgSurface2 : colors.bgSurface));
                painter.drawRoundedRect(outer, Metrics::sf(CardRadius), Metrics::sf(CardRadius));

                const qreal inset = Metrics::sf(PictureInset);
                const QRectF picture(outer.left() + inset,
                                     outer.top() + inset,
                                     outer.width() - 2 * inset,
                                     outer.height() - inset - Metrics::sf(LabelHeight));
                QPainterPath clip;
                clip.addRoundedRect(picture, Metrics::sf(PictureRadius), Metrics::sf(PictureRadius));
                painter.save();
                painter.setClipPath(clip);
                if (m_mode == QLatin1String("auto")) {
                    drawWindow(painter, picture, tokens(false));
                    // The other half of the day: cut along a slant, so that it reads as one window and not as two.
                    const qreal slant = picture.height() / 4;
                    const qreal side = isRightToLeft() ? picture.left() : picture.right();
                    const qreal lean = isRightToLeft() ? -slant : slant;
                    painter.setClipPath(clip);
                    QPainterPath night;
                    night.addPolygon(QPolygonF{QPointF(picture.center().x() + lean, picture.top()),
                                               QPointF(side, picture.top()),
                                               QPointF(side, picture.bottom()),
                                               QPointF(picture.center().x() - lean, picture.bottom())});
                    painter.setClipPath(night, Qt::IntersectClip);
                    drawWindow(painter, picture, tokens(true));
                } else {
                    drawWindow(painter, picture, tokens(m_mode == QLatin1String("dark")));
                }
                painter.restore();
                painter.setPen(QPen(QColor(colors.borderSubtle), 1.0));
                painter.setBrush(Qt::NoBrush);
                painter.drawRoundedRect(picture, Metrics::sf(PictureRadius), Metrics::sf(PictureRadius));

                painter.setFont(font());
                painter.setPen(QColor(chosen ? colors.accent : colors.textPrimary));
                painter.drawText(QRectF(outer.left(), picture.bottom(), outer.width(), outer.bottom() - picture.bottom()),
                                 Qt::AlignCenter | Qt::TextSingleLine,
                                 text());
                if (Painter::shouldDrawFocusRing(this)) {
                    Painter::drawFocusRing(painter, QRectF(rect()).adjusted(1, 1, -1, -1), Metrics::sf(CardRadius));
                }
            }

        private:
            static constexpr qreal CardRadius = 14.0;
            static constexpr qreal PictureRadius = 8.0;
            static constexpr qreal PictureInset = 7.0;
            static constexpr qreal LabelHeight = 34.0;

            // Qafl's window in a few shapes: the list with its chosen row, and the page beside it.
            void drawWindow(QPainter& painter, const QRectF& window, const Tokens& colors) const
            {
                painter.fillRect(window, QColor(colors.bgWindow));
                painter.setPen(Qt::NoPen);
                const qreal gap = Metrics::sf(8.0);
                const qreal row = Metrics::sf(7.0);
                const qreal listWidth = window.width() * 0.3;
                const auto place = [&](qreal x, qreal y, qreal width, qreal height) {
                    const qreal left = isRightToLeft() ? window.right() - x - width : window.left() + x;
                    return QRectF(left, window.top() + y, width, height);
                };
                const auto block = [&](const QRectF& at, QRgb color, qreal radius) {
                    painter.setBrush(QColor(color));
                    painter.drawRoundedRect(at, radius, radius);
                };
                const qreal round = Metrics::sf(3.0);
                for (int i = 0; i < 4; ++i) {
                    block(place(gap, gap + i * (row + gap * 0.6), listWidth - gap, row),
                          i == 1 ? colors.accent : colors.borderStrong,
                          round);
                }
                const qreal pageLeft = listWidth + gap;
                block(place(pageLeft, gap, window.width() - pageLeft + gap, window.height()), colors.bgSurface, gap);
                block(place(pageLeft + gap, 2 * gap, listWidth, row), colors.textSecondary, round);
                block(place(pageLeft + gap, 2 * gap + row + gap, window.width() - pageLeft - 2 * gap, row), colors.bgControl, round);
                block(place(pageLeft + gap, 2 * gap + 2 * (row + gap), window.width() - pageLeft - 2 * gap, row),
                      colors.bgControl,
                      round);
            }

            QString m_mode;
        };
    } // namespace
} // namespace Qafl::SettingsPages

namespace Qafl::SettingsPages::detail
{
    void SettingsController::buildAppearancePage(QWidget* generalWidget, QWidget* generalContents)
    {
        auto page = createScrollPage(m_stack, "qaflSettingsAppearanceScroll", "qaflSettingsAppearancePage");
        makePageTitle(page, Text::tr("Look"));
        addThemeCards(page);

        auto look = addSection(page, {}, "qaflSectionLook");
        addAccentRow(page, look);
        m_neutrals = addChoice(page,
                               look,
                               "qaflNeutrals",
                               Text::tr("Background"),
                               Text::tr("The shade behind your items, in light and in dark."));
        m_neutrals->addItem(Text::tr("Warm"), int(Settings::Neutrals::Warm));
        m_neutrals->addItem(Text::tr("Cool"), int(Settings::Neutrals::Cool));
        m_neutrals->setCurrentIndex(m_neutrals->findData(int(Settings::neutrals())));
        connect(m_neutrals, &QComboBox::currentIndexChanged, this, [this](int index) {
            Settings::setNeutrals(static_cast<Settings::Neutrals>(m_neutrals->itemData(index).toInt()));
        });
        addSizeRows(page, look);
        addLanguageRow(page, look, generalWidget, generalContents);
        finalizeSection(look);

        auto list = addSection(page, Text::tr("List and icons"), "qaflSectionItemList");
        const auto choice = [&](const char* name, const QString& title, const QString& text, const QStringList& words) {
            auto* combo = findWidget<QComboBox>(generalContents, name);
            if (combo) {
                for (int i = 0; i < combo->count() && i < words.size(); ++i) {
                    combo->setItemText(i, words.at(i));
                }
                addLabeledOption(page, list, new QLabel(title, list.card), combo, text);
            }
            return combo;
        };
        if (auto* listStyle = choice("qaflListStyle",
                                     Text::tr("List style"),
                                     Text::tr("Columns shows every field in a table."),
                                     {Text::tr("Rows"), Text::tr("Columns")})) {
            connect(listStyle, &QComboBox::currentIndexChanged, this, [listStyle](int index) {
                if (index >= 0) {
                    Settings::setListStyle(static_cast<Settings::ListStyle>(listStyle->itemData(index).toInt()));
                }
            });
        }
        if (auto* tiles = choice("qaflLetterTiles",
                                 Text::tr("Letters as icons"),
                                 Text::tr("The first letters of the title, on a color of its own."),
                                 {Text::tr("When there is no logo"), Text::tr("Always"), Text::tr("Never")})) {
            connect(tiles, &QComboBox::currentIndexChanged, this, [tiles](int index) {
                if (index >= 0) {
                    Settings::setLetterTiles(static_cast<Settings::LetterTiles>(tiles->itemData(index).toInt()));
                }
            });
        }
        addSwitch(page,
                  list,
                  findWidget<QCheckBox>(generalContents, "colorPasswordsCheckBox"),
                  Text::tr("Color digits and symbols"),
                  Text::tr("Easier to read a shown password."));
        finalizeSection(list);

        buildSiteLogosSection(page, generalContents);
        buildAccessibilitySection(page);

        recordTabOrder(page.tabOrder);
        registerPage(LookPage, Text::tr("Look"), "preferences-desktop-icons", page.scroll);
    }

    void SettingsController::addThemeCards(CalmPage& page)
    {
        auto section = addPlainSection(page, "qaflSectionTheme");
        auto* row = new QWidget(section.widget);
        row->setObjectName(QStringLiteral("qaflThemePreviewCards"));
        auto* line = new QHBoxLayout(row);
        line->setContentsMargins(0, 0, 0, 0);
        line->setSpacing(Metrics::s(10));
        const std::array<ThemePreviewCard*, 3> cards{
            new ThemePreviewCard("qaflThemeCardLight", QStringLiteral("light"), Text::tr("Light"), row),
            new ThemePreviewCard("qaflThemeCardDark", QStringLiteral("dark"), Text::tr("Dark"), row),
#ifdef Q_OS_WIN
            new ThemePreviewCard("qaflThemeCardAuto", QStringLiteral("auto"), Text::tr("Like Windows"), row)};
#else
            new ThemePreviewCard("qaflThemeCardAuto", QStringLiteral("auto"), Text::tr("Like the computer"), row)};
#endif
        cards.at(0)->setAccessibleDescription(Text::tr("Use the light appearance."));
        cards.at(1)->setAccessibleDescription(Text::tr("Use the dark appearance."));
        cards.at(2)->setAccessibleDescription(Text::tr("Follow your system appearance."));
        for (auto* card : cards) {
            line->addWidget(card, 1);
            page.tabOrder.append(card);
            connect(card, &QAbstractButton::clicked, this, [mode = card->mode()] { Qafl::applyThemeMode(mode); });
        }
        const auto read = [cards] {
            const auto mode = config()->get(Config::GUI_ApplicationTheme).toString();
            const bool own = Settings::themeOverride() == Settings::ThemeOverride::None;
            for (auto* card : cards) {
                const QSignalBlocker blocker(card);
                card->setChecked(own && card->mode() == mode);
                card->update();
            }
        };
        read();
        connect(&Settings::changes(), &Settings::Changes::themeChanged, row, read);
        connect(&Settings::changes(), &Settings::Changes::themeOverrideChanged, row, read);
        connect(config(), &Config::changed, row, [read](Config::ConfigKey key) {
            if (key == Config::GUI_ApplicationTheme) {
                read();
            }
        });
        addOptionRow(section, row, false);
    }

    void SettingsController::addAccentRow(CalmPage& page, Section& section)
    {
        auto* swatches = new QWidget(section.card);
        swatches->setObjectName(QStringLiteral("qaflAccentSwatches"));
        auto* line = new QHBoxLayout(swatches);
        line->setContentsMargins(0, 0, 0, 0);
        line->setSpacing(Metrics::s(6));
        auto* group = new QButtonGroup(swatches);
        group->setExclusive(true);
        struct Swatch
        {
            const char* objectName;
            Settings::Accent accent;
            QString name;
        };
        const std::array<Swatch, 4> all{{
            {"qaflAccentTeal", Settings::Accent::Teal, Text::tr("Teal")},
            {"qaflAccentBlue", Settings::Accent::Blue, Text::tr("Blue")},
            {"qaflAccentIndigo", Settings::Accent::Indigo, Text::tr("Indigo")},
            {"qaflAccentSlate", Settings::Accent::Slate, Text::tr("Slate")},
        }};
        for (const auto& one : all) {
            auto* button = new AccentSwatchButton(one.objectName,
                                                  one.accent,
                                                  one.name,
                                                  Text::tr("Use %1 as the Qafl accent color.").arg(one.name),
                                                  swatches);
            group->addButton(button);
            line->addWidget(button);
            m_accentButtons.append(button);
            page.tabOrder.append(button);
            connect(button, &QAbstractButton::clicked, this, [accent = one.accent] { Settings::setAccent(accent); });
        }
        const auto* row =
            addSettingsRow(page, section, Text::tr("Accent"), Text::tr("Teal is Qafl's own."), swatches);
        m_accentCaption = row->findChild<QLabel*>(QStringLiteral("qaflRowDescription"));
        syncAccentState();
    }

    void SettingsController::addSizeRows(CalmPage& page, Section& section)
    {
        m_densitySeg = new SettingsSegmented(section.card);
        m_densitySeg->setObjectName(QStringLiteral("qaflDensitySegmented"));
        struct Size
        {
            const char* objectName;
            QString name;
            Settings::Density density;
            QString text;
        };
        const std::array<Size, 3> sizes{{
            {"qaflDensityCompact", Text::tr("Small"), Settings::Density::Compact, Text::tr("Show more items at once.")},
            {"qaflDensityBalanced", Text::tr("Medium"), Settings::Density::Balanced, Text::tr("Calm, even spacing.")},
            {"qaflDensityComfortable", Text::tr("Large"), Settings::Density::Comfortable, Text::tr("Roomy rows.")},
        }};
        for (const auto& size : sizes) {
            auto* button =
                m_densitySeg->addSegment(QLatin1String(size.objectName), size.name, int(size.density), size.text);
            connect(button, &QToolButton::clicked, this, [density = size.density] { Settings::setDensity(density); });
            page.tabOrder.append(button);
        }
        m_densitySeg->setCurrentValue(int(Settings::density()));
        connect(&Settings::changes(), &Settings::Changes::densityChanged, m_densitySeg, [this] {
            m_densitySeg->setCurrentValue(int(Settings::density()));
        });
        addSettingsRow(page, section, Text::tr("Rows"), Text::tr("How tall they are."), m_densitySeg);

        m_appearanceZoom = new ZoomControl(QStringLiteral("qaflZoom"), section.card);
        addSettingsRow(page, section, Text::tr("Zoom"), Text::tr("Text, rows and pictures together."), m_appearanceZoom);
        m_appearanceZoom->appendToTabOrder(page.tabOrder);
    }

    // The less common choices about text and the list, for the Advanced page.
    void SettingsController::buildDisplaySection(CalmPage& page, QWidget* generalContents)
    {
        auto section = addSection(page, Text::tr("Text and list"), "qaflSectionDisplay");
        if (auto* fontMode = findWidget<QComboBox>(generalContents, "qaflFontMode")) {
            connect(fontMode, &QComboBox::currentIndexChanged, this, [fontMode](int index) {
                if (index >= 0) {
                    Settings::setFontMode(static_cast<Settings::FontMode>(fontMode->itemData(index).toInt()));
                }
            });
            fontMode->setItemText(0, Text::tr("Qafl's own"));
            fontMode->setItemText(1, Text::tr("The computer's"));
            addLabeledOption(page,
                             section,
                             new QLabel(Text::tr("Font"), section.card),
                             fontMode,
                             Text::tr("The letters Qafl is written in."));
        }
        if (auto* fontSize = findWidget<QComboBox>(generalContents, "fontSizeComboBox")) {
            addLabeledOption(page,
                             section,
                             new QLabel(Text::tr("Text size"), section.card),
                             fontSize,
                             Text::tr("Text alone. Zoom, on the Look page, takes everything with it."));
        }
        addSwitch(page,
                  section,
                  findWidget<QCheckBox>(generalContents, "monospaceNotesCheckBox"),
                  Text::tr("Notes in even letters"),
                  Text::tr("Every letter as wide as the next, for code and tables."));
        if (auto* iconStyle = findWidget<QComboBox>(generalContents, "qaflIconStyle")) {
            connect(iconStyle, &QComboBox::currentIndexChanged, this, [iconStyle](int index) {
                if (index >= 0) {
                    Settings::setIconStyle(static_cast<Settings::IconStyle>(iconStyle->itemData(index).toInt()));
                }
            });
            addLabeledOption(page,
                             section,
                             new QLabel(Text::tr("Built-in icons"), section.card),
                             iconStyle,
                             Text::tr("Qafl's outlines, or the colored ones of KeePass."));
        }
        auto* folderIcons = new QCheckBox(section.card);
        folderIcons->setObjectName(QStringLiteral("qaflShowCustomFolderIcons"));
        folderIcons->setChecked(Settings::showCustomFolderIcons());
        connect(folderIcons, &QCheckBox::toggled, this, &Settings::setShowCustomFolderIcons);
        connect(&Settings::changes(), &Settings::Changes::folderIconsChanged, folderIcons, [folderIcons] {
            const QSignalBlocker blocker(folderIcons);
            folderIcons->setChecked(Settings::showCustomFolderIcons());
        });
        addSwitch(page,
                  section,
                  folderIcons,
                  Text::tr("Folders keep their own icons"),
                  Text::tr("The ones they had in KeePass, in place of the outline folder."));
        addSwitch(page,
                  section,
                  findWidget<QCheckBox>(generalContents, "useGroupIconOnEntryCreationCheckBox"),
                  Text::tr("New items take their folder's icon"),
                  Text::tr("When the folder has one other than the usual."));
        auto* savedSearches = new QCheckBox(section.card);
        savedSearches->setObjectName(QStringLiteral("qaflClassicSidebarSearches"));
        savedSearches->setChecked(Settings::classicSidebarSearches());
        connect(savedSearches, &QCheckBox::toggled, this, &Settings::setClassicSidebarSearches);
        addSwitch(page,
                  section,
                  savedSearches,
                  Text::tr("KeePassXC's saved searches"),
                  Text::tr("List them in the sidebar too."));
        finalizeSection(section);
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
                                        : Text::tr("Teal is Qafl's own."));
        }
    }
} // namespace Qafl::SettingsPages::detail
