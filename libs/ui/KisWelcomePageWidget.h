/* This file is part of the KDE project
 * SPDX-FileCopyrightText: 2018 Scott Petrovic <scottpetrovic@gmail.com>
 *
 * SPDX-License-Identifier: LGPL-2.0-or-later
 */

#ifndef KISWELCOMEPAGEWIDGET_H
#define KISWELCOMEPAGEWIDGET_H

#include "kritaui_export.h"
#include <QColor>
#include <QFrame>
#include <QWidget>

class QLabel;
class QListView;
class QModelIndex;
class QToolButton;
class QLineEdit;
class QSpinBox;
class QButtonGroup;
class QBoxLayout;
class QResizeEvent;
class KisMainWindow;

class KRITAUI_EXPORT KisWelcomePageWidget : public QWidget
{
    Q_OBJECT
public:
    explicit KisWelcomePageWidget(QWidget *parent);
    void setMainWindow(KisMainWindow *mainWindow);
    QFrame *dropFrameBorder {nullptr};

public Q_SLOTS:
    void showDropAreaIndicator(bool show);
    void slotUpdateThemeColors();

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void changeEvent(QEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    void dragMoveEvent(QDragMoveEvent *event) override;
    void dragLeaveEvent(QDragLeaveEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void openRecentDocument(const QModelIndex &index);
    void updateRecentFiles();
    void showRecentContextMenu(const QPoint &pos);
    void showPasteDialog();
    void createProject();
    void updateBackgroundSwatch();

    KisMainWindow *m_mainWindow {nullptr};
    QToolButton *m_newFile {nullptr};
    QToolButton *m_openFile {nullptr};
    QToolButton *m_animationMode {nullptr};
    QToolButton *m_backgroundButton {nullptr};
    QLineEdit *m_projectName {nullptr};
    QSpinBox *m_projectWidth {nullptr};
    QSpinBox *m_projectHeight {nullptr};
    QSpinBox *m_projectDpi {nullptr};
    QSpinBox *m_projectFps {nullptr};
    QSpinBox *m_projectFrames {nullptr};
    QColor m_backgroundColor {Qt::white};
    QFrame *m_recentPanel {nullptr};
    QListView *m_recentFiles {nullptr};
    QLabel *m_emptyState {nullptr};
    bool m_dropActive {false};
    bool m_updatingTheme {false};
    bool m_fixedStyleApplied {false};
    QBoxLayout *m_configurationLayout {nullptr};
};

#endif
