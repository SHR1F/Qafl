/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include "core/Totp.h"
#include "gui/Icons.h"
#include "gui/qafl/settings/QaflSettingsPages.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflType.h"
#include "gui/tag/TagsEdit.h"

#include <QAbstractButton>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollBar>
#include <QStyle>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QWidget>

#include <functional>

class QEvent;
class QKeyEvent;

namespace Qafl::Edit::detail
{
    inline constexpr auto InlineButtonsProperty = "qaflInlineButtons";

    inline bool isTotpKey(const QString& key)
    {
        return key == Totp::ATTRIBUTE_OTP || key == Totp::ATTRIBUTE_SEED || key == Totp::ATTRIBUTE_SETTINGS
               || key == Totp::KP2_TOTP_SECRET || key == Totp::KP2_TOTP_ALGORITHM || key == Totp::KP2_TOTP_LENGTH
               || key == Totp::KP2_TOTP_PERIOD;
    }

    inline QString suggestTitleFromUrl(const QString& rawUrl)
    {
        const QString trimmed = rawUrl.trimmed();
        if (trimmed.isEmpty()) {
            return {};
        }
        const QUrl url = QUrl::fromUserInput(trimmed);
        QString host = url.host().toLower();
        if (host.isEmpty()) {
            return {};
        }
        for (const auto* prefix : {"www.", "m.", "login.", "accounts.", "auth.", "app.", "my.", "portal."}) {
            const QLatin1String p(prefix);
            if (host.startsWith(p) && host.indexOf(QLatin1Char('.'), p.size()) > 0) {
                host.remove(0, p.size());
                break;
            }
        }
        const int dot = host.indexOf(QLatin1Char('.'));
        QString label = dot > 0 ? host.left(dot) : host;
        if (label.isEmpty()) {
            return {};
        }
        label[0] = label[0].toUpper();
        return label;
    }

    inline void applySecondaryColor(QLabel* label)
    {
        auto palette = label->palette();
        palette.setColor(QPalette::All, QPalette::WindowText, QColor(current().textSecondary));
        label->setPalette(palette);
    }

    inline QString textEditStyle()
    {
        const auto colors = current();
        return QStringLiteral("QTextEdit { border: 1px solid %1; border-radius: %4px;"
                              " background: %2; padding: 3px 5px; }"
                              "QTextEdit:focus { border: 2px solid %3; padding: 2px 4px; }")
            .arg(QColor(colors.borderInput).name(),
                 QColor(colors.bgSurface).name(),
                 QColor(colors.accent).name())
            .arg(Metrics::s(Metrics::RadiusControl));
    }

    class GhostButton final : public QToolButton
    {
    public:
        GhostButton(QWidget* parent, std::function<QIcon()> iconFactory)
            : QToolButton(parent)
            , m_iconFactory(std::move(iconFactory))
        {
            setAutoRaise(true);
            setFixedSize(Metrics::s(32), Metrics::s(32));
            setIconSize(Metrics::size(16, 16));
            setFocusPolicy(Qt::TabFocus);
            setToolButtonStyle(Qt::ToolButtonIconOnly);
            setProperty("qaflGhostToggle", true);
            refreshIcon();
            installThemeRefresh(this, [this] { refreshIcon(); });
        }

        void refreshIcon()
        {
            if (m_iconFactory) {
                setIcon(m_iconFactory());
            }
        }

    protected:
        void keyPressEvent(QKeyEvent* event) override
        {
            if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && !event->isAutoRepeat()) {
                click();
                event->accept();
                return;
            }
            QToolButton::keyPressEvent(event);
        }

        void changeEvent(QEvent* event) override
        {
            QToolButton::changeEvent(event);
            if (event->type() == QEvent::StyleChange || event->type() == QEvent::ThemeChange) {
                refreshIcon();
            }
        }

