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

#include "QaflLayout.h"

#include "QaflPalette.h"
#include "gui/DatabaseWidget.h"
#include "gui/EntryPreviewWidget.h"
#include "gui/Icons.h"
#include "ui_EntryPreviewWidget.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QEvent>
#include <QHeaderView>
#include <QScrollBar>
#include <QSplitter>
#include <QToolButton>
#include <QTreeView>

#include <functional>
#include <utility>

namespace Qafl::Layout
{
    namespace
    {
        constexpr int SidebarWidth = 240;
        constexpr int PreviewHeight = 240;
        constexpr int HandleWidth = 5;
        constexpr auto PreviewHeightProperty = "qaflPreviewHeight";

        class WidgetObserver : public QObject
        {
        public:
            WidgetObserver(QWidget* widget, std::function<void(QEvent::Type)> update)
                : QObject(widget)
                , m_update(std::move(update))
            {
                widget->installEventFilter(this);
            }

        protected:
            bool eventFilter(QObject*, QEvent* event) override
            {
                if (isActive()) {
                    m_update(event->type());
                }
                return false;
            }

        private:
            std::function<void(QEvent::Type)> m_update;
        };

        void followVisibility(QWidget* widget, std::function<void(bool)> update)
        {
            update(widget->isVisible());
            new WidgetObserver(widget, [widget, update = std::move(update)](QEvent::Type event) {
                if (event == QEvent::Show || event == QEvent::Hide) {
                    update(widget->isVisible());
                }
            });
        }

        QList<int> sizesForPreview(const QSplitter* splitter)
        {
            const int remembered = splitter->property(PreviewHeightProperty).toInt();
            const int height = remembered > 0 ? remembered : PreviewHeight;
            const int available = splitter->contentsRect().height() - splitter->handleWidth();
            return {qMax(1, available - height), height};
        }

        void restorePreviewOnShow(QSplitter* splitter)
        {
            auto preview = splitter->widget(1);
            auto rememberHeight = [splitter] {
                const int height = splitter->sizes().value(1);
                if (height > 0) {
                    splitter->setProperty(PreviewHeightProperty, height);
                }
            };
            QObject::connect(splitter, &QSplitter::splitterMoved, preview, [rememberHeight] {
                if (isActive()) {
                    rememberHeight();
                }
            });
            new WidgetObserver(preview, [preview, splitter, rememberHeight](QEvent::Type event) {
                if (event == QEvent::Hide) {
                    rememberHeight();
                } else if (event == QEvent::Show) {
                    // Let the splitter process the child's visibility before restoring its height.
                    QMetaObject::invokeMethod(preview, [preview, splitter] {
                        if (isActive() && preview->isVisible()) {
                            splitter->refresh();
                            splitter->setSizes(sizesForPreview(splitter));
                        }
                    }, Qt::QueuedConnection);
                }
            });
        }

        void setColor(QWidget* widget, QRgb Tokens::*color, std::initializer_list<QPalette::ColorRole> roles)
        {
            auto apply = [widget, color, roles = QList<QPalette::ColorRole>(roles)] {
                auto palette = widget->palette();
                const QColor value(current().*color);
                for (auto role : roles) {
                    palette.setColor(QPalette::All, role, value);
                }
                widget->setPalette(palette);
            };
            apply();
            new WidgetObserver(widget, [apply](QEvent::Type event) {
                if (event == QEvent::StyleChange) {
                    apply();
                }
            });
        }

        void polishSidebarView(QAbstractItemView* view)
        {
            view->setFrameShape(QFrame::NoFrame);
            setColor(view, &Tokens::bgWindow, {QPalette::Base, QPalette::Window});
            view->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
            view->setTextElideMode(Qt::ElideRight);
        }

        void polishTagsTitle(QLabel* label)
        {
            label->setProperty("title", false); // Release the upstream bold stylesheet rule.
            QFont font;
            font.setWeight(QFont::DemiBold);
            label->setFont(font);
            setColor(label, &Tokens::textSecondary, {QPalette::WindowText});

            auto applyMargins = [label] {
                const bool rtl = label->isRightToLeft();
                label->setContentsMargins(rtl ? 0 : 12, 12, rtl ? 12 : 0, 4);
            };
            applyMargins();
            new WidgetObserver(label, [applyMargins](QEvent::Type event) {
                if (event == QEvent::LayoutDirectionChange) {
                    applyMargins();
                }
            });
        }

