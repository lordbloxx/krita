// SPDX-License-Identifier: LGPL-2.0-or-later
#include "kis_ex_brush_strip.h"

#include <QAction>
#include <QApplication>
#include <QEvent>
#include <QComboBox>
#include <QColorDialog>
#include <QIcon>
#include <QPixmap>
#include <QHBoxLayout>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QPainter>
#include <QScrollBar>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QStyleOptionViewItem>
#include <QStyledItemDelegate>
#include <QTabBar>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QtMath>
#include <klocalizedstring.h>

#include <KoCanvasController.h>
#include <KoCanvasResourceProvider.h>
#include <KoToolBase.h>
#include <KoToolManager.h>
#include <KisResourceThumbnailCache.h>
#include <KisResourceTypes.h>
#include <KisTagFilterResourceProxyModel.h>
#include <KisTagModel.h>
#include <KisViewManager.h>
#include <brushengine/kis_paintop_preset.h>
#include <kis_canvas_resource_provider.h>
#include <kis_config.h>
#include <kis_image_config.h>
#include <kis_paintop_box.h>
#include <kis_slider_spin_box.h>
#include <tool/kis_smoothing_options.h>

namespace {

class PresetCard final : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override
    {
        return QSize(190, 48);
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const bool selected = option.state & QStyle::State_Selected;
        const bool hovered = option.state & QStyle::State_MouseOver;
        const bool focused = option.state & QStyle::State_HasFocus;
        const auto &palette = option.palette;
        const QRect frame = option.rect.adjusted(2, 2, -2, -2);
        if (frame.width() <= 0 || frame.height() <= 0) return;

        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setClipRect(option.rect);
        painter->setBrush(palette.brush(selected ? QPalette::Highlight : QPalette::Button));
        painter->setPen(palette.color((hovered || focused) && !selected ? QPalette::Highlight : QPalette::Mid));
        painter->drawRoundedRect(frame, 7, 7);

        const int textHeight = option.fontMetrics.height();
        const QRect imageArea(frame.left() + 6, frame.top() + 3, 60, frame.height() - 6);
        if (imageArea.width() > 0 && imageArea.height() > 0) {
            const qreal scale = painter->device()->devicePixelRatioF();
            const QSize target = imageArea.size() * scale;
            const QImage preview = KisResourceThumbnailCache::instance()->getImage(
                index, target, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            if (!preview.isNull()) {
                QSize fitted = preview.size();
                fitted.scale(imageArea.size(), Qt::KeepAspectRatio);
                QRect dest(QPoint(0, 0), fitted);
                dest.moveCenter(imageArea.center());
                painter->drawImage(dest, preview);
            }
        }

        const QRect label(frame.left() + 74, frame.center().y() - textHeight / 2, qMax(0, frame.width() - 80), textHeight);
        const QString name = option.fontMetrics.elidedText(index.data().toString(), Qt::ElideRight, label.width());
        painter->setFont(option.font);
        painter->setPen(palette.color(selected ? QPalette::HighlightedText : QPalette::ButtonText));
        painter->drawText(label, Qt::AlignVCenter | Qt::AlignLeft, name);
        painter->restore();
    }
};

} // namespace

KisExBrushStrip::KisExBrushStrip(QWidget *parent)
    : QDockWidget(i18nc("@title:window", "Brushes"), parent)
{
    setAllowedAreas(Qt::RightDockWidgetArea | Qt::LeftDockWidgetArea);
    setEnabled(false);
}

void KisExBrushStrip::showEvent(QShowEvent *event)
{
    if (!m_view) buildStrip();
    QDockWidget::showEvent(event);
}

