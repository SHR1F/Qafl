/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "QaflLanguage.h"

#include <QFileInfo>
#include <QGuiApplication>
#include <QLocale>
#include <QTranslator>

namespace Qafl
{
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
}
