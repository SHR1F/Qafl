/*
 * Copyright (C) 2026 Qafl contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */


#include "gui/qafl/shell/QaflShell.h"
#include "gui/qafl/shell/QaflShell_p.h"
#include "config-keepassx.h"
#ifdef KPXC_FEATURE_BROWSER
#include "gui/qafl/settings/QaflBrowserHub.h"
#include "gui/qafl/entry/QaflEnrollTotp.h"
#endif
#include "gui/qafl/entry/QaflQrScanner.h"
#ifdef KPXC_FEATURE_NETWORK
#include "gui/qafl/vault/QaflOpenFromCloud.h"
#include "cloud/CloudSyncManager.h"
#endif
#include "gui/qafl/home/QaflHome.h"
#include "gui/styles/qafl/QaflMenus.h"
#include "gui/qafl/shell/QaflShortcuts.h"

#include "gui/styles/qafl/QaflCards.h"
#include "gui/qafl/shell/QaflCockpit.h"
#include "gui/qafl/shell/QaflCommandPalette.h"
#include "gui/qafl/entry/QaflEmergencySheet.h"
#include "gui/styles/qafl/QaflIcons.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/qafl/shell/QaflLayout.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflMotion.h"
#include "gui/qafl/home/QaflNewItem.h"
#include "gui/qafl/entry/QaflEdit.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/qafl/entry/QaflSiteLogos.h"
#include "gui/qafl/settings/QaflSettingsPages.h"
#include "gui/qafl/safety/QaflWatchtower.h"
#include "gui/styles/qafl/QaflType.h"
#include "core/Config.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/InactivityTimer.h"
#include "core/Metadata.h"
#include "core/Tools.h"
#include "gui/ApplicationSettingsWidget.h"
#include "gui/Clipboard.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/EntryPreviewWidget.h"
#include "gui/Icons.h"
#include "gui/MainWindow.h"
#include "gui/SearchWidget.h"
#include "gui/entry/EntryView.h"
#include "gui/group/GroupModel.h"
#include "gui/group/GroupView.h"
#include "gui/tag/TagView.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QButtonGroup>
#include <QCoreApplication>
#include <QCursor>
#include <QDir>
#include <QEasingCurve>
#include <QElapsedTimer>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFocusEvent>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIconEngine>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QPainter>
#include <QPainterPath>
#include <QPersistentModelIndex>
#include <QPixmapCache>
#include <QPushButton>
#include <QPointer>
#include <QScopedValueRollback>
#include <QSet>
#include <QSettings>
#include <QShortcut>
#include <QSplitter>
#include <QStackedWidget>
#include <QStatusBar>
#include <QStyleOption>
#include <QStyledItemDelegate>
#include <QTabBar>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QWidgetAction>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <chrono>
#include <functional>
#include <numeric>

namespace Qafl::Shell
{
    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::Shell)
        };
    }
} // namespace Qafl::Shell

namespace Qafl::Shell
{
    namespace detail
    {
        namespace
        {
        class SearchHintOverlay final : public QWidget
        {
        public:
            SearchHintOverlay(QLineEdit* edit, DatabaseTabWidget* tabs)
                : QWidget(edit)
                , m_edit(edit)
                , m_tabs(tabs)
            {
                setObjectName(QStringLiteral("qaflSearchHint"));
                setAttribute(Qt::WA_Hover, true);
                setCursor(Qt::PointingHandCursor);
                setFocusPolicy(Qt::NoFocus);
                setLayoutDirection(Qt::LeftToRight);
                setToolTip(Text::tr("Open quick command palette (Ctrl+K)"));
                m_edit->installEventFilter(this);
                connect(m_edit, &QLineEdit::textChanged, this, &SearchHintOverlay::sync);
                connect(m_tabs, &DatabaseTabWidget::tabNameChanged, this, &SearchHintOverlay::refreshPlaceholder);
                connect(m_tabs, &DatabaseTabWidget::activeDatabaseChanged, this, &SearchHintOverlay::refreshPlaceholder);
                refreshPlaceholder();
                sync();
                installThemeRefresh(this, [this] {
                    sync();
                    update();
                });
            }

            void refreshPlaceholder()
            {
                const auto* current = m_tabs ? m_tabs->currentDatabaseWidget() : nullptr;
                const QString name = vaultName(current);
                const QString placeholder = name.isEmpty()
                    ? Text::tr("Search")
                    : Text::tr("Search in %1").arg(name);
                m_edit->setPlaceholderText(placeholder);
                m_edit->setAccessibleName(placeholder);
                m_edit->setToolTip(tooltip(Text::tr("Search"), QKeySequence::Find));
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (watched == m_edit) {
                    switch (event->type()) {
                    case QEvent::LanguageChange:
                        refreshPlaceholder();
                        sync();
                        break;
                    case QEvent::Resize:
                    case QEvent::Show:
                    case QEvent::LayoutDirectionChange:
                    case QEvent::FontChange:
                    case QEvent::StyleChange:
                    case QEvent::ThemeChange:
                        sync();
                        break;
                    default:
                        break;
                    }
                }
                return false;
            }

