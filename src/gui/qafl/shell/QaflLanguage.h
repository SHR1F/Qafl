/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef QAFL_LANGUAGE_H
#define QAFL_LANGUAGE_H

#include <QString>
#include <QStringList>

class QDate;
class QDateTime;
class QLineEdit;

namespace Qafl
{
    void applyUiLayoutDirection();
    // Typed text starts where the field starts, whichever language it is in, so the cursor of an empty field
    // stands at its placeholder and nothing typed lies across the room from its label.
    void keepTextAtStart(QLineEdit* edit);
    // The same for what always reads left to right, such as a password, a website or a file's place.
    void setLtrText(QLineEdit* edit);

    QString isolateLtr(const QString& text);
    QString isolateBidi(const QString& text);
    QString formatNumber(int value);
    QString formatDate(const QDate& date);
    QString formatDate(const QDateTime& dateTime);
    QString formatDateTime(const QDateTime& dateTime);
    // "812 bytes", "214 KB", "1.5 MB"
    QString formatFileSize(qint64 bytes);
    QString formatBreadcrumb(const QStringList& parts, bool rtl);
    QString formatTitleParts(const QStringList& parts, bool rtl);
}

#endif // QAFL_LANGUAGE_H