QWidget *KisExBrushStrip::buildBrushControls(QWidget *parent)
{
    auto *bar = new QWidget(parent);
    bar->setObjectName(QStringLiteral("KritaExBrushControls"));
    auto *layout = new QVBoxLayout(bar);
    layout->setContentsMargins(0, 1, 0, 1);
    layout->setSpacing(3);

    m_color = new QToolButton(bar);
    m_color->setObjectName(QStringLiteral("KritaExForegroundColor"));
    m_color->setText(i18n("Color"));
    m_color->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_color->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_color->setToolTip(i18n("Choose the current drawing color"));
    m_color->setIconSize(QSize(30, 18));
    layout->addWidget(m_color);
    connect(m_color, &QToolButton::clicked, this, [this] {
        auto *resources = brushResources();
        if (!resources) return;
        const QColor selected = QColorDialog::getColor(resources->fgColor().toQColor(), this, i18n("Drawing color"), QColorDialog::DontUseNativeDialog);
        if (selected.isValid()) {
            // Keep the current color space rather than forcing the document to sRGB.
            if (auto *current = brushResources()) {
                KoColor color = current->fgColor();
                color.fromQColor(selected);
                current->setFGColor(color);
                syncBrushControls();
            }
        }
    });

    m_size = new KisDoubleSliderSpinBox(bar);
    m_size->setObjectName(QStringLiteral("KritaExBrushSize"));
    m_size->setAccessibleName(i18n("Brush size"));
    m_size->setPrefix(i18nc("@label brush size", "Size: "));
    m_size->setSuffix(i18n(" px"));
    m_size->setRange(0.01, KisImageConfig(true).maxBrushSize(), 2);
    m_size->setExponentRatio(3.0);
    m_size->setSingleStep(1.0);
    m_size->setBlockUpdateSignalOnDrag(false);
    m_size->setFocusPolicy(Qt::StrongFocus);
    m_size->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    layout->addWidget(m_size, 1);
    connect(m_size, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double size) {
        auto *resources = brushResources();
        if (resources && resources->currentPreset()) {
            resources->setSize(size);
        }
    });

    m_opacity = new KisDoubleSliderSpinBox(bar);
    m_opacity->setObjectName(QStringLiteral("KritaExBrushOpacity"));
    m_opacity->setAccessibleName(i18n("Brush opacity"));
    m_opacity->setPrefix(i18nc("@label brush opacity", "Opacity: "));
    m_opacity->setSuffix(i18nc("@label percent unit", "%"));
    m_opacity->setRange(0.0, 100.0, 1);
    m_opacity->setSingleStep(5.0);
    m_opacity->setBlockUpdateSignalOnDrag(false);
    m_opacity->setFocusPolicy(Qt::StrongFocus);
    m_opacity->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    layout->addWidget(m_opacity, 1);
    connect(m_opacity, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double opacity) {
        auto *resources = brushResources();
        if (resources && resources->currentPreset()) {
            resources->setOpacity(opacity / 100.0);
        }
    });

    m_corrector = new QToolButton(bar);
    m_corrector->setObjectName(QStringLiteral("KritaExCorrector"));
    m_corrector->setText(i18nc("@option:check Brush smoothing", "CORRETOR"));
    m_corrector->setToolTip(i18n("Toggle weighted smoothing for the freehand brush."));
    m_corrector->setToolButtonStyle(Qt::ToolButtonTextOnly);
    m_corrector->setCheckable(true);
    m_corrector->setFocusPolicy(Qt::StrongFocus);
    auto *buttons = new QHBoxLayout;
    buttons->setSpacing(4);
    buttons->addWidget(m_corrector, 1);

    m_brushSettingsToggle = new QToolButton(bar);
    m_brushSettingsToggle->setObjectName(QStringLiteral("KritaExBrushSettingsToggle"));
    m_brushSettingsToggle->setText(i18n("More"));
    m_brushSettingsToggle->setToolTip(i18n("Show flow and brush engine settings."));
    m_brushSettingsToggle->setCheckable(true);
    m_brushSettingsToggle->setFocusPolicy(Qt::StrongFocus);
    buttons->addWidget(m_brushSettingsToggle);
    layout->addLayout(buttons);
    m_correctorStrength = new KisDoubleSliderSpinBox(bar);
    m_correctorStrength->setObjectName(QStringLiteral("KritaExCorrectorStrength"));
    m_correctorStrength->setAccessibleName(i18n("Corrector strength"));
    m_correctorStrength->setPrefix(i18n("Strength: "));
    m_correctorStrength->setRange(3.0, 1000.0, 0);
    m_correctorStrength->setExponentRatio(3.0);
    m_correctorStrength->setSingleStep(1.0);
    m_correctorStrength->setBlockUpdateSignalOnDrag(false);
    m_correctorStrength->setEnabled(false);
    layout->addWidget(m_correctorStrength);
    connect(m_correctorStrength, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double value) {
        if (!m_correctorTool) return;
        // Both distances use the existing weighted smoothing implementation.
        // A single strength value avoids exposing speed-dependent internals.
        m_correctorTool->setProperty("smoothnessQualityWeightedMin", qRound(value));
        m_correctorTool->setProperty("smoothnessQualityWeightedMax", qRound(value));
    });

    connect(m_corrector, &QToolButton::clicked, this, [this](bool checked) {
        bindCorrectorToActiveTool();
        if (m_correctorTool) {
            // KisToolBrush's existing Q_PROPERTY writer updates the same options and Tool Options checkbox.
            m_correctorTool->setProperty("smoothingType",
                                        int(checked ? KisSmoothingOptions::WEIGHTED_SMOOTHING
                                                    : KisSmoothingOptions::NO_SMOOTHING));
        }
        syncCorrector();
    });
    return bar;
}

