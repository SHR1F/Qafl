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

#include "gui/qafl/entry/QaflEnrollTotp.h"
#include "gui/styles/qafl/QaflMetrics.h"

#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflTokens.h"
#include "gui/styles/qafl/QaflType.h"
#include "browser/BrowserService.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "gui/DatabaseWidget.h"

#include <QCloseEvent>
#include <QCoreApplication>
#include <QDateTime>
#include <QFrame>
#include <QHBoxLayout>
#include <QJsonObject>
#include <QLabel>
#include <QListWidget>
#include <QListWidgetItem>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpression>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

namespace Qafl::EnrollTotp
{
    namespace
    {
        void overwriteString(QString& value)
        {
            if (!value.isEmpty()) {
                for (int i = 0; i < value.size(); ++i) {
                    value[i] = QChar(u'\0');
                }
                value.clear();
            }
        }

        QString normalizeAlphaNum(const QString& input)
        {
            QString out;
            out.reserve(input.size());
            for (const QChar ch : input) {
                if (ch.isLetterOrNumber()) {
                    out.append(ch.toLower());
                }
            }
            return out;
        }

        QString extractHost(const QString& originOrUrl)
        {
            const QString trimmed = originOrUrl.trimmed();
            if (trimmed.isEmpty()) {
                return {};
            }
            QUrl u(trimmed);
            if (u.host().isEmpty() && !trimmed.contains(QStringLiteral("://"))) {
                u = QUrl(QStringLiteral("https://") + trimmed);
            }
            QString host = u.host().toLower();
            if (host.startsWith(QLatin1String("www."))) {
                host.remove(0, 4);
            }
            return host;
        }

        QString deriveTitle(const ParsedTotp& parsed, const QString& origin)
        {
            if (!parsed.issuer.trimmed().isEmpty()) {
                return parsed.issuer.trimmed();
            }
            const QUrl originUrl(origin.trimmed());
            if (!originUrl.host().isEmpty()) {
                return originUrl.host();
            }
            if (!origin.trimmed().isEmpty()) {
                return origin.trimmed();
            }
            if (!parsed.account.trimmed().isEmpty()) {
                return parsed.account.trimmed();
            }
            return QCoreApplication::translate("QaflEnrollTotp", "New login with a one-time code");
        }

        bool sameAccount(const Entry* entry, const QString& account)
        {
            return entry->username().trimmed().compare(account.trimmed(), Qt::CaseInsensitive) == 0;
        }

        // The only match of a site can be another account of it: ask instead of offering to replace its code.
        bool isOtherAccount(const QList<Entry*>& matched, const QString& rawUri)
        {
            if (matched.size() != 1 || !matched.first() || matched.first()->username().trimmed().isEmpty()) {
                return false;
            }
            QString ignored;
            const auto parsed = parseAndValidateUri(rawUri, ignored);
            if (!parsed) {
                return false;
            }
            overwriteString(parsed->settings->key);
            return !parsed->account.trimmed().isEmpty() && !sameAccount(matched.first(), parsed->account);
        }
    } // namespace

