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

#ifndef QAFL_ENROLLTOTP_H
#define QAFL_ENROLLTOTP_H

#include "core/Totp.h"

#include <QDialog>
#include <QList>
#include <QPointer>
#include <QSharedPointer>
#include <QString>
#include <QUuid>

#include <optional>

class Database;
class DatabaseWidget;
class Entry;
class QButtonGroup;
class QCloseEvent;
class QFrame;
class QLabel;
class QListWidget;
class QPushButton;
class QRadioButton;
class QTimer;
class QWidget;

namespace Qafl::EnrollTotp
{
    constexpr int MAX_URI_LENGTH = 65536;

    struct ParsedTotp
    {
        QString issuer;
        QString account;
        QString label;
        QSharedPointer<Totp::Settings> settings;
        uint digits = Totp::DEFAULT_DIGITS;
        uint period = Totp::DEFAULT_STEP;
    };

    std::optional<ParsedTotp> parseAndValidateUri(const QString& rawUri, QString& errorOut);
    bool isOriginIssuerMismatch(const QString& origin, const QString& issuer, bool hasMatchedEntries = false);
    // `target`: the item the person is adding the code to; without it, items are matched by site and issuer.
    bool enrollFromUri(QWidget* parent,
                       DatabaseWidget* dbWidget,
                       const QString& rawUri,
                       const QString& origin = {},
                       Entry* target = nullptr);

    class Dialog : public QDialog
    {
        Q_OBJECT

    public:
        enum class State
        {
            InvalidUri,
            OriginMismatch,
            MatchedEntry,
            ChooseOrCreate,
            ReplaceWarning,
            ConfirmPreview,
            Enrolled
        };
        Q_ENUM(State)

        explicit Dialog(QWidget* parent,
                        QSharedPointer<Database> db,
                        const QList<Entry*>& matchedEntries,
                        const QString& rawUri,
                        const QString& origin,
                        bool askWhichItem = false);
        ~Dialog() override;

        State state() const;
        QString validationError() const;
        QString previewCode() const;
        QUuid enrolledUuid() const;

        bool selectEntry(Entry* entry);
        void selectCreateNew();
        void advance();
        bool confirmEnroll();
        bool hasWipedSecrets() const;

    public slots:
        void done(int result) override;

    protected:
        void closeEvent(QCloseEvent* event) override;

    private:
        void applyTheme();
        void buildUi();
        void setState(State state);
        void populateCandidateEntries();
        void updatePreview();
        void wipeSecrets();
        QString formattedCodeForDisplay(const QString& code) const;

        QSharedPointer<Database> m_db;
        QList<QPointer<Entry>> m_matchedEntries;
        QList<QPointer<Entry>> m_candidateEntries;
        QPointer<Entry> m_targetEntry;
        bool m_createNew = false;
        // One item matched, but by site only: its account is not the one in the code.
        bool m_askWhichItem = false;

        QString m_origin;
        QString m_rawUri;
        QString m_validationError;
        std::optional<ParsedTotp> m_parsed;
        State m_state = State::InvalidUri;
        QUuid m_enrolledUuid;
        bool m_secretsWiped = false;

        QLabel* m_titleLabel = nullptr;
        QLabel* m_stateLabel = nullptr;
        QLabel* m_accountLabel = nullptr;
        QFrame* m_errorBanner = nullptr;
        QLabel* m_errorLabel = nullptr;
        QListWidget* m_entryList = nullptr;
        QRadioButton* m_createRadio = nullptr;
        QFrame* m_replaceWarning = nullptr;
        QLabel* m_replaceWarningLabel = nullptr;
        QFrame* m_mismatchBanner = nullptr;
        QLabel* m_mismatchLabel = nullptr;
        QFrame* m_previewCard = nullptr;
        QLabel* m_previewCodeLabel = nullptr;
        QLabel* m_previewCountdownLabel = nullptr;
        QPushButton* m_confirmButton = nullptr;
        QPushButton* m_cancelButton = nullptr;
        QTimer* m_previewTimer = nullptr;
    };

    void install();
} // namespace Qafl::EnrollTotp

#endif // QAFL_ENROLLTOTP_H