    private:
        std::function<QIcon()> m_iconFactory;
    };

    class InlineButtons final : public QObject
    {
    public:
        static InlineButtons* of(QLineEdit* edit)
        {
            if (auto* existing = static_cast<InlineButtons*>(
                    edit->property(InlineButtonsProperty).value<QObject*>())) {
                return existing;
            }
            auto* buttons = new InlineButtons(edit);
            edit->setProperty(InlineButtonsProperty, QVariant::fromValue(static_cast<QObject*>(buttons)));
            return buttons;
        }

        void add(QToolButton* button)
        {
            button->setParent(m_edit);
            button->setCursor(Qt::ArrowCursor);
            button->show();
            m_buttons.append(button);
            sync();
        }

    protected:
        bool eventFilter(QObject* watched, QEvent* event) override
        {
            if (watched == m_edit && event->type() == QEvent::ParentChange) {
                watchParent();
                sync();
                return false;
            }
            switch (event->type()) {
            case QEvent::Resize:
            case QEvent::Show:
            case QEvent::LayoutDirectionChange:
            case QEvent::StyleChange:
            case QEvent::ThemeChange:
                if (watched == m_edit || event->type() == QEvent::LayoutDirectionChange) {
                    sync();
                }
                break;
            default:
                break;
            }
            return false;
        }

    private:
        explicit InlineButtons(QLineEdit* edit)
            : QObject(edit)
            , m_edit(edit)
        {
            m_edit->installEventFilter(this);
            watchParent();
        }

        void watchParent()
        {
            auto* parent = m_edit->parentWidget();
            if (m_parent == parent) {
                return;
            }
            if (m_parent) {
                m_parent->removeEventFilter(this);
            }
            m_parent = parent;
            if (m_parent) {
                m_parent->installEventFilter(this);
            }
        }

        void sync()
        {
            if (m_buttons.isEmpty()) {
                return;
            }
            constexpr int ButtonSize = 32;
            constexpr int Gap = 2;
            constexpr int Inset = 2;
            const int count = static_cast<int>(m_buttons.size());
            const auto direction =
                m_edit->parentWidget() ? m_edit->parentWidget()->layoutDirection() : m_edit->layoutDirection();
            const QRect bounds = m_edit->rect();
            for (int i = 0; i < count; ++i) {
                const int x = bounds.width() - Inset - (count - i) * ButtonSize - (count - 1 - i) * Gap;
                const QRect logical(x, (bounds.height() - ButtonSize) / 2, ButtonSize, ButtonSize);
                m_buttons[i]->setGeometry(QStyle::visualRect(direction, bounds, logical));
            }
            const int reserve = Inset + count * ButtonSize + (count - 1) * Gap + 4;
            if (direction == Qt::RightToLeft) {
                m_edit->setTextMargins(reserve, 0, 0, 0);
            } else {
                m_edit->setTextMargins(0, 0, reserve, 0);
            }
        }

        QLineEdit* const m_edit;
        QPointer<QWidget> m_parent;
        QList<QToolButton*> m_buttons;
    };

    class StrengthBar final : public QProgressBar
    {
    public:
        explicit StrengthBar(QWidget* parent)
            : QProgressBar(parent)
        {
            setObjectName(QStringLiteral("qaflEditStrength"));
            setRange(0, 4);
            setTextVisible(false);
            setFixedHeight(Metrics::s(3));
            setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        }

        void setColor(QRgb color)
        {
            if (m_color != color) {
                m_color = color;
                update();
            }
        }

    protected:
        void paintEvent(QPaintEvent*) override
        {
            const auto colors = current();
            const int range = qMax(1, maximum() - minimum());
            const qreal fraction = qBound(0.0, qreal(value() - minimum()) / range, 1.0);
            const QRectF track(rect());
            const qreal radius = track.height() / 2.0;

            QPainter painter(this);
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor(colors.bgControl));
            painter.drawRoundedRect(track, radius, radius);
            if (fraction > 0.0) {
                QRectF chunk = track;
                chunk.setWidth(qMax(track.height(), track.width() * fraction));
                if (isRightToLeft()) {
                    chunk.moveRight(track.right());
                }
                painter.setBrush(QColor(m_color));
                painter.drawRoundedRect(chunk, radius, radius);
            }
        }

    private:
        QRgb m_color = 0;
    };

    // A line that is a sentence and a switch. The whole line is the switch.
    class SwitchLine final : public QWidget
    {
    public:
        SwitchLine(const QString& text, const char* name, QWidget* parent)
            : QWidget(parent)
            , m_words(new QLabel(text, this))
            , m_check(new QCheckBox(this))
        {
            auto* line = new QHBoxLayout(this);
            line->setContentsMargins(0, 0, 0, 0);
            line->setSpacing(Metrics::s(Metrics::Space3));
            setCursor(Qt::PointingHandCursor);
            m_words->setTextFormat(Qt::PlainText);
            m_words->setWordWrap(true);
            Type::apply(m_words, Type::body);
            m_check->setObjectName(QString::fromLatin1(name));
            m_check->setAccessibleName(text);
            SettingsPages::makeToggleSwitch(m_check);
            line->addWidget(m_words, 1);
            line->addWidget(m_check);
        }

        QCheckBox* check() const
        {
            return m_check;
        }

    protected:
        void mouseReleaseEvent(QMouseEvent* event) override
        {
            if (event->button() == Qt::LeftButton && rect().contains(event->pos()) && m_check->isEnabled()) {
                m_check->click();
            }
        }

    private:
        QLabel* const m_words;
        QCheckBox* const m_check;
    };

    // A choice that leaves the wheel to the page unless the person is in it.
    class Choice final : public QComboBox
    {
    public:
        Choice(const QString& label, const char* name, QWidget* parent)
            : QComboBox(parent)
        {
            setObjectName(QString::fromLatin1(name));
            setAccessibleName(label);
            setMinimumHeight(Metrics::s(36));
            setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
            setMinimumContentsLength(8);
            setFocusPolicy(Qt::StrongFocus);
            setProperty("qaflOnTint", true);
        }

    protected:
        void wheelEvent(QWheelEvent* event) override
        {
            if (hasFocus()) {
                QComboBox::wheelEvent(event);
            } else {
                event->ignore();
            }
        }
    };

    // The item's picture with a small pencil: pressing it changes the picture.
    class PictureButton final : public QAbstractButton
    {
    public:
        explicit PictureButton(QWidget* parent)
            : QAbstractButton(parent)
        {
            setFixedSize(Metrics::size(68, 68));
            setFocusPolicy(Qt::TabFocus);
            setCursor(Qt::PointingHandCursor);
            setAttribute(Qt::WA_Hover);
        }

        void setPicture(const QPixmap& picture)
        {
            m_picture = picture;
            update();
        }

    protected:
        void keyPressEvent(QKeyEvent* event) override
        {
            if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && !event->isAutoRepeat()) {
                click();
                event->accept();
                return;
            }
            QAbstractButton::keyPressEvent(event);
        }

        void paintEvent(QPaintEvent*) override
        {
            const auto colors = current();
            QPainter painter(this);
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setRenderHint(QPainter::SmoothPixmapTransform);
            const int side = Metrics::s(64);
            painter.drawPixmap(QStyle::visualRect(layoutDirection(), rect(), QRect(0, 0, side, side)), m_picture);

            const int badge = Metrics::s(24);
            const QRectF at(QStyle::visualRect(
                layoutDirection(), rect(), QRect(width() - badge, height() - badge, badge, badge)));
            painter.setPen(QPen(QColor(colors.bgSurface), Metrics::sf(2.0)));
            painter.setBrush(QColor(isDown() || underMouse() ? colors.bgControlHover : colors.bgControl));
            painter.drawEllipse(at.adjusted(1, 1, -1, -1));
            const qreal inset = Metrics::sf(6.0);
            icons()
                ->icon(QStringLiteral("entry-edit"), true, QColor(colors.textPrimary))
                .paint(&painter, at.adjusted(inset, inset, -inset, -inset).toRect());
            if (Painter::shouldDrawFocusRing(this)) {
                painter.setPen(QPen(QColor(colors.accent), focusRingWidth()));
                painter.setBrush(Qt::NoBrush);
                const qreal ring = focusRingWidth() / 2.0;
                painter.drawRoundedRect(
                    QRectF(rect()).adjusted(ring, ring, -ring, -ring), Metrics::sf(14.0), Metrics::sf(14.0));
            }
        }

    private:
        QPixmap m_picture;
    };

    class EditTags final : public TagsEdit
    {
    public:
        explicit EditTags(QWidget* parent)
            : TagsEdit(parent)
        {
            setObjectName(QStringLiteral("qaflEditTags"));
            setMinimumHeight(Metrics::s(36));
            setMaximumHeight(Metrics::s(74));
            applyFrameStyle();
            installThemeRefresh(this, [this] { applyFrameStyle(); viewport()->update(); });
        }

        void setPlaceholderText(const QString& text)
        {
            m_placeholder = text;
            setAccessibleDescription(text);
            viewport()->update();
        }

        QString placeholderText() const
        {
            return m_placeholder;
        }

    protected:
        void keyPressEvent(QKeyEvent* event) override
        {
            if (event->text() == QStringLiteral("\u060C")) {
                QKeyEvent comma(QEvent::KeyPress, Qt::Key_Comma, Qt::NoModifier, QStringLiteral(","));
                TagsEdit::keyPressEvent(&comma);
                event->setAccepted(comma.isAccepted());
                return;
            }
            TagsEdit::keyPressEvent(event);
        }

        void changeEvent(QEvent* event) override
        {
            TagsEdit::changeEvent(event);
            if (event->type() == QEvent::StyleChange || event->type() == QEvent::ThemeChange) {
                applyFrameStyle();
            } else if (event->type() == QEvent::LayoutDirectionChange) {
                setProperty("qaflCardTags", isRightToLeft());
            }
        }

        void paintEvent(QPaintEvent* event) override
        {
            TagsEdit::paintEvent(event);
            if (m_placeholder.isEmpty()) {
                return;
            }
            const auto existing = tags();
            if (!existing.isEmpty() && hasFocus()) {
                return;
            }
            const QRect bounds = viewport()->contentsRect();
            QRect logical = placeholderLogicalRect(bounds, existing);
            logical.translate(-horizontalScrollBar()->value(), -verticalScrollBar()->value());
            if (!logical.isValid() || logical.bottom() > bounds.bottom() + 2 || logical.top() < bounds.top() - 2) {
                return;
            }
            const auto direction = isRightToLeft() ? Qt::RightToLeft : Qt::LeftToRight;
            const QRect drawRect = QStyle::visualRect(direction, bounds, logical);
            QPainter painter(viewport());
            painter.setClipRect(bounds);
            painter.setFont(font());
            painter.setPen(QColor(current().textPlaceholder));
            painter.drawText(drawRect,
                             QStyle::visualAlignment(direction, Qt::AlignLeading | Qt::AlignVCenter),
                             fontMetrics().elidedText(m_placeholder, Qt::ElideRight, drawRect.width()));
        }

    private:
        void applyFrameStyle()
        {
            if (!isActive()) {
                if (!styleSheet().isEmpty()) {
                    setStyleSheet({});
                }
                return;
            }
            const auto colors = current();
            const auto sheet = QStringLiteral("TagsEdit#qaflEditTags { border: 1px solid %1; border-radius: %4px;"
                                             " background: %2; padding: 2px; }"
                                             "TagsEdit#qaflEditTags:focus { border: 2px solid %3; padding: 1px; }")
                                  .arg(QColor(colors.borderInput).name(),
                                       QColor(colors.bgSurface).name(),
                                       QColor(colors.accent).name())
                                  .arg(Metrics::s(Metrics::RadiusControl));
            // setStyleSheet() sends StyleChange back to changeEvent(); only apply a changed sheet.
            if (styleSheet() != sheet) {
                setStyleSheet(sheet);
            }
        }

        QRect placeholderLogicalRect(const QRect& bounds, const QStringList& existing) const
        {
            // Matches TagsEdit's pill geometry so the placeholder sits neatly after the last pill.
            constexpr int TagVSpacing = 2;
            constexpr int TagHSpacing = 3;
            constexpr QMargins TagInner(5, 3, 4, 3);
            constexpr int TagCrossWidth = 5;
            constexpr int TagCrossPadding = 5;

            const QFontMetrics fm = fontMetrics();
            const int rowHeight = fm.height() + fm.leading() + TagInner.top() + TagInner.bottom();
            QPoint cursor = bounds.topLeft();
            const int pillChrome = TagInner.left() + TagInner.right() + TagCrossPadding * 2 + TagCrossWidth;
            for (const auto& tag : existing) {
                QRect pill(cursor, QSize(fm.horizontalAdvance(tag) + pillChrome, rowHeight));
                if (bounds.right() < pill.right() && pill.left() != bounds.left()) {
                    pill.moveTo(bounds.left(), pill.bottom() + TagVSpacing);
                    cursor = pill.topLeft();
                }
                cursor.setX(pill.right() + TagHSpacing);
            }
            const int leadingPad = existing.isEmpty() ? TagInner.left() : TagHSpacing;
            const int textWidth = fm.horizontalAdvance(m_placeholder);
            if (!existing.isEmpty() && cursor.x() + leadingPad + textWidth > bounds.right()) {
                cursor = QPoint(bounds.left(), cursor.y() + rowHeight + TagVSpacing);
            } else {
                cursor.setX(cursor.x() + leadingPad);
            }
            const int availableWidth = bounds.right() - cursor.x() + 1;
            if (availableWidth <= 0) {
                return {};
            }
            const int y = existing.isEmpty() ? bounds.top() + qMax(0, (bounds.height() - rowHeight) / 2) : cursor.y();
            return QRect(cursor.x(), y, availableWidth, rowHeight);
        }

        QString m_placeholder;
    };
} // namespace Qafl::Edit::detail
