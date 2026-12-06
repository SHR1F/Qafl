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

#include "QaflQrScanner.h"

#include "QaflPalette.h"
#include "QaflTokens.h"
#include "QaflType.h"

#include <botan/mem_ops.h>

#ifdef QAFL_HAVE_ZXING
#include <ZXing/ReadBarcode.h>
#endif

#include <QApplication>
#include <QClipboard>
#include <QCoreApplication>
#include <QFileDialog>
#include <QGuiApplication>
#include <QImageReader>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QScopeGuard>
#include <QScreen>

namespace Qafl::QrScanner
{
    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::QrScanner)
        };
    } // namespace

    void wipeImage(QImage& image)
    {
        if (!image.isNull()) {
            const qsizetype byteCount = image.sizeInBytes();
            if (byteCount > 0) {
                uchar* ptr = image.bits();
                if (ptr) {
                    Botan::secure_scrub_memory(ptr, static_cast<size_t>(byteCount));
                }
            }
            image.fill(0);
            image = QImage();
        }
    }

    bool isDecoderAvailable()
    {
#ifdef QAFL_HAVE_ZXING
        return true;
#else
        return false;
#endif
    }

    DecodeResult decodeImage(QImage image)
    {
        DecodeResult result;
        const auto wipeInput = qScopeGuard([&image] { wipeImage(image); });

        if (image.isNull() || image.width() <= 0 || image.height() <= 0) {
            result.error = Text::tr("No image data to scan.");
            return result;
        }

#ifndef QAFL_HAVE_ZXING
        result.error = Text::tr("Offline QR decoding is not enabled in this build.");
        return result;
#else
        if (image.width() > MaxImageDimension || image.height() > MaxImageDimension) {
            QImage scaled = image.scaled(MaxImageDimension,
                                         MaxImageDimension,
                                         Qt::KeepAspectRatio,
                                         Qt::SmoothTransformation);
            wipeImage(image);
            image = std::move(scaled);
        }

        QImage gray = image.convertToFormat(QImage::Format_Grayscale8);
        const auto wipeGray = qScopeGuard([&gray] { wipeImage(gray); });

        if (gray.isNull() || gray.width() <= 0 || gray.height() <= 0) {
            result.error = Text::tr("Could not prepare image for QR decoding.");
            return result;
        }

        ZXing::ReaderOptions options;
        options.setFormats(ZXing::BarcodeFormat::QRCode);
        options.setTryHarder(true);
        options.setTryRotate(true);
        options.setTryInvert(true);
        options.setTryDownscale(true);

        const ZXing::ImageView view(gray.constBits(),
                                    gray.width(),
                                    gray.height(),
                                    ZXing::ImageFormat::Lum,
                                    static_cast<int>(gray.bytesPerLine()));

        const ZXing::Barcode barcode = ZXing::ReadBarcode(view, options);
        if (!barcode.isValid()) {
            result.error = Text::tr("No QR code was found in that image.");
            return result;
        }

        std::string utf8 = barcode.text();
        const auto wipeUtf8 = qScopeGuard([&utf8] {
            if (!utf8.empty()) {
                Botan::secure_scrub_memory(utf8.data(), utf8.size());
                utf8.clear();
            }
        });

        result.payload = QString::fromUtf8(utf8.data(), static_cast<qsizetype>(utf8.size())).trimmed();
        if (result.payload.isEmpty()) {
            result.error = Text::tr("The QR code was empty.");
            return result;
        }
        result.ok = true;
        return result;
#endif
    }

    DecodeResult scanFromClipboard()
    {
        DecodeResult result;
        const QClipboard* clip = QGuiApplication::clipboard();
        if (!clip) {
            result.error = Text::tr("System clipboard is unavailable.");
            return result;
        }
        QImage img = clip->image();
        if (img.isNull()) {
            result.error = Text::tr("No image found in the clipboard. Copy a QR code image first.");
            return result;
        }
        return decodeImage(std::move(img));
    }

    DecodeResult scanFromFile(QWidget* parent)
    {
        DecodeResult result;
        const QString filePath = QFileDialog::getOpenFileName(
            parent,
            Text::tr("Choose QR code image"),
            QString(),
            Text::tr("Images (*.png *.jpg *.jpeg *.webp *.bmp)"));
        if (filePath.isEmpty()) {
            return result;
        }

        QImageReader reader(filePath);
        reader.setAutoTransform(true);
        QImage img = reader.read();
        if (img.isNull()) {
            result.error = Text::tr("Could not read the selected image: %1").arg(reader.errorString());
            return result;
        }
        return decodeImage(std::move(img));
    }

    ScreenSnipOverlay::ScreenSnipOverlay(QWidget* parent)
        : QWidget(parent, Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool)
    {
        setObjectName(QStringLiteral("qaflQrSnipOverlay"));
        setAttribute(Qt::WA_DeleteOnClose, false);
        setCursor(Qt::CrossCursor);
        setMouseTracking(true);
        setFocusPolicy(Qt::StrongFocus);
    }

    ScreenSnipOverlay::~ScreenSnipOverlay()
    {
        wipeCapture();
    }

    void ScreenSnipOverlay::wipeCapture()
    {
        if (!m_desktopPixmap.isNull()) {
            m_desktopPixmap = QPixmap();
        }
        m_dragging = false;
    }

    QPixmap ScreenSnipOverlay::captureVirtualDesktop(QRect& virtualGeometryOut) const
    {
        const QList<QScreen*> screens = QGuiApplication::screens();
        if (screens.isEmpty()) {
            virtualGeometryOut = {};
            return {};
        }

        QRect combined;
        for (QScreen* screen : screens) {
            if (screen) {
                combined = combined.united(screen->geometry());
            }
        }
        virtualGeometryOut = combined;
        if (combined.isEmpty()) {
            return {};
        }

        QPixmap canvas(combined.size());
        canvas.fill(Qt::black);
        QPainter painter(&canvas);
        for (QScreen* screen : screens) {
            if (!screen) {
                continue;
            }
            const QPixmap shot = screen->grabWindow(0);
            const QRect targetRect(screen->geometry().topLeft() - combined.topLeft(), screen->geometry().size());
            painter.drawPixmap(targetRect, shot);
        }
        painter.end();
        return canvas;
    }

    void ScreenSnipOverlay::startCapture()
    {
        wipeCapture();
        m_desktopPixmap = captureVirtualDesktop(m_virtualGeometry);
        if (m_desktopPixmap.isNull() || m_virtualGeometry.isEmpty()) {
            emit scanFailed(Text::tr("Could not capture the screen for QR scanning."));
            return;
        }
        setGeometry(m_virtualGeometry);
        show();
        raise();
        activateWindow();
        setFocus(Qt::ActiveWindowFocusReason);
    }

    void ScreenSnipOverlay::paintEvent(QPaintEvent*)
    {
        QPainter painter(this);
        if (!m_desktopPixmap.isNull()) {
            painter.drawPixmap(rect(), m_desktopPixmap);
        }

        // Dim unselected screen area.
        painter.fillRect(rect(), QColor(0, 0, 0, 115));

        const Tokens tok = Qafl::current();
        if (m_dragging) {
            const QRect sel = QRect(m_dragOrigin, m_dragCurrent).normalized().intersected(rect());
            if (!sel.isEmpty() && !m_desktopPixmap.isNull()) {
                painter.drawPixmap(sel, m_desktopPixmap, sel);
                painter.setPen(QPen(QColor(tok.accent), 2.0));
                painter.setBrush(Qt::NoBrush);
                painter.drawRect(sel.adjusted(0, 0, -1, -1));
            }
        }

        // Calm instruction pill centered near the top of primary screen.
        const QString hint = Text::tr("Drag around the QR code to scan · Press Esc to cancel");
        painter.setFont(Qafl::Type::bodyStrong());
        const QFontMetrics fm(painter.font());
        const int padX = 16;
        const int padY = 8;
        const int pillW = fm.horizontalAdvance(hint) + padX * 2;
        const int pillH = fm.height() + padY * 2;
        const QScreen* primary = QGuiApplication::primaryScreen();
        const QRect primaryLocal = primary
                                       ? QRect(primary->geometry().topLeft() - m_virtualGeometry.topLeft(),
                                               primary->geometry().size())
                                       : rect();
        const QRect pillRect(primaryLocal.center().x() - pillW / 2, primaryLocal.top() + 28, pillW, pillH);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setBrush(QColor(tok.bgSurface));
        painter.setPen(QPen(QColor(tok.borderStrong), 1.0));
        painter.drawRoundedRect(pillRect, 8.0, 8.0);
        painter.setPen(QColor(tok.textPrimary));
        painter.drawText(pillRect, Qt::AlignCenter, hint);
    }

    void ScreenSnipOverlay::mousePressEvent(QMouseEvent* event)
    {
        if (event->button() == Qt::RightButton) {
            hide();
            wipeCapture();
            emit canceled();
            return;
        }
        if (event->button() == Qt::LeftButton) {
            m_dragging = true;
            m_dragOrigin = event->pos();
            m_dragCurrent = event->pos();
            update();
        }
    }

    void ScreenSnipOverlay::mouseMoveEvent(QMouseEvent* event)
    {
        if (m_dragging) {
            m_dragCurrent = event->pos();
            update();
        }
    }

    void ScreenSnipOverlay::mouseReleaseEvent(QMouseEvent* event)
    {
        if (!m_dragging || event->button() != Qt::LeftButton) {
            return;
        }
        m_dragging = false;
        const QRect sel = QRect(m_dragOrigin, event->pos()).normalized().intersected(rect());
        QImage cropped;
        if (sel.width() >= 16 && sel.height() >= 16 && !m_desktopPixmap.isNull()) {
            cropped = m_desktopPixmap.copy(sel).toImage();
        }
        hide();
        wipeCapture();

        if (cropped.isNull()) {
            emit scanFailed(Text::tr("Select a larger region around the QR code."));
            return;
        }

        const DecodeResult decoded = decodeImage(std::move(cropped));
        if (decoded.ok) {
            emit qrDecoded(decoded.payload);
        } else {
            emit scanFailed(decoded.error);
        }
    }

    void ScreenSnipOverlay::keyPressEvent(QKeyEvent* event)
    {
        if (event->key() == Qt::Key_Escape) {
            hide();
            wipeCapture();
            emit canceled();
            event->accept();
            return;
        }
        QWidget::keyPressEvent(event);
    }
} // namespace Qafl::QrScanner
