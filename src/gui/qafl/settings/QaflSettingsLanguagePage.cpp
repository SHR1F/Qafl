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

#include "gui/styles/qafl/QaflDialogs.h"
#include "gui/styles/qafl/QaflIcons.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/qafl/shell/QaflLinks.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflMotion.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/qafl/entry/QaflSiteLogos.h"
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
#include "gui/qafl/vault/QaflOpenFromCloud.h"
#include "gui/qafl/updater/QaflUpdater.h"
#include "cloud/CloudSyncManager.h"
#include "cloud/DropboxProvider.h"
#include "cloud/GoogleDriveProvider.h"
#include "cloud/OAuthLoopback.h"
#include "cloud/SyncedFolderProvider.h"
#include "cloud/WebDavProvider.h"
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
    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::SettingsPages)
        };
    } // namespace

    namespace detail
    {
            void SettingsController::buildLanguagePage(QWidget* generalWidget, QWidget* generalContents)
            {
                auto page = createScrollPage(m_stack, "qaflSettingsLanguageScroll", "qaflSettingsLanguagePage");
                makePageTitle(page, Text::tr("Language"));

                auto language = addSection(page, Text::tr("Display language"), "qaflSectionLanguage");
                if (auto* restartHint = findWidget<QLabel>(generalContents, "languageLabel_3", generalWidget)) {
                    restartHint->hide();
                }

                m_languageCombo = findWidget<QComboBox>(generalContents, "languageComboBox", generalWidget);
                m_languageQuickSeg = new SettingsSegmented(language.card);
                m_languageQuickSeg->setObjectName(QStringLiteral("qaflLanguageQuickSegmented"));
                auto* enBtn = m_languageQuickSeg->addSegment(
                    QStringLiteral("qaflLangQuickEn"),
                    QStringLiteral("English"),
                    QStringLiteral("en"),
                    Text::tr("Switch Qafl display language to English."));
                auto* arBtn = m_languageQuickSeg->addSegment(
                    QStringLiteral("qaflLangQuickAr"),
                    QString::fromUtf8("\xD8\xA7\xD9\x84\xD8\xB9\xD8\xB1\xD8\xA8\xD9\x8A\xD8\xA9"),
                    QStringLiteral("ar"),
                    Text::tr("Switch Qafl display language to Arabic."));
                const auto pickQuickLang = [this](const QString& code) {
                    if (!m_languageCombo) {
                        return;
                    }
                    int idx = m_languageCombo->findData(code);
                    if (idx < 0) {
                        for (int i = 0; i < m_languageCombo->count(); ++i) {
                            if (m_languageCombo->itemData(i).toString().startsWith(code + QLatin1Char('_'))) {
                                idx = i;
                                break;
                            }
                        }
                    }
                    if (idx >= 0) {
                        m_languageCombo->setCurrentIndex(idx);
                    }
                };
                connect(enBtn, &QToolButton::clicked, this, [pickQuickLang] { pickQuickLang(QStringLiteral("en")); });
                connect(arBtn, &QToolButton::clicked, this, [pickQuickLang] { pickQuickLang(QStringLiteral("ar")); });
                addSettingsRow(
                    page,
                    language,
                    Text::tr("Quick switch"),
                    Text::tr("Qafl is designed natively for English (LTR) and Arabic (RTL)."),
                    m_languageQuickSeg);
                page.tabOrder.append(enBtn);
                page.tabOrder.append(arBtn);

                if (m_languageCombo) {
                    connect(m_languageCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this] {
                        syncLanguageQuickSegment();
                    });
                }
                addLabeledOption(
                    page,
                    language,
                    findWidget<QLabel>(generalContents, "languageLabel_2", generalWidget),
                    m_languageCombo,
                    Text::tr("Choose any supported display language. Restart Qafl to apply a language change."));
                finalizeSection(language);

                // Non-modal inline restart banner (shown only when a language change is pending).
                m_languageRestartBanner = new QFrame(page.column);
                m_languageRestartBanner->setObjectName(QStringLiteral("qaflLanguageRestartBanner"));
                m_languageRestartBanner->setProperty("qaflSettingsCallout", QStringLiteral("warning"));
                auto* bannerLayout = new QHBoxLayout(m_languageRestartBanner);
                bannerLayout->setContentsMargins(Metrics::margins(14, 10));
                bannerLayout->setSpacing(Metrics::s(Metrics::Space3));
                auto* bannerLabel = new QLabel(Text::tr("Restart Qafl to apply the new display language."), m_languageRestartBanner);
                bannerLabel->setWordWrap(true);
                bannerLabel->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                Type::apply(bannerLabel, Type::bodyStrong);
                auto* restartBtn = new QPushButton(Text::tr("Restart now"), m_languageRestartBanner);
                restartBtn->setObjectName(QStringLiteral("qaflLanguageRestartButton"));
                restartBtn->setProperty("qaflDialogAction", QStringLiteral("primary"));
                restartBtn->setAccessibleName(Text::tr("Restart now"));
                restartBtn->setAccessibleDescription(Text::tr("Restart Qafl immediately to switch display language."));
                connect(restartBtn, &QPushButton::clicked, this, [this] {
                    if (auto* mw = qobject_cast<MainWindow*>(m_dialog->window())) {
                        mw->restartApp(Text::tr("Restart Qafl now to apply the new language?"));
                    }
                });
                bannerLayout->addWidget(bannerLabel, 1);
                bannerLayout->addWidget(restartBtn, 0);
                m_languageRestartBanner->hide();
                page.layout->addWidget(m_languageRestartBanner);
                page.tabOrder.append(restartBtn);

                recordTabOrder(page.tabOrder);
                registerPage(Text::tr("Language"), "web", page.scroll);
            }

            void SettingsController::syncLanguageQuickSegment()
            {
                if (!m_languageQuickSeg || !m_languageCombo) {
                    return;
                }
                const QString code = m_languageCombo->currentData().toString();
                if (code == QLatin1String("ar") || code.startsWith(QLatin1String("ar_"))) {
                    m_languageQuickSeg->setCurrentValue(QStringLiteral("ar"));
                } else if (code == QLatin1String("en") || code.startsWith(QLatin1String("en_"))) {
                    m_languageQuickSeg->setCurrentValue(QStringLiteral("en"));
                } else {
                    m_languageQuickSeg->setCurrentValue(QVariant());
                }
            }
    } // namespace detail
} // namespace Qafl::SettingsPages
