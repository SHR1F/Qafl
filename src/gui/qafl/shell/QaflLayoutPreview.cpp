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

#include "gui/qafl/shell/QaflLayout.h"
#include "gui/qafl/shell/QaflLayout_p.h"

#include "config-keepassx.h"
#include "gui/styles/qafl/QaflCards.h"
#include "gui/qafl/shell/QaflCockpit.h"
#include "gui/qafl/entry/QaflEdit.h"
#ifdef KPXC_FEATURE_BROWSER
#include "gui/qafl/entry/QaflEnrollTotp.h"
#endif
#include "gui/qafl/home/QaflHome.h"
#include "gui/styles/qafl/QaflIcons.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflMotion.h"
#include "gui/qafl/home/QaflNewItem.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/entry/QaflQrScanner.h"
#include "gui/qafl/safety/QaflSafetySummary.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/qafl/shell/QaflShell.h"
#include "gui/qafl/entry/QaflSiteLogos.h"
#include "gui/styles/qafl/QaflType.h"
#include "gui/qafl/entry/QaflTypeCards.h"
#include "gui/qafl/safety/QaflWatchtower.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/EntryAttributes.h"
#include "core/EntrySearcher.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "core/Totp.h"
#include "gui/Clipboard.h"
#include "gui/DatabaseWidget.h"
#include "gui/EntryPreviewWidget.h"
#include "gui/Icons.h"
#include "gui/entry/EntryView.h"
#include "gui/group/GroupModel.h"
#include "gui/group/GroupView.h"
#include "gui/tag/TagModel.h"
#include "gui/tag/TagView.h"
#include "ui_EntryPreviewWidget.h"

#include <QAbstractItemModel>
#include <QAbstractItemView>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QEasingCurve>
#include <QElapsedTimer>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QHash>
#include <QHeaderView>
#include <QIconEngine>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListView>
#include <QLocale>
#include <QMenu>
#include <QMouseEvent>
#include <QMimeData>
#include <QPainter>
#include <QPushButton>
#include <QRegularExpressionValidator>
#include <QScreen>
#include <QScopedValueRollback>
#include <QSet>
#include <QTimer>
#include <QScrollArea>
#include <QScrollBar>
#include <QStyleOption>
#include <QStyledItemDelegate>
#include <QStackedWidget>
#include <QTabBar>
#include <QTabWidget>
#include <QTextBlockFormat>
#include <QTextCursor>
#include <QTextEdit>
#include <QSplitter>
#include <QToolButton>
#include <QTreeView>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <array>
#include <functional>
#include <iterator>
#include <memory>
#include <vector>
#include <utility>

namespace Qafl::Layout
{
    using namespace detail;

