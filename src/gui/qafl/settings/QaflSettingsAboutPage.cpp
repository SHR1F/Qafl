/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "config-keepassx.h"
#include "core/Tools.h"
#include "crypto/Crypto.h"
#include "gui/AboutDialog.h"
#include "gui/ApplicationSettingsWidget.h"
#include "gui/MainWindow.h"
#include "gui/qafl/settings/QaflSettingsPages_p.h"
#include "gui/qafl/shell/QaflLinks.h"
#include "gui/styles/qafl/QaflMark.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflRows.h"
#include "gui/styles/qafl/QaflType.h"
#ifdef KPXC_FEATURE_NETWORK
#include "gui/qafl/updater/QaflUpdater.h"
#endif

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QUrl>
#include <QVBoxLayout>

namespace Qafl::SettingsPages
{
    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::SettingsPages)
        };
    } // namespace
} // namespace Qafl::SettingsPages

namespace Qafl::SettingsPages::detail
{
    namespace
    {
        // The app's own mark, the ق with its bolt open.
        class Portrait final : public QWidget
        {
        public:
            explicit Portrait(QWidget* parent)
                : QWidget(parent)
            {
                setFixedSize(Metrics::size(Side, Side));
                installThemeRefresh(this, [this] { update(); });
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                Mark::paint(painter, QRectF(rect()), Mark::Open);
            }

        private:
            static constexpr int Side = 64;
        };

        void visit(const QString& address)
        {
            QDesktopServices::openUrl(QUrl(address));
        }
    } // namespace

    void SettingsController::buildAboutPage()
    {
        auto page = createScrollPage(m_stack, "qaflSettingsAboutScroll", "qaflSettingsAboutPage");
        makePageTitle(page, Text::tr("About Qafl"));
        addAboutHeader(page);

        auto rows = addSection(page, {}, "qaflSectionAbout");
        auto* news = addActionRow(page,
                                  rows,
                                  "qaflAboutNews",
                                  QStringLiteral("system-software-update"),
                                  Text::tr("What is new"),
                                  Text::tr("Every version and what changed in it."));
        news->setEnd(ListRow::End::Outside);
        connect(news, &ListRow::clicked, this, [] { visit(QLatin1String(qaflRepo) + QStringLiteral("/releases")); });
        opens(addActionRow(page,
                           rows,
                           "qaflAboutShortcuts",
                           QStringLiteral("keyboard-shortcuts"),
                           Text::tr("Keyboard shortcuts"),
                           Text::tr("All of them on one page.")),
              "actionKeyboardShortcuts",
              false);
        auto* copy = addActionRow(page,
                                  rows,
                                  "qaflAboutCopyDetails",
                                  QStringLiteral("clipboard-text"),
                                  Text::tr("Copy details for a bug report"),
                                  Text::tr("Versions only. No names, no passwords."));
        copy->setEnd(ListRow::End::Nothing);
        copy->setEndText(Text::tr("Copy"));
        connect(copy, &ListRow::clicked, this, [copy] {
            // Plain text that holds no secret, so it stays on the clipboard like any other copy.
            const QStringList details{
                QStringLiteral("Qafl " QAFL_VERSION_DISPLAY), Tools::debugInfo(), Crypto::debugInfo()};
            QApplication::clipboard()->setText(details.join(QLatin1Char('\n')));
            copy->setEndText(Text::tr("Copied"));
        });
        connect(m_dialog, &ApplicationSettingsWidget::settingsLoaded, copy, [copy] { copy->setEndText(Text::tr("Copy")); });
        auto* problem = addActionRow(page,
                                     rows,
                                     "qaflAboutProblem",
                                     QStringLiteral("bugreport"),
                                     Text::tr("Report a problem"),
                                     Text::tr("On Qafl's page on GitHub."));
        problem->setEnd(ListRow::End::Outside);
        connect(problem, &ListRow::clicked, this, [] { visit(QLatin1String(qaflIssues)); });
        finalizeSection(rows);

        auto thanks = addSection(page, Text::tr("Built on KeePassXC"), "qaflSectionThanks");
        auto* people = addActionRow(page,
                                    thanks,
                                    "qaflSettingsAboutDialogButton",
                                    QStringLiteral("help-about"),
                                    Text::tr("Everyone who made it"),
                                    Text::tr("Free software under the GPL. Based on KeePassXC %1.")
                                        .arg(ltrIsolate(QStringLiteral(KEEPASSXC_VERSION))));
        connect(people, &ListRow::clicked, this, [this] {
            auto* about = new AboutDialog(m_dialog->window());
            about->setAttribute(Qt::WA_DeleteOnClose);
            about->open();
        });
        auto* donate = addActionRow(page,
                                    thanks,
                                    "qaflAboutDonate",
                                    QStringLiteral("donate"),
                                    Text::tr("Support KeePassXC"),
                                    Text::tr("The people whose work keeps Qafl safe."));
        donate->setEnd(ListRow::End::Outside);
        connect(donate, &ListRow::clicked, this, [] { visit(QStringLiteral("https://keepassxc.org/donate")); });
        opens(addActionRow(page,
                           thanks,
                           "qaflAboutClassicLook",
                           QStringLiteral("monitor"),
                           Text::tr("KeePassXC's own look"),
                           Text::tr("The old windows and menus. The way back is there under View, Theme.")),
              "actionThemeClassic",
              false);
        finalizeSection(thanks);

        auto* promise = makeCaption(
            page.column,
            Text::tr("Qafl has no accounts and no servers. It uses the internet only for what you turn on: updates, "
                     "site logos, the leak check and sync."));
        promise->setObjectName(QStringLiteral("qaflAboutNetworkNote"));
        promise->setProperty("qaflSettingsSectionContainer", true);
        promise->setContentsMargins(Metrics::s(RowPadding), 0, Metrics::s(RowPadding), 0);
        page.layout->addWidget(promise);

        recordTabOrder(page.tabOrder);
        registerPage(AboutPage, Text::tr("About Qafl"), "help-about", page.scroll);
    }

