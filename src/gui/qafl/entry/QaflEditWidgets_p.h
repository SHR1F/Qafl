/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include "core/Totp.h"
#include "gui/Icons.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflType.h"
#include "gui/tag/TagsEdit.h"

#include <QCoreApplication>
#include <QDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollBar>
#include <QStyle>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>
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

    class UnsavedSheet final : public QDialog
    {
    public:
        enum class Choice
        {
            KeepEditing,
            Discard,
            Save,
        };

        UnsavedSheet(const QString& question, QWidget* parent)
            : QDialog(parent, Qt::Dialog | Qt::WindowTitleHint | Qt::CustomizeWindowHint)
        {
            setObjectName(QStringLiteral("qaflEditUnsavedSheet"));
            setWindowTitle(QCoreApplication::translate("Qafl::Edit::Card", "Unsaved changes"));
            setModal(true);

            auto* layout = new QVBoxLayout(this);
            layout->setContentsMargins(Metrics::margins(24, 20));
            layout->setSpacing(Metrics::s(Metrics::Space3));

            auto* titleLabel = new QLabel(question, this);
            titleLabel->setObjectName(QStringLiteral("qaflEditUnsavedTitle"));
            titleLabel->setTextFormat(Qt::PlainText);
            titleLabel->setWordWrap(true);
            Type::apply(titleLabel, Type::subtitle);
            layout->addWidget(titleLabel);

            auto* bodyLabel = new QLabel(
                QCoreApplication::translate("Qafl::Edit::Card", "Choose whether to save your edits before leaving."),
                this);
            bodyLabel->setTextFormat(Qt::PlainText);
            bodyLabel->setWordWrap(true);
            Type::apply(bodyLabel, Type::caption);
            applySecondaryColor(bodyLabel);
            layout->addWidget(bodyLabel);

            layout->addSpacing(4);

            auto* actions = new QHBoxLayout;
            actions->setContentsMargins(0, 0, 0, 0);
            actions->setSpacing(Metrics::s(Metrics::Space2));
            actions->addStretch(1);

            auto* keep = new QPushButton(QCoreApplication::translate("Qafl::Edit::Card", "Keep editing"), this);
            keep->setObjectName(QStringLiteral("qaflEditUnsavedCancel"));
            keep->setProperty("qaflSecondaryButton", true);
            keep->setAutoDefault(false);
            connect(keep, &QPushButton::clicked, this, [this] {
                m_choice = Choice::KeepEditing;
                reject();
            });

            auto* discard = new QPushButton(QCoreApplication::translate("Qafl::Edit::Card", "Don't save"), this);
            discard->setObjectName(QStringLiteral("qaflEditUnsavedDiscard"));
            discard->setProperty("qaflSecondaryButton", true);
            discard->setAutoDefault(false);
            connect(discard, &QPushButton::clicked, this, [this] {
                m_choice = Choice::Discard;
                accept();
            });

            auto* save = new QPushButton(QCoreApplication::translate("Qafl::Edit::Card", "Save"), this);
            save->setObjectName(QStringLiteral("qaflEditUnsavedSave"));
            save->setProperty("qaflPrimaryButton", true);
            save->setDefault(true);
            connect(save, &QPushButton::clicked, this, [this] {
                m_choice = Choice::Save;
                accept();
            });

            actions->addWidget(keep);
            actions->addWidget(discard);
            actions->addWidget(save);
            layout->addLayout(actions);

            setMinimumWidth(Metrics::s(360));
        }

        Choice choice() const
        {
            return m_choice;
        }

    protected:
        void paintEvent(QPaintEvent*) override
        {
            QPainter painter(this);
            painter.setRenderHint(QPainter::Antialiasing);
            const auto colors = current();
            painter.setBrush(QColor(colors.bgSurface));
            painter.setPen(QPen(QColor(colors.borderStrong), 1.0));
            painter.drawRoundedRect(
                QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), Metrics::sf(10.0), Metrics::sf(10.0));
        }

    private:
        Choice m_choice = Choice::KeepEditing;
    };

    inline QString textEditStyle()
    {
        const auto colors = current();
        return QStringLiteral("QTextEdit { border: 1px solid %1; border-radius: 6px;"
                              " background: %2; padding: 3px; }"
                              "QTextEdit:focus { border: 2px solid %3; padding: 2px; }")
            .arg(QColor(colors.borderInput).name(),
                 QColor(colors.bgSurface).name(),
                 QColor(colors.accent).name());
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

    class MoreOptionsButton final : public QToolButton
    {
    public:
        explicit MoreOptionsButton(QWidget* parent)
            : QToolButton(parent)
        {
            setObjectName(QStringLiteral("qaflEditMoreOptions"));
            setCheckable(true);
            setChecked(false);
            setAutoRaise(true);
            setFocusPolicy(Qt::TabFocus);
            setCursor(Qt::PointingHandCursor);
            setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
            setMinimumHeight(Metrics::s(36));
            setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            Type::apply(this, Type::bodyStrong);
            refreshIcon();
            installThemeRefresh(this, [this] { refreshIcon(); });
            connect(this, &QToolButton::toggled, this, [this](bool) { refreshIcon(); });
        }

        void refreshIcon()
        {
            const bool open = isChecked();
            const bool rtl = isRightToLeft();
            const QString name = open ? QStringLiteral("chevron-down")
                                      : (rtl ? QStringLiteral("chevron-left") : QStringLiteral("chevron-right"));
            setIcon(icons()->icon(name, true, QColor(current().textSecondary)));
            setIconSize(Metrics::size(16, 16));
        }

    protected:
        void keyPressEvent(QKeyEvent* event) override
        {
            if (((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter || event->key() == Qt::Key_Space)
                 && !event->isAutoRepeat())) {
                click();
                event->accept();
                return;
            }
            QToolButton::keyPressEvent(event);
        }

        void changeEvent(QEvent* event) override
        {
            QToolButton::changeEvent(event);
            if (event->type() == QEvent::LayoutDirectionChange) {
                refreshIcon();
            }
        }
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
            const auto sheet = QStringLiteral("TagsEdit#qaflEditTags { border: 1px solid %1; border-radius: 6px;"
                                             " background: %2; padding: 2px; }"
                                             "TagsEdit#qaflEditTags:focus { border: 2px solid %3; padding: 1px; }")
                                  .arg(QColor(colors.borderInput).name(),
                                       QColor(colors.bgSurface).name(),
                                       QColor(colors.accent).name());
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
