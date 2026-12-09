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

#include "gui/qafl/shell/QaflCockpit.h"
#include "gui/styles/qafl/QaflMetrics.h"

#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflType.h"
#include "gui/qafl/safety/QaflWatchtower.h"
#include "core/Entry.h"
#include "core/PasswordGenerator.h"
#include "gui/Clipboard.h"
#include "gui/DatabaseWidget.h"
#include "gui/Icons.h"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QDialog>
#include <QEvent>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QStyle>
#include <QVBoxLayout>

namespace Qafl::Cockpit
{
    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::Cockpit)
        };

        QRgb syntaxColorFor(QChar ch, const Tokens& colors)
        {
            if (ch.isLetter()) {
                return colors.pwLetter;
            }
            if (ch.isDigit()) {
                return colors.pwDigit;
            }
            return colors.pwSymbol;
        }

        void applyLabelColor(QLabel* label, QRgb color)
        {
            auto palette = label->palette();
            const QColor fg(color);
            if (palette.color(QPalette::WindowText) != fg) {
                palette.setColor(QPalette::All, QPalette::WindowText, fg);
                label->setPalette(palette);
            }
        }

        class LegendDot final : public QWidget
        {
        public:
            LegendDot(QRgb color, QWidget* parent)
                : QWidget(parent)
                , m_color(color)
            {
                setFixedSize(Metrics::s(8), Metrics::s(8));
            }

            void setColor(QRgb color)
            {
                m_color = color;
                update();
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                painter.setPen(Qt::NoPen);
                painter.setBrush(QColor(m_color));
                painter.drawEllipse(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5));
            }

        private:
            QRgb m_color;
        };

        class LargeTypeTile final : public QFrame
        {
        public:
            LargeTypeTile(int index, QChar ch, QWidget* parent)
                : QFrame(parent)
                , m_char(ch)
                , m_indexLabel(new QLabel(QString::number(index), this))
                , m_charLabel(new QLabel(this))
            {
                setObjectName(QStringLiteral("qaflLargeTypeTile"));
                setLayoutDirection(Qt::LeftToRight);
                setFixedSize(Metrics::s(48), Metrics::s(58));
                setFrameShape(QFrame::NoFrame);

                auto* layout = new QVBoxLayout(this);
                layout->setContentsMargins(
                    Metrics::s(Metrics::Space1), Metrics::s(5), Metrics::s(Metrics::Space1), Metrics::s(6));
                layout->setSpacing(Metrics::s(2));

                m_indexLabel->setObjectName(QStringLiteral("qaflLargeTypeIndex"));
                m_indexLabel->setTextFormat(Qt::PlainText);
                m_indexLabel->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
                Type::apply(m_indexLabel, Type::largeTypeIndex);

                m_charLabel->setObjectName(QStringLiteral("qaflLargeTypeChar"));
                m_charLabel->setTextFormat(Qt::PlainText);
                m_charLabel->setAlignment(Qt::AlignCenter);
                m_charLabel->setLayoutDirection(Qt::LeftToRight);
                Type::apply(m_charLabel, Type::largeTypeChar);
                if (ch == QLatin1Char(' ')) {
                    m_charLabel->setText(QStringLiteral("\u2423"));
                    setToolTip(Text::tr("Space"));
                } else {
                    m_charLabel->setText(QString(ch));
                }

                layout->addWidget(m_indexLabel);
                layout->addWidget(m_charLabel, 1);
                refreshColors();
            }

            void refreshColors()
            {
                const auto colors = current();
                applyLabelColor(m_indexLabel, colors.textPlaceholder);
                applyLabelColor(m_charLabel, syntaxColorFor(m_char, colors));
                update();
            }

            void wipe()
            {
                m_char = QChar();
                m_charLabel->clear();
                m_indexLabel->clear();
                setToolTip({});
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                const auto colors = current();
                painter.setBrush(QColor(colors.bgSurface));
                painter.setPen(QPen(QColor(colors.borderSubtle), 1.0));
                painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5),
                                        Metrics::sf(Metrics::RadiusContainer),
                                        Metrics::sf(Metrics::RadiusContainer));
            }

        private:
            QChar m_char;
            QLabel* const m_indexLabel;
            QLabel* const m_charLabel;
        };

        class LargeTypeDialog final : public QDialog
        {
        public:
            LargeTypeDialog(QWidget* parent, const QString& title, const QString& secret, DatabaseWidget* db)
                : QDialog(parent, Qt::Dialog | Qt::FramelessWindowHint)
            {
                setObjectName(QStringLiteral("qaflLargeTypeDialog"));
                setWindowTitle(title.isEmpty() ? Text::tr("Large Type") : title);
                setModal(true);
                setAttribute(Qt::WA_DeleteOnClose);
                setAttribute(Qt::WA_TranslucentBackground, false);

                auto* root = new QVBoxLayout(this);
                root->setContentsMargins(Metrics::margins(20, 18));
                root->setSpacing(Metrics::s(Metrics::Space3));

                auto* header = new QHBoxLayout;
                header->setContentsMargins(0, 0, 0, 0);
                header->setSpacing(Metrics::s(Metrics::Space3));

                auto* titleCol = new QVBoxLayout;
                titleCol->setContentsMargins(0, 0, 0, 0);
                titleCol->setSpacing(Metrics::s(2));

                m_titleLabel = new QLabel(title.isEmpty() ? Text::tr("Large Type") : title, this);
                m_titleLabel->setObjectName(QStringLiteral("qaflLargeTypeTitle"));
                m_titleLabel->setTextFormat(Qt::PlainText);
                Type::apply(m_titleLabel, Type::subtitle);

                const QString charCount = secret.size() == 1 ? Text::tr("1 character")
                                                             : Text::tr("%1 characters").arg(secret.size());
                m_subtitleLabel = new QLabel(charCount, this);
                m_subtitleLabel->setObjectName(QStringLiteral("qaflLargeTypeSubtitle"));
                m_subtitleLabel->setTextFormat(Qt::PlainText);
                Type::apply(m_subtitleLabel, Type::caption);

                titleCol->addWidget(m_titleLabel);
                titleCol->addWidget(m_subtitleLabel);
                header->addLayout(titleCol, 1);

                m_closeButton = new QToolButton(this);
                m_closeButton->setObjectName(QStringLiteral("qaflLargeTypeClose"));
                m_closeButton->setAutoRaise(true);
                m_closeButton->setFixedSize(Metrics::s(28), Metrics::s(28));
                m_closeButton->setIconSize(Metrics::size(16, 16));
                m_closeButton->setToolTip(Text::tr("Close"));
                m_closeButton->setAccessibleName(Text::tr("Close"));
                connect(m_closeButton, &QToolButton::clicked, this, &LargeTypeDialog::wipeAndClose);
                header->addWidget(m_closeButton, 0, Qt::AlignTop);
                root->addLayout(header);

                // Legend for syntax colors
                auto* legend = new QHBoxLayout;
                legend->setContentsMargins(0, 0, 0, 0);
                legend->setSpacing(Metrics::s(14));
                const auto addLegend = [this, legend](const QString& text, LegendDot*& dotOut, QLabel*& labelOut) {
                    auto* pair = new QHBoxLayout;
                    pair->setContentsMargins(0, 0, 0, 0);
                    pair->setSpacing(Metrics::s(5));
                    dotOut = new LegendDot(0, this);
                    labelOut = new QLabel(text, this);
                    labelOut->setTextFormat(Qt::PlainText);
                    Type::apply(labelOut, Type::caption);
                    pair->addWidget(dotOut, 0, Qt::AlignVCenter);
                    pair->addWidget(labelOut, 0, Qt::AlignVCenter);
                    legend->addLayout(pair);
                };
                addLegend(Text::tr("Letters"), m_dotLetter, m_lblLetter);
                addLegend(Text::tr("Digits"), m_dotDigit, m_lblDigit);
                addLegend(Text::tr("Symbols"), m_dotSymbol, m_lblSymbol);
                legend->addStretch(1);
                root->addLayout(legend);

                auto* scroll = new QScrollArea(this);
                scroll->setFrameShape(QFrame::NoFrame);
                scroll->setWidgetResizable(true);
                scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

                auto* gridHost = new QWidget(scroll);
                gridHost->setLayoutDirection(Qt::LeftToRight);
                auto* grid = new QGridLayout(gridHost);
                grid->setContentsMargins(Metrics::margins(0, 4));
                grid->setSpacing(Metrics::s(Metrics::Space2));

                const int columns = qBound(1, secret.size() <= 16 ? 8 : 10, qMax(1, secret.size()));
                m_tiles.reserve(secret.size());
                for (int i = 0; i < secret.size(); ++i) {
                    auto* tile = new LargeTypeTile(i + 1, secret.at(i), gridHost);
                    grid->addWidget(tile, i / columns, i % columns);
                    m_tiles.append(tile);
                }
                scroll->setWidget(gridHost);
                const int rows = (secret.size() + columns - 1) / columns;
                const int gridWidth = columns * Metrics::s(48) + qMax(0, columns - 1) * Metrics::s(8) + Metrics::s(8);
                const int gridHeight =
                    qMin(rows, 5) * Metrics::s(58) + qMax(0, qMin(rows, 5) - 1) * Metrics::s(8) + Metrics::s(12);
                scroll->setMinimumSize(qMin(gridWidth, Metrics::s(560)), qMin(gridHeight, Metrics::s(340)));
                root->addWidget(scroll, 1);

                auto* footer = new QHBoxLayout;
                footer->setContentsMargins(0, Metrics::s(Metrics::Space1), 0, 0);
                auto* hint = new QLabel(Text::tr("Press Esc to close"), this);
                hint->setTextFormat(Qt::PlainText);
                Type::apply(hint, Type::caption);
                m_hintLabel = hint;
                footer->addWidget(hint);
                footer->addStretch(1);
                auto* done = new QPushButton(Text::tr("Close"), this);
                done->setObjectName(QStringLiteral("qaflLargeTypeDone"));
                done->setProperty("qaflSecondaryButton", true);
                done->setAutoDefault(false);
                connect(done, &QPushButton::clicked, this, &LargeTypeDialog::wipeAndClose);
                footer->addWidget(done);
                root->addLayout(footer);

                if (db) {
                    connect(db, &DatabaseWidget::databaseLockRequested, this, &LargeTypeDialog::wipeAndClose);
                    connect(db, &DatabaseWidget::databaseLocked, this, &LargeTypeDialog::wipeAndClose);
                    connect(db, &DatabaseWidget::databaseReplaced, this, &LargeTypeDialog::wipeAndClose);
                }
                connect(this, &QDialog::finished, this, &LargeTypeDialog::wipeSecrets);

                refreshAppearance();
                installThemeRefresh(this, [this] { refreshAppearance(); });
                adjustSize();
            }

            ~LargeTypeDialog() override
            {
                wipeSecrets();
            }

            void wipeAndClose()
            {
                wipeSecrets();
                reject();
            }

        protected:
            void keyPressEvent(QKeyEvent* event) override
            {
                if (event->key() == Qt::Key_Escape) {
                    wipeAndClose();
                    event->accept();
                    return;
                }
                QDialog::keyPressEvent(event);
            }

            void hideEvent(QHideEvent* event) override
            {
                wipeSecrets();
                QDialog::hideEvent(event);
            }

            void changeEvent(QEvent* event) override
            {
                QDialog::changeEvent(event);
                if (event->type() == QEvent::StyleChange || event->type() == QEvent::ThemeChange) {
                    refreshAppearance();
                }
            }

            void paintEvent(QPaintEvent*) override
            {
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                const auto colors = current();
                painter.setBrush(QColor(colors.bgElevated));
                painter.setPen(QPen(QColor(colors.borderStrong), 1.0));
                painter.drawRoundedRect(
                    QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), Metrics::sf(14.0), Metrics::sf(14.0));
            }

        private:
            void wipeSecrets()
            {
                for (auto* tile : m_tiles) {
                    if (tile) {
                        tile->wipe();
                    }
                }
                if (m_subtitleLabel) {
                    m_subtitleLabel->clear();
                }
            }

            void refreshAppearance()
            {
                const auto colors = current();
                applyLabelColor(m_titleLabel, colors.textPrimary);
                applyLabelColor(m_subtitleLabel, colors.textSecondary);
                applyLabelColor(m_hintLabel, colors.textSecondary);
                applyLabelColor(m_lblLetter, colors.textSecondary);
                applyLabelColor(m_lblDigit, colors.textSecondary);
                applyLabelColor(m_lblSymbol, colors.textSecondary);
                m_dotLetter->setColor(colors.pwLetter);
                m_dotDigit->setColor(colors.pwDigit);
                m_dotSymbol->setColor(colors.pwSymbol);
                m_closeButton->setIcon(icons()->icon(QStringLiteral("dialog-close"), true, QColor(colors.textSecondary)));
                for (auto* tile : m_tiles) {
                    tile->refreshColors();
                }
                update();
            }

            QLabel* m_titleLabel = nullptr;
            QLabel* m_subtitleLabel = nullptr;
            QLabel* m_hintLabel = nullptr;
            QToolButton* m_closeButton = nullptr;
            LegendDot* m_dotLetter = nullptr;
            LegendDot* m_dotDigit = nullptr;
            LegendDot* m_dotSymbol = nullptr;
            QLabel* m_lblLetter = nullptr;
            QLabel* m_lblDigit = nullptr;
            QLabel* m_lblSymbol = nullptr;
            QList<LargeTypeTile*> m_tiles;
        };

        class StepBadge final : public QLabel
        {
        public:
            StepBadge(const QString& number, QWidget* parent)
                : QLabel(number, parent)
            {
                setFixedSize(Metrics::s(20), Metrics::s(20));
                setAlignment(Qt::AlignCenter);
                setTextFormat(Qt::PlainText);
                Type::apply(this, Type::captionStrong);
            }

        protected:
            void paintEvent(QPaintEvent* event) override
            {
                {
                    QPainter painter(this);
                    painter.setRenderHint(QPainter::Antialiasing);
                    const auto colors = current();
                    painter.setPen(Qt::NoPen);
                    painter.setBrush(QColor(colors.accentSubtle));
                    painter.drawEllipse(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5));
                }
                QLabel::paintEvent(event);
            }
        };

        class StagedBox final : public QFrame
        {
        public:
            explicit StagedBox(QWidget* parent)
                : QFrame(parent)
            {
                setFrameShape(QFrame::NoFrame);
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                const auto colors = current();
                painter.setBrush(QColor(colors.bgElevated));
                painter.setPen(QPen(QColor(colors.borderSubtle), 1.0));
                painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5),
                                        Metrics::sf(Metrics::RadiusContainer),
                                        Metrics::sf(Metrics::RadiusContainer));
            }
        };

        QPointer<LargeTypeDialog> activeLargeType;
    } // namespace

    QString formatSyntaxPasswordHtml(const QString& password)
    {
        if (password.isEmpty()) {
            return {};
        }
        const auto colors = current();
        const QString letterHex = QColor(colors.pwLetter).name();
        const QString digitHex = QColor(colors.pwDigit).name();
        const QString symbolHex = QColor(colors.pwSymbol).name();

        QString html;
        html.reserve(password.size() * 44 + 48);
        html += QStringLiteral("<span dir=\"ltr\" style=\"white-space:pre;\">");
        for (const QChar ch : password) {
            const QString& hex = ch.isLetter() ? letterHex : (ch.isDigit() ? digitHex : symbolHex);
            html += QStringLiteral("<span style=\"color:");
            html += hex;
            html += QStringLiteral(";\">");
            html += QString(ch).toHtmlEscaped();
            html += QStringLiteral("</span>");
        }
        html += QStringLiteral("</span>");
        return html;
    }

    void applySyntaxPassword(QLabel* label, const QString& password)
    {
        if (!label) {
            return;
        }
        if (password.isEmpty()) {
            label->setTextFormat(Qt::PlainText);
            label->clear();
            return;
        }
        label->setTextFormat(Qt::RichText);
        label->setText(formatSyntaxPasswordHtml(password));
    }

    QDialog* showLargeType(QWidget* parent, const QString& title, const QString& secret, DatabaseWidget* db)
    {
        if (activeLargeType) {
            activeLargeType->wipeAndClose();
            activeLargeType.clear();
        }
        if (secret.isEmpty()) {
            return nullptr;
        }
        auto* dialog = new LargeTypeDialog(parent, title, secret, db);
        activeLargeType = dialog;
        if (parent && parent->window()) {
            const QRect host = parent->window()->frameGeometry();
            dialog->move(host.center() - dialog->rect().center());
        }
        dialog->open();
        return dialog;
    }

    // -------------------------------------------------------------------------
    // ClipboardCountdownButton
    // -------------------------------------------------------------------------

    ClipboardCountdownButton::ClipboardCountdownButton(QWidget* parent)
        : QToolButton(parent)
    {
        setObjectName(QStringLiteral("qaflClipboardCountdown"));
        setAutoRaise(false);
        setFocusPolicy(Qt::TabFocus);
        setCursor(Qt::PointingHandCursor);
        setFixedHeight(Metrics::s(28));
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        Type::apply(this, Type::captionStrong);
        hide();

        connect(Clipboard::instance(), &Clipboard::updateCountdown, this, &ClipboardCountdownButton::onCountdown);
        connect(this, &QToolButton::clicked, this, [] { Clipboard::instance()->clearCopiedText(); });
        installThemeRefresh(this, [this] { update(); });
    }

    void ClipboardCountdownButton::setActive(bool active)
    {
        if (m_active == active) {
            return;
        }
        m_active = active;
        if (!m_active) {
            clearCountdown();
        }
    }

    void ClipboardCountdownButton::clearCountdown()
    {
        m_seconds = 0;
        setText({});
        setToolTip({});
        setAccessibleName({});
        hide();
    }

    QSize ClipboardCountdownButton::sizeHint() const
    {
        const int w = fontMetrics().horizontalAdvance(text()) + Metrics::s(22);
        return {qMax(Metrics::s(80), w), Metrics::s(28)};
    }

    QSize ClipboardCountdownButton::minimumSizeHint() const
    {
        return sizeHint();
    }

    void ClipboardCountdownButton::keyPressEvent(QKeyEvent* event)
    {
        if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && !event->isAutoRepeat()) {
            click();
            event->accept();
            return;
        }
        QToolButton::keyPressEvent(event);
    }

    void ClipboardCountdownButton::paintEvent(QPaintEvent*)
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const auto colors = current();
        const QRectF pill = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        const qreal radius = pill.height() / 2.0;
        painter.setBrush(QColor((underMouse() || isDown()) ? colors.accentSelected : colors.accentSubtle));
        if (hasFocus()) {
            painter.setPen(QPen(QColor(colors.accent), focusRingWidth(1.5)));
        } else {
            painter.setPen(QPen(QColor(colors.accentSelected), 1.0));
        }
        painter.drawRoundedRect(pill, radius, radius);

        painter.setFont(font());
        painter.setPen(QColor(colors.accentSubtleText));
        painter.drawText(rect(), Qt::AlignCenter | Qt::TextSingleLine, text());
    }

    void ClipboardCountdownButton::changeEvent(QEvent* event)
    {
        QToolButton::changeEvent(event);
        if (event->type() == QEvent::LanguageChange) {
            if (m_seconds > 0) {
                refreshText();
            }
        } else if (event->type() == QEvent::StyleChange || event->type() == QEvent::ThemeChange) {
            update();
        }
    }

    void ClipboardCountdownButton::onCountdown(int percentage, const QString&)
    {
        if (!m_active || percentage < 0) {
            clearCountdown();
            return;
        }
        const int seconds = Clipboard::instance()->secondsToClear();
        if (seconds <= 0) {
            clearCountdown();
            return;
        }
        m_seconds = seconds;
        refreshText();
        show();
        update();
    }

    void ClipboardCountdownButton::refreshText()
    {
        const QString label = Text::tr("Copied · %1s · Clear").arg(m_seconds);
        setText(label);
        setAccessibleName(label);
        setToolTip(Text::tr("Click to clear the clipboard now"));
        updateGeometry();
    }

    // -------------------------------------------------------------------------
    // GuidedRotationBar
    // -------------------------------------------------------------------------

    GuidedRotationBar::GuidedRotationBar(QWidget* parent, Entry* entry, DatabaseWidget* database)
        : QFrame(parent)
        , m_entry(entry)
        , m_database(database)
    {
        setObjectName(QStringLiteral("qaflGuidedRotation"));
        setFrameShape(QFrame::NoFrame);

        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(Metrics::margins(16, 14));
        root->setSpacing(Metrics::s(10));

        // Header
        auto* header = new QHBoxLayout;
        header->setContentsMargins(0, 0, 0, 0);
        header->setSpacing(Metrics::s(Metrics::Space2));
        m_icon = new QLabel(this);
        m_icon->setFixedSize(Metrics::s(16), Metrics::s(16));
        m_heading = new QLabel(Text::tr("Guided Password Rotation"), this);
        m_heading->setObjectName(QStringLiteral("qaflRotateHeading"));
        m_heading->setTextFormat(Qt::PlainText);
        Type::apply(m_heading, Type::bodyStrong);
        m_cancel = new QPushButton(Text::tr("Cancel"), this);
        m_cancel->setObjectName(QStringLiteral("qaflRotateCancel"));
        m_cancel->setProperty("qaflSecondaryButton", true);
        m_cancel->setAutoDefault(false);
        Type::apply(m_cancel, Type::controlLabelRegular);
        connect(m_cancel, &QPushButton::clicked, this, &GuidedRotationBar::wipeAndClose);

        header->addWidget(m_icon, 0, Qt::AlignVCenter);
        header->addWidget(m_heading, 1, Qt::AlignVCenter);
        header->addWidget(m_cancel, 0, Qt::AlignVCenter);
        root->addLayout(header);

        const auto addStepHeader = [this, root](const QString& num, const QString& label) {
            auto* row = new QHBoxLayout;
            row->setContentsMargins(0, 0, 0, 0);
            row->setSpacing(Metrics::s(Metrics::Space2));
            auto* badge = new StepBadge(num, this);
            badge->setProperty("qaflStepBadge", true);
            auto* desc = new QLabel(label, this);
            desc->setProperty("qaflStepDesc", true);
            desc->setTextFormat(Qt::PlainText);
            desc->setWordWrap(true);
            Type::apply(desc, Type::caption);
            row->addWidget(badge, 0, Qt::AlignVCenter);
            row->addWidget(desc, 1, Qt::AlignVCenter);
            root->addLayout(row);
        };

        // Step 1: Open website + Copy current password
        addStepHeader(QStringLiteral("1"), Text::tr("Open website & copy your current password"));
        auto* step1Row = new QHBoxLayout;
        step1Row->setContentsMargins(Metrics::s(28), 0, 0, 0);
        step1Row->setSpacing(Metrics::s(Metrics::Space2));

        const QString storedUrl = entry ? entry->url() : QString();
        const auto directory = Watchtower::siteForWebsite(storedUrl);
        QUrl targetUrl = directory.changePassword.isValid() ? directory.changePassword : directory.security;
        const QString siteLabel = directory.changePassword.isValid()
            ? Text::tr("Open change-password page")
            : (directory.security.isValid() ? Text::tr("Open security settings") : Text::tr("Open website"));
        if (!targetUrl.isValid()) {
            targetUrl = Watchtower::websiteUrl(storedUrl);
        }

        m_openSite = new QPushButton(siteLabel, this);
        m_openSite->setObjectName(QStringLiteral("qaflRotateWebsite"));
        m_openSite->setProperty("qaflSecondaryButton", true);
        m_openSite->setAutoDefault(false);
        m_openSite->setEnabled(targetUrl.isValid());
        Type::apply(m_openSite, Type::controlLabelRegular);
        connect(m_openSite, &QPushButton::clicked, this, [targetUrl] {
            if (targetUrl.isValid()) {
                QDesktopServices::openUrl(targetUrl);
            }
        });

        m_copyCurrent = new QPushButton(Text::tr("Copy current password"), this);
        m_copyCurrent->setObjectName(QStringLiteral("qaflRotateCopyCurrent"));
        m_copyCurrent->setProperty("qaflSecondaryButton", true);
        m_copyCurrent->setAutoDefault(false);
        m_copyCurrent->setEnabled(entry && !entry->password().isEmpty());
        Type::apply(m_copyCurrent, Type::controlLabelRegular);
        connect(m_copyCurrent, &QPushButton::clicked, this, [this] {
            if (!m_entry) {
                return;
            }
            if (m_database && m_database->currentSelectedEntry() == m_entry) {
                m_database->copyPassword();
            } else {
                Clipboard::instance()->setText(m_entry->resolveMultiplePlaceholders(m_entry->password()));
            }
        });

        step1Row->addWidget(m_openSite);
        step1Row->addWidget(m_copyCurrent);
        step1Row->addStretch(1);
        root->addLayout(step1Row);

        // Step 2: Staged new password + Regenerate + Copy new password
        addStepHeader(QStringLiteral("2"), Text::tr("Copy the staged new password (not saved yet)"));
        auto* step2Col = new QVBoxLayout;
        step2Col->setContentsMargins(Metrics::s(28), 0, 0, 0);
        step2Col->setSpacing(Metrics::s(6));

        m_stagedBox = new StagedBox(this);
        auto* stagedBoxLayout = new QHBoxLayout(m_stagedBox);
        stagedBoxLayout->setContentsMargins(Metrics::margins(10, 8));
        m_stagedLabel = new QLabel(m_stagedBox);
        m_stagedLabel->setObjectName(QStringLiteral("qaflRotateStaged"));
        m_stagedLabel->setLayoutDirection(Qt::LeftToRight);
        m_stagedLabel->setWordWrap(true);
        m_stagedLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
        Type::apply(m_stagedLabel, Type::fieldValueMono);
        stagedBoxLayout->addWidget(m_stagedLabel, 1);
        step2Col->addWidget(m_stagedBox);

        auto* step2Actions = new QHBoxLayout;
        step2Actions->setContentsMargins(0, 0, 0, 0);
        step2Actions->setSpacing(Metrics::s(Metrics::Space2));
        m_regenerate = new QPushButton(Text::tr("Regenerate"), this);
        m_regenerate->setObjectName(QStringLiteral("qaflRotateRegenerate"));
        m_regenerate->setProperty("qaflSecondaryButton", true);
        m_regenerate->setAutoDefault(false);
        Type::apply(m_regenerate, Type::controlLabelRegular);
        connect(m_regenerate, &QPushButton::clicked, this, &GuidedRotationBar::regenerate);

        m_copyNew = new QPushButton(Text::tr("Copy new password"), this);
        m_copyNew->setObjectName(QStringLiteral("qaflRotateCopyNew"));
        m_copyNew->setProperty("qaflSecondaryButton", true);
        m_copyNew->setAutoDefault(false);
        Type::apply(m_copyNew, Type::controlLabelRegular);
        connect(m_copyNew, &QPushButton::clicked, this, [this] {
            if (!m_staged.isEmpty()) {
                Clipboard::instance()->setText(m_staged);
                m_save->setEnabled(true);
            }
        });

        step2Actions->addWidget(m_regenerate);
        step2Actions->addWidget(m_copyNew);
        step2Actions->addStretch(1);
        step2Col->addLayout(step2Actions);
        root->addLayout(step2Col);

        // Step 3: Site accepted · Save
        addStepHeader(QStringLiteral("3"), Text::tr("Confirm after the website accepts the new password"));
        auto* step3Row = new QHBoxLayout;
        step3Row->setContentsMargins(Metrics::s(28), 0, 0, 0);
        step3Row->setSpacing(Metrics::s(Metrics::Space2));

        m_save = new QPushButton(Text::tr("Site accepted · Save"), this);
        m_save->setObjectName(QStringLiteral("qaflRotateSave"));
        m_save->setProperty("qaflPrimaryButton", true);
        m_save->setAutoDefault(false);
        m_save->setEnabled(false);
        Type::apply(m_save, Type::controlLabel);
        connect(m_save, &QPushButton::clicked, this, [this] {
            if (m_closed || !m_entry || m_staged.isEmpty()) {
                return;
            }
            m_closed = true;
            auto* target = m_entry.data();
            QString replacement = m_staged;
            wipeStaged();
            target->beginUpdate();
            target->setPassword(replacement);
            target->endUpdate();
            replacement.fill(QChar());
            replacement.clear();
            emit finished(true);
            hide();
        });
        step3Row->addWidget(m_save);
        step3Row->addStretch(1);
        root->addLayout(step3Row);

        if (database) {
            connect(database, &DatabaseWidget::databaseLockRequested, this, &GuidedRotationBar::wipeAndClose);
            connect(database, &DatabaseWidget::databaseLocked, this, &GuidedRotationBar::wipeAndClose);
            connect(database, &DatabaseWidget::databaseReplaced, this, &GuidedRotationBar::wipeAndClose);
        }
        if (entry) {
            connect(entry, &QObject::destroyed, this, &GuidedRotationBar::wipeAndClose);
        }

        regenerate();
        refreshAppearance();
        installThemeRefresh(this, [this] { refreshAppearance(); });
    }

    GuidedRotationBar::~GuidedRotationBar()
    {
        wipeStaged();
    }

    Entry* GuidedRotationBar::entry() const
    {
        return m_entry.data();
    }

    void GuidedRotationBar::wipeAndClose()
    {
        if (m_closed) {
            return;
        }
        m_closed = true;
        wipeStaged();
        emit finished(false);
        hide();
    }

    void GuidedRotationBar::paintEvent(QPaintEvent*)
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const auto colors = current();
        painter.setBrush(QColor(colors.bgSurfaceAlt));
        painter.setPen(QPen(QColor(colors.accent), 1.5));
        painter.drawRoundedRect(
            QRectF(rect()).adjusted(0.75, 0.75, -0.75, -0.75), Metrics::sf(10.0), Metrics::sf(10.0));
    }

    void GuidedRotationBar::hideEvent(QHideEvent* event)
    {
        wipeStaged();
        QFrame::hideEvent(event);
    }

    void GuidedRotationBar::changeEvent(QEvent* event)
    {
        QFrame::changeEvent(event);
        if (event->type() == QEvent::StyleChange || event->type() == QEvent::ThemeChange) {
            refreshAppearance();
        }
    }

    void GuidedRotationBar::regenerate()
    {
        wipeStaged();
        PasswordGenerator generator;
        generator.setLength(24);
        generator.setCharClasses(PasswordGenerator::DefaultCharset);
        generator.setFlags(PasswordGenerator::DefaultFlags);
        m_staged = generator.generatePassword();
        applySyntaxPassword(m_stagedLabel, m_staged);
        m_save->setEnabled(false);
    }

    void GuidedRotationBar::wipeStaged()
    {
        m_staged.fill(QChar());
        m_staged.clear();
        if (m_stagedLabel) {
            m_stagedLabel->clear();
        }
        if (m_save) {
            m_save->setEnabled(false);
        }
    }

    void GuidedRotationBar::refreshAppearance()
    {
        const auto colors = current();
        m_icon->setPixmap(icons()->icon(QStringLiteral("refresh"), true, QColor(colors.accent))
                              .pixmap(m_icon->size(), m_icon->devicePixelRatioF()));
        applyLabelColor(m_heading, colors.textPrimary);
        for (auto* label : findChildren<QLabel*>()) {
            if (label->property("qaflStepBadge").toBool()) {
                applyLabelColor(label, colors.accentSubtleText);
            } else if (label->property("qaflStepDesc").toBool()) {
                applyLabelColor(label, colors.textSecondary);
            }
        }
        m_regenerate->setIcon(icons()->icon(QStringLiteral("refresh"), true, QColor(colors.textSecondary)));
        if (!m_staged.isEmpty()) {
            applySyntaxPassword(m_stagedLabel, m_staged);
        }
        update();
    }
} // namespace Qafl::Cockpit
