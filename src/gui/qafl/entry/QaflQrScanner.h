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
#include <QList>
#include <QPixmap>
#include <QPoint>
#include <QPointer>
#include <QRect>
#include <QString>
#include <QWidget>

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
     * Scans an in-memory image (potentially containing multiple QR codes, e.g. a full browser screen)
     * and returns the first valid otpauth:// QR payload, scrubbing all pixel buffers immediately.
     */
    DecodeResult decodeOtpAuthFromImage(QImage image);

    /**
     * Scans a list of full-screen images in RAM for the first valid otpauth:// QR code,
     * scrubbing every image immediately upon inspection.
     */
    DecodeResult autoDetectOtpAuthInScreens(QList<QImage> screenImages);

    /**
     * Reads an image from the system clipboard (if present) and decodes it offline.
     */
    DecodeResult scanFromClipboard();

    /**
     * Opens a local image file dialog (PNG, JPG, WebP, BMP) and decodes a QR code offline.
     */
    DecodeResult scanFromFile(QWidget* parent);

    /**
     * Smart screen QR scan: temporarily hides the parent Qafl window so the browser underneath is
     * uncovered, auto-detects any visible otpauth:// QR code across all monitors with zero dragging,
     * falls back to the interactive ScreenSnipOverlay (with a 3-second "Switch window" delay option),
     * and always restores and raises the parent window before returning.
     */
    DecodeResult scanFromScreen(QWidget* parent = nullptr);

    /**
     * Scrubs a QImage's backing pixel memory in place.
     */
    void wipeImage(QImage& image);

    /**
     * Returns true if this build includes the ZXing-C++ offline QR decoder backend.
     */
    bool isDecoderAvailable();

    /**
     * Frameless multi-monitor screen snip overlay with smart hide + instant auto-detect + 3s window-switch delay.
     * Captures pixels ONLY when explicitly invoked by the user, decodes in RAM, and immediately
     * wipes all captured pixel buffers without ever touching disk.
     */
    class ScreenSnipOverlay final : public QWidget
    {
        Q_OBJECT

    public:
        explicit ScreenSnipOverlay(QWidget* parent = nullptr);
        ~ScreenSnipOverlay() override;

        void startCapture(QWidget* hideTarget = nullptr);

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
        void closeEvent(QCloseEvent* event) override;

    private:
        void hideHostWindow(QWidget* hideTarget);
        void restoreHostWindow();
        void performCapturePass();
        void startSwitchWindowCountdown();
        void stopSwitchCountdown();
        void wipeCapture();
        void finishDecoded(const QString& payload);
        void finishFailed(const QString& error);
        void finishCanceled();
        QRect primaryLocalRect() const;
        void computeToolbarLayout(QRect& pillRectOut, QRect& hintRectOut, QRect& switchBtnRectOut) const;

        QPointer<QWidget> m_hiddenHost;
        QRect m_hostGeometry;
        bool m_hostWasMaximized = false;
        bool m_hostWasFullScreen = false;

        QPointer<QWidget> m_countdownBanner;
        int m_countdownSeconds = 0;

        QPixmap m_desktopPixmap;
        QRect m_virtualGeometry;
        QRect m_switchBtnRect;
        QPoint m_dragOrigin;
        QPoint m_dragCurrent;
        bool m_dragging = false;
        bool m_switchBtnHovered = false;
    };
} // namespace Qafl::QrScanner

#endif // QAFL_QRSCANNER_H