    std::optional<ParsedTotp> parseAndValidateUri(const QString& rawUri, QString& errorOut)
    {
        errorOut.clear();
        const QString trimmed = rawUri.trimmed();
        if (trimmed.isEmpty()) {
            errorOut = QCoreApplication::translate("QaflEnrollTotp", "No authenticator setup link was provided.");
            return std::nullopt;
        }
        if (trimmed.size() > MAX_URI_LENGTH) {
            errorOut = QCoreApplication::translate("QaflEnrollTotp",
                                                   "The authenticator link exceeds the 64 KiB maximum length.");
            return std::nullopt;
        }

        const QUrl url(trimmed);
        if (!url.isValid() || url.scheme().compare(QStringLiteral("otpauth"), Qt::CaseInsensitive) != 0) {
            errorOut = QCoreApplication::translate("QaflEnrollTotp",
                                                   "This link is not a valid TOTP setup code (otpauth://totp/).");
            return std::nullopt;
        }

        const QString kind = url.host();
        if (kind.compare(QStringLiteral("hotp"), Qt::CaseInsensitive) == 0) {
            errorOut = QCoreApplication::translate("QaflEnrollTotp",
                                                   "Only time-based codes (otpauth://totp/) are supported.");
            return std::nullopt;
        }
        if (kind.compare(QStringLiteral("totp"), Qt::CaseInsensitive) != 0) {
            errorOut = QCoreApplication::translate("QaflEnrollTotp",
                                                   "Only time-based codes (otpauth://totp/) are supported.");
            return std::nullopt;
        }

        const QUrlQuery query(url);
        const QString rawSecret = query.queryItemValue(QStringLiteral("secret"), QUrl::FullyDecoded).trimmed();
        static const QRegularExpression base32Re(QStringLiteral("^[A-Za-z2-7=\\s]+$"));
        if (rawSecret.isEmpty() || !base32Re.match(rawSecret).hasMatch()) {
            errorOut = QCoreApplication::translate("QaflEnrollTotp", "Could not read the TOTP secret or parameters.");
            return std::nullopt;
        }

        auto settings = Totp::parseSettings(trimmed);
        if (!settings) {
            errorOut = QCoreApplication::translate("QaflEnrollTotp", "Could not read the TOTP secret or parameters.");
            return std::nullopt;
        }

        const QString validation = Totp::checkValidSettings(settings);
        if (!validation.isEmpty()) {
            if (!settings->key.isEmpty()) {
                overwriteString(settings->key);
            }
            errorOut = validation;
            return std::nullopt;
        }

        bool validCode = false;
        const QString sample = Totp::generateTotp(settings, &validCode);
        if (!validCode || sample.isEmpty()) {
            if (!settings->key.isEmpty()) {
                overwriteString(settings->key);
            }
            errorOut = QCoreApplication::translate("QaflEnrollTotp", "The authenticator secret could not generate a code.");
            return std::nullopt;
        }

        QString label = url.path(QUrl::FullyDecoded);
        if (label.startsWith(QLatin1Char('/'))) {
            label.remove(0, 1);
        }
        label = label.trimmed();

        QString pathIssuer;
        QString account = label;
        const int colonIdx = label.indexOf(QLatin1Char(':'));
        if (colonIdx >= 0) {
            pathIssuer = label.left(colonIdx).trimmed();
            account = label.mid(colonIdx + 1).trimmed();
        }

        const QString queryIssuer = query.queryItemValue(QStringLiteral("issuer"), QUrl::FullyDecoded).trimmed();

        ParsedTotp parsed;
        parsed.issuer = !queryIssuer.isEmpty() ? queryIssuer : pathIssuer;
        parsed.account = account;
        parsed.label = label;
        parsed.settings = std::move(settings);
        parsed.digits = parsed.settings->digits;
        parsed.period = parsed.settings->step;
        return parsed;
    }

    bool isOriginIssuerMismatch(const QString& origin, const QString& issuer, bool hasMatchedEntries)
    {
        const QString host = extractHost(origin);
        const QString trimmedIssuer = issuer.trimmed();
        if (host.isEmpty() || trimmedIssuer.isEmpty()) {
            return false;
        }

        const QString lowerIssuer = trimmedIssuer.toLower();
        // Case 1: Issuer itself looks like a domain (e.g. "github.com") -> host must match or be a subdomain.
        if (lowerIssuer.contains(QLatin1Char('.')) && !lowerIssuer.contains(QLatin1Char(' '))) {
            const QString issuerHost = extractHost(lowerIssuer);
            if (!issuerHost.isEmpty() && host != issuerHost && !host.endsWith(QLatin1Char('.') + issuerHost)) {
                return true;
            }
            return false;
        }

        const QString normIssuer = normalizeAlphaNum(trimmedIssuer);
        if (normIssuer.size() < 3) {
            return false;
        }

        const QStringList labels = host.split(QLatin1Char('.'), Qt::SkipEmptyParts);
        if (labels.isEmpty()) {
            return false;
        }
        // Registrable label is the second-to-last label (e.g. "github" in "auth.github.com",
        // or "github-login" in "github-login.example").
        const QString primaryLabel = labels.size() >= 2 ? labels.at(labels.size() - 2) : labels.first();
        const QString normPrimary = normalizeAlphaNum(primaryLabel);

        // Exact or clean prefix match between primary label and issuer (e.g. "example" <-> "examplesite",
        // "github" <-> "github") is safe.
        if (primaryLabel == normIssuer || normPrimary == normIssuer
            || (!normPrimary.isEmpty() && normIssuer.startsWith(normPrimary))) {
            return false;
        }

        // Case 2: Lookalike/impersonation domain (e.g. "github-login.example" or "mygithub-auth.com" for "GitHub").
        if (primaryLabel.contains(normIssuer) || normPrimary.contains(normIssuer)) {
            return true;
        }

        // Case 3: Matched entries exist on a tab whose host does not relate to the QR issuer at all.
        if (hasMatchedEntries && !host.contains(normIssuer)) {
            return true;
        }

        return false;
    }

