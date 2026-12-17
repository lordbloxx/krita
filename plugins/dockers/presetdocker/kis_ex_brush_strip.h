// SPDX-License-Identifier: LGPL-2.0-or-later
#pragma once

#include <QDockWidget>
#include <QPointer>
#include <KoCanvasObserverBase.h>
#include <kis_canvas2.h>

class QLabel;
class QListView;
class QModelIndex;
class KisTagFilterResourceProxyModel;
class KisTagModel;

class KisExBrushStrip final : public QDockWidget, public KoCanvasObserverBase
{
    Q_OBJECT
public:
    explicit KisExBrushStrip(QWidget *parent = nullptr);
    QString observerName() override { return QStringLiteral("KritaExBrushStrip"); }
    void setCanvas(KoCanvasBase *canvas) override;
    void unsetCanvas() override;

protected:
    void showEvent(QShowEvent *event) override;

private:
    void buildStrip();
    void syncPreset();
    void selectPreset(const QModelIndex &index);

    QPointer<KisCanvas2> m_canvas;
    QMetaObject::Connection m_presetConnection;
    QListView *m_view = nullptr;
    QLabel *m_empty = nullptr;
    KisTagFilterResourceProxyModel *m_presets = nullptr;
    KisTagModel *m_tags = nullptr;
};
