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

#include "QaflSettingsPages.h"

#include "QaflDialogs.h"
#include "QaflLinks.h"
#include "QaflMotion.h"
#include "QaflPainter.h"
#include "QaflPalette.h"
#include "QaflSettings.h"
#include "QaflSiteLogos.h"
#include "QaflType.h"

#include "autotype/AutoType.h"
#include "config-keepassx.h"
#include "core/Config.h"
#include "gui/AboutDialog.h"
#include "gui/Application.h"
#include "gui/ApplicationSettingsWidget.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/EditWidget.h"
#include "gui/Icons.h"
#include "gui/MainWindow.h"

#include <QAbstractButton>
#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QEvent>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHash>
#include <QHBoxLayout>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMetaObject>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSpacerItem>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStringList>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QTabWidget>
#include <QVariantAnimation>
#include <QVBoxLayout>
#include <QVector>

#include <array>
#include <memory>

namespace Qafl::SettingsPages
{
    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::SettingsPages)
        };

        enum PageIndex
        {
            GeneralPage = 0,
            AppearancePage = 1,
            SecurityPage = 2,
            BrowserPage = 3,
            AutoTypePage = 4,
            AdvancedPage = 5,
            AboutPage = 6,
            PageCount = 7
        };

        bool layoutContainsWidget(QLayout* layout)
        {
            if (!layout) {
                return false;
            }
            for (int i = 0; i < layout->count(); ++i) {
                QLayoutItem* item = layout->itemAt(i);
                if (item->widget()) {
                    return true;
                }
                if (item->layout() && layoutContainsWidget(item->layout())) {
                    return true;
                }
            }
            return false;
        }

        class CategoryRows final : public QStyledItemDelegate
        {
        public:
            explicit CategoryRows(QListWidget* list)
                : QStyledItemDelegate(list)
                , m_list(list)
            {
            }

            QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override
            {
                return {m_list->viewport()->width(), 40};
            }

            void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
            {
                QStyleOptionViewItem item(option);
                initStyleOption(&item, index);
                Painter::drawPrimitive(QStyle::PE_PanelItemViewItem, &item, painter, m_list);

                const auto t = current();
                const bool enabled = item.state & QStyle::State_Enabled;
                const auto iconRect = QStyle::visualRect(
                    item.direction, item.rect, QRect(item.rect.left() + 16, item.rect.center().y() - 7, 16, 16));
                const auto textRect = QStyle::visualRect(
                    item.direction, item.rect, item.rect.adjusted(42, 0, -12, 0));
                painter->save();
                painter->setFont(item.font);
                painter->setPen(QColor(enabled ? t.textPrimary : t.textDisabled));
                const auto mode = enabled ? QIcon::Normal : QIcon::Disabled;
                if (item.icon.isMask()) {
                    auto icon = item.icon.pixmap(iconRect.size(), painter->device()->devicePixelRatioF(), mode);
                    QPainter tint(&icon);
                    tint.setCompositionMode(QPainter::CompositionMode_SourceIn);
                    tint.fillRect(icon.rect(), QColor(enabled ? t.textSecondary : t.iconDisabled));
                    tint.end();
                    painter->drawPixmap(iconRect, icon);
                } else {
                    item.icon.paint(painter, iconRect, Qt::AlignCenter, mode);
                }
                painter->drawText(textRect,
                                  QStyle::visualAlignment(item.direction, Qt::AlignLeading | Qt::AlignVCenter),
                                  item.fontMetrics.elidedText(item.text, Qt::ElideRight, textRect.width()));

                if (item.state & QStyle::State_HasFocus && item.state & QStyle::State_KeyboardFocusChange) {
                    painter->setRenderHint(QPainter::Antialiasing);
                    painter->setPen(QPen(QColor(t.accent), focusRingWidth(1.0)));
                    painter->setBrush(Qt::NoBrush);
                    const int extraInset = isHighContrast() ? 1 : 0;
                    painter->drawRoundedRect(item.rect.adjusted(4, 1 + extraInset, -5, -2 - extraInset), 6, 6);
                }
                painter->restore();
            }

        private:
            QListWidget* const m_list;
        };

        class PageColumnLayout final : public QVBoxLayout
        {
        public:
            using QVBoxLayout::QVBoxLayout;

            int heightForWidth(int width) const override
            {
                return heightsForWidth(width).preferred;
            }

            int minimumHeightForWidth(int width) const override
            {
                return heightsForWidth(width).minimum;
            }

            void invalidate() override
            {
                m_heights.clear();
                QVBoxLayout::invalidate();
            }

        private:
            struct Heights
            {
                int preferred;
                int minimum;
            };

            Heights heightsForWidth(int width) const
            {
                const auto cached = m_heights.constFind(width);
                if (cached != m_heights.cend()) {
                    return *cached;
                }

                // Scroll areas try several widths while accounting for the scrollbar.
                if (m_heights.size() == 8) {
                    m_heights.clear();
                }
                const int preferred = QVBoxLayout::heightForWidth(width);
                // Qt's minimum-height calculation calls heightForWidth() before reading its result.
                // Seed our cache after computing the same width in the base layout.
                auto heights = m_heights.insert(width, {preferred, -1});
                heights->minimum = QVBoxLayout::minimumHeightForWidth(width);
                return *heights;
            }

            mutable QHash<int, Heights> m_heights;
        };

        class ToggleSwitchAnimator final : public QObject
        {
        public:
            explicit ToggleSwitchAnimator(QCheckBox* check)
                : QObject(check)
                , m_check(check)
            {
                m_check->setProperty("qaflToggleSwitch", true);
                m_check->setProperty("qaflToggleProgress", m_check->isChecked() ? 1.0 : 0.0);
                m_check->setCursor(Qt::PointingHandCursor);
                connect(m_check, &QCheckBox::toggled, this, [this](bool checked) {
                    const qreal target = checked ? 1.0 : 0.0;
                    if (m_anim) {
                        m_anim->stop();
                        m_anim->deleteLater();
                        m_anim = nullptr;
                    }
                    if (!Motion::enabled() || !m_check->isVisible()) {
                        m_check->setProperty("qaflToggleProgress", target);
                        m_check->update();
                        return;
                    }
                    const qreal start = m_check->property("qaflToggleProgress").toReal();
                    auto* anim = new QVariantAnimation(this);
                    m_anim = anim;
                    anim->setDuration(130);
                    anim->setEasingCurve(QEasingCurve::OutCubic);
                    anim->setStartValue(start);
                    anim->setEndValue(target);
                    connect(anim, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
                        m_check->setProperty("qaflToggleProgress", value.toReal());
                        m_check->update();
                    });
                    anim->start(QAbstractAnimation::DeleteWhenStopped);
                });
            }

        private:
            QCheckBox* const m_check;
            QPointer<QVariantAnimation> m_anim;
        };

        void enableToggleSwitch(QAbstractButton* control)
        {
            if (auto* check = qobject_cast<QCheckBox*>(control)) {
                if (!check->property("qaflToggleSwitch").toBool()) {
                    new ToggleSwitchAnimator(check);
                }
            }
        }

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
                setMinimumHeight(96);
                Type::apply(this, Type::captionStrong);
                installThemeRefresh(this, [this] { update(); });
            }

            const QString& mode() const
            {
                return m_mode;
            }

            QSize sizeHint() const override
            {
                return {160, 96};
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                const auto colors = current();
                const bool active = isChecked();
                const bool hover = isEnabled() && underMouse();

                QPainter p(this);
                p.setRenderHint(QPainter::Antialiasing);

                const QRectF outer = QRectF(rect()).adjusted(1.0, 1.0, -1.0, -1.0);
                p.setBrush(QColor(active ? colors.accentSubtle : (hover ? colors.bgSurface2 : colors.bgSurface)));
                p.setPen(QPen(QColor(active ? colors.accent : (hover ? colors.borderStrong : colors.borderSubtle)),
                              active ? 2.0 : 1.0));
                p.drawRoundedRect(outer, 9.0, 9.0);

                // Miniature window preview.
                const QRectF mini(outer.left() + 8.0, outer.top() + 8.0, outer.width() - 16.0, 56.0);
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
                    p.fillRect(mini, QColor(tk.bgSurface));
                    p.fillRect(QRectF(mini.left(), mini.top(), railW, mini.height()), QColor(tk.bgWindow));
                    p.fillRect(QRectF(mini.left() + railW, mini.top(), 1.0, mini.height()), QColor(tk.borderSubtle));
                    // Tiny rail nav dots
                    p.setPen(Qt::NoPen);
                    p.setBrush(QColor(tk.accent));
                    p.drawRoundedRect(QRectF(mini.left() + 6.0, mini.top() + 9.0, railW - 12.0, 6.0), 3.0, 3.0);
                    p.setBrush(QColor(tk.borderStrong));
                    p.drawRoundedRect(QRectF(mini.left() + 6.0, mini.top() + 20.0, railW - 14.0, 5.0), 2.5, 2.5);
                    p.drawRoundedRect(QRectF(mini.left() + 6.0, mini.top() + 30.0, railW - 16.0, 5.0), 2.5, 2.5);
                    // Tiny content lines
                    const qreal cx = mini.left() + railW + 9.0;
                    const qreal cw = mini.width() - railW - 18.0;
                    p.setBrush(QColor(tk.borderStrong));
                    p.drawRoundedRect(QRectF(cx, mini.top() + 10.0, cw * 0.68, 6.0), 3.0, 3.0);
                    p.setBrush(QColor(tk.borderSubtle));
                    p.drawRoundedRect(QRectF(cx, mini.top() + 22.0, cw * 0.48, 5.0), 2.5, 2.5);
                    p.setBrush(QColor(tk.accent));
                    p.drawRoundedRect(QRectF(cx, mini.top() + 35.0, cw * 0.34, 8.0), 4.0, 4.0);
                    p.restore();
                };

                if (m_mode == QLatin1String("light")) {
                    drawMiniHalf(mini, lightT);
                } else if (m_mode == QLatin1String("dark")) {
                    drawMiniHalf(mini, darkT);
                } else {
                    const QRectF leftHalf(mini.left(), mini.top(), mini.width() * 0.5, mini.height());
                    const QRectF rightHalf(mini.left() + mini.width() * 0.5, mini.top(), mini.width() * 0.5, mini.height());
                    drawMiniHalf(leftHalf, lightT);
                    drawMiniHalf(rightHalf, darkT);
                    p.setPen(QPen(QColor(colors.borderStrong), 1.0));
                    p.drawLine(QPointF(mini.center().x(), mini.top()), QPointF(mini.center().x(), mini.bottom()));
                }
                p.restore();

                p.setPen(QPen(QColor(colors.borderSubtle), 1.0));
                p.setBrush(Qt::NoBrush);
                p.drawRoundedRect(mini, 6.0, 6.0);

                // Active checkmark badge on top-trailing corner of mini preview.
                if (active) {
                    const qreal badge = 16.0;
                    const qreal bx = isRightToLeft() ? (mini.left() + 5.0) : (mini.right() - badge - 5.0);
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

                // Label below mini preview.
                const QRectF labelRect(outer.left() + 6.0, mini.bottom() + 4.0, outer.width() - 12.0, outer.bottom() - mini.bottom() - 6.0);
                p.setFont(font());
                p.setPen(QColor(active ? colors.accentSubtleText : colors.textPrimary));
                p.drawText(labelRect, Qt::AlignCenter | Qt::TextSingleLine, text());

                if (hasFocus()) {
                    const qreal ring = focusRingWidth(2.0);
                    p.setPen(QPen(QColor(colors.accent), ring));
                    p.setBrush(Qt::NoBrush);
                    p.drawRoundedRect(QRectF(rect()).adjusted(ring / 2.0, ring / 2.0, -ring / 2.0, -ring / 2.0), 9.0, 9.0);
                }
            }

        private:
            QString m_mode;
        };

        void addOptionRow(Section& section, QWidget* row, bool indented, bool initiallyHidden = false)
        {
            row->setProperty("qaflSettingsRow", true);
            row->setProperty("qaflBaseHidden", initiallyHidden);
            if (!indented && section.optionsLayout->count() > 0) {
                auto* divider = new QFrame(section.card ? static_cast<QWidget*>(section.card) : section.widget);
                divider->setProperty("qaflSettingsDivider", true);
                divider->setProperty("qaflDividerForRow", QVariant::fromValue<QObject*>(row));
                divider->setFixedHeight(1);
                if (initiallyHidden) {
                    divider->hide();
                }
                section.optionsLayout->addWidget(divider);
            }
            if (!indented) {
                section.optionsLayout->addWidget(row);
                return;
            }
            auto* leading = new QHBoxLayout;
            leading->setContentsMargins(0, 0, 0, 0);
            leading->setSpacing(0);
            leading->addSpacing(SubOptionIndent);
            leading->addWidget(row, 1);
            section.optionsLayout->addLayout(leading);
        }

        void addBackupPathOption(CalmPage& page,
                                 Section& section,
                                 QLabel* label,
                                 QLineEdit* pathEdit,
                                 QPushButton* browseButton,
                                 const QString& description)
        {
            if (!pathEdit || !browseButton) {
                return;
            }
            auto* row = new QWidget(section.card ? static_cast<QWidget*>(section.card) : section.widget);
            auto* rowLayout = new QVBoxLayout(row);
            rowLayout->setContentsMargins(0, 0, 0, 0);
            rowLayout->setSpacing(4);

            if (label) {
                label->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                label->setBuddy(pathEdit);
                rowLayout->addWidget(label);
            }
            auto* inputRow = new QHBoxLayout();
            inputRow->setContentsMargins(0, 0, 0, 0);
            inputRow->setSpacing(8);
            pathEdit->setLayoutDirection(Qt::LeftToRight);
            pathEdit->setAccessibleDescription(description);
            browseButton->setAccessibleDescription(description);
            inputRow->addWidget(pathEdit, 1);
            inputRow->addWidget(browseButton, 0);
            rowLayout->addLayout(inputRow);
            rowLayout->addWidget(makeCaption(row, description));

            addOptionRow(section, row, true);
            ++section.visibleOptions;
            page.tabOrder.append(pathEdit);
            page.tabOrder.append(browseButton);
        }

        class SettingsController final : public QObject
        {
        public:
            explicit SettingsController(ApplicationSettingsWidget* dialog)
                : QObject(dialog)
                , m_dialog(dialog)
                , m_categories(dialog->findChild<QListWidget*>("categoryList"))
                , m_stack(dialog->findChild<QStackedWidget*>("stackedWidget"))
            {
                m_dialog->installEventFilter(this);
                m_stack->installEventFilter(this);

                configureCategoryList(m_categories);
                m_categories->setAccessibleName(QCoreApplication::translate("MainWindow", "Settings"));
                installSearchField();

                buildPages();
                updateSidebarWidth(m_categories);
                refreshRichText();
            }

            void openGeneralBackups()
            {
                if (m_search && !m_search->text().isEmpty()) {
                    m_search->clear();
                }
                m_categories->setCurrentRow(GeneralPage);
                m_stack->setCurrentIndex(GeneralPage);
                if (auto* target = m_generalScroll->findChild<QCheckBox*>("backupBeforeSaveCheckBox")) {
                    m_generalScroll->ensureWidgetVisible(target, 20, 40);
                    target->setFocus(Qt::OtherFocusReason);
                }
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (watched == m_stack) {
                    if (event->type() == QEvent::ChildAdded && !m_absorbQueued) {
                        m_absorbQueued = true;
                        QMetaObject::invokeMethod(
                            this,
                            [this] {
                                m_absorbQueued = false;
                                absorbExtraPages();
                            },
                            Qt::QueuedConnection);
                    }
                    return false;
                }
                if (watched == m_dialog) {
                    switch (event->type()) {
                    case QEvent::Show:
                        absorbExtraPages();
                        if (m_neutrals) {
                            const QSignalBlocker blocker(m_neutrals);
                            m_neutrals->setCurrentIndex(m_neutrals->findData(int(Settings::neutrals())));
                        }
                        break;
                    case QEvent::FontChange:
                        updateSidebarWidth(m_categories);
                        refreshGroupBoxMargins();
                        break;
                    case QEvent::PaletteChange:
                    case QEvent::LayoutDirectionChange:
                        refreshRichText();
                        m_categories->viewport()->update();
                        break;
                    default:
                        break;
                    }
                }
                return QObject::eventFilter(watched, event);
            }

        private:
            struct DetachedPage
            {
                QString title;
                QWidget* widget = nullptr;
            };

            void buildPages()
            {
                const QSignalBlocker stackBlocker(m_stack);
                const QSignalBlocker listBlocker(m_categories);

                // Detach upstream pages before removing their scroll wrappers.
                QWidget* generalWidget = nullptr;
                QWidget* securityWidget = nullptr;
                QWidget* browserWidget = nullptr;
                QVector<DetachedPage> initialExtras;

                const int initialCount = m_stack->count();
                for (int i = 0; i < initialCount; ++i) {
                    QWidget* stacked = m_stack->widget(0);
                    QString title;
                    if (m_categories->count() > 0) {
                        std::unique_ptr<QListWidgetItem> item(m_categories->takeItem(0));
                        title = item->text();
                    }
                    m_stack->removeWidget(stacked);

                    QWidget* content = stacked;
                    auto* wrapper = qobject_cast<QScrollArea*>(stacked);
                    if (wrapper && wrapper->widget()) {
                        content = wrapper->takeWidget();
                    }
                    content->setParent(m_dialog);

                    if (i == 0) {
                        generalWidget = content;
                    } else if (i == 1) {
                        securityWidget = content;
                    } else if (content->objectName() == QLatin1String("BrowserSettingsWidget")) {
                        browserWidget = content;
                    } else {
                        initialExtras.append({title, content});
                    }

                    if (wrapper && wrapper != content) {
                        delete wrapper;
                    }
                }
                m_categories->clear();

                // Locate upstream containers inside generalWidget before moving controls out.
                QWidget* generalContents = nullptr;
                if (generalWidget) {
                    if (auto* innerScroll = generalWidget->findChild<QScrollArea*>("scrollArea")) {
                        generalContents = innerScroll->takeWidget();
                    }
                    if (!generalContents) {
                        generalContents = generalWidget->findChild<QWidget*>("scrollAreaWidgetContents");
                    }
                }

                // Build the 7 calm pages in fixed order.
                buildGeneralPage(generalWidget, generalContents);
                buildAppearancePage(generalContents);
                buildSecurityPage(securityWidget, generalContents);
                buildBrowserPage(browserWidget);
                buildAutoTypePage(generalWidget);
                buildAdvancedPage(generalWidget, generalContents, securityWidget, initialExtras);
                buildAboutPage();

                m_categories->setCurrentRow(GeneralPage);
                m_stack->setCurrentIndex(GeneralPage);
            }

            void registerPage(const QString& title, const char* iconName, QScrollArea* page)
            {
                m_stack->addWidget(page);
                auto* item = new QListWidgetItem(icons()->icon(QLatin1String(iconName)), title);
                m_categories->addItem(item);
            }

            void buildGeneralPage(QWidget* generalWidget, QWidget* generalContents)
            {
                auto page = createScrollPage(m_stack, "qaflSettingsGeneralScroll", "qaflSettingsGeneralPage");
                m_generalScroll = page.scroll;

                // Section 1: Startup & notification area
                auto startup = addSection(page, Text::tr("Startup and tray"), "qaflSectionStartup");
                addCheckOption(
                    page,
                    startup,
                    findWidget<QCheckBox>(generalContents, "systrayShowCheckBox", generalWidget),
                    Text::tr("Keep Qafl in the notification area so you can open or lock your vault quickly."));
                addCheckOption(
                    page,
                    startup,
                    findWidget<QCheckBox>(generalContents, "systrayMinimizeToTrayCheckBox", generalWidget),
                    Text::tr("Hide the window to the notification area instead of the taskbar when minimized."),
                    true);
                addCheckOption(
                    page,
                    startup,
                    findWidget<QCheckBox>(generalContents, "minimizeOnCloseCheckBox", generalWidget),
                    Text::tr("Keep Qafl running in the background when you close the main window."),
                    true);
                addCheckOption(
                    page,
                    startup,
                    findWidget<QCheckBox>(generalContents, "launchAtStartup", generalWidget),
                    Text::tr("Open Qafl automatically when you sign in to your computer."));
                addCheckOption(
                    page,
                    startup,
                    findWidget<QCheckBox>(generalContents, "systrayMinimizeOnStartup", generalWidget),
                    Text::tr("Start Qafl minimized in the background."));
                addLabeledOption(page,
                                 startup,
                                 findWidget<QLabel>(generalContents, "qaflOpenToLabel"),
                                 findWidget<QComboBox>(generalContents, "qaflOpenTo"),
                                 Text::tr("Choose what you see after you unlock a vault."));
                finalizeSection(startup);

                // Section 2: Vaults & saving
                auto vaults = addSection(page, Text::tr("Vaults and saving"), "qaflSectionVaults");
                addCheckSpinOption(
                    page,
                    vaults,
                    findWidget<QCheckBox>(generalContents, "rememberLastDatabasesCheckBox", generalWidget),
                    findWidget<QSpinBox>(generalContents, "rememberLastDatabasesSpinbox", generalWidget),
                    Text::tr("Keep a list of recently opened vaults on the welcome screen and in the menu."));
                addCheckOption(
                    page,
                    vaults,
                    findWidget<QCheckBox>(generalContents, "openPreviousDatabasesOnStartupCheckBox", generalWidget),
                    Text::tr("Reopen the vaults that were open the last time you closed Qafl."),
                    true);
                addCheckOption(
                    page,
                    vaults,
                    findWidget<QCheckBox>(generalContents, "rememberLastKeyFilesCheckBox", generalWidget),
                    Text::tr("Pre-fill the last key file or hardware key used to unlock each vault."),
                    true);
                addCheckOption(
                    page,
                    vaults,
                    findWidget<QCheckBox>(generalContents, "autoSaveAfterEveryChangeCheckBox", generalWidget),
                    Text::tr("Write changes to your vault file right away so edits are never lost."));
                addCheckOption(
                    page,
                    vaults,
                    findWidget<QCheckBox>(generalContents, "autoSaveOnExitCheckBox", generalWidget),
                    Text::tr("Save pending changes before locking or closing a vault."));
                addCheckOption(
                    page,
                    vaults,
                    findWidget<QCheckBox>(generalContents, "backupBeforeSaveCheckBox", generalWidget),
                    Text::tr("Create a backup copy of your vault file before every save."));
                addBackupPathOption(
                    page,
                    vaults,
                    findWidget<QLabel>(generalContents, "label", generalWidget),
                    findWidget<QLineEdit>(generalContents, "backupFilePath", generalWidget),
                    findWidget<QPushButton>(generalContents, "backupFilePathPicker", generalWidget),
                    Text::tr("Folder and filename pattern for automatic backups. Use {DB_FILENAME} for the vault name."));
                finalizeSection(vaults);

                // Section 3: Language
                auto language = addSection(page, Text::tr("Language"), "qaflSectionLanguage");
                if (auto* restartHint = findWidget<QLabel>(generalContents, "languageLabel_3", generalWidget)) {
                    restartHint->hide();
                }
                addLabeledOption(
                    page,
                    language,
                    findWidget<QLabel>(generalContents, "languageLabel_2", generalWidget),
                    findWidget<QComboBox>(generalContents, "languageComboBox", generalWidget),
                    Text::tr("Choose the display language for Qafl. Restart Qafl to apply a language change."));
                finalizeSection(language);

                // Section 4: Keyboard shortcuts
                auto shortcuts = addSection(page, Text::tr("Keyboard shortcuts"), "qaflSectionShortcuts");
                auto* shortcutLabel = findWidget<QLabel>(generalContents, "autoTypeShortcutLabel", generalWidget);
                m_shortcutWidget = findWidget<QLineEdit>(generalContents, "autoTypeShortcutWidget", generalWidget);
                auto* configureWidget =
                    findWidget<QWidget>(generalContents, "autoTypeShortcutConfigureWidget", generalWidget);
                auto* configureLabel =
                    findWidget<QLabel>(generalContents, "autoTypeShortcutConfigureLabel", generalWidget);
                m_shortcutConfigureButton =
                    findWidget<QPushButton>(generalContents, "autoTypeShortcutConfigureButton", generalWidget);

                const QString shortcutDesc =
                    Text::tr("Fill in the last window from anywhere on your computer using global Auto-Type.");
                auto* shortcutRow = new QWidget(shortcuts.widget);
                auto* shortcutRowLayout = new QVBoxLayout(shortcutRow);
                shortcutRowLayout->setContentsMargins(0, 0, 0, 0);
                shortcutRowLayout->setSpacing(4);

                auto* top = new QHBoxLayout();
                top->setContentsMargins(0, 0, 0, 0);
                top->setSpacing(12);
                if (shortcutLabel) {
                    shortcutLabel->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                    if (m_shortcutWidget) {
                        shortcutLabel->setBuddy(m_shortcutWidget);
                    }
                    top->addWidget(shortcutLabel, 1);
                }
                if (m_shortcutWidget) {
                    m_shortcutWidget->setLayoutDirection(Qt::LeftToRight);
                    m_shortcutWidget->setMinimumWidth(qMax(m_shortcutWidget->minimumWidth(), ComboMinWidth));
                    m_shortcutWidget->setAccessibleDescription(shortcutDesc);
                    top->addWidget(m_shortcutWidget, 0);
                    page.tabOrder.append(m_shortcutWidget);
                }
                if (configureWidget) {
                    if (configureLabel) {
                        configureLabel->setLayoutDirection(Qt::LeftToRight);
                    }
                    if (m_shortcutConfigureButton) {
                        m_shortcutConfigureButton->setAccessibleDescription(shortcutDesc);
                        page.tabOrder.append(m_shortcutConfigureButton);
                    }
                    top->addWidget(configureWidget, 0);
                }
                shortcutRowLayout->addLayout(top);
                shortcutRowLayout->addWidget(makeCaption(shortcutRow, shortcutDesc));
                shortcuts.optionsLayout->addWidget(shortcutRow);

                if (autoType()->isAvailable()) {
                    ++shortcuts.visibleOptions;
                } else {
                    shortcutRow->hide();
                }
                finalizeSection(shortcuts);

                applyTabOrder(page.tabOrder);
                registerPage(Text::tr("General"), "preferences-other", page.scroll);
            }

            void buildAppearancePage(QWidget* generalContents)
            {
                auto page = createScrollPage(m_stack, "qaflSettingsAppearanceScroll", "qaflSettingsAppearancePage");

                // Section 1: Theme & palette
                auto themeSection = addSection(page, Text::tr("Theme and palette"), "qaflSectionTheme");

                auto* previewRow = new QWidget(themeSection.card);
                previewRow->setObjectName(QStringLiteral("qaflThemePreviewCards"));
                auto* previewLayout = new QHBoxLayout(previewRow);
                previewLayout->setContentsMargins(0, 2, 0, 4);
                previewLayout->setSpacing(10);
                auto* cardLight = new ThemePreviewCard("qaflThemeCardLight", QStringLiteral("light"), MainWindow::tr("Light"), previewRow);
                cardLight->setAccessibleDescription(Text::tr("Use the light appearance."));
                auto* cardDark = new ThemePreviewCard("qaflThemeCardDark", QStringLiteral("dark"), MainWindow::tr("Dark"), previewRow);
                cardDark->setAccessibleDescription(Text::tr("Use the dark appearance."));
                auto* cardAuto = new ThemePreviewCard("qaflThemeCardAuto", QStringLiteral("auto"), Text::tr("System"), previewRow);
                cardAuto->setAccessibleDescription(Text::tr("Follow your system appearance."));
                const std::array<ThemePreviewCard*, 3> themeCards{cardLight, cardDark, cardAuto};
                for (auto* card : themeCards) {
                    previewLayout->addWidget(card, 1);
                    connect(card, &QAbstractButton::clicked, this, [mode = card->mode()] {
                        Qafl::applyThemeMode(mode);
                    });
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

                auto* themeCombo = new QComboBox(themeSection.card);
                themeCombo->setObjectName(QStringLiteral("qaflTheme"));
                auto* themeLabel = new QLabel(ApplicationSettingsWidget::tr("Theme:"), themeSection.widget);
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
                    if (auto* menu = m_dialog->window()->findChild<QMenu*>("menuTheme")) {
                        for (auto* action : menu->actions()) {
                            if (action->data() == value) {
                                // Share the View menu's live switching and Classic restart behavior.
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
                    page,
                    themeSection,
                    themeLabel,
                    themeCombo,
                    Text::tr("Follow your system appearance, including high contrast, or choose a theme."));

                m_neutrals = new QComboBox(themeSection.widget);
                m_neutrals->setObjectName(QStringLiteral("qaflNeutrals"));
                auto* neutralsLabel = new QLabel(ApplicationSettingsWidget::tr("Neutrals:"), themeSection.widget);
                neutralsLabel->setObjectName(QStringLiteral("qaflNeutralsLabel"));
                m_neutrals->addItem(ApplicationSettingsWidget::tr("Warm sand / Night teal"),
                                    int(Settings::Neutrals::Warm));
                m_neutrals->addItem(ApplicationSettingsWidget::tr("Cool grey / Charcoal"),
                                    int(Settings::Neutrals::Cool));
                m_neutrals->setCurrentIndex(m_neutrals->findData(int(Settings::neutrals())));
                connect(m_neutrals, &QComboBox::currentIndexChanged, this, [this](int index) {
                    Settings::setNeutrals(static_cast<Settings::Neutrals>(m_neutrals->itemData(index).toInt()));
                });
                addLabeledOption(
                    page,
                    themeSection,
                    neutralsLabel,
                    m_neutrals,
                    Text::tr("Switch between warm sand and night teal or cool grey and charcoal surfaces."));

                addLabeledOption(
                    page,
                    themeSection,
                    findWidget<QLabel>(generalContents, "qaflFontModeLabel"),
                    findWidget<QComboBox>(generalContents, "qaflFontMode"),
                    Text::tr("Use the bundled IBM Plex font family or fall back to your system font."));
                addLabeledOption(
                    page,
                    themeSection,
                    findWidget<QLabel>(generalContents, "fontSizeLabel"),
                    findWidget<QComboBox>(generalContents, "fontSizeComboBox"),
                    Text::tr("Adjust the size of text across Qafl."));
                finalizeSection(themeSection);

                // Section 2: Vault list & icons
                auto listSection = addSection(page, Text::tr("Vault list and icons"), "qaflSectionList");
                addLabeledOption(
                    page,
                    listSection,
                    findWidget<QLabel>(generalContents, "qaflListStyleLabel"),
                    findWidget<QComboBox>(generalContents, "qaflListStyle"),
                    Text::tr("Display items as two-line cards with a side details panel, or as classic columns."));
                addLabeledOption(
                    page,
                    listSection,
                    findWidget<QLabel>(generalContents, "qaflIconStyleLabel"),
                    findWidget<QComboBox>(generalContents, "qaflIconStyle"),
                    Text::tr("Use Qafl's monochrome outline icons or KeePassXC's classic colored icons."));
                addLabeledOption(
                    page,
                    listSection,
                    findWidget<QLabel>(generalContents, "qaflLetterTilesLabel"),
                    findWidget<QComboBox>(generalContents, "qaflLetterTiles"),
                    Text::tr("Show colored monogram tiles for items that do not have a custom icon."));
#ifdef KPXC_FEATURE_NETWORK
                auto* getLogos = new QPushButton(SiteLogos::backfillTitle(), listSection.widget);
                getLogos->setObjectName(QStringLiteral("qaflBackfillSiteLogosButton"));
                getLogos->setAccessibleDescription(
                    Text::tr("Download missing website logos for items in the current vault."));
                listSection.optionsLayout->addWidget(getLogos, 0, Qt::AlignLeading);
                ++listSection.visibleOptions;
                page.tabOrder.append(getLogos);
                auto* window = qobject_cast<MainWindow*>(m_dialog->window());
                auto* tabs = window ? window->findChild<DatabaseTabWidget*>(QStringLiteral("tabWidget")) : nullptr;
                const auto refresh = [tabs, getLogos] {
                    getLogos->setEnabled(tabs && SiteLogos::canFetchForVault(tabs->currentDatabaseWidget()));
                };
                if (tabs) {
                    connect(tabs, &DatabaseTabWidget::activeDatabaseChanged, getLogos, refresh);
                    connect(tabs, &DatabaseTabWidget::databaseLocked, getLogos, refresh);
                    connect(tabs, &DatabaseTabWidget::databaseUnlocked, getLogos, refresh);
                    connect(getLogos, &QPushButton::clicked, tabs, [tabs] {
                        SiteLogos::backfillVault(tabs->currentDatabaseWidget());
                    });
                }
                refresh();
#endif
                finalizeSection(listSection);

                auto sidebar = addSection(page, Text::tr("Sidebar shows"), "qaflSectionSidebar");
                auto* classicSearches = new QCheckBox(Text::tr("Built-in searches (classic)"), sidebar.widget);
                classicSearches->setObjectName(QStringLiteral("qaflClassicSidebarSearches"));
                classicSearches->setChecked(Settings::classicSidebarSearches());
                addCheckOption(
                    page,
                    sidebar,
                    classicSearches,
                    Text::tr("Show built-in saved searches such as Expired and Weak in the sidebar."));
                connect(classicSearches, &QCheckBox::toggled, this, &Settings::setClassicSidebarSearches);
                finalizeSection(sidebar);

                // Section 3: Window & display
                auto displaySection = addSection(page, Text::tr("Window and display"), "qaflSectionDisplay");
                addLabeledOption(
                    page,
                    displaySection,
                    findWidget<QLabel>(generalContents, "trayIconAppearanceLabel"),
                    findWidget<QComboBox>(generalContents, "trayIconAppearance"),
                    Text::tr("Choose how the notification area icon adapts to your taskbar."));
                addLabeledOption(
                    page,
                    displaySection,
                    findWidget<QLabel>(generalContents, "toolButtonStyleLabel"),
                    findWidget<QComboBox>(generalContents, "toolButtonStyleComboBox"),
                    Text::tr("Choose whether toolbar buttons show icons, text, or both in classic mode."));
                addCheckOption(
                    page,
                    displaySection,
                    findWidget<QCheckBox>(generalContents, "toolbarShowCheckBox"),
                    Text::tr("Show the main toolbar at the top of the window."));
                addCheckOption(
                    page,
                    displaySection,
                    findWidget<QCheckBox>(generalContents, "toolbarMovableCheckBox"),
                    Text::tr("Allow dragging the classic toolbar to a different edge of the window."));
                addCheckOption(
                    page,
                    displaySection,
                    findWidget<QCheckBox>(generalContents, "menubarShowCheckBox"),
                    Text::tr("Keep the classic menu bar visible instead of revealing it with Alt."));
                addCheckOption(
                    page,
                    displaySection,
                    findWidget<QCheckBox>(generalContents, "colorPasswordsCheckBox"),
                    Text::tr("Highlight letters, digits, and symbols in different colors so passwords are easier to read."));
                addCheckOption(
                    page,
                    displaySection,
                    findWidget<QCheckBox>(generalContents, "monospaceNotesCheckBox"),
                    Text::tr("Display item notes in a fixed-width font for aligned text and recovery codes."));
                finalizeSection(displaySection);

                applyTabOrder(page.tabOrder);
                registerPage(Text::tr("Appearance"), "preferences-desktop-icons", page.scroll);
            }

            void buildSecurityPage(QWidget* securityWidget, QWidget* generalContents)
            {
                auto page = createScrollPage(m_stack, "qaflSettingsSecurityScroll", "qaflSettingsSecurityPage");

                // Section 1: Clipboard & locking
                auto locking = addSection(page, Text::tr("Clipboard and locking"), "qaflSectionLocking");
                addCheckSpinOption(
                    page,
                    locking,
                    findWidget<QCheckBox>(securityWidget, "clearClipboardCheckBox"),
                    findWidget<QSpinBox>(securityWidget, "clearClipboardSpinBox"),
                    Text::tr("Erase copied usernames and passwords from the clipboard after this many seconds."));
                addCheckSpinOption(
                    page,
                    locking,
                    findWidget<QCheckBox>(securityWidget, "lockDatabaseIdleCheckBox"),
                    findWidget<QSpinBox>(securityWidget, "lockDatabaseIdleSpinBox"),
                    Text::tr("Lock all open vaults after you stop using your computer for this long."));
                addCheckOption(
                    page,
                    locking,
                    findWidget<QCheckBox>(securityWidget, "lockDatabaseOnScreenLockCheckBox"),
                    Text::tr("Lock your vaults immediately when your computer locks, sleeps, or you close the lid."));
                addCheckOption(
                    page,
                    locking,
                    findWidget<QCheckBox>(securityWidget, "lockDatabasesOnUserSwitchCheckBox"),
                    Text::tr("Lock your vaults when switching to another user account."));
                addCheckOption(
                    page,
                    locking,
                    findWidget<QCheckBox>(securityWidget, "lockDatabaseMinimizeCheckBox"),
                    Text::tr("Lock open vaults whenever you minimize Qafl."));
                addCheckOption(
                    page,
                    locking,
                    findWidget<QCheckBox>(securityWidget, "quickUnlockCheckBox"),
                    Text::tr("Unlock an already-opened vault with Windows Hello or Touch ID instead of retyping your master password."));
                finalizeSection(locking);

                // Section 2: Privacy & confirmations
                auto privacy = addSection(page, Text::tr("Privacy and confirmations"), "qaflSectionPrivacy");
                addCheckOption(
                    page,
                    privacy,
                    findWidget<QCheckBox>(securityWidget, "passwordsHiddenCheckBox"),
                    Text::tr("Keep passwords masked by default while creating or editing an item."));
                addCheckOption(
                    page,
                    privacy,
                    findWidget<QCheckBox>(securityWidget, "passwordPreviewCleartextCheckBox"),
                    Text::tr("Hide passwords in the details card until you reveal them."));
                addCheckOption(
                    page,
                    privacy,
                    findWidget<QCheckBox>(securityWidget, "hideTotpCheckBox"),
                    Text::tr("Hide one-time verification codes in the details card until you reveal them."));
                addCheckOption(
                    page,
                    privacy,
                    findWidget<QCheckBox>(securityWidget, "hideNotesCheckBox"),
                    Text::tr("Hide item notes in the details card until you choose to view them."));
                addCheckOption(
                    page,
                    privacy,
                    findWidget<QCheckBox>(generalContents, "ConfirmMoveEntryToRecycleBinCheckBox"),
                    Text::tr("Ask before moving an item to the recycle bin."));
                addCheckOption(page,
                               privacy,
                               findWidget<QCheckBox>(generalContents, "qaflFetchSiteLogos"),
                               Settings::fetchSiteLogosDescription());
#ifdef KPXC_FEATURE_NETWORK
                auto* clearCache = new QPushButton(Text::tr("Clear cached logos"), privacy.widget);
                clearCache->setObjectName(QStringLiteral("qaflClearLogoCacheButton"));
                clearCache->setProperty("qaflDialogAction", QStringLiteral("secondary"));
                clearCache->setAccessibleDescription(
                    Text::tr("Remove website logos stored locally in the 30-day cache."));
                connect(clearCache, &QPushButton::clicked, clearCache, [clearCache] {
                    SiteLogos::clearLogoCache();
                    clearCache->setText(Text::tr("Cleared cached logos"));
                });
                privacy.optionsLayout->addWidget(clearCache, 0, Qt::AlignLeading);
                ++privacy.visibleOptions;
                page.tabOrder.append(clearCache);
#endif
                finalizeSection(privacy);

                applyTabOrder(page.tabOrder);
                registerPage(Text::tr("Security"), "security-high", page.scroll);
            }

            void buildBrowserPage(QWidget* browserWidget)
            {
                auto page = createScrollPage(m_stack, "qaflSettingsBrowserScroll", "qaflSettingsBrowserPage");
                m_browserColumn = page.column;
                m_browserLayout = page.layout;
                if (browserWidget) {
                    attachBrowserWidget(browserWidget);
                } else {
                    m_browserUnavailableLabel =
                        makeCaption(page.column, Text::tr("Browser integration is not included in this build."));
                    page.layout->addWidget(m_browserUnavailableLabel);
                }
                registerPage(Text::tr("Browser"), "internet-web-browser", page.scroll);
            }

            void attachBrowserWidget(QWidget* browserWidget)
            {
                if (!browserWidget || !m_browserLayout) {
                    return;
                }
                if (m_browserUnavailableLabel) {
                    m_browserUnavailableLabel->hide();
                }
                m_browserWidget = browserWidget;
                browserWidget->setParent(m_browserColumn);
                browserWidget->show();
                polishUpstreamWidgets(browserWidget);
                m_browserLayout->addWidget(browserWidget);
            }

            void buildAutoTypePage(QWidget* generalWidget)
            {
                auto page = createScrollPage(m_stack, "qaflSettingsAutoTypeScroll", "qaflSettingsAutoTypePage");

                const bool available = autoType()->isAvailable();

                if (available) {
                    m_autoTypeShortcutNote = new QLabel(page.column);
                    m_autoTypeShortcutNote->setObjectName(QStringLiteral("qaflAutoTypeShortcutNote"));
                    m_autoTypeShortcutNote->setWordWrap(true);
                    m_autoTypeShortcutNote->setAlignment(Qt::AlignLeading | Qt::AlignTop);
                    m_autoTypeShortcutNote->setProperty("qaflSecondary", true);
                    Type::apply(m_autoTypeShortcutNote, Type::caption);
                    m_autoTypeShortcutNote->setTextInteractionFlags(Qt::LinksAccessibleByMouse
                                                                    | Qt::LinksAccessibleByKeyboard);
                    m_autoTypeShortcutNote->setOpenExternalLinks(false);
                    m_autoTypeShortcutNote->setAccessibleDescription(
                        Text::tr("Switch to General, Keyboard shortcuts to change the global Auto-Type shortcut."));
                    connect(m_autoTypeShortcutNote, &QLabel::linkActivated, this, [this] {
                        m_categories->setCurrentRow(GeneralPage);
                        m_stack->setCurrentIndex(GeneralPage);
                        QWidget* target = (m_shortcutWidget && !m_shortcutWidget->isHidden())
                            ? static_cast<QWidget*>(m_shortcutWidget.data())
                            : static_cast<QWidget*>(m_shortcutConfigureButton.data());
                        if (target && m_generalScroll) {
                            m_generalScroll->ensureWidgetVisible(target, 20, 40);
                            target->setFocus(Qt::OtherFocusReason);
                        }
                    });
                    page.layout->addWidget(m_autoTypeShortcutNote);
                } else {
                    auto* unavailable =
                        makeCaption(page.column, Text::tr("Auto-Type is not available on this platform."));
                    unavailable->setObjectName(QStringLiteral("qaflAutoTypeUnavailable"));
                    page.layout->addWidget(unavailable);
                }

                // Section 1: Confirmation & matching
                auto matching = addSection(page, Text::tr("Confirmation and matching"), "qaflSectionAutoTypeMatching");
                addCheckOption(
                    page,
                    matching,
                    findWidget<QCheckBox>(generalWidget, "autoTypeAskCheckBox"),
                    Text::tr("Show a confirmation dialog before typing credentials into another window."));
                addCheckOption(
                    page,
                    matching,
                    findWidget<QCheckBox>(generalWidget, "autoTypeSkipMainWindowConfirmationCheckBox"),
                    Text::tr("Type right away when you trigger Auto-Type directly from the Qafl window."),
                    true);
                addCheckOption(
                    page,
                    matching,
                    findWidget<QCheckBox>(generalWidget, "autoTypeEntryTitleMatchCheckBox"),
                    Text::tr("Match items whose title appears in the target window's title bar."));
                addCheckOption(
                    page,
                    matching,
                    findWidget<QCheckBox>(generalWidget, "autoTypeEntryURLMatchCheckBox"),
                    Text::tr("Match items whose website address appears in the target window's title."));
                addCheckOption(
                    page,
                    matching,
                    findWidget<QCheckBox>(generalWidget, "autoTypeHideExpiredEntryCheckBox"),
                    Text::tr("Exclude expired items when picking a match for Auto-Type."));
                addCheckOption(
                    page,
                    matching,
                    findWidget<QCheckBox>(generalWidget, "autoTypeRelockDatabaseCheckBox"),
                    Text::tr("Lock the vault again automatically if it was unlocked only to complete Auto-Type."));
                if (!available) {
                    matching.widget->hide();
                } else {
                    finalizeSection(matching);
                }

                // Section 2: Timing
                auto timing = addSection(page, Text::tr("Timing"), "qaflSectionAutoTypeTiming");
                addLabeledOption(
                    page,
                    timing,
                    findWidget<QLabel>(generalWidget, "autoTypeStartDelayLabel"),
                    findWidget<QSpinBox>(generalWidget, "autoTypeStartDelaySpinBox"),
                    Text::tr("Wait this many milliseconds after switching windows before typing begins."),
                    true);
                addLabeledOption(
                    page,
                    timing,
                    findWidget<QLabel>(generalWidget, "autoTypeDelayLabel"),
                    findWidget<QSpinBox>(generalWidget, "autoTypeDelaySpinBox"),
                    Text::tr("Pause this many milliseconds between each typed keystroke."),
                    true);
                addLabeledOption(
                    page,
                    timing,
                    findWidget<QLabel>(generalWidget, "autoTypeRetypeLabel"),
                    findWidget<QSpinBox>(generalWidget, "autoTypeRetypeTimeSpinBox"),
                    Text::tr("Allow repeating the last Auto-Type item within this many seconds."),
                    true);
                if (!available) {
                    timing.widget->hide();
                } else {
                    finalizeSection(timing);
                }

                // Section 3: Desktop portals (Linux-only; automatically hidden when controls are hidden)
                auto portals = addSection(page, Text::tr("Desktop portals"), "qaflSectionAutoTypePortals");
                addCheckOption(
                    page,
                    portals,
                    findWidget<QCheckBox>(generalWidget, "autoTypePreferDesktopPortalsCheckBox"),
                    Text::tr("Use the Wayland desktop portal backend instead of X11 for Auto-Type."));
                addCheckOption(
                    page,
                    portals,
                    findWidget<QCheckBox>(generalWidget, "autoTypeDesktopPortalPersistConnectionCheckBox"),
                    Text::tr("Keep the remote desktop portal session open after Auto-Type finishes."));
                addCheckOption(
                    page,
                    portals,
                    findWidget<QCheckBox>(generalWidget, "autoTypeDesktopPortalUseClipboardCheckBox"),
                    Text::tr("Use the remote desktop portal when accessing the clipboard during Auto-Type."));
                addLabeledOption(
                    page,
                    portals,
                    findWidget<QLabel>(generalWidget, "autoTypeDesktopPortalPersistModeLabel"),
                    findWidget<QComboBox>(generalWidget, "autoTypeDesktopPortalPersistModeComboBox"),
                    Text::tr("Choose how long the desktop remembers your remote desktop permission."));
                if (!available) {
                    portals.widget->hide();
                } else {
                    finalizeSection(portals);
                }

                applyTabOrder(page.tabOrder);
                registerPage(Text::tr("Auto-Type"), "auto-type", page.scroll);
            }

            void buildAdvancedPage(QWidget* generalWidget,
                                   QWidget* generalContents,
                                   QWidget* securityWidget,
                                   const QVector<DetachedPage>& initialExtras)
            {
                auto page = createScrollPage(m_stack, "qaflSettingsAdvancedScroll", "qaflSettingsAdvancedPage");
                m_advancedHost = page.host;

                auto* intro = new QLabel(
                    Text::tr("Power settings from KeePassXC. Most people never need these."),
                    page.column);
                intro->setObjectName(QStringLiteral("qaflAdvancedIntro"));
                intro->setTextFormat(Qt::PlainText);
                intro->setWordWrap(true);
                intro->setAlignment(Qt::AlignLeading | Qt::AlignTop);
                intro->setProperty("qaflSecondary", true);
                Type::apply(intro, Type::body);
                page.layout->addWidget(intro);

                m_advancedTabs = new QTabWidget(page.column);
                m_advancedTabs->setObjectName(QStringLiteral("qaflAdvancedTabs"));
                styleProperty(m_advancedTabs, "qaflSettingsTabs", true);
                page.layout->addWidget(m_advancedTabs);

                // Extract Reset / Import / Export buttons before polishing generalContents.
                QPushButton* resetButton =
                    generalContents ? generalContents->findChild<QPushButton*>("resetSettingsButton") : nullptr;
                QPushButton* importButton =
                    generalContents ? generalContents->findChild<QPushButton*>("importSettingsButton") : nullptr;
                QPushButton* exportButton =
                    generalContents ? generalContents->findChild<QPushButton*>("exportSettingsButton") : nullptr;

                // Tab 0: Remaining General controls
                if (generalContents) {
                    if (auto* generalGroup = generalContents->findChild<QGroupBox*>("generalGroup")) {
                        // Keep generalGroup (and gridLayout_3) alive for load/saveAppearanceControls, just hidden.
                        generalGroup->hide();
                    }
                    for (const auto* groupName : {"startupGroup", "saveGroup", "entryGroup"}) {
                        if (auto* group = generalContents->findChild<QGroupBox*>(QLatin1String(groupName))) {
                            pruneEmptySubLayouts(group->layout());
                        }
                    }
                    if (auto* contentsLayout = generalContents->layout()) {
                        pruneEmptySubLayouts(contentsLayout);
                        contentsLayout->setContentsMargins(0, 12, 0, 12);
                        contentsLayout->setSpacing(SectionSpacing);
                    }
                    addAdvancedTab(Text::tr("General"), generalContents);
                }

                // Keep the original generalWidget shell owned by Advanced (hidden, no interactive controls left).
                if (generalWidget) {
                    generalWidget->setParent(m_advancedHost);
                    generalWidget->hide();
                }

                // Tab 1: Remaining Security controls
                if (securityWidget) {
                    if (auto* lockGroup = securityWidget->findChild<QGroupBox*>("lockOptionsGroup")) {
                        lockGroup->hide();
                    }
                    if (auto* timeoutsGrid = securityWidget->findChild<QGridLayout*>("gridLayout")) {
                        for (int i = 0; i < timeoutsGrid->count(); ++i) {
                            if (auto* spacer = timeoutsGrid->itemAt(i)->spacerItem()) {
                                spacer->changeSize(40, 0, QSizePolicy::Expanding, QSizePolicy::Fixed);
                            }
                        }
                    }
                    if (auto* secLayout = securityWidget->layout()) {
                        secLayout->setContentsMargins(0, 12, 0, 12);
                        secLayout->setSpacing(SectionSpacing);
                    }
                    addAdvancedTab(Text::tr("Security"), securityWidget);
                }

                for (const auto& extra : initialExtras) {
                    addAdvancedTab(extra.title, extra.widget);
                }

                // Reset / Import / Export buttons at the bottom of Advanced.
                if (resetButton || importButton || exportButton) {
                    auto* divider = new QFrame(page.column);
                    divider->setProperty("qaflSettingsDivider", true);
                    divider->setFrameShape(QFrame::NoFrame);
                    page.layout->addWidget(divider);

                    auto* actionsRow = new QHBoxLayout();
                    actionsRow->setContentsMargins(0, 0, 0, 0);
                    actionsRow->setSpacing(8);
                    if (resetButton) {
                        actionsRow->addWidget(resetButton);
                    }
                    actionsRow->addStretch(1);
                    if (importButton) {
                        actionsRow->addWidget(importButton);
                    }
                    if (exportButton) {
                        actionsRow->addWidget(exportButton);
                    }
                    page.layout->addLayout(actionsRow);
                }

                registerPage(Text::tr("Advanced"), "database-settings", page.scroll);
            }

            void addAdvancedTab(const QString& title, QWidget* content)
            {
                if (!content || !m_advancedTabs) {
                    return;
                }
                content->setParent(m_advancedTabs);
                content->show();
                polishUpstreamWidgets(content);
                if (auto* layout = content->layout()) {
                    const auto margins = layout->contentsMargins();
                    layout->setContentsMargins(0, qMax(margins.top(), 12), 0, margins.bottom());
                }
                m_advancedTabs->addTab(content, title);
            }

            void buildAboutPage()
            {
                auto page = createScrollPage(m_stack, "qaflSettingsAboutScroll", "qaflSettingsAboutPage");
                page.layout->setSpacing(16);

                auto* headerRow = new QHBoxLayout();
                headerRow->setContentsMargins(0, 0, 0, 0);
                headerRow->setSpacing(16);

                headerRow->addWidget(Dialogs::createAboutCrest(page.column), 0, Qt::AlignTop);

                auto* identityCol = new QVBoxLayout();
                identityCol->setContentsMargins(0, 4, 0, 0);
                identityCol->setSpacing(4);

                m_aboutTitle = new QLabel(page.column);
                m_aboutTitle->setObjectName(QStringLiteral("qaflSettingsAboutTitle"));
                m_aboutTitle->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                Type::apply(m_aboutTitle, Type::title);
                identityCol->addWidget(m_aboutTitle);

                auto* versionLabel = new QLabel(
                    Text::tr("Version %1").arg(ltrIsolate(QStringLiteral(QAFL_VERSION_DISPLAY))),
                    page.column);
                versionLabel->setObjectName(QStringLiteral("qaflSettingsAboutVersion"));
                versionLabel->setTextFormat(Qt::PlainText);
                versionLabel->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                Type::apply(versionLabel, Type::bodyStrong);
                identityCol->addWidget(versionLabel);

                auto* baseLabel = new QLabel(
                    Text::tr("Based on KeePassXC %1").arg(ltrIsolate(QStringLiteral(KEEPASSXC_VERSION))),
                    page.column);
                baseLabel->setObjectName(QStringLiteral("qaflSettingsAboutBase"));
                baseLabel->setTextFormat(Qt::PlainText);
                baseLabel->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                baseLabel->setProperty("qaflSecondary", true);
                Type::apply(baseLabel, Type::caption);
                identityCol->addWidget(baseLabel);
                identityCol->addStretch(1);

                headerRow->addLayout(identityCol, 1);
                page.layout->addLayout(headerRow);

                auto* summary = new QLabel(
                    Text::tr("Open your encrypted KeePassXC-compatible vault offline, without a Qafl account."),
                    page.column);
                summary->setObjectName(QStringLiteral("qaflSettingsAboutSummary"));
                summary->setTextFormat(Qt::PlainText);
                summary->setWordWrap(true);
                summary->setAlignment(Qt::AlignLeading | Qt::AlignTop);
                Type::apply(summary, Type::body);
                page.layout->addWidget(summary);

                auto* safetyHeading = new QLabel(Text::tr("How Qafl keeps you safe"), page.column);
                safetyHeading->setTextFormat(Qt::PlainText);
                Type::apply(safetyHeading, Type::subtitle);
                page.layout->addWidget(safetyHeading);
                const auto addSafetyNote = [&page](const char* name, const QString& text) {
                    auto* label = new QLabel(text, page.column);
                    label->setObjectName(QString::fromLatin1(name));
                    label->setTextFormat(Qt::PlainText);
                    label->setWordWrap(true);
                    label->setAlignment(Qt::AlignLeading | Qt::AlignTop);
                    Type::apply(label, Type::body);
                    page.layout->addWidget(label);
                };
                addSafetyNote("qaflAboutNetworkNote",
                              Text::tr("Fetching site logos can contact websites. Turn off Fetch site logos in "
                                       "Security if you do not want those requests. Browser integration shares "
                                       "approved entries with the connected extension."));
                addSafetyNote("qaflAboutBetaNote",
                              Text::tr("Windows beta: keep a separate backup of your vault. Start with sample entries."));

                auto* divider = new QFrame(page.column);
                divider->setProperty("qaflSettingsDivider", true);
                divider->setFrameShape(QFrame::NoFrame);
                page.layout->addWidget(divider);

                auto* linksHeading = new QLabel(Text::tr("Links"), page.column);
                linksHeading->setTextFormat(Qt::PlainText);
                linksHeading->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                Type::apply(linksHeading, Type::subtitle);
                page.layout->addWidget(linksHeading);

                m_aboutLinks = new QLabel(page.column);
                m_aboutLinks->setObjectName(QStringLiteral("qaflSettingsAboutLinks"));
                m_aboutLinks->setWordWrap(true);
                m_aboutLinks->setAlignment(Qt::AlignLeading | Qt::AlignTop);
                m_aboutLinks->setTextInteractionFlags(Qt::LinksAccessibleByMouse | Qt::LinksAccessibleByKeyboard);
                m_aboutLinks->setOpenExternalLinks(true);
                Type::apply(m_aboutLinks, Type::body);
                page.layout->addWidget(m_aboutLinks);

                auto* creditsRow = new QHBoxLayout();
                creditsRow->setContentsMargins(0, 8, 0, 0);
                creditsRow->setSpacing(0);
                auto* creditsButton = new QPushButton(Text::tr("Credits and license…"), page.column);
                creditsButton->setObjectName(QStringLiteral("qaflSettingsAboutDialogButton"));
                creditsButton->setAccessibleDescription(
                    Text::tr("Open the full About dialog with contributors, license, and debug information."));
                connect(creditsButton, &QPushButton::clicked, this, [this] {
                    if (auto* mainWindow = qobject_cast<MainWindow*>(m_dialog->window())) {
                        if (auto* action = mainWindow->findChild<QAction*>("actionAbout")) {
                            action->trigger();
                            return;
                        }
                    }
                    auto* about = new AboutDialog(m_dialog);
                    about->open();
                });
                creditsRow->addWidget(creditsButton, 0);
                creditsRow->addStretch(1);
                page.layout->addLayout(creditsRow);

                page.tabOrder.append(creditsButton);
                applyTabOrder(page.tabOrder);
                registerPage(Text::tr("About"), "help-about", page.scroll);
            }

            void absorbExtraPages()
            {
                if (m_absorbing || m_stack->count() <= PageCount) {
                    return;
                }
                m_absorbing = true;
                const int previousRow = m_categories->currentRow();
                const QSignalBlocker stackBlocker(m_stack);
                const QSignalBlocker listBlocker(m_categories);

                while (m_stack->count() > PageCount) {
                    QWidget* stacked = m_stack->widget(PageCount);
                    QString title;
                    if (m_categories->count() > PageCount) {
                        std::unique_ptr<QListWidgetItem> item(m_categories->takeItem(PageCount));
                        title = item->text();
                    }
                    m_stack->removeWidget(stacked);

                    QWidget* content = stacked;
                    auto* wrapper = qobject_cast<QScrollArea*>(stacked);
                    if (wrapper && wrapper->widget()) {
                        content = wrapper->takeWidget();
                    }
                    if (title.isEmpty()) {
                        title = content->windowTitle();
                    }
                    if (title.isEmpty()) {
                        title = Text::tr("Extra");
                    }

                    if (content->objectName() == QLatin1String("BrowserSettingsWidget") && !m_browserWidget) {
                        attachBrowserWidget(content);
                    } else {
                        addAdvancedTab(title, content);
                    }

                    if (wrapper && wrapper != content) {
                        wrapper->deleteLater();
                    }
                }
                while (m_categories->count() > PageCount) {
                    delete m_categories->takeItem(PageCount);
                }

                const int targetRow = (previousRow >= 0 && previousRow < PageCount) ? previousRow : GeneralPage;
                m_categories->setCurrentRow(targetRow);
                m_stack->setCurrentIndex(targetRow);
                m_absorbing = false;
            }

            void refreshGroupBoxMargins()
            {
                if (m_browserWidget) {
                    for (auto* group : m_browserWidget->findChildren<QGroupBox*>()) {
                        updateGroupBoxLayoutMargin(group);
                    }
                }
                if (m_advancedTabs) {
                    for (auto* group : m_advancedTabs->findChildren<QGroupBox*>()) {
                        updateGroupBoxLayoutMargin(group);
                    }
                }
            }

            void refreshRichText()
            {
                const auto t = current();
                const bool rtl = m_dialog->layoutDirection() == Qt::RightToLeft;
                const QString dir = rtl ? QStringLiteral("rtl") : QStringLiteral("ltr");
                const QString accent = QColor(t.accent).name();
                const QString secondary = QColor(t.textSecondary).name();

                if (m_autoTypeShortcutNote) {
                    const QString link = QStringLiteral("<a style=\"color:%1;\" href=\"#general-shortcuts\">%2</a>")
                                             .arg(accent, Text::tr("Change in General › Keyboard shortcuts").toHtmlEscaped());
                    m_autoTypeShortcutNote->setTextFormat(Qt::RichText);
                    m_autoTypeShortcutNote->setText(
                        QStringLiteral("<div dir=\"%1\">%2</div>")
                            .arg(dir, Text::tr("Global Auto-Type shortcut: %1").toHtmlEscaped().arg(link)));
                }

                if (m_aboutTitle) {
                    QString titleText = Text::tr("Qafl · قفل").toHtmlEscaped();
                    titleText.replace(QStringLiteral("·"),
                                      QStringLiteral("<span style=\"color:%1\">·</span>").arg(secondary));
                    m_aboutTitle->setTextFormat(Qt::RichText);
                    m_aboutTitle->setText(QStringLiteral("<div dir=\"%1\">%2</div>").arg(dir, titleText));
                }

                if (m_aboutLinks) {
                    const auto link = [&accent](const char* url, const QString& label) {
                        return QStringLiteral("<a style=\"color:%1;\" href=\"%2\">%3</a>")
                            .arg(accent, QString::fromLatin1(url), label.toHtmlEscaped());
                    };
                    const QStringList destinations{
                        link(qaflRepo, Text::tr("Qafl on GitHub")),
                        link(qaflIssues, Text::tr("Report a problem")),
                        link("https://keepassxc.org/donate", Text::tr("Support KeePassXC (upstream)")),
                    };
                    m_aboutLinks->setTextFormat(Qt::RichText);
                    m_aboutLinks->setText(
                        QStringLiteral("<div dir=\"%1\">%2</div>")
                            .arg(dir, destinations.join(QStringLiteral("&nbsp; · &nbsp;"))));
                }
            }

            void installSearchField()
            {
                if (!m_categories || !m_categories->parentWidget()) {
                    return;
                }
                auto* railLayout = qobject_cast<QVBoxLayout*>(m_categories->parentWidget()->layout());
                if (!railLayout) {
                    return;
                }
                m_search = new QLineEdit(m_categories->parentWidget());
                m_search->setObjectName(QStringLiteral("qaflSettingsSearch"));
                const auto placeholder = Text::tr("Search settings...");
                m_search->setPlaceholderText(placeholder);
                m_search->setAccessibleName(placeholder);
                m_search->setClearButtonEnabled(true);
                m_search->setMinimumHeight(32);
                Type::apply(m_search, Type::caption);
                auto* searchWrap = new QWidget(m_categories->parentWidget());
                auto* wrapLayout = new QVBoxLayout(searchWrap);
                wrapLayout->setContentsMargins(4, 2, 4, 8);
                wrapLayout->setSpacing(0);
                wrapLayout->addWidget(m_search);
                railLayout->insertWidget(0, searchWrap);
                connect(m_search, &QLineEdit::textChanged, this, &SettingsController::applySearchFilter);
            }

            void applySearchFilter(const QString& rawQuery)
            {
                const QString query = rawQuery.trimmed().toCaseFolded();
                const bool filtering = !query.isEmpty();

                int firstMatchedPage = -1;
                const int currentRow = m_categories->currentRow();
                bool currentStillMatches = false;

                for (int pageIdx = 0; pageIdx < m_stack->count() && pageIdx < m_categories->count(); ++pageIdx) {
                    auto* pageWidget = m_stack->widget(pageIdx);
                    auto* item = m_categories->item(pageIdx);
                    bool pageMatches = !filtering;

                    if (filtering && item && item->text().toCaseFolded().contains(query)) {
                        pageMatches = true;
                    }

                    const auto sections = pageWidget->findChildren<QWidget*>();
                    QList<QWidget*> sectionContainers;
                    for (auto* w : sections) {
                        if (w->property("qaflSettingsSectionContainer").toBool()) {
                            sectionContainers.append(w);
                        }
                    }

                    if (!sectionContainers.isEmpty()) {
                        bool anySectionVisible = false;
                        for (auto* sec : sectionContainers) {
                            const bool baseHidden = sec->property("qaflBaseHidden").toBool();
                            if (baseHidden) {
                                continue;
                            }
                            if (!filtering) {
                                sec->setVisible(true);
                                for (auto* child : sec->findChildren<QWidget*>()) {
                                    if (child->property("qaflSettingsRow").toBool()) {
                                        child->setVisible(!child->property("qaflBaseHidden").toBool());
                                    }
                                }
                                for (auto* div : sec->findChildren<QFrame*>()) {
                                    if (div->property("qaflSettingsDivider").toBool()) {
                                        if (auto* target = qobject_cast<QWidget*>(div->property("qaflDividerForRow").value<QObject*>())) {
                                            div->setVisible(!target->property("qaflBaseHidden").toBool());
                                        }
                                    }
                                }
                                anySectionVisible = true;
                                continue;
                            }

                            QString headingText;
                            if (auto* heading = sec->findChild<QLabel*>(QStringLiteral("qaflSettingsSectionHeading"),
                                                                        Qt::FindDirectChildrenOnly)) {
                                headingText = heading->text().toCaseFolded();
                            }
                            const bool headingMatch = headingText.contains(query)
                                                      || (item && item->text().toCaseFolded().contains(query));

                            bool anyRowMatch = false;
                            bool firstVisibleRowSeen = false;
                            for (auto* child : sec->findChildren<QWidget*>()) {
                                if (!child->property("qaflSettingsRow").toBool()) {
                                    continue;
                                }
                                if (child->property("qaflBaseHidden").toBool()) {
                                    child->setVisible(false);
                                    continue;
                                }
                                bool rowMatch = headingMatch;
                                if (!rowMatch) {
                                    for (auto* btn : child->findChildren<QAbstractButton*>()) {
                                        if (btn->text().toCaseFolded().contains(query)) {
                                            rowMatch = true;
                                            break;
                                        }
                                    }
                                }
                                if (!rowMatch) {
                                    for (auto* lbl : child->findChildren<QLabel*>()) {
                                        if (lbl->text().toCaseFolded().contains(query)) {
                                            rowMatch = true;
                                            break;
                                        }
                                    }
                                }
                                child->setVisible(rowMatch);
                                if (rowMatch) {
                                    anyRowMatch = true;
                                }
                            }
                            for (auto* div : sec->findChildren<QFrame*>()) {
                                if (!div->property("qaflSettingsDivider").toBool()) {
                                    continue;
                                }
                                auto* target = qobject_cast<QWidget*>(div->property("qaflDividerForRow").value<QObject*>());
                                const bool showDiv = target && !target->isHidden() && firstVisibleRowSeen;
                                div->setVisible(showDiv);
                                if (target && !target->isHidden()) {
                                    firstVisibleRowSeen = true;
                                }
                            }
                            // Ensure first visible row never shows a leading divider above it.
                            if (auto* card = sec->findChild<QFrame*>(QString{}, Qt::FindDirectChildrenOnly)) {
                                bool seenRow = false;
                                if (auto* lay = card->layout()) {
                                    for (int i = 0; i < lay->count(); ++i) {
                                        auto* w = lay->itemAt(i)->widget();
                                        if (!w) {
                                            if (auto* sub = lay->itemAt(i)->layout()) {
                                                for (int j = 0; j < sub->count(); ++j) {
                                                    if (auto* sw = sub->itemAt(j)->widget(); sw && !sw->isHidden()) {
                                                        seenRow = true;
                                                    }
                                                }
                                            }
                                            continue;
                                        }
                                        if (w->property("qaflSettingsDivider").toBool()) {
                                            auto* target = qobject_cast<QWidget*>(w->property("qaflDividerForRow").value<QObject*>());
                                            w->setVisible(seenRow && target && !target->isHidden());
                                        } else if (!w->isHidden()) {
                                            seenRow = true;
                                        }
                                    }
                                }
                            }

                            sec->setVisible(anyRowMatch);
                            if (anyRowMatch) {
                                anySectionVisible = true;
                            }
                        }
                        pageMatches = anySectionVisible;
                    } else if (filtering && !pageMatches) {
                        for (auto* lbl : pageWidget->findChildren<QLabel*>()) {
                            if (lbl->text().toCaseFolded().contains(query)) {
                                pageMatches = true;
                                break;
                            }
                        }
                        if (!pageMatches) {
                            for (auto* btn : pageWidget->findChildren<QAbstractButton*>()) {
                                if (btn->text().toCaseFolded().contains(query)) {
                                    pageMatches = true;
                                    break;
                                }
                            }
                        }
                    }

                    if (item) {
                        item->setHidden(filtering && !pageMatches);
                    }
                    if (pageMatches) {
                        if (firstMatchedPage < 0) {
                            firstMatchedPage = pageIdx;
                        }
                        if (pageIdx == currentRow) {
                            currentStillMatches = true;
                        }
                    }
                }

                if (filtering && !currentStillMatches && firstMatchedPage >= 0) {
                    m_categories->setCurrentRow(firstMatchedPage);
                    m_stack->setCurrentIndex(firstMatchedPage);
                }
            }

            ApplicationSettingsWidget* const m_dialog;
            QListWidget* const m_categories;
            QStackedWidget* const m_stack;
            QLineEdit* m_search = nullptr;
            QScrollArea* m_generalScroll = nullptr;
            QComboBox* m_neutrals = nullptr;
            QPointer<QLineEdit> m_shortcutWidget;
            QPointer<QPushButton> m_shortcutConfigureButton;
            QPointer<QLabel> m_autoTypeShortcutNote;
            QWidget* m_browserColumn = nullptr;
            QVBoxLayout* m_browserLayout = nullptr;
            QPointer<QLabel> m_browserUnavailableLabel;
            QPointer<QWidget> m_browserWidget;
            QWidget* m_advancedHost = nullptr;
            QTabWidget* m_advancedTabs = nullptr;
            QPointer<QLabel> m_aboutTitle;
            QPointer<QLabel> m_aboutLinks;
            bool m_absorbQueued = false;
            bool m_absorbing = false;
        };
    } // namespace

    QString ltrIsolate(const QString& text)
    {
        return QChar(0x2066) + text + QChar(0x2069);
    }

    void repolish(QWidget* widget)
    {
        widget->style()->unpolish(widget);
        widget->style()->polish(widget);
        widget->update();
    }

    void styleProperty(QWidget* widget, const char* name, const QVariant& value)
    {
        widget->setProperty(name, value);
        repolish(widget);
    }

    QLabel* makeCaption(QWidget* parent, const QString& text)
    {
        auto* label = new QLabel(text, parent);
        label->setTextFormat(Qt::PlainText);
        label->setWordWrap(true);
        label->setAlignment(Qt::AlignLeading | Qt::AlignTop);
        label->setProperty("qaflSecondary", true);
        Type::apply(label, Type::caption);
        auto policy = label->sizePolicy();
        policy.setVerticalPolicy(QSizePolicy::Minimum);
        label->setSizePolicy(policy);
        return label;
    }

    void pruneEmptySubLayouts(QLayout* layout)
    {
        if (!layout) {
            return;
        }
        for (int i = layout->count() - 1; i >= 0; --i) {
            QLayoutItem* item = layout->itemAt(i);
            if (QLayout* child = item->layout()) {
                pruneEmptySubLayouts(child);
                if (!layoutContainsWidget(child)) {
                    QLayoutItem* removed = layout->takeAt(i);
                    while (QLayoutItem* sub = child->takeAt(0)) {
                        delete sub;
                    }
                    delete removed;
                }
            }
        }
    }

    void updateGroupBoxLayoutMargin(QGroupBox* group)
    {
        if (auto* layout = group->layout()) {
            const int titleHeight = group->title().isEmpty() ? 0 : group->fontMetrics().height();
            const int indicatorHeight = group->isCheckable()
                ? group->style()->pixelMetric(QStyle::PM_IndicatorHeight, nullptr, group)
                : 0;
            const int headingHeight = qMax(titleHeight, indicatorHeight);
            layout->setContentsMargins(0, headingHeight > 0 ? headingHeight + 8 : 0, 0, 0);
        }
    }

    void polishUpstreamWidgets(QWidget* root)
    {
        if (!root) {
            return;
        }
        for (auto* tabs : root->findChildren<QTabWidget*>()) {
            styleProperty(tabs, "qaflSettingsTabs", true);
            for (int i = 0; i < tabs->count(); ++i) {
                if (auto* layout = tabs->widget(i)->layout()) {
                    const auto margins = layout->contentsMargins();
                    layout->setContentsMargins(0, margins.top(), 0, margins.bottom());
                }
            }
        }
        for (auto* group : root->findChildren<QGroupBox*>()) {
            group->setAlignment(Qt::AlignLeading);
            styleProperty(group, "qaflSettingsSection", true);
            Type::apply(group, Type::subtitle);
            updateGroupBoxLayoutMargin(group);
        }
        for (auto* label : root->findChildren<QLabel*>()) {
            if (label->wordWrap() && !label->buddy() && !label->property("qaflSecondary").isValid()) {
                styleProperty(label, "qaflSecondary", true);
            }
        }
        for (auto* spin : root->findChildren<QSpinBox*>()) {
            spin->setLayoutDirection(Qt::LeftToRight);
        }
    }

    void configureDialogChrome(EditWidget* dialog)
    {
        if (!dialog) {
            return;
        }
        if (auto* layout = dialog->layout()) {
            layout->setContentsMargins(24, 16, 24, 16);
            layout->setSpacing(12);
        }
        if (auto* columns = dialog->findChild<QHBoxLayout*>("horizontalLayout")) {
            columns->setSpacing(16);
            columns->setStretch(1, 1);
        }
        auto* headline = dialog->headlineLabel();
        Type::apply(headline, Type::title);
        headline->setWordWrap(true);
        headline->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        if (auto* buttons = dialog->findChild<QDialogButtonBox*>("buttonBox")) {
            if (auto* ok = buttons->button(QDialogButtonBox::Ok)) {
                ok->setText(QCoreApplication::translate("Qafl::Edit::Card", "Save"));
                styleProperty(ok, "qaflDialogAction", "primary");
            }
            if (auto* cancel = buttons->button(QDialogButtonBox::Cancel)) {
                cancel->setText(QCoreApplication::translate("Qafl::Edit::Card", "Cancel"));
            }
            if (auto* close = buttons->button(QDialogButtonBox::Close)) {
                close->setText(QCoreApplication::translate("Qafl::Dialogs", "Close"));
            }
        }
    }

    void configureCategoryList(QListWidget* list)
    {
        if (!list) {
            return;
        }
        list->setProperty("qaflSettingsCategories", true);
        list->setViewMode(QListView::ListMode);
        list->setWordWrap(false);
        list->setVerticalScrollMode(QAbstractItemView::ScrollPerItem);
        // CategoryListWidget reinstalls its default delegate on resize. The column
        // delegate takes precedence while the list's selection and scroll paths stay native.
        list->setItemDelegateForColumn(0, new CategoryRows(list));
    }

    void updateSidebarWidth(QListWidget* list)
    {
        if (!list || !list->parentWidget()) {
            return;
        }
        int sidebarWidth = 192;
        const QFontMetrics fm = list->fontMetrics();
        for (int i = 0; i < list->count(); ++i) {
            sidebarWidth = qMax(sidebarWidth, fm.horizontalAdvance(list->item(i)->text()) + 56);
        }
        list->parentWidget()->setFixedWidth(qMin(sidebarWidth, 224));
        list->viewport()->update();
    }

    CalmPage createScrollPage(QStackedWidget* stack, const char* scrollName, const char* columnName)
    {
        CalmPage page;
        page.scroll = new QScrollArea(stack);
        page.scroll->setObjectName(QLatin1String(scrollName));
        page.scroll->setProperty("qaflSettingsPage", true);
        page.scroll->setFrameShape(QFrame::NoFrame);
        page.scroll->setFrameShadow(QFrame::Plain);
        page.scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        page.scroll->setSizeAdjustPolicy(QScrollArea::AdjustToContents);
        page.scroll->setWidgetResizable(true);
        page.scroll->setAlignment(Qt::AlignLeading | Qt::AlignTop);

        page.host = new QWidget(page.scroll);
        page.host->setMaximumWidth(ColumnMaxWidth + HorizontalPadding * 2);
        auto* hostLayout = new QVBoxLayout(page.host);
        hostLayout->setContentsMargins(HorizontalPadding, 8, HorizontalPadding, HorizontalPadding);
        hostLayout->setSpacing(0);

        page.column = new QWidget(page.host);
        page.column->setObjectName(QLatin1String(columnName));
        page.column->setMaximumWidth(ColumnMaxWidth);
        page.column->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        page.layout = new PageColumnLayout(page.column);
        page.layout->setContentsMargins(0, 0, 0, 0);
        page.layout->setSpacing(SectionSpacing);

        hostLayout->addWidget(page.column);
        hostLayout->addStretch(1);
        page.scroll->setWidget(page.host);
        return page;
    }

    Section addSection(CalmPage& page, const QString& title, const char* objectName)
    {
        Section section;
        section.widget = new QWidget(page.column);
        section.widget->setProperty("qaflSettingsSectionContainer", true);
        if (objectName) {
            section.widget->setObjectName(QLatin1String(objectName));
        }
        auto* outer = new QVBoxLayout(section.widget);
        outer->setContentsMargins(0, 0, 0, 0);
        outer->setSpacing(8);

        auto* heading = new QLabel(title, section.widget);
        heading->setObjectName(QStringLiteral("qaflSettingsSectionHeading"));
        heading->setTextFormat(Qt::PlainText);
        heading->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
        heading->setWordWrap(true);
        Type::apply(heading, Type::subtitle);
        outer->addWidget(heading);

        section.card = new QFrame(section.widget);
        section.card->setProperty("qaflSettingsCard", true);
        section.optionsLayout = new QVBoxLayout(section.card);
        section.optionsLayout->setContentsMargins(16, 14, 16, 14);
        section.optionsLayout->setSpacing(12);
        outer->addWidget(section.card);

        page.layout->addWidget(section.widget);
        return section;
    }

    void finalizeSection(Section& section)
    {
        if (section.visibleOptions == 0) {
            section.widget->setProperty("qaflBaseHidden", true);
            section.widget->hide();
        }
    }

    void addCheckOption(CalmPage& page,
                        Section& section,
                        QAbstractButton* control,
                        const QString& description,
                        bool indented)
    {
        if (!control) {
            return;
        }
        const bool hidden = control->isHidden();
        enableToggleSwitch(control);
        const bool isSwitch = control->property("qaflToggleSwitch").toBool();
        auto* row = new QWidget(section.card ? static_cast<QWidget*>(section.card) : section.widget);
        auto* rowLayout = new QVBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        rowLayout->setSpacing(4);

        control->setAccessibleDescription(description);
        rowLayout->addWidget(control);

        auto* captionRow = new QHBoxLayout();
        captionRow->setContentsMargins(0, 0, 0, 0);
        captionRow->setSpacing(0);
        captionRow->addSpacing(isSwitch ? ToggleTextIndent : CheckboxTextIndent);
        captionRow->addWidget(makeCaption(row, description));
        rowLayout->addLayout(captionRow);

        addOptionRow(section, row, indented, hidden);
        if (hidden) {
            row->hide();
        } else {
            ++section.visibleOptions;
        }
        page.tabOrder.append(control);
    }

    void addCheckSpinOption(CalmPage& page,
                            Section& section,
                            QCheckBox* check,
                            QSpinBox* spin,
                            const QString& description,
                            bool indented)
    {
        if (!check || !spin) {
            return;
        }
        const bool hidden = check->isHidden() && spin->isHidden();
        enableToggleSwitch(check);
        const bool isSwitch = check->property("qaflToggleSwitch").toBool();
        auto* row = new QWidget(section.card ? static_cast<QWidget*>(section.card) : section.widget);
        auto* rowLayout = new QVBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        rowLayout->setSpacing(4);

        auto* top = new QHBoxLayout();
        top->setContentsMargins(0, 0, 0, 0);
        top->setSpacing(12);
        spin->setLayoutDirection(Qt::LeftToRight);
        if (spin->accessibleName().isEmpty()) {
            spin->setAccessibleName(check->text());
        }
        check->setAccessibleDescription(description);
        spin->setAccessibleDescription(description);
        top->addWidget(check, 0, Qt::AlignVCenter);
        top->addStretch(1);
        top->addWidget(spin, 0, Qt::AlignVCenter);
        rowLayout->addLayout(top);

        auto* captionRow = new QHBoxLayout();
        captionRow->setContentsMargins(0, 0, 0, 0);
        captionRow->setSpacing(0);
        captionRow->addSpacing(isSwitch ? ToggleTextIndent : CheckboxTextIndent);
        captionRow->addWidget(makeCaption(row, description));
        rowLayout->addLayout(captionRow);

        addOptionRow(section, row, indented, hidden);
        if (hidden) {
            row->hide();
        } else {
            ++section.visibleOptions;
        }
        page.tabOrder.append(check);
        page.tabOrder.append(spin);
    }

    void addLabeledOption(CalmPage& page,
                          Section& section,
                          QLabel* label,
                          QWidget* control,
                          const QString& description,
                          bool forceLtr,
                          bool indented)
    {
        if (!control) {
            return;
        }
        const bool hidden = control->isHidden();
        auto* row = new QWidget(section.card ? static_cast<QWidget*>(section.card) : section.widget);
        auto* rowLayout = new QVBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        rowLayout->setSpacing(4);

        auto* top = new QHBoxLayout();
        top->setContentsMargins(0, 0, 0, 0);
        top->setSpacing(12);
        if (label) {
            label->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
            label->setBuddy(control);
            top->addWidget(label, 1);
        }
        if (auto* combo = qobject_cast<QComboBox*>(control)) {
            combo->setMinimumWidth(qMax(combo->minimumWidth(), ComboMinWidth));
        }
        if (forceLtr) {
            control->setLayoutDirection(Qt::LeftToRight);
        }
        control->setAccessibleDescription(description);
        top->addWidget(control, 0);
        rowLayout->addLayout(top);
        rowLayout->addWidget(makeCaption(row, description));

        addOptionRow(section, row, indented, hidden);
        if (hidden) {
            row->hide();
        } else {
            ++section.visibleOptions;
        }
        page.tabOrder.append(control);
    }

    void applyTabOrder(const QVector<QWidget*>& order, bool includeHidden)
    {
        QWidget* previous = nullptr;
        for (QWidget* widget : order) {
            if (!widget || (!includeHidden && widget->isHidden())) {
                continue;
            }
            if (previous) {
                QWidget::setTabOrder(previous, widget);
            }
            previous = widget;
        }
    }

    void install(ApplicationSettingsWidget* settings)
    {
        configureDialogChrome(settings);
        auto* controller = new SettingsController(settings);
        controller->setObjectName(QStringLiteral("qaflSettingsController"));
    }

    void openGeneralBackups(ApplicationSettingsWidget* settings)
    {
        if (settings) {
            auto* controller = settings->findChild<QObject*>(QStringLiteral("qaflSettingsController"),
                                                             Qt::FindDirectChildrenOnly);
            if (auto* pages = dynamic_cast<SettingsController*>(controller)) {
                pages->openGeneralBackups();
            }
        }
    }
} // namespace Qafl::SettingsPages
