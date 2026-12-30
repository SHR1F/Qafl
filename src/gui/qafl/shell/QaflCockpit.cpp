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
