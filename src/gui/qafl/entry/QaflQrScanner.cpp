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

#include "gui/qafl/entry/QaflQrScanner.h"
#include "gui/styles/qafl/QaflMetrics.h"

#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflTokens.h"
#include "gui/styles/qafl/QaflType.h"

#include <botan/mem_ops.h>

#ifdef QAFL_HAVE_ZXING
#include <ZXing/ReadBarcode.h>
#endif

#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QCoreApplication>
#include <QEventLoop>
#include <QFileDialog>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QImageReader>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QScopeGuard>
#include <QScreen>
#include <QStyle>
#include <QTimer>

#include <algorithm>

namespace Qafl::QrScanner
{
    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::QrScanner)
        };

        constexpr int CompositorSettleMs = 220;
        constexpr int SwitchWindowSeconds = 3;

        QWidget* resolveTopLevelHost(QWidget* hideTarget, const QWidget* exclude)
        {
            if (hideTarget) {
                QWidget* top = hideTarget->window();
                if (top && top != exclude && top->isVisible()) {
                    return top;
                }
            }
            if (QWidget* active = QApplication::activeWindow(); active && active != exclude && active->isVisible()) {
                return active;
            }
            const auto tops = QApplication::topLevelWidgets();
            for (QWidget* w : tops) {
                if (!w || w == exclude || !w->isVisible()) {
                    continue;
                }
                const Qt::WindowType type = w->windowType();
                if (type == Qt::Window || type == Qt::Dialog) {
                    return w;
                }
            }
            return nullptr;
        }

        // Tiny non-focus-stealing countdown pill shown during the 3s "Switch window" window.
        class CountdownPill final : public QWidget
        {
        public:
            explicit CountdownPill(QWidget* parent = nullptr)
                : QWidget(parent,
                          Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool
                              | Qt::WindowDoesNotAcceptFocus)
            {
                setObjectName(QStringLiteral("qaflQrCountdownPill"));
                setAttribute(Qt::WA_ShowWithoutActivating, true);
                setAttribute(Qt::WA_TranslucentBackground, true);
                auto* layout = new QHBoxLayout(this);
                layout->setContentsMargins(Metrics::margins(16, 10));
                m_label = new QLabel(this);
                m_label->setTextFormat(Qt::PlainText);
                Qafl::Type::apply(m_label, Qafl::Type::bodyStrong);
                layout->addWidget(m_label);
            }

            void setSecondsRemaining(int seconds)
            {
                m_label->setText(Text::tr("Switch to your browser… scanning in %1s").arg(seconds));
                const Tokens tok = Qafl::current();
                QPalette pal = m_label->palette();
                pal.setColor(QPalette::WindowText, QColor(tok.textPrimary));
                m_label->setPalette(pal);
                adjustSize();
                if (const QScreen* primary = QGuiApplication::primaryScreen()) {
                    const QRect g = primary->availableGeometry();
                    move(g.center().x() - width() / 2, g.top() + Metrics::s(28));
                }
                update();
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing, true);
                const Tokens tok = Qafl::current();
                painter.setBrush(QColor(tok.bgSurface));
                painter.setPen(QPen(QColor(tok.accent), 1.5));
                painter.drawRoundedRect(
                    QRectF(rect()).adjusted(1.0, 1.0, -1.0, -1.0), Metrics::sf(10.0), Metrics::sf(10.0));
            }

        private:
            QLabel* m_label = nullptr;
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

    DecodeResult decodeOtpAuthFromImage(QImage image)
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

        const ZXing::Barcodes barcodes = ZXing::ReadBarcodes(view, options);
        for (const ZXing::Barcode& barcode : barcodes) {
            if (!barcode.isValid()) {
                continue;
            }
            std::string utf8 = barcode.text();
            const auto wipeUtf8 = qScopeGuard([&utf8] {
                if (!utf8.empty()) {
                    Botan::secure_scrub_memory(utf8.data(), utf8.size());
                    utf8.clear();
                }
            });
            const QString payload = QString::fromUtf8(utf8.data(), static_cast<qsizetype>(utf8.size())).trimmed();
            if (payload.startsWith(QLatin1String("otpauth://"), Qt::CaseInsensitive)) {
                result.ok = true;
                result.payload = payload;
                return result;
            }
        }

        result.error = Text::tr("No one-time code QR was found on screen.");
        return result;
