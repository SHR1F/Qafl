/*
 *  Copyright (C) 2026 Qafl contributors
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 2 or (at your option)
 *  version 3 of the License.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "QaflFieldRow.h"

#include "gui/Clipboard.h"
#include "gui/Icons.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflRows.h"
#include "gui/styles/qafl/QaflType.h"

#include <QAbstractSlider>
#include <QAccessibleWidget>
#include <QApplication>
#include <QChildEvent>
#include <QCoreApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QStyle>
#include <QTextBoundaryFinder>
#include <QVBoxLayout>
#include <QtMath>

#include <chrono>
#include <utility>

namespace Qafl
{
    namespace
    {
        using namespace std::chrono_literals;

        constexpr auto CopiedShown = 1400ms;
        constexpr int WordHeight = 28;
        constexpr int IconOnlySide = 24;
        constexpr int WordIcon = 16;
        constexpr int WordGap = 6;
        constexpr int WordPadding = 4;

        // Screen readers hear a field as what it is: a button that copies.
        class FieldRowAccessible final : public QAccessibleWidget
        {
        public:
            explicit FieldRowAccessible(FieldRow* row)
                : QAccessibleWidget(row, QAccessible::Button)
            {
            }

            QString text(QAccessible::Text kind) const override
            {
                if (kind == QAccessible::Description && row()->copyButton()) {
                    return row()->copyButton()->accessibleName();
                }
                return QAccessibleWidget::text(kind);
            }

            QStringList actionNames() const override
            {
                return {pressAction(), setFocusAction()};
            }

            void doAction(const QString& name) override
            {
                if (name == pressAction()) {
                    row()->copy();
                } else {
                    QAccessibleWidget::doAction(name);
                }
            }

        private:
            FieldRow* row() const
            {
                return static_cast<FieldRow*>(widget());
            }
        };

        QAccessibleInterface* accessibleFieldRow(const QString&, QObject* object)
        {
            auto* row = qobject_cast<FieldRow*>(object);
            return row ? new FieldRowAccessible(row) : nullptr;
        }

        QString selectionOf(const QObject* widget)
        {
            if (const auto* label = qobject_cast<const QLabel*>(widget)) {
                return label->selectedText();
            }
            if (const auto* edit = qobject_cast<const QLineEdit*>(widget)) {
                return edit->selectedText();
            }
            if (const auto* text = qobject_cast<const ValueText*>(widget)) {
                return text->selectedText();
            }
            return {};
        }

        void setWindowText(QWidget* widget, QRgb color)
        {
            auto palette = widget->palette();
            palette.setColor(QPalette::All, QPalette::WindowText, QColor(color));
            widget->setPalette(palette);
        }
    } // namespace

    CopyWord::CopyWord(QWidget* parent)
        : QToolButton(parent)
    {
        setAutoRaise(true);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::TabFocus);
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        Type::apply(this, Type::controlLabelRegular);
        m_back.setSingleShot(true);
        m_back.setInterval(CopiedShown);
        connect(&m_back, &QTimer::timeout, this, &CopyWord::reset);
    }

    void CopyWord::reset()
    {
        m_back.stop();
        if (m_copied) {
            m_copied = false;
            update();
            emit copiedChanged(false);
        }
    }

    QString CopyWord::word(bool copied) const
    {
        return copied ? QCoreApplication::translate("EntryPreviewWidget", "Copied")
                      : QCoreApplication::translate("EntryPreviewWidget", "Copy");
    }

    void CopyWord::showCopied()
    {
        m_copied = true;
        m_back.start();
        update();
        emit copiedChanged(true);
    }

    bool CopyWord::isCopied() const
    {
        return m_copied;
    }

    void CopyWord::setIconOnly(bool iconOnly)
    {
        if (m_iconOnly != iconOnly) {
            m_iconOnly = iconOnly;
            updateGeometry();
            update();
        }
    }

    QSize CopyWord::sizeHint() const
    {
        const int height = Metrics::s(WordHeight);
        if (m_iconOnly) {
            return Metrics::size(IconOnlySide, IconOnlySide);
        }
        const auto metrics = fontMetrics();
        const int words = qMax(metrics.horizontalAdvance(word(false)), metrics.horizontalAdvance(word(true)));
        return {words + Metrics::s(WordIcon) + Metrics::s(WordGap) + 2 * Metrics::s(WordPadding), height};
    }

    QSize CopyWord::minimumSizeHint() const
    {
        return sizeHint();
    }

    void CopyWord::changeEvent(QEvent* event)
    {
        QToolButton::changeEvent(event);
        if (event->type() == QEvent::LanguageChange || event->type() == QEvent::FontChange) {
            updateGeometry();
            update();
        }
    }

    void CopyWord::paintEvent(QPaintEvent* event)
    {
        if (!isActive()) {
            QToolButton::paintEvent(event);
            return;
        }
        const auto colors = current();
        const QColor ink(!isEnabled()   ? colors.textDisabled
                         : m_copied    ? colors.accentSubtleText
                         : m_iconOnly ? colors.textSecondary
                                      : colors.accent);
        const int side = Metrics::s(WordIcon);
        const auto icon =
            icons()->icon(m_copied ? QStringLiteral("dialog-ok") : QStringLiteral("attributes-copy"), true, ink);
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        if (m_iconOnly) {
            if (underMouse() && isEnabled()) {
                painter.setPen(Qt::NoPen);
                painter.setBrush(QColor(colors.bgControlHover));
                painter.drawRoundedRect(rect(), Metrics::sf(Metrics::RadiusControl), Metrics::sf(Metrics::RadiusControl));
            }
            icon.paint(&painter, QRect((width() - side) / 2, (height() - side) / 2, side, side));
        } else {
            // The words stand at the end, so the tick takes the icon's place without anything moving.
            const auto text = word(m_copied);
            const int words = fontMetrics().horizontalAdvance(text);
            const int start = width() - Metrics::s(WordPadding) - words - Metrics::s(WordGap) - side;
            const auto visual = [this](const QRect& logical) {
                return QStyle::visualRect(layoutDirection(), rect(), logical);
            };
            icon.paint(&painter, visual({start, (height() - side) / 2, side, side}));
            painter.setFont(font());
            painter.setPen(ink);
            painter.drawText(visual({start + side + Metrics::s(WordGap), 0, words + 1, height()}),
                             Qt::AlignVCenter | Qt::AlignHCenter | Qt::TextSingleLine | Qt::TextDontClip,
                             text);
        }
        if (Painter::shouldDrawFocusRing(this)) {
            Painter::drawFocusRing(painter, QRectF(rect()), Metrics::sf(Metrics::RadiusControl));
        }
    }

    FieldRow::FieldRow(QWidget* parent)
        : QWidget(parent)
    {
        static const bool installed = [] {
            QAccessible::installFactory(accessibleFieldRow);
            return true;
        }();
        Q_UNUSED(installed);
        setAttribute(Qt::WA_Hover, true);
        // Pressing a row copies and leaves the keyboard where it was, so the arrow keys keep walking the item list.
        setFocusPolicy(Qt::TabFocus);
        setCursor(Qt::PointingHandCursor);
        setMinimumHeight(Metrics::detailFieldMinHeight());
        // Keys and presses are watched on the row and what is in it only, never in the whole application.
        connect(qApp, &QApplication::focusChanged, this, [this] { syncCopyVisibility(); });
    }

    void FieldRow::setCopyButton(QToolButton* button)
    {
        m_copyButton = button;
        if (!button) {
            return;
        }
        button->setFocusPolicy(Qt::NoFocus);
        auto policy = button->sizePolicy();
        policy.setRetainSizeWhenHidden(true);
        button->setSizePolicy(policy);
        button->setVisible(false);
        if (auto* word = qobject_cast<CopyWord*>(button)) {
            connect(word, &CopyWord::copiedChanged, this, [this] {
                syncCopyVisibility();
                update();
            });
        }
    }

    QToolButton* FieldRow::copyButton() const
    {
        return m_copyButton;
    }

    void FieldRow::setCopyOnClick(bool enabled)
    {
        m_copyOnClick = enabled;
    }

    bool FieldRow::canCopy() const
    {
        const auto hasValue = m_copyButton ? m_copyButton->property("qaflCopyHasValue") : QVariant();
        return m_copyButton && m_copyButton->isEnabled() && (!hasValue.isValid() || hasValue.toBool());
    }

    bool FieldRow::copy()
    {
        if (!canCopy()) {
            return false;
        }
        m_copyButton->click();
        return true;
    }

    void FieldRow::syncCopyVisibility()
    {
        if (!m_copyButton) {
            return;
        }
        const auto* focused = QApplication::focusWidget();
        const auto* word = qobject_cast<CopyWord*>(m_copyButton.data());
        const bool reveal = m_hovered || hasFocus() || (focused && isAncestorOf(focused)) || (word && word->isCopied());
        const bool want = reveal && canCopy();
        if (m_copyButton->isHidden() == want) {
            m_copyButton->setVisible(want);
        }
    }

    QString FieldRow::selectedText() const
    {
        for (const auto* label : findChildren<QLabel*>()) {
            if (label->hasSelectedText()) {
                return label->selectedText();
            }
        }
        for (const auto* text : findChildren<ValueText*>()) {
            if (const auto selected = text->selectedText(); !selected.isEmpty()) {
                return selected;
            }
        }
        return {};
    }

    void FieldRow::watch(QWidget* part)
    {
        part->removeEventFilter(this);
        part->installEventFilter(this);
        for (auto* inner : part->findChildren<QWidget*>()) {
            inner->removeEventFilter(this);
            inner->installEventFilter(this);
        }
    }

    void FieldRow::unwatch(QObject* part)
    {
        part->removeEventFilter(this);
        for (auto* inner : part->findChildren<QObject*>()) {
            inner->removeEventFilter(this);
        }
    }

    bool FieldRow::handleKey(QKeyEvent* event)
    {
        const bool press = event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter
                           || (event->key() == Qt::Key_Space && hasFocus());
        const bool shortcut = event->matches(QKeySequence::Copy);
        if ((!press && !shortcut) || event->isAutoRepeat()) {
            return false;
        }
        const auto selected = selectedText();
        if (shortcut && !selected.isEmpty()) {
            Clipboard::instance()->setText(selected);
        } else if (!copy()) {
            return false;
        }
        event->accept();
        return true;
    }

    bool FieldRow::eventFilter(QObject* watched, QEvent* event)
    {
        switch (event->type()) {
        case QEvent::KeyPress:
            // A button or a link inside the row keeps its own Enter, and a line keeps copying what is selected in it.
            if (!qobject_cast<QAbstractButton*>(watched) && !watched->property("qaflOwnsClicks").toBool()
                && selectionOf(watched).isEmpty() && handleKey(static_cast<QKeyEvent*>(event))) {
                return true;
            }
            break;
        case QEvent::MouseButtonPress: {
            const auto* mouse = static_cast<QMouseEvent*>(event);
            const bool own = qobject_cast<QAbstractButton*>(watched) || qobject_cast<QAbstractSlider*>(watched)
                             || watched->property("qaflOwnsClicks").toBool();
            m_pressed = mouse->button() == Qt::LeftButton && !own;
            m_pressPosition = mouse->globalPosition().toPoint();
            break;
        }
        case QEvent::MouseButtonRelease: {
            const auto* mouse = static_cast<QMouseEvent*>(event);
            if (mouse->button() == Qt::LeftButton) {
                if (selectionOf(watched).isEmpty()) {
                    release(mouse->globalPosition().toPoint());
                } else if (qobject_cast<ValueText*>(watched)) {
                    setFocus(Qt::MouseFocusReason); // Ctrl+C belongs to what was just selected here
                }
            }
            m_pressed = false;
            break;
        }
        default:
            break;
        }
        return QWidget::eventFilter(watched, event);
    }

    bool FieldRow::event(QEvent* event)
    {
        switch (event->type()) {
        case QEvent::ChildAdded:
            if (auto* child = qobject_cast<QWidget*>(static_cast<QChildEvent*>(event)->child())) {
                watch(child);
            }
            break;
        case QEvent::ChildPolished:
            // By now a part that was still being built has its own parts, like a scroll area its page.
            if (auto* child = qobject_cast<QWidget*>(static_cast<QChildEvent*>(event)->child())) {
                watch(child);
            }
            break;
        case QEvent::ChildRemoved:
            unwatch(static_cast<QChildEvent*>(event)->child());
            break;
        case QEvent::HoverEnter:
        case QEvent::HoverLeave:
            m_hovered = event->type() == QEvent::HoverEnter;
            syncCopyVisibility();
            update();
            break;
        default:
            break;
        }
        return QWidget::event(event);
    }

    void FieldRow::focusInEvent(QFocusEvent* event)
    {
        QWidget::focusInEvent(event);
        syncCopyVisibility();
        update();
    }

    void FieldRow::focusOutEvent(QFocusEvent* event)
    {
        QWidget::focusOutEvent(event);
        syncCopyVisibility();
        update();
    }

    void FieldRow::keyPressEvent(QKeyEvent* event)
    {
        if (!handleKey(event)) {
            QWidget::keyPressEvent(event);
        }
    }

    void FieldRow::mousePressEvent(QMouseEvent* event)
    {
        if (event->button() == Qt::LeftButton) {
            m_pressPosition = event->globalPosition().toPoint();
            m_pressed = true;
            event->accept();
            return;
        }
        QWidget::mousePressEvent(event);
    }

    void FieldRow::mouseReleaseEvent(QMouseEvent* event)
    {
        if (event->button() == Qt::LeftButton) {
            release(event->globalPosition().toPoint());
            m_pressed = false;
            event->accept();
            return;
        }
        QWidget::mouseReleaseEvent(event);
    }

    void FieldRow::release(QPoint globalPosition)
    {
        // A press that went somewhere was selecting text, not asking for a copy.
        const bool still = (globalPosition - m_pressPosition).manhattanLength() <= 4;
        if (m_pressed && still && m_copyOnClick && rect().contains(mapFromGlobal(globalPosition))) {
            m_pressed = false;
            copy();
        }
    }

    void FieldRow::paintEvent(QPaintEvent* event)
    {
        QWidget::paintEvent(event);
        if (!isActive()) {
            return;
        }
        const auto colors = current();
        const auto* word = qobject_cast<CopyWord*>(m_copyButton.data());
        const auto* group = parentWidget();
        const bool first = !group || y() <= 0;
        const bool last = !group || geometry().bottom() >= group->height() - 1;
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const bool copied = word && word->isCopied();
        if (copied || (m_hovered && isEnabled() && canCopy())) {
            painter.setPen(isHighContrast() ? QPen(QColor(colors.accent), 1.0) : QPen(Qt::NoPen));
            painter.setBrush(QColor(copied ? colors.accentSubtle : colors.bgControl));
            painter.drawPath(RowGroup::segment(QRectF(rect()), first, last));
        }
        if (Painter::shouldDrawFocusRing(this)) {
            const qreal ring = focusRingWidth();
            const qreal inset = ring / 2.0 + 1.0;
            painter.setPen(QPen(QColor(colors.accent), ring));
            painter.setBrush(Qt::NoBrush);
            painter.drawPath(RowGroup::segment(QRectF(rect()).adjusted(inset, inset, -inset, -inset), first, last));
        }
    }

    ValueText::ValueText(QWidget* parent)
        : QWidget(parent)
    {
        QSizePolicy policy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        policy.setHeightForWidth(true);
        setSizePolicy(policy);
        installThemeRefresh(this, [this] {
            updateGeometry();
            update();
        });
    }

    void ValueText::setValue(const QString& text, bool leftToRight, bool colored)
    {
        m_text = text;
        m_leftToRight = leftToRight;
        m_colored = colored;
        clearSelection();
        updateGeometry();
        update();
    }

    void ValueText::setMasked(bool masked, int dots)
    {
        m_masked = masked;
        m_dots = dots;
        clearSelection();
        updateGeometry();
        update();
    }

    void ValueText::setMono(bool mono)
    {
        m_mono = mono;
        updateGeometry();
        update();
    }

    void ValueText::setCrossedOut(bool crossedOut)
    {
        m_crossedOut = crossedOut;
        update();
    }

    QString ValueText::text() const
    {
        return m_text;
    }

    bool ValueText::isMasked() const
    {
        return m_masked;
    }

    void ValueText::wipe()
    {
        m_text.fill(QChar());
        m_text.clear();
        clearSelection();
        update();
    }

    void ValueText::clearSelection()
    {
        m_anchor = m_cursor = -1;
    }

    QString ValueText::selectedText() const
    {
        return m_masked || m_anchor < 0 || m_anchor == m_cursor
                   ? QString()
                   : m_text.mid(qMin(m_anchor, m_cursor), qAbs(m_anchor - m_cursor));
    }

    QFont ValueText::valueFont() const
    {
        auto font = m_mono ? Type::fieldValueMono() : Type::fieldValue();
        font.setStrikeOut(m_crossedOut);
        return font;
    }

    qreal ValueText::layOut(QTextLayout& layout, qreal width) const
    {
        QTextOption option;
        option.setTextDirection(m_leftToRight ? Qt::LeftToRight : m_text.isRightToLeft() ? Qt::RightToLeft : Qt::LeftToRight);
        option.setAlignment(Qt::AlignAbsolute | (isRightToLeft() ? Qt::AlignRight : Qt::AlignLeft));
        option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        layout.setTextOption(option);
        layout.setCacheEnabled(true);
        const qreal spacing = QFontMetricsF(layout.font()).lineSpacing();
        layout.beginLayout();
        qreal y = 0;
        for (auto line = layout.createLine(); line.isValid(); line = layout.createLine()) {
            line.setLineWidth(qMax<qreal>(1.0, width));
            line.setPosition({0, y});
            y += spacing;
        }
        layout.endLayout();
        return qMax(y, spacing);
    }

    bool ValueText::hasHeightForWidth() const
    {
        return true;
    }

    int ValueText::heightForWidth(int width) const
    {
        const auto font = valueFont();
        if (m_masked || m_text.isEmpty()) {
            return qCeil(QFontMetricsF(font).lineSpacing());
        }
        auto shown = m_text;
        shown.replace(QLatin1Char('\n'), QChar::LineSeparator);
        QTextLayout layout(shown, font);
        return qCeil(layOut(layout, width));
    }

    QSize ValueText::sizeHint() const
    {
        const int width = qMax(this->width(), Metrics::s(120));
        return {width, heightForWidth(width)};
    }

    QSize ValueText::minimumSizeHint() const
    {
        return {Metrics::s(48), qCeil(QFontMetricsF(valueFont()).lineSpacing())};
    }

    void ValueText::changeEvent(QEvent* event)
    {
        QWidget::changeEvent(event);
        if (event->type() == QEvent::LayoutDirectionChange || event->type() == QEvent::FontChange) {
            updateGeometry();
            update();
        }
    }

    int ValueText::positionAt(const QPointF& point) const
    {
        auto shown = m_text;
        shown.replace(QLatin1Char('\n'), QChar::LineSeparator);
        QTextLayout layout(shown, valueFont());
        layOut(layout, width());
        for (int i = 0; i < layout.lineCount(); ++i) {
            const auto line = layout.lineAt(i);
            if (point.y() < line.y() + line.height() || i == layout.lineCount() - 1) {
                return line.xToCursor(point.x());
            }
        }
        return 0;
    }

    void ValueText::mousePressEvent(QMouseEvent* event)
    {
        clearSelection();
        if (event->button() == Qt::LeftButton && !m_masked && !m_text.isEmpty()) {
            m_anchor = m_cursor = positionAt(event->position());
        }
        update();
        event->ignore(); // the row wants it too
    }

    void ValueText::mouseMoveEvent(QMouseEvent* event)
    {
        if (event->buttons().testFlag(Qt::LeftButton) && m_anchor >= 0) {
            m_cursor = positionAt(event->position());
            update();
            event->accept();
            return;
        }
        QWidget::mouseMoveEvent(event);
    }

    void ValueText::mouseDoubleClickEvent(QMouseEvent* event)
    {
        if (event->button() != Qt::LeftButton || m_masked || m_text.isEmpty()) {
            QWidget::mouseDoubleClickEvent(event);
            return;
        }
        QTextBoundaryFinder words(QTextBoundaryFinder::Word, m_text);
        const int at = positionAt(event->position());
        words.setPosition(at);
        m_anchor = words.isAtBoundary() ? at : qMax<int>(0, words.toPreviousBoundary());
        const auto end = words.toNextBoundary();
        m_cursor = end < 0 ? m_text.size() : end;
        update();
        event->accept();
    }

    void ValueText::paintEvent(QPaintEvent*)
    {
        const auto colors = current();
        const QColor ink(!isEnabled() ? colors.textDisabled : m_crossedOut ? colors.textSecondary : colors.textPrimary);
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        if (m_masked) {
            const qreal dot = Metrics::sf(5.5);
            const qreal step = dot + Metrics::sf(4.5);
            painter.setPen(Qt::NoPen);
            painter.setBrush(ink);
            for (int i = 0; i < m_dots; ++i) {
                const qreal x = isRightToLeft() ? width() - dot - i * step : i * step;
                painter.drawEllipse(QRectF(x, (height() - dot) / 2.0, dot, dot));
            }
            return;
        }
        if (m_text.isEmpty()) {
            return;
        }
        auto shown = m_text;
        shown.replace(QLatin1Char('\n'), QChar::LineSeparator);
        QTextLayout layout(shown, valueFont());
        if (m_colored) {
            QList<QTextLayout::FormatRange> formats;
            for (int i = 0; i < shown.size(); ++i) {
                const auto letter = shown.at(i);
                QTextLayout::FormatRange range;
                range.start = i;
                range.length = 1;
                range.format.setForeground(QColor(letter.isDigit()    ? colors.pwDigit
                                                  : letter.isLetter() ? colors.pwLetter
                                                                      : colors.pwSymbol));
                formats.append(range);
            }
            layout.setFormats(formats);
        }
        layOut(layout, width());
        QList<QTextLayout::FormatRange> selections;
        if (m_anchor >= 0 && m_anchor != m_cursor) {
            QTextLayout::FormatRange range;
            range.start = qMin(m_anchor, m_cursor);
            range.length = qAbs(m_anchor - m_cursor);
            range.format.setBackground(QColor(colors.accentSelected));
            range.format.setForeground(ink);
            selections.append(range);
        }
        painter.setPen(ink);
        layout.draw(&painter, {}, selections);
    }

    ValueRow::ValueRow(QWidget* parent)
        : FieldRow(parent)
        , m_name(new QLabel(this))
        , m_text(new ValueText(this))
        , m_copy(new CopyWord(this))
        , m_eye(new QToolButton(this))
    {
        auto* line = new QHBoxLayout(this);
        line->setContentsMargins(Metrics::s(Metrics::Space4), Metrics::s(9), Metrics::s(Metrics::Space3), Metrics::s(9));
        line->setSpacing(Metrics::s(Metrics::Space2));
        auto* words = new QVBoxLayout;
        words->setContentsMargins(0, 0, 0, 0);
        words->setSpacing(Metrics::s(2));
        m_name->setTextFormat(Qt::PlainText);
        m_name->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
        Type::apply(m_name, Type::fieldLabel);
        words->addStretch(1);
        words->addWidget(m_name);
        words->addWidget(m_text);
        words->addStretch(1);
        line->addLayout(words, 1);
        line->addWidget(m_copy, 0, Qt::AlignVCenter);
        line->addWidget(m_eye, 0, Qt::AlignVCenter);
        m_eye->setAutoRaise(true);
        m_eye->setProperty("qaflGhostToggle", true);
        m_eye->setCheckable(true);
        m_eye->setFocusPolicy(Qt::TabFocus);
        m_eye->setFixedSize(Metrics::size(30, 30));
        m_eye->setIconSize(Metrics::size(18, 18));
        m_eye->hide();
        setCopyButton(m_copy);
        connect(m_eye, &QToolButton::toggled, this, &ValueRow::setRevealed);
        connect(m_copy, &QToolButton::clicked, this, [this] {
            if (!m_value.text.isEmpty()) {
                Clipboard::instance()->setText(m_value.copied ? m_value.copied(m_value.text) : m_value.text);
                m_copy->showCopied();
            }
        });
        installThemeRefresh(this, [this] { refresh(); });
    }

    void ValueRow::setValue(const Value& value)
    {
        if (m_value.text != value.text || m_value.name != value.name) {
            m_copy->reset();
        }
        m_value = value;
        m_revealed = false;
        m_text->setMono(value.mono);
        if (!value.objectName.isEmpty()) {
            setObjectName(value.objectName + QStringLiteral("Row"));
            m_text->setObjectName(value.objectName + QStringLiteral("Value"));
            m_eye->setObjectName(value.objectName + QStringLiteral("Eye"));
            m_copy->setObjectName(value.objectName + QStringLiteral("Copy"));
        }
        refresh();
    }

    QString ValueRow::name() const
    {
        return m_value.name;
    }

    QString ValueRow::shownText() const
    {
        return m_text->isMasked() ? QString() : m_text->text();
    }

    QString ValueRow::selectedText() const
    {
        return m_text->selectedText();
    }

    bool ValueRow::isRevealed() const
    {
        return m_revealed;
    }

    void ValueRow::setRevealed(bool revealed)
    {
        if (m_revealed != revealed) {
            m_revealed = revealed;
            refresh();
        }
    }

    void ValueRow::wipe()
    {
        m_value.text.fill(QChar());
        m_value = {};
        m_text->wipe();
        m_revealed = false;
        setAccessibleName({}); // it held an uncovered value
        m_copy->setProperty("qaflCopyHasValue", false);
        syncCopyVisibility();
    }

    void ValueRow::changeEvent(QEvent* event)
    {
        FieldRow::changeEvent(event);
        if (event->type() == QEvent::LanguageChange) {
            refresh();
        }
    }

    void ValueRow::refresh()
    {
        const auto colors = current();
        setWindowText(m_name, colors.textSecondary);
        m_name->setText(m_value.name);
        const bool open = !m_value.secret || m_revealed;
        const auto shown = m_value.display ? m_value.display(m_value.text, open) : m_value.text;
        m_text->setValue(open || m_value.display ? shown : QString(),
                         m_value.leftToRight || m_value.mono,
                         m_value.secret && m_revealed && !m_value.display);
        m_text->setMasked(!open && !m_value.display);
        const QSignalBlocker quiet(m_eye);
        m_eye->setVisible(m_value.secret);
        m_eye->setChecked(m_revealed);
        m_eye->setIcon(icons()->icon(m_revealed ? QStringLiteral("password-show-on") : QStringLiteral("password-show-off"),
                                     true,
                                     QColor(colors.textSecondary)));
        const auto eye = (m_revealed ? QCoreApplication::translate("Qafl::TypeCards", "Hide %1")
                                     : QCoreApplication::translate("Qafl::TypeCards", "Show %1"))
                             .arg(m_value.name);
        m_eye->setToolTip(eye);
        m_eye->setAccessibleName(eye);
        const auto copy = QCoreApplication::translate("Qafl::TypeCards", "Copy %1").arg(m_value.name);
        m_copy->setAccessibleName(copy);
        m_copy->setProperty("qaflCopyHasValue", !m_value.text.isEmpty());
        syncCopyVisibility();
        setAccessibleName(open ? m_value.name + QStringLiteral(", ") + shown : m_value.name);
    }
} // namespace Qafl
