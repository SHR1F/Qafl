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

#include "TokenStore.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QScopeGuard>
#include <QStandardPaths>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dpapi.h>
#endif

namespace Qafl::Cloud
{
    namespace
    {
        const QByteArray kStoreMagic = QByteArrayLiteral("QAFLTOK1");
        const QByteArray kAppEntropy = QByteArrayLiteral("Qafl.CloudSync.TokenStore.v1");

        QString defaultTokenDir()
        {
            const QString base = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
            return base.isEmpty() ? QDir::homePath() + QStringLiteral("/.qafl") : base;
        }
    } // namespace

    TokenStore::TokenStore(const QString& storageDir)
        : m_storageDir(storageDir.isEmpty() ? defaultTokenDir() : storageDir)
    {
    }

    QString TokenStore::storageFilePath() const
    {
        return QDir(m_storageDir).filePath(QStringLiteral("cloud_tokens.dpapi"));
    }

    bool TokenStore::protectBytes(const QByteArray& plaintext, QByteArray& ciphertextOut, QString* errorOut)
    {
        ciphertextOut.clear();
#ifdef Q_OS_WIN
        DATA_BLOB inputBlob{};
        inputBlob.pbData = const_cast<BYTE*>(reinterpret_cast<const BYTE*>(plaintext.constData()));
        inputBlob.cbData = static_cast<DWORD>(plaintext.size());

        DATA_BLOB entropyBlob{};
        entropyBlob.pbData = const_cast<BYTE*>(reinterpret_cast<const BYTE*>(kAppEntropy.constData()));
        entropyBlob.cbData = static_cast<DWORD>(kAppEntropy.size());

        DATA_BLOB outputBlob{};
        const BOOL ok = ::CryptProtectData(&inputBlob,
                                           L"Qafl Cloud Sync Credentials",
                                           &entropyBlob,
                                           nullptr,
                                           nullptr,
                                           CRYPTPROTECT_UI_FORBIDDEN,
                                           &outputBlob);
        if (!ok) {
            if (errorOut) {
                *errorOut = QStringLiteral("Windows DPAPI CryptProtectData failed (error %1)")
                                .arg(static_cast<qulonglong>(::GetLastError()));
            }
            return false;
        }

        const auto freeBlob = qScopeGuard([&outputBlob] {
            if (outputBlob.pbData) {
                Botan::secure_scrub_memory(outputBlob.pbData, outputBlob.cbData);
                ::LocalFree(outputBlob.pbData);
                outputBlob.pbData = nullptr;
            }
        });

        ciphertextOut.reserve(kStoreMagic.size() + static_cast<qsizetype>(outputBlob.cbData));
        ciphertextOut.append(kStoreMagic);
        ciphertextOut.append(reinterpret_cast<const char*>(outputBlob.pbData),
                             static_cast<qsizetype>(outputBlob.cbData));
        return true;
#else
        // Non-Windows platforms: OS Keychain / Secret Service integration point.
        // Reject raw unencrypted persistence unless platform keychain is wired.
        Q_UNUSED(plaintext)
        if (errorOut) {
            *errorOut = QStringLiteral("Platform OS credential storage is not available in this build.");
        }
        return false;
#endif
    }

    bool TokenStore::unprotectBytes(const QByteArray& ciphertext, QByteArray& plaintextOut, QString* errorOut)
    {
        plaintextOut.clear();
        if (ciphertext.size() <= kStoreMagic.size() || !ciphertext.startsWith(kStoreMagic)) {
            if (errorOut) {
                *errorOut = QStringLiteral("Invalid or corrupted token store header.");
            }
            return false;
        }

#ifdef Q_OS_WIN
        const QByteArray payload = ciphertext.mid(kStoreMagic.size());
        DATA_BLOB inputBlob{};
        inputBlob.pbData = const_cast<BYTE*>(reinterpret_cast<const BYTE*>(payload.constData()));
        inputBlob.cbData = static_cast<DWORD>(payload.size());

        DATA_BLOB entropyBlob{};
        entropyBlob.pbData = const_cast<BYTE*>(reinterpret_cast<const BYTE*>(kAppEntropy.constData()));
        entropyBlob.cbData = static_cast<DWORD>(kAppEntropy.size());

        DATA_BLOB outputBlob{};
        const BOOL ok = ::CryptUnprotectData(&inputBlob,
                                             nullptr,
                                             &entropyBlob,
                                             nullptr,
                                             nullptr,
                                             CRYPTPROTECT_UI_FORBIDDEN,
                                             &outputBlob);
        if (!ok) {
            if (errorOut) {
                *errorOut = QStringLiteral("Windows DPAPI CryptUnprotectData failed (error %1)")
                                .arg(static_cast<qulonglong>(::GetLastError()));
            }
            return false;
        }

        const auto freeBlob = qScopeGuard([&outputBlob] {
            if (outputBlob.pbData) {
                Botan::secure_scrub_memory(outputBlob.pbData, outputBlob.cbData);
                ::LocalFree(outputBlob.pbData);
                outputBlob.pbData = nullptr;
            }
        });

        plaintextOut = QByteArray(reinterpret_cast<const char*>(outputBlob.pbData),
                                  static_cast<qsizetype>(outputBlob.cbData));
        return true;
#else
        if (errorOut) {
            *errorOut = QStringLiteral("Platform OS credential storage is not available in this build.");
        }
        return false;
#endif
    }