    bool enrollFromUri(QWidget* parent,
                       DatabaseWidget* dbWidget,
                       const QString& rawUri,
                       const QString& origin,
                       Entry* target)
    {
        if (!dbWidget || dbWidget->isLocked() || !dbWidget->database()) {
            return false;
        }
        const QSharedPointer<Database> db = dbWidget->database();
        if (target) {
            Dialog dialog(parent, db, {target}, rawUri, origin);
            return dialog.exec() == QDialog::Accepted && !dialog.enrolledUuid().isNull();
        }
        QList<Entry*> matched;
        QString parseErr;
        const auto parsed = parseAndValidateUri(rawUri, parseErr);
        if (parsed && db->rootGroup()) {
            const QString targetHost = extractHost(origin);
            const QString normIssuer = normalizeAlphaNum(parsed->issuer);
            const QString account = parsed->account.trimmed();
            const QList<Entry*> allEntries = db->rootGroup()->entriesRecursive();
            for (Entry* entry : allEntries) {
                if (!entry || entry->isRecycled()) {
                    continue;
                }
                const QString entryHost = extractHost(entry->url());
                const QString entryTitleNorm = normalizeAlphaNum(entry->title());
                const bool hostMatches = !targetHost.isEmpty() && !entryHost.isEmpty()
                                         && (entryHost == targetHost || entryHost.endsWith(QLatin1Char('.') + targetHost)
                                             || targetHost.endsWith(QLatin1Char('.') + entryHost));
                const bool issuerMatches = !normIssuer.isEmpty()
                                           && ((!entryHost.isEmpty() && normalizeAlphaNum(entryHost).contains(normIssuer))
                                               || (!entryTitleNorm.isEmpty() && entryTitleNorm.contains(normIssuer)));
                if (hostMatches || issuerMatches) {
                    if (account.isEmpty() || sameAccount(entry, account) || matched.size() < 8) {
                        matched.append(entry);
                    }
                }
            }
            // The first one is preselected: the account in the code, when the vault has it.
            std::stable_partition(matched.begin(), matched.end(), [&account](const Entry* entry) {
                return !account.isEmpty() && sameAccount(entry, account);
            });
        }

        Dialog dialog(parent, db, matched, rawUri, origin, isOtherAccount(matched, rawUri));
        return dialog.exec() == QDialog::Accepted && !dialog.enrolledUuid().isNull();
    }

    Dialog::Dialog(QWidget* parent,
                   QSharedPointer<Database> db,
                   const QList<Entry*>& matchedEntries,
                   const QString& rawUri,
                   const QString& origin,
                   bool askWhichItem)
        : QDialog(parent)
        , m_db(std::move(db))
        , m_askWhichItem(askWhichItem)
        , m_origin(origin.trimmed())
        , m_rawUri(rawUri)
    {
        setObjectName(QStringLiteral("qaflEnrollTotpDialog"));
        setWindowTitle(tr("Save one-time code"));
        setModal(true);
        setMinimumWidth(Metrics::s(460));

        for (Entry* entry : matchedEntries) {
            if (entry) {
                m_matchedEntries.append(entry);
            }
        }

        buildUi();

        if (!m_db) {
            m_validationError = tr("Unlock a vault before saving a one-time code.");
            setState(State::InvalidUri);
        } else {
            m_parsed = parseAndValidateUri(m_rawUri, m_validationError);
            if (!m_parsed) {
                setState(State::InvalidUri);
            } else if (isOriginIssuerMismatch(m_origin, m_parsed->issuer, !m_matchedEntries.isEmpty())) {
                if (m_matchedEntries.size() == 1 && !m_askWhichItem) {
                    m_targetEntry = m_matchedEntries.first();
                    m_createNew = false;
                } else {
                    populateCandidateEntries();
                }
                setState(State::OriginMismatch);
            } else if (m_matchedEntries.size() == 1 && !m_askWhichItem) {
                m_targetEntry = m_matchedEntries.first();
                m_createNew = false;
                if (m_targetEntry && m_targetEntry->hasValidTotp()) {
                    setState(State::ReplaceWarning);
                } else {
                    setState(State::MatchedEntry);
                }
            } else {
                populateCandidateEntries();
                setState(State::ChooseOrCreate);
            }
        }

        Qafl::installThemeRefresh(this, [this]() { applyTheme(); });
        applyTheme();
    }

