/*
 *  SPDX-FileCopyrightText: 2014 Boudewijn Rempt <boud@valdyas.org>
 *  SPDX-FileCopyrightText: 2021 Alvin Wong <alvin@alvinhc.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KIS_SPLASH_SCREEN_H
#define KIS_SPLASH_SCREEN_H

#include <QWidget>
#include <QTimer>
#include <QVector>
#include <QElapsedTimer>
#include <QPixmap>


#include "kritaui_export.h"

class KRITAUI_EXPORT KisSplashScreen : public QWidget
{
    Q_OBJECT
public:
    struct Source {
        QString key;
        QString title;
        QString resourcePath;
        QString artistName;
        bool isAvailable;
        bool isDefault;

        QString description() const;
        QString artistCredit() const;
    };

    explicit KisSplashScreen(int height, QWidget *parent = 0,
        Qt::WindowFlags f = Qt::WindowFlags(Qt::SplashScreen | Qt::FramelessWindowHint));

    void repaint();

    void show();

    void finishAndDelete();

    static Source getCurrentSource();
    static Source getAvailableSource(const QString &key);
    static bool canChooseSplashScreen();
    static QVector<Source> getSources();

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QTimer m_animationTick;
    QElapsedTimer m_animationClock;
    QPixmap m_logo;
    bool m_finishing {false};
    qreal m_exitProgress {0};
    qreal m_introAtExit {1};
};

#endif // KIS_SPLASH_SCREEN_H
