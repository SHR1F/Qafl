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

#ifndef QAFL_EMERGENCYSHEET_H
#define QAFL_EMERGENCYSHEET_H

#include <QDate>
#include <QDateTime>
#include <QImage>
#include <QString>

#include <memory>

class Database;
class DatabaseTabWidget;
class MainWindow;
class QTextDocument;
class QWidget;

namespace Qafl::EmergencySheet
{
    // Everything the sheet may say. This struct is the only input of the sheet builders, so nothing else can
    // reach the page: no entry data, no description, no key file path or name, no hardware key details.
    struct Facts
    {
        QString vaultName;      // the public name shown on the unlock screen (file name when unset)
        QString filePath;       // where the vault file is
        QDateTime lastSaved;    // file modified time, invalid when the file is missing
        bool backupsOn = false; // Config::BackupBeforeSave
        QString backupPattern;  // Config::BackupFilePathPattern (default when empty)
        QString backupLocation; // the pattern resolved for this vault, empty when it cannot be resolved
        bool keyFile = false;   // a key file is part of the key
        bool hardwareKey = false; // a challenge-response key is part of the key
        QDate madeOn;
    };

    // Reads the facts above from an unlocked database, read-only.
    Facts readFacts(Database* database);

    // The sheet as rich text, and as a document (with the logo) ready to preview or print.
    QString buildHtml(const Facts& facts, bool rtl);
    std::unique_ptr<QTextDocument> buildDocument(const Facts& facts, bool rtl);

    // Writes the sheet as an A4 PDF. The only file written.
    bool writePdf(const Facts& facts, bool rtl, const QString& path, QString* error = nullptr);

    // Page 1 of the sheet on a white A4 image (preview and tests).
    QImage renderPage(QTextDocument& document, int dpi = 110);

    // The small dialog with the live preview.
    QWidget* showDialog(QWidget* parent, const Facts& facts);

    // Adds the "Emergency sheet…" action to the Database menu (enabled only when the current vault is unlocked).
    void install(MainWindow* window, DatabaseTabWidget* tabs);
} // namespace Qafl::EmergencySheet

#endif // QAFL_EMERGENCYSHEET_H