    Dialog::~Dialog()
    {
        wipeSecrets();
    }

    Dialog::State Dialog::state() const
    {
        return m_state;
    }

    QString Dialog::validationError() const
    {
        return m_validationError;
    }

    QString Dialog::previewCode() const
    {
        if (!m_parsed || !m_parsed->settings) {
            return {};
        }
        bool valid = false;
        const QString code = Totp::generateTotp(m_parsed->settings, &valid);
        return valid ? code : QString();
    }

    QUuid Dialog::enrolledUuid() const
    {
        return m_enrolledUuid;
    }

    bool Dialog::selectEntry(Entry* entry)
    {
        if (!entry) {
            return false;
        }
        m_targetEntry = entry;
        m_createNew = false;
        if (m_createRadio && m_createRadio->isChecked()) {
            m_createRadio->setChecked(false);
        }
        if (m_entryList) {
            for (int i = 0; i < m_entryList->count(); ++i) {
                auto* item = m_entryList->item(i);
                const QString uuid = item->data(Qt::UserRole).toString();
                if (uuid == entry->uuid().toString()) {
                    m_entryList->setCurrentRow(i);
                    break;
                }
            }
        }
        return true;
    }

    void Dialog::selectCreateNew()
    {
        m_createNew = true;
        m_targetEntry.clear();
        if (m_entryList) {
            // No current row either, so that a click on the row left before chooses it again.
            m_entryList->setCurrentRow(-1);
        }
        if (m_createRadio) {
            m_createRadio->setChecked(true);
        }
    }

    void Dialog::advance()
    {
        switch (m_state) {
        case State::InvalidUri:
        case State::Enrolled:
            return;
        case State::OriginMismatch:
            if (m_matchedEntries.size() == 1 && m_targetEntry && !m_askWhichItem) {
                if (m_targetEntry->hasValidTotp()) {
                    setState(State::ReplaceWarning);
                } else {
                    setState(State::MatchedEntry);
                }
            } else {
                populateCandidateEntries();
                setState(State::ChooseOrCreate);
            }
            return;
        case State::MatchedEntry:
            if (m_targetEntry && m_targetEntry->hasValidTotp()) {
                setState(State::ReplaceWarning);
            } else {
                setState(State::ConfirmPreview);
            }
            return;
        case State::ChooseOrCreate:
            if (!m_createNew && !m_targetEntry) {
                return;
            }
            if (!m_createNew && m_targetEntry && m_targetEntry->hasValidTotp()) {
                setState(State::ReplaceWarning);
            } else {
                setState(State::ConfirmPreview);
            }
            return;
        case State::ReplaceWarning:
            setState(State::ConfirmPreview);
            return;
        case State::ConfirmPreview:
            confirmEnroll();
            return;
        }
    }

    bool Dialog::confirmEnroll()
    {
        if (!m_db || !m_parsed || !m_parsed->settings) {
            setState(State::InvalidUri);
            return false;
        }

        const QSharedPointer<Totp::Settings> freshSettings = Totp::createSettings(m_parsed->settings->key,
                                                                                  m_parsed->settings->digits,
                                                                                  m_parsed->settings->step,
                                                                                  m_parsed->settings->format,
                                                                                  m_parsed->settings->encoder.shortName,
                                                                                  m_parsed->settings->algorithm);

        Entry* target = m_targetEntry.data();
        if (m_createNew || !target) {
            auto* root = m_db->rootGroup();
            if (!root) {
                return false;
            }
            target = new Entry();
            target->setUuid(QUuid::createUuid());
            target->setTitle(deriveTitle(*m_parsed, m_origin));
            if (!m_parsed->account.isEmpty()) {
                target->setUsername(m_parsed->account);
            }
            if (!m_origin.isEmpty()) {
                target->setUrl(m_origin);
            }
            target->setGroup(root);
        }

        target->setTotp(freshSettings);

        m_enrolledUuid = target->uuid();
        m_targetEntry = target;
        if (m_previewTimer) {
            m_previewTimer->stop();
        }
        setState(State::Enrolled);
        wipeSecrets();
        accept();
        return true;
    }