QWidget *KisExBrushStrip::buildBrushSettings(QWidget *parent)
{
    auto *panel = new QWidget(parent);
    auto *layout = new QVBoxLayout(panel);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(3);
    m_flow = new KisDoubleSliderSpinBox(panel);
    m_flow->setObjectName(QStringLiteral("KritaExBrushFlow"));
    m_flow->setAccessibleName(i18n("Brush flow"));
    m_flow->setPrefix(i18nc("@label brush flow", "Flow: "));
    m_flow->setSuffix(i18nc("@label percent unit", "%"));
    m_flow->setRange(0.0, 100.0, 1);
    m_flow->setSingleStep(5.0);
    layout->addWidget(m_flow);
    connect(m_flow, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double value) {
        auto *resources = brushResources();
        if (resources && resources->currentPreset()) resources->setFlow(value / 100.0);
    });
    auto *advanced = new QToolButton(panel);
    advanced->setObjectName(QStringLiteral("KritaExBrushEngineSettings"));
    advanced->setText(i18n("Edit Brush…"));
    layout->addWidget(advanced);
    connect(advanced, &QToolButton::clicked, this, [this] {
        auto *view = m_canvas ? m_canvas->viewManager() : nullptr;
        auto *box = view ? view->paintOpBox() : nullptr;
        if (box && brushResources()) box->togglePresetEditor();
    });
    panel->hide();
    connect(m_brushSettingsToggle, &QToolButton::toggled, panel, &QWidget::setVisible);
    return panel;
}

KisCanvasResourceProvider *KisExBrushStrip::brushResources() const
{
    const auto *canvas = m_canvas.data();
    auto *viewManager = canvas ? canvas->viewManager() : nullptr;
    auto *resources = viewManager && viewManager->canvasBase() == canvas ? viewManager->canvasResourceProvider() : nullptr;
    return resources && resources->resourceManager() == canvas->resourceManager() ? resources : nullptr;
}

void KisExBrushStrip::syncBrushControls()
{
    if (!m_size || !m_opacity || !m_flow) return;
    auto *resources = brushResources();
    if (m_color) {
        m_color->setEnabled(resources != nullptr);
        if (resources) {
            QPixmap swatch(30, 18);
            swatch.fill(resources->fgColor().toQColor());
            m_color->setIcon(QIcon(swatch));
        }
    }
    const bool hasPreset = resources && resources->currentPreset();
    m_size->setEnabled(hasPreset);
    m_opacity->setEnabled(hasPreset);
    m_flow->setEnabled(hasPreset);
    if (!hasPreset) return;

    // Edits from shortcuts, the ordinary toolbar or a new preset must not feed back into the provider.
    const QSignalBlocker sizeBlock(m_size);
    const QSignalBlocker opacityBlock(m_opacity);
    const QSignalBlocker flowBlock(m_flow);
    const qreal size = resources->size();
    const qreal opacity = resources->opacity();
    if (qIsFinite(size)) m_size->setValue(size);
    if (qIsFinite(opacity)) m_opacity->setValue(opacity * 100.0);
    const qreal flow = resources->flow();
    if (qIsFinite(flow)) m_flow->setValue(flow * 100.0);
}

