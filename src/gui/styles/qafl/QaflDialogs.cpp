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

#include "gui/styles/qafl/QaflDialogs.h"
#include "gui/styles/qafl/QaflMetrics.h"

#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/qafl/shell/QaflLinks.h"
#include "gui/qafl/windows/QaflWindowForm.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/qafl/settings/QaflSettingsPages.h"
#include "gui/styles/qafl/QaflType.h"
#include "gui/qafl/vault/QaflVaultSettings.h"

#include "config-keepassx.h"
#include "gui/AboutDialog.h"
#include "gui/ApplicationSettingsWidget.h"
#include "gui/Icons.h"
#include "gui/PasswordGeneratorWidget.h"
#include "gui/PasswordWidget.h"

#include <QAction>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QEvent>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSlider>
#include <QSpinBox>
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
                setFixedSize(Metrics::s(76), Metrics::s(76));
                setAlignment(Qt::AlignCenter);
                setPixmap(icons()->applicationIcon().pixmap(Metrics::size(56, 56), devicePixelRatioF()));
            }

        };

        void setAboutFont(QLabel* label, Qafl::Type::Style style, QRgb color)
        {
            Qafl::Type::apply(label, style);
            auto palette = label->palette();
            palette.setColor(QPalette::WindowText, QColor(color));
            label->setPalette(palette);
        }

        void styleProperty(QWidget* widget, const char* name, const QVariant& value)
        {
            widget->setProperty(name, value);
            Qafl::repolish(widget);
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
                meter->setFixedHeight(Metrics::s(6));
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

                const qreal entropy = qMax(0.0, qreal(m_meter->value()));
                qreal fraction = 0.0;
                if (entropy > 0.0) {
                    switch (quality) {
                    case PasswordHealth::Quality::Bad:
                    case PasswordHealth::Quality::Poor:
                        fraction = qBound(0.12, entropy / 128.0, 0.25);
                        break;
                    case PasswordHealth::Quality::Weak:
                        fraction = qBound(0.28, entropy / 128.0, 0.50);
                        break;
                    case PasswordHealth::Quality::Good:
                        fraction = qBound(0.55, entropy / 128.0, 0.80);
                        break;
                    case PasswordHealth::Quality::Excellent:
                        fraction = qBound(0.85, entropy / 128.0, 1.0);
                        break;
                    }
                }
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
                painter.drawRoundedRect(track, Metrics::sf(3), Metrics::sf(3));
                painter.setBrush(QColor(color));
                painter.drawRoundedRect(chunk, Metrics::sf(3), Metrics::sf(3));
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
                                             + Metrics::s(4));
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
                Windows::setLook(m_copy, primary ? Windows::Look::Main : Windows::Look::Other);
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
    } // namespace

    QWidget* createAboutCrest(QWidget* parent)
    {
        return new AboutCrest(parent);
    }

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
        Painter::seeThrough(scroll->verticalScrollBar());
        pageLayout->addWidget(scroll);

        const auto t = current();
        auto* background = new QWidget;
        background->setAutoFillBackground(true);
        scroll->setWidget(background);

        auto* outer = new QVBoxLayout(background);
        outer->setContentsMargins(0, Metrics::s(Metrics::Space3), Metrics::s(Metrics::Space2), 0);
        auto* column = new QWidget(background);
        outer->addWidget(column);
        outer->addStretch();

        auto* content = new QVBoxLayout(column);
        content->setContentsMargins(0, 0, 0, 0);
        content->setSpacing(Metrics::s(Metrics::Space2));
        content->addWidget(new AboutCrest(column), 0, Qt::AlignHCenter);

        const bool rtl = about->layoutDirection() == Qt::RightToLeft;
        const auto leading = (rtl ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignAbsolute;
        const auto direction = QString::fromLatin1(rtl ? "rtl" : "ltr");
        const auto setLabelColor = [](QLabel* label, QRgb color) {
            auto pal = label->palette();
            pal.setColor(QPalette::WindowText, QColor(color));
            label->setPalette(pal);
        };
        const auto addLabel = [&](const char* name, const QString& text, Type::Style style, QRgb color) {
            auto* label = new QLabel(text, column);
            label->setObjectName(name);
            label->setTextFormat(Qt::PlainText);
            label->setWordWrap(true);
            auto sizePolicy = label->sizePolicy();
            sizePolicy.setVerticalPolicy(QSizePolicy::Minimum);
            label->setSizePolicy(sizePolicy);
            setAboutFont(label, style, color);
            content->addWidget(label);
            return label;
        };
        const auto applyRichText = [direction](QLabel* label, QString text, const QString& accentHex) {
            text.replace("<a href=", QStringLiteral("<a style=\"color:%1;\" href=").arg(accentHex));
            label->setTextFormat(Qt::RichText);
            label->setText(QStringLiteral("<div dir=\"%1\">%2</div>").arg(direction, text));
        };
        const auto enableLinks = [](QLabel* label) {
            label->setTextInteractionFlags(Qt::LinksAccessibleByMouse | Qt::LinksAccessibleByKeyboard);
            label->setOpenExternalLinks(true);
        };

        auto* title = addLabel("qaflAboutTitle", {}, Type::title, t.textPrimary);
        const QString titleRaw = AboutText::tr("Qafl · قفل").toHtmlEscaped();
        title->setAlignment(Qt::AlignCenter);

        auto version = QStringLiteral(QAFL_VERSION_DISPLAY);
        if (version.endsWith(QStringLiteral(" beta"))) {
            version.replace(version.size() - 4, 4, AboutText::tr("beta"));
        }
        auto* caption = addLabel("qaflAboutCaption",
                                 AboutText::tr("Qafl %1 · based on KeePassXC %2").arg(version, KEEPASSXC_VERSION),
                                 Type::caption,
                                 t.textSecondary);
        caption->setAlignment(Qt::AlignCenter);

        auto* story = addLabel(
            "qaflAboutStory",
            AboutText::tr("Qafl means \"lock\" in Arabic. A calm, private password manager: your vault stays on "
                          "your device, no account, works offline, at home in Arabic and English."),
            Type::body,
            t.textPrimary);
        story->setAlignment(Qt::AlignCenter);
        story->setMaximumWidth(Metrics::s(420));
        content->removeWidget(story);
        auto* storyRow = new QHBoxLayout;
        storyRow->addStretch();
        storyRow->addWidget(story, 1);
        storyRow->addStretch();
        content->addLayout(storyRow);

        content->addSpacing(Metrics::s(Metrics::Space1));
        auto* divider = new QWidget(column);
        divider->setFixedHeight(1);
        divider->setAutoFillBackground(true);
        content->addWidget(divider);
        content->addSpacing(Metrics::s(Metrics::Space1));

        auto* credit = addLabel("qaflAboutCredit", {}, Type::caption, t.textPrimary);
        const auto attribution =
            AboutText::tr("<b>Built on KeePassXC.</b> Qafl is an unofficial fork of "
                          "<a href=\"https://keepassxc.org\">KeePassXC</a>, made by the KeePassXC Team and contributors, "
                          "which builds on KeePassX by debfx. Vault files (.kdbx) stay fully compatible.");
        const auto license =
            AboutText::tr("Copyright © KeePassXC Team and Qafl contributors. Free software under the "
                          "<a href=\"https://www.gnu.org/licenses/\">GNU GPL v2 or v3</a>.");
        const QString creditRaw = attribution + QStringLiteral("<br><br>") + license;
        credit->setAlignment(leading | Qt::AlignVCenter);
        enableLinks(credit);

        auto* links = addLabel("qaflAboutLinks", {}, Type::caption, t.accent);
        const auto link = [](const char* url, const QString& label) {
            return QStringLiteral("<a href=\"%1\">%2</a>").arg(QString::fromLatin1(url), label.toHtmlEscaped());
        };
        const QStringList destinations{
            link(qaflRepo, AboutText::tr("Qafl on GitHub")),
            link(qaflIssues, AboutText::tr("Report a problem")),
            link("https://keepassxc.org/donate", AboutText::tr("Support KeePassXC (upstream)")),
        };
        const QString linksRaw = destinations.join(QStringLiteral("&nbsp; · &nbsp;"));
        links->setAlignment(Qt::AlignCenter);
        enableLinks(links);

        content->addSpacing(Metrics::s(Metrics::Space2));
        QList<QLabel*> upstreamLabels;
        for (const auto* name : {"label_8", "maintainers", "label_7"}) {
            if (auto* label = page->findChild<QLabel*>(name)) {
                label->setParent(column);
                label->setWordWrap(true);
                label->setAlignment(leading | Qt::AlignVCenter);
                setAboutFont(label, Type::caption, t.textSecondary);
                content->addWidget(label);
                label->show();
                upstreamLabels.append(label);
            }
        }

        const auto syncAboutTheme = [=] {
            if (!isActive()) {
                background->setPalette(QPalette());
                divider->setPalette(QPalette());
                return;
            }
            const auto colors = current();
            const QString accentHex = QColor(colors.accent).name();
            auto bgPal = background->palette();
            bgPal.setColor(QPalette::Window, QColor(colors.bgSurface)); // the sheet it lies on
            background->setPalette(bgPal);

            auto divPal = divider->palette();
            divPal.setColor(QPalette::Window, QColor(colors.borderSubtle));
            divider->setPalette(divPal);

            setLabelColor(title, colors.textPrimary);
            QString titleHtml = titleRaw;
            titleHtml.replace(QStringLiteral("·"),
                              QStringLiteral("<span style=\"color:%1\">·</span>").arg(QColor(colors.textSecondary).name()));
            applyRichText(title, titleHtml, accentHex);

            setLabelColor(caption, colors.textSecondary);
            setLabelColor(story, colors.textPrimary);
            setLabelColor(credit, colors.textPrimary);
            applyRichText(credit, creditRaw, accentHex);
            setLabelColor(links, colors.accent);
            applyRichText(links, linksRaw, accentHex);
            for (auto* label : upstreamLabels) {
                setLabelColor(label, colors.textSecondary);
            }
        };
        syncAboutTheme();
        installThemeRefresh(background, syncAboutTheme);
        if (auto* buttons = about->findChild<QDialogButtonBox*>("buttonBox")) {
            if (auto* close = buttons->button(QDialogButtonBox::Close)) {
                close->setText(QCoreApplication::translate("Qafl::Dialogs", "Close"));
            }
        }
        about->resize(Metrics::s(552), Metrics::s(660));
    }

    void installGenerator(PasswordGeneratorWidget* generator)
    {
        auto root = generator->layout();
        root->setContentsMargins(Metrics::margins(24, 24));
        root->setSpacing(Metrics::s(Metrics::Space4));

        auto field = generator->findChild<PasswordWidget*>("editNewPassword");
        auto line = field->findChild<QLineEdit*>("passwordEdit");
        line->setAccessibleName(field->accessibleName());
        setLtrText(line);
        auto meter = generator->findChild<QProgressBar*>("entropyProgressBar");
        auto fieldLayout = generator->findChild<QGridLayout*>("passwordFieldLayout");
        auto stats = generator->findChild<QHBoxLayout*>("passwordStrengthTextLayout");
        fieldLayout->setHorizontalSpacing(Metrics::s(Metrics::Space2));
        fieldLayout->setVerticalSpacing(Metrics::s(Metrics::Space2));
        fieldLayout->setColumnStretch(0, 1);
        fieldLayout->removeWidget(meter);
        fieldLayout->addWidget(meter, 1, 0, 1, 3);
        fieldLayout->removeItem(stats);
        fieldLayout->addLayout(stats, 2, 0, 1, 3);
        stats->setSpacing(Metrics::s(Metrics::Space3));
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
        field->setFixedHeight(Metrics::s(48));
        field->setAttribute(Qt::WA_StyledBackground);
        styleProperty(field, "qaflGeneratorField", true);
        line->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        styleProperty(line, "qaflGeneratorText", true);
        Type::apply(line, Type::mono);
        new StrengthPaint(meter);

        // What it is for comes first, like in every small window.
        auto* apply = generator->findChild<QPushButton*>("buttonApply");
        auto* copy = generator->findChild<QPushButton*>("buttonCopy");
        auto* leave = generator->findChild<QPushButton*>("buttonClose");
        auto* buttonLine = generator->findChild<QHBoxLayout*>("horizontalLayout_4");
        while (auto* item = buttonLine->takeAt(0)) {
            delete item;
        }
        buttonLine->setSpacing(Metrics::s(Metrics::Space2));
        for (auto* button : {apply, copy, leave}) {
            buttonLine->addWidget(button);
        }
        buttonLine->addStretch(1);
        apply->setText(AboutText::tr("Use password"));
        copy->setText(AboutText::tr("Copy"));
        Windows::setLook(apply, Windows::Look::Main);
        Windows::setLook(leave, Windows::Look::Words);
        QWidget::setTabOrder(apply, copy);
        QWidget::setTabOrder(copy, leave);
        // A password that nobody has yet is there to be looked at.
        generator->setPasswordVisible(true);
        generator->setProperty("qaflFits", true);
        generator->setProperty("qaflSheetRoom", 500);

        for (auto name : {"buttonGenerate", "buttonAddWordList", "buttonDeleteWordList"}) {
            auto button = generator->findChild<QPushButton*>(name);
            button->setAccessibleName(button->accessibleDescription());
            styleProperty(button, "qaflDialogAction", "ghost");
            button->setFixedSize(Metrics::s(36), Metrics::s(36));
        }
        if (auto* entropy = generator->findChild<QLabel*>("entropyLabel")) {
            entropy->hide();
        }
        if (auto* length = generator->findChild<QLabel*>("passwordLengthLabel")) {
            length->hide();
        }
        if (auto* advanced = generator->findChild<QPushButton*>("buttonAdvancedMode")) {
            styleProperty(advanced, "qaflGeneratorPill", true);
            // Same type as the character pills beside it, so the row reads as one set.
            Type::apply(advanced, Type::bodyStrong);
        }

        for (auto slider : generator->findChildren<QSlider*>()) {
            new GeneratorSlider(slider);
        }

        auto tabs = generator->findChild<QTabWidget*>("tabWidget");
        styleProperty(tabs, "qaflGeneratorTabs", true);
        tabs->setTabText(PasswordGeneratorWidget::Password, AboutText::tr("Characters"));
        tabs->setTabText(PasswordGeneratorWidget::Diceware, AboutText::tr("Words"));
        tabs->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        for (int i = 0; i < tabs->count(); ++i) {
            tabs->widget(i)->layout()->setContentsMargins(Metrics::margins(16, 16));
            tabs->widget(i)->layout()->setSpacing(Metrics::s(Metrics::Space4));
            tabs->widget(i)->layout()->setAlignment(Qt::AlignTop);
        }
        auto passphraseLayout = tabs->widget(PasswordGeneratorWidget::Diceware)->layout();
        auto* words = generator->findChild<QSpinBox*>("spinBoxWordCount");
        auto* wordCount = generator->findChild<QLabel*>("labelWordCount");
        wordCount->setBuddy(words);
        generator->findChild<QSlider*>("sliderWordCount")->setAccessibleName(wordCount->text());
        generator->findChild<QLabel*>("labelWordList")->setBuddy(generator->findChild<QComboBox*>("comboBoxWordList"));
        generator->findChild<QLabel*>("labelWordSeparator")
            ->setBuddy(generator->findChild<QLineEdit*>("editWordSeparator"));
        generator->findChild<QLabel*>("wordCaseLabel")->setBuddy(generator->findChild<QComboBox*>("wordCaseComboBox"));
        for (int i = 0; i < passphraseLayout->count(); ++i) {
            if (auto spacer = passphraseLayout->itemAt(i)->spacerItem()) {
                spacer->changeSize(0, 0, QSizePolicy::Fixed, QSizePolicy::Fixed);
            }
        }
        generator->findChild<QHBoxLayout*>("passwordLengthSliderLayout")->setSpacing(Metrics::s(Metrics::Space3));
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
        buttons->setSpacing(Metrics::s(Metrics::Space2));
        buttons->setColumnStretch(5, 1);
        for (auto button : classes->findChildren<QPushButton*>()) {
            if (button->isCheckable()) {
                styleProperty(button, "qaflGeneratorPill", true);
                Type::apply(button, Type::bodyStrong);
            }
        }
        generator->findChild<QWidget*>("advancedContainer")->layout()->setSpacing(Metrics::s(Metrics::Space3));
        new GeneratorPresentation(generator, line, tabs);
    }

    void updateGeneratorStrength(QProgressBar* meter, PasswordHealth::Quality quality)
    {
        meter->setProperty("qaflQuality", static_cast<int>(quality));
        meter->update();

        auto* generator = meter->parentWidget();
        if (!generator) {
            return;
        }
        auto* strengthLabel = generator->findChild<QLabel*>("strengthLabel");
        auto* entropyLabel = generator->findChild<QLabel*>("entropyLabel");
        auto* lengthLabel = generator->findChild<QLabel*>("passwordLengthLabel");
        auto* field = generator->findChild<PasswordWidget*>("editNewPassword");
        if (entropyLabel) {
            entropyLabel->hide();
        }
        if (lengthLabel) {
            lengthLabel->hide();
        }
        const QString entropyTip = entropyLabel ? entropyLabel->text() : QString();
        meter->setToolTip(entropyTip);
        if (strengthLabel) {
            QString word;
            switch (quality) {
            case PasswordHealth::Quality::Bad:
            case PasswordHealth::Quality::Poor:
                word = AboutText::tr("Very weak");
                break;
            case PasswordHealth::Quality::Weak:
                word = AboutText::tr("Weak");
                break;
            case PasswordHealth::Quality::Good:
                word = AboutText::tr("Good");
                break;
            case PasswordHealth::Quality::Excellent:
                word = AboutText::tr("Strong");
                break;
            }
            const int length = field ? field->text().length() : 0;
            if (length > 0) {
                const QString chars = length == 1 ? AboutText::tr("1 character")
                                                  : AboutText::tr("%1 characters").arg(length);
                strengthLabel->setText(AboutText::tr("%1 · %2").arg(word, chars));
            } else {
                strengthLabel->clear();
            }
            strengthLabel->setToolTip(entropyTip);
        }
    }

    void installSettings(ApplicationSettingsWidget* settings)
    {
        Qafl::SettingsPages::install(settings);
    }

    void installVaultSettings(DatabaseSettingsDialog* dialog)
    {
        Qafl::VaultSettings::install(dialog);
    }

    void showVaultSecurityPage(DatabaseSettingsDialog* dialog, int index)
    {
        Qafl::VaultSettings::showSecurityPage(dialog, index);
    }

    void showVaultRemoteSection(DatabaseSettingsDialog* dialog)
    {
        Qafl::VaultSettings::showRemoteSection(dialog);
    }
} // namespace Qafl::Dialogs

