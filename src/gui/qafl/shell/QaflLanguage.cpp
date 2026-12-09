/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gui/qafl/shell/QaflLanguage.h"

#include <QDate>
#include <QDateTime>
#include <QFileInfo>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLineEdit>
#include <QLocale>
#include <QTranslator>

namespace Qafl
{
    namespace
    {
        QLocale latinNumericLocale()
        {
            QLocale locale(QLocale::C);
            locale.setNumberOptions(QLocale::OmitGroupSeparator);
            return locale;
        }
    } // namespace

    void applyUiLayoutDirection()
    {
        auto direction = Qt::LeftToRight;
        const auto translators = qApp->findChildren<QTranslator*>(QString(), Qt::FindDirectChildrenOnly);
        for (auto it = translators.crbegin(); it != translators.crend(); ++it) {
            const auto* translator = *it;
            // Use the application catalog selected by Bootstrap, including any language fallback.
            if (QFileInfo(translator->filePath()).fileName().startsWith(QLatin1String("keepassxc_"))) {
                if (!translator->language().isEmpty()) {
                    direction = QLocale(translator->language()).textDirection();
                }
                break;
            }
        }
        QGuiApplication::setLayoutDirection(direction);
    }

    void setLtrText(QLineEdit* edit)
    {
        // Keep side buttons mirrored while giving password and path text its own direction.
        edit->setAlignment(Qt::AlignLeft | Qt::AlignAbsolute);
        QKeyEvent event(QEvent::KeyPress, Qt::Key_Direction_L, Qt::NoModifier);
        QCoreApplication::sendEvent(edit, &event);
    }

    QString isolateLtr(const QString& text)
    {
        if (text.isEmpty()) {
            return {};
        }
        return QStringLiteral("\u2066") + text + QStringLiteral("\u2069");
    }

    QString isolateBidi(const QString& text)
    {
        if (text.isEmpty()) {
            return {};
        }
        return QStringLiteral("\u2068") + text + QStringLiteral("\u2069");
    }

    QString formatNumber(int value)
    {
        return latinNumericLocale().toString(value);
    }

    QString formatDate(const QDate& date)
    {
        if (!date.isValid()) {
            return {};
        }
        return isolateLtr(latinNumericLocale().toString(date, QStringLiteral("yyyy-MM-dd")));
    }

    QString formatDate(const QDateTime& dateTime)
    {
        if (!dateTime.isValid()) {
            return {};
        }
        return formatDate(dateTime.toLocalTime().date());
    }

    QString formatDateTime(const QDateTime& dateTime)
    {
        if (!dateTime.isValid()) {
            return {};
        }
        return isolateLtr(latinNumericLocale().toString(dateTime.toLocalTime(), QStringLiteral("yyyy-MM-dd HH:mm")));
    }

    QString formatBreadcrumb(const QStringList& parts, bool rtl)
    {
        QStringList cleaned;
        cleaned.reserve(parts.size());
        for (const auto& part : parts) {
            if (!part.isEmpty()) {
                cleaned.append(part);
            }
        }
        if (cleaned.isEmpty()) {
            return {};
        }
        if (cleaned.size() == 1) {
            return rtl ? (QStringLiteral("\u200F") + isolateBidi(cleaned.constFirst())) : cleaned.constFirst();
        }
        QStringList isolated;
        isolated.reserve(cleaned.size());
        for (const auto& part : cleaned) {
            isolated.append(isolateBidi(part));
        }
        // Keep the RTL chevron inside an LTR isolate so UAX #9 mirroring does not flip ‹ back into ›.
        const QString separator = rtl ? QStringLiteral("\u2066 \u2039 \u2069") : QStringLiteral(" \u203A ");
        const QString joined = isolated.join(separator);
        return rtl ? (QStringLiteral("\u200F") + joined) : joined;
    }

    QString formatTitleParts(const QStringList& parts, bool rtl)
    {
        QStringList isolated;
        isolated.reserve(parts.size());
        for (const auto& part : parts) {
            if (!part.isEmpty()) {
                isolated.append(isolateBidi(part));
            }
        }
        if (isolated.isEmpty()) {
            return {};
        }
        const QString joined = isolated.join(QStringLiteral(" \u2022 "));
        return (rtl ? QStringLiteral("\u200F") : QStringLiteral("\u200E")) + joined;
    }
}