    void polishEntryPreview(EntryPreviewWidget* preview,
                            Ui::EntryPreviewWidget* ui,
                            const QPointer<Entry>& entry,
                            const QPointer<Group>& group,
                            const bool& locked)
    {
        const auto refreshEntryIcon = [ui, &entry, &locked] {
            if (!locked && entry) {
                setEntryPreviewIcon(ui->entryIcon, entry);
            }
            const int tile = Metrics::s(64);
            if (ui->entryIcon->width() == tile && ui->entryIcon->height() == tile) {
                applyTileMask(ui->entryIcon);
            } else {
                ui->entryIcon->setMask(QRegion());
            }
        };
        QObject::connect(&Settings::changes(), &Settings::Changes::letterTilesChanged, preview, refreshEntryIcon);
        IconTheme::watchDatabaseIcons(preview, [ui, &group, &locked, refreshEntryIcon] {
            refreshEntryIcon();
            if (!locked && group && group->iconUuid().isNull()) {
                ui->groupIcon->setPixmap(Icons::groupIconPixmap(group, IconSize::Large));
            }
        });
        if (!isActive()) {
            return;
        }

        setColor(preview, &Tokens::bgSurface, {QPalette::Window});
        preview->setAutoFillBackground(true);
        // The splitter controls the height and the fields scroll in the space it gives them.
        preview->setSizePolicy(preview->sizePolicy().horizontalPolicy(), QSizePolicy::Ignored);
        ui->stackedWidget->setFrameShape(QFrame::NoFrame);
        for (auto page : {ui->pageEntry, ui->pageGroup}) {
            page->layout()->setContentsMargins(Metrics::margins(16, 16));
            page->layout()->setSpacing(Metrics::s(Metrics::Space1));
        }
        for (auto layout : {ui->entryHorizontalLayout, ui->groupHorizontalLayout, ui->horizontalLayout_8}) {
            layout->setContentsMargins(0, 0, 0, 0);
        }
        for (auto grid : preview->findChildren<QGridLayout*>()) {
            grid->setHorizontalSpacing(16);
            grid->setVerticalSpacing(8);
        }
        // The scrollable fields only need room for one line at their minimum size.
        auto passwordArea = ui->passwordScrollArea;
        passwordArea->setFrameShape(QFrame::NoFrame);
        passwordArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        passwordArea->viewport()->setAutoFillBackground(false);
        passwordArea->widget()->setAutoFillBackground(false);
        Type::applyMono(ui->entryPasswordLabel);
        Type::applyMono(ui->entryTotpLabel);
        const auto fitPassword = [passwordArea, password = ui->entryPasswordLabel] {
            const auto scrollbarHeight = passwordArea->horizontalScrollBar()->sizeHint().height();
            passwordArea->setMinimumHeight(password->fontMetrics().height() + scrollbarHeight);
            passwordArea->setMaximumHeight(password->sizeHint().height() + scrollbarHeight);
        };
        fitPassword();
        new WidgetObserver(ui->entryPasswordLabel, [passwordArea, fitPassword](QEvent::Type event) {
            if (event == QEvent::FontChange) {
                QMetaObject::invokeMethod(passwordArea, fitPassword, Qt::QueuedConnection);
            }
        });
        for (auto notes : {ui->entryNotesTextEdit, ui->groupNotesTextEdit}) {
            notes->setMinimumHeight(notes->fontMetrics().height());
        }
        for (auto tab : {ui->entryGeneralTab, ui->groupGeneralTab, ui->entryAdvancedTab}) {
            tab->layout()->setContentsMargins(
                Metrics::s(Metrics::Space2), Metrics::s(Metrics::Space1), Metrics::s(Metrics::Space2), 0);
        }
        ui->entryTabWidget->setTabText(ui->entryTabWidget->indexOf(ui->entryAutotypeTab),
                                       QObject::tr("Auto-Type") /* existing translated string */);

        for (auto label : preview->findChildren<QLabel*>()) {
            const bool fieldTitle =
                label->objectName().endsWith(QLatin1String("TitleLabel")) || label == ui->groupShareTypeLabel;
            if (!fieldTitle || label == ui->entryTitleLabel || label == ui->groupTitleLabel) {
                continue;
            }
            label->unsetLayoutDirection();
            label->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
            Type::apply(label, Type::bodyStrong);
            setColor(label, &Tokens::textSecondary, {QPalette::WindowText});
        }

        for (auto button : {ui->entryCloseButton, ui->groupCloseButton}) {
            button->setAutoRaise(true);
            button->setFixedSize(Metrics::s(28), Metrics::s(28));
            const auto refreshIcon = [button] { button->setIcon(icons()->icon("dialog-close")); };
            refreshIcon();
            installThemeRefresh(button, refreshIcon);
        }

        polishPreviewHeader(ui->entryTitleLabel, ui->entryIcon);
        new WidgetObserver(ui->entryIcon, [refreshEntryIcon](QEvent::Type event) {
            if (event == QEvent::Resize || event == QEvent::Show || event == QEvent::ApplicationFontChange
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
                || event == QEvent::DevicePixelRatioChange
#endif
            ) {
                refreshEntryIcon();
            }
        });
        polishPreviewHeader(ui->groupTitleLabel, ui->groupIcon);
        polishPreviewAction(ui->togglePasswordButton);
        auto urlRow = new QHBoxLayout;
        int row, column, rowSpan, columnSpan;
        ui->gridLayout->getItemPosition(ui->gridLayout->indexOf(ui->entryUrlLabel), &row, &column, &rowSpan, &columnSpan);
        ui->gridLayout->removeWidget(ui->entryUrlLabel);
        ui->gridLayout->addLayout(urlRow, row, column, rowSpan, columnSpan);
        urlRow->addWidget(ui->entryUrlLabel, 1);
        auto card = new PreviewCard(preview, ui, urlRow, entry, locked);
        preview->setProperty(PreviewCardProperty, QVariant::fromValue(static_cast<QObject*>(card)));
    }

    QStringList previewTags(const Entry* entry)
    {
        auto tags = entry->tagList();
        if (isActive()) {
            tags.removeIf([](const QString& tag) { return isFavoriteTag(tag); });
        }
        return tags;
    }

    QWidget* entryEditorHost(DatabaseWidget* database, Entry* entry, bool create)
    {
        auto* preview = database->findChild<EntryPreviewWidget*>();
        auto* card = preview ? previewCard(preview) : nullptr;
        if (card) {
            if (create) {
                Shell::hideHome(database);
                card->prepareForCreateEditor();
            } else {
                preview->setEntry(entry);
            }
        }
        return card ? card->editorHost() : nullptr;
    }

    void showEntryEditor(DatabaseWidget* database, QWidget* editor)
    {
        if (auto* preview = database->findChild<EntryPreviewWidget*>()) {
            if (auto* card = previewCard(preview)) {
                card->showEditor(editor);
            }
        }
    }

    namespace
    {
        // The item pane's "nothing chosen" state: the real logo, large and faint, and one line of help.
        class EmptyPreviewPage final : public QWidget
        {
        public:
            explicit EmptyPreviewPage(QWidget* parent)
                : QWidget(parent)
            {
                setObjectName(QStringLiteral("qaflEmptyPreview"));
                setAttribute(Qt::WA_TransparentForMouseEvents);
                installThemeRefresh(this, [this] { update(); });
            }

