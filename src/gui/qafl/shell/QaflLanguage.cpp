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
#include <QPointer>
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

        // Qt writes the number of "27 days ago" in the digits of the computer's region, so an Arabic Windows
        // mixed those with the 0-9 of every other number in the app. This one is asked first and only answers
        // for words with a number in them.
        class LatinNumbers final : public QTranslator
        {
        public:
            using QTranslator::QTranslator;

            void setSources(const QList<QTranslator*>& translators)
            {
                m_sources.clear();
                for (auto it = translators.crbegin(); it != translators.crend(); ++it) {
                    if (*it != this) {
                        m_sources.append(*it);
                    }
                }
            }

            // Installing an empty translator does not tell every window that the language changed.
            bool isEmpty() const override
            {
                return true;
            }

            QString translate(const char* context, const char* sourceText, const char* disambiguation, int n) const override
            {
                if (n < 0) {
                    return {};
                }
                for (const auto& source : m_sources) {
                    auto text = source ? source->translate(context, sourceText, disambiguation, n) : QString();
                    if (!text.isNull()) {
                        const auto number = QString::number(n);
                        return text.replace(QStringLiteral("%Ln"), number).replace(QStringLiteral("%n"), number);
                    }
                }
                return {};
            }

        private:
            QList<QPointer<QTranslator>> m_sources;
        };

        class StartAlignment final : public QObject
        {
        public:
            explicit StartAlignment(QLineEdit* field)
                : QObject(field)
                , m_field(field)
            {
                apply();
                field->installEventFilter(this);
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (event->type() == QEvent::LayoutDirectionChange) {
                    apply();
                }
                return QObject::eventFilter(watched, event);
            }

        private:
            void apply()
            {
                m_field->setAlignment(Qt::AlignAbsolute | Qt::AlignVCenter
                                      | (m_field->isRightToLeft() ? Qt::AlignRight : Qt::AlignLeft));
            }

            QLineEdit* const m_field;
        };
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

        static QPointer<LatinNumbers> latinNumbers;
        if (latinNumbers) {
            // Installed again below, so it is asked before the ones just loaded.
            QCoreApplication::removeTranslator(latinNumbers);
        } else {
            latinNumbers = new LatinNumbers(qApp);
        }
        latinNumbers->setSources(translators);
        QCoreApplication::installTranslator(latinNumbers);
    }

    void keepTextAtStart(QLineEdit* edit)
    {
        constexpr auto Kept = "qaflTextAtStart";
        if (!edit->property(Kept).toBool()) {
            edit->setProperty(Kept, true);
            new StartAlignment(edit);
        }
    }

    void setLtrText(QLineEdit* edit)
    {
        keepTextAtStart(edit);
        // The text reads its own way while the field, with the buttons in it, stays mirrored.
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

    QString formatFileSize(qint64 bytes)
    {
        constexpr qint64 Kilo = 1024;
        if (bytes < Kilo) {
            return QCoreApplication::translate("EntryPreviewWidget", "%n bytes", nullptr, int(bytes));
        }
        return bytes < Kilo * Kilo
                   ? QCoreApplication::translate("EntryPreviewWidget", "%1 KB").arg(qRound(bytes / double(Kilo)))
                   : QCoreApplication::translate("EntryPreviewWidget", "%1 MB").arg(bytes / double(Kilo * Kilo), 0, 'f', 1);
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
