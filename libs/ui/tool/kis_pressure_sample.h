/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

#include <QtGlobal>
#include <cmath>

inline qreal updateKisPressureSample(qreal input, qreal &lastValid)
{
    if (std::isfinite(input)) {
        lastValid = qBound<qreal>(0.0, input, 1.0);
    }
    return lastValid;
}
