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

#include "gui/qafl/shell/QaflShortcuts.h"
#include "gui/styles/qafl/QaflMetrics.h"

#include "gui/qafl/shell/QaflCommandPalette.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflType.h"
#include "gui/ActionCollection.h"
#include "gui/MainWindow.h"
#include "gui/SearchWidget.h"

#include <QAbstractListModel>
#include <QAction>
#include <QApplication>
#include <QCoreApplication>
#include <QEvent>
#include <QFontMetrics>
#include <QFrame>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QMetaObject>
#include <QPainter>
#include <QPointer>
#include <QRegularExpression>
#include <QScopedValueRollback>
#include <QSet>
#include <QShortcut>
#include <QSignalBlocker>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QTextLayout>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <functional>
#include <optional>

namespace Qafl::Shortcuts
{
    namespace
    {
        constexpr int CardWidth = 640;
        constexpr int RowHorizontalInset = 10;
        constexpr int RowInnerPadding = 12;
        constexpr int KeycapHorizontalPadding = 6;
        constexpr int KeycapMinWidth = 22;
        constexpr int KeycapGap = 4;
        constexpr int LabelKeycapGap = 16;
        constexpr qreal KeycapRadius = 4.0;

        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::Shortcuts)
        };

        enum class RowKind
        {
            Heading,
            Shortcut,
        };

        struct KeycapRun
        {
            QString text;
            bool mono = false;
        };

        QList<KeycapRun> splitKeycapRuns(const QString& token)
        {
            QList<KeycapRun> runs;
            for (const QChar ch : token) {
                const bool isDigit = ch.isDigit();
                if (runs.isEmpty() || runs.last().mono != isDigit) {
                    runs.append({QString(ch), isDigit});
                } else {
                    runs.last().text.append(ch);
                }
            }
            return runs;
        }

        int keycapTextWidth(const QString& token, const QFont& uiFont, const QFont& monoFont)
        {
            const QFontMetrics uiFm(uiFont);
            const QFontMetrics monoFm(monoFont);
            int width = 0;
            for (const auto& run : splitKeycapRuns(token)) {
                width += (run.mono ? monoFm : uiFm).horizontalAdvance(run.text);
            }
            return width;
        }

        int keycapHeight()
        {
            const int fontHeight = qMax(QFontMetrics(Type::keycap()).height(), QFontMetrics(Type::keycapMono()).height());
            return qMax(Metrics::s(22), fontHeight + Metrics::s(6));
        }

        int rowHeight(RowKind kind)
        {
            if (kind == RowKind::Heading) {
                return qMax(Metrics::s(28), QFontMetrics(Type::captionStrong()).height() + Metrics::s(12));
            }
            return qMax(Metrics::s(34),
                        qMax(QFontMetrics(Type::body()).height() + Metrics::s(12), keycapHeight() + Metrics::s(10)));
        }

        QString fold(const QString& text)
        {
            QString result;
            result.reserve(text.size());
            for (int i = 0; i < text.size();) {
                const auto ch = text.at(i);
                const int length = ch.isHighSurrogate() && i + 1 < text.size() && text.at(i + 1).isLowSurrogate() ? 2 : 1;
                if (ch.unicode() < 128) {
                    result += ch.toLower();
                    ++i;
                    continue;
                }
                const auto folded = text.mid(i, length).normalized(QString::NormalizationForm_D).toCaseFolded();
                for (auto part : folded) {
                    const auto cat = part.category();
                    if (cat == QChar::Mark_NonSpacing || cat == QChar::Mark_SpacingCombining
                        || cat == QChar::Mark_Enclosing) {
                        continue;
                    }
                    switch (part.unicode()) {
                    case 0x0622:
                    case 0x0623:
                    case 0x0625: part = QChar(0x0627); break;
                    case 0x0629: part = QChar(0x0647); break;
                    case 0x0649: part = QChar(0x064A); break;
                    case 0x0640: continue;
                    default: break;
                    }
                    result += part;
                }
                i += length;
            }
            return result;
        }

        bool matchesQuery(const QString& foldedQuery,
                          const QString& label,
                          const QString& groupTitle,
                          const QString& nativeShortcut,
                          const QStringList& tokens)
        {
            if (foldedQuery.isEmpty()) {
                return true;
            }
            const QString haystack = fold(label) + QLatin1Char(' ') + fold(groupTitle) + QLatin1Char(' ')
                                     + fold(nativeShortcut) + QLatin1Char(' ') + fold(tokens.join(QLatin1Char(' ')));
            const auto parts = foldedQuery.split(QLatin1Char(' '), Qt::SkipEmptyParts);
            return std::all_of(parts.cbegin(), parts.cend(), [&haystack](const QString& part) {
                return haystack.contains(part);
            });
        }

        bool matchesEvent(const QKeyEvent* event, const QList<QKeySequence>& shortcuts)
        {
            const int key = event->key();
            if (key == 0 || key == Qt::Key_unknown) {
                return false;
            }
            const Qt::KeyboardModifiers mods =
                event->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier);
            const QKeySequence pressed(QKeyCombination(mods, static_cast<Qt::Key>(key)));
            return std::any_of(shortcuts.cbegin(), shortcuts.cend(), [&pressed](const QKeySequence& sequence) {
                return !sequence.isEmpty() && sequence.matches(pressed) == QKeySequence::ExactMatch;
            });
        }

        QAction* findAction(MainWindow* window, const char* name)
        {
            if (!window) {
                return nullptr;
            }
            const auto key = QLatin1String(name);
            if (auto* direct = window->findChild<QAction*>(key)) {
                return direct;
            }
            if (const auto* collection = ActionCollection::instance()) {
                for (auto* candidate : collection->actions()) {
                    if (candidate && candidate->objectName() == key) {
                        QObject* owner = candidate->parent();
                        while (owner && !qobject_cast<MainWindow*>(owner)) {
                            owner = owner->parent();
                        }
                        if (!owner || owner == window) {
                            return candidate;
                        }
                    }
                }
            }
            return nullptr;
        }

        QShortcut* findSearchShortcut(MainWindow* window)
        {
            if (!window) {
                return nullptr;
            }
            const QKeySequence findKey(QKeySequence::Find);
            if (findKey.isEmpty()) {
                return nullptr;
            }
            for (auto* candidate : window->findChildren<QShortcut*>(QString{}, Qt::FindDirectChildrenOnly)) {
                if (candidate && candidate->objectName().isEmpty() && candidate->key() == findKey) {
                    return candidate;
                }
            }
            return nullptr;
        }

        // Menu text without the mnemonic ampersand or a trailing ellipsis.
        QString plainActionText(const QAction* action)
        {
            if (!action) {
                return {};
            }
            QString text = action->iconText().isEmpty() ? action->text() : action->text();
            text.remove(QRegularExpression(QStringLiteral("&(?!&)")));
            text.replace(QStringLiteral("&&"), QStringLiteral("&"));
            text = text.trimmed();
            while (text.endsWith(QStringLiteral("...")) || text.endsWith(QChar(0x2026))) {
                text.chop(text.endsWith(QChar(0x2026)) ? 1 : 3);
                text = text.trimmed();
            }
            return text;
        }

        QKeySequence liveActionShortcut(const QAction* action)
        {
            if (!action) {
                return {};
            }
            const auto primary = action->shortcut();
            if (!primary.isEmpty()) {
                return primary;
            }
            for (const auto& seq : action->shortcuts()) {
                if (!seq.isEmpty()) {
                    return seq;
                }
            }
            return {};
        }

        struct Row
        {
            RowKind kind = RowKind::Shortcut;
            QString id;
            QString label;
            QString nativeShortcut;
            QStringList tokens;
            bool enabled = true;
            QPointer<QAction> action;
            std::function<void()> trigger;
        };

        class Model final : public QAbstractListModel
        {
        public:
            explicit Model(QObject* parent)
                : QAbstractListModel(parent)
            {
            }

            int rowCount(const QModelIndex& parent = {}) const override
            {
                return parent.isValid() ? 0 : static_cast<int>(m_rows.size());
            }

            Qt::ItemFlags flags(const QModelIndex& index) const override
            {
                if (!index.isValid()) {
                    return Qt::NoItemFlags;
                }
                return m_rows.at(index.row()).kind == RowKind::Heading ? Qt::ItemIsEnabled
                                                                       : (Qt::ItemIsEnabled | Qt::ItemIsSelectable);
            }

            QVariant data(const QModelIndex& index, int role) const override
            {
                if (!index.isValid()) {
                    return {};
                }
                const auto& item = m_rows.at(index.row());
                switch (role) {
                case Qt::DisplayRole: return item.label;
                case Qt::AccessibleTextRole:
                    return item.kind == RowKind::Shortcut && !item.nativeShortcut.isEmpty()
                               ? Text::tr("%1, %2").arg(item.label, item.nativeShortcut)
                               : item.label;
                case KindRole: return static_cast<int>(item.kind);
                case TokensRole: return item.tokens;
                case ShortcutTextRole: return item.nativeShortcut;
                case ActionEnabledRole: return item.enabled;
                case ActionIdRole: return item.id;
                default: return {};
                }
            }

            const Row& row(const QModelIndex& index) const
            {
                return m_rows.at(index.row());
            }

            void replace(QList<Row> rows)
            {
                beginResetModel();
                m_rows = std::move(rows);
                endResetModel();
            }

        private:
            QList<Row> m_rows;
        };

        class Delegate final : public QStyledItemDelegate
        {
        public:
            using QStyledItemDelegate::QStyledItemDelegate;

            QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex& index) const override
            {
                const auto kind = static_cast<RowKind>(index.data(KindRole).toInt());
                return {0, rowHeight(kind)};
            }

            void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
            {
                painter->save();
                painter->setClipRect(option.rect);
                painter->setRenderHint(QPainter::Antialiasing);

                const auto colors = current();
                const auto kind = static_cast<RowKind>(index.data(KindRole).toInt());
                const auto label = index.data(Qt::DisplayRole).toString();

                if (kind == RowKind::Heading) {
                    const QRect logical = option.rect.adjusted(RowHorizontalInset + RowInnerPadding,
                                                               Metrics::s(6),
                                                               -(RowHorizontalInset + RowInnerPadding),
                                                               0);
                    drawText(painter, QStyle::visualRect(option.direction, option.rect, logical), label,
                             Type::captionStrong(), QColor(colors.textSecondary), option.direction);
                    painter->restore();
                    return;
                }

                const bool selected = option.state.testFlag(QStyle::State_Selected);
                const bool hovered = !selected && option.state.testFlag(QStyle::State_MouseOver);
                const bool enabled = index.data(ActionEnabledRole).toBool();

                const QRect pillRect = option.rect.adjusted(RowHorizontalInset, 1, -RowHorizontalInset, -1);
                if (selected) {
                    painter->setBrush(QColor(enabled ? colors.accentSubtle : colors.bgControlHover));
                    painter->setPen(QPen(QColor(enabled ? colors.accent : colors.borderStrong), 1.0));
                    painter->drawRoundedRect(
                        QRectF(pillRect).adjusted(0.5, 0.5, -0.5, -0.5), Metrics::sf(7.0), Metrics::sf(7.0));
                } else if (hovered) {
                    painter->setPen(Qt::NoPen);
                    painter->setBrush(QColor(colors.bgControlHover));
                    painter->drawRoundedRect(pillRect, Metrics::sf(7.0), Metrics::sf(7.0));
                }

                const auto tokens = index.data(TokensRole).toStringList();
                const auto geometry = computeRowGeometry(pillRect, option.direction, tokens);

                const QColor labelColor(enabled ? (selected ? colors.accentSubtleText : colors.textPrimary)
                                                : colors.textDisabled);
                drawText(painter, geometry.labelRect, label, selected && enabled ? Type::bodyStrong() : Type::body(),
                         labelColor, option.direction);

                const QFont keyFont = Type::keycap();
                const QFont monoFont = Type::keycapMono();
                const QColor capFill(enabled ? (selected ? colors.bgElevated : colors.bgControl) : colors.bgSurfaceAlt);
                const QColor capBorder(enabled ? colors.borderStrong : colors.borderSubtle);
                const QColor capText(enabled ? colors.textPrimary : colors.textDisabled);

                painter->setLayoutDirection(Qt::LeftToRight);
                for (qsizetype i = 0; i < tokens.size() && i < geometry.keycapRects.size(); ++i) {
                    const QRect& capRect = geometry.keycapRects.at(i);
                    painter->setBrush(capFill);
                    painter->setPen(QPen(capBorder, 1.0));
                    painter->drawRoundedRect(
                        QRectF(capRect).adjusted(0.5, 0.5, -0.5, -0.5), KeycapRadius, KeycapRadius);

                    const auto runs = splitKeycapRuns(tokens.at(i));
                    const int textW = keycapTextWidth(tokens.at(i), keyFont, monoFont);
                    int x = capRect.left() + (capRect.width() - textW) / 2;
                    painter->setPen(capText);
                    for (const auto& run : runs) {
                        const QFont& runFont = run.mono ? monoFont : keyFont;
                        const int runW = QFontMetrics(runFont).horizontalAdvance(run.text);
                        painter->setFont(runFont);
                        painter->drawText(QRect(x, capRect.top(), runW + 1, capRect.height()),
                                          Qt::AlignLeft | Qt::AlignVCenter | Qt::TextForceLeftToRight,
                                          run.text);
                        x += runW;
                    }
                }

                painter->restore();
            }

        private:
            static void drawText(QPainter* painter,
                                 const QRect& rect,
                                 const QString& text,
                                 const QFont& font,
                                 const QColor& color,
                                 Qt::LayoutDirection direction)
            {
                if (rect.width() <= 0 || text.isEmpty()) {
                    return;
                }
                const QString visible = QFontMetrics(font).elidedText(text, Qt::ElideRight, rect.width());
                QTextLayout layout(visible, font);
                QTextOption textOption;
                textOption.setTextDirection(direction);
                textOption.setAlignment(direction == Qt::RightToLeft ? Qt::AlignRight : Qt::AlignLeft);
                layout.setTextOption(textOption);
                layout.beginLayout();
                auto line = layout.createLine();
                if (line.isValid()) {
                    line.setLineWidth(rect.width());
                    painter->setPen(color);
                    line.draw(painter, QPointF(rect.left(), rect.top() + (rect.height() - line.height()) / 2.0));
                }
                layout.endLayout();
            }
        };

        class Overlay final : public QWidget
        {
        public:
            explicit Overlay(MainWindow* window, QAction* selfAction)
                : QWidget(window, Qt::Tool | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint)
                , m_window(window)
                , m_selfAction(selfAction)
                , m_searchShortcut(findSearchShortcut(window))
                , m_card(new QFrame(this))
                , m_title(new QLabel(m_card))
                , m_search(new QLineEdit(m_card))
                , m_list(new QListView(m_card))
                , m_empty(new QLabel(m_card))
                , m_footer(new QLabel(m_card))
                , m_model(new Model(this))
            {
                setObjectName(QStringLiteral("qaflShortcutsOverlay"));
                setAttribute(Qt::WA_TranslucentBackground);
                setFocusPolicy(Qt::StrongFocus);

                m_card->setObjectName(QStringLiteral("qaflShortcutsCard"));
                m_title->setObjectName(QStringLiteral("qaflShortcutsTitle"));
                m_search->setObjectName(QStringLiteral("qaflShortcutsSearch"));
                m_list->setObjectName(QStringLiteral("qaflShortcutsList"));
                m_empty->setObjectName(QStringLiteral("qaflShortcutsEmpty"));
                m_footer->setObjectName(QStringLiteral("qaflShortcutsFooter"));

                m_title->setTextFormat(Qt::PlainText);
                Type::apply(m_title, Type::title);

                m_search->setMinimumHeight(Metrics::s(34));
                m_search->setClearButtonEnabled(true);
                Type::apply(m_search, Type::body);

                m_list->setFocusPolicy(Qt::NoFocus);
                m_list->setFrameShape(QFrame::NoFrame);
                m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
                m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
                m_list->setMouseTracking(true);
                m_list->viewport()->setAutoFillBackground(false);
                m_list->setModel(m_model);
                m_list->setItemDelegate(new Delegate(m_list));

                m_empty->setTextFormat(Qt::PlainText);
                m_empty->setAlignment(Qt::AlignCenter);
                Type::apply(m_empty, Type::body);
                m_empty->hide();

                m_footer->setTextFormat(Qt::PlainText);
                m_footer->setWordWrap(true);
                Type::apply(m_footer, Type::caption);

                auto* headerLayout = new QVBoxLayout();
                headerLayout->setContentsMargins(Metrics::s(Metrics::Space4),
                                                 Metrics::s(Metrics::Space4),
                                                 Metrics::s(Metrics::Space4),
                                                 Metrics::s(Metrics::Space2));
                headerLayout->setSpacing(Metrics::s(10));
                headerLayout->addWidget(m_title);
                headerLayout->addWidget(m_search);

                auto* cardLayout = new QVBoxLayout(m_card);
                cardLayout->setContentsMargins(1, 0, 1, Metrics::s(6));
                cardLayout->setSpacing(0);
                cardLayout->addLayout(headerLayout);
                cardLayout->addWidget(m_list, 1);
                cardLayout->addWidget(m_empty);
                cardLayout->addWidget(m_footer);

                hide();

                connect(m_search, &QLineEdit::textChanged, this, [this] {
                    if (isVisible()) {
                        rebuildRows(true);
                        updateGeometryForWindow(false);
                    }
                });
                connect(m_list, &QListView::clicked, this, &Overlay::activateIndex);

                retranslate();
            }

            ~Overlay() override
            {
                if (qApp) {
                    qApp->removeEventFilter(this);
                }
                disconnectWatchedActions();
            }

            void toggle()
            {
                if (!isActive() || !m_window || QApplication::activeModalWidget()) {
                    return;
                }
                if (isVisible()) {
                    dismiss(true);
                } else {
                    open();
                }
            }

            void open()
            {
                if (!isActive() || !m_window || QApplication::activeModalWidget()) {
                    return;
                }
                if (isVisible()) {
                    rebuildRows(false);
                    updateGeometryForWindow(true);
                    m_search->setFocus(Qt::PopupFocusReason);
                    return;
                }

                QaflCommandPalette::dismissFor(m_window);

                auto* focused = QApplication::focusWidget();
                if (focused && focused->window() == m_window && focused != this && !isAncestorOf(focused)) {
                    m_previousFocus = focused;
                } else {
                    m_previousFocus.clear();
                }

                setLayoutDirection(m_window->layoutDirection());
                retranslate();
                syncPalette();

                {
                    const QSignalBlocker blocker(m_search);
                    m_search->clear();
                }

                rebuildRows(true);
                updateGeometryForWindow(true);

                const QScopedValueRollback opening(m_opening, true);
                qApp->installEventFilter(this);
                show();
                raise();
                activateWindow();
                m_search->setFocus(Qt::PopupFocusReason);
            }

            void dismiss(bool restoreFocus)
            {
                if (isHidden()) {
                    return;
                }
                if (qApp) {
                    qApp->removeEventFilter(this);
                }
                disconnectWatchedActions();
                hide();

                const QPointer<QWidget> target = m_previousFocus;
                m_previousFocus.clear();

                if (m_window && m_window->isVisible() && !QApplication::activeModalWidget()) {
                    m_window->activateWindow();
                    if (restoreFocus && target && target->isVisible() && target->isEnabled()
                        && target->window() == m_window) {
                        target->setFocus(Qt::PopupFocusReason);
                    }
                }
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                QPainter painter(this);
                Painter::drawPopoverCard(painter, m_card->geometry());
            }

            void changeEvent(QEvent* event) override
            {
                QWidget::changeEvent(event);
                if (event->type() == QEvent::LanguageChange) {
                    retranslate();
                    if (isVisible()) {
                        rebuildRows(false);
                        updateGeometryForWindow(false);
                    }
                } else if (event->type() == QEvent::StyleChange || event->type() == QEvent::ThemeChange) {
                    if (!isActive()) {
                        dismiss(false);
                    } else {
                        syncPalette();
                        update();
                    }
                }
            }

            bool eventFilter(QObject* object, QEvent* event) override
            {
                if (!isVisible() || !m_window) {
                    return false;
                }
                const auto type = event->type();

                if (object == qApp && type == QEvent::ApplicationStateChange && !m_opening
                    && QGuiApplication::applicationState() != Qt::ApplicationActive) {
                    QTimer::singleShot(0, this, [this] {
                        if (isVisible() && !QApplication::activeWindow()
                            && QGuiApplication::applicationState() != Qt::ApplicationActive) {
                            dismiss(false);
                        }
                    });
                    return false;
                }

                if (object == m_window) {
                    switch (type) {
                    case QEvent::Move:
                    case QEvent::Resize:
                        updateGeometryForWindow(true);
                        return false;
                    case QEvent::Hide:
                    case QEvent::MouseButtonPress: // a click on the window itself is outside the overlay
                        dismiss(false);
                        return false;
                    case QEvent::StyleChange:
                        if (!isActive()) {
                            dismiss(false);
                        } else {
                            syncPalette();
                            update();
                        }
                        return false;
                    default:
                        return false;
                    }
                }

                if (object == this) {
                    if (type == QEvent::Close) {
                        dismiss(true);
                        return false;
                    }
                    if (type == QEvent::WindowDeactivate && !m_opening) {
                        auto* active = QApplication::activeWindow();
                        // Windows can briefly report no active window while the overlay takes focus.
                        if (active && active != this && active != m_window) {
                            dismiss(false);
                        }
                        return false;
                    }
                }

                if (type != QEvent::ShortcutOverride && type != QEvent::KeyPress && type != QEvent::MouseButtonPress) {
                    return false;
                }

                if (auto* widget = qobject_cast<QWidget*>(object)) {
                    if (widget == this || isAncestorOf(widget)) {
                        if (type == QEvent::ShortcutOverride) {
                            auto* keyEvent = static_cast<QKeyEvent*>(event);
                            if (isOverlayKey(keyEvent)) {
                                keyEvent->accept();
                                return true;
                            }
                            return false;
                        }
                        if (type == QEvent::KeyPress) {
                            return handleKey(static_cast<QKeyEvent*>(event));
                        }
                        return false;
                    }
                    if (type == QEvent::MouseButtonPress) {
                        dismiss(false);
                        return false;
                    }
                }
                return false;
            }

        private:
            bool isOverlayKey(const QKeyEvent* event) const
            {
                if (m_selfAction && matchesEvent(event, m_selfAction->shortcuts())) {
                    return true;
                }
                const auto mods = event->modifiers() & ~Qt::KeypadModifier;
                if (mods != Qt::NoModifier) {
                    return false;
                }
                switch (event->key()) {
                case Qt::Key_Escape:
                case Qt::Key_Up:
                case Qt::Key_Down:
                case Qt::Key_PageUp:
                case Qt::Key_PageDown:
                case Qt::Key_Home:
                case Qt::Key_End:
                case Qt::Key_Return:
                case Qt::Key_Enter:
                    return true;
                default:
                    return false;
                }
            }

            bool handleKey(QKeyEvent* event)
            {
                if (m_selfAction && !event->isAutoRepeat() && matchesEvent(event, m_selfAction->shortcuts())) {
                    dismiss(true);
                    return true;
                }
                const auto mods = event->modifiers() & ~Qt::KeypadModifier;
                if (mods != Qt::NoModifier) {
                    return false;
                }
                switch (event->key()) {
                case Qt::Key_Escape:
                    dismiss(true);
                    return true;
                case Qt::Key_Up:
                    moveSelection(-1);
                    return true;
                case Qt::Key_Down:
                    moveSelection(1);
                    return true;
                case Qt::Key_PageUp:
                case Qt::Key_PageDown: {
                    const int step = qMax(1, m_list->viewport()->height() / rowHeight(RowKind::Shortcut));
                    moveSelection(event->key() == Qt::Key_PageUp ? -step : step);
                    return true;
                }
                case Qt::Key_Home:
                    moveSelection(-m_model->rowCount() - 1);
                    return true;
                case Qt::Key_End:
                    moveSelection(m_model->rowCount() + 1);
                    return true;
                case Qt::Key_Return:
                case Qt::Key_Enter:
                    if (!event->isAutoRepeat()) {
                        activateIndex(m_list->currentIndex());
                    }
                    return true;
                default:
                    return false;
                }
            }

            void retranslate()
            {
                const QString title = Text::tr("Keyboard shortcuts");
                m_title->setText(title);
                m_title->setAccessibleName(title);
                m_search->setPlaceholderText(Text::tr("Search shortcuts"));
                m_search->setAccessibleName(Text::tr("Filter keyboard shortcuts"));
                m_list->setAccessibleName(title);
                m_empty->setText(Text::tr("No matching shortcuts."));
                m_footer->setText(Text::tr("↑↓ to move · Enter to run · Esc to close"));
            }

            void syncPalette()
            {
                auto viewportPalette = m_list->viewport()->palette();
                viewportPalette.setColor(QPalette::Base, QColor(current().bgElevated));
                m_list->viewport()->setPalette(viewportPalette);
            }

            void disconnectWatchedActions()
            {
                for (const auto& connection : m_actionConnections) {
                    disconnect(connection);
                }
                m_actionConnections.clear();
            }

            void watchAction(QAction* action)
            {
                if (!action) {
                    return;
                }
                m_actionConnections.append(connect(action, &QAction::changed, this, [this] {
                    if (isVisible()) {
                        rebuildRows(false);
                        updateGeometryForWindow(false);
                    }
                }));
            }

            void rebuildRows(bool selectFirst)
            {
                const QString previousId =
                    (!selectFirst && m_list->currentIndex().isValid()) ? m_list->currentIndex().data(ActionIdRole).toString()
                                                                       : QString{};

                disconnectWatchedActions();

                const QString query = fold(m_search->text().trimmed());
                QList<Row> rows;

                auto appendGroup = [&](const QString& groupTitle, QList<Row> groupRows) {
                    if (groupRows.isEmpty()) {
                        return;
                    }
                    Row heading;
                    heading.kind = RowKind::Heading;
                    heading.label = groupTitle;
                    rows.append(std::move(heading));
                    for (auto& item : groupRows) {
                        rows.append(std::move(item));
                    }
                };

                auto makeActionRow = [&](const QString& groupTitle, const QString& label, const char* actionName) -> std::optional<Row> {
                    auto* act = findAction(m_window, actionName);
                    if (!act) {
                        return std::nullopt;
                    }
                    watchAction(act);
                    const QKeySequence seq = liveActionShortcut(act);
                    if (seq.isEmpty()) {
                        return std::nullopt;
                    }
                    const QString nativeText = seq.toString(QKeySequence::NativeText);
                    const QStringList tokens = keycapTokens(seq);
                    if (tokens.isEmpty() || !matchesQuery(query, label, groupTitle, nativeText, tokens)) {
                        return std::nullopt;
                    }
                    Row row;
                    row.kind = RowKind::Shortcut;
                    row.id = QLatin1String(actionName);
                    row.label = label;
                    row.nativeShortcut = nativeText;
                    row.tokens = tokens;
                    row.enabled = act->isEnabled();
                    row.action = act;
                    return row;
                };

                auto makeAutoTypeRow = [&](const QString& groupTitle, const QString& label) -> std::optional<Row> {
                    auto* menuAction = findAction(m_window, "actionEntryAutoType");
                    auto* seqAction = findAction(m_window, "actionEntryAutoTypeSequence");
                    watchAction(menuAction);
                    watchAction(seqAction);
                    if (menuAction && !menuAction->isVisible()) {
                        return std::nullopt;
                    }
                    QAction* shortcutOwner = nullptr;
                    QKeySequence seq = liveActionShortcut(seqAction);
                    if (!seq.isEmpty()) {
                        shortcutOwner = seqAction;
                    } else {
                        seq = liveActionShortcut(menuAction);
                        if (!seq.isEmpty()) {
                            shortcutOwner = menuAction;
                        }
                    }
                    if (!shortcutOwner || seq.isEmpty()) {
                        return std::nullopt;
                    }
                    const QString nativeText = seq.toString(QKeySequence::NativeText);
                    const QStringList tokens = keycapTokens(seq);
                    if (tokens.isEmpty() || !matchesQuery(query, label, groupTitle, nativeText, tokens)) {
                        return std::nullopt;
                    }
                    Row row;
                    row.kind = RowKind::Shortcut;
                    row.id = shortcutOwner->objectName();
                    row.label = label;
                    row.nativeShortcut = nativeText;
                    row.tokens = tokens;
                    row.enabled = shortcutOwner->isEnabled() && (!menuAction || menuAction->isEnabled());
                    row.action = shortcutOwner;
                    return row;
                };

                auto makeShortcutRow = [&](const QString& groupTitle,
                                           const QString& id,
                                           const QString& label,
                                           QShortcut* shortcut,
                                           bool enabled,
                                           std::function<void()> trigger) -> std::optional<Row> {
                    if (!shortcut) {
                        return std::nullopt;
                    }
                    const QKeySequence seq = shortcut->key();
                    if (seq.isEmpty()) {
                        return std::nullopt;
                    }
                    const QString nativeText = seq.toString(QKeySequence::NativeText);
                    const QStringList tokens = keycapTokens(seq);
                    if (tokens.isEmpty() || !matchesQuery(query, label, groupTitle, nativeText, tokens)) {
                        return std::nullopt;
                    }
                    Row row;
                    row.kind = RowKind::Shortcut;
                    row.id = id;
                    row.label = label;
                    row.nativeShortcut = nativeText;
                    row.tokens = tokens;
                    row.enabled = enabled && shortcut->isEnabled();
                    row.trigger = std::move(trigger);
                    return row;
                };

                // Group 1: Items
                {
                    const QString group = Text::tr("Items");
                    QList<Row> groupRows;
                    auto add = [&](std::optional<Row> row) {
                        if (row.has_value()) {
                            groupRows.append(std::move(*row));
                        }
                    };
                    add(makeActionRow(group, Text::tr("New item"), "actionEntryNew"));
                    add(makeActionRow(group, Text::tr("Edit"), "actionEntryEdit"));
                    add(makeActionRow(group, Text::tr("Delete"), "actionEntryDelete"));
                    add(makeActionRow(group, Text::tr("Copy username"), "actionEntryCopyUsername"));
                    add(makeActionRow(group, Text::tr("Copy password"), "actionEntryCopyPassword"));
                    add(makeActionRow(group, Text::tr("Copy one-time code"), "actionEntryCopyTotp"));
                    add(makeActionRow(group, Text::tr("Open URL"), "actionEntryOpenUrl"));
                    add(makeAutoTypeRow(group, Text::tr("Auto-Type")));
                    appendGroup(group, std::move(groupRows));
                }

                // Group 2: Vault
                {
                    const QString group = Text::tr("Vault");
                    QList<Row> groupRows;
                    auto add = [&](std::optional<Row> row) {
                        if (row.has_value()) {
                            groupRows.append(std::move(*row));
                        }
                    };
                    add(makeActionRow(group, Text::tr("Lock"), "actionLockDatabase"));
                    if (!m_searchShortcut) {
                        m_searchShortcut = findSearchShortcut(m_window);
                    }
                    auto* searchWidget = m_window ? m_window->findChild<SearchWidget*>() : nullptr;
                    add(makeShortcutRow(group,
                                        QStringLiteral("qaflSearchShortcut"),
                                        Text::tr("Search"),
                                        m_searchShortcut,
                                        searchWidget && searchWidget->isEnabled(),
                                        [window = m_window] {
                                            if (window) {
                                                QMetaObject::invokeMethod(window, "focusSearchWidget", Qt::DirectConnection);
                                            }
                                        }));
                    auto* paletteShortcut =
                        m_window ? m_window->findChild<QShortcut*>(QStringLiteral("qaflCommandPaletteShortcut")) : nullptr;
                    add(makeShortcutRow(group,
                                        QStringLiteral("qaflCommandPaletteShortcut"),
                                        Text::tr("Command palette"),
                                        paletteShortcut,
                                        paletteShortcut && paletteShortcut->isEnabled(),
                                        [window = m_window] {
                                            if (window) {
                                                QaflCommandPalette::openFor(window);
                                            }
                                        }));
                    add(makeActionRow(group, Text::tr("Save"), "actionDatabaseSave"));
                    appendGroup(group, std::move(groupRows));
                }

                // Group 3: App
                {
                    const QString group = Text::tr("App");
                    QList<Row> groupRows;
                    auto add = [&](std::optional<Row> row) {
                        if (row.has_value()) {
                            groupRows.append(std::move(*row));
                        }
                    };
                    add(makeActionRow(group, Text::tr("Settings"), "actionSettings"));
                    add(makeActionRow(group, Text::tr("Password generator"), "actionPasswordGenerator"));
                    add(makeActionRow(group, Text::tr("Keyboard shortcuts"), "actionKeyboardShortcuts"));
                    appendGroup(group, std::move(groupRows));
                }

                // Group 4: single keys that work while the item details pane has focus
                // (PreviewCard::eventFilter in QaflLayoutPreviewCardRefresh.cpp).
                {
                    const QString group = Text::tr("Item details");
                    QList<Row> groupRows;
                    const auto addKey = [&](const QString& id, const QString& label, Qt::Key key) {
                        const QKeySequence seq(key);
                        const QString nativeText = seq.toString(QKeySequence::NativeText);
                        const QStringList tokens = keycapTokens(seq);
                        if (tokens.isEmpty() || !matchesQuery(query, label, group, nativeText, tokens)) {
                            return;
                        }
                        Row row;
                        row.kind = RowKind::Shortcut;
                        row.id = id;
                        row.label = label;
                        row.nativeShortcut = nativeText;
                        row.tokens = tokens;
                        groupRows.append(std::move(row));
                    };
                    addKey(QStringLiteral("qaflDetailCopyPassword"), Text::tr("Copy password"), Qt::Key_C);
                    addKey(QStringLiteral("qaflDetailRevealPassword"), Text::tr("Show or hide password"), Qt::Key_R);
                    addKey(QStringLiteral("qaflDetailLargeType"), Text::tr("Show password in large type"), Qt::Key_L);
                    addKey(QStringLiteral("qaflDetailEdit"), Text::tr("Edit item"), Qt::Key_E);
                    appendGroup(group, std::move(groupRows));
                }

                // Group 5: every other live shortcut, generated from what is bound so the sheet cannot drift.
                {
                    const QString group = Text::tr("More");
                    QList<Row> groupRows;
                    QSet<const QObject*> listed;
                    QSet<QString> listedKeys;
                    for (const auto& row : std::as_const(rows)) {
                        if (row.action) {
                            listed.insert(row.action.data());
                        }
                        if (!row.nativeShortcut.isEmpty() && (row.action || row.trigger)) {
                            listedKeys.insert(row.nativeShortcut);
                        }
                    }
                    const auto acceptKey = [&](const QString& label, const QKeySequence& seq) -> std::optional<Row> {
                        if (label.isEmpty() || seq.isEmpty()) {
                            return std::nullopt;
                        }
                        const QString nativeText = seq.toString(QKeySequence::NativeText);
                        const QStringList tokens = keycapTokens(seq);
                        if (tokens.isEmpty() || listedKeys.contains(nativeText)
                            || !matchesQuery(query, label, group, nativeText, tokens)) {
                            return std::nullopt;
                        }
                        Row row;
                        row.kind = RowKind::Shortcut;
                        row.label = label;
                        row.nativeShortcut = nativeText;
                        row.tokens = tokens;
                        return row;
                    };
                    if (m_window) {
                        for (auto* act : m_window->findChildren<QAction*>()) {
                            if (!act || listed.contains(act) || act->isSeparator() || act->menu()) {
                                continue;
                            }
                            const QString label = plainActionText(act);
                            auto row = acceptKey(label, liveActionShortcut(act));
                            if (!row) {
                                continue;
                            }
                            watchAction(act);
                            row->id = act->objectName().isEmpty() ? row->nativeShortcut : act->objectName();
                            row->enabled = act->isEnabled();
                            row->action = act;
                            listedKeys.insert(row->nativeShortcut);
                            groupRows.append(std::move(*row));
                        }
                        for (auto* shortcut : m_window->findChildren<QShortcut*>()) {
                            if (!shortcut || listed.contains(shortcut)) {
                                continue;
                            }
                            const QString label = shortcut->property(LabelProperty).toString();
                            auto row = acceptKey(label, shortcut->key());
                            if (!row) {
                                continue;
                            }
                            row->id = shortcut->objectName().isEmpty() ? row->nativeShortcut : shortcut->objectName();
                            row->enabled = shortcut->isEnabled();
                            row->trigger = [guard = QPointer<QShortcut>(shortcut)] {
                                if (guard && guard->isEnabled()) {
                                    emit guard->activated();
                                }
                            };
                            listedKeys.insert(row->nativeShortcut);
                            groupRows.append(std::move(*row));
                        }
                    }
                    std::stable_sort(groupRows.begin(), groupRows.end(), [](const Row& a, const Row& b) {
                        return QString::localeAwareCompare(a.label, b.label) < 0;
                    });
                    appendGroup(group, std::move(groupRows));
                }

                m_model->replace(std::move(rows));
                const bool empty = m_model->rowCount() == 0;
                m_list->setVisible(!empty);
                m_empty->setVisible(empty);

                if (!empty) {
                    QModelIndex restoreIndex;
                    if (!previousId.isEmpty()) {
                        for (int i = 0; i < m_model->rowCount(); ++i) {
                            const auto idx = m_model->index(i);
                            if (idx.data(ActionIdRole).toString() == previousId) {
                                restoreIndex = idx;
                                break;
                            }
                        }
                    }
                    if (restoreIndex.isValid()) {
                        m_list->setCurrentIndex(restoreIndex);
                    } else {
                        moveSelection(1);
                    }
                }
            }

            void moveSelection(int offset)
            {
                const int count = m_model->rowCount();
                if (count == 0) {
                    return;
                }
                const int step = offset > 0 ? 1 : -1;
                auto index = m_list->currentIndex();
                int position = index.isValid() ? index.row() : (step > 0 ? -1 : count);
                for (int remaining = qAbs(offset); remaining > 0; --remaining) {
                    do {
                        position += step;
                    } while (position >= 0 && position < count
                             && m_model->row(m_model->index(position)).kind == RowKind::Heading);
                    if (position < 0 || position >= count) {
                        break;
                    }
                    index = m_model->index(position);
                }
                if (index.isValid()) {
                    m_list->setCurrentIndex(index);
                    m_list->scrollTo(index);
                }
            }

            void activateIndex(const QModelIndex& index)
            {
                if (!index.isValid() || !isActive()) {
                    return;
                }
                const auto row = m_model->row(index);
                if (row.kind != RowKind::Shortcut || !row.enabled) {
                    return;
                }
                const bool isSelf = row.action && row.action == m_selfAction;
                dismiss(false);
                if (isSelf) {
                    return;
                }
                if (row.trigger) {
                    row.trigger();
                } else if (row.action && row.action->isEnabled()) {
                    row.action->trigger();
                }
            }

            void updateGeometryForWindow(bool recenter)
            {
                if (!m_window) {
                    return;
                }
                const int cardWidth =
                    qMin(Metrics::s(CardWidth), qMax(Metrics::s(320), m_window->width() - Metrics::s(32)));
                m_card->resize(cardWidth, m_card->height());

                int listBodyHeight = 0;
                for (int i = 0; i < m_model->rowCount(); ++i) {
                    listBodyHeight += rowHeight(m_model->row(m_model->index(i)).kind);
                }

                const int contentWidth = qMax(0, cardWidth - Metrics::s(34));
                const int searchHeight = qMax(m_search->minimumHeight(), m_search->sizeHint().height());
                const int headerHeight =
                    Metrics::s(16) + m_title->sizeHint().height() + Metrics::s(10) + searchHeight + Metrics::s(8);
                const int emptyHeight = m_empty->isHidden() ? 0 : m_empty->sizeHint().height() + Metrics::s(12);
                const int footerTextHeight =
                    m_footer->hasHeightForWidth() ? m_footer->heightForWidth(contentWidth) : m_footer->sizeHint().height();
                const int footerHeight = qMax(m_footer->sizeHint().height(), footerTextHeight) + Metrics::s(12);
                const int chrome = headerHeight + emptyHeight + footerHeight + Metrics::s(8);

                const int maxCardHeight = qMax(Metrics::s(240), m_window->height() - Metrics::s(48));
                const int listHeight =
                    m_list->isHidden() ? 0 : qMin(listBodyHeight + Metrics::s(4), qMax(0, maxCardHeight - chrome));
                m_list->setFixedHeight(listHeight);

                const int cardHeight = qMin(maxCardHeight, chrome + listHeight);
                const QPoint windowTopLeft = m_window->mapToGlobal(QPoint(0, 0));
                const int x = windowTopLeft.x() + (m_window->width() - cardWidth) / 2;
                int y = windowTopLeft.y() + (m_window->height() - cardHeight) / 2;
                if (recenter || m_anchoredTop < 0) {
                    m_anchoredTop = y;
                } else {
                    const int maxTop = windowTopLeft.y() + qMax(16, m_window->height() - cardHeight - 16);
                    y = qBound(windowTopLeft.y() + 16, m_anchoredTop, maxTop);
                }

                const QRect cardRect(QPoint(x, y), QSize(cardWidth, cardHeight));
                const QRect windowRect = cardRect.marginsAdded(Painter::popoverShadowMargins);
                m_card->setGeometry(cardRect.translated(-windowRect.topLeft()));
                setGeometry(windowRect);
                update();
            }

            QPointer<MainWindow> m_window;
            QPointer<QAction> m_selfAction;
            QPointer<QShortcut> m_searchShortcut;
            QPointer<QWidget> m_previousFocus;
            QFrame* m_card;
            QLabel* m_title;
            QLineEdit* m_search;
            QListView* m_list;
            QLabel* m_empty;
            QLabel* m_footer;
            Model* m_model;
            QList<QMetaObject::Connection> m_actionConnections;
            int m_anchoredTop = -1;
            bool m_opening = false;
        };
    } // namespace

    QStringList keycapTokensFromNativeText(const QString& nativeText)
    {
        const QString text = nativeText.trimmed();
        if (text.isEmpty()) {
            return {};
        }
        auto isMacModifier = [](QChar ch) {
            const ushort code = ch.unicode();
            return code == 0x2303 || code == 0x2325 || code == 0x21E7 || code == 0x2318;
        };

        QStringList tokens;
        const auto chords = text.split(QStringLiteral(", "), Qt::SkipEmptyParts);
        for (const auto& rawChord : chords) {
            const QString chord = rawChord.trimmed();
            if (chord.isEmpty()) {
                continue;
            }
            if (isMacModifier(chord.at(0))) {
                int pos = 0;
                while (pos < chord.size() && isMacModifier(chord.at(pos))) {
                    tokens.append(chord.mid(pos, 1));
                    ++pos;
                }
                if (pos < chord.size()) {
                    tokens.append(chord.mid(pos));
                }
                continue;
            }
            int start = 0;
            for (int i = 0; i < chord.size(); ++i) {
                if (chord.at(i) == QLatin1Char('+') && i > start && i + 1 < chord.size()) {
                    tokens.append(chord.mid(start, i - start));
                    start = i + 1;
                }
            }
            if (start < chord.size()) {
                tokens.append(chord.mid(start));
            }
        }
        return tokens;
    }

    QStringList keycapTokens(const QKeySequence& sequence)
    {
        if (sequence.isEmpty()) {
            return {};
        }
        QStringList tokens;
        for (int i = 0; i < sequence.count(); ++i) {
            const QKeySequence single(sequence[static_cast<uint>(i)]);
            tokens.append(keycapTokensFromNativeText(single.toString(QKeySequence::NativeText)));
        }
        return tokens;
    }

    RowGeometry computeRowGeometry(const QRect& rowRect, Qt::LayoutDirection direction, const QStringList& tokens)
    {
        RowGeometry result;
        const QRect inner = rowRect.adjusted(RowInnerPadding, 0, -RowInnerPadding, 0);
        const QFont keyFont = Type::keycap();
        const QFont monoFont = Type::keycapMono();
        const int capH = keycapHeight();
        const int capTop = rowRect.top() + (rowRect.height() - capH) / 2;

        QList<int> widths;
        widths.reserve(tokens.size());
        int totalKeycapsWidth = 0;
        for (const auto& token : tokens) {
            const int w = qMax(KeycapMinWidth, keycapTextWidth(token, keyFont, monoFont) + KeycapHorizontalPadding * 2);
            widths.append(w);
            totalKeycapsWidth += w;
        }
        if (tokens.size() > 1) {
            totalKeycapsWidth += KeycapGap * static_cast<int>(tokens.size() - 1);
        }

        if (totalKeycapsWidth > 0) {
            const QRect groupLogical(inner.right() - totalKeycapsWidth + 1, capTop, totalKeycapsWidth, capH);
            result.keycapsGroupRect = QStyle::visualRect(direction, inner, groupLogical);

            // Keycaps always read left-to-right inside the trailing cluster, even in RTL layouts.
            int x = result.keycapsGroupRect.left();
            for (const int w : widths) {
                result.keycapRects.append(QRect(x, capTop, w, capH));
                x += w + KeycapGap;
            }

            const int labelWidth = qMax(0, inner.width() - totalKeycapsWidth - LabelKeycapGap);
            const QRect labelLogical(inner.left(), rowRect.top(), labelWidth, rowRect.height());
            result.labelRect = QStyle::visualRect(direction, inner, labelLogical);
        } else {
            result.labelRect = QStyle::visualRect(direction, inner, QRect(inner.left(), rowRect.top(), inner.width(), rowRect.height()));
        }
        return result;
    }

    void describe(QObject* shortcut, const QString& label)
    {
        if (shortcut) {
            shortcut->setProperty(LabelProperty, label);
        }
    }

    void install(MainWindow* window)
    {
        if (!window || !isActive()
            || window->findChild<QWidget*>(QStringLiteral("qaflShortcutsOverlay"), Qt::FindDirectChildrenOnly)) {
            return;
        }
        auto* action = findAction(window, "actionKeyboardShortcuts");
        if (!action) {
            return;
        }

        if (auto* help = window->findChild<QMenu*>(QStringLiteral("menuHelp")); help && help->actions().contains(action)) {
            auto* guide = new QAction(action->icon(), action->text(), help);
            guide->setObjectName(QStringLiteral("actionKeyboardShortcutsGuide"));
            guide->setToolTip(action->toolTip());
            guide->setVisible(action->isVisible());
            help->insertAction(action, guide);
            help->removeAction(action);
            QObject::connect(guide, SIGNAL(triggered()), window, SLOT(openKeyboardShortcuts()));
        }

        action->setText(Text::tr("Keyboard shortcuts"));
        action->setToolTip(action->text());
        action->setVisible(true);
        action->setEnabled(true);
        if (!window->actions().contains(action)) {
            window->addAction(action);
        }
        QObject::disconnect(action, SIGNAL(triggered()), window, SLOT(openKeyboardShortcuts()));

        auto* overlay = new Overlay(window, action);
        QObject::connect(action, &QAction::triggered, overlay, &Overlay::toggle);
    }
} // namespace Qafl::Shortcuts