    bool Dialog::hasWipedSecrets() const
    {
        return m_secretsWiped && m_rawUri.isEmpty() && (!m_parsed || !m_parsed->settings || m_parsed->settings->key.isEmpty());
    }

    void Dialog::done(int result)
    {
        if (m_previewTimer) {
            m_previewTimer->stop();
        }
        wipeSecrets();
        QDialog::done(result);
    }

    void Dialog::closeEvent(QCloseEvent* event)
    {
        if (m_previewTimer) {
            m_previewTimer->stop();
        }
        wipeSecrets();
        QDialog::closeEvent(event);
    }

    void Dialog::buildUi()
    {
        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(Metrics::margins(20, 20));
        root->setSpacing(Metrics::s(Metrics::Space3));

        m_titleLabel = new QLabel(tr("Save one-time code to your vault"), this);
        m_titleLabel->setWordWrap(true);
        Qafl::Type::apply(m_titleLabel, Qafl::Type::title);
        root->addWidget(m_titleLabel);

        m_stateLabel = new QLabel(this);
        m_stateLabel->setObjectName(QStringLiteral("qaflEnrollTotpStateLabel"));
        m_stateLabel->setWordWrap(true);
        root->addWidget(m_stateLabel);

        m_accountLabel = new QLabel(this);
        m_accountLabel->setWordWrap(true);
        root->addWidget(m_accountLabel);

        m_errorBanner = new QFrame(this);
        m_errorBanner->setFrameShape(QFrame::NoFrame);
        auto* errLayout = new QVBoxLayout(m_errorBanner);
        errLayout->setContentsMargins(Metrics::margins(12, 10));
        m_errorLabel = new QLabel(m_errorBanner);
        m_errorLabel->setWordWrap(true);
        errLayout->addWidget(m_errorLabel);
        root->addWidget(m_errorBanner);

        m_entryList = new QListWidget(this);
        m_entryList->setObjectName(QStringLiteral("qaflEnrollTotpEntryList"));
        m_entryList->setSelectionMode(QAbstractItemView::SingleSelection);
        m_entryList->setMaximumHeight(Metrics::s(160));
        connect(m_entryList, &QListWidget::currentRowChanged, this, [this](int row) {
            if (row >= 0 && row < m_candidateEntries.size()) {
                m_targetEntry = m_candidateEntries.at(row);
                m_createNew = false;
                if (m_createRadio && m_createRadio->isChecked()) {
                    m_createRadio->setChecked(false);
                }
            }
        });
        root->addWidget(m_entryList);

        m_createRadio = new QRadioButton(tr("Create a new login item for this account"), this);
        m_createRadio->setObjectName(QStringLiteral("qaflEnrollTotpCreateRadio"));
        connect(m_createRadio, &QRadioButton::toggled, this, [this](bool checked) {
            if (checked) {
                selectCreateNew();
            }
        });
        root->addWidget(m_createRadio);

        m_replaceWarning = new QFrame(this);
        m_replaceWarning->setObjectName(QStringLiteral("qaflEnrollTotpReplaceWarning"));
        m_replaceWarning->setFrameShape(QFrame::NoFrame);
        auto* warnLayout = new QVBoxLayout(m_replaceWarning);
        warnLayout->setContentsMargins(Metrics::margins(12, 10));
        m_replaceWarningLabel = new QLabel(
            tr("This login already has a one-time code saved. Continuing will replace the existing secret."),
            m_replaceWarning);
        m_replaceWarningLabel->setWordWrap(true);
        warnLayout->addWidget(m_replaceWarningLabel);
        root->addWidget(m_replaceWarning);

        m_mismatchBanner = new QFrame(this);
        m_mismatchBanner->setObjectName(QStringLiteral("qaflEnrollTotpMismatchBanner"));
        m_mismatchBanner->setFrameShape(QFrame::NoFrame);
        auto* mismatchLayout = new QVBoxLayout(m_mismatchBanner);
        mismatchLayout->setContentsMargins(Metrics::margins(12, 10));
        m_mismatchLabel = new QLabel(m_mismatchBanner);
        m_mismatchLabel->setWordWrap(true);
        mismatchLayout->addWidget(m_mismatchLabel);
        root->addWidget(m_mismatchBanner);

        m_previewCard = new QFrame(this);
        m_previewCard->setFrameShape(QFrame::NoFrame);
        auto* previewLayout = new QVBoxLayout(m_previewCard);
        previewLayout->setContentsMargins(Metrics::margins(14, 12));
        previewLayout->setSpacing(Metrics::s(Metrics::Space1));
        auto* previewHeading = new QLabel(tr("Live verification code preview"), m_previewCard);
        previewLayout->addWidget(previewHeading);
        m_previewCodeLabel = new QLabel(m_previewCard);
        m_previewCodeLabel->setObjectName(QStringLiteral("qaflEnrollTotpPreviewCode"));
        m_previewCodeLabel->setLayoutDirection(Qt::LeftToRight);
        Qafl::Type::apply(m_previewCodeLabel, Qafl::Type::verificationCode);
        previewLayout->addWidget(m_previewCodeLabel);
        m_previewCountdownLabel = new QLabel(m_previewCard);
        previewLayout->addWidget(m_previewCountdownLabel);
        root->addWidget(m_previewCard);

        auto* buttons = new QHBoxLayout();
        buttons->addStretch(1);
        m_cancelButton = new QPushButton(tr("Cancel"), this);
        m_cancelButton->setObjectName(QStringLiteral("qaflEnrollTotpCancelButton"));
        connect(m_cancelButton, &QPushButton::clicked, this, &QDialog::reject);
        buttons->addWidget(m_cancelButton);

        m_confirmButton = new QPushButton(tr("Continue"), this);
        m_confirmButton->setObjectName(QStringLiteral("qaflEnrollTotpConfirmButton"));
        m_confirmButton->setDefault(true);
        connect(m_confirmButton, &QPushButton::clicked, this, &Dialog::advance);
        buttons->addWidget(m_confirmButton);
        root->addLayout(buttons);

        m_previewTimer = new QTimer(this);
        m_previewTimer->setInterval(1000);
        connect(m_previewTimer, &QTimer::timeout, this, &Dialog::updatePreview);
    }

