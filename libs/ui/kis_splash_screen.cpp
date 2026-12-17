/*
 *  SPDX-FileCopyrightText: 2014 Boudewijn Rempt <boud@valdyas.org>
 *  SPDX-FileCopyrightText: 2021 Alvin Wong <alvin@alvinhc.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "kis_splash_screen.h"

#include <QApplication>
#include <QEasingCurve>
#include <QPainter>
#include <QScreen>
#include <QVariantAnimation>
#include <QWindow>

#include <klocalizedstring.h>
#ifdef Q_OS_ANDROID
#include <KisAndroidDonations.h>
#include <kis_config.h>
#endif

namespace
{
const QString exLogo = QStringLiteral(":/krita-ex-logo.png");
constexpr int introDurationMs = 250;

qreal introProgress(const QElapsedTimer &clock)
{
    const qreal elapsed = clock.isValid() ? clock.elapsed() : introDurationMs;
    return QEasingCurve(QEasingCurve::OutCubic).valueForProgress(qMin(qreal(1), elapsed / introDurationMs));
}
}
QString KisSplashScreen::Source::description() const
{
    QString text = title;
    if (isAvailable) {
        if (isDefault) {
            return i18nc("Splash image default", "%1 (default)", text);
        } else {
            return text;
        }
    } else {
        return i18nc("Splash image unavailable", "%1 (not available)", text);
    }
}

QString KisSplashScreen::Source::artistCredit() const
{
    if (artistName.isEmpty()) {
        return QString();
    } else {
        return i18nc("splash image credit", "Artwork by: %1", artistName);
    }
}

KisSplashScreen::KisSplashScreen(int height, QWidget *parent, Qt::WindowFlags flags)
    : QWidget(parent, flags)
    , m_logo(exLogo)
{
    setWindowTitle(QStringLiteral("KritaEX")); // window manager metadata, not painted
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAttribute(Qt::WA_TransparentForMouseEvents);
    if (windowType() == Qt::SplashScreen) {
        setWindowFlag(Qt::FramelessWindowHint);
        setWindowFlag(Qt::WindowTransparentForInput);
        // Qt needs this before native window creation on Windows.
        setAttribute(Qt::WA_TranslucentBackground);
    }
    const int shortSide = qBound(160, height * 3 / 5, 360);
    setFixedSize(shortSide, shortSide);
    m_animationTick.setInterval(16);
    connect(&m_animationTick, &QTimer::timeout, this, [this] {
        if (!isVisible() || m_animationClock.elapsed() >= introDurationMs) {
            m_animationTick.stop();
        }
        update();
    });
}

void KisSplashScreen::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    const QRectF area(rect());
    if (windowType() == Qt::SplashScreen) {
        // Clear pixels from the previous frame before the logo changes size.
        painter.setCompositionMode(QPainter::CompositionMode_Source);
        painter.fillRect(area, Qt::transparent);
        painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
    }

    const qreal intro = m_finishing ? m_introAtExit : introProgress(m_animationClock);
    const qreal scale = (0.90 + 0.10 * intro) * (1 - 0.22 * m_exitProgress);
    const qreal side = qMin(width(), height()) * 0.86 * scale;
    QRectF target(0, 0, side, side);
    target.moveCenter(area.center());
    painter.setOpacity(intro * (1 - m_exitProgress));
    painter.drawPixmap(target, m_logo, m_logo.rect());
}

KisSplashScreen::Source KisSplashScreen::getCurrentSource()
{
#ifdef Q_OS_ANDROID
    return getAvailableSource(KisConfig(true).splashScreenImage());
#else
    return getAvailableSource(QString());
#endif
}

KisSplashScreen::Source KisSplashScreen::getAvailableSource(const QString &key)
{
    const auto sources = getSources();
    for (const auto &source : sources) {
        if (source.isAvailable && source.key == key) {
            return source;
        }
    }
    return sources.first();
}

bool KisSplashScreen::canChooseSplashScreen()
{
#ifdef Q_OS_ANDROID
    KisAndroidDonations *donations = KisAndroidDonations::instance();
    return !donations || donations->isMaybeSupporter();
#else
    return false;
#endif
}

QVector<KisSplashScreen::Source> KisSplashScreen::getSources()
{
#ifdef Q_OS_ANDROID
    // The Android store's native splash has its own lifecycle and renderer.
    return {
        {QString(), i18nc("Splash screen option showing Kiki", "Mascot"),
         QStringLiteral(":/splash/hd.jpg"), i18nc("Splash artist name", "Tyson Tan"), true, true},
        {QStringLiteral("corpo1"), i18nc("Splash screen option without Kiki", "Plain"),
         QStringLiteral(":/splash/corpo1.jpg"), QString(), canChooseSplashScreen(), false},
    };
#else
    return {{QString(), QStringLiteral("KritaEX"), exLogo, QString(), true, true}};
#endif
}

void KisSplashScreen::repaint()
{
    QWidget::repaint();
    qApp->sendPostedEvents();
}

void KisSplashScreen::show()
{
    if (!parentWidget()) {
        winId(); // Position using the native window's monitor and Qt logical pixels.
        QWindow *handle = windowHandle();
        QScreen *screen = handle ? handle->screen() : nullptr;
        if (!screen) {
            screen = QApplication::primaryScreen();
            if (handle && screen) {
                handle->setScreen(screen);
            }
        }
        if (screen) {
            move(screen->availableGeometry().center() - rect().center());
        }
    }
    m_animationClock.start();
    m_animationTick.start();
    QWidget::show();
}

void KisSplashScreen::finishAndDelete()
{
    if (m_finishing) {
        return;
    }
    m_introAtExit = introProgress(m_animationClock);
    m_finishing = true;
    m_animationTick.stop();
    if (!isVisible()) {
        deleteLater();
        return;
    }
    // Never wait for the animation: the ready main window stays responsive
    // and receives input while the splash disappears.
    auto *out = new QVariantAnimation(this);
    out->setDuration(105);
    out->setStartValue(qreal(0));
    out->setEndValue(qreal(1));
    out->setEasingCurve(QEasingCurve::OutCubic);
    connect(out, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        m_exitProgress = value.toReal();
        update();
    });
    connect(out, &QVariantAnimation::finished, this, [this] {
        hide();
        deleteLater();
    });
    out->start();
}
