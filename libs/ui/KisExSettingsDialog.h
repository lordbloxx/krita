// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef KISEXSETTINGSDIALOG_H
#define KISEXSETTINGSDIALOG_H

#include <functional>
class QWidget;
class QAction;

// A compact front door to real engine preferences. Advanced preferences remain
// available for every specialist setting that does not belong in the main UI.
void showKisExSettings(QWidget *parent, QAction *advanced, QAction *shortcuts,
                       QAction *about, const std::function<void()> &applied);

#endif
