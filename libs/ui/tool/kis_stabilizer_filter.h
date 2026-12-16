/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

#include <QQueue>
#include <cmath>
#include "kis_paint_information.h"

inline void applyKisStabilizerFilter(KisPaintInformation &result,
                                    const QQueue<KisPaintInformation> &queue,
                                    qreal zoom, bool stabilizeSensors)
{
    const QPointF incomingPosition = result.pos();
    const qsizetype count = queue.size();
    if (count > 1) {
        // The incoming sample replaces the oldest queued sample.
        QPointF weightedPosition = incomingPosition * qreal(count);
        qreal totalWeight = qreal(count);
        for (qsizetype i = 1; i < count; ++i) {
            const qreal weight = qreal(i);
            weightedPosition += queue.at(i).pos() * weight;
            totalWeight += weight;
        }

        // Following quick deliberate movement more closely reduces drag,
        // while the full sample window still filters slow hand tremor.
        const QPointF travel = incomingPosition - queue.at(1).pos();
        const qreal screenTravel = (std::isfinite(zoom) && zoom > 0.0) ? std::hypot(travel.x(), travel.y())
                * zoom / qreal(count - 1) : 0.0;
        const qreal follow = std::isnan(screenTravel) ? 0.0 : qBound<qreal>(0.0, (screenTravel - 0.75) / 5.25, 1.0) * 0.55;

        if (stabilizeSensors) {
            // Keep at most two previous sensor samples. Using the full position
            // window flattens fast pressure ramps and delays stroke tapers.
            qreal sensorWeight = 4.0;
            for (qsizetype i = qMax<qsizetype>(1, count - 2); i < count; ++i) {
                const qreal weight = i == count - 1 ? 2.0 : 1.0;
                result.mixOtherWithoutTime(sensorWeight / (sensorWeight + weight), queue.at(i));
                sensorWeight += weight;
            }
        }
        result.setPos((weightedPosition / totalWeight) * (1.0 - follow) + incomingPosition * follow);
    }
}