    void Dialog::populateCandidateEntries()
    {
        m_entryList->clear();
        m_candidateEntries.clear();

        auto appendEntry = [this](Entry* entry) {
            if (!entry || m_candidateEntries.contains(entry)) {
                return;
            }
            m_candidateEntries.append(entry);
            QString text = entry->title();
            if (!entry->username().isEmpty()) {
                text += QStringLiteral(" — ") + entry->username();
            }
            if (entry->hasValidTotp()) {
                text += QStringLiteral(" ") + tr("(has a one-time code)");
            }
            auto* item = new QListWidgetItem(text, m_entryList);
            item->setData(Qt::UserRole, entry->uuid().toString());
        };

        for (const auto& matched : m_matchedEntries) {
            appendEntry(matched.data());
        }

        const bool matched = !m_candidateEntries.isEmpty();
        if (!matched && m_db && m_db->rootGroup()) {
            QList<Entry*> allEntries = m_db->rootGroup()->entriesRecursive();
            allEntries.removeIf([](const Entry* entry) { return !entry || entry->isRecycled(); });
            std::sort(allEntries.begin(), allEntries.end(), [](const Entry* a, const Entry* b) {
                return a->title().localeAwareCompare(b->title()) < 0;
            });
            for (Entry* entry : std::as_const(allEntries)) {
                appendEntry(entry);
            }
        }

        // An item that has nothing to do with this code is never chosen for the person.
        if (matched) {
            m_entryList->setCurrentRow(0);
            m_targetEntry = m_candidateEntries.first();
            m_createNew = false;
        } else {
            selectCreateNew();
            m_createRadio->setFocus();
        }
    }

