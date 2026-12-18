// SPDX-License-Identifier: LGPL-2.0-or-later
#pragma once

#include <QDockWidget>
#include <QPointer>
#include <KoCanvasObserverBase.h>
#include <kis_canvas2.h>

class QLabel;
class KisScratchPad;
class QListView;
class QModelIndex;
class QToolButton;
class KisCanvasResourceProvider;
class KisDoubleSliderSpinBox;
class KoToolBase;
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

private Q_SLOTS:
    void syncCorrector();

private:
    void buildStrip();
    QWidget *buildBrushControls(QWidget *parent);
    KisCanvasResourceProvider *brushResources() const;
    QWidget *buildBrushSettings(QWidget *parent);
    void updateBrushPreview();
    void syncBrushControls();
    void bindCorrectorToActiveTool();
    void syncPreset();
    void selectPreset(const QModelIndex &index);

    QPointer<KisCanvas2> m_canvas;
    QMetaObject::Connection m_presetConnection;
    QMetaObject::Connection m_toolConnection;
    QMetaObject::Connection m_correctorConnection;
    QMetaObject::Connection m_correctorDistanceConnection;
    QPointer<KoToolBase> m_correctorTool;
    KisDoubleSliderSpinBox *m_size = nullptr;
    KisDoubleSliderSpinBox *m_opacity = nullptr;
    KisDoubleSliderSpinBox *m_flow = nullptr;
    QToolButton *m_brushSettingsToggle = nullptr;
    QWidget *m_brushSettings = nullptr;
    QWidget *m_previewHost = nullptr;
    QToolButton *m_clearPreview = nullptr;
    KisScratchPad *m_brushPreview = nullptr;
    QToolButton *m_corrector = nullptr;
    KisDoubleSliderSpinBox *m_correctorDistance = nullptr;
    QListView *m_view = nullptr;
    QLabel *m_empty = nullptr;
    KisTagFilterResourceProxyModel *m_presets = nullptr;
    KisTagModel *m_tags = nullptr;
};
