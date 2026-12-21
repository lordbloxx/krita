// SPDX-License-Identifier: LGPL-2.0-or-later
#include "kis_ex_brush_strip.h"

#include <QAction>
#include <QApplication>
#include <QEvent>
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
#include <kis_scratch_pad.h>
#include <kis_slider_spin_box.h>
#include <tool/kis_smoothing_options.h>

namespace {

class BrushCategoryTabs final : public QTabBar
{
public:
    explicit BrushCategoryTabs(QWidget *parent)
        : QTabBar(parent)
    {
        setObjectName(QStringLiteral("KritaExBrushTabs"));
        refreshTheme();
    }

protected:
    void changeEvent(QEvent *event) override
    {
        QTabBar::changeEvent(event);
        if (event->type() == QEvent::PaletteChange || event->type() == QEvent::ApplicationPaletteChange) {
            refreshTheme();
        }
    }

private:
    void refreshTheme()
    {
        // QSS subcontrols otherwise cache palette() brushes from their first
        // polish. A new stylesheet invalidates that cache on preview/Apply.
        const auto colors = qApp->palette();
        const QColor ink = colors.color(QPalette::WindowText);
        const QColor surface = colors.color(QPalette::Base);
        const QColor edge = colors.color(QPalette::Mid);
        const QColor activeInk = colors.color(QPalette::HighlightedText);
        const QColor active = colors.color(QPalette::Highlight);
        const auto sheet = QStringLiteral(R"(
            QTabBar#KritaExBrushTabs::tab {
                color: %1; background-color: %2;
                border: 1px solid %3; border-radius: 7px;
                padding: 4px 8px; margin-right: 3px;
            }
            QTabBar#KritaExBrushTabs::tab:selected {
                color: %4; background-color: %5; border-color: %5;
            }
            QTabBar#KritaExBrushTabs::tab:disabled { color: %3; }
        )").arg(ink.name(), surface.name(), edge.name(), activeInk.name(), active.name());
        if (styleSheet() != sheet) setStyleSheet(sheet);
    }
};

class StripView final : public QListView
{
public:
    using QListView::QListView;

protected:
    void wheelEvent(QWheelEvent *event) override
    {
        const auto delta = event->pixelDelta();
        const auto angle = event->angleDelta();
        const int step = !delta.isNull()
            ? (delta.x() ? delta.x() : delta.y())
            : (angle.x() ? angle.x() : angle.y()) / 3;
        if (step != 0 && horizontalScrollBar()->maximum() > 0 && event->modifiers() == Qt::NoModifier) {
            horizontalScrollBar()->setValue(horizontalScrollBar()->value() - step);
            event->accept();
            return;
        }
        QListView::wheelEvent(event);
    }
};

class PresetCard final : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override
    {
        return QSize(108, 78);
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const bool selected = option.state & QStyle::State_Selected;
        const bool hovered = option.state & QStyle::State_MouseOver;
        const bool focused = option.state & QStyle::State_HasFocus;
        const auto &palette = option.palette;
        const QRect frame = option.rect.adjusted(4, 4, -4, -4);
        if (frame.width() <= 0 || frame.height() <= 0) return;

        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setClipRect(option.rect);
        painter->setBrush(palette.brush(selected ? QPalette::Highlight : QPalette::Button));
        painter->setPen(palette.color((hovered || focused) && !selected ? QPalette::Highlight : QPalette::Mid));
        painter->drawRoundedRect(frame, 7, 7);

        const int textHeight = option.fontMetrics.height();
        const QRect imageArea = frame.adjusted(7, 4, -7, -(textHeight + 8));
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

        const QRect label(frame.left() + 6, frame.bottom() - textHeight - 5, frame.width() - 12, textHeight);
        const QString name = option.fontMetrics.elidedText(index.data().toString(), Qt::ElideRight, label.width());
        painter->setFont(option.font);
        painter->setPen(palette.color(selected ? QPalette::HighlightedText : QPalette::ButtonText));
        painter->drawText(label, Qt::AlignCenter, name);
        painter->restore();
    }
};

} // namespace