void KisExBrushStrip::bindCorrectorToActiveTool()
{
    if (!m_corrector) return;

    auto *viewManager = m_canvas ? m_canvas->viewManager() : nullptr;
    auto *tools = viewManager ? viewManager->toolManager() : nullptr;
    static const QString brushId = QStringLiteral("KritaShape/KisToolBrush");

    KoToolBase *brush = nullptr;
    // KoToolManager::toolById uses its current CanvasData internally; only ask for the active canvas.
    if (tools && m_canvas->canvasController() && tools->activeCanvasController() == m_canvas->canvasController()
        && tools->activeToolId() == brushId) {
        brush = tools->toolById(m_canvas, brushId);
        if (brush && brush->metaObject()->indexOfProperty("smoothingType") < 0) brush = nullptr;
    }

    if (brush != m_correctorTool.data()) {
        disconnect(m_correctorConnection);
        disconnect(m_correctorQualityConnection);
        m_correctorTool = brush;
        if (brush) {
            // Tool implementation lives in a different plugin; use its published Qt property and notify signal.
            m_correctorConnection = connect(brush, SIGNAL(smoothingTypeChanged()), this, SLOT(syncCorrector()));
            m_correctorQualityConnection = connect(brush, SIGNAL(smoothnessQualityChanged()), this, SLOT(syncCorrector()));
        }
    }
    syncCorrector();
}

void KisExBrushStrip::syncCorrector()
{
    if (!m_corrector) return;
    const QSignalBlocker blocker(m_corrector);
    m_corrector->setEnabled(bool(m_correctorTool));
    m_corrector->setChecked(m_correctorTool &&
                            m_correctorTool->property("smoothingType").toInt() == KisSmoothingOptions::WEIGHTED_SMOOTHING);
    if (m_correctorStrength) {
        const QSignalBlocker strengthBlock(m_correctorStrength);
        m_correctorStrength->setEnabled(m_corrector->isChecked());
        if (m_correctorTool) {
            m_correctorStrength->setValue(m_correctorTool->property("smoothnessQualityWeightedMax").toInt());
        }
    }
}

void KisExBrushStrip::buildStrip()
{
    auto *container = new QWidget(this);
    container->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    auto *layout = new QVBoxLayout(container);
    layout->setContentsMargins(6, 3, 6, 3);
    layout->setSpacing(3);
    layout->addWidget(buildBrushControls(container));
    m_brushSettings = buildBrushSettings(container);
    layout->addWidget(m_brushSettings);

    m_presets = new KisTagFilterResourceProxyModel(ResourceType::PaintOpPresets, container);
    m_presets->setFilterInCurrentTag(true);
    m_tags = new KisTagModel(ResourceType::PaintOpPresets, container);
    auto *categories = new QComboBox(container);
    categories->setObjectName(QStringLiteral("KritaExBrushCategories"));
    categories->setAccessibleName(i18n("Brush categories"));
    categories->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    categories->setMinimumContentsLength(9);
    layout->addWidget(categories);
    auto *search = new QLineEdit(container);
    search->setObjectName(QStringLiteral("KritaExBrushSearch"));
    search->setPlaceholderText(i18n("Search brushes"));
    search->setAccessibleName(i18n("Search brushes"));
    search->setClearButtonEnabled(true);
    layout->addWidget(search);

    m_empty = new QLabel(i18n("No brushes match this filter."), container);
    m_empty->setWordWrap(true);
    m_empty->setAlignment(Qt::AlignCenter);
    layout->addWidget(m_empty);

    m_view = new QListView(container);
    m_view->setObjectName(QStringLiteral("KritaExBrushCards"));
    m_view->setAccessibleName(i18n("Brush presets"));
    m_view->setModel(m_presets);
    m_view->setModelColumn(KisAbstractResourceModel::Name);
    m_view->setItemDelegate(new PresetCard(m_view));
    m_view->setViewMode(QListView::ListMode);
    m_view->setMovement(QListView::Static);
    m_view->setUniformItemSizes(true);
    m_view->setMouseTracking(true);
    m_view->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_view->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_view->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_view->setMinimumSize(120, 52);
    m_view->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    layout->addWidget(m_view, 1);

    const auto filter = [this, categories] {
        const auto url = categories->currentData().toString();
        m_presets->setTagFilter(url.isEmpty() ? KisTagSP() : m_tags->tagForUrl(url));
        m_view->scrollToTop();
    };
    const auto refreshTags = [this, categories, filter] {
        const QString previous = categories->currentData().toString();
        {
            const QSignalBlocker blocker(categories);
            categories->clear();
            categories->addItem(i18n("All Brushes"), QString());
            for (int row = 0; row < m_tags->rowCount(); ++row) {
                const auto tag = m_tags->tagForIndex(m_tags->index(row, 0));
                if (!tag || !tag->valid() || !tag->active() || tag->id() < 0) continue;
                categories->addItem(tag->name(), tag->url());
            }
            categories->setCurrentIndex(qMax(0, categories->findData(previous)));
        }
        filter();
    };
    connect(categories, qOverload<int>(&QComboBox::currentIndexChanged), this, filter);
    connect(m_tags, &QAbstractItemModel::modelReset, this, refreshTags);
    connect(m_tags, &QAbstractItemModel::rowsInserted, this, refreshTags);
    connect(m_tags, &QAbstractItemModel::rowsRemoved, this, refreshTags);
    connect(m_tags, &QAbstractItemModel::dataChanged, this, refreshTags);
    refreshTags();

    connect(search, &QLineEdit::textChanged, m_presets, &KisTagFilterResourceProxyModel::setSearchText);
    const auto updateRows = [this] {
        m_empty->setVisible(!m_presets->rowCount());
        syncPreset();
    };
    connect(m_presets, &KisTagFilterResourceProxyModel::afterFilterChanged, this, updateRows);
    connect(m_presets, &QAbstractItemModel::rowsInserted, this, updateRows);
    connect(m_presets, &QAbstractItemModel::rowsRemoved, this, updateRows);
    connect(m_presets, &QAbstractItemModel::modelReset, this, updateRows);
    connect(m_view, &QListView::clicked, this, &KisExBrushStrip::selectPreset);
    connect(m_view, &QListView::activated, this, &KisExBrushStrip::selectPreset);
    setWidget(container);
    updateRows();
    syncBrushControls();
    bindCorrectorToActiveTool();
}

