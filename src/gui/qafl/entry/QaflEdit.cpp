/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "gui/qafl/entry/QaflEdit.h"

#include "gui/styles/qafl/QaflIcons.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/qafl/shell/QaflLayout.h"
#include "gui/qafl/home/QaflNewItem.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/settings/QaflSettingsPages.h"
#include "gui/styles/qafl/QaflType.h"
#include "gui/qafl/entry/QaflTypeCards.h"
#include "gui/qafl/safety/QaflWatchtower.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/PasswordHealth.h"
#include "core/Totp.h"
#include "gui/DatabaseWidget.h"
#include "gui/EditWidget.h"
#include "gui/Icons.h"
#include "gui/MainWindow.h"
#include "gui/PasswordGeneratorWidget.h"
#include "gui/PasswordWidget.h"
#include "gui/TotpSetupDialog.h"
#include "gui/entry/EntryAttachmentsWidget.h"
#include "gui/entry/EntryView.h"
#include "gui/group/GroupView.h"
#include "gui/tag/TagsEdit.h"

#include <QAction>
#include <QAbstractItemView>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QGroupBox>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QScreen>
#include <QScopedValueRollback>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QStyle>
#include <QTextDocument>
#include <QTimer>
#include <QTextEdit>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <memory>
#include <optional>

namespace Qafl::Edit
{
    namespace
    {
        constexpr auto CardProperty = "qaflEntryEditor";
        constexpr auto InlineButtonsProperty = "qaflInlineButtons";
        constexpr auto PreserveSearchProperty = "qaflPreserveSearchAfterEdit";
        DatabaseWidget* forwardingToFullEditor = nullptr;

        bool isTotpKey(const QString& key)
        {
            return key == Totp::ATTRIBUTE_OTP || key == Totp::ATTRIBUTE_SEED || key == Totp::ATTRIBUTE_SETTINGS
                   || key == Totp::KP2_TOTP_SECRET || key == Totp::KP2_TOTP_ALGORITHM || key == Totp::KP2_TOTP_LENGTH
                   || key == Totp::KP2_TOTP_PERIOD;
        }

        QString suggestTitleFromUrl(const QString& rawUrl)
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

        void applySecondaryColor(QLabel* label)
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
                layout->setContentsMargins(24, 20, 24, 20);
                layout->setSpacing(12);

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
                actions->setSpacing(8);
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

