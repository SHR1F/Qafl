/*
 *  Copyright (C) 2026 Qafl contributors
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 2 or (at your option)
 *  version 3 of the License.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "gui/styles/qafl/QaflDoor.h"

#include "gui/styles/qafl/QaflMark.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflSheet.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflTokens.h"
#include "gui/styles/qafl/QaflType.h"

#include <QCoreApplication>
#include <QEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPaintEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>
#include <QVariantAnimation>

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace Qafl::Door
{
    using Motion::Lock::Pose;

    namespace
    {
        // In the logo's 256-unit box. The band is as high as fits between the letter and the raised pins.
        constexpr qreal BandTop = 25.0;
        constexpr qreal BandBottom = 77.0;
        constexpr qreal SocketRadius = 19.0;
        constexpr qreal LatticeOpacity = 0.05;

        struct Colors
        {
            QColor door, band, letter, pin;
        };

        Colors colors()
        {
            if (isHighContrast()) {
                const auto t = current();
                return {QColor(t.bgWindow), QColor(t.bgControlHover), QColor(t.textPrimary), QColor(t.accent)};
            }
            const auto brand = brandTokens(isDark());
            return {QColor(brand.door), QColor(brand.doorRaised), Qt::white, QColor(brand.pin)};
        }

        QColor blend(const QColor& from, const QColor& to, qreal t)
        {
            const auto mix = [t](int a, int b) { return qRound(a + (b - a) * t); };
            return QColor(mix(from.red(), to.red()), mix(from.green(), to.green()), mix(from.blue(), to.blue()));
        }

        QRectF between(const QRectF& a, const QRectF& b, qreal t)
        {
            const auto mix = [t](qreal x, qreal y) { return x + (y - x) * t; };
            return {mix(a.x(), b.x()), mix(a.y(), b.y()), mix(a.width(), b.width()), mix(a.height(), b.height())};
        }

        // Turned wood, 32 px a square: thin bars with a bead where they cross.
        QPixmap latticeTile(qreal ratio)
        {
            constexpr int Side = 32;
            QPixmap tile(qRound(Side * ratio), qRound(Side * ratio));
            tile.setDevicePixelRatio(ratio);
            tile.fill(Qt::transparent);
            QPainter painter(&tile);
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setPen(QPen(QColor(255, 255, 255, 190), 1.0));
            painter.drawLine(QPointF(0, 16), QPointF(32, 16));
            painter.drawLine(QPointF(16, 0), QPointF(16, 32));
            painter.setPen(Qt::NoPen);
            painter.setBrush(Qt::white);
            painter.drawEllipse(QPointF(16, 16), 3.4, 3.4);
            for (const qreal edge : {0.0, 32.0}) {
                painter.drawEllipse(QPointF(edge, 16), 4.0, 2.0);
                painter.drawEllipse(QPointF(16, edge), 2.0, 4.0);
            }
            return tile;
        }

        void drawLock(QPainter& painter,
                      const QRectF& box,
                      const QRectF& door,
                      const Pose& pose,
                      const Colors& tone,
                      const QColor& behind,
                      qreal ring = 1.0,
                      qreal bowl = 1.0,
                      bool rightDot = true,
                      bool leftDot = true)
        {
            const qreal unit = box.width() / 256.0;
            painter.save();
            painter.setRenderHint(QPainter::Antialiasing);
            painter.translate(box.topLeft());
            painter.scale(unit, unit);
            const QPointF right = Mark::rightPin();
            const QPointF left = Mark::leftPin();
            painter.setPen(Qt::NoPen);
            if (pose.bolt < 1.0) {
                const qreal start = (door.left() - box.left()) / unit - 60.0;
                const qreal end = (door.right() - box.left()) / unit + 60.0;
                painter.save();
                painter.translate(pose.bolt * (door.width() + 120.0) / unit, 0.0);
                // Round where it ends; the other end is always outside the door.
                painter.setBrush(tone.band);
                const qreal round = (BandBottom - BandTop) / 2.0;
                painter.drawRoundedRect(QRectF(QPointF(start, BandTop), QPointF(end, BandBottom)), round, round);
                painter.setBrush(behind);
                painter.drawEllipse(right, SocketRadius, SocketRadius);
                painter.drawEllipse(left, SocketRadius, SocketRadius);
                painter.restore();
            }
            Mark::paintLetter(painter, tone.letter, ring, bowl);
            painter.setPen(Qt::NoPen);
            painter.setBrush(tone.pin);
            const qreal radius = Mark::pinRadius();
            if (rightDot) {
                painter.drawEllipse(right - QPointF(0, pose.right), radius, radius);
            }
            if (leftDot) {
                painter.drawEllipse(left - QPointF(0, pose.left), radius, radius);
            }
            painter.restore();
        }

        // The door on its way into the logo. It lies over the window, takes no input and is gone afterwards.
        class Fold final : public QWidget
        {
        public:
            Fold(QWidget* window, const Surface::Sight& last, QWidget* logo)
                : QWidget(window)
                , m_logo(logo)
                , m_last(last)
                , m_pose(last.pose)
                , m_clock(new QVariantAnimation(this))
            {
                setObjectName(QStringLiteral("qaflDoorFold"));
                setAttribute(Qt::WA_TransparentForMouseEvents);
                setAttribute(Qt::WA_OpaquePaintEvent);
                setFocusPolicy(Qt::NoFocus);
                setGeometry(window->rect());
                m_clock->setStartValue(0.0);
                m_clock->setEndValue(static_cast<qreal>(Motion::Lock::Opening));
                m_clock->setDuration(Motion::Lock::Opening);
                connect(m_clock, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
                    step(value.toReal());
                });
                connect(m_clock, &QVariantAnimation::finished, this, &Fold::finish);
                QWidget::show();
                raise();
                qApp->installEventFilter(this);
                // The vault finishes laying itself out first. Its picture is taken once, before the clock
                // starts, so that no frame waits for the list underneath.
                // A vault that was just made still has its side panes to place.
                const bool made = m_last.area != QRectF(rect());
                QTimer::singleShot(made ? 60 : 0, this, &Fold::begin);
            }

            void finish()
            {
                if (m_done) {
                    return;
                }
                m_done = true;
                m_clock->stop();
                m_vault = {};
                m_last = {};
                hide();
                deleteLater();
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                switch (event->type()) {
                case QEvent::ShortcutOverride:
                case QEvent::KeyPress:
                case QEvent::MouseButtonPress:
                case QEvent::Wheel:
                case QEvent::TouchBegin:
                    finish();
                    break;
                case QEvent::Resize:
                case QEvent::Hide:
                    if (watched == parentWidget()) {
                        finish();
                    }
                    break;
                default:
                    break;
                }
                return false;
            }

            void paintEvent(QPaintEvent* event) override
            {
                QPainter painter(this);
                const QRectF whole(m_last.area);
                const auto tone = colors();
                const qreal fold = m_pose.fold;
                const QRectF tile = between(whole, m_target, fold);
                const qreal corner = std::min(tile.width(), tile.height()) * Mark::cornerShare() * std::min(1.0, fold * 4.0);
                if (fold > 0.0 || whole != QRectF(rect())) {
                    // Only the part of the vault that the door has left.
                    const int inset = qCeil(corner) + 1;
                    const QRegion covered = QRegion(tile.toAlignedRect().adjusted(inset, 1, -inset, -1))
                                                .united(tile.toAlignedRect().adjusted(1, inset, -1, -inset));
                    painter.setClipRegion(event->region().subtracted(covered));
                    painter.drawPixmap(0, 0, m_vault);
                    painter.setClipRegion(event->region());
                }
                const QColor green = blend(tone.door, QColor(brandTokens(isDark()).tile), fold);
                QPainterPath shape;
                shape.addRoundedRect(tile, corner, corner);
                painter.setRenderHint(QPainter::Antialiasing);
                if (fold > 0.0) {
                    painter.fillPath(shape, green);
                    painter.setClipPath(shape, Qt::IntersectClip);
                } else {
                    painter.fillRect(whole, green);
                    painter.setClipRect(whole, Qt::IntersectClip);
                }
                const qreal words = 1.0 - m_ms / 100.0;
                if (words > 0.0) {
                    painter.setOpacity(words);
                    painter.drawPixmap(m_last.doorAt, m_last.door);
                    painter.setOpacity(1.0);
                }
                drawLock(painter, between(m_last.lock, m_target, fold), tile, m_pose, tone, green);
                if (words > 0.0) {
                    painter.setOpacity(words);
                    painter.drawPixmap(m_last.wordsAt, m_last.words);
                }
            }

        private:
            void begin()
            {
                auto* window = parentWidget();
                if (m_done || !m_logo || !m_logo->isVisible()) {
                    finish();
                    return;
                }
                const qreal side = Metrics::sf(LogoSide);
                m_target = QRectF(0, 0, side, side);
                m_target.moveCenter(QRectF(QRect(m_logo->mapTo(window, QPoint()), m_logo->size())).center());
                const qreal ratio = devicePixelRatioF();
                m_vault = QPixmap(window->size() * ratio);
                m_vault.setDevicePixelRatio(ratio);
                m_vault.fill(window->palette().color(QPalette::Window));
                {
                    QPainter painter(&m_vault);
                    for (auto* child : window->findChildren<QWidget*>(QString(), Qt::FindDirectChildrenOnly)) {
                        if (child != this && child->isVisible() && !child->isWindow()) {
                            child->render(&painter, child->pos(), QRegion(), QWidget::DrawWindowBackground | QWidget::DrawChildren);
                        }
                    }
                }
                {
                    // The door is the logo while it is on its way, so there is not a second one waiting for it.
                    const QRect place = m_target.toAlignedRect().adjusted(-1, -1, 1, 1);
                    const QRect beside(QPoint(place.left() - 2, place.center().y()) * ratio, QSize(1, 1));
                    const QColor bar = m_vault.copy(beside).toImage().pixelColor(0, 0);
                    QPainter(&m_vault).fillRect(place, bar);
                }
                m_clock->start();
            }

            void step(qreal ms)
            {
                const auto before = m_pose;
                m_ms = ms;
                m_pose = Motion::Lock::opening(ms, m_last.pose);
                // The door only shrinks, so what it covered last time is all there is to draw.
                update(between(m_last.area, m_target, before.fold).toAlignedRect().adjusted(-1, -1, 1, 1));
            }

            static constexpr qreal LogoSide = 32.0; // Shell::MarkButton draws the mark this large

            QPointer<QWidget> m_logo;
            Surface::Sight m_last;
            Pose m_pose;
            QVariantAnimation* const m_clock;
            QRectF m_target;
            QPixmap m_vault;
            qreal m_ms = 0.0;
            bool m_done = false;
        };
    } // namespace

    void paintLock(QPainter& painter, const QRectF& box, const QRectF& door, const Pose& pose)
    {
        const auto tone = colors();
        drawLock(painter, box, door, pose, tone, tone.door);
    }

    Surface::Surface(QWidget* parent)
        : QWidget(parent)
    {
        setAttribute(Qt::WA_OpaquePaintEvent);
        installThemeRefresh(this, [this] { update(); });
    }

    void Surface::setLockSpace(QWidget* space)
    {
        m_space = space;
        space->installEventFilter(this);
        update();
    }

    void Surface::setWords(QWidget* words)
    {
        m_words = words;
    }

    QRectF Surface::lockBox() const
    {
        if (!m_space) {
            return {};
        }
        const QRectF space(m_space->mapTo(this, QPoint()), m_space->size());
        const qreal side = std::min(space.width(), space.height());
        QRectF box(0, 0, side, side);
        box.moveCenter(space.center());
        return box;
    }

    Pose Surface::pose() const
    {
        return m_pose;
    }

    bool Surface::isMoving() const
    {
        return m_move && m_move->state() == QAbstractAnimation::Running;
    }

    bool Surface::isWaiting() const
    {
        return m_waiting;
    }

    void Surface::run(int duration, int loops, std::function<Pose(qreal)> at)
    {
        delete m_move;
        m_ring = m_bowl = 1.0;
        m_dots[0] = m_dots[1] = true;
        m_waiting = loops < 0;
        if (!Motion::enabled() || !isVisible()) {
            showPose(loops < 0 ? Pose{} : at(duration));
            return;
        }
        showPose(at(0));
        m_move = new QVariantAnimation(this);
        m_move->setObjectName(QStringLiteral("qaflLockMove"));
        m_move->setStartValue(0.0);
        m_move->setEndValue(static_cast<qreal>(duration));
        m_move->setDuration(duration);
        m_move->setLoopCount(loops);
        connect(m_move, &QVariantAnimation::valueChanged, this, [this, at = std::move(at)](const QVariant& ms) {
            showPose(at(ms.toReal()));
        });
        m_move->start();
    }

    void Surface::showPose(const Pose& pose)
    {
        m_pose = pose;
        update(lockBand());
    }

    void Surface::wait()
    {
        run(Motion::Lock::Waiting, -1, Motion::Lock::waiting);
    }

    void Surface::refuse()
    {
        run(Motion::Lock::Refused, 1, [from = m_pose](qreal ms) { return Motion::Lock::refused(ms, from); });
    }

    void Surface::shut()
    {
        run(Motion::Lock::Closing, 1, Motion::Lock::closing);
    }

    void Surface::rest()
    {
        delete m_move;
        m_waiting = false;
        m_home[0] = m_home[1] = true;
        showPose({});
    }

    void Surface::buildLock()
    {
        delete m_move;
        m_waiting = false;
        m_home[0] = m_home[1] = false;
        showPose({Motion::Lock::Raised, Motion::Lock::Raised, 0.0, 0.0});
    }

    void Surface::setPins(bool right, bool left)
    {
        if (m_home[0] == right && m_home[1] == left) {
            return;
        }
        m_home[0] = right;
        m_home[1] = left;
        run(Motion::Lock::PinFall + Motion::Lock::PinStagger, 1, [from = m_pose, right, left](qreal ms) {
            const auto pin = [ms](bool home, qreal start, qreal at) {
                return home ? Motion::Lock::fall(ms, at, start)
                            : Motion::Lock::rise(ms, at, Motion::Lock::Raised, start);
            };
            return Pose{pin(right, from.right, 0), pin(left, from.left, Motion::Lock::PinStagger), 0.0, 0.0};
        });
    }

    bool Surface::isPinHome(bool right) const
    {
        return m_home[right ? 0 : 1];
    }

    void Surface::write()
    {
        constexpr int Total = 960;
        constexpr qreal FallsFrom = 90.0;
        run(Total, 1, [this](qreal ms) {
            const auto along = [ms](qreal at, qreal length) {
                static const QEasingCurve curve(QEasingCurve::InOutCubic);
                return curve.valueForProgress(std::clamp((ms - at) / length, 0.0, 1.0));
            };
            m_ring = along(0, 300);
            m_bowl = along(260, 360);
            m_dots[0] = ms >= 620;
            m_dots[1] = ms >= 760;
            return Pose{Motion::Lock::fall(ms, 620, FallsFrom), Motion::Lock::fall(ms, 760, FallsFrom), 0.0, 0.0};
        });
    }

    QRect Surface::lockBand() const
    {
        const QRectF box = lockBox();
        const qreal unit = box.width() / 256.0;
        if (m_ring < 1.0 || m_bowl < 1.0 || !m_dots[0] || !m_dots[1]) {
            return QRectF(0, box.top() - 64 * unit, width(), box.height() + 64 * unit).toAlignedRect();
        }
        const qreal top = box.top() + (Mark::rightPin().y() - Mark::pinRadius() - 92.0) * unit;
        return QRectF(0, top, width(), box.top() + BandBottom * unit - top).toAlignedRect().adjusted(0, -2, 0, 2);
    }

    bool Surface::eventFilter(QObject* watched, QEvent* event)
    {
        if (watched == m_space && (event->type() == QEvent::Move || event->type() == QEvent::Resize)) {
            update();
        }
        return QWidget::eventFilter(watched, event);
    }

    // By the time a vault says that it is open, the page behind it has been squeezed away by the panes that
    // take its place. So the door remembers where the lock stood while it can still be seen.
    void Surface::remember()
    {
        m_last = {};
        if (!window()->isVisible() || size().isEmpty() || !Motion::enabled()) {
            return;
        }
        auto* top = window();
        // The bars above and below a door that fills its page are green too.
        const QRect here(mapTo(top, QPoint()), size());
        m_last.area = here.width() == top->width() ? QRectF(top->rect()) : QRectF(here.x(), 0, here.width(), top->height());
        m_last.lock = lockBox().translated(mapTo(top, QPoint()));
        m_last.pose = m_pose;
        m_last.door = m_background;
        m_last.doorAt = mapTo(top, QPoint());
        // A password that is shown in clear is never part of the picture.
        const auto inClear = [](QWidget* words) {
            const auto edits = words->findChildren<QLineEdit*>();
            return std::any_of(edits.begin(), edits.end(), [](QLineEdit* edit) {
                return edit->property("qaflUnlockPassword").toBool() && edit->echoMode() == QLineEdit::Normal;
            });
        };
        if (m_words && !m_words->size().isEmpty() && !inClear(m_words)) {
            const qreal ratio = devicePixelRatioF();
            m_last.words = QPixmap(m_words->size() * ratio);
            m_last.words.setDevicePixelRatio(ratio);
            m_last.words.fill(Qt::transparent);
            m_words->render(&m_last.words, QPoint(), QRegion(), QWidget::DrawChildren);
            m_last.wordsAt = m_words->mapTo(top, QPoint());
        }
    }

    void Surface::showEvent(QShowEvent* event)
    {
        QWidget::showEvent(event);
        m_last = {};
    }

    Surface::Sight Surface::takeSight()
    {
        return std::exchange(m_last, {});
    }

    void Surface::changeEvent(QEvent* event)
    {
        QWidget::changeEvent(event);
        if (event->type() == QEvent::PaletteChange || event->type() == QEvent::StyleChange) {
            update();
        }
    }

    void Surface::drawBackground(QPainter& painter, const QRegion& exposed)
    {
        const qreal ratio = devicePixelRatioF();
        const auto theme = themeGeneration();
        if (m_background.isNull() || m_background.deviceIndependentSize().toSize() != size() || m_backgroundTheme != theme
            || !qFuzzyCompare(m_background.devicePixelRatio(), ratio)) {
            m_background = QPixmap((QSizeF(size()) * ratio).toSize());
            m_background.setDevicePixelRatio(ratio);
            m_background.fill(colors().door);
            m_backgroundTheme = theme;
            if (!isHighContrast()) {
                // The wood fades out towards the bars above and below, which are plain.
                QPixmap wood(m_background.size());
                wood.setDevicePixelRatio(ratio);
                wood.fill(Qt::transparent);
                {
                    QPainter lattice(&wood);
                    lattice.fillRect(rect(), QBrush(latticeTile(ratio)));
                    lattice.setCompositionMode(QPainter::CompositionMode_DestinationIn);
                    QLinearGradient fade(0, 0, 0, height());
                    QColor clear(Qt::black);
                    clear.setAlpha(0);
                    fade.setColorAt(0.0, clear);
                    fade.setColorAt(0.3, Qt::black);
                    fade.setColorAt(0.7, Qt::black);
                    fade.setColorAt(1.0, clear);
                    lattice.fillRect(rect(), fade);
                }
                QPainter painter(&m_background);
                painter.setOpacity(LatticeOpacity);
                painter.drawPixmap(0, 0, wood);
            }
        }
        if (const auto* sheet = window(); Sheet::isDressed(sheet)) { // the small door on its own, with round corners
            QBrush wood(m_background);
            painter.save();
            painter.setClipRegion(exposed);
            painter.setRenderHint(QPainter::Antialiasing);
            painter.fillPath(Sheet::shapeInside(this), wood);
            painter.restore();
            return;
        }
        for (const QRect& part : exposed) {
            painter.drawPixmap(QRectF(part), m_background, QRectF(QPointF(part.topLeft()) * ratio, QSizeF(part.size()) * ratio));
        }
    }

    void Surface::paintEvent(QPaintEvent* event)
    {
        QPainter painter(this);
        drawBackground(painter, event->region());
        if (!m_space || m_space->isHidden()) {
            return;
        }
        const QRectF box = lockBox();
        if (!QRectF(lockBand()).united(box).intersects(QRectF(event->rect()))) {
            return;
        }
        const auto tone = colors();
        drawLock(painter, box, QRectF(rect()), m_pose, tone, tone.door, m_ring, m_bowl, m_dots[0], m_dots[1]);
    }

    Side::Side(const QString& headline, const QString& sentence, QWidget* parent)
        : QWidget(parent)
        , m_surface(new Surface(this))
        , m_lock(new QWidget(m_surface))
        , m_words(new QWidget(m_surface))
        , m_headline(new QLabel(headline, m_words))
        , m_sentence(new QLabel(sentence, m_words))
    {
        auto* outer = new QVBoxLayout(this);
        outer->setContentsMargins(0, 0, 0, 0);
        outer->addWidget(m_surface);
        m_lock->setAttribute(Qt::WA_TransparentForMouseEvents);
        m_content = new QVBoxLayout(m_surface);
        m_content->setSpacing(0);
        m_content->addStretch(5);
        m_content->addWidget(m_lock, 0, Qt::AlignHCenter);
        auto* words = new QVBoxLayout(m_words);
        words->setContentsMargins(0, 0, 0, 0);
        words->setSpacing(0);
        for (auto* label : {m_headline, m_sentence}) {
            label->setTextFormat(Qt::PlainText);
            label->setWordWrap(true);
            label->setAlignment(Qt::AlignCenter);
            words->addWidget(label);
        }
        m_content->addWidget(m_words);
        m_content->addStretch(6);
        m_headline->setObjectName(QStringLiteral("qaflDoorHeadline"));
        m_sentence->setObjectName(QStringLiteral("qaflDoorSentence"));
        Type::apply(m_headline, Type::title);
        setInk(m_headline, Ink::Bright);
        setInk(m_sentence, Ink::Soft);
        m_surface->setLockSpace(m_lock);
        m_surface->setWords(m_words);
        m_band = true;
        setBand(false);
    }

    Surface* Side::surface() const
    {
        return m_surface;
    }

    void Side::setText(const QString& headline, const QString& sentence)
    {
        m_headline->setText(headline);
        m_sentence->setText(sentence);
    }

    void Side::standIn(QWidget* window, int width)
    {
        m_width = width;
        // A wizard keeps its pages in a widget of its own, laid over the whole window.
        if (!window->layout()) {
            for (auto* child : window->findChildren<QWidget*>(QString(), Qt::FindDirectChildrenOnly)) {
                if (child->layout()) {
                    window = child;
                    break;
                }
            }
        }
        setParent(window);
        window->installEventFilter(this);
        fitWindow();
        show();
        lower();
    }

    void Side::fitWindow()
    {
        auto* window = parentWidget();
        const bool rtl = window->isRightToLeft();
        // Content margins are not mirrored by Qt.
        window->setContentsMargins(rtl ? 0 : m_width, 0, rtl ? m_width : 0, 0);
        setGeometry(rtl ? window->width() - m_width : 0, 0, m_width, window->height());
    }

    bool Side::eventFilter(QObject* watched, QEvent* event)
    {
        if (event->type() == QEvent::Resize || event->type() == QEvent::LayoutDirectionChange
            || event->type() == QEvent::Show) {
            fitWindow();
        }
        return QWidget::eventFilter(watched, event);
    }

    bool Side::isBand() const
    {
        return m_band;
    }

    void Side::setBand(bool band)
    {
        if (m_band == band) {
            return;
        }
        m_band = band;
        const int lock = Metrics::s(band ? 84 : 148);
        m_lock->setFixedSize(lock, lock);
        m_content->setContentsMargins(Metrics::margins(20, Metrics::Space4));
        m_headline->setContentsMargins(0, 0, 0, Metrics::s(band ? 0 : Metrics::Space3));
        m_sentence->setVisible(!band);
    }

    void open(Surface* surface, QWidget* logo)
    {
        if (!surface || !logo || !Motion::enabled()) {
            return;
        }
        auto* window = surface->window();
        if (window != logo->window() || !window->isVisible() || window->isMinimized()) {
            return;
        }
        finishOpening(window);
        const auto last = surface->takeSight();
        if (!last.lock.isEmpty()) {
            new Fold(window, last, logo);
        }
        surface->rest();
    }

    void finishOpening(QWidget* window)
    {
        if (auto* fold = window->findChild<QWidget*>(QStringLiteral("qaflDoorFold"), Qt::FindDirectChildrenOnly)) {
            static_cast<Fold*>(fold)->finish();
        }
    }

    QColor ink(Ink ink)
    {
        const auto t = current();
        if (isHighContrast()) {
            switch (ink) {
            case Ink::Warning:
                return QColor(t.warning);
            case Ink::Error:
                return QColor(t.danger);
            default:
                return QColor(t.textPrimary);
            }
        }
        const auto brand = brandTokens(isDark());
        switch (ink) {
        case Ink::Soft:
            return QColor(brand.doorText);
        case Ink::Warning:
            return QColor(brand.lamp);
        case Ink::Error:
            return QColor(brand.doorError);
        default:
            return Qt::white;
        }
    }

    void setInk(QLabel* label, Ink tone)
    {
        const auto apply = [label = QPointer<QLabel>(label), tone] {
            if (!label) {
                return;
            }
            const QColor color = ink(tone);
            auto palette = label->palette();
            palette.setColor(QPalette::WindowText, color);
            palette.setColor(QPalette::Text, color);
            label->setPalette(palette);
        };
        apply();
        installThemeRefresh(label, apply);
    }

    void setButton(QPushButton* button, const char* kind)
    {
        button->setProperty("qaflDoorButton", QString::fromLatin1(kind));
        button->setCursor(Qt::PointingHandCursor);
    }
} // namespace Qafl::Door
