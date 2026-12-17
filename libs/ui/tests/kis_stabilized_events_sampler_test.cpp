/*
 *  SPDX-FileCopyrightText: 2016 Dmitry Kazakov <dimula73@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "kis_stabilized_events_sampler_test.h"

#include "kis_stabilized_events_sampler.h"
#include "kis_paint_information.h"
#include "../tool/kis_stabilizer_filter.h"
#include "../tool/kis_pressure_sample.h"
#include <limits>

void KisStabilizedEventsSamplerTest::test()
{
    KisStabilizedEventsSampler sampler(20);

    KisPaintInformation pi1(QPoint(10,10));
    KisPaintInformation pi2(QPoint(20,20));

    sampler.addEvent(pi1);

    QTest::qSleep(50);

    sampler.addEvent(pi2);

    QTest::qSleep(70);

    KisStabilizedEventsSampler::iterator it;
    KisStabilizedEventsSampler::iterator end;
    std::tie(it, end) = sampler.range();


    int numTotal = 0;
    int num1 = 0;
    int num2 = 0;

    for (; it != end; ++it) {
        numTotal++;
        if (it->pos().x() == 10) {
            num1++;
        } else if (it->pos().x() == 20) {
            num2++;
        }

        qDebug() << ppVar(it->pos());
    }

    QVERIFY(numTotal >= 6);
    QVERIFY(num1 >= 3);
    QVERIFY(num2 >= 3);
}

void KisStabilizedEventsSamplerTest::testAdaptiveFilter()
{
    QQueue<KisPaintInformation> history;
    history.enqueue(KisPaintInformation(QPointF(999, 0), 1.0));
    history.enqueue(KisPaintInformation(QPointF(10, 0), 0.0));
    history.enqueue(KisPaintInformation(QPointF(20, 0), 0.0));
    history.enqueue(KisPaintInformation(QPointF(30, 0), 0.0));

    const KisPaintInformation incoming(QPointF(40, 0), 1.0);
    KisPaintInformation fast(incoming);
    applyKisStabilizerFilter(fast, history, 1.0, false);
    QCOMPARE(fast.pressure(), qreal(1.0));
    QVERIFY(fast.pos().x() > 30.0 && fast.pos().x() <= 40.0);

    KisPaintInformation slow(incoming);
    applyKisStabilizerFilter(slow, history, 0.01, true);
    QCOMPARE(slow.pos(), QPointF(30, 0));
    QVERIFY(qAbs(slow.pressure() - qreal(4.0 / 7.0)) < 1e-6);

    for (const qreal zoom : {std::numeric_limits<qreal>::quiet_NaN(),
                             std::numeric_limits<qreal>::infinity()}) {
        KisPaintInformation invalid(incoming);
        applyKisStabilizerFilter(invalid, history, zoom, false);
        QCOMPARE(invalid.pos(), slow.pos());
    }

    KisPaintInformation degenerate(incoming);
    applyKisStabilizerFilter(degenerate, {}, 1.0, true);
    QCOMPARE(degenerate.pos(), incoming.pos());
    QCOMPARE(degenerate.pressure(), incoming.pressure());
}

void KisStabilizedEventsSamplerTest::testInvalidPressureSamples()
{
    qreal last = 0.0;
    QCOMPARE(updateKisPressureSample(std::numeric_limits<qreal>::quiet_NaN(), last), qreal(0));
    QCOMPARE(updateKisPressureSample(0.125, last), qreal(0.125));
    QCOMPARE(updateKisPressureSample(std::numeric_limits<qreal>::infinity(), last), qreal(0.125));
    QCOMPARE(updateKisPressureSample(0.75, last), qreal(0.75));
    QCOMPARE(updateKisPressureSample(-0.1, last), qreal(0));
    QCOMPARE(updateKisPressureSample(1.1, last), qreal(1));
    QCOMPARE(updateKisPressureSample(0.0, last), qreal(0));
}

SIMPLE_TEST_MAIN(KisStabilizedEventsSamplerTest)