KisExBrushStrip::KisExBrushStrip(QWidget *parent)
    : QDockWidget(i18nc("@title:window", "KritaEX Brushes"), parent)
{
    setAllowedAreas(Qt::BottomDockWidgetArea | Qt::TopDockWidgetArea);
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
    auto *layout = new QHBoxLayout(bar);
    layout->setContentsMargins(0, 2, 0, 1);
    layout->setSpacing(6);
    layout->addStretch();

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
    m_size->setMaximumWidth(180);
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
    m_opacity->setMaximumWidth(150);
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
    layout->addWidget(m_corrector);

    m_brushSettingsToggle = new QToolButton(bar);
    m_brushSettingsToggle->setObjectName(QStringLiteral("KritaExBrushSettingsToggle"));
    m_brushSettingsToggle->setText(i18n("Brush Settings"));
    m_brushSettingsToggle->setToolTip(i18n("Show flow, a test stroke area and advanced brush options."));
    m_brushSettingsToggle->setCheckable(true);
    m_brushSettingsToggle->setFocusPolicy(Qt::StrongFocus);
    layout->addWidget(m_brushSettingsToggle);
    layout->addStretch();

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
    panel->setObjectName(QStringLiteral("KritaExBrushSettings"));
    panel->setAttribute(Qt::WA_StyledBackground);
    panel->setStyleSheet(QStringLiteral(R"(
        QWidget#KritaExBrushSettings {
            background: palette(window);
            border: 1px solid palette(mid);
            border-radius: 9px;
        }
        QLabel#KritaExBrushSettingsPreset { font-weight: bold; }
        QToolButton#KritaExBrushEngineSettings {
            border: 1px solid palette(mid);
            border-radius: 6px;
            padding: 4px 7px;
        }
        QToolButton#KritaExBrushEngineSettings:hover { border-color: palette(highlight); }
    )"));
    auto *layout = new QHBoxLayout(panel);
    layout->setContentsMargins(11, 8, 11, 8);
    layout->setSpacing(14);

    auto *controls = new QVBoxLayout();
    controls->setSpacing(3);
    layout->addLayout(controls, 2);
    auto *preset = new QLabel(panel);
    preset->setObjectName(QStringLiteral("KritaExBrushSettingsPreset"));
    preset->setTextFormat(Qt::PlainText);
    preset->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    controls->addWidget(preset);

    const auto addAdjustment = [&](KisDoubleSliderSpinBox *compact, const QString &id,
                                   const QString &prefix, const QString &suffix, double low, double high,
                                   double step, int decimals) {
        auto *slider = new KisDoubleSliderSpinBox(panel);
        slider->setObjectName(id);
        slider->setAccessibleName(compact->accessibleName());
        slider->setPrefix(prefix);
        slider->setSuffix(suffix);
        slider->setRange(low, high, decimals);
        slider->setSingleStep(step);
        slider->setFocusPolicy(Qt::StrongFocus);
        slider->setBlockUpdateSignalOnDrag(false);
        controls->addWidget(slider);
        connect(slider, qOverload<double>(&QDoubleSpinBox::valueChanged), compact, &QDoubleSpinBox::setValue);
        return slider;
    };
    addAdjustment(m_size, QStringLiteral("KritaExBrushSettingsSize"), i18n("Size: "), i18n(" px"),
                  0.01, KisImageConfig(true).maxBrushSize(), 1.0, 2)->setExponentRatio(3.0);
    addAdjustment(m_opacity, QStringLiteral("KritaExBrushSettingsOpacity"), i18n("Opacity: "),
                  i18nc("@label percent unit", "%"), 0.0, 100.0, 5.0, 1);
    m_flow = new KisDoubleSliderSpinBox(panel);
    m_flow->setObjectName(QStringLiteral("KritaExBrushFlow"));
    m_flow->setAccessibleName(i18n("Brush flow"));
    m_flow->setPrefix(i18nc("@label brush flow", "Flow: "));
    m_flow->setSuffix(i18nc("@label percent unit", "%"));
    m_flow->setRange(0.0, 100.0, 1);
    m_flow->setSingleStep(5.0);
    controls->addWidget(m_flow);
    connect(m_flow, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double value) {
        auto *resources = brushResources();
        if (resources && resources->currentPreset()) {
            resources->setFlow(value / 100.0);
        }
    });
    auto *advanced = new QToolButton(panel);
    advanced->setObjectName(QStringLiteral("KritaExBrushEngineSettings"));
    advanced->setText(i18n("Engine Settings…"));
    advanced->setToolTip(i18n("Open the current brush engine's settings and supported pressure and texture options."));
    controls->addWidget(advanced, 0, Qt::AlignLeft);
    connect(advanced, &QToolButton::clicked, this, [this] {
        auto *view = m_canvas ? m_canvas->viewManager() : nullptr;
        auto *box = view ? view->paintOpBox() : nullptr;
        if (box && brushResources()) box->togglePresetEditor();
    });
    controls->addStretch();

    auto *preview = new QVBoxLayout();
    preview->setSpacing(4);
    layout->addLayout(preview, 3);
    m_previewHost = new QWidget(panel);
    auto *previewLayout = new QVBoxLayout(m_previewHost);
    previewLayout->setContentsMargins(0, 0, 0, 0);
    m_previewHost->hide();
    preview->addWidget(m_previewHost);
    m_clearPreview = new QToolButton(panel);
    m_clearPreview->setObjectName(QStringLiteral("KritaExBrushClearTestArea"));
    m_clearPreview->setText(i18n("Clear Test Area"));
    m_clearPreview->hide();
    preview->addWidget(m_clearPreview, 0, Qt::AlignRight);
    preview->addStretch();
    connect(m_clearPreview, &QToolButton::clicked, this, [this] {
        if (m_brushPreview) m_brushPreview->fillDefault();
    });
    panel->hide();
    connect(m_brushSettingsToggle, &QToolButton::toggled, this, [this](bool expanded) {
        m_brushSettings->setVisible(expanded);
        if (expanded) updateBrushPreview();
    });
    return panel;
}

