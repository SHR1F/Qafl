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
    void setLtrText(QLineEdit* edit);

    QString isolateLtr(const QString& text);
    QString isolateBidi(const QString& text);
    QString formatNumber(int value);
    QString formatDate(const QDate& date);
    QString formatDate(const QDateTime& dateTime);
    QString formatDateTime(const QDateTime& dateTime);
    QString formatBreadcrumb(const QStringList& parts, bool rtl);
    QString formatTitleParts(const QStringList& parts, bool rtl);
}

#endif // QAFL_LANGUAGE_H
