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

#include "QaflDialogs.h"

#include "QaflLinks.h"
#include "QaflType.h"
#include "QaflPainter.h"
#include "QaflSettings.h"

#include "config-keepassx.h"
#include "core/Config.h"
#include "gui/AboutDialog.h"
#include "gui/Application.h"
#include "gui/ApplicationSettingsWidget.h"
#include "gui/Icons.h"
#include "gui/MainWindow.h"
#include "gui/PasswordGeneratorWidget.h"
#include "gui/PasswordWidget.h"

#include <QAction>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QEvent>
#include <QGridLayout>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPainter>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSlider>
#include <QStackedWidget>
#include <QStyledItemDelegate>
#include <QTabBar>
#include <QTabWidget>
#include <QVBoxLayout>

namespace Qafl::Dialogs
{
    namespace
    {
        struct AboutText
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::Dialogs)
        };

        class AboutCrest : public QLabel
        {
        public:
            explicit AboutCrest(QWidget* parent)
                : QLabel(parent)
            {
                setObjectName("qaflAboutCrest");
                setFixedSize(76, 76);
                setAlignment(Qt::AlignCenter);
                setPixmap(QIcon(":/qafl-brand/qafl-app.svg").pixmap(QSize(56, 56), devicePixelRatioF()));
            }

        protected:
            void paintEvent(QPaintEvent* event) override
            {
                {
                    QPainter painter(this);
                    painter.setRenderHint(QPainter::Antialiasing);
                    painter.setPen(QPen(QColor(current().brass), 1.5));
                    painter.drawRoundedRect(QRectF(1, 1, 74, 74), 19.25, 19.25);
                }
                QLabel::paintEvent(event);
            }
        };

        void setAboutFont(QLabel* label, qreal pixels, QRgb color, QFont::Weight weight = QFont::Normal)
        {
            auto font = label->font();
            font.setPointSizeF(pixels * 72 / label->logicalDpiY());
            font.setWeight(weight);
            label->setFont(font);
            auto palette = label->palette();
            palette.setColor(QPalette::WindowText, QColor(color));
            label->setPalette(palette);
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

        class GeneratorSectionTitle : public QObject
        {
        public:
            explicit GeneratorSectionTitle(QGroupBox* box)
                : QObject(box)
                , m_box(box)
            {
                styleProperty(box, "qaflGeneratorClasses", true);
                Type::apply(box, Type::subtitle);
                box->installEventFilter(this);
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (event->type() != QEvent::Paint) {
                    return QObject::eventFilter(watched, event);
                }

                const auto t = current();
                QPainter painter(m_box);
                painter.setFont(Type::subtitle());
                painter.setPen(QColor(m_box->isEnabled() ? t.textPrimary : t.textDisabled));
                painter.drawText(m_box->rect(),
                                 QStyle::visualAlignment(m_box->layoutDirection(), Qt::AlignLeading | Qt::AlignTop)
                                     | Qt::TextShowMnemonic,
                                 m_box->title());
                return true;
            }

        private:
            QGroupBox* const m_box;
        };

        // The original bar remains the accessible source of the value. Tween only its painted fill.
        class StrengthPaint : public QObject
        {
        public:
            explicit StrengthPaint(QProgressBar* meter)
                : QObject(meter)
                , m_meter(meter)
            {
                meter->setFixedHeight(6);
                meter->installEventFilter(this);
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (event->type() != QEvent::Paint) {
                    return QObject::eventFilter(watched, event);
                }

                const auto t = current();
                const auto quality = static_cast<PasswordHealth::Quality>(m_meter->property("qaflQuality").toInt());
                QRgb color = t.healthCritical;
                switch (quality) {
                case PasswordHealth::Quality::Bad:
                case PasswordHealth::Quality::Poor:
                    break;
                case PasswordHealth::Quality::Weak:
                    color = t.healthBad;
                    break;
                case PasswordHealth::Quality::Good:
                    color = t.healthOk;
                    break;
                case PasswordHealth::Quality::Excellent:
                    color = t.healthExcellent;
                    break;
                }

                const int range = qMax(1, m_meter->maximum() - m_meter->minimum());
                const auto fraction = qBound(0.0, qreal(m_meter->value() - m_meter->minimum()) / range, 1.0);
                QRectF track(m_meter->rect());
                QRectF chunk = track;
                chunk.setWidth(track.width() * fraction);
                if (m_meter->isRightToLeft() != m_meter->invertedAppearance()) {
                    chunk.moveRight(track.right());
                }

                QPainter painter(m_meter);
                painter.setRenderHint(QPainter::Antialiasing);
                painter.setPen(Qt::NoPen);
                painter.setBrush(QColor(t.bgControlHover));
                painter.drawRoundedRect(track, 3, 3);
                painter.setBrush(QColor(color));
                painter.drawRoundedRect(chunk, 3, 3);
                return true;
            }

        private:
            QProgressBar* const m_meter;
        };

        class GeneratorPresentation : public QObject
        {
        public:
            GeneratorPresentation(PasswordGeneratorWidget* generator, QLineEdit* field, QTabWidget* tabs)
                : QObject(generator)
                , m_generator(generator)
                , m_tabs(tabs)
                , m_apply(generator->findChild<QPushButton*>("buttonApply"))
                , m_copy(generator->findChild<QPushButton*>("buttonCopy"))
            {
                for (auto action : field->actions()) {
                    if (action->isCheckable()) {
                        m_visibility = action;
                        connect(action, &QAction::toggled, this, &GeneratorPresentation::refreshVisibilityIcon);
                        break;
                    }
                }
                m_apply->installEventFilter(this);
                generator->installEventFilter(this);
                for (int i = 0; i < m_tabs->count(); ++i) {
                    m_tabs->widget(i)->installEventFilter(this);
                }
                connect(tabs, &QTabWidget::currentChanged, this, &GeneratorPresentation::fitOptions);
                refreshIcons();
                fitOptions();
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if ((event->type() == QEvent::LayoutRequest || event->type() == QEvent::Show) && m_tabs
                           && watched == m_tabs->currentWidget()) {
                    fitOptions();
                } else if (event->type() == QEvent::PaletteChange || event->type() == QEvent::StyleChange
                           || event->type() == QEvent::ShowToParent || event->type() == QEvent::HideToParent) {
                    refreshIcons();
                }
                return QObject::eventFilter(watched, event);
            }

        private:
            void fitOptions()
            {
                if (auto page = m_tabs->currentWidget()) {
                    // The upstream tab widget sizes to the largest page, including controls
                    // that are currently hidden. Leave just the active page's preferred height.
                    m_tabs->setMaximumHeight(page->layout()->sizeHint().height() + m_tabs->tabBar()->sizeHint().height()
                                             + 4);
                }
            }

            void refreshVisibilityIcon()
            {
                if (m_visibility) {
                    m_visibility->setIcon(icons()->icon(m_visibility->isChecked() ? "password-show-on"
                                                                                  : "password-show-off",
                                                      true,
                                                      QColor(current().textSecondary)));
                }
            }

            void refreshIcons()
            {
                const bool primary = m_apply->isHidden();
                const auto t = current();
                styleProperty(m_copy, "qaflDialogAction", primary ? "primary" : "ghost");
                m_copy->setIcon(icons()->icon("clipboard-text", true, QColor(primary ? t.accentOn : t.textSecondary)));
                for (auto match : {std::pair{"buttonGenerate", "refresh"},
                                   std::pair{"buttonAddWordList", "document-new"},
                                   std::pair{"buttonDeleteWordList", "trash"}}) {
                    m_generator->findChild<QPushButton*>(match.first)
                        ->setIcon(icons()->icon(match.second, true, QColor(t.textSecondary)));
                }
                refreshVisibilityIcon();
            }

            PasswordGeneratorWidget* const m_generator;
            const QPointer<QTabWidget> m_tabs;
            QPushButton* const m_apply;
            QPushButton* const m_copy;
            QAction* m_visibility = nullptr;
        };

        class GeneratorSlider : public QObject
        {
        public:
            explicit GeneratorSlider(QSlider* slider)
                : QObject(slider)
                , m_slider(slider)
            {
                slider->setTickPosition(QSlider::NoTicks);
                slider->setProperty("qaflGeneratorSlider", true);
                refresh();
                slider->installEventFilter(this);
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (event->type() == QEvent::LayoutDirectionChange) {
                    refresh();
                }
                return QObject::eventFilter(watched, event);
            }

        private:
            void refresh()
            {
                styleProperty(m_slider, "qaflSliderRtl", m_slider->isRightToLeft());
            }

            QSlider* const m_slider;
        };

        class CategoryRows : public QStyledItemDelegate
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
                    painter->setPen(QColor(t.accent));
                    painter->setBrush(Qt::NoBrush);
                    painter->drawRoundedRect(item.rect.adjusted(4, 1, -5, -2), 6, 6);
                }
                painter->restore();
            }

        private:
            QListWidget* const m_list;
        };

        class SettingsPages : public QObject
        {
        public:
            explicit SettingsPages(ApplicationSettingsWidget* dialog)
                : QObject(dialog)
                , m_categories(dialog->findChild<QListWidget*>("categoryList"))
                , m_stack(dialog->findChild<QStackedWidget*>("stackedWidget"))
            {
                dialog->installEventFilter(this);
                m_stack->installEventFilter(this);
                m_categories->setProperty("qaflSettingsCategories", true);
                m_categories->setViewMode(QListView::ListMode);
                m_categories->setWordWrap(false);
                m_categories->setVerticalScrollMode(QAbstractItemView::ScrollPerItem);
                // CategoryListWidget reinstalls its default delegate on resize. The column
                // delegate takes precedence while the list's selection and scroll paths stay native.
                m_categories->setItemDelegateForColumn(0, new CategoryRows(m_categories));
                installAppearanceChoices(dialog);
                polishPages();
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (watched == m_stack) {
                    if (event->type() == QEvent::ChildAdded && !m_polishQueued) {
                        m_polishQueued = true;
                        QMetaObject::invokeMethod(this, [this] {
                            m_polishQueued = false;
                            polishPages();
                        }, Qt::QueuedConnection);
                    }
                    return false;
                }
                if (event->type() == QEvent::Show) {
                    const QSignalBlocker blocker(m_neutrals);
                    m_neutrals->setCurrentIndex(m_neutrals->findData(int(Settings::neutrals())));
                }
                if (event->type() == QEvent::Show || event->type() == QEvent::FontChange
                    || event->type() == QEvent::PaletteChange) {
                    polishPages();
                }
                return QObject::eventFilter(watched, event);
            }

        private:
            void installAppearanceChoices(ApplicationSettingsWidget* dialog)
            {
                auto grid = dialog->findChild<QGridLayout*>("gridLayout_3");
                auto addChoice = [grid](const char* name, const QString& title) {
                    auto combo = new QComboBox(grid->parentWidget());
                    combo->setObjectName(QLatin1String(name));
                    auto label = new QLabel(title, combo->parentWidget());
                    label->setObjectName(combo->objectName() + QStringLiteral("Label"));
                    label->setBuddy(combo);
                    label->setAlignment(Qt::AlignTrailing | Qt::AlignVCenter);
                    const int row = grid->rowCount();
                    grid->addWidget(label, row, 0);
                    grid->addWidget(combo, row, 1);
                    return combo;
                };
                auto theme = addChoice("qaflTheme", ApplicationSettingsWidget::tr("Theme:"));
                theme->addItem(MainWindow::tr("Automatic"), QStringLiteral("auto"));
                theme->addItem(MainWindow::tr("Light"), QStringLiteral("light"));
                theme->addItem(MainWindow::tr("Dark"), QStringLiteral("dark"));
                if (qobject_cast<MainWindow*>(dialog->window())) {
                    theme->addItem(MainWindow::tr("Classic (Platform-native)"), QStringLiteral("classic"));
                }
                auto loadTheme = [theme] {
                    theme->setCurrentIndex(theme->findData(config()->get(Config::GUI_ApplicationTheme)));
                };
                loadTheme();
                connect(config(), &Config::changed, theme, [loadTheme](Config::ConfigKey key) {
                    if (key == Config::GUI_ApplicationTheme) {
                        loadTheme();
                    }
                });
                connect(theme, &QComboBox::activated, this, [dialog, theme](int index) {
                    const auto value = theme->itemData(index);
                    if (auto menu = dialog->window()->findChild<QMenu*>("menuTheme")) {
                        for (auto action : menu->actions()) {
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

                m_neutrals = addChoice("qaflNeutrals", ApplicationSettingsWidget::tr("Neutrals:"));
                m_neutrals->addItem(ApplicationSettingsWidget::tr("Warm sand / Night teal"), int(Settings::Neutrals::Warm));
                m_neutrals->addItem(ApplicationSettingsWidget::tr("Cool grey / Charcoal"), int(Settings::Neutrals::Cool));
                m_neutrals->setCurrentIndex(m_neutrals->findData(int(Settings::neutrals())));
                connect(m_neutrals, &QComboBox::currentIndexChanged, this, [this](int index) {
                    Settings::setNeutrals(static_cast<Settings::Neutrals>(m_neutrals->itemData(index).toInt()));
                });
            }

            void polishPages()
            {
                int sidebarWidth = 156;
                for (int i = 0; i < m_categories->count(); ++i) {
                    sidebarWidth = qMax(sidebarWidth,
                                        m_categories->fontMetrics().horizontalAdvance(m_categories->item(i)->text())
                                            + 56);
                }
                m_categories->parentWidget()->setFixedWidth(qMin(sidebarWidth, 220));
                m_categories->viewport()->update();

                // MainWindow supplies feature-specific pages after construction, before Show.
                for (int i = 0; i < m_stack->count(); ++i) {
                    auto scroll = qobject_cast<QScrollArea*>(m_stack->widget(i));
                    if (!scroll || !scroll->widget() || scroll->property("qaflSettingsPage").toBool()) {
                        continue;
                    }
                    scroll->setProperty("qaflSettingsPage", true);
                    scroll->setAlignment(Qt::AlignLeading | Qt::AlignTop);
                    auto page = scroll->widget();
                    page->setMaximumWidth(688);
                    if (auto layout = page->layout()) {
                        layout->setContentsMargins(24, 0, 24, 16);
                        layout->setSpacing(24);
                    }
                    for (auto tabs : page->findChildren<QTabWidget*>()) {
                        styleProperty(tabs, "qaflSettingsTabs", true);
                        for (int index = 0; index < tabs->count(); ++index) {
                            if (auto layout = tabs->widget(index)->layout()) {
                                const auto margins = layout->contentsMargins();
                                layout->setContentsMargins(0, margins.top(), 0, margins.bottom());
                            }
                        }
                    }
                    if (auto contents = page->findChild<QWidget*>("scrollAreaWidgetContents"); contents && contents->layout()) {
                        contents->layout()->setContentsMargins(0, 0, 0, 16);
                        contents->layout()->setSpacing(24);
                    }
                    for (auto group : page->findChildren<QGroupBox*>()) {
                        group->setAlignment(Qt::AlignLeading);
                        styleProperty(group, "qaflSettingsSection", true);
                        Type::apply(group, Type::subtitle);
                        if (auto layout = group->layout()) {
                            const int titleHeight = group->title().isEmpty() ? 0 : group->fontMetrics().height();
                            const int indicatorHeight = group->isCheckable()
                                ? group->style()->pixelMetric(QStyle::PM_IndicatorHeight, nullptr, group)
                                : 0;
                            const int headingHeight = qMax(titleHeight, indicatorHeight);
                            layout->setContentsMargins(0, headingHeight > 0 ? headingHeight + 8 : 0, 0, 0);
                        }
                    }
                    for (auto label : page->findChildren<QLabel*>()) {
                        if (label->wordWrap() && !label->buddy()) {
                            styleProperty(label, "qaflSecondary", true);
                        }
                    }
                }
            }

            QListWidget* const m_categories;
            QStackedWidget* const m_stack;
            QComboBox* m_neutrals = nullptr;
            bool m_polishQueued = false;
        };
    } // namespace

    void polishAbout(AboutDialog* about)
    {
        auto* tabs = about->findChild<QTabWidget*>("tabWidget");
        auto* page = about->findChild<QWidget*>("aboutTab");
        auto* originalLogo = about->findChild<QLabel*>("iconLabel");
        auto* originalVersion = about->findChild<QLabel*>("nameLabel");
        auto* originalHeader = about->findChild<QLayout*>("horizontalLayout");
        const auto headerMargins = originalHeader->contentsMargins();
        const auto refreshHeader = [=] {
            const bool onAboutPage = tabs->currentWidget() == page;
            originalLogo->setVisible(!onAboutPage);
            originalVersion->setVisible(!onAboutPage);
            originalHeader->setContentsMargins(onAboutPage ? QMargins{} : headerMargins);
        };
        QObject::connect(tabs, &QTabWidget::currentChanged, about, refreshHeader);
        refreshHeader();

        auto* pageLayout = page->layout();
        while (auto* item = pageLayout->takeAt(0)) {
            if (auto* widget = item->widget()) {
                widget->hide();
            }
            delete item;
        }
        pageLayout->setContentsMargins(0, 0, 0, 0);

        auto* scroll = new QScrollArea(page);
        scroll->setObjectName("qaflAboutScroll");
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidgetResizable(true);
        pageLayout->addWidget(scroll);

        const auto t = current();
        auto* background = new QWidget;
        auto palette = background->palette();
        palette.setColor(QPalette::Window, QColor(t.bgWindow));
        background->setPalette(palette);
        background->setAutoFillBackground(true);
        scroll->setWidget(background);

        auto* outer = new QVBoxLayout(background);
        outer->setContentsMargins(24, 22, 24, 22);
        auto* column = new QWidget(background);
        column->setMaximumWidth(470);
        outer->addWidget(column);
        outer->addStretch();

        auto* content = new QVBoxLayout(column);
        content->setContentsMargins(0, 0, 0, 0);
        content->setSpacing(8);
        content->addWidget(new AboutCrest(column), 0, Qt::AlignHCenter);

        const bool rtl = about->layoutDirection() == Qt::RightToLeft;
        const auto leading = (rtl ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignAbsolute;
        const auto direction = rtl ? "rtl" : "ltr";
        const auto accent = QColor(t.accent).name();
        const auto addLabel = [&](const char* name, const QString& text, qreal pixels, QRgb color) {
            auto* label = new QLabel(text, column);
            label->setObjectName(name);
            label->setTextFormat(Qt::PlainText);
            label->setWordWrap(true);
            auto sizePolicy = label->sizePolicy();
            sizePolicy.setVerticalPolicy(QSizePolicy::Minimum);
            label->setSizePolicy(sizePolicy);
            setAboutFont(label, pixels, color);
            content->addWidget(label);
            return label;
        };
        const auto setRichText = [&](QLabel* label, QString text) {
            text.replace("<a href=", QStringLiteral("<a style=\"color:%1;\" href=").arg(accent));
            label->setTextFormat(Qt::RichText);
            label->setText(QStringLiteral("<div dir=\"%1\">%2</div>").arg(direction, text));
        };
        const auto enableLinks = [](QLabel* label) {
            label->setTextInteractionFlags(Qt::LinksAccessibleByMouse | Qt::LinksAccessibleByKeyboard);
            label->setOpenExternalLinks(true);
        };

        auto* title = addLabel("qaflAboutTitle", {}, 24, t.textPrimary);
        setAboutFont(title, 24, t.textPrimary, QFont::DemiBold);
        auto titleText = AboutText::tr("Qafl · قفل").toHtmlEscaped();
        titleText.replace(QStringLiteral("·"),
                          QStringLiteral("<span style=\"color:%1\">·</span>").arg(QColor(t.textSecondary).name()));
        setRichText(title, titleText);
        title->setAlignment(Qt::AlignCenter);

        auto version = QStringLiteral(QAFL_VERSION_DISPLAY);
        if (version.endsWith(QStringLiteral(" beta"))) {
            version.replace(version.size() - 4, 4, AboutText::tr("beta"));
        }
        auto* caption = addLabel("qaflAboutCaption",
                                 AboutText::tr("Qafl %1 · based on KeePassXC %2").arg(version, KEEPASSXC_VERSION),
                                 12,
                                 t.textSecondary);
        caption->setAlignment(Qt::AlignCenter);

        auto* story = addLabel(
            "qaflAboutStory",
            AboutText::tr("Qafl means \"lock\" in Arabic. A calm, private password manager: your vault stays on "
                          "your device, no account, works offline, at home in Arabic and English."),
            13.5,
            t.textPrimary);
        story->setAlignment(Qt::AlignCenter);
        story->setMaximumWidth(420);
        content->removeWidget(story);
        auto* storyRow = new QHBoxLayout;
        storyRow->addStretch();
        storyRow->addWidget(story, 1);
        storyRow->addStretch();
        content->addLayout(storyRow);

        content->addSpacing(4);
        auto* divider = new QWidget(column);
        divider->setFixedHeight(1);
        divider->setStyleSheet(QStringLiteral("background-color: %1;").arg(QColor(t.borderSubtle).name()));
        content->addWidget(divider);
        content->addSpacing(4);

        auto* credit = addLabel("qaflAboutCredit", {}, 12.5, t.textPrimary);
        const auto attribution =
            AboutText::tr("<b>Built on KeePassXC.</b> Qafl is an unofficial fork of "
                          "<a href=\"https://keepassxc.org\">KeePassXC</a>, made by the KeePassXC Team and contributors, "
                          "which builds on KeePassX by debfx. Vault files (.kdbx) stay fully compatible.");
        const auto license =
            AboutText::tr("Copyright © KeePassXC Team and Qafl contributors. Free software under the "
                          "<a href=\"https://www.gnu.org/licenses/\">GNU GPL v2 or v3</a>.");
        setRichText(credit, attribution + QStringLiteral("<br><br>") + license);
        credit->setAlignment(leading | Qt::AlignVCenter);
        enableLinks(credit);

        auto* links = addLabel("qaflAboutLinks", {}, 12.5, t.accent);
        const auto link = [](const char* url, const QString& label) {
            return QStringLiteral("<a href=\"%1\">%2</a>").arg(QString::fromLatin1(url), label.toHtmlEscaped());
        };
        const QStringList destinations{
            link(qaflRepo, AboutText::tr("Qafl on GitHub")),
            link(qaflIssues, AboutText::tr("Report a problem")),
            link("https://keepassxc.org/donate", AboutText::tr("Support KeePassXC (upstream)")),
        };
        setRichText(links, destinations.join(QStringLiteral("&nbsp; · &nbsp;")));
        links->setAlignment(Qt::AlignCenter);
        enableLinks(links);

        content->addSpacing(8);
        for (const auto* name : {"label_8", "maintainers", "label_7"}) {
            auto* label = page->findChild<QLabel*>(name);
            label->setParent(column);
            label->setWordWrap(true);
            label->setAlignment(leading | Qt::AlignVCenter);
            setAboutFont(label, 12.5, t.textSecondary);
            content->addWidget(label);
            label->show();
        }
        about->resize(552, 660);
    }

    void installGenerator(PasswordGeneratorWidget* generator)
    {
        auto root = generator->layout();
        root->setContentsMargins(24, 24, 24, 24);
        root->setSpacing(16);

        auto field = generator->findChild<PasswordWidget*>("editNewPassword");
        auto line = field->findChild<QLineEdit*>("passwordEdit");
        auto meter = generator->findChild<QProgressBar*>("entropyProgressBar");
        auto fieldLayout = generator->findChild<QGridLayout*>("passwordFieldLayout");
        auto stats = generator->findChild<QHBoxLayout*>("passwordStrengthTextLayout");
        fieldLayout->setHorizontalSpacing(8);
        fieldLayout->setVerticalSpacing(8);
        fieldLayout->setColumnStretch(0, 1);
        fieldLayout->removeWidget(meter);
        fieldLayout->addWidget(meter, 1, 0, 1, 3);
        fieldLayout->removeItem(stats);
        fieldLayout->addLayout(stats, 2, 0, 1, 3);
        stats->setSpacing(12);
        for (int i = 0; i < stats->count(); ++i) {
            auto item = stats->itemAt(i);
            if (auto label = qobject_cast<QLabel*>(item->widget())) {
                styleProperty(label, "qaflGeneratorStat", true);
                Type::apply(label, Type::caption);
                label->setMinimumSize(0, 0);
                label->setMargin(0);
            } else if (auto spacer = item->spacerItem()) {
                spacer->changeSize(0, 0, QSizePolicy::Expanding, QSizePolicy::Fixed);
            }
        }

        field->setMinimumWidth(0);
        field->setFixedHeight(48);
        field->setAttribute(Qt::WA_StyledBackground);
        styleProperty(field, "qaflGeneratorField", true);
        line->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        styleProperty(line, "qaflGeneratorText", true);
        Type::applyMono(line);
        new StrengthPaint(meter);

        for (auto name : {"buttonGenerate", "buttonCopy", "buttonAddWordList", "buttonDeleteWordList"}) {
            auto button = generator->findChild<QPushButton*>(name);
            styleProperty(button, "qaflDialogAction", "ghost");
            button->setFixedSize(36, 36);
        }
        styleProperty(generator->findChild<QPushButton*>("buttonApply"), "qaflDialogAction", "primary");
        styleProperty(generator->findChild<QPushButton*>("buttonAdvancedMode"), "qaflDialogAction", "ghost");

        for (auto slider : generator->findChildren<QSlider*>()) {
            new GeneratorSlider(slider);
        }

        auto tabs = generator->findChild<QTabWidget*>("tabWidget");
        styleProperty(tabs, "qaflGeneratorTabs", true);
        tabs->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        for (int i = 0; i < tabs->count(); ++i) {
            tabs->widget(i)->layout()->setContentsMargins(16, 16, 16, 16);
            tabs->widget(i)->layout()->setSpacing(16);
            tabs->widget(i)->layout()->setAlignment(Qt::AlignTop);
        }
        auto passphraseLayout = tabs->widget(PasswordGeneratorWidget::Diceware)->layout();
        for (int i = 0; i < passphraseLayout->count(); ++i) {
            if (auto spacer = passphraseLayout->itemAt(i)->spacerItem()) {
                spacer->changeSize(0, 0, QSizePolicy::Fixed, QSizePolicy::Fixed);
            }
        }
        generator->findChild<QHBoxLayout*>("passwordLengthSliderLayout")->setSpacing(12);
        auto classes = generator->findChild<QGroupBox*>("groupBox");
        new GeneratorSectionTitle(classes);
        classes->setMinimumSize(0, 0);
        classes->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
        classes->layout()->setContentsMargins(0, 0, 0, 0);
        for (int i = 0; i < classes->layout()->count(); ++i) {
            if (auto spacer = classes->layout()->itemAt(i)->spacerItem()) {
                spacer->changeSize(0, 0, QSizePolicy::Fixed, QSizePolicy::Fixed);
            }
        }
        auto buttons = generator->findChild<QGridLayout*>("characterButtons");
        buttons->setSpacing(8);
        buttons->setColumnStretch(5, 1);
        for (auto button : classes->findChildren<QPushButton*>()) {
            if (button->isCheckable()) {
                styleProperty(button, "qaflGeneratorPill", true);
                Type::apply(button, Type::bodyStrong);
            }
        }
        generator->findChild<QWidget*>("advancedContainer")->layout()->setSpacing(12);
        new GeneratorPresentation(generator, line, tabs);
    }

    void updateGeneratorStrength(QProgressBar* meter, PasswordHealth::Quality quality)
    {
        meter->setProperty("qaflQuality", static_cast<int>(quality));
        meter->update();
    }

    void installSettings(ApplicationSettingsWidget* settings)
    {
        settings->layout()->setContentsMargins(24, 16, 24, 16);
        settings->layout()->setSpacing(12);
        auto columns = settings->findChild<QHBoxLayout*>("horizontalLayout");
        columns->setSpacing(16);
        columns->setStretch(1, 1);
        Type::apply(settings->headlineLabel(), Type::title);
        auto buttons = settings->findChild<QDialogButtonBox*>("buttonBox");
        styleProperty(buttons->button(QDialogButtonBox::Ok), "qaflDialogAction", "primary");
        new SettingsPages(settings);
    }
} // namespace Qafl::Dialogs