            QString message() const
            {
                const auto* action = window() ? window()->findChild<QAction*>(QStringLiteral("actionEntryNew")) : nullptr;
                const QString shortcut = action ? action->shortcut().toString(QKeySequence::NativeText) : QString();
                return shortcut.isEmpty() ? QCoreApplication::translate("Qafl::Layout", "Select an item")
                                          : QCoreApplication::translate("Qafl::Layout", "Select an item or press %1")
                                                .arg(shortcut);
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                painter.setRenderHint(QPainter::SmoothPixmapTransform);
                const int side = qMin(Metrics::s(160), qMin(width(), height()) / 2);
                const int gap = Metrics::s(Metrics::Space4);
                const QFont font = Type::body();
                const QFontMetrics metrics(font);
                const int blockHeight = side + gap + metrics.height();
                const int top = (height() - blockHeight) / 2;
                const QRect logo((width() - side) / 2, top, side, side);
                if (side > 0) {
                    painter.setOpacity(0.08);
                    icons()->applicationIcon().paint(&painter, logo);
                    painter.setOpacity(1.0);
                }
                painter.setFont(font);
                painter.setPen(QColor(current().textSecondary));
                const QRect textRect(Metrics::s(Metrics::Space4),
                                     logo.bottom() + gap,
                                     width() - Metrics::s(Metrics::Space4) * 2,
                                     metrics.height());
                painter.drawText(textRect,
                                 Qt::AlignHCenter | Qt::AlignVCenter,
                                 metrics.elidedText(message(), Qt::ElideRight, textRect.width()));
            }
        };
    } // namespace

    bool showEmptyPreview(EntryPreviewWidget* preview, Ui::EntryPreviewWidget* ui)
    {
        if (!isActive() || !preview || !ui || Settings::listStyle() != Settings::ListStyle::Cards) {
            return false;
        }
        // An empty list shows its own empty state; the pane would only repeat it.
        auto* database = databaseWidget(preview);
        if (!database || !database->entryView() || Cards::entryCount(database->entryView()) == 0) {
            return false;
        }
        // EmptyPreviewPage has no Q_OBJECT, so look it up as a QWidget (Qt 6.7+ asserts on
        // findChild with a class that lacks it).
        auto* page = static_cast<EmptyPreviewPage*>(
            ui->stackedWidget->findChild<QWidget*>(QStringLiteral("qaflEmptyPreview"), Qt::FindDirectChildrenOnly));
        if (!page) {
            page = new EmptyPreviewPage(ui->stackedWidget);
            ui->stackedWidget->addWidget(page);
        }
        ui->stackedWidget->setCurrentWidget(page);
        page->update();
        return true;
    }

    bool hideFolderPreview(const EntryPreviewWidget* preview)
    {
        if (!isActive()) {
            return false;
        }
        // Two or more chosen items show the bulk actions on this page, so keep the pane then.
        const auto* database = databaseWidget(const_cast<EntryPreviewWidget*>(preview));
        return !database || database->numberOfSelectedEntries() < 2;
    }

    void clearEntryPreviewSecrets(EntryPreviewWidget* preview, Ui::EntryPreviewWidget* ui)
    {
        if (auto* card = previewCard(preview)) {
            card->clearSecrets();
        }
        ui->entryPasswordLabel->setTextFormat(Qt::PlainText);
        ui->entryPasswordLabel->clear();
        ui->entryTotpLabel->clear();
        ui->entryUsernameLabel->setText({});
        ui->entryNotesTextEdit->setPlainText({});
        ui->entryUrlLabel->setRawText({});
        ui->entryUrlLabel->setUrl({});
        ui->entryAttributesTable->clearContents();
    }

    void refreshEntryDetails(EntryPreviewWidget* preview, Ui::EntryPreviewWidget*, const Entry* entry)
    {
        if (!isActive()) {
            return;
        }
        if (auto card = static_cast<PreviewCard*>(preview->property(PreviewCardProperty).value<QObject*>())) {
            card->setEntry(entry);
        }
    }

    QRect previewTagRect(const QWidget* tags, const QRect& bounds, const QRect& logical)
    {
        if (isActive() && tags->property(CardTagsProperty).toBool() && logical.width() <= bounds.width()) {
            return QStyle::visualRect(Qt::RightToLeft, bounds, logical);
        }
        return logical;
    }

    void setEntryPreviewIcon(QLabel* label, const Entry* entry)
    {
        label->setPixmap(IconTheme::entryIconPixmap(entry, IconSize::Large, label, label->width()));
    }

    void setEntryPreviewTitle(EntryPreviewWidget* preview,
                              ElidedLabel* label,
                              const QString& title,
                              const QString& fullTitle,
                              const Group* group)
    {
        if (auto card = previewCard(preview)) {
            card->setTitle(title, fullTitle, group);
        } else {
            label->setRawText(fullTitle);
        }
    }
} // namespace Qafl::Layout