    void Dialog::setState(State state)
    {
        m_state = state;

        if (m_parsed) {
            const QString issuer = m_parsed->issuer.isEmpty() ? m_origin : m_parsed->issuer;
            const QString acct = m_parsed->account;
            if (!issuer.isEmpty() && !acct.isEmpty()) {
                m_accountLabel->setText(tr("Account: %1 (%2)").arg(acct, issuer));
            } else if (!acct.isEmpty()) {
                m_accountLabel->setText(tr("Account: %1").arg(acct));
            } else if (!issuer.isEmpty()) {
                m_accountLabel->setText(tr("Site: %1").arg(issuer));
            } else {
                m_accountLabel->clear();
            }
        } else {
            m_accountLabel->clear();
        }
        m_accountLabel->setVisible(!m_accountLabel->text().isEmpty());

        m_errorBanner->setVisible(state == State::InvalidUri);
        m_mismatchBanner->setVisible(state == State::OriginMismatch);
        m_entryList->setVisible(state == State::ChooseOrCreate && !m_candidateEntries.isEmpty());
        m_createRadio->setVisible(state == State::ChooseOrCreate);
        m_replaceWarning->setVisible(state == State::ReplaceWarning);
        m_previewCard->setVisible(state == State::ConfirmPreview);

        switch (state) {
        case State::InvalidUri:
            m_stateLabel->setText(tr("Can't save this one-time code setup."));
            m_errorLabel->setText(m_validationError);
            m_confirmButton->setEnabled(false);
            m_confirmButton->setText(tr("Save one-time code"));
            if (m_previewTimer) {
                m_previewTimer->stop();
            }
            break;
        case State::OriginMismatch: {
            const QString tabHost = extractHost(m_origin);
            const QString qrIssuer = m_parsed ? m_parsed->issuer : QString();
            m_stateLabel->setText(tr("Site address does not match this QR code."));
            m_mismatchLabel->setText(
                tr("Warning: This page (%1) does not match the issuer inside the QR code (%2). "
                   "This can happen on lookalike or phishing sites. Verify the address carefully before continuing.")
                    .arg(tabHost.isEmpty() ? m_origin : tabHost, qrIssuer));
            m_confirmButton->setEnabled(true);
            m_confirmButton->setDefault(false);
            m_cancelButton->setDefault(true);
            m_confirmButton->setText(tr("Continue anyway"));
            if (m_previewTimer) {
                m_previewTimer->stop();
            }
            break;
        }
        case State::MatchedEntry: {
            const QString targetName = m_targetEntry ? m_targetEntry->title() : deriveTitle(*m_parsed, m_origin);
            m_stateLabel->setText(tr("Matched login item: %1").arg(targetName));
            m_confirmButton->setEnabled(true);
            m_confirmButton->setText(tr("Continue"));
            break;
        }
        case State::ChooseOrCreate:
            m_stateLabel->setText(tr("Choose which login item should store this one-time code, or create a new item."));
            m_confirmButton->setEnabled(true);
            m_confirmButton->setText(tr("Continue"));
            break;
        case State::ReplaceWarning: {
            const QString targetName = m_targetEntry ? m_targetEntry->title() : tr("selected item");
            m_stateLabel->setText(tr("Replace existing one-time code on \"%1\"?").arg(targetName));
            m_confirmButton->setEnabled(true);
            m_confirmButton->setText(tr("Continue anyway"));
            break;
        }
        case State::ConfirmPreview: {
            const QString targetName =
                m_createNew ? deriveTitle(*m_parsed, m_origin)
                            : (m_targetEntry ? m_targetEntry->title() : deriveTitle(*m_parsed, m_origin));
            m_stateLabel->setText(
                m_createNew
                    ? tr("Confirm the live code below to save it into a new login item \"%1\".").arg(targetName)
                    : tr("Confirm the live code below to save it to \"%1\".").arg(targetName));
            m_confirmButton->setEnabled(true);
            m_confirmButton->setText(tr("Save one-time code"));
            updatePreview();
            if (m_previewTimer && !m_previewTimer->isActive()) {
                m_previewTimer->start();
            }
            break;
        }
        case State::Enrolled:
            m_stateLabel->setText(tr("One-time code saved."));
            m_confirmButton->setEnabled(false);
            if (m_previewTimer) {
                m_previewTimer->stop();
            }
            break;
        }
    }

    QString Dialog::formattedCodeForDisplay(const QString& code) const
    {
        if (code.size() == 6) {
            return code.left(3) + QLatin1Char(' ') + code.mid(3);
        }
        return code;
    }

