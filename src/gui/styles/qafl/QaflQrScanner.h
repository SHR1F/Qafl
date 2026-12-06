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

#ifndef QAFL_QRSCANNER_H
#define QAFL_QRSCANNER_H

#include <QImage>
#include <QPixmap>
#include <QPoint>
#include <QRect>
#include <QString>
#include <QWidget>

#include <functional>
#include <optional>

namespace Qafl::QrScanner
{
    constexpr int MaxImageDimension = 4096;

    struct DecodeResult
    {
        bool ok = false;
        QString payload;
        QString error;
    };

    /**
     * Decodes a QR code offline from an in-memory QImage (supports normal and inverted/dark-mode QRs).
     * Caps dimensions to 4096x4096, converts to 8-bit grayscale, and immediately scrubs
     * all pixel buffers in RAM before returning.
     */
    DecodeResult decodeImage(QImage image);

    /**
     * Reads an image from the system clipboard (if present) and decodes it offline.
     */
    DecodeResult scanFromClipboard();

    /**
     * Opens a local image file dialog (PNG, JPG, WebP, BMP) and decodes a QR code offline.
     */
    DecodeResult scanFromFile(QWidget* parent);

    /**
     * Scrubs a QImage's backing pixel memory in place.
     */
    void wipeImage(QImage& image);

    /**
     * Returns true if this build includes the ZXing-C++ offline QR decoder backend.
     */
    bool isDecoderAvailable();

    /**
     * Frameless multi-monitor screen snip overlay.
     * Captures pixels ONLY when explicitly invoked by the user, decodes the dragged
     * region in RAM, and immediately wipes all captured pixel buffers without touching disk.
     */
    class ScreenSnipOverlay final : public QWidget
    {
        Q_OBJECT

    public:
        explicit ScreenSnipOverlay(QWidget* parent = nullptr);
        ~ScreenSnipOverlay() override;

        void startCapture();

    signals:
        void qrDecoded(const QString& payload);
        void scanFailed(const QString& error);
        void canceled();

    protected:
        void paintEvent(QPaintEvent* event) override;
        void mousePressEvent(QMouseEvent* event) override;
        void mouseMoveEvent(QMouseEvent* event) override;
        void mouseReleaseEvent(QMouseEvent* event) override;
        void keyPressEvent(QKeyEvent* event) override;

    private:
        void wipeCapture();
        QPixmap captureVirtualDesktop(QRect& virtualGeometryOut) const;

        QPixmap m_desktopPixmap;
        QRect m_virtualGeometry;
        QPoint m_dragOrigin;
        QPoint m_dragCurrent;
        bool m_dragging = false;
    };
} // namespace Qafl::QrScanner

#endif // QAFL_QRSCANNER_H
