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

        // 100% offline Site Logo resolution lab (mirrors QaflIcons/SiteLogos rules, zero network calls).
        class OfflineLogoLab final : public QWidget
        {
        public:
            explicit OfflineLogoLab(QWidget* parent)
                : QWidget(parent)
            {
                setObjectName(QStringLiteral("qaflOfflineLogoLab"));
                auto* root = new QVBoxLayout(this);
                root->setContentsMargins(0, 0, 0, 0);
                root->setSpacing(Metrics::s(10));

                auto* inputRow = new QHBoxLayout();
                inputRow->setContentsMargins(0, 0, 0, 0);
                inputRow->setSpacing(Metrics::s(Metrics::Space3));

                m_preview = new QLabel(this);
                m_preview->setObjectName(QStringLiteral("qaflLogoLabPreview"));
                m_preview->setFixedSize(Metrics::s(40), Metrics::s(40));
                m_preview->setAlignment(Qt::AlignCenter);
                inputRow->addWidget(m_preview, 0, Qt::AlignTop);

                auto* inputCol = new QVBoxLayout();
                inputCol->setContentsMargins(0, 0, 0, 0);
                inputCol->setSpacing(Metrics::s(6));

                m_input = new QLineEdit(this);
                m_input->setObjectName(QStringLiteral("qaflLogoLabInput"));
                m_input->setText(QStringLiteral("https://gist.github.com/alex"));
                m_input->setPlaceholderText(QStringLiteral("https://example.com"));
                m_input->setAccessibleName(Text::tr("Try a website address"));
                m_input->setAccessibleDescription(
                    Text::tr("Test how Qafl matches a website address to a built-in logo offline without contacting any server."));
                Qafl::setLtrText(m_input);
                m_input->setLayoutDirection(Qt::LeftToRight);
                inputCol->addWidget(m_input);

                auto* chipsRow = new QHBoxLayout();
                chipsRow->setContentsMargins(0, 0, 0, 0);
                chipsRow->setSpacing(Metrics::s(6));
                const std::array<const char*, 5> examples{
                    "https://gist.github.com/alex",
                    "https://mail.google.com",
                    "https://github-login.example",
                    "https://payroll.corp.internal",
                    "http://192.168.1.1",
                };
                for (const char* urlStr : examples) {
                    const QString fullUrl = QString::fromLatin1(urlStr);
                    const QString host = QUrl(fullUrl).host();
                    auto* chip = new QPushButton(Qafl::isolateLtr(host), this);
                    chip->setProperty("qaflDialogAction", QStringLiteral("ghost"));
                    chip->setAccessibleName(host);
                    chip->setAccessibleDescription(Text::tr("Test %1 in the offline logo lab.").arg(host));
                    Type::apply(chip, Type::caption);
                    connect(chip, &QPushButton::clicked, this, [this, fullUrl] {
                        m_input->setText(fullUrl);
                    });
                    chipsRow->addWidget(chip);
                    m_tabControls.append(chip);
                }
                chipsRow->addStretch(1);
                inputCol->addLayout(chipsRow);

                m_trace = new QLabel(this);
                m_trace->setObjectName(QStringLiteral("qaflLogoLabTrace"));
                m_trace->setWordWrap(true);
                m_trace->setAlignment(Qt::AlignLeading | Qt::AlignTop);
                m_trace->setProperty("qaflSecondary", true);
                Type::apply(m_trace, Type::caption);
                inputCol->addWidget(m_trace);

                inputRow->addLayout(inputCol, 1);
                root->addLayout(inputRow);

                connect(m_input, &QLineEdit::textChanged, this, &OfflineLogoLab::evaluate);
                installThemeRefresh(this, [this] { evaluate(); });
                evaluate();
            }

            void appendToTabOrder(QVector<QWidget*>& order) const
            {
                order.append(m_input);
                for (auto* btn : m_tabControls) {
                    order.append(btn);
                }
            }

            QLineEdit* input() const
            {
                return m_input;
            }

        private:
            static const QJsonObject& catalogDomains()
            {
                static const auto domains = [] {
                    IconTheme::name();
                    QFile f(QStringLiteral(":/qafl/brands/brands/brands.json"));
                    if (!f.open(QIODevice::ReadOnly)) {
                        return QJsonObject{};
                    }
                    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
                    if (!doc.isObject()) {
                        return QJsonObject{};
                    }
                    return doc.object().value(QStringLiteral("domains")).toObject();
                }();
                return domains;
            }

            static bool isPrivateHost(const QString& host)
            {
                if (host.isEmpty() || host == QLatin1String("localhost") || !host.contains(QLatin1Char('.'))) {
                    return true;
                }
                for (const auto suffix : {QLatin1String(".local"),
                                          QLatin1String(".lan"),
                                          QLatin1String(".internal"),
                                          QLatin1String(".corp"),
                                          QLatin1String(".intranet"),
                                          QLatin1String(".home.arpa")}) {
                    if (host.endsWith(suffix)) {
                        return true;
                    }
                }
                QHostAddress addr;
                if (addr.setAddress(host)) {
                    if (addr.isLoopback() || addr.isLinkLocal() || addr.isMulticast() || addr.isBroadcast()) {
                        return true;
                    }
                    if (addr.protocol() == QAbstractSocket::IPv4Protocol) {
                        const quint32 ip = addr.toIPv4Address();
                        if (ip == 0 || (ip >> 24) == 10 || ((ip >> 20) == (172U << 4 | 1U))
                            || ((ip >> 16) == 0xC0A8U) || ((ip >> 22) == (100U << 2 | 1U))) {
                            return true;
                        }
                    }
                }
                return false;
            }

            static QPixmap renderBrandPreview(const QString& slug, int side, qreal dpr)
            {
                const QString svgPath = QStringLiteral(":/qafl/brands/brands/%1.svg").arg(slug);
                QSvgRenderer renderer(svgPath);
                if (!renderer.isValid()) {
                    return {};
                }
                const auto t = current();
                const int px = qRound(side * dpr);
                QPixmap out(px, px);
                out.setDevicePixelRatio(dpr);
                out.fill(Qt::transparent);
                QPainter p(&out);
                p.setRenderHint(QPainter::Antialiasing);
                p.setBrush(QColor(t.logoPlate));
                p.setPen(QPen(QColor(t.logoPlateBorder), 1.0));
                p.drawRoundedRect(QRectF(0.5, 0.5, side - 1.0, side - 1.0), side * 0.25, side * 0.25);
                const qreal inset = side * 0.2;
                renderer.render(&p, QRectF(inset, inset, side - inset * 2.0, side - inset * 2.0));
                return out;
            }

            void evaluate()
            {
                const QString raw = m_input->text().trimmed();
                QUrl url = QUrl::fromUserInput(raw);
                QString host = url.host().toLower();
                if (host.startsWith(QLatin1String("www."))) {
                    host.remove(0, 4);
                }

                QStringList steps;
                QString matchedSlug;
                if (host.isEmpty()) {
                    steps.append(Text::tr("Enter a website address to trace logo resolution."));
                } else if (isPrivateHost(host)) {
                    steps.append(Text::tr("Private or intranet address — skipped (never fetched)."));
                    steps.append(Text::tr("Fallback: letter tile."));
                } else {
                    const auto& domains = catalogDomains();
                    if (const auto exact = domains.value(host).toString(); !exact.isEmpty()) {
                        matchedSlug = exact;
                        steps.append(Text::tr("Exact catalog match: %1").arg(Qafl::isolateLtr(exact)));
                    } else {
                        int dot = host.indexOf(QLatin1Char('.'));
                        while (dot > 0) {
                            const QString parent = host.mid(dot + 1);
                            if (!parent.contains(QLatin1Char('.'))) {
                                break;
                            }
                            if (const auto found = domains.value(parent).toString(); !found.isEmpty()) {
                                matchedSlug = found;
                                steps.append(Text::tr("Parent domain match (%1): %2")
                                                 .arg(Qafl::isolateLtr(parent), Qafl::isolateLtr(found)));
                                break;
                            }
                            dot = host.indexOf(QLatin1Char('.'), dot + 1);
                        }
                        if (matchedSlug.isEmpty()) {
                            steps.append(Text::tr("No built-in catalog match (look-alike and unknown domains are not guessed)."));
                            steps.append(Text::tr("Fallback: letter tile."));
                        }
                    }
                }

                m_trace->setText(steps.join(QLatin1Char('\n')));
                const qreal dpr = devicePixelRatioF();
                QPixmap pm;
                if (!matchedSlug.isEmpty()) {
                    pm = renderBrandPreview(matchedSlug, 40, dpr);
                }
                if (pm.isNull()) {
                    const QString label = host.isEmpty() ? QStringLiteral("?") : host;
                    pm = IconTheme::letterTile(IconTheme::letters(label), IconTheme::letterTileHue(label), 40, dpr);
                }
                m_preview->setPixmap(pm);
            }

            QLabel* m_preview = nullptr;
            QLineEdit* m_input = nullptr;
            QLabel* m_trace = nullptr;
            QVector<QPushButton*> m_tabControls;
        };
    } // namespace

    namespace detail
    {
            void SettingsController::buildSiteLogosPage(QWidget* generalContents)
            {
                auto page = createScrollPage(m_stack, "qaflSettingsLogosScroll", "qaflSettingsLogosPage");
                makePageTitle(page, Text::tr("Site logos"));

                auto logos = addSection(page, Text::tr("Logo sources"), "qaflSectionLogos");
                auto* catalogBadge = new QLabel(Text::tr("Always on (offline)"), logos.card);
                catalogBadge->setProperty("qaflSecondary", true);
                Type::apply(catalogBadge, Type::captionStrong);
                addSettingsRow(
                    page,
                    logos,
                    Text::tr("Show logos from Qafl's built-in catalog"),
                    Text::tr("Offline. Matches website addresses on this device without contacting any server."),
                    catalogBadge);

#ifdef KPXC_FEATURE_NETWORK
                if (auto* fetchCheck = findWidget<QCheckBox>(generalContents, "qaflFetchSiteLogos")) {
                    connect(fetchCheck, &QCheckBox::toggled, this, &Settings::setFetchSiteLogos);
                    addCheckOption(page, logos, fetchCheck, Settings::fetchSiteLogosDescription());
                }
                auto* getLogos = new QPushButton(SiteLogos::backfillTitle(), logos.card);
                getLogos->setObjectName(QStringLiteral("qaflBackfillSiteLogosButton"));
                getLogos->setAccessibleName(SiteLogos::backfillTitle());
                getLogos->setAccessibleDescription(
                    Text::tr("Download missing website logos for items in the current vault."));
                addSettingsRow(page,
                               logos,
                               Text::tr("Download missing logos"),
                               Text::tr("Fetch logos for items in the active vault that have no built-in match."),
                               getLogos);
                page.tabOrder.append(getLogos);

                auto* window = qobject_cast<MainWindow*>(m_dialog->window());
                auto* tabs = window ? window->findChild<DatabaseTabWidget*>(QStringLiteral("tabWidget")) : nullptr;
                const auto refreshBackfill = [tabs, getLogos] {
                    getLogos->setEnabled(tabs && SiteLogos::canFetchForVault(tabs->currentDatabaseWidget()));
                };
                if (tabs) {
                    connect(tabs, &DatabaseTabWidget::activeDatabaseChanged, getLogos, refreshBackfill);
                    connect(tabs, &DatabaseTabWidget::databaseLocked, getLogos, refreshBackfill);
                    connect(tabs, &DatabaseTabWidget::databaseUnlocked, getLogos, refreshBackfill);
                    connect(getLogos, &QPushButton::clicked, tabs, [tabs] {
                        SiteLogos::backfillVault(tabs->currentDatabaseWidget());
                    });
                }
                refreshBackfill();

                auto* clearCache = new QPushButton(Text::tr("Clear cached logos"), logos.card);
                clearCache->setObjectName(QStringLiteral("qaflClearLogoCacheButton"));
                clearCache->setProperty("qaflDialogAction", QStringLiteral("secondary"));
                clearCache->setAccessibleName(Text::tr("Clear cached logos"));
                clearCache->setAccessibleDescription(
                    Text::tr("Remove website logos stored locally in the 30-day cache."));
                connect(clearCache, &QPushButton::clicked, clearCache, [clearCache] {
                    SiteLogos::clearLogoCache();
                    clearCache->setText(Text::tr("Cleared cached logos"));
                });
                addSettingsRow(page,
                               logos,
                               Text::tr("Cached website logos"),
                               Text::tr("Fetched logos are stored locally for 30 days, then checked again."),
                               clearCache);
                page.tabOrder.append(clearCache);
#else
                Q_UNUSED(generalContents);
#endif
                finalizeSection(logos);

                auto labSection = addSection(page, Text::tr("Try a website address"), "qaflSectionLogoLab");
                auto* lab = new OfflineLogoLab(labSection.card);
                addOptionRow(labSection, lab, false);
                ++labSection.visibleOptions;
                lab->appendToTabOrder(page.tabOrder);
                finalizeSection(labSection);

                recordTabOrder(page.tabOrder);
                registerPage(Text::tr("Site logos"), "favicon-download", page.scroll);
            }
    } // namespace detail
} // namespace Qafl::SettingsPages