#endif
    }

    DecodeResult autoDetectOtpAuthInScreens(QList<QImage> screenImages)
    {
        DecodeResult finalRes;
        const auto wipeRemaining = qScopeGuard([&screenImages] {
            for (QImage& img : screenImages) {
                wipeImage(img);
            }
        });

        for (QImage& img : screenImages) {
            if (img.isNull()) {
                continue;
            }
            DecodeResult res = decodeOtpAuthFromImage(std::move(img));
            if (res.ok) {
                return res;
            }
        }
        finalRes.error = Text::tr("No one-time code QR was found on screen.");
        return finalRes;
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

    DecodeResult scanFromScreen(QWidget* parent)
    {
        DecodeResult result;
        if (!isDecoderAvailable()) {
            result.error = Text::tr("Offline QR decoding is not enabled in this build.");
            return result;
        }

        ScreenSnipOverlay overlay;
        QEventLoop loop;
        QObject::connect(&overlay, &ScreenSnipOverlay::qrDecoded, &loop, [&](const QString& payload) {
            result.ok = true;
            result.payload = payload;
            loop.quit();
        });
        QObject::connect(&overlay, &ScreenSnipOverlay::scanFailed, &loop, [&](const QString& err) {
            result.ok = false;
            result.error = err;
            loop.quit();
        });
        QObject::connect(&overlay, &ScreenSnipOverlay::canceled, &loop, [&]() {
            result.ok = false;
            result.error.clear();
            loop.quit();
        });

        overlay.startCapture(parent);
        loop.exec();
        return result;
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
        stopSwitchCountdown();
        wipeCapture();
        restoreHostWindow();
    }

    void ScreenSnipOverlay::hideHostWindow(QWidget* hideTarget)
    {
        if (m_hiddenHost) {
            return;
        }
        QWidget* host = resolveTopLevelHost(hideTarget, this);
        if (!host) {
            return;
        }
        m_hiddenHost = host;
        m_hostWasMaximized = host->isMaximized();
        m_hostWasFullScreen = host->isFullScreen();
        m_hostGeometry = host->geometry();
        host->hide();
        QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
    }

    void ScreenSnipOverlay::restoreHostWindow()
    {
        if (!m_hiddenHost) {
            return;
        }
        QWidget* host = m_hiddenHost.data();
        m_hiddenHost.clear();
        if (m_hostWasFullScreen) {
            host->showFullScreen();
        } else if (m_hostWasMaximized) {
            host->showMaximized();
        } else {
            host->showNormal();
            if (m_hostGeometry.isValid()) {
                host->setGeometry(m_hostGeometry);
            }
        }
        host->raise();
        host->activateWindow();
    }

    void ScreenSnipOverlay::wipeCapture()
    {
        if (!m_desktopPixmap.isNull()) {
            m_desktopPixmap = QPixmap();
        }
        m_dragging = false;
        m_switchBtnHovered = false;
    }

    void ScreenSnipOverlay::stopSwitchCountdown()
    {
        m_countdownSeconds = 0;
        if (m_countdownBanner) {
            m_countdownBanner->hide();
            m_countdownBanner->deleteLater();
            m_countdownBanner.clear();
        }
    }

    void ScreenSnipOverlay::finishDecoded(const QString& payload)
    {
        stopSwitchCountdown();
        hide();
        wipeCapture();
        restoreHostWindow();
        emit qrDecoded(payload);
    }

    void ScreenSnipOverlay::finishFailed(const QString& error)
    {
        stopSwitchCountdown();
        hide();
        wipeCapture();
        restoreHostWindow();
        emit scanFailed(error);
    }

    void ScreenSnipOverlay::finishCanceled()
    {
        stopSwitchCountdown();
        hide();
        wipeCapture();
        restoreHostWindow();
        emit canceled();
    }

    void ScreenSnipOverlay::startCapture(QWidget* hideTarget)
    {
        stopSwitchCountdown();
        wipeCapture();
        hideHostWindow(hideTarget);

        // Give the desktop compositor ~220ms to hide Qafl and uncover the browser window behind it.
        QTimer::singleShot(CompositorSettleMs, this, [this] { performCapturePass(); });
    }

    void ScreenSnipOverlay::performCapturePass()
    {
        stopSwitchCountdown();
        wipeCapture();

        const QList<QScreen*> screens = QGuiApplication::screens();
        if (screens.isEmpty()) {
            finishFailed(Text::tr("Could not capture the screen for QR scanning."));
            return;
        }

        QRect combined;
        for (QScreen* screen : screens) {
            if (screen) {
                combined = combined.united(screen->geometry());
            }
        }
        m_virtualGeometry = combined;
        if (combined.isEmpty()) {
            finishFailed(Text::tr("Could not capture the screen for QR scanning."));
            return;
        }

        // Grab every monitor once in RAM, auto-detect otpauth:// immediately, and only show the
        // snip overlay if no 2FA QR code is already visible on the uncovered desktop.
        struct CapturedScreen
        {
            QRect targetRect;
            QImage image;
        };
        QList<CapturedScreen> captured;
        captured.reserve(screens.size());
        const auto wipeCaptured = qScopeGuard([&captured] {
            for (qsizetype i = 0; i < captured.size(); ++i) {
                wipeImage(captured[i].image);
            }
        });

        for (QScreen* screen : screens) {
            if (!screen) {
                continue;
            }
            QPixmap shot = screen->grabWindow(0);
            QImage img = shot.toImage();
            shot = QPixmap();
            if (img.isNull()) {
                continue;
            }

            // Smart Instant Auto-Detect: check each uncovered monitor for an otpauth:// QR code.
            const DecodeResult autoRes = decodeOtpAuthFromImage(img.copy());
            if (autoRes.ok) {
                wipeImage(img);
                finishDecoded(autoRes.payload);
                return;
            }

            const QRect targetRect(screen->geometry().topLeft() - combined.topLeft(), screen->geometry().size());
            captured.append({targetRect, std::move(img)});
        }

        if (captured.isEmpty()) {
            finishFailed(Text::tr("Could not capture the screen for QR scanning."));
            return;
        }

        QPixmap canvas(combined.size());
        canvas.fill(Qt::black);
        QPainter painter(&canvas);
        for (qsizetype i = 0; i < captured.size(); ++i) {
            painter.drawImage(captured[i].targetRect, captured[i].image);
            wipeImage(captured[i].image);
        }
        painter.end();

        m_desktopPixmap = std::move(canvas);
        setGeometry(m_virtualGeometry);
        show();
        raise();
        activateWindow();
        setFocus(Qt::ActiveWindowFocusReason);
    }

    void ScreenSnipOverlay::startSwitchWindowCountdown()
    {
        hide();
        wipeCapture();

        auto* pill = new CountdownPill();
        m_countdownBanner = pill;
        m_countdownSeconds = SwitchWindowSeconds;
        pill->setSecondsRemaining(m_countdownSeconds);
        pill->show();
        pill->raise();

        auto* tick = new QTimer(pill);
        tick->setInterval(1000);
        connect(tick, &QTimer::timeout, this, [this, pill, tick] {
            --m_countdownSeconds;
            if (m_countdownSeconds > 0 && m_countdownBanner == pill) {
                pill->setSecondsRemaining(m_countdownSeconds);
                return;
            }
            tick->stop();
            stopSwitchCountdown();
            // Brief 120ms pause so the countdown pill vanishes before grabbing the screen.
            QTimer::singleShot(120, this, [this] { performCapturePass(); });
        });
        tick->start();
    }

    QRect ScreenSnipOverlay::primaryLocalRect() const
    {
        const QScreen* primary = QGuiApplication::primaryScreen();
        return primary ? QRect(primary->geometry().topLeft() - m_virtualGeometry.topLeft(), primary->geometry().size())
                       : rect();
    }

    void ScreenSnipOverlay::computeToolbarLayout(QRect& pillRectOut, QRect& hintRectOut, QRect& switchBtnRectOut) const
    {
        const QString hint = Text::tr("Drag around the QR code · Esc to cancel");
        const QString btnText = Text::tr("Switch window (3s)");
        const QFontMetrics hintFm(Qafl::Type::bodyStrong());
        const QFontMetrics btnFm(Qafl::Type::captionStrong());

        const int padX = 16;
        const int padY = 8;
        const int gap = 14;
        const int btnPadX = 12;
        const int btnH = (std::max)(28, btnFm.height() + 10);
        const int btnW = btnFm.horizontalAdvance(btnText) + btnPadX * 2;
        const int hintW = hintFm.horizontalAdvance(hint);
        const int pillH = (std::max)(hintFm.height() + padY * 2, btnH + 12);
        const int pillW = padX + hintW + gap + btnW + padX;

        const QRect primaryLocal = primaryLocalRect();
        pillRectOut = QRect(primaryLocal.center().x() - pillW / 2, primaryLocal.top() + 28, pillW, pillH);

        const QRect logicalHint(pillRectOut.left() + padX, pillRectOut.top(), hintW, pillH);
        const QRect logicalBtn(pillRectOut.left() + padX + hintW + gap,
                               pillRectOut.top() + (pillH - btnH) / 2,
                               btnW,
                               btnH);
        hintRectOut = QStyle::visualRect(layoutDirection(), pillRectOut, logicalHint);
        switchBtnRectOut = QStyle::visualRect(layoutDirection(), pillRectOut, logicalBtn);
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

        // Floating top-center pill with instruction + "Switch window (3s)" button.
        QRect pillRect;
        QRect hintRect;
        QRect switchBtnRect;
        computeToolbarLayout(pillRect, hintRect, switchBtnRect);
        m_switchBtnRect = switchBtnRect;

        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setBrush(QColor(tok.bgSurface));
        painter.setPen(QPen(QColor(tok.borderStrong), 1.0));
        painter.drawRoundedRect(pillRect, Metrics::sf(10.0), Metrics::sf(10.0));

        painter.setFont(Qafl::Type::bodyStrong());
        painter.setPen(QColor(tok.textPrimary));
        painter.drawText(hintRect, Qt::AlignCenter, Text::tr("Drag around the QR code · Esc to cancel"));

        painter.setBrush(QColor(m_switchBtnHovered ? tok.accentHover : tok.accent));
        painter.setPen(Qt::NoPen);
        painter.drawRoundedRect(
            switchBtnRect, Metrics::sf(Metrics::RadiusControl), Metrics::sf(Metrics::RadiusControl));
        painter.setFont(Qafl::Type::captionStrong());
        painter.setPen(QColor(tok.accentOn));
        painter.drawText(switchBtnRect, Qt::AlignCenter, Text::tr("Switch window (3s)"));
    }

    void ScreenSnipOverlay::mousePressEvent(QMouseEvent* event)
    {
        if (event->button() == Qt::RightButton) {
            finishCanceled();
            return;
        }
        if (event->button() == Qt::LeftButton) {
            if (m_switchBtnRect.contains(event->pos())) {
                startSwitchWindowCountdown();
                return;
            }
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
            return;
        }
        const bool overBtn = m_switchBtnRect.contains(event->pos());
        if (overBtn != m_switchBtnHovered) {
            m_switchBtnHovered = overBtn;
            setCursor(overBtn ? Qt::PointingHandCursor : Qt::CrossCursor);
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

        if (cropped.isNull()) {
            finishFailed(Text::tr("Select a larger region around the QR code."));
            return;
        }

        const DecodeResult decoded = decodeImage(std::move(cropped));
        if (decoded.ok) {
            finishDecoded(decoded.payload);
        } else {
            finishFailed(decoded.error);
        }
    }

    void ScreenSnipOverlay::keyPressEvent(QKeyEvent* event)
    {
        if (event->key() == Qt::Key_Escape) {
            finishCanceled();
            event->accept();
            return;
        }
        QWidget::keyPressEvent(event);
    }

    void ScreenSnipOverlay::closeEvent(QCloseEvent* event)
    {
        // Alt+F4 on the overlay: the hidden Qafl window has to come back.
        event->accept();
        finishCanceled();
    }
} // namespace Qafl::QrScanner