            void changeEvent(QEvent* event) override
            {
                QWidget::changeEvent(event);
                if (event->type() == QEvent::LanguageChange) {
                    refreshPlaceholder();
                    sync();
                } else if (event->type() == QEvent::StyleChange || event->type() == QEvent::ThemeChange) {
                    update();
                }
            }

            void mouseReleaseEvent(QMouseEvent* event) override
            {
                if (event->button() == Qt::LeftButton && rect().contains(event->pos())) {
                    if (auto* mw = qobject_cast<MainWindow*>(window())) {
                        QaflCommandPalette::openFor(mw);
                    }
                    event->accept();
                    return;
                }
                QWidget::mouseReleaseEvent(event);
            }

            void enterEvent(QEnterEvent* event) override
            {
                QWidget::enterEvent(event);
                update();
            }

            void leaveEvent(QEvent* event) override
            {
                QWidget::leaveEvent(event);
                update();
            }

            void paintEvent(QPaintEvent*) override
            {
                const auto colors = current();
                const QString label = Text::tr("Ctrl K");
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                painter.setFont(Type::caption());
                painter.setPen(QPen(QColor(colors.borderSubtle), 1.0));
                painter.setBrush(QColor(underMouse() ? colors.bgControlHover : colors.bgControl));
                painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5),
                                        Metrics::sf(Metrics::RadiusSmall),
                                        Metrics::sf(Metrics::RadiusSmall));
                painter.setPen(QColor(colors.textSecondary));
                painter.drawText(rect(), Qt::AlignCenter, label);
            }

        private:
            void sync()
            {
                const QString label = Text::tr("Ctrl K");
                const QFontMetrics fm(Type::caption());
                const int w = fm.horizontalAdvance(label) + 12;
                const int h = qBound(18, fm.height() + 4, qMax(18, m_edit->height() - 10));
                const bool empty = m_edit->text().isEmpty();
                setVisible(empty);
                if (empty) {
                    // Qt can still be fading out the clear button when the shortcut hint reappears.
                    const auto* style = m_edit->style();
                    const int trailingInset = 8 + (m_edit->isClearButtonEnabled()
                        ? style->pixelMetric(QStyle::PM_LineEditIconSize, nullptr, m_edit)
                            + 2 * style->pixelMetric(QStyle::PM_LineEditIconMargin, nullptr, m_edit)
                        : 0);
                    const QRect logical(m_edit->width() - w - trailingInset, (m_edit->height() - h) / 2, w, h);
                    setGeometry(QStyle::visualRect(m_edit->layoutDirection(), m_edit->rect(), logical));
                    const int reserve = w + trailingInset + 4;
                    if (m_edit->layoutDirection() == Qt::RightToLeft) {
                        m_edit->setTextMargins(reserve, 0, 0, 0);
                    } else {
                        m_edit->setTextMargins(0, 0, reserve, 0);
                    }
                } else {
                    m_edit->setTextMargins(0, 0, 0, 0);
                }
                update();
            }

            QLineEdit* const m_edit;
            QPointer<DatabaseTabWidget> m_tabs;
        };
        }

        void installSearch(DatabaseTabWidget* tabs, SearchWidget* search)
        {
            auto* edit = search->findChild<QLineEdit*>(QStringLiteral("searchEdit"));
            edit->setFixedHeight(Metrics::s(SearchHeight));
            search->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

            if (auto* helpAction = search->findChild<QAction*>(QStringLiteral("helpIcon"))) {
                helpAction->setVisible(false);
                for (auto* button : edit->findChildren<QToolButton*>()) {
                    if (button->defaultAction() == helpAction) {
                        button->hide();
                    }
                }
            }

            auto* layout = qobject_cast<QHBoxLayout*>(search->layout());
            layout->removeWidget(edit);
            layout->setContentsMargins(0, 0, 0, 0);
            auto* field = new QWidget(search);
            field->setObjectName(QStringLiteral("qaflSearchField"));
            field->setMaximumWidth(Metrics::s(SearchWidth));
            auto* fieldLayout = new QHBoxLayout(field);
            fieldLayout->setContentsMargins(0, 0, 0, 0);
            fieldLayout->setSpacing(0);
            fieldLayout->addWidget(edit, 1);
            // Keep shortcuts and keyboard navigation directed at the reparented search input.
            search->setFocusProxy(edit);

            new SearchHintOverlay(edit, tabs);

            layout->addStretch(1);
            layout->addWidget(field, 100);
            layout->addStretch(1);
        }
    } // namespace detail
} // namespace Qafl::Shell