    void Dialog::updatePreview()
    {
        const QString code = previewCode();
        m_previewCodeLabel->setText(code.isEmpty() ? QStringLiteral("---") : formattedCodeForDisplay(code));
        if (m_parsed && m_parsed->period > 0) {
            const qint64 nowSec = QDateTime::currentSecsSinceEpoch();
            const qint64 period = static_cast<qint64>(m_parsed->period);
            const qint64 remaining = period - (nowSec % period);
            m_previewCountdownLabel->setText(tr("Refreshes in %1 s").arg(remaining));
        } else {
            m_previewCountdownLabel->clear();
        }
    }

    void Dialog::wipeSecrets()
    {
        overwriteString(m_rawUri);
        if (m_parsed && m_parsed->settings) {
            overwriteString(m_parsed->settings->key);
        }
        m_parsed.reset();
        m_secretsWiped = true;
    }

    void Dialog::applyTheme()
    {
        const Tokens tok = Qafl::current();
        QPalette pal = palette();
        pal.setColor(QPalette::Window, QColor(tok.bgWindow));
        pal.setColor(QPalette::WindowText, QColor(tok.textPrimary));
        pal.setColor(QPalette::Base, QColor(tok.bgSurface));
        pal.setColor(QPalette::Text, QColor(tok.textPrimary));
        setPalette(pal);

        if (m_stateLabel) {
            QPalette p = m_stateLabel->palette();
            p.setColor(QPalette::WindowText, QColor(tok.textSecondary));
            m_stateLabel->setPalette(p);
        }
        if (m_accountLabel) {
            QPalette p = m_accountLabel->palette();
            p.setColor(QPalette::WindowText, QColor(tok.textSecondary));
            m_accountLabel->setPalette(p);
        }
        if (m_errorBanner) {
            m_errorBanner->setAutoFillBackground(true);
            QPalette p = m_errorBanner->palette();
            p.setColor(QPalette::Window, QColor(tok.bannerDanger));
            p.setColor(QPalette::WindowText, QColor(tok.textPrimary));
            m_errorBanner->setPalette(p);
        }
        if (m_replaceWarning) {
            m_replaceWarning->setAutoFillBackground(true);
            QPalette p = m_replaceWarning->palette();
            p.setColor(QPalette::Window, QColor(tok.bannerWarning));
            p.setColor(QPalette::WindowText, QColor(tok.textPrimary));
            m_replaceWarning->setPalette(p);
        }
        if (m_mismatchBanner) {
            m_mismatchBanner->setAutoFillBackground(true);
            QPalette p = m_mismatchBanner->palette();
            p.setColor(QPalette::Window, QColor(tok.bannerDanger));
            p.setColor(QPalette::WindowText, QColor(tok.textPrimary));
            m_mismatchBanner->setPalette(p);
        }
        if (m_previewCard) {
            m_previewCard->setAutoFillBackground(true);
            QPalette p = m_previewCard->palette();
            p.setColor(QPalette::Window, QColor(tok.bgSurface));
            p.setColor(QPalette::WindowText, QColor(tok.textPrimary));
            m_previewCard->setPalette(p);
        }
        if (m_previewCodeLabel) {
            QPalette p = m_previewCodeLabel->palette();
            p.setColor(QPalette::WindowText, QColor(tok.accent));
            m_previewCodeLabel->setPalette(p);
        }
    }

    void install()
    {
        browserService()->setEnrollTotpHandler([](QWidget* parent,
                                                  const QSharedPointer<Database>& db,
                                                  const QList<Entry*>& matchedEntries,
                                                  const QString& otpauthUri,
                                                  const QString& origin) -> QJsonObject {
            Dialog dialog(parent, db, matchedEntries, otpauthUri, origin, isOtherAccount(matchedEntries, otpauthUri));
            const int accepted = dialog.exec();
            if (accepted == QDialog::Accepted && !dialog.enrolledUuid().isNull()) {
                return QJsonObject{{QStringLiteral("enrolled"), QStringLiteral("true")},
                                   {QStringLiteral("uuid"), dialog.enrolledUuid().toString(QUuid::WithoutBraces)}};
            }
            return QJsonObject{{QStringLiteral("enrolled"), QStringLiteral("false")},
                               {QStringLiteral("uuid"), QString()}};
        });
    }
} // namespace Qafl::EnrollTotp
