/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef QAFL_VAULTSIGN_H
#define QAFL_VAULTSIGN_H

#include <QColor>
#include <QWidget>

namespace Qafl
{
    // The color and the icon that a vault shows before it is open, as one small round sign over its name.
    class VaultSign final : public QWidget
    {
    public:
        explicit VaultSign(QWidget* parent);

        // An invalid color and an icon below zero mean that the vault has none. With neither, there is no sign.
        void show(const QColor& color, int icon);

        QSize sizeHint() const override;

    protected:
        void paintEvent(QPaintEvent* event) override;

    private:
        QColor m_color;
        int m_icon = -1;
    };
} // namespace Qafl

#endif // QAFL_VAULTSIGN_H