                setMinimumWidth(360);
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
                painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 10.0, 10.0);
            }

        private:
            Choice m_choice = Choice::KeepEditing;
        };

        QString textEditStyle()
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
                setFixedSize(32, 32);
                setIconSize({16, 16});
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
                setFixedHeight(4);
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

        class EditTags final : public TagsEdit
        {
        public:
            explicit EditTags(QWidget* parent)
                : TagsEdit(parent)
            {
                setObjectName(QStringLiteral("qaflEditTags"));
                setMinimumHeight(36);
                setMaximumHeight(74);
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

        class Card : public QWidget
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::Edit::Card)

        public:
            Card(DatabaseWidget* database,
                 QWidget* host,
                 Entry* entry,
                 std::function<void()> openFullEditor,
                 bool create = false,
                 std::function<void(bool)> finishCreate = {})
                : QWidget(host)
                , m_database(database)
                , m_entry(entry)
                , m_group(entry && entry->group() ? entry->group() : database->currentGroup())
                , m_openFullEditor(std::move(openFullEditor))
                , m_finishCreate(std::move(finishCreate))
                , m_create(create)
                , m_originalTags(Layout::previewTags(entry))
                , m_templateFields(TypeCards::handledCustomAttributes(entry))
            {
                setObjectName("qaflEditCard");
                setAccessibleName(m_create ? tr("New item") : tr("Edit item"));
                m_originalAttributes.copyDataFrom(entry->attributes());

                const auto& detectedType = NewItem::detectType(entry);
                const auto typeId = QLatin1String(detectedType.id);
                const bool isLogin = (typeId == QLatin1String("login"));
                const bool isCard = (typeId == QLatin1String("card"));
                const bool isNote = (typeId == QLatin1String("secure-note"));
                const bool isWifi = (typeId == QLatin1String("wifi"));
                const bool isApiKey = (typeId == QLatin1String("api-key"));
                const bool showUrlField = isLogin || isApiKey || (!m_create && !original(EntryAttributes::URLKey).isEmpty());
                const bool showUsernameField = isLogin || (!m_create && !original(EntryAttributes::UserNameKey).isEmpty());
                const bool showPasswordField = isLogin || isWifi || isApiKey || (!m_create && !original(EntryAttributes::PasswordKey).isEmpty());

                auto* layout = new QVBoxLayout(this);
                layout->setContentsMargins(0, 0, 0, 0);
                layout->setSpacing(0);

                m_bar = new QWidget(this);
                m_bar->setObjectName("qaflEditingBar");
                auto* barLayout = new QHBoxLayout(m_bar);
                barLayout->setContentsMargins(16, 8, 16, 8);
                barLayout->setSpacing(6);
                auto* headingLayout = new QVBoxLayout;
                headingLayout->setSpacing(2);
                auto* heading = new QLabel(
                    m_create ? tr("New %1").arg(NewItem::typeName(detectedType)) : tr("Editing"),
                    m_bar);
                Type::apply(heading, Type::bodyStrong);
                heading->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                m_saveHint = new QLabel(
                    tr("Save with %1").arg(QKeySequence(QKeySequence::Save).toString(QKeySequence::NativeText)), m_bar);
                Type::apply(m_saveHint, Type::metaText);
                m_saveHint->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                m_bar->setAutoFillBackground(true);
                headingLayout->addWidget(heading);
                headingLayout->addWidget(m_saveHint);
                barLayout->addLayout(headingLayout, 1);
                auto* cancel = button(tr("Cancel"), "qaflEditCancel", m_bar);
                cancel->setProperty("qaflSecondaryButton", false);
                cancel->setFlat(true);
                auto* save = button(tr("Save"), "qaflEditSave", m_bar);
                save->setProperty("qaflPrimaryButton", true);
                barLayout->addWidget(cancel);
                barLayout->addWidget(save);
                layout->addWidget(m_bar);
                m_barDivider = new QWidget(this);
                m_barDivider->setFixedHeight(1);
                m_barDivider->setAutoFillBackground(true);
                layout->addWidget(m_barDivider);
                connect(cancel, &QPushButton::clicked, this, &Card::retire);
                connect(save, &QPushButton::clicked, this, [this] { saveAndClose(); });

                m_scroll = new QScrollArea(this);
                m_scroll->setFrameShape(QFrame::NoFrame);
                m_scroll->setWidgetResizable(true);
                m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
                m_scroll->setFocusPolicy(Qt::NoFocus);
                m_scroll->viewport()->setAutoFillBackground(false);
                layout->addWidget(m_scroll, 1);

                m_bodyWidget = new QWidget(m_scroll);
                m_bodyWidget->setAutoFillBackground(true);
                m_scroll->setWidget(m_bodyWidget);
                m_body = new QVBoxLayout(m_bodyWidget);
                m_body->setContentsMargins(24, 16, 24, 24);
                m_body->setSpacing(16);

                // Prepare field hosts so each item type shows only meaningful typed controls.
                m_websiteFieldHost = new QWidget(m_bodyWidget);
                auto* websiteHostLayout = new QVBoxLayout(m_websiteFieldHost);
                websiteHostLayout->setContentsMargins(0, 0, 0, 0);
                m_url = line(isApiKey ? tr("Endpoint URL") : tr("Website"), "qaflEditWebsite", original(EntryAttributes::URLKey), true, m_websiteFieldHost);
                websiteHostLayout->addLayout(field(isApiKey ? tr("Endpoint URL") : tr("Website"), m_url, rowFor(m_url, EntryAttributes::URLKey, isApiKey ? tr("Endpoint URL") : tr("Website"))));
                m_websiteFieldHost->setVisible(showUrlField);
                if (isLogin) {
                    m_body->addWidget(m_websiteFieldHost);
                }

                const QString titleLabel = isCard ? tr("Card name") : (isWifi ? tr("Wi-Fi name") : tr("Title"));
                m_title = standardField(titleLabel, "qaflEditTitle", EntryAttributes::TitleKey);
                Type::apply(m_title, Type::detailTitle);
                m_title->setMinimumHeight(48);

                m_usernameFieldHost = new QWidget(m_bodyWidget);
                auto* usernameHostLayout = new QVBoxLayout(m_usernameFieldHost);
                usernameHostLayout->setContentsMargins(0, 0, 0, 0);
                m_username = line(tr("Username"), "qaflEditUsername", original(EntryAttributes::UserNameKey), true, m_usernameFieldHost);
                usernameHostLayout->addLayout(field(tr("Username"), m_username, rowFor(m_username, EntryAttributes::UserNameKey, tr("Username"))));
                m_usernameFieldHost->setVisible(showUsernameField);
                m_body->addWidget(m_usernameFieldHost);

                m_passwordFieldHost = new QWidget(m_bodyWidget);
                auto* passwordHostLayout = new QVBoxLayout(m_passwordFieldHost);
                passwordHostLayout->setContentsMargins(0, 0, 0, 0);
                auto* passwordGroup = new QVBoxLayout;
                passwordGroup->setContentsMargins(0, 0, 0, 0);
                passwordGroup->setSpacing(6);
                const QString passwordLabel = isWifi ? tr("Passphrase") : (isApiKey ? tr("Secret / Token") : tr("Password"));
                m_password = line(passwordLabel, "qaflEditPassword", entry->password(), true, m_passwordFieldHost);
                Type::apply(m_password, Type::fieldValueMono);
                addInlineReveal(
                    m_password,
                    "qaflEditPasswordReveal",
                    [] { return tr("Show password"); },
                    [] { return tr("Hide password"); });
                auto* generate = new GhostButton(m_password, [] {
                    return icons()->icon(QStringLiteral("password-generator"), true, QColor(current().textSecondary));
                });
                generate->setObjectName(QStringLiteral("qaflEditGenerate"));
                generate->setAccessibleName(tr("Generate password"));
                generate->setToolTip(tr("Generate password"));
                InlineButtons::of(m_password)->add(generate);
                connect(generate, &QToolButton::clicked, this, &Card::openGenerator);
                passwordGroup->addWidget(m_password);

                auto* strengthRow = new QHBoxLayout;
                strengthRow->setContentsMargins(0, 0, 0, 0);
                strengthRow->setSpacing(8);
                m_strength = new StrengthBar(m_passwordFieldHost);
                m_strength->setAccessibleName(tr("Password strength"));
                m_strengthLabel = new QLabel(m_passwordFieldHost);
                m_strengthLabel->setObjectName(QStringLiteral("qaflEditStrengthLabel"));
                m_strengthLabel->setTextFormat(Qt::PlainText);
                Type::apply(m_strengthLabel, Type::listSecondary);
                strengthRow->addWidget(m_strength, 1, Qt::AlignVCenter);
                strengthRow->addWidget(m_strengthLabel, 0, Qt::AlignVCenter);
                passwordGroup->addLayout(strengthRow);
                m_siteHint = new QLabel(m_passwordFieldHost);
                m_siteHint->setObjectName(QStringLiteral("qaflPasswordSiteHint"));
                m_siteHint->setTextFormat(Qt::PlainText);
                m_siteHint->setWordWrap(true);
                Type::apply(m_siteHint, Type::caption);
                m_siteHint->hide();
                passwordGroup->addWidget(m_siteHint);
                passwordHostLayout->addLayout(field(passwordLabel, m_password, passwordGroup));
                m_passwordFieldHost->setVisible(showPasswordField);
                m_body->addWidget(m_passwordFieldHost);
                m_strengthTimer.setSingleShot(true);
                m_strengthTimer.setInterval(90);
                connect(&m_strengthTimer, &QTimer::timeout, this, &Card::updateStrength);
                connect(m_password, &QLineEdit::textEdited, this, [this](const QString& text) {
                    m_typingStrengthDebounce = true;
                    if (text.isEmpty()) {
                        m_strengthTimer.stop();
                        updateStrength();
                    } else {
                        m_strengthTimer.start();
                    }
                });
                connect(m_password, &QLineEdit::textChanged, this, [this] {
                    if (m_typingStrengthDebounce) {
                        m_typingStrengthDebounce = false;
                        return;
                    }
                    m_strengthTimer.stop();
                    updateStrength();
                });
                updateStrength();

                if (!isLogin) {
                    m_body->addWidget(m_websiteFieldHost);
                }
                m_autoTitle = isLogin && !m_originalAttributes.isProtected(EntryAttributes::TitleKey)
                              && original(EntryAttributes::TitleKey).trimmed().isEmpty();
                connect(m_title, &QLineEdit::textEdited, this, [this] { m_autoTitle = false; });
                connect(m_url, &QLineEdit::textChanged, this, [this](const QString& text) {
                    if (m_autoTitle) {
                        m_title->setText(suggestTitleFromUrl(text));
                    }
                    updateSiteHint();
                });

                // Place typed custom attributes right above Notes for non-login items (e.g. Payment Card, Wi-Fi, API Key).
                m_attributesHost = new QWidget(m_bodyWidget);
                m_attributes = new QVBoxLayout(m_attributesHost);
                m_attributes->setContentsMargins(0, 0, 0, 0);
                m_attributes->setSpacing(16);
                m_attributesHost->hide();
                if (!isLogin) {
                    m_body->addWidget(m_attributesHost);
                }

                if (isLogin) {
                    addTotpSection();
                    addRecoverySection();
                }

                addNotes(isNote ? 120 : 54);

                auto* tagsRow = new QHBoxLayout;
                tagsRow->setContentsMargins(0, 0, 0, 0);
                m_tags = new EditTags(m_bodyWidget);
                m_tags->setAccessibleName(tr("Tags"));
                m_tags->setPlaceholderText(tr("Add tag"));
                m_tags->setProperty("qaflCardTags", isRightToLeft());
                m_tags->tags(m_originalTags);
                auto tags = database->database()->tagList();
                tags.removeIf([](const QString& tag) { return Layout::isFavoriteTag(tag); });
                m_tags->completion(tags);
                tagsRow->addWidget(m_tags, 1);
                m_body->addLayout(field(tr("Tags"), m_tags, tagsRow));

                if (isLogin) {
                    m_body->addWidget(m_attributesHost);
                }
                const auto recoveryKey = QString::fromLatin1(Watchtower::RecoveryCodesAttribute);
                for (const auto& key : Layout::visibleCustomAttributes(&m_originalAttributes)) {
                    // TOTP config and Recovery Codes belong to their dedicated sections on logins.
                    if (!isTotpKey(key) && !(isLogin && key == recoveryKey)) {
                        addAttribute(key,
                                     m_originalAttributes.value(key),
                                     m_originalAttributes.isProtected(key),
                                     false,
                                     isWifi && key == QLatin1String("Security type"));
                    }
                }
                // Backfill standard template fields for legacy typed entries missing them.
                if (isCard) {
                    for (const char* k : {"Cardholder name", "Card number", "Expiry date", "Security code", "PIN"}) {
                        const auto keyStr = QString::fromLatin1(k);
                        if (!m_originalAttributes.contains(keyStr)) {
                            const bool protect = (keyStr == QLatin1String("Card number")
                                                  || keyStr == QLatin1String("Security code")
                                                  || keyStr == QLatin1String("PIN"));
                            addAttribute(keyStr, {}, protect, false, false);
                        }
                    }
                } else if (isWifi) {
                    for (const char* k : {"Network name", "Security type"}) {
                        const auto keyStr = QString::fromLatin1(k);
                        if (!m_originalAttributes.contains(keyStr)) {
                            addAttribute(keyStr, {}, false, false, keyStr == QLatin1String("Security type"));
                        }
                    }
                }

                m_pendingAttachments = new QLabel(m_bodyWidget);
                m_pendingAttachments->setTextFormat(Qt::PlainText);
                m_pendingAttachments->setWordWrap(true);
                m_pendingAttachments->hide();
                m_body->addWidget(m_pendingAttachments);

                auto* add = button(tr("Add a field"), "qaflEditAddField", m_bodyWidget);
                auto* menu = new QMenu(add);
                menu->setObjectName("qaflEditFieldMenu");
                struct FieldChoice
                {
                    QString label;
                    QIcon icon;
                    bool protect;
                };
                const QList<FieldChoice> choices{
                    {tr("Text"), IconTheme::outlineIcon(QStringLiteral("notepad-text")), false},
                    {tr("Hidden text"), icons()->icon(QStringLiteral("password-show-off")), true},
                    {tr("URL"), icons()->icon(QStringLiteral("web")), false},
                    {tr("Email"), IconTheme::outlineIcon(QStringLiteral("mail-open")), false},
                    {tr("Phone"), IconTheme::outlineIcon(QStringLiteral("tablet-smartphone")), false},
                    {tr("Date"), icons()->icon(QStringLiteral("entry-expire")), false},
                };
                for (const auto& item : choices) {
                    menu->addAction(item.icon, item.label, this, [this, label = item.label, protect = item.protect] {
                        addNewAttribute(label, protect);
                    });
                }
                menu->addAction(icons()->icon(QStringLiteral("totp")), tr("One-time code (2FA)"), this, &Card::openTotp);
                menu->addAction(icons()->icon(QStringLiteral("database-change-key")),
                                tr("Password"),
                                this,
                                [this] { addNewAttribute(tr("Password"), true); });
                menu->addAction(icons()->icon(QStringLiteral("paperclip")),
                                tr("Attach a file"),
                                this,
                                &Card::addAttachment);
                connect(add, &QPushButton::clicked, this, [add, menu] {
                    menu->ensurePolished();
                    const int offset = add->isRightToLeft() ? add->width() - menu->sizeHint().width() : 0;
                    auto position = add->mapToGlobal(QPoint(offset, add->height()));
                    if (position.y() + menu->sizeHint().height() > add->screen()->availableGeometry().bottom()) {
                        position.setY(add->mapToGlobal(QPoint()).y() - menu->sizeHint().height());
                    }
                    menu->popup(position);
                });
                m_body->addWidget(add, 0, Qt::AlignLeading);

                const auto moreText = tr("More: Auto-Type, attachments, history, expiry");
                auto* more = new QLabel(QStringLiteral("<a href=\"editor\">%1</a>").arg(moreText.toHtmlEscaped()),
                                        m_bodyWidget);
                more->setObjectName("qaflEditMore");
                more->setAccessibleName(moreText);
                more->setTextInteractionFlags(Qt::LinksAccessibleByKeyboard | Qt::LinksAccessibleByMouse);
                more->setFocusPolicy(Qt::StrongFocus);
                more->setWordWrap(true);
                more->setMinimumHeight(28);
                m_body->addWidget(more);
                m_body->addStretch(1);
                applyColors();
                installThemeRefresh(this, [this] {
                    applyColors();
                    updateStrength();
                });
                connect(more, &QLabel::linkActivated, this, [this] {
                    auto open = m_openFullEditor;
                    const auto database = m_database;
                    if (!m_entry) {
                        return;
                    }
                    if (m_create) {
                        if (!writeFormToEntry(false)) {
                            return;
                        }
                        m_forwardingToFull = true;
                        retire();
                        const QScopedValueRollback forward(forwardingToFullEditor, database);
                        open();
                    } else if (allowLeaving() && m_entry) {
                        const QScopedValueRollback forward(forwardingToFullEditor, database);
                        open();
                    }
                });
                connect(database, &DatabaseWidget::databaseLockRequested, this, &Card::closePopups);
                connect(database, &QObject::destroyed, this, [this, database] {
                    m_retired = true;
                    disconnect(database, nullptr, this, nullptr);
                    qApp->removeEventFilter(this);
                });
                connect(database, &QStackedWidget::currentChanged, this, [this] {
                    if (!m_retired && m_database && !m_database->isEntryViewActive()) {
                        retire();
                    }
                });
                connect(entry, &QObject::destroyed, this, [this] {
                    m_createFinished = true;
                    retire();
                });
                qApp->installEventFilter(this);
                rebuildTabOrder();
            }

            Entry* entry() const
            {
                return m_entry;
            }

            Group* group() const
            {
                return m_group;
            }

            bool isCreating() const
            {
                return m_create;
            }

            void focusTitle()
            {
                m_title->setFocus(Qt::OtherFocusReason);
            }

            QList<QWidget*> focusOrder() const
            {
                QList<QWidget*> order;
                collectTabWidgets(layout(), order);
                return order;
            }

            bool isModified() const
            {
                return m_entry && (m_title->text() != original(EntryAttributes::TitleKey)
                                   || m_username->text() != original(EntryAttributes::UserNameKey)
                                   || m_password->text() != original(EntryAttributes::PasswordKey)
                                   || m_url->text() != original(EntryAttributes::URLKey) || notes() != originalNotes()
                                   || recoveryCodesModified()
                                   || m_tags->tags() != m_originalTags || attributesChanged()
                                   || (m_attachments && *m_attachments != *m_entry->attachments()));
            }

            bool allowLeaving()
            {
                if (m_prompt || m_committing || m_pickingAttachment) {
                    return false;
                }
                if (!isModified()) {
                    retire();
                    return true;
                }

                const auto title = m_originalAttributes.isProtected(EntryAttributes::TitleKey)
                                       ? QString()
                                       : original(EntryAttributes::TitleKey);
                const QString question = title.isEmpty() ? tr("Save changes to this item?")
                                                         : tr("Save changes to %1?").arg(title);
                UnsavedSheet prompt(question, m_database);
                connect(m_database, &DatabaseWidget::databaseLockRequested, &prompt, &QDialog::reject);
                const QScopedValueRollback prompting(m_prompt, true);
                prompt.exec();
                if (prompt.choice() == UnsavedSheet::Choice::Save) {
                    return saveAndClose();
                }
                if (prompt.choice() == UnsavedSheet::Choice::Discard) {
                    retire();
                    return true;
                }
                if (m_lastEditorFocus && !m_retired) {
                    m_lastEditorFocus->setFocus(Qt::OtherFocusReason);
                }
                return false;
            }

            void retire()
            {
                if (m_retired) {
                    return;
                }
                m_retired = true;
                const bool finishCancel = m_create && !m_createFinished && !m_forwardingToFull;
                if (finishCancel) {
                    m_createFinished = true;
                }
                auto finishCb = std::move(m_finishCreate);
                setObjectName({});
                for (auto* child : findChildren<QWidget*>()) {
                    child->setObjectName({});
                }
                if (m_database) {
                    m_database->setProperty(CardProperty, {});
                }
                qApp->removeEventFilter(this);
                hide();
                closePopups();
                for (auto* edit : findChildren<QLineEdit*>()) {
                    edit->setEchoMode(QLineEdit::Password);
                    edit->setText({});
                }
                for (auto* edit : findChildren<QTextEdit*>()) {
                    edit->setPlainText({});
                }
                m_originalAttributes.clear();
                m_hiddenNotes.reset();
                m_hiddenRecovery.reset();
                m_totpDraft.reset();
                if (m_attachments) {
                    m_attachments->clear();
                }
                m_pendingAttachments->clear();
                m_tags->tags({});
                if (m_database) {
                    Layout::showEntryEditor(m_database, nullptr);
                }
                deleteLater();
                if (finishCancel && finishCb) {
                    finishCb(false);
                }
            }

        protected:
            void changeEvent(QEvent* event) override
            {
                QWidget::changeEvent(event);
                if (event->type() == QEvent::StyleChange || event->type() == QEvent::ThemeChange) {
                    applyColors();
                    updateStrength();
                }
            }

            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (m_retired || !isVisible() || m_prompt) {
                    return false;
                }
                auto* widget = qobject_cast<QWidget*>(watched);
                if (event->type() == QEvent::FocusIn && widget && isAncestorOf(widget) && widget->window() == window()) {
                    m_lastEditorFocus = widget;
                    if (m_scroll->isAncestorOf(widget)) {
                        m_scroll->ensureWidgetVisible(widget);
                    }
                }
                if (event->type() != QEvent::ShortcutOverride && event->type() != QEvent::KeyPress) {
                    return false;
                }
                if (!widget || widget->window() != window() || QApplication::activeModalWidget()) {
                    return false;
                }
                const auto* key = static_cast<QKeyEvent*>(event);
                const bool save = key->matches(QKeySequence::Save);
                if (auto* popup = QApplication::activePopupWidget()) {
                    // Ctrl+S still saves while the tag suggestions are open; every other key belongs to the popup.
                    if (!save || !qobject_cast<QAbstractItemView*>(popup)) {
                        return false;
                    }
                    if (event->type() == QEvent::KeyPress) {
                        popup->hide();
                    }
                }
                const bool cancel = key->key() == Qt::Key_Escape && key->modifiers() == Qt::NoModifier;
                const bool next = (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter)
                                  && isAncestorOf(widget) && qobject_cast<QLineEdit*>(widget);
                if (!(save || cancel || next)) {
                    return false;
                }
                event->accept();
                if (event->type() == QEvent::KeyPress) {
                    if (save) {
                        saveAndClose();
                    } else if (cancel) {
                        allowLeaving();
                    } else {
                        focusNextField(widget);
                    }
                }
                return true;
            }

        private:
            struct AttributeRow
            {
                QWidget* widget;
                QString key;
                QLineEdit* name;
                QLineEdit* lineValue;
                QTextEdit* textValue;
                QComboBox* comboValue;
                bool protectedValue;

                QString nameValue() const
                {
                    return name ? name->text().trimmed() : key;
                }

                QString value() const
                {
                    if (lineValue) {
                        return lineValue->text();
                    }
                    if (comboValue) {
                        const QVariant data = comboValue->currentData();
                        return data.isValid() ? data.toString() : comboValue->currentText();
                    }
                    return textValue ? textValue->toPlainText() : QString();
                }
            };

            QString original(const QString& key) const
            {
                return m_originalAttributes.value(key);
            }

            static QPushButton* button(const QString& text, const char* name, QWidget* parent)
            {
                auto* control = new QPushButton(text, parent);
                if (name) {
                    control->setObjectName(QString::fromLatin1(name));
                }
                control->setAccessibleName(text);
                control->setProperty("qaflSecondaryButton", true);
                return control;
            }

            void applyColors()
            {
                if (!isActive()) {
                    m_saveHint->setPalette(QPalette());
                    m_bar->setPalette(QPalette());
                    m_barDivider->setPalette(QPalette());
                    m_bodyWidget->setPalette(QPalette());
                    for (auto* edit : m_bodyWidget->findChildren<QTextEdit*>()) {
                        edit->setStyleSheet({});
                    }
                    return;
                }
                const auto colors = current();
                applySecondaryColor(m_saveHint);
                if (m_scanQrBtn) {
                    m_scanQrBtn->setIcon(icons()->icon(QStringLiteral("qrcode")));
                }
                auto barPalette = m_bar->palette();
                barPalette.setColor(QPalette::Window, QColor(colors.bgSurface));
                barPalette.setColor(QPalette::WindowText, QColor(colors.textPrimary));
                m_bar->setPalette(barPalette);
                auto dividerPalette = m_barDivider->palette();
                dividerPalette.setColor(QPalette::Window, QColor(colors.borderSubtle));
                m_barDivider->setPalette(dividerPalette);
                auto bodyPalette = m_bodyWidget->palette();
                bodyPalette.setColor(QPalette::Window, QColor(colors.bgSurface));
                m_bodyWidget->setPalette(bodyPalette);
                for (auto* label : m_bodyWidget->findChildren<QLabel*>()) {
                    if (label->property("qaflEditFieldLabel").toBool()) {
                        applySecondaryColor(label);
                    }
                }
                const auto editStyle = textEditStyle();
                for (auto* edit : m_bodyWidget->findChildren<QTextEdit*>()) {
                    edit->setStyleSheet(editStyle);
                }
            }

            QLineEdit* line(const QString& label,
                            const char* name,
                            const QString& text,
                            bool ltr = false,
                            QWidget* parent = nullptr)
            {
                auto* edit = new QLineEdit(parent ? parent : m_bodyWidget);
                edit->setObjectName(QString::fromLatin1(name));
                edit->setAccessibleName(label);
                edit->setText(text);
                edit->setCursorPosition(0);
                edit->setMinimumHeight(36);
                if (ltr) {
                    edit->setLayoutDirection(Qt::LeftToRight);
                    edit->setAlignment(Qt::AlignLeft);
                }
                return edit;
            }

            static QString translatedFieldLabel(const QString& key)
            {
                if (key == QLatin1String("Cardholder name")) return tr("Cardholder name");
                if (key == QLatin1String("Card number")) return tr("Card number");
                if (key == QLatin1String("Expiry date")) return tr("Expiry date");
                if (key == QLatin1String("Security code")) return tr("Security code");
                if (key == QLatin1String("PIN")) return tr("PIN");
                if (key == QLatin1String("Network name")) return tr("Network name");
                if (key == QLatin1String("Security type")) return tr("Security type");
                if (key == QLatin1String("Key ID")) return tr("Key ID");
                if (key == QLatin1String("First name")) return tr("First name");
                if (key == QLatin1String("Last name")) return tr("Last name");
                if (key == QLatin1String("Email")) return tr("Email");
                if (key == QLatin1String("Phone")) return tr("Phone");
                if (key == QLatin1String("Address")) return tr("Address");
                if (key == QLatin1String("Date of birth")) return tr("Date of birth");
                if (key == QLatin1String("Account holder")) return tr("Account holder");
                if (key == QLatin1String("Account number")) return tr("Account number");
                if (key == QLatin1String("IBAN")) return tr("IBAN");
                if (key == QLatin1String("SWIFT/BIC")) return tr("SWIFT/BIC");
                if (key == QLatin1String("Full name")) return tr("Full name");
                if (key == QLatin1String("Passport number")) return tr("Passport number");
                if (key == QLatin1String("Country")) return tr("Country");
                if (key == QLatin1String("Issue date")) return tr("Issue date");
                if (key == QLatin1String("Hostname")) return tr("Hostname");
                if (key == QLatin1String("Port")) return tr("Port");
                if (key == QLatin1String("Licensed to")) return tr("Licensed to");
                if (key == QLatin1String("Licence key")) return tr("Licence key");
                if (key == QLatin1String("Version")) return tr("Version");
                return key;
            }

            static QVBoxLayout* field(const QString& text, QWidget* value, QLayout* row)
            {
                auto* layout = new QVBoxLayout;
                layout->setContentsMargins(0, 0, 0, 0);
                layout->setSpacing(4);
                auto* label = new QLabel(text, value->parentWidget());
                label->setProperty("qaflEditFieldLabel", true);
                label->setTextFormat(Qt::PlainText);
                label->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                label->setBuddy(value);
                Type::apply(label, Type::listSecondary);
                applySecondaryColor(label);
                layout->addWidget(label);
                layout->addLayout(row);
                return layout;
            }

            QHBoxLayout* rowFor(QLineEdit* edit, const QString& key, const QString& label)
            {
                auto* row = new QHBoxLayout;
                row->setContentsMargins(0, 0, 0, 0);
                row->addWidget(edit, 1);
                if (m_originalAttributes.isProtected(key)) {
                    addInlineReveal(
                        edit,
                        nullptr,
                        [label] { return tr("Show %1").arg(label); },
                        [label] { return tr("Hide %1").arg(label); });
                }
                return row;
            }

            QLineEdit* standardField(const QString& label, const char* name, const QString& key, bool ltr = false)
            {
                auto* edit = line(label, name, original(key), ltr);
                m_body->addLayout(field(label, edit, rowFor(edit, key, label)));
                return edit;
            }

            bool hasTotpConfigured() const
            {
                if (m_totpDraft) {
                    return m_totpDraft->hasTotp();
                }
                for (const auto& key : m_originalAttributes.customKeys()) {
                    if (isTotpKey(key) && !original(key).isEmpty()) {
                        return true;
                    }
                }
                return false;
            }

            void addTotpSection()
            {
                auto* host = new QWidget(m_bodyWidget);
                host->setObjectName(QStringLiteral("qaflEditTotpRow"));
                auto* col = new QVBoxLayout(host);
                col->setContentsMargins(0, 0, 0, 0);
                col->setSpacing(6);

                auto* row = new QHBoxLayout;
                row->setContentsMargins(0, 0, 0, 0);
                row->setSpacing(8);

                m_totpStatus = new QLabel(host);
                m_totpStatus->setObjectName(QStringLiteral("qaflEditTotpStatus"));
                m_totpStatus->setTextFormat(Qt::PlainText);
                Type::apply(m_totpStatus, Type::body);
                auto* setupBtn = button(tr("Set up"), "qaflEditTotpSetup", host);
                setupBtn->setAutoDefault(false);
                connect(setupBtn, &QPushButton::clicked, this, &Card::openTotp);
                auto* scanQrBtn = button(tr("Scan QR…"), "qaflEditTotpScanQr", host);
                scanQrBtn->setAutoDefault(false);
                scanQrBtn->setIcon(icons()->icon(QStringLiteral("qrcode")));
                scanQrBtn->setIconSize({14, 14});
                m_scanQrBtn = scanQrBtn;
                row->addWidget(m_totpStatus, 1, Qt::AlignVCenter);
                row->addWidget(scanQrBtn, 0, Qt::AlignVCenter);
                row->addWidget(setupBtn, 0, Qt::AlignVCenter);

                m_otpPaste = line(tr("Paste otpauth:// link"), "qaflEditOtpPaste", {}, true, host);
                m_otpPaste->setPlaceholderText(tr("Paste otpauth:// link or setup key"));
                const auto applyOtpString = [this, setupBtn](const QString& raw) -> bool {
                    const QString trimmed = raw.trimmed();
                    if (trimmed.isEmpty()) {
                        return false;
                    }
                    QSharedPointer<Totp::Settings> settings;
                    if (trimmed.startsWith(QLatin1String("otpauth://"), Qt::CaseInsensitive)) {
                        settings = Totp::parseSettings(trimmed);
                    } else if (trimmed.size() >= 16) {
                        settings = Totp::createSettings(trimmed);
                    }
                    if (settings && Totp::checkValidSettings(settings).isEmpty()) {
                        if (!m_totpDraft) {
                            m_totpDraft = std::make_unique<Entry>();
                        }
                        m_totpDraft->setTotp(settings);
                        {
                            const QSignalBlocker b(m_otpPaste);
                            m_otpPaste->clear();
                        }
                        refreshTotpStatus(setupBtn);
                        return true;
                    }
                    return false;
                };
                connect(m_otpPaste, &QLineEdit::textEdited, this, [applyOtpString](const QString& raw) {
                    applyOtpString(raw);
                });
                connect(scanQrBtn, &QPushButton::clicked, this, [this, applyOtpString] {
                    if (auto* top = window()) {
                        if (auto* scanAction = top->findChild<QAction*>(QStringLiteral("qaflActionScanQr"))) {
                            scanAction->setProperty("qaflOtpTarget", QVariant::fromValue(static_cast<QObject*>(m_otpPaste)));
                            scanAction->trigger();
                            return;
                        }
                    }
                    if (const auto* clip = QApplication::clipboard()) {
                        const QString clipText = clip->text().trimmed();
                        if (clipText.startsWith(QLatin1String("otpauth://"), Qt::CaseInsensitive)
                            && applyOtpString(clipText)) {
                            return;
                        }
                    }
                    openTotp();
                });

                col->addLayout(field(tr("One-time code (2FA)"), m_otpPaste, row));
                col->addWidget(m_otpPaste);
                m_body->addWidget(host);
                refreshTotpStatus(setupBtn);
            }

            void refreshTotpStatus(QPushButton* setupBtn)
            {
                const bool active = hasTotpConfigured();
                if (m_totpStatus) {
                    m_totpStatus->setText(active ? tr("2FA code configured") : tr("No 2FA code set up"));
                }
                if (setupBtn) {
                    setupBtn->setText(active ? tr("Change") : tr("Set up"));
                }
            }

            void addRecoverySection()
            {
                const QString key = QString::fromLatin1(Watchtower::RecoveryCodesAttribute);
                const QString existing = original(key);
                auto* host = new QWidget(m_bodyWidget);
                host->setObjectName(QStringLiteral("qaflEditRecoverySection"));
                auto* row = new QHBoxLayout;
                row->setContentsMargins(0, 0, 0, 0);
                row->setSpacing(4);
                const bool maskedInitial = !existing.trimmed().isEmpty();
                m_recoveryEdit = textEdit(tr("Recovery codes"), "qaflEditRecoveryCodes", maskedInitial ? QString() : existing, host);
                row->addWidget(m_recoveryEdit, 1);
                const auto resizeRecovery = [this] {
                    const int lineHeight = m_recoveryEdit->fontMetrics().lineSpacing();
                    m_recoveryEdit->setFixedHeight(qBound(48, (m_recoveryEdit->document()->blockCount() + 1) * lineHeight + 10, 140));
                };
                connect(m_recoveryEdit, &QTextEdit::textChanged, this, resizeRecovery);
                resizeRecovery();

                if (maskedInitial) {
                    auto* show = new GhostButton(host, [this] {
                        const bool visible = !m_recoveryEdit->isReadOnly();
                        return icons()->icon(visible ? QStringLiteral("password-show-on")
                                                     : QStringLiteral("password-show-off"),
                                             true,
                                             QColor(current().textSecondary));
                    });
                    show->setObjectName(QStringLiteral("qaflEditRecoveryReveal"));
                    show->setCheckable(true);
                    const auto initialLabel = tr("Show recovery codes");
                    show->setAccessibleName(initialLabel);
                    show->setToolTip(initialLabel);
                    row->addWidget(show, 0, Qt::AlignTop);
                    m_recoveryEdit->setPlaceholderText(QStringLiteral("••••-••••"));
                    m_recoveryEdit->setReadOnly(true);
                    show->refreshIcon();
                    connect(show, &QToolButton::toggled, this, [this, show, key](bool visible) {
                        if (visible) {
                            m_recoveryEdit->setPlainText(m_hiddenRecovery ? *m_hiddenRecovery : original(key));
                        } else {
                            m_hiddenRecovery = m_recoveryEdit->toPlainText();
                            m_recoveryEdit->setPlainText({});
                        }
                        m_recoveryEdit->setReadOnly(!visible);
                        show->refreshIcon();
                        const auto label = visible ? tr("Hide recovery codes") : tr("Show recovery codes");
                        show->setAccessibleName(label);
                        show->setToolTip(label);
                    });
                } else {
                    m_recoveryEdit->setPlaceholderText(tr("One backup/recovery code per line"));
                }
                auto* box = new QVBoxLayout(host);
                box->setContentsMargins(0, 0, 0, 0);
                box->addLayout(field(tr("Recovery codes"), m_recoveryEdit, row));
                m_body->addWidget(host);
            }

            QString recoveryRaw() const
            {
                if (!m_recoveryEdit) {
                    return {};
                }
                const QString key = QString::fromLatin1(Watchtower::RecoveryCodesAttribute);
                return m_recoveryEdit->isReadOnly() ? (m_hiddenRecovery ? *m_hiddenRecovery : original(key))
                                                    : m_recoveryEdit->toPlainText();
            }

            bool recoveryCodesModified() const
            {
                if (!m_recoveryEdit) {
                    return false;
                }
                const QString key = QString::fromLatin1(Watchtower::RecoveryCodesAttribute);
                const auto orig = Watchtower::serializeRecoveryCodes(Watchtower::parseRecoveryCodes(original(key)));
                const auto curr = Watchtower::serializeRecoveryCodes(Watchtower::parseRecoveryCodes(recoveryRaw()));
                return orig != curr;
            }

            static GhostButton* addInlineReveal(QLineEdit* edit,
                                                const char* objectName,
                                                std::function<QString()> showLabel,
                                                std::function<QString()> hideLabel)
            {
                edit->setEchoMode(QLineEdit::Password);
                auto* reveal = new GhostButton(edit, [edit] {
                    const bool visible = edit->echoMode() == QLineEdit::Normal;
                    return icons()->icon(visible ? QStringLiteral("password-show-on")
                                                 : QStringLiteral("password-show-off"),
                                         true,
                                         QColor(current().textSecondary));
                });
                if (objectName) {
                    reveal->setObjectName(QString::fromLatin1(objectName));
                }
                reveal->setCheckable(true);
                const auto updateLabels = [reveal, showLabel = std::move(showLabel), hideLabel = std::move(hideLabel)](bool visible) {
                    const QString text = visible ? hideLabel() : showLabel();
                    reveal->setAccessibleName(text);
                    reveal->setToolTip(text);
                };
                updateLabels(false);
                InlineButtons::of(edit)->add(reveal);
                connect(reveal, &QToolButton::toggled, edit, [reveal, edit, updateLabels](bool visible) {
                    edit->setEchoMode(visible ? QLineEdit::Normal : QLineEdit::Password);
                    reveal->refreshIcon();
                    updateLabels(visible);
                });
                return reveal;
            }

            QTextEdit* textEdit(const QString& label, const char* name, const QString& text, QWidget* parent = nullptr)
            {
                auto* edit = new QTextEdit(parent ? parent : m_bodyWidget);
                edit->setObjectName(QString::fromLatin1(name));
                edit->setAccessibleName(label);
                edit->setAcceptRichText(false);
                edit->setTabChangesFocus(true);
                edit->setPlainText(text);
                edit->setStyleSheet(textEditStyle());
                return edit;
            }

            void addNotes(int minHeight = 54)
            {
                auto* row = new QHBoxLayout;
                row->setContentsMargins(0, 0, 0, 0);
                row->setSpacing(4);
                const bool protectedNotes = m_originalAttributes.isProtected(EntryAttributes::NotesKey);
                m_notes = textEdit(tr("Notes"), "qaflEditNotes", protectedNotes ? QString() : originalNotes());
                row->addWidget(m_notes, 1);
                const auto resizeNotes = [this, minHeight] {
                    const int lineHeight = m_notes->fontMetrics().lineSpacing();
                    m_notes->setFixedHeight(qBound(minHeight, (m_notes->document()->blockCount() + 1) * lineHeight + 10, 220));
                };
                connect(m_notes, &QTextEdit::textChanged, this, resizeNotes);
                resizeNotes();
                if (protectedNotes) {
                    auto* show = new GhostButton(m_notes->parentWidget(), [this] {
                        const bool visible = !m_notes->isReadOnly();
                        return icons()->icon(visible ? QStringLiteral("password-show-on")
                                                     : QStringLiteral("password-show-off"),
                                             true,
                                             QColor(current().textSecondary));
                    });
                    show->setCheckable(true);
                    const auto initialLabel = tr("Show %1").arg(tr("Notes"));
                    show->setAccessibleName(initialLabel);
                    show->setToolTip(initialLabel);
                    row->addWidget(show, 0, Qt::AlignTop);
                    m_notes->setPlaceholderText(QStringLiteral("••••••"));
                    m_notes->setReadOnly(true);
                    show->refreshIcon();
                    connect(show, &QToolButton::toggled, this, [this, show](bool visible) {
                        if (visible) {
                            m_notes->setPlainText(m_hiddenNotes ? *m_hiddenNotes : originalNotes());
                        } else {
                            m_hiddenNotes = m_notes->toPlainText();
                            m_notes->setPlainText({});
                        }
                        m_notes->setReadOnly(!visible);
                        show->refreshIcon();
                        const auto label = (visible ? tr("Hide %1") : tr("Show %1")).arg(tr("Notes"));
                        show->setAccessibleName(label);
                        show->setToolTip(label);
                    });
                }
                m_body->addLayout(field(tr("Notes"), m_notes, row));
            }

            QString originalNotes() const
            {
                auto value = original(EntryAttributes::NotesKey);
                return value.replace(QStringLiteral("\r\n"), QStringLiteral("\n")).replace(u'\r', u'\n');
            }

            QString notes() const
            {
                return m_notes->isReadOnly() ? (m_hiddenNotes ? *m_hiddenNotes : originalNotes())
                                            : m_notes->toPlainText();
            }

            void addAttribute(const QString& key, const QString& value, bool protect, bool newField, bool useSecurityCombo = false)
            {
                auto* widget = new QWidget(m_attributesHost);
                auto* fields = new QVBoxLayout(widget);
                fields->setContentsMargins(0, 0, 0, 0);
                fields->setSpacing(4);
                auto* valueRow = new QHBoxLayout;
                valueRow->setContentsMargins(0, 0, 0, 0);
                valueRow->setSpacing(4);
                QLineEdit* name = nullptr;
                if (newField) {
                    name = line(tr("Field name"), "qaflEditAttributeName", key, false, widget);
                    fields->addWidget(name);
                }
                const QString displayKey = newField ? key : translatedFieldLabel(key);
                const auto fieldName = [name, displayKey] { return name ? name->text().trimmed() : displayKey; };
                QLineEdit* lineValue = nullptr;
                QTextEdit* textValue = nullptr;
                QComboBox* comboValue = nullptr;
                QWidget* valueWidget = nullptr;
                GhostButton* reveal = nullptr;
                if (useSecurityCombo) {
                    comboValue = new QComboBox(widget);
                    comboValue->setObjectName(QStringLiteral("qaflEditWifiSecurity"));
                    comboValue->setAccessibleName(displayKey);
                    comboValue->setMinimumHeight(36);
                    if (!m_create && !m_originalAttributes.contains(key)) {
                        comboValue->addItem(QString(), QString());
                    }
                    comboValue->addItem(QStringLiteral("WPA3"), QStringLiteral("WPA3"));
                    comboValue->addItem(QStringLiteral("WPA2"), QStringLiteral("WPA2"));
                    comboValue->addItem(QStringLiteral("WEP"), QStringLiteral("WEP"));
                    comboValue->addItem(tr("Open"), QStringLiteral("Open"));
                    const QString clean = value.trimmed();
                    if (!clean.isEmpty()) {
                        const int idx = comboValue->findData(clean, Qt::UserRole, Qt::MatchFixedString);
                        if (idx >= 0) {
                            comboValue->setCurrentIndex(idx);
                        } else {
                            comboValue->insertItem(0, clean, clean);
                            comboValue->setCurrentIndex(0);
                        }
                    } else if (m_create) {
                        comboValue->setCurrentIndex(0);
                    }
                    valueWidget = comboValue;
                    valueRow->addWidget(comboValue, 1);
                } else if (protect || !value.contains(u'\n')) {
                    lineValue = line(displayKey.isEmpty() ? tr("Field value") : displayKey,
                                     "qaflEditAttributeValue",
                                     value,
                                     false,
                                     widget);
                    valueWidget = lineValue;
                    valueRow->addWidget(lineValue, 1);
                    if (protect) {
                        Type::apply(lineValue, Type::fieldValueMono);
                        reveal = addInlineReveal(
                            lineValue,
                            "qaflEditAttributeReveal",
                            [fieldName] {
                                const auto currentName = fieldName();
                                return tr("Show %1").arg(currentName.isEmpty() ? tr("Field value") : currentName);
                            },
                            [fieldName] {
                                const auto currentName = fieldName();
                                return tr("Hide %1").arg(currentName.isEmpty() ? tr("Field value") : currentName);
                            });
                    }
                } else {
                    textValue = textEdit(tr("Field value"), "qaflEditAttributeValue", value, widget);
                    textValue->setFixedHeight(54);
                    valueWidget = textValue;
                    valueRow->addWidget(textValue, 1);
                }
                if (newField || !m_templateFields.contains(key)) {
                    auto* remove = new GhostButton(widget, [] {
                        return icons()->icon(QStringLiteral("trash"), true, QColor(current().textSecondary));
                    });
                    remove->setObjectName(QStringLiteral("qaflEditRemoveAttribute"));
                    const auto updateActionNames = [remove, reveal, fieldName] {
                        const auto currentName = fieldName();
                        const auto removeLabel =
                            currentName.isEmpty() ? tr("Remove field") : tr("Remove %1").arg(currentName);
                        remove->setAccessibleName(removeLabel);
                        remove->setToolTip(removeLabel);
                        if (reveal) {
                            const auto target = currentName.isEmpty() ? tr("Field value") : currentName;
                            const auto label = (reveal->isChecked() ? tr("Hide %1") : tr("Show %1")).arg(target);
                            reveal->setAccessibleName(label);
                            reveal->setToolTip(label);
                        }
                    };
                    updateActionNames();
                    if (name) {
                        connect(name, &QLineEdit::textChanged, remove, updateActionNames);
                    }
                    valueRow->addWidget(remove, 0, textValue ? Qt::AlignTop : Qt::AlignVCenter);
                    connect(remove, &QToolButton::clicked, this, [this, widget, lineValue, textValue] {
                        m_rows.removeIf([widget](const AttributeRow& row) { return row.widget == widget; });
                        widget->hide();
                        if (lineValue) {
                            lineValue->setText({});
                        }
                        if (textValue) {
                            textValue->setPlainText({});
                        }
                        m_attributesHost->setVisible(!m_rows.isEmpty());
                        widget->deleteLater();
                        rebuildTabOrder();
                    });
                }
                if (newField) {
                    fields->addLayout(valueRow);
                } else {
                    fields->addLayout(field(displayKey, valueWidget, valueRow));
                }
                m_attributes->addWidget(widget);
                m_rows.append({widget, key, name, lineValue, textValue, comboValue, protect});
                m_attributesHost->show();
                if (name) {
                    rebuildTabOrder();
                    name->setFocus(Qt::OtherFocusReason);
                    name->selectAll();
                    m_scroll->ensureWidgetVisible(name);
                }
            }

            void addNewAttribute(const QString& label, bool protect)
            {
                QString key = label;
                for (int suffix = 2; !nameAvailable(key); ++suffix) {
                    key = tr("%1 %2").arg(label).arg(suffix);
                }
                addAttribute(key, {}, protect, true);
            }

            bool nameAvailable(const QString& key) const
            {
                return !m_originalAttributes.contains(key)
                       && std::none_of(m_rows.cbegin(), m_rows.cend(), [&key](const AttributeRow& row) {
                              return row.nameValue() == key;
                          });
            }

            bool attributesChanged() const
            {
                int originalCount = 0;
                for (const auto& key : Layout::visibleCustomAttributes(&m_originalAttributes)) {
                    if (isTotpKey(key)) {
                        if (m_totpDraft && (m_totpDraft->attributes()->contains(key) != m_originalAttributes.contains(key)
                                            || m_totpDraft->attributes()->value(key) != original(key))) {
                            return true;
                        }
                    } else if (!(m_recoveryEdit && key == QLatin1String(Watchtower::RecoveryCodesAttribute))) {
                        ++originalCount;
                    }
                }
                if (m_totpDraft) {
                    for (const auto& key : m_totpDraft->attributes()->customKeys()) {
                        if (isTotpKey(key) && !m_originalAttributes.contains(key)) {
                            return true;
                        }
                    }
                }
                int presentRows = 0;
                for (const auto& row : m_rows) {
                    if (row.name) {
                        return true;
                    }
                    const bool existed = m_originalAttributes.contains(row.key);
                    if (existed) {
                        ++presentRows;
                    }
                    auto value = original(row.key);
                    if (row.textValue) {
                        value.replace(QStringLiteral("\r\n"), QStringLiteral("\n")).replace(u'\r', u'\n');
                    }
                    if (existed ? (row.value() != value) : !row.value().isEmpty()) {
                        return true;
                    }
                }
                return originalCount != presentRows;
            }

            bool collectAttributes(EntryAttributes& attributes)
            {
                attributes.copyDataFrom(&m_originalAttributes);
                for (const auto& key : Layout::visibleCustomAttributes(&attributes)) {
                    if (!isTotpKey(key) || m_totpDraft) {
                        attributes.remove(key);
                    }
                }
                if (m_totpDraft) {
                    const auto* totp = m_totpDraft->attributes();
                    for (const auto& key : totp->customKeys()) {
                        if (isTotpKey(key)) {
                            attributes.set(key, totp->value(key), totp->isProtected(key));
                        }
                    }
                }
                if (m_recoveryEdit) {
                    const QString recoveryKey = QString::fromLatin1(Watchtower::RecoveryCodesAttribute);
                    const auto items = Watchtower::parseRecoveryCodes(recoveryRaw());
                    if (items.isEmpty()) {
                        attributes.remove(recoveryKey);
                    } else {
                        attributes.set(recoveryKey, Watchtower::serializeRecoveryCodes(items), true);
                    }
                }
                for (const auto& row : m_rows) {
                    const auto key = row.nameValue();
                    if (row.name && (key.isEmpty() || attributes.contains(key)
                                     || EntryAttributes::isDefaultAttribute(key)
                                     || EntryAttributes::isPasskeyAttribute(key) || isTotpKey(key)
                                     || key == NewItem::TypeAttribute)) {
                        row.name->setFocus(Qt::OtherFocusReason);
                        m_scroll->ensureWidgetVisible(row.name);
                        QMessageBox::warning(this, tr("Field name"), tr("Enter a unique field name."));
                        return false;
                    }
                    auto value = row.value();
                    if (row.textValue && !row.textValue->document()->isModified()) {
                        value = original(row.key);
                    }
                    if (!row.name && !m_create && !m_originalAttributes.contains(key) && value.isEmpty()) {
                        continue;
                    }
                    attributes.set(key, value, row.protectedValue);
                }
                return true;
            }

            bool writeFormToEntry(bool commitUpdate)
            {
                EntryAttributes attributes;
                if (!collectAttributes(attributes) || !m_entry || m_retired) {
                    return false;
                }
                static const QRegularExpression newline(QStringLiteral("(?:\\r?\\n|\\r)"));
                auto tags = m_tags->tags();
                auto* entry = m_entry.data();
                Layout::preserveFavoriteTag(entry, tags);
                tags.removeDuplicates();
                if (commitUpdate) {
                    entry->beginUpdate();
                }
                entry->attributes()->copyCustomKeysFrom(&attributes);
                if (m_attachments) {
                    entry->attachments()->copyDataFrom(m_attachments.get());
                }
                entry->setTitle(m_title->text().replace(newline, QStringLiteral(" ")));
                entry->setUsername(m_username->text().replace(newline, QStringLiteral(" ")));
                entry->setUrl(m_url->text().replace(newline, QStringLiteral(" ")));
                entry->setPassword(m_password->text());
                entry->setTags(tags.join(u';'));
                entry->setNotes(notes());
                if (commitUpdate) {
                    const bool changed = entry->endUpdate();
                    if (changed && m_database->isSearchActive() && m_database->currentSelectedEntry() == entry) {
                        m_database->setProperty(PreserveSearchProperty, true);
                    }
                }
                return true;
            }

            bool saveAndClose()
            {
                if (m_retired || m_committing || !m_entry) {
                    return false;
                }
                if (!m_create && !isModified()) {
                    retire();
                    return true;
                }
                const QScopedValueRollback committing(m_committing, true);
                if (!writeFormToEntry(true)) {
                    return false;
                }
                if (m_create && !m_createFinished) {
                    m_createFinished = true;
                    auto finishCb = std::move(m_finishCreate);
                    retire();
                    if (finishCb) {
                        finishCb(true);
                    }
                    return true;
                }
                retire();
                return true;
            }

            void updateStrength()
            {
                const auto value = m_password->text();
                const auto colors = current();
                if (value.isEmpty()) {
                    m_strength->setValue(0);
                    m_strength->setColor(colors.danger);
                    m_strengthLabel->clear();
                    m_strengthLabel->hide();
                    if (m_siteHint) {
                        m_siteHint->hide();
                    }
                    return;
                }
                const auto strength = Watchtower::strengthOf(PasswordHealth(value));
                int level = 1;
                QString word;
                QRgb color = colors.danger;
                switch (strength) {
                case Watchtower::Strength::VeryWeak:
                    level = 1;
                    word = tr("Very weak");
                    color = colors.danger;
                    break;
                case Watchtower::Strength::Weak:
                    level = 2;
                    word = tr("Weak");
                    color = colors.danger;
                    break;
                case Watchtower::Strength::Good:
                    level = 3;
                    word = tr("Good");
                    color = colors.accent;
                    break;
                case Watchtower::Strength::Excellent:
                    level = 4;
                    word = tr("Excellent");
                    color = colors.accent;
                    break;
                }
                m_strength->setValue(level);
                m_strength->setColor(color);
                m_strengthLabel->setText(word);
                auto palette = m_strengthLabel->palette();
                palette.setColor(QPalette::All, QPalette::WindowText, QColor(color));
                m_strengthLabel->setPalette(palette);
                m_strengthLabel->show();
                updateSiteHint();
            }

            void updateSiteHint()
            {
                if (!m_siteHint || !m_url || !m_password) {
                    return;
                }
                const QString value = m_password->text();
                if (value.isEmpty()) {
                    m_siteHint->hide();
                    return;
                }
                const QUrl parsed = Watchtower::websiteUrl(m_url->text());
                if (!parsed.isValid()) {
                    m_siteHint->hide();
                    return;
                }
                QString host = parsed.host().toLower();
                if (host.startsWith(QLatin1String("www."))) {
                    host.remove(0, 4);
                }
                auto hasUpper = std::any_of(value.cbegin(), value.cend(), [](QChar c) { return c.isUpper(); });
                auto hasLower = std::any_of(value.cbegin(), value.cend(), [](QChar c) { return c.isLower(); });
                auto hasDigit = std::any_of(value.cbegin(), value.cend(), [](QChar c) { return c.isDigit(); });
                auto hasSymbol = std::any_of(value.cbegin(), value.cend(), [](QChar c) { return !c.isLetterOrNumber(); });

                struct SiteRule
                {
                    const char* domain;
                    const char* label;
                    std::function<bool()> matches;
                };
                const SiteRule rules[] = {
                    {"apple.com", "Apple", [&] { return value.size() >= 8 && value.size() <= 64 && hasUpper && hasLower && hasDigit; }},
                    {"icloud.com", "Apple", [&] { return value.size() >= 8 && value.size() <= 64 && hasUpper && hasLower && hasDigit; }},
                    {"paypal.com", "PayPal", [&] { return value.size() >= 8 && value.size() <= 20 && (hasDigit || hasSymbol); }},
                    {"github.com", "GitHub", [&] { return value.size() >= 15 || (value.size() >= 8 && hasLower && hasDigit); }},
                    {"microsoft.com", "Microsoft", [&] { return value.size() >= 8 && (int(hasUpper) + int(hasLower) + int(hasDigit) + int(hasSymbol)) >= 2; }},
                    {"live.com", "Microsoft", [&] { return value.size() >= 8 && (int(hasUpper) + int(hasLower) + int(hasDigit) + int(hasSymbol)) >= 2; }},
                    {"outlook.com", "Microsoft", [&] { return value.size() >= 8 && (int(hasUpper) + int(hasLower) + int(hasDigit) + int(hasSymbol)) >= 2; }},
                    {"google.com", "Google", [&] { return value.size() >= 8; }},
                    {"gmail.com", "Google", [&] { return value.size() >= 8; }},
                };
                for (const auto& rule : rules) {
                    const QLatin1String dom(rule.domain);
                    if (host == dom || host.endsWith(QLatin1Char('.') + dom)) {
                        const bool ok = rule.matches();
                        m_siteHint->setText(ok ? tr("Fits %1 password rules").arg(QLatin1String(rule.label))
                                               : tr("May not meet %1 minimum length or character rules").arg(QLatin1String(rule.label)));
                        applySecondaryColor(m_siteHint);
                        m_siteHint->show();
                        return;
                    }
                }
                m_siteHint->hide();
            }

            void openGenerator()
            {
                auto* generator = PasswordGeneratorWidget::popupGenerator(this);
                m_generator = generator;
                generator->setPasswordVisible(false);
                generator->setPasswordLength(m_password->text().size());
                connect(generator, &PasswordGeneratorWidget::appliedPassword, this, [this](const QString& password) {
                    m_password->setText(password);
                    m_password->setCursorPosition(0);
                });
                connect(generator, &PasswordGeneratorWidget::closed, this, [this, generator] {
                    if (auto* field = generator->findChild<PasswordWidget*>(QStringLiteral("editNewPassword"))) {
                        field->setShowPassword(false);
                        field->clear();
                    }
                    generator->hide();
                    m_generator.clear();
                });
            }

            void openTotp()
            {
                if (!m_totpDraft) {
                    m_totpDraft = std::make_unique<Entry>();
                    for (const auto& key : m_originalAttributes.customKeys()) {
                        if (isTotpKey(key)) {
                            m_totpDraft->attributes()->set(key, original(key), m_originalAttributes.isProtected(key));
                        }
                    }
                }
                // The upstream dialog uses these values to label the OTP URI.
                if (!m_originalAttributes.isProtected(EntryAttributes::TitleKey)) {
                    m_totpDraft->setTitle(m_title->text());
                }
                if (!m_originalAttributes.isProtected(EntryAttributes::UserNameKey)) {
                    m_totpDraft->setUsername(m_username->text());
                }
                auto* dialog = new TotpSetupDialog(this, m_totpDraft.get());
                m_totpDialog = dialog;
                if (auto* seed = dialog->findChild<QLineEdit*>(QStringLiteral("seedEdit"))) {
                    seed->setEchoMode(QLineEdit::Password);
                    connect(dialog, &QDialog::finished, seed, [seed] { seed->setText({}); });
                }
                dialog->open();
            }

            void addAttachment()
            {
                if (!m_attachments) {
                    m_attachments = std::make_unique<EntryAttachments>();
                    m_attachments->copyDataFrom(m_entry->attachments());
                }
                auto* picker = new EntryAttachmentsWidget(this);
                picker->hide();
                picker->linkAttachments(m_attachments.get());
                connect(picker, &EntryAttachmentsWidget::errorOccurred, this, [this](const QString& error) {
                    QMessageBox::warning(this, tr("Attach a file"), error);
                });
                const QScopedValueRollback picking(m_pickingAttachment, true);
                QMetaObject::invokeMethod(picker, "insertAttachments");
                delete picker;
                if (m_entry && !m_retired && *m_attachments != *m_entry->attachments()) {
                    m_pendingAttachments->setText(tr("Attachments will be saved with this item."));
                    m_pendingAttachments->show();
                }
            }

            void closePopups()
            {
                if (m_generator) {
                    m_generator->close();
                }
                if (m_totpDialog) {
                    m_totpDialog->close();
                }
            }

            void rebuildTabOrder()
            {
                const auto order = focusOrder();
                for (int index = 1; index < order.size(); ++index) {
                    QWidget::setTabOrder(order[index - 1], order[index]);
                }
            }

            void collectTabWidgets(QLayout* layout, QList<QWidget*>& order) const
            {
                for (int index = 0; index < layout->count(); ++index) {
                    auto* item = layout->itemAt(index);
                    if (auto* nested = item->layout()) {
                        collectTabWidgets(nested, order);
                    } else if (auto* widget = item->widget()) {
                        if (widget == m_scroll) {
                            collectTabWidgets(m_body, order);
                        } else if (widget->focusPolicy() & Qt::TabFocus) {
                            order.append(widget);
                            if (qobject_cast<QLineEdit*>(widget)) {
                                for (auto* child : widget->findChildren<QToolButton*>(QString(),
                                                                                       Qt::FindDirectChildrenOnly)) {
                                    if (child->focusPolicy() & Qt::TabFocus) {
                                        order.append(child);
                                    }
                                }
                            }
                        } else if (widget->layout()) {
                            collectTabWidgets(widget->layout(), order);
                        }
                    }
                }
            }

            void focusNextField(QWidget* current)
            {
                QList<QWidget*> order;
                collectTabWidgets(m_body, order);
                for (int index = order.indexOf(current) + 1; index < order.size(); ++index) {
                    auto* next = order[index];
                    if (next->isVisibleTo(this) && (qobject_cast<QLineEdit*>(next) || qobject_cast<QTextEdit*>(next)
                                                    || next == m_tags)) {
                        next->setFocus(Qt::TabFocusReason);
                        m_scroll->ensureWidgetVisible(next);
                        return;
                    }
                }
                focusTitle();
            }

            DatabaseWidget* const m_database;
            const QPointer<Entry> m_entry;
            const QPointer<Group> m_group;
            const std::function<void()> m_openFullEditor;
            std::function<void(bool)> m_finishCreate;
            const bool m_create = false;
            bool m_createFinished = false;
            bool m_forwardingToFull = false;
            EntryAttributes m_originalAttributes;
            const QStringList m_originalTags;
            const QStringList m_templateFields;
            std::optional<QString> m_hiddenNotes;
            std::optional<QString> m_hiddenRecovery;
            std::unique_ptr<Entry> m_totpDraft;
            std::unique_ptr<EntryAttachments> m_attachments;
            QPointer<PasswordGeneratorWidget> m_generator;
            QPointer<TotpSetupDialog> m_totpDialog;
            QPointer<QWidget> m_lastEditorFocus;
            QList<AttributeRow> m_rows;
            QWidget* m_bar = nullptr;
            QWidget* m_barDivider = nullptr;
            QLabel* m_saveHint = nullptr;
            QScrollArea* m_scroll = nullptr;
            QWidget* m_bodyWidget = nullptr;
            QVBoxLayout* m_body = nullptr;
            QWidget* m_websiteFieldHost = nullptr;
            QWidget* m_usernameFieldHost = nullptr;
            QWidget* m_passwordFieldHost = nullptr;
            QLabel* m_totpStatus = nullptr;
            QLineEdit* m_otpPaste = nullptr;
            QTextEdit* m_recoveryEdit = nullptr;
            QWidget* m_attributesHost = nullptr;
            QVBoxLayout* m_attributes = nullptr;
            QLineEdit* m_title = nullptr;
            QLineEdit* m_username = nullptr;
            QLineEdit* m_password = nullptr;
            QLineEdit* m_url = nullptr;
            QTextEdit* m_notes = nullptr;
            EditTags* m_tags = nullptr;
            StrengthBar* m_strength = nullptr;
            QLabel* m_strengthLabel = nullptr;
            QLabel* m_siteHint = nullptr;
            QLabel* m_pendingAttachments = nullptr;
            QPointer<QPushButton> m_scanQrBtn;
            QTimer m_strengthTimer;
            bool m_typingStrengthDebounce = false;
            bool m_prompt = false;
            bool m_retired = false;
            bool m_committing = false;
            bool m_pickingAttachment = false;
            bool m_autoTitle = false;
        };

        Card* editor(const DatabaseWidget* database)
        {
            return database ? static_cast<Card*>(database->property(CardProperty).value<QObject*>()) : nullptr;
        }
    }

    void styleFullEditor(EditWidget* editor)
    {
        if (!isActive()) {
            return;
        }

        if (!editor->property("qaflFullEditor").toBool()) {
            editor->setProperty("qaflFullEditor", true);
            const auto categories = editor->findChild<QListWidget*>("categoryList");
            SettingsPages::configureCategoryList(categories);
            SettingsPages::updateSidebarWidth(categories);
            SettingsPages::polishUpstreamWidgets(editor);
            auto headline = editor->headlineLabel();
            headline->setWordWrap(true);
            headline->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            headline->setAlignment(QStyle::visualAlignment(editor->layoutDirection(), Qt::AlignLeading)
                                   | Qt::AlignVCenter);

            if (const auto main = editor->findChild<QScrollArea*>("EditEntryWidgetMain")) {
                main->widget()->setMaximumWidth(820);
                main->setAlignment(Qt::AlignLeading | Qt::AlignTop);
            }
            if (const auto notes = editor->findChild<QPlainTextEdit*>("notesEdit")) {
                notes->setMaximumHeight(224);
                if (const auto form = qobject_cast<QGridLayout*>(notes->parentWidget()->layout())) {
                    form->setRowStretch(form->rowCount(), 1);
                }
            }
            for (const auto* name : {"notesEdit", "attributesEdit"}) {
                if (const auto field = editor->findChild<QAbstractScrollArea*>(QLatin1String(name))) {
                    SettingsPages::styleProperty(field, "qaflEditorField", true);
                }
            }
        }

        // Hide the redundant Apply button and unify terminology with the in-place editor.
        editor->showApplyButton(false);
        if (auto* buttons = editor->findChild<QDialogButtonBox*>(QStringLiteral("buttonBox"))) {
            if (auto* apply = buttons->button(QDialogButtonBox::Apply)) {
                apply->hide();
            }
        }
        if (auto* urlLabel = editor->findChild<QLabel*>(QStringLiteral("urlLabel"))) {
            urlLabel->setText(QCoreApplication::translate("Qafl::Edit::Card", "&Website:"));
        }
        if (auto* exclude = editor->findChild<QCheckBox*>(QStringLiteral("excludeReportsCheckBox"))) {
            exclude->setText(QCoreApplication::translate("Qafl::Edit::Card", "Exclude from Safety check"));
        }
        if (auto* attrsBox = editor->findChild<QGroupBox*>(QStringLiteral("attributesBox"))) {
            attrsBox->setTitle(QCoreApplication::translate("Qafl::Edit::Card", "Extra fields"));
        }

        // The standard buttons are recreated when the editor switches to or from history.
        SettingsPages::configureDialogChrome(editor);
    }

    void openFullEditor(DatabaseWidget* database, EditEntryWidget::Page page)
    {
        if (!database || database->isLocked() || !allowLeaving(database)) {
            return;
        }
        const QScopedValueRollback forward(forwardingToFullEditor, database);
        database->switchToEntryEdit();
        if (auto* editor = database->findChild<EditEntryWidget*>(QStringLiteral("editEntryWidget"))) {
            if (editor->isVisible()) {
                editor->switchToPage(page);
            }
        }
    }

    bool beginInPlace(DatabaseWidget* database,
                      Entry* entry,
                      std::function<void()> openFullEditor,
                      bool create,
                      std::function<void(bool)> finishCreate)
    {
        if (forwardingToFullEditor == database || !database->isEntryViewActive()) {
            return false;
        }
        if (auto* card = editor(database)) {
            if (card->entry() == entry) {
                card->focusTitle();
                return true;
            }
            if (!card->allowLeaving()) {
                return true;
            }
        }
        if (!create) {
            database->entryView()->setCurrentEntry(entry);
            if (database->currentSelectedEntry() != entry) {
                return false;
            }
        }
        if (auto* host = Layout::entryEditorHost(database, entry, create)) {
            auto* card = new Card(database, host, entry, std::move(openFullEditor), create, std::move(finishCreate));
            database->setProperty(CardProperty, QVariant::fromValue(static_cast<QObject*>(card)));
            Layout::showEntryEditor(database, card);
            card->focusTitle();
            return true;
        }
        return false;
    }

    bool isEditing(const DatabaseWidget* database)
    {
        return editor(database);
    }

    bool isModified(const DatabaseWidget* database)
    {
        const auto* card = editor(database);
        return card && card->isModified();
    }

    bool deferSearchRefresh(DatabaseWidget* database)
    {
        const bool preserveSelection = database->property(PreserveSearchProperty).toBool();
        if (preserveSelection) {
            database->setProperty(PreserveSearchProperty, {});
        }
        return isEditing(database) || preserveSelection;
    }

    QList<QWidget*> focusOrder(const DatabaseWidget* database)
    {
        auto* card = editor(database);
        return card ? card->focusOrder() : QList<QWidget*>{};
    }

    bool allowLeaving(DatabaseWidget* database)
    {
        auto* card = editor(database);
        return !card || card->allowLeaving();
    }

    bool allowEntrySelection(DatabaseWidget* database, Entry* entry)
    {
        auto* card = editor(database);
        if (!card || entry == card->entry()) {
            return true;
        }
        if (!card->entry() || card->allowLeaving()) {
            return true;
        }
        auto* view = database->entryView();
        const QSignalBlocker blocked(view->selectionModel());
        if (card->isCreating()) {
            view->clearSelection();
        } else {
            view->setCurrentEntry(card->entry());
        }
        view->viewport()->update();
        return false;
    }

    bool allowGroupSelection(DatabaseWidget* database)
    {
        auto* card = editor(database);
        if (!card) {
            return true;
        }
        if (database->currentGroup() != card->group() && card->allowLeaving()) {
            return true;
        }
        auto* view = database->groupView();
        const QSignalBlocker blocked(view->selectionModel());
        view->setCurrentGroup(card->group());
        view->viewport()->update();
        return false;
    }

    bool allowSettings(DatabaseWidget* database, MainWindow* window)
    {
        if (allowLeaving(database)) {
            return true;
        }
        if (auto* action = window->findChild<QAction*>(QStringLiteral("actionSettings"))) {
            const QSignalBlocker blocker(action);
            action->setChecked(false);
        }
        return false;
    }

    void clear(DatabaseWidget* database)
    {
        database->setProperty(PreserveSearchProperty, {});
        if (auto* card = editor(database)) {
            card->retire();
        }
    }
}