        void polishPreviewHeader(QLabel* title, QLabel* icon)
        {
            // ElidedLabel can shrink below the width of its current text.
            title->setSizePolicy(QSizePolicy::Ignored, title->sizePolicy().verticalPolicy());
            auto applyFont = [title] {
                auto font = QApplication::font();
                if (font.pointSizeF() > 0) {
                    font.setPointSizeF(font.pointSizeF() * 1.25);
                } else {
                    font.setPixelSize(qRound(font.pixelSize() * 1.25));
                }
                font.setWeight(QFont::DemiBold);
                title->setFont(font);
            };
            applyFont();
            new WidgetObserver(title, [applyFont](QEvent::Type event) {
                if (event == QEvent::ApplicationFontChange) {
                    applyFont();
                }
            });
            // The preview sets the entry or group pixmap on each refresh. Scale the display only.
            icon->setFixedSize(24, 24);
            icon->setScaledContents(true);
        }

        void addCopyButton(QHBoxLayout* row,
                           QWidget* value,
                           const QString& name,
                           const QString& iconName,
                           void (DatabaseWidget::*copy)())
        {
            auto button = new QToolButton(row->parentWidget());
            button->setAutoRaise(true);
            button->setFixedSize(24, 24);
            button->setIconSize({16, 16});
            button->setIcon(icons()->icon(iconName));
            button->setToolTip(name);
            button->setAccessibleName(name);
            row->addWidget(button);
            followVisibility(value, [button](bool visible) { button->setVisible(visible); });

            QObject::connect(button, &QToolButton::clicked, button, [button, copy] {
                if (!isActive()) {
                    return;
                }
                for (auto parent = button->parentWidget(); parent; parent = parent->parentWidget()) {
                    if (auto database = qobject_cast<DatabaseWidget*>(parent)) {
                        (database->*copy)();
                        return;
                    }
                }
            });
        }
    } // namespace

    void polishDatabaseWidget(QSplitter* mainSplitter,
                              QSplitter* groupSplitter,
                              QSplitter* previewSplitter,
                              QTreeView* groupView,
                              QAbstractItemView* tagView,
                              QLabel* tagsTitle,
                              QAbstractItemView* entryView,
                              QVBoxLayout* mainLayout,
                              QHBoxLayout* splitterLayout,
                              QWidget* message)
    {
        if (!isActive()) {
            return;
        }

        polishSidebarView(groupView);
        polishSidebarView(tagView);
        groupView->header()->setSectionResizeMode(QHeaderView::Stretch);
        groupSplitter->setMinimumWidth(180);
        polishTagsTitle(tagsTitle);
        entryView->setFrameShape(QFrame::NoFrame);

        mainLayout->setContentsMargins(0, 0, 0, 0);
        splitterLayout->setContentsMargins(0, 0, 0, 0);

        // Keep the banner's outer inset local to the banner and reclaim it when hidden.
        mainLayout->removeWidget(message);
        auto bannerLayout = new QHBoxLayout;
        mainLayout->insertLayout(0, bannerLayout);
        bannerLayout->addWidget(message);
        followVisibility(message, [bannerLayout](bool visible) {
            bannerLayout->setContentsMargins(visible ? QMargins(8, 8, 8, 0) : QMargins());
        });

        for (auto splitter : {mainSplitter, groupSplitter, previewSplitter}) {
            splitter->setHandleWidth(HandleWidth);
        }
        restorePreviewOnShow(previewSplitter);
    }

    QList<int> previewSplitterSizes(const QSplitter* splitter)
    {
        auto sizes = splitter->sizes();
        return isActive() && sizes.value(1) <= 0 ? sizesForPreview(splitter) : sizes;
    }