void KisExBrushStrip::updateBrushPreview()
{
    if (!m_brushSettingsToggle || !m_brushSettingsToggle->isChecked()) return;
    auto *resources = brushResources();
    auto *view = m_canvas ? m_canvas->viewManager() : nullptr;
    auto *box = view ? view->paintOpBox() : nullptr;
    const bool supported = resources && resources->currentPreset() && box && box->supportsCompactBrushPreview();
    if (supported && !m_brushPreview) {
        m_brushPreview = new KisScratchPad(m_previewHost);
        m_brushPreview->setObjectName(QStringLiteral("KritaExBrushTestArea"));
        m_brushPreview->setAccessibleName(i18n("Brush test area"));
        m_brushPreview->setMinimumHeight(72);
        m_brushPreview->setMaximumHeight(96);
        m_previewHost->layout()->addWidget(m_brushPreview);
        m_brushPreview->setupScratchPad(resources, Qt::white);
        m_brushPreview->setCanvasZoomLink(false);
    }
    m_previewHost->setVisible(supported);
    m_clearPreview->setVisible(supported);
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
    const bool hasPreset = resources && resources->currentPreset();
    m_size->setEnabled(hasPreset);
    m_opacity->setEnabled(hasPreset);
    m_flow->setEnabled(hasPreset);
    const auto syncDetail = [this, hasPreset](const QString &id, qreal value) {
        if (!m_brushSettings) return;
        auto *slider = m_brushSettings->findChild<KisDoubleSliderSpinBox *>(id);
        if (!slider) return;
        slider->setEnabled(hasPreset);
        const QSignalBlocker block(slider);
        if (hasPreset && qIsFinite(value)) slider->setValue(value);
    };
    syncDetail(QStringLiteral("KritaExBrushSettingsSize"), hasPreset ? resources->size() : 0);
    syncDetail(QStringLiteral("KritaExBrushSettingsOpacity"), hasPreset ? resources->opacity() * 100.0 : 0);
    if (m_brushSettings) {
        auto *label = m_brushSettings->findChild<QLabel *>(QStringLiteral("KritaExBrushSettingsPreset"));
        if (label) {
            const QString title = hasPreset ? resources->currentPreset()->name() : i18n("No brush selected");
            label->setText(title);
            label->setToolTip(title);
        }
    }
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
        m_correctorTool = brush;
        if (brush) {
            // Tool implementation lives in a different plugin; use its published Qt property and notify signal.
            m_correctorConnection = connect(brush, SIGNAL(smoothingTypeChanged()), this, SLOT(syncCorrector()));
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
}

void KisExBrushStrip::buildStrip()
{
    auto *container = new QWidget(this);
    // Fit the visible controls instead of letting the dock reserve unused
    // vertical space. The hint grows again when brush settings are opened.
    container->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
    auto *layout = new QVBoxLayout(container);
    layout->setSpacing(3);
    auto *brushHeader = new QHBoxLayout;
    brushHeader->setSpacing(6);
    brushHeader->addWidget(buildBrushControls(container), 1);
    layout->addLayout(brushHeader);
    m_brushSettings = buildBrushSettings(container);
    layout->addWidget(m_brushSettings);

    m_presets = new KisTagFilterResourceProxyModel(ResourceType::PaintOpPresets, container);
    m_presets->setFilterInCurrentTag(true);
    m_tags = new KisTagModel(ResourceType::PaintOpPresets, container);

    auto *carriage = new QWidget(container);
    auto *carriageLayout = new QVBoxLayout(carriage);
    carriageLayout->setContentsMargins(0, 0, 0, 0);
    carriageLayout->setSpacing(3);

    auto *toggle = new QToolButton(container);
    toggle->setObjectName(QStringLiteral("KritaExBrushCarouselToggle"));
    toggle->setAutoRaise(true);
    toggle->setFocusPolicy(Qt::TabFocus);
    toggle->setMinimumSize(30, 26);
    brushHeader->addWidget(toggle, 0, Qt::AlignVCenter);
    layout->addWidget(carriage);
    const auto setCollapsed = [carriage, toggle](bool collapsed) {
        const bool moveFocus = collapsed && carriage->isAncestorOf(QApplication::focusWidget());
        carriage->setVisible(!collapsed);
        toggle->setArrowType(collapsed ? Qt::UpArrow : Qt::DownArrow);
        const QString label = collapsed ? i18n("Show brush carousel") : i18n("Hide brush carousel");
        toggle->setAccessibleName(label);
        toggle->setToolTip(label);
        if (moveFocus) {
            toggle->setFocus(Qt::OtherFocusReason);
        }
    };
    setCollapsed(KisConfig(true).readEntry("KritaEXCompactBrushCarouselCollapsed", true));
    connect(toggle, &QToolButton::clicked, this, [carriage, setCollapsed] {
        const bool collapsed = !carriage->isHidden();
        setCollapsed(collapsed);
        KisConfig(false).writeEntry("KritaEXCompactBrushCarouselCollapsed", collapsed);
    });

    auto *controls = new QHBoxLayout;
    auto *tabs = new BrushCategoryTabs(carriage);
    tabs->setExpanding(false);
    tabs->setUsesScrollButtons(true);
    tabs->setAccessibleName(i18n("Brush categories"));
    const auto tab = [tabs](const QString &title, const QString &url) {
        tabs->setTabData(tabs->addTab(title), url);
    };
    tab(i18nc("@title:tab", "All"), QString());
    tab(i18nc("@title:tab", "Favorites"), QStringLiteral("★ My Favorites"));
    tab(i18nc("@title:tab", "Basics"), QStringLiteral("Krita EX Essentials"));
    tab(i18nc("@title:tab", "Sketch"), QStringLiteral("Sketch"));
    tab(i18nc("@title:tab", "Line Art"), QStringLiteral("Ink"));
    tab(i18nc("@title:tab", "Painting"), QStringLiteral("Paint"));
    tab(i18nc("@title:tab", "Textures"), QStringLiteral("Textures"));
    tab(i18nc("@title:tab", "Effects"), QStringLiteral("FX"));
    controls->addWidget(tabs, 1);

    auto *custom = new QToolButton(carriage);
    custom->setText(i18n("Custom"));
    custom->setPopupMode(QToolButton::InstantPopup);
    auto *tagMenu = new QMenu(custom);
    custom->setMenu(tagMenu);
    controls->addWidget(custom);

    auto *search = new QLineEdit(carriage);
    search->setObjectName(QStringLiteral("KritaExBrushSearch"));
    search->setPlaceholderText(i18n("Search brushes"));
    search->setAccessibleName(i18n("Search brushes"));
    search->setClearButtonEnabled(true);
    search->setMaximumWidth(142);
    search->setMinimumWidth(64);
    controls->addWidget(search);
    carriageLayout->addLayout(controls);

    m_empty = new QLabel(i18n("No brushes match this filter."), carriage);
    m_empty->setAlignment(Qt::AlignCenter);
    carriageLayout->addWidget(m_empty);

    auto *row = new QHBoxLayout;
    m_view = new StripView(carriage);
    m_view->setObjectName(QStringLiteral("KritaExBrushCards"));
    m_view->setAccessibleName(i18n("Brush presets"));
    m_view->setModel(m_presets);
    m_view->setModelColumn(KisAbstractResourceModel::Name);
    m_view->setItemDelegate(new PresetCard(m_view));
    m_view->setViewMode(QListView::IconMode);
    m_view->setFlow(QListView::LeftToRight);
    m_view->setWrapping(false);
    m_view->setMovement(QListView::Static);
    m_view->setLayoutMode(QListView::Batched);
    m_view->setBatchSize(48);
    m_view->setGridSize(QSize(108, 78));
    m_view->setUniformItemSizes(true);
    m_view->setMouseTracking(true);
    m_view->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_view->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_view->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_view->setMinimumHeight(84);
    m_view->setMaximumHeight(96);

    const auto addArrow = [this, carriage, row](Qt::ArrowType arrow, const QString &name) {
        auto *button = new QToolButton(carriage);
        button->setArrowType(arrow);
        button->setAccessibleName(name);
        button->setToolTip(name);
        auto *scrollbar = m_view->horizontalScrollBar();
        const int direction = arrow == Qt::LeftArrow ? -1 : 1;
        const auto updateEnabled = [button, scrollbar, direction] {
            button->setEnabled(direction < 0 ? scrollbar->value() > scrollbar->minimum()
                                              : scrollbar->value() < scrollbar->maximum());
        };
        connect(scrollbar, &QScrollBar::valueChanged, button, updateEnabled);
        connect(scrollbar, &QScrollBar::rangeChanged, button, updateEnabled);
        connect(button, &QToolButton::clicked, this, [scrollbar, direction] {
            scrollbar->setValue(scrollbar->value() + direction * qMax(108, scrollbar->pageStep()));
        });
        updateEnabled();
        row->addWidget(button);
    };
    addArrow(Qt::LeftArrow, i18n("Previous brushes"));
    row->addWidget(m_view, 1);
    addArrow(Qt::RightArrow, i18n("Next brushes"));
    carriageLayout->addLayout(row);

    const auto setTabFilter = [this, tabs, custom] {
        custom->setText(i18n("Custom"));
        const QString url = tabs->tabData(tabs->currentIndex()).toString();
        m_presets->setTagFilter(url.isEmpty() ? KisTagSP() : m_tags->tagForUrl(url));
        m_view->horizontalScrollBar()->setValue(0);
    };
    connect(tabs, &QTabBar::currentChanged, this, setTabFilter);
    connect(tabs, &QTabBar::tabBarClicked, this, [tabs, custom, setTabFilter](int row) {
        if (row == tabs->currentIndex() && custom->text() != i18n("Custom")) setTabFilter();
    });
    const auto refreshTags = [this, tabs] {
        for (int row = 1; row < tabs->count(); ++row) {
            const auto tag = m_tags->tagForUrl(tabs->tabData(row).toString());
            tabs->setTabEnabled(row, tag && tag->valid() && tag->active());
        }
    };
    connect(m_tags, &QAbstractItemModel::modelReset, this, refreshTags);
    connect(m_tags, &QAbstractItemModel::rowsInserted, this, refreshTags);
    connect(m_tags, &QAbstractItemModel::rowsRemoved, this, refreshTags);
    connect(m_tags, &QAbstractItemModel::dataChanged, this, refreshTags);
    refreshTags();

    connect(tagMenu, &QMenu::aboutToShow, this, [this, tabs, tagMenu, custom] {
        tagMenu->clear();
        for (int row = 0; row < m_tags->rowCount(); ++row) {
            const auto tag = m_tags->tagForIndex(m_tags->index(row, 0));
            if (!tag || !tag->valid() || !tag->active() || tag->id() < 0) continue;
            const QString url = tag->url();
            bool categoryTab = false;
            for (int i = 1; i < tabs->count(); ++i) {
                if (tabs->tabData(i).toString() == url) {
                    categoryTab = true;
                    break;
                }
            }
            if (categoryTab) continue;
            QAction *action = tagMenu->addAction(tag->name());
            connect(action, &QAction::triggered, this, [this, custom, url] {
                const auto chosen = m_tags->tagForUrl(url);
                if (chosen && chosen->valid() && chosen->active()) {
                    custom->setText(i18n("Custom: %1", custom->fontMetrics().elidedText(chosen->name(), Qt::ElideRight, 92)));
                    m_presets->setTagFilter(chosen);
                    m_view->horizontalScrollBar()->setValue(0);
                }
            });
        }
        if (tagMenu->isEmpty()) {
            tagMenu->addAction(i18n("No custom brush tags"))->setEnabled(false);
        }
        tagMenu->addSeparator();
        connect(tagMenu->addAction(i18n("Show selected category")), &QAction::triggered, this, [this, custom, tabs] {
            custom->setText(i18n("Custom"));
            const QString url = tabs->tabData(tabs->currentIndex()).toString();
            m_presets->setTagFilter(url.isEmpty() ? KisTagSP() : m_tags->tagForUrl(url));
        });
    });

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
    if (m_canvas != nextCanvas || !nextCanvas) {
        delete m_brushPreview;
        m_brushPreview = nullptr;
    }
    m_canvas = nextCanvas;
    auto *manager = m_canvas ? m_canvas->resourceManager() : nullptr;
    setEnabled(manager != nullptr);
    if (manager) {
        m_presetConnection = connect(manager, &KoCanvasResourceProvider::canvasResourceChanged, this,
                                     [this](int key, const QVariant &) {
            if (key == KoCanvasResource::CurrentPaintOpPreset) {
                syncPreset();
                updateBrushPreview();
            }
            if (key == KoCanvasResource::CurrentPaintOpPreset || key == KoCanvasResource::Size
                || key == KoCanvasResource::Opacity || key == KoCanvasResource::Flow) {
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
    updateBrushPreview();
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