    void SettingsController::addAboutHeader(CalmPage& page)
    {
        auto* header = new QWidget(page.column);
        header->setObjectName(QStringLiteral("qaflSettingsAboutHeader"));
        header->setProperty("qaflSettingsSectionContainer", true);
        auto* line = new QHBoxLayout(header);
        line->setContentsMargins(0, 0, 0, 0);
        line->setSpacing(Metrics::s(Metrics::Space4));
        line->addWidget(new Portrait(header));
        auto* words = new QVBoxLayout;
        words->setSpacing(Metrics::s(2));
        auto* name = new QLabel(Text::tr("Qafl"), header);
        name->setObjectName(QStringLiteral("qaflSettingsAboutTitle"));
        Type::apply(name, Type::title);
        words->addWidget(name);
        auto* version =
            new QLabel(Text::tr("Version %1").arg(ltrIsolate(QStringLiteral(QAFL_VERSION_DISPLAY))), header);
        version->setObjectName(QStringLiteral("qaflSettingsAboutVersion"));
        version->setTextInteractionFlags(Qt::TextSelectableByMouse);
        version->setProperty("qaflSecondary", true);
        Type::apply(version, Type::body);
        words->addWidget(version);
        line->addLayout(words, 1);
#ifdef KPXC_FEATURE_NETWORK
        auto* updates = new QPushButton(Text::tr("Check for updates"), header);
        updates->setObjectName(QStringLiteral("qaflSettingsCheckUpdates"));
        updates->setAccessibleDescription(Text::tr("Asks GitHub for the newest version of Qafl."));
        connect(updates, &QPushButton::clicked, this, [this] { Updater::UpdateDialog::openForCheck(m_dialog->window()); });
        line->addWidget(updates);
        page.tabOrder.append(updates);
#endif
        page.layout->addWidget(header);
    }
} // namespace Qafl::SettingsPages::detail
