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

#include "gui/qafl/entry/QaflEmergencySheet.h"
#include "gui/styles/qafl/QaflMetrics.h"

#include "gui/styles/qafl/QaflType.h"

#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/settings/QaflSettings.h"

#include "core/Config.h"
#include "core/Database.h"
#include "core/Tools.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/Icons.h"
#include "gui/MainWindow.h"
#include "keys/ChallengeResponseKey.h"
#include "keys/CompositeKey.h"
#include "keys/FileKey.h"

#include <QAbstractTextDocumentLayout>
#include <QAction>
#include <QCoreApplication>
#include <QDialog>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QMenu>
#include <QPageLayout>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QPushButton>
#include <QStandardPaths>
#include <QTextBlock>
#include <QTextBrowser>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextOption>
#include <QVBoxLayout>

#include <algorithm>

namespace Qafl::EmergencySheet
{
    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::EmergencySheet)
        };

        constexpr auto LogoResource = "qafl:logo";

        // Keeps a path or name readable inside right-to-left text.
        QString isolated(const QString& text)
        {
            return QStringLiteral("⁨%1⁩").arg(text.toHtmlEscaped());
        }

        QString paragraph(const QString& text, const QString& cssClass = {})
        {
            if (cssClass.isEmpty()) {
                return QStringLiteral("<p>%1</p>").arg(text);
            }
            return QStringLiteral("<p class=\"%1\"><a name=\"caption\">%2</a></p>").arg(cssClass, text);
        }

        // Tables are not mirrored by the text engine, so the number cell moves to the right-hand side by hand.
        QString step(int number, const QString& text, bool rtl)
        {
            const auto digits = QStringLiteral("<a name=\"strong\">⁦%1.⁩</a>").arg(number);
            return rtl ? QStringLiteral("<tr><td>%1</td><td width=\"28\" valign=\"top\" align=\"right\">%2</td></tr>")
                             .arg(text, digits)
                       : QStringLiteral("<tr><td width=\"28\" valign=\"top\">%1</td><td>%2</td></tr>")
                             .arg(digits, text);
        }

        QString defaultPattern(const QString& pattern)
        {
            return pattern.isEmpty() ? config()->getDefault(Config::BackupFilePathPattern).toString() : pattern;
        }

        QString suggestedFileName(const Facts& facts)
        {
            auto name = facts.vaultName.trimmed();
            for (const auto character : QStringLiteral("<>:\"/\\|?*")) {
                name.replace(character, QLatin1Char('_'));
            }
            if (name.isEmpty()) {
                name = Text::tr("Vault");
            }
            return Text::tr("%1 - emergency sheet.pdf").arg(name);
        }

        class Dialog : public QDialog
        {
        public:
            Dialog(QWidget* parent, const Facts& facts)
                : QDialog(parent)
                , m_facts(facts)
                , m_rtl(parent ? parent->layoutDirection() == Qt::RightToLeft
                               : QGuiApplication::layoutDirection() == Qt::RightToLeft)
            {
                setObjectName("qaflEmergencyDialog");
                setAttribute(Qt::WA_DeleteOnClose);
                setWindowTitle(Text::tr("Emergency sheet"));
                setLayoutDirection(m_rtl ? Qt::RightToLeft : Qt::LeftToRight);
                setMinimumSize(Metrics::s(560), Metrics::s(640));
                resize(Metrics::s(660), Metrics::s(820));

                auto layout = new QVBoxLayout(this);
                layout->setContentsMargins(Metrics::margins(24, 20));
                layout->setSpacing(Metrics::s(10));

                auto heading = new QLabel(Text::tr("Emergency sheet"), this);
                heading->setObjectName("qaflEmergencyHeading");
                heading->setTextFormat(Qt::PlainText);
                Type::apply(heading, Type::title);
                layout->addWidget(heading);

                auto intro = new QLabel(Text::tr("A one-page summary of where your vault and its backups are, and what "
                                                 "to do if your computer is lost. It contains no passwords."),
                                        this);
                intro->setObjectName("qaflEmergencyIntro");
                intro->setTextFormat(Qt::PlainText);
                intro->setWordWrap(true);
                intro->setProperty("qaflSecondary", true);
                layout->addWidget(intro);

                // The page stays black on white in every theme, as it will be printed.
                m_preview = new QTextBrowser(this);
                m_preview->setObjectName("qaflEmergencyPreview");
                m_preview->setAccessibleName(heading->text());
                m_preview->setOpenLinks(false);
                m_preview->setFrameShape(QFrame::NoFrame);
                const auto paper = Qafl::tokens(false);
                m_preview->setStyleSheet(QStringLiteral("QTextBrowser { background: #ffffff; color: #000000; "
                                                        "border: 1px solid %1; padding: 1px; border-radius: 8px; }"
                                                        "QTextBrowser:focus { border: 2px solid %2; padding: 0; }")
                                             .arg(QColor(paper.borderInput).name(), QColor(paper.accent).name()));
                auto document = buildDocument(m_facts, m_rtl);
                document->setDocumentMargin(28);
                document->setParent(m_preview);
                m_preview->setDocument(document.release());
                layout->addWidget(m_preview, 1);

                m_status = new QLabel(this);
                m_status->setObjectName("qaflEmergencyStatus");
                m_status->setTextFormat(Qt::PlainText);
                m_status->setWordWrap(true);
                m_status->setProperty("qaflSecondary", true);
                m_status->hide();
                layout->addWidget(m_status);

                auto row = new QHBoxLayout;
                row->setSpacing(Metrics::s(Metrics::Space2));
                row->addStretch(1);
                m_close = new QPushButton(Text::tr("Close"), this);
                m_close->setObjectName("qaflEmergencyClose");
                m_save = new QPushButton(Text::tr("Save as PDF…"), this);
                m_save->setObjectName("qaflEmergencySave");
                m_save->setDefault(true);
                row->addWidget(m_close);
                row->addWidget(m_save);
                layout->addLayout(row);

                connect(m_close, &QPushButton::clicked, this, &QDialog::close);
                connect(m_save, &QPushButton::clicked, this, [this] { save(); });
            }

        private:
            void save()
            {
                const auto folder = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
                const auto suggested = QDir(folder).filePath(suggestedFileName(m_facts));
                auto path = QFileDialog::getSaveFileName(this, Text::tr("Save emergency sheet"), suggested,
                                                         Text::tr("PDF files (*.pdf)"));
                if (path.isEmpty()) {
                    return;
                }
                if (QFileInfo(path).suffix().isEmpty()) {
                    path += QStringLiteral(".pdf");
                }
                QString error;
                if (writePdf(m_facts, m_rtl, path, &error)) {
                    m_status->setText(Text::tr("Saved to %1").arg(QDir::toNativeSeparators(path)));
                } else {
                    m_status->setText(Text::tr("The sheet could not be saved. Check that the folder can be written to "
                                               "and try again."));
                }
                m_status->show();
            }

            Facts m_facts;
            bool m_rtl;
            QTextBrowser* m_preview = nullptr;
            QLabel* m_status = nullptr;
            QPushButton* m_save = nullptr;
            QPushButton* m_close = nullptr;
        };

        bool hasKey(const CompositeKey& key, const QUuid& type)
        {
            const auto& keys = key.keys();
            return std::any_of(keys.cbegin(), keys.cend(), [&type](const QSharedPointer<Key>& item) {
                return item && item->uuid() == type;
            });
        }
    } // namespace

    Facts readFacts(Database* database)
    {
        Facts facts;
        facts.madeOn = QDate::currentDate();
        if (!database) {
            return facts;
        }

        // Only these values are read. Entries, groups, the description and the key contents are never touched.
        facts.filePath = database->filePath();
        facts.vaultName = database->publicName();
        if (facts.vaultName.isEmpty()) {
            facts.vaultName = QFileInfo(facts.filePath).completeBaseName();
        }
        if (!facts.filePath.isEmpty()) {
            facts.lastSaved = QFileInfo(facts.filePath).lastModified();
        }

        facts.backupsOn = config()->get(Config::BackupBeforeSave).toBool();
        facts.backupPattern = defaultPattern(config()->get(Config::BackupFilePathPattern).toString());
        if (facts.backupsOn && !facts.filePath.isEmpty()) {
            // The same resolution a save uses (DatabaseWidget::saveDatabase).
            const QFileInfo info(facts.filePath);
            const auto base = info.canonicalFilePath().isEmpty() ? info.absoluteFilePath() : info.canonicalFilePath();
            auto resolved = Tools::substituteBackupFilePath(facts.backupPattern, base);
            if (!resolved.isNull()) {
                if (QDir::isRelativePath(resolved)) {
                    resolved = QDir::cleanPath(info.absolutePath() + QDir::separator() + resolved);
                }
                facts.backupLocation = QDir::toNativeSeparators(resolved);
            }
        }

        if (const auto key = database->key()) {
            facts.keyFile = hasKey(*key, FileKey::UUID);
            facts.hardwareKey = !key->challengeResponseKeys().isEmpty() || hasKey(*key, ChallengeResponseKey::UUID);
        }
        return facts;
    }

    QString buildHtml(const Facts& facts, bool rtl)
    {
        QString body;

        // Header: the small logo and the title.
        const auto logo = QStringLiteral("<img src=\"%1\" width=\"28\" height=\"28\">").arg(QLatin1String(LogoResource));
        const auto brand = Text::tr("Qafl").toHtmlEscaped();
        body += rtl ? QStringLiteral("<table width=\"100%\" cellspacing=\"0\" cellpadding=\"0\"><tr>"
                                     "<td valign=\"middle\" align=\"right\" class=\"brand\"><a name=\"strong\">%2</a></td>"
                                     "<td width=\"40\" valign=\"middle\" align=\"right\">%1</td></tr></table>")
                          .arg(logo, brand)
                    : QStringLiteral("<table width=\"100%\" cellspacing=\"0\" cellpadding=\"0\"><tr>"
                                     "<td width=\"40\" valign=\"middle\">%1</td>"
                                     "<td valign=\"middle\" class=\"brand\"><a name=\"strong\">%2</a></td></tr></table>")
                          .arg(logo, brand);
        body += QStringLiteral("<h1>%1</h1>").arg(Text::tr("Emergency sheet for %1").arg(isolated(facts.vaultName)));
        body += paragraph(Text::tr("Made on %1").arg(isolated(Settings::uiLocale().toString(facts.madeOn, QLocale::LongFormat))),
                          "muted");

        // Where the vault is.
        body += QStringLiteral("<h2>%1</h2>").arg(Text::tr("Where your vault is"));
        if (facts.filePath.isEmpty()) {
            body += paragraph(Text::tr("This vault has not been saved to a file yet."));
        } else {
            body += QStringLiteral("<p dir=\"ltr\"><a name=\"mono\">%1</a></p>")
                        .arg(QDir::toNativeSeparators(facts.filePath).toHtmlEscaped());
            if (facts.lastSaved.isValid()) {
                body += paragraph(Text::tr("Last saved: %1")
                                      .arg(isolated(Settings::uiLocale().toString(facts.lastSaved.toLocalTime(),
                                                                       QLocale::ShortFormat))),
                                  "muted");
            }
        }

        // Backups.
        body += QStringLiteral("<h2>%1</h2>").arg(Text::tr("Backups"));
        if (facts.backupsOn) {
            body += paragraph(Text::tr("A backup copy is saved each time you save."));
            if (!facts.backupLocation.isEmpty()) {
                body += paragraph(Text::tr("Backup location:"), "muted");
                body += QStringLiteral("<p dir=\"ltr\"><a name=\"mono\">%1</a></p>").arg(facts.backupLocation.toHtmlEscaped());
            } else {
                body += paragraph(Text::tr("Backup copies are saved next to your vault, named with the pattern %1.")
                                      .arg(isolated(facts.backupPattern)),
                                  "muted");
            }
        } else {
            body += paragraph(Text::tr("Automatic backups are off. Turn them on in Settings, under Backups & sync.").toHtmlEscaped());
        }
        body += paragraph(Text::tr("Other copies I keep (USB stick, cloud folder…):"));
        // Two ruled lines to write on.
        body += QStringLiteral("<table width=\"100%\" cellspacing=\"0\" cellpadding=\"0\">"
                               "<tr><td style=\"border-bottom: 1px solid #555555;\">&nbsp;<br>&nbsp;</td></tr>"
                               "<tr><td style=\"border-bottom: 1px solid #555555;\">&nbsp;<br>&nbsp;</td></tr>"
                               "</table>");

        // How it unlocks.
        body += QStringLiteral("<h2>%1</h2>").arg(Text::tr("How you unlock it"));
        body += paragraph(Text::tr("Master password: yes (never written on this sheet)"));
        body += paragraph(facts.keyFile ? Text::tr("Key file: yes") : Text::tr("Key file: no"));
        if (facts.keyFile) {
            body += paragraph(Text::tr("Keep a copy of your key file somewhere safe. Without it the vault cannot be "
                                       "opened."),
                              "muted");
        }
        body += paragraph(facts.hardwareKey ? Text::tr("Hardware key (YubiKey/OnlyKey): yes")
                                            : Text::tr("Hardware key (YubiKey/OnlyKey): no"));

        // Recovery steps.
        body += QStringLiteral("<h2>%1</h2>").arg(Text::tr("If your computer is lost or broken"));
        body += QStringLiteral("<table width=\"100%\" cellspacing=\"0\" cellpadding=\"3\">");
        body += step(1, Text::tr("Get your newest backup copy of the vault file.").toHtmlEscaped(), rtl);
        body += step(2, Text::tr("Install Qafl, or KeePassXC (Windows, macOS, Linux), KeePassDX (Android) or Strongbox "
                                 "(iPhone). This vault format works in all of them.")
                            .toHtmlEscaped(),
                     rtl);
        body += step(3, Text::tr("Open the vault file with the app.").toHtmlEscaped(), rtl);
        body += step(4, Text::tr("Enter your master password, plus your key file or hardware key if this vault uses "
                                 "one.")
                            .toHtmlEscaped(),
                     rtl);
        body += QStringLiteral("</table>");

        body += QStringLiteral("<br><hr>");
        body += paragraph(Text::tr("Keep this sheet somewhere safe. It contains no passwords."), "muted");

        return QStringLiteral("<html><head><meta charset=\"utf-8\"></head><body dir=\"%1\">%2</body></html>")
            .arg(rtl ? QStringLiteral("rtl") : QStringLiteral("ltr"), body);
    }

    std::unique_ptr<QTextDocument> buildDocument(const Facts& facts, bool rtl)
    {
        auto document = std::make_unique<QTextDocument>();
        document->setDefaultFont(Type::body());
        QTextOption option;
        option.setTextDirection(rtl ? Qt::RightToLeft : Qt::LeftToRight);
        document->setDefaultTextOption(option);
        document->setDocumentMargin(0);
        document->setDefaultStyleSheet(QStringLiteral(
            "body { color: #000000; }"
            "h1 { margin-top: 14px; margin-bottom: 2px; }"
            "h2 { margin-top: 20px; margin-bottom: 4px; }"
            "p { margin-top: 3px; margin-bottom: 3px; }"
            ".brand { color: #333333; }"
            ".muted { color: #444444; }"
            "hr { color: #888888; }"));
        const auto logo = icons()->applicationIcon().pixmap(Metrics::size(56, 56)).toImage();
        document->addResource(QTextDocument::ImageResource, QUrl(QLatin1String(LogoResource)), logo);
        document->setHtml(buildHtml(facts, rtl));

        // HTML carries the document structure and colors. Apply the same QFont styles as the UI
        // to headings and to blocks marked with named anchors (which are also used in PDF export).
        QTextCursor cursor(document.get());
        for (auto block = document->begin(); block.isValid(); block = block.next()) {
            Type::Style style = nullptr;
            switch (block.blockFormat().headingLevel()) {
            case 1:
                style = Type::title;
                break;
            case 2:
                style = Type::subtitle;
                break;
            default:
                const auto anchors = block.begin().fragment().charFormat().anchorNames();
                if (anchors.contains(QStringLiteral("strong"))) {
                    style = Type::bodyStrong;
                } else if (anchors.contains(QStringLiteral("caption"))) {
                    style = Type::caption;
                } else if (anchors.contains(QStringLiteral("mono"))) {
                    style = Type::mono;
                }
                break;
            }
            if (style && block.length() > 1) {
                cursor.setPosition(block.position());
                cursor.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
                QTextCharFormat format;
                format.setFont(style());
                // Qt gives HTML headings a relative size adjustment as well as a font.
                format.setProperty(QTextFormat::FontSizeAdjustment, 0);
                cursor.mergeCharFormat(format);
            }
        }
        return document;
    }

    bool writePdf(const Facts& facts, bool rtl, const QString& path, QString* error)
    {
        auto document = buildDocument(facts, rtl);
        {
            QPdfWriter writer(path);
            writer.setPageSize(QPageSize(QPageSize::A4));
            writer.setPageMargins(Metrics::marginsF(20, 20), QPageLayout::Millimeter);
            writer.setTitle(Text::tr("Emergency sheet"));
            writer.setCreator(Text::tr("Qafl"));
            document->print(&writer);
        }
        const QFileInfo info(path);
        const bool ok = info.exists() && info.size() > 0;
        if (!ok && error) {
            *error = Text::tr("The file could not be written.");
        }
        return ok;
    }

    QImage renderPage(QTextDocument& document, int dpi)
    {
        const int width = qRound(8.27 * dpi);
        const int height = qRound(11.69 * dpi);
        const int margin = qRound(20.0 / 25.4 * dpi);
        QImage image(width, height, QImage::Format_RGB32);
        image.setDotsPerMeterX(qRound(dpi / 0.0254));
        image.setDotsPerMeterY(qRound(dpi / 0.0254));
        image.fill(Qt::white);
        document.documentLayout()->setPaintDevice(&image);
        document.setPageSize(QSizeF(width - 2 * margin, height - 2 * margin));
        QPainter painter(&image);
        painter.translate(margin, margin);
        document.drawContents(&painter, QRectF(0, 0, width - 2 * margin, height - 2 * margin));
        return image;
    }

    QWidget* showDialog(QWidget* parent, const Facts& facts)
    {
        auto dialog = new Dialog(parent, facts);
        dialog->open();
        return dialog;
    }

    void install(MainWindow* window, DatabaseTabWidget* tabs)
    {
        auto action = new QAction(icons()->icon(QStringLiteral("document-export")), Text::tr("Emergency sheet…"), window);
        action->setObjectName(QStringLiteral("actionEmergencySheet"));
        action->setEnabled(false);
        if (auto menu = window->findChild<QMenu*>(QStringLiteral("menuFile"))) {
            if (auto before = window->findChild<QAction*>(QStringLiteral("actionReports"))) {
                menu->insertAction(before, action);
            } else {
                menu->addAction(action);
            }
        }

        const auto refresh = [action, tabs] {
            const auto current = tabs->currentDatabaseWidget();
            action->setEnabled(current && !current->isLocked() && current->database()
                               && current->database()->isInitialized());
        };
        QObject::connect(tabs, &DatabaseTabWidget::activeDatabaseChanged, action, refresh);
        QObject::connect(tabs, &DatabaseTabWidget::databaseUnlocked, action, refresh);
        QObject::connect(tabs, &DatabaseTabWidget::databaseLocked, action, refresh);
        QObject::connect(tabs, &DatabaseTabWidget::databaseOpened, action, refresh);
        QObject::connect(tabs, &DatabaseTabWidget::databaseClosed, action, refresh);

        QObject::connect(action, &QAction::triggered, window, [window, tabs] {
            const auto current = tabs->currentDatabaseWidget();
            if (!isActive() || !current || current->isLocked()) {
                return;
            }
            showDialog(window, readFacts(current->database().data()));
        });
    }
} // namespace Qafl::EmergencySheet