    void prepareSplitterSizes(Config::ConfigKey key,
                              QList<int>& sizes,
                              const QSplitter* mainSplitter,
                              const QSplitter* groupSplitter,
                              QSplitter* previewSplitter)
    {
        if (!isActive()) {
            return;
        }
        if (key == Config::GUI_PreviewSplitterState) {
            if (sizes.value(1) > 0) {
                previewSplitter->setProperty(PreviewHeightProperty, sizes.at(1));
            }
            sizes = sizesForPreview(previewSplitter);
            return;
        }
        if (sizes.size() >= 2) {
            return;
        }

        switch (key) {
        case Config::GUI_SplitterState: {
            const int width = mainSplitter->contentsRect().width() - mainSplitter->handleWidth();
            sizes = {SidebarWidth, qMax(1, width - SidebarWidth)};
            break;
        }
        case Config::GUI_GroupSplitterState: {
            const int height = qMax(1, groupSplitter->contentsRect().height() - groupSplitter->handleWidth());
            const int groupsHeight = qRound(height * 0.7);
            sizes = {qMax(1, groupsHeight), qMax(1, height - groupsHeight)};
            break;
        }
        default:
            break;
        }
    }

    void polishEntryPreview(EntryPreviewWidget* preview, Ui::EntryPreviewWidget* ui)
    {
        if (!isActive()) {
            return;
        }

        setColor(preview, &Tokens::bgSurface, {QPalette::Window});
        preview->setAutoFillBackground(true);
        // The splitter controls the height and the fields scroll in the space it gives them.
        preview->setSizePolicy(preview->sizePolicy().horizontalPolicy(), QSizePolicy::Ignored);
        ui->stackedWidget->setFrameShape(QFrame::NoFrame);
        for (auto page : {ui->pageEntry, ui->pageGroup}) {
            page->layout()->setContentsMargins(16, 16, 16, 16);
            page->layout()->setSpacing(4);
        }
        for (auto layout : {ui->entryHorizontalLayout, ui->groupHorizontalLayout, ui->horizontalLayout_8}) {
            layout->setContentsMargins(0, 0, 0, 0);
        }
        for (auto grid : preview->findChildren<QGridLayout*>()) {
            grid->setHorizontalSpacing(16);
            grid->setVerticalSpacing(8);
        }
        // The scrollable fields only need room for one line at their minimum size.
        ui->passwordScrollArea->setMinimumHeight(ui->entryPasswordLabel->fontMetrics().height()
                                                  + ui->passwordScrollArea->horizontalScrollBar()->sizeHint().height());
        for (auto notes : {ui->entryNotesTextEdit, ui->groupNotesTextEdit}) {
            notes->setMinimumHeight(notes->fontMetrics().height());
        }
        for (auto tab : {ui->entryGeneralTab, ui->groupGeneralTab, ui->entryAdvancedTab}) {
            tab->layout()->setContentsMargins(8, 4, 8, 0);
        }

        for (auto label : preview->findChildren<QLabel*>()) {
            const bool fieldTitle =
                label->objectName().endsWith(QLatin1String("TitleLabel")) || label == ui->groupShareTypeLabel;
            if (!fieldTitle || label == ui->entryTitleLabel || label == ui->groupTitleLabel) {
                continue;
            }
            label->unsetLayoutDirection();
            label->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
            // Qt's stylesheet polish can restore the bold font from the .ui file.
            label->setStyleSheet(QStringLiteral("font-weight: normal;"));
            setColor(label, &Tokens::textSecondary, {QPalette::WindowText});
        }

        for (auto button : {ui->entryCloseButton, ui->groupCloseButton}) {
            button->setAutoRaise(true);
            button->setFixedSize(28, 28);
        }

        polishPreviewHeader(ui->entryTitleLabel, ui->entryIcon);
        polishPreviewHeader(ui->groupTitleLabel, ui->groupIcon);
        addCopyButton(ui->horizontalLayout_6,
                      ui->entryUsernameLabel,
                      EntryPreviewWidget::tr("Copy username"),
                      QStringLiteral("username-copy"),
                      &DatabaseWidget::copyUsername);
        addCopyButton(ui->horizontalLayout_7,
                      ui->entryPasswordLabel,
                      EntryPreviewWidget::tr("Copy password"),
                      QStringLiteral("password-copy"),
                      &DatabaseWidget::copyPassword);
    }
} // namespace Qafl::Layout