void KisExBrushStrip::setCanvas(KoCanvasBase *canvas)
{
    disconnect(m_presetConnection);
    disconnect(m_toolConnection);
    auto *nextCanvas = dynamic_cast<KisCanvas2 *>(canvas);
    m_canvas = nextCanvas;
    auto *manager = m_canvas ? m_canvas->resourceManager() : nullptr;
    setEnabled(manager != nullptr);
    if (manager) {
        m_presetConnection = connect(manager, &KoCanvasResourceProvider::canvasResourceChanged, this,
                                     [this](int key, const QVariant &) {
            if (key == KoCanvasResource::CurrentPaintOpPreset) {
                syncPreset();
            }
            if (key == KoCanvasResource::CurrentPaintOpPreset || key == KoCanvasResource::Size
                || key == KoCanvasResource::Opacity || key == KoCanvasResource::Flow || key == KoCanvasResource::ForegroundColor) {
                syncBrushControls();
            }
        });
    }
    auto *viewManager = m_canvas ? m_canvas->viewManager() : nullptr;
    if (viewManager && viewManager->toolManager()) {
        m_toolConnection = connect(viewManager->toolManager(), &KoToolManager::changedTool, this,
                                   &KisExBrushStrip::bindCorrectorToActiveTool);
    }
    syncPreset();
    syncBrushControls();
    bindCorrectorToActiveTool();
}

void KisExBrushStrip::unsetCanvas()
{
    setCanvas(nullptr);
}

void KisExBrushStrip::syncPreset()
{
    if (!m_view) return;
    const auto *manager = m_canvas ? m_canvas->resourceManager() : nullptr;
    const auto preset = manager ? manager->resource(KoCanvasResource::CurrentPaintOpPreset).value<KisPaintOpPresetSP>()
                                : KisPaintOpPresetSP();
    const QModelIndex idx = preset ? m_presets->indexForResource(preset) : QModelIndex();
    if (idx.isValid()) {
        m_view->selectionModel()->setCurrentIndex(idx.siblingAtColumn(KisAbstractResourceModel::Name), QItemSelectionModel::ClearAndSelect);
    } else {
        m_view->selectionModel()->clear();
    }
}

void KisExBrushStrip::selectPreset(const QModelIndex &index)
{
    auto *manager = m_canvas ? m_canvas->resourceManager() : nullptr;
    auto *viewManager = m_canvas ? m_canvas->viewManager() : nullptr;
    if (!manager || !viewManager || !viewManager->paintOpBox() || !index.isValid()) return;
    const auto preset = m_presets->resourceForIndex(index);
    const auto active = manager->resource(KoCanvasResource::CurrentPaintOpPreset).value<KisPaintOpPresetSP>();
    if (preset && preset != active) viewManager->paintOpBox()->resourceSelected(preset);
}
