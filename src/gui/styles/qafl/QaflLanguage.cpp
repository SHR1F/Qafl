/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "QaflLanguage.h"

#include <QFileInfo>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLineEdit>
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

    void setLtrText(QLineEdit* edit)
    {
        // Keep side buttons mirrored while giving password and path text its own direction.
        edit->setAlignment(Qt::AlignLeft | Qt::AlignAbsolute);
        QKeyEvent event(QEvent::KeyPress, Qt::Key_Direction_L, Qt::NoModifier);
        QCoreApplication::sendEvent(edit, &event);
    }
}