    bool TokenStore::readStoreMap(QJsonObject& mapOut, QString* errorOut) const
    {
        mapOut = QJsonObject();
        const QString path = storageFilePath();
        QFile file(path);
        if (!file.exists()) {
            return true;
        }
        if (!file.open(QIODevice::ReadOnly)) {
            if (errorOut) {
                *errorOut = file.errorString();
            }
            return false;
        }
        const QByteArray ciphertext = file.readAll();
        file.close();
        if (ciphertext.isEmpty()) {
            return true;
        }

        QByteArray plaintext;
        const auto wipePlaintext = qScopeGuard([&plaintext] { scrubBytes(plaintext); });
        if (!unprotectBytes(ciphertext, plaintext, errorOut)) {
            return false;
        }

        QJsonParseError parseError{};
        const QJsonDocument doc = QJsonDocument::fromJson(plaintext, &parseError);
        if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
            if (errorOut) {
                *errorOut = QStringLiteral("Failed to parse token store payload.");
            }
            return false;
        }
        mapOut = doc.object();
        return true;
    }

    bool TokenStore::writeStoreMap(const QJsonObject& map, QString* errorOut) const
    {
        const QString path = storageFilePath();
        const QFileInfo info(path);
        if (!QDir().mkpath(info.absolutePath())) {
            if (errorOut) {
                *errorOut = QStringLiteral("Could not create token store directory.");
            }
            return false;
        }

        QByteArray plaintext = QJsonDocument(map).toJson(QJsonDocument::Compact);
        const auto wipePlaintext = qScopeGuard([&plaintext] { scrubBytes(plaintext); });

        QByteArray ciphertext;
        if (!protectBytes(plaintext, ciphertext, errorOut)) {
            return false;
        }

        QSaveFile out(path);
        if (!out.open(QIODevice::WriteOnly)) {
            if (errorOut) {
                *errorOut = out.errorString();
            }
            return false;
        }
        out.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
        if (out.write(ciphertext) != ciphertext.size()) {
            if (errorOut) {
                *errorOut = out.errorString();
            }
            out.cancelWriting();
            return false;
        }
        if (!out.commit()) {
            if (errorOut) {
                *errorOut = out.errorString();
            }
            return false;
        }
        QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner);
        return true;
    }

    bool TokenStore::saveTokens(const QString& profileId, const OAuthTokenSet& tokens, QString* errorOut) const
    {
        if (profileId.trimmed().isEmpty()) {
            if (errorOut) {
                *errorOut = QStringLiteral("Profile ID is empty.");
            }
            return false;
        }
        QJsonObject map;
        if (!readStoreMap(map, errorOut)) {
            // The file is there but its content can no longer be decrypted or parsed (Windows password
            // reset by an admin, copied profile, damaged file). Keep a copy and start a fresh store, or
            // no sign-in could ever be saved again. A file that can't even be opened is left alone.
            const QString path = storageFilePath();
            const QString asidePath = path + QStringLiteral(".unreadable");
            QFile::remove(asidePath);
            if (!QFile::copy(path, asidePath)) {
                return false;
            }
            if (errorOut) {
                errorOut->clear();
            }
            map = QJsonObject();
        }

        QJsonObject entry;
        entry.insert(QStringLiteral("accessToken"), QString::fromLatin1(tokens.accessToken.toBase64()));
        entry.insert(QStringLiteral("refreshToken"), QString::fromLatin1(tokens.refreshToken.toBase64()));
        entry.insert(QStringLiteral("password"), QString::fromLatin1(tokens.password.toBase64()));
        entry.insert(QStringLiteral("clientSecret"), QString::fromLatin1(tokens.clientSecret.toBase64()));
        entry.insert(QStringLiteral("tokenType"), tokens.tokenType);
        entry.insert(QStringLiteral("scope"), tokens.scope);
        if (tokens.expiresAtUtc.isValid()) {
            entry.insert(QStringLiteral("expiresAtUtc"), tokens.expiresAtUtc.toString(Qt::ISODate));
        }

        map.insert(profileId, entry);
        return writeStoreMap(map, errorOut);
    }

    std::optional<OAuthTokenSet> TokenStore::loadTokens(const QString& profileId, QString* errorOut) const
    {
        if (profileId.trimmed().isEmpty()) {
            return std::nullopt;
        }
        QJsonObject map;
        if (!readStoreMap(map, errorOut)) {
            return std::nullopt;
        }
        if (!map.contains(profileId)) {
            return std::nullopt;
        }
        const QJsonObject entry = map.value(profileId).toObject();
        OAuthTokenSet tokens;
        tokens.accessToken = QByteArray::fromBase64(entry.value(QStringLiteral("accessToken")).toString().toLatin1());
        tokens.refreshToken = QByteArray::fromBase64(entry.value(QStringLiteral("refreshToken")).toString().toLatin1());
        tokens.password = QByteArray::fromBase64(entry.value(QStringLiteral("password")).toString().toLatin1());
        tokens.clientSecret = QByteArray::fromBase64(entry.value(QStringLiteral("clientSecret")).toString().toLatin1());
        tokens.tokenType = entry.value(QStringLiteral("tokenType")).toString(QStringLiteral("Bearer"));
        tokens.scope = entry.value(QStringLiteral("scope")).toString();
        const QString exp = entry.value(QStringLiteral("expiresAtUtc")).toString();
        if (!exp.isEmpty()) {
            tokens.expiresAtUtc = QDateTime::fromString(exp, Qt::ISODate);
        }
        return tokens;
    }

    bool TokenStore::removeTokens(const QString& profileId, QString* errorOut) const
    {
        QJsonObject map;
        if (!readStoreMap(map, errorOut)) {
            return false;
        }
        if (!map.contains(profileId)) {
            return true;
        }
        map.remove(profileId);
        return writeStoreMap(map, errorOut);
    }

    bool TokenStore::hasTokens(const QString& profileId) const
    {
        QJsonObject map;
        return readStoreMap(map, nullptr) && map.contains(profileId);
    }
} // namespace Qafl::Cloud
