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

#include "gui/qafl/entry/QaflSiteLogos.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/qafl/shell/QaflLinks.h"
#include "gui/styles/qafl/QaflDialogs.h"
#include "gui/styles/qafl/QaflIcons.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflMotion.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflPalette.h"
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
#include "cloud/CloudSyncManager.h"
#include "cloud/DropboxProvider.h"
#include "cloud/GoogleDriveProvider.h"
#include "cloud/OAuthLoopback.h"
#include "cloud/SyncedFolderProvider.h"
#include "cloud/WebDavProvider.h"
#include "gui/qafl/updater/QaflUpdater.h"
#include "gui/qafl/vault/QaflOpenFromCloud.h"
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
    using detail::addOptionRow;
    using detail::SettingsController;

    namespace
    {
        QString stripMnemonic(const QString& text)
        {
            QString out;
            out.reserve(text.size());
            int i = 0;
            while (i < text.size()) {
                if (text.at(i) == QLatin1Char('&')) {
                    // "&&" is a literal ampersand; a single "&" only marks a mnemonic and is dropped.
                    if (i + 1 < text.size() && text.at(i + 1) == QLatin1Char('&')) {
                        out.append(QLatin1Char('&'));
                        i += 2;
                    } else {
                        ++i;
                    }
                    continue;
                }
                out.append(text.at(i));
                ++i;
            }
            return out;
        }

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

        // Centered responsive column host: fills the scroll viewport and keeps column
        // optically centered in both LTR and RTL without ever creating a one-sided void.
        class CenteredPageHost final : public QWidget
        {
        public:
            CenteredPageHost(int maxColumnWidth, int minPadding, QWidget* parent)
                : QWidget(parent)
                , m_maxColumnWidth(maxColumnWidth)
                , m_minPadding(minPadding)
            {
                setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
            }

            void updateHorizontalMargins()
            {
                if (auto* lay = layout()) {
                    const int avail = width();
                    const int target =
                        qMin(Metrics::s(m_maxColumnWidth), qMax(0, avail - Metrics::s(m_minPadding) * 2));
                    const int side = qMax(Metrics::s(m_minPadding), (avail - target) / 2);
                    const auto m = lay->contentsMargins();
                    if (m.left() != side || m.right() != side) {
                        lay->setContentsMargins(side, m.top(), side, m.bottom());
                    }
                }
            }

        protected:
            void resizeEvent(QResizeEvent* event) override
            {
                QWidget::resizeEvent(event);
                updateHorizontalMargins();
            }

            void showEvent(QShowEvent* event) override
            {
                QWidget::showEvent(event);
                updateHorizontalMargins();
            }

        private:
            int m_maxColumnWidth;
            int m_minPadding;
        };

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
                return {m_list->viewport()->width(), Metrics::d(36, 30)};
            }

            void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
            {
                QStyleOptionViewItem item(option);
                initStyleOption(&item, index);
                Painter::drawPrimitive(QStyle::PE_PanelItemViewItem, &item, painter, m_list);

                const auto t = current();
                const bool enabled = item.state & QStyle::State_Enabled;
                const bool selected = item.state & QStyle::State_Selected;
                const int iconSide = Metrics::iconSizeSmall();
                const auto iconRect = QStyle::visualRect(
                    item.direction,
                    item.rect,
                    QRect(item.rect.left() + 14, item.rect.center().y() - iconSide / 2, iconSide, iconSide));
                const auto textRect = QStyle::visualRect(
                    item.direction, item.rect, item.rect.adjusted(14 + iconSide + 10, 0, Metrics::s(-12), 0));
                painter->save();
                painter->setFont(selected ? Type::sidebarLabelStrong() : Type::sidebarLabel());
                painter->setPen(QColor(enabled ? t.textPrimary : t.textDisabled));
                const auto mode = enabled ? QIcon::Normal : QIcon::Disabled;
                const QRgb iconColor = !enabled ? t.iconDisabled : (selected ? t.accentSubtleText : t.textSecondary);
                if (item.icon.isMask()) {
                    auto icon = item.icon.pixmap(iconRect.size(), painter->device()->devicePixelRatioF(), mode);
                    QPainter tint(&icon);
                    tint.setCompositionMode(QPainter::CompositionMode_SourceIn);
                    tint.fillRect(icon.rect(), QColor(iconColor));
                    tint.end();
                    painter->drawPixmap(iconRect, icon);
                } else {
                    item.icon.paint(painter, iconRect, Qt::AlignCenter, mode);
                }
                painter->drawText(textRect,
                                  QStyle::visualAlignment(item.direction, Qt::AlignLeading | Qt::AlignVCenter),
                                  item.fontMetrics.elidedText(item.text, Qt::ElideRight, textRect.width()));

                const bool showFocus =
                    (item.state & QStyle::State_HasFocus)
                    && ((item.state & QStyle::State_KeyboardFocusChange) || Settings::alwaysShowFocusRings());
                if (showFocus) {
                    painter->setRenderHint(QPainter::Antialiasing);
                    painter->setPen(QPen(QColor(t.accent), focusRingWidth(1.0)));
                    painter->setBrush(Qt::NoBrush);
                    const int extraInset = isHighContrast() ? 1 : 0;
                    painter->drawRoundedRect(item.rect.adjusted(4, 1 + extraInset, -5, -2 - extraInset),
                                             Metrics::sf(Metrics::RadiusControl),
                                             Metrics::sf(Metrics::RadiusControl));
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
                if (m_heights.size() == 8) {
                    m_heights.clear();
                }
                const int preferred = QVBoxLayout::heightForWidth(width);
                auto heights = m_heights.insert(width, {preferred, -1});
                heights->minimum = QVBoxLayout::minimumHeightForWidth(width);
                return *heights;
            }

            mutable QHash<int, Heights> m_heights;
        };

        class ToggleSwitchAnimator final : public QObject
        {
        public:
            explicit ToggleSwitchAnimator(QCheckBox* check, bool pillOnly)
                : QObject(check)
                , m_check(check)
                , m_pillOnly(pillOnly)
            {
                m_check->setProperty("qaflToggleSwitch", true);
                if (m_pillOnly) {
                    m_check->setProperty("qaflToggleOnly", true);
                    m_check->setAttribute(Qt::WA_Hover, true);
                    m_check->setFixedSize(Metrics::s(44), Metrics::s(28));
                    m_check->installEventFilter(this);
                }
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

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (watched == m_check && m_pillOnly && event->type() == QEvent::Paint && Qafl::isActive()) {
                    QStyleOptionButton opt;
                    opt.initFrom(m_check);
                    opt.state |= m_check->isChecked() ? QStyle::State_On : QStyle::State_Off;
                    if (m_check->isDown()) {
                        opt.state |= QStyle::State_Sunken;
                    }
                    QPainter p(m_check);
                    Qafl::Painter::drawControl(QStyle::CE_CheckBox, &opt, &p, m_check);
                    return true;
                }
                return false;
            }

        private:
            QCheckBox* const m_check;
            bool m_pillOnly = false;
            QPointer<QVariantAnimation> m_anim;
        };

        void enableToggleSwitch(QAbstractButton* control, bool pillOnly)
        {
            if (auto* check = qobject_cast<QCheckBox*>(control)) {
                if (!check->property("qaflToggleSwitch").toBool()) {
                    new ToggleSwitchAnimator(check, pillOnly);
                } else if (pillOnly) {
                    check->setProperty("qaflToggleOnly", true);
                    check->setFixedSize(Metrics::s(44), Metrics::s(28));
                }
                if (pillOnly) {
                    check->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
                }
                Qafl::repolish(check);
            }
        }

        // Click anywhere on a toggle SettingsRow to toggle its trailing switch, and mirror enabled state.
        class ToggleRowBinder final : public QObject
        {
        public:
            ToggleRowBinder(QWidget* row, QLabel* titleLabel, QLabel* descLabel, QAbstractButton* toggle)
                : QObject(row)
                , m_row(row)
                , m_title(titleLabel)
                , m_desc(descLabel)
                , m_toggle(toggle)
            {
                row->installEventFilter(this);
                toggle->installEventFilter(this);
                syncEnabled();
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (watched == m_toggle && event->type() == QEvent::EnabledChange) {
                    syncEnabled();
                } else if (watched == m_row && event->type() == QEvent::MouseButtonRelease) {
                    auto* me = static_cast<QMouseEvent*>(event);
                    if (me->button() == Qt::LeftButton && m_toggle && m_toggle->isEnabled()) {
                        const QPoint posInToggle = m_toggle->mapFrom(m_row, me->position().toPoint());
                        if (!m_toggle->rect().contains(posInToggle)) {
                            m_toggle->click();
                            return true;
                        }
                    }
                }
                return false;
            }

        private:
            void syncEnabled()
            {
                const bool enabled = m_toggle && m_toggle->isEnabled();
                if (m_title) {
                    m_title->setEnabled(enabled);
                }
                if (m_desc) {
                    m_desc->setEnabled(enabled);
                }
                m_row->setCursor(enabled ? Qt::PointingHandCursor : Qt::ArrowCursor);
            }

            QWidget* const m_row;
            QPointer<QLabel> m_title;
            QPointer<QLabel> m_desc;
            QPointer<QAbstractButton> m_toggle;
        };
    } // namespace

    namespace detail
    {
        void addOptionRow(Section& section, QWidget* row, bool indented, bool initiallyHidden)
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

        QLabel* makePageTitle(CalmPage& page, const QString& title)
        {
            auto* label = new QLabel(title, page.column);
            label->setObjectName(QStringLiteral("qaflSettingsPageTitle"));
            label->setTextFormat(Qt::PlainText);
            label->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
            label->setWordWrap(true);
            Type::apply(label, Type::pageTitle);
            page.layout->addWidget(label);
            return label;
        }
    } // namespace detail

    QString ltrIsolate(const QString& text)
    {
        return QChar(0x2066) + text + QChar(0x2069);
    }

    void styleProperty(QWidget* widget, const char* name, const QVariant& value)
    {
        widget->setProperty(name, value);
        Qafl::repolish(widget);
    }

    QLabel* makeCaption(QWidget* parent, const QString& text)
    {
        auto* label = new QLabel(text, parent);
        label->setObjectName(QStringLiteral("qaflRowDescription"));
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
            const int indicatorHeight =
                group->isCheckable() ? group->style()->pixelMetric(QStyle::PM_IndicatorHeight, nullptr, group) : 0;
            const int headingHeight = qMax(titleHeight, indicatorHeight);
            layout->setContentsMargins(0, headingHeight > 0 ? headingHeight + Metrics::s(8) : 0, 0, 0);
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
            layout->setContentsMargins(Metrics::margins(16, 12));
            layout->setSpacing(Metrics::s(10));
        }
        if (auto* columns = dialog->findChild<QHBoxLayout*>(QStringLiteral("horizontalLayout"))) {
            columns->setSpacing(Metrics::s(Metrics::Space3));
            columns->setStretch(1, 1);
        }
        auto* headline = dialog->headlineLabel();
        Type::apply(headline, Type::title);
        headline->setWordWrap(true);
        headline->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        if (auto* buttons = dialog->findChild<QDialogButtonBox*>(QStringLiteral("buttonBox"))) {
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
        int sidebarWidth = Metrics::s(204);
        const QFontMetrics fm(Type::sidebarLabelStrong());
        for (int i = 0; i < list->count(); ++i) {
            sidebarWidth = qMax(sidebarWidth, fm.horizontalAdvance(list->item(i)->text()) + 58);
        }
        list->parentWidget()->setFixedWidth(qMin(sidebarWidth, Metrics::s(244)));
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
        page.scroll->setWidgetResizable(true);

        auto* centeredHost = new CenteredPageHost(ColumnMaxWidth, HorizontalPadding, page.scroll);
        page.host = centeredHost;
        auto* hostLayout = new QVBoxLayout(page.host);
        hostLayout->setContentsMargins(
            Metrics::s(HorizontalPadding), Metrics::s(Metrics::Space4), Metrics::s(HorizontalPadding), Metrics::s(40));
        hostLayout->setSpacing(0);

        page.column = new QWidget(page.host);
        page.column->setObjectName(QLatin1String(columnName));
        page.column->setMinimumWidth(Metrics::s(ColumnMinWidth));
        page.column->setMaximumWidth(Metrics::s(ColumnMaxWidth));
        page.column->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        page.layout = new PageColumnLayout(page.column);
        page.layout->setContentsMargins(0, 0, 0, 0);
        page.layout->setSpacing(Metrics::s(SectionSpacing));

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
        outer->setSpacing(Metrics::s(Metrics::Space2));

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
        section.optionsLayout->setContentsMargins(Metrics::margins(16, 8));
        section.optionsLayout->setSpacing(0);
        outer->addWidget(section.card);

        page.layout->addWidget(section.widget);
        return section;
    }

    void finalizeSection(Section& section)
    {
        // A row can be hidden from the start (e.g. a platform-only option), so a divider is shown
        // only between two rows that are both shown.
        if (auto* layout = section.optionsLayout) {
            bool seenRow = false;
            for (int i = 0; i < layout->count(); ++i) {
                auto* item = layout->itemAt(i);
                if (auto* widget = item->widget()) {
                    if (widget->property("qaflSettingsDivider").toBool()) {
                        auto* target =
                            qobject_cast<QWidget*>(widget->property("qaflDividerForRow").value<QObject*>());
                        widget->setVisible(seenRow && target && !target->isHidden());
                    } else if (!widget->isHidden()) {
                        seenRow = true;
                    }
                }
            }
        }
        if (section.visibleOptions == 0) {
            section.widget->setProperty("qaflBaseHidden", true);
            section.widget->hide();
        }
    }

    QWidget* addSettingsRow(CalmPage&,
                            Section& section,
                            const QString& title,
                            const QString& description,
                            QWidget* trailingControl,
                            bool indented,
                            bool initiallyHidden)
    {
        auto* row = new QWidget(section.card ? static_cast<QWidget*>(section.card) : section.widget);
        row->setProperty("qaflRowHasDescription", !description.isEmpty());
        row->setMinimumHeight(description.isEmpty() ? Metrics::s(48) : Metrics::s(60));
        auto* hLayout = new QHBoxLayout(row);
        const int vPad = Metrics::d(8, 5);
        hLayout->setContentsMargins(0, vPad, 0, vPad);
        hLayout->setSpacing(Metrics::s(Metrics::Space4));

        auto* textCol = new QVBoxLayout();
        textCol->setContentsMargins(0, 0, 0, 0);
        textCol->setSpacing(Metrics::s(2));

        auto* titleLabel = new QLabel(title, row);
        titleLabel->setObjectName(QStringLiteral("qaflRowTitle"));
        titleLabel->setTextFormat(Qt::PlainText);
        titleLabel->setWordWrap(true);
        titleLabel->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
        Type::apply(titleLabel, Type::bodyMedium);
        textCol->addWidget(titleLabel);

        if (!description.isEmpty()) {
            textCol->addWidget(makeCaption(row, description));
        }
        hLayout->addLayout(textCol, 1);

        if (trailingControl) {
            hLayout->addWidget(trailingControl, 0, Qt::AlignVCenter);
        }

        addOptionRow(section, row, indented, initiallyHidden);
        if (initiallyHidden) {
            row->hide();
        } else {
            ++section.visibleOptions;
        }
        return row;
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
        const QString cleanTitle = stripMnemonic(control->text());
        control->setAccessibleName(cleanTitle);
        control->setAccessibleDescription(description.isEmpty() ? cleanTitle : description);

        const bool isCheckBox = qobject_cast<QCheckBox*>(control) != nullptr;
        if (isCheckBox) {
            enableToggleSwitch(control, true);
            auto* row = addSettingsRow(page, section, cleanTitle, description, control, indented, hidden);
            auto* titleLabel = row->findChild<QLabel*>(QStringLiteral("qaflRowTitle"));
            auto* descLabel = row->findChild<QLabel*>(QStringLiteral("qaflRowDescription"));
            if (titleLabel) {
                titleLabel->setBuddy(control);
            }
            new ToggleRowBinder(row, titleLabel, descLabel, control);
        } else {
            auto* row = new QWidget(section.card ? static_cast<QWidget*>(section.card) : section.widget);
            auto* rowLayout = new QVBoxLayout(row);
            rowLayout->setContentsMargins(Metrics::margins(0, 6));
            rowLayout->setSpacing(Metrics::s(Metrics::Space1));
            rowLayout->addWidget(control);
            if (!description.isEmpty()) {
                auto* captionRow = new QHBoxLayout();
                captionRow->setContentsMargins(0, 0, 0, 0);
                captionRow->setSpacing(0);
                captionRow->addSpacing(CheckboxTextIndent);
                captionRow->addWidget(makeCaption(row, description));
                rowLayout->addLayout(captionRow);
            }
            addOptionRow(section, row, indented, hidden);
            if (hidden) {
                row->hide();
            } else {
                ++section.visibleOptions;
            }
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
        const QString cleanTitle = stripMnemonic(check->text());
        enableToggleSwitch(check, true);

        spin->setLayoutDirection(Qt::LeftToRight);
        if (spin->accessibleName().isEmpty()) {
            spin->setAccessibleName(cleanTitle);
        }
        check->setAccessibleName(cleanTitle);
        check->setAccessibleDescription(description.isEmpty() ? cleanTitle : description);
        spin->setAccessibleDescription(description.isEmpty() ? cleanTitle : description);

        auto* trailing = new QWidget(section.card ? static_cast<QWidget*>(section.card) : section.widget);
        auto* trailingLayout = new QHBoxLayout(trailing);
        trailingLayout->setContentsMargins(0, 0, 0, 0);
        trailingLayout->setSpacing(Metrics::s(10));
        trailingLayout->addWidget(check, 0, Qt::AlignVCenter);
        trailingLayout->addWidget(spin, 0, Qt::AlignVCenter);

        auto* row = addSettingsRow(page, section, cleanTitle, description, trailing, indented, hidden);
        auto* titleLabel = row->findChild<QLabel*>(QStringLiteral("qaflRowTitle"));
        auto* descLabel = row->findChild<QLabel*>(QStringLiteral("qaflRowDescription"));
        if (titleLabel) {
            titleLabel->setBuddy(check);
        }
        new ToggleRowBinder(row, titleLabel, descLabel, check);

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
        row->setProperty("qaflRowHasDescription", !description.isEmpty());
        row->setMinimumHeight(description.isEmpty() ? Metrics::s(48) : Metrics::s(60));
        auto* hLayout = new QHBoxLayout(row);
        const int vPad = Metrics::d(8, 5);
        hLayout->setContentsMargins(0, vPad, 0, vPad);
        hLayout->setSpacing(Metrics::s(Metrics::Space4));

        auto* textCol = new QVBoxLayout();
        textCol->setContentsMargins(0, 0, 0, 0);
        textCol->setSpacing(Metrics::s(2));
        if (label) {
            label->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
            label->setWordWrap(true);
            label->setBuddy(control);
            Type::apply(label, Type::bodyMedium);
            textCol->addWidget(label);
            if (control->accessibleName().isEmpty()) {
                control->setAccessibleName(stripMnemonic(label->text()));
            }
        }
        if (!description.isEmpty()) {
            textCol->addWidget(makeCaption(row, description));
        }
        hLayout->addLayout(textCol, 1);

        if (auto* combo = qobject_cast<QComboBox*>(control)) {
            combo->setMinimumWidth(qMax(combo->minimumWidth(), Metrics::s(ComboMinWidth)));
        }
        if (forceLtr) {
            control->setLayoutDirection(Qt::LeftToRight);
        }
        control->setAccessibleDescription(description.isEmpty() && label ? stripMnemonic(label->text()) : description);
        hLayout->addWidget(control, 0, Qt::AlignVCenter);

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
        if (!settings
            || settings->findChild<QObject*>(QStringLiteral("qaflSettingsController"), Qt::FindDirectChildrenOnly)) {
            return;
        }
        configureDialogChrome(settings);
        auto* controller = new SettingsController(settings);
        controller->setObjectName(QStringLiteral("qaflSettingsController"));
    }

    void openGeneralBackups(ApplicationSettingsWidget* settings)
    {
        if (settings) {
            auto* controller =
                settings->findChild<QObject*>(QStringLiteral("qaflSettingsController"), Qt::FindDirectChildrenOnly);
            if (auto* pages = dynamic_cast<SettingsController*>(controller)) {
                pages->openBackups();
            }
        }
    }

    void openSection(ApplicationSettingsWidget* settings, const QString& sectionId)
    {
        if (settings) {
            auto* controller =
                settings->findChild<QObject*>(QStringLiteral("qaflSettingsController"), Qt::FindDirectChildrenOnly);
            if (auto* pages = dynamic_cast<SettingsController*>(controller)) {
                pages->openSectionById(sectionId);
            }
        }
    }

    QFrame* cloudSyncSlot(ApplicationSettingsWidget* settings)
    {
        if (settings) {
            auto* controller =
                settings->findChild<QObject*>(QStringLiteral("qaflSettingsController"), Qt::FindDirectChildrenOnly);
            if (auto* pages = dynamic_cast<SettingsController*>(controller)) {
                return pages->cloudSyncSlotFrame();
            }
        }
        return nullptr;
    }
} // namespace Qafl::SettingsPages
