// SPDX-License-Identifier: LGPL-2.0-or-later
#include "kis_ex_brush_strip.h"

#include <QAction>
#include <QApplication>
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
        QColor card = palette.color(QPalette::Button);
        if (selected) {
            const QColor accent = palette.color(QPalette::Highlight);
            card = QColor::fromRgbF(card.redF() * 0.8 + accent.redF() * 0.2,
                                    card.greenF() * 0.8 + accent.greenF() * 0.2,
                                    card.blueF() * 0.8 + accent.blueF() * 0.2);
        }
        painter->setBrush(card);
        painter->setPen(QPen(palette.color(selected || hovered || focused ? QPalette::Highlight : QPalette::Mid),
                            selected ? 2.0 : 1.0));
        painter->drawRoundedRect(frame, 8, 8);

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
        painter->setPen(palette.color(QPalette::ButtonText));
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
    bar->setStyleSheet(QStringLiteral(
        "QWidget#KritaExBrushControls { background: palette(button); border:1px solid palette(mid); border-radius:10px; }"
        "QToolButton { padding:5px 7px; border:1px solid palette(mid); border-radius:7px; }"
        "QToolButton:checked { background: palette(highlight); color: palette(highlighted-text); }"));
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
    m_correctorDistance = new KisDoubleSliderSpinBox(bar);
    m_correctorDistance->setObjectName(QStringLiteral("KritaEXCorrectorDistance"));
    m_correctorDistance->setAccessibleName(i18n("CORRETOR minimum smoothing distance"));
    m_correctorDistance->setToolTip(i18n("Minimum weighted smoothing distance; advanced settings keep the maximum distance."));
    m_correctorDistance->setRange(3.0, 1000.0, 0);
    m_correctorDistance->setPrefix(i18n("Min: "));
    m_correctorDistance->setSuffix(i18n(" px"));
    m_correctorDistance->setMaximumWidth(120);
    m_correctorDistance->setEnabled(false);
    layout->addWidget(m_correctorDistance, 1);
    connect(m_correctorDistance, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double value) {
        if (!m_correctorTool || !m_corrector->isChecked()) return;
        m_correctorTool->setProperty("smoothnessQualityWeightedMin", qRound(value));
    });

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
    auto *layout = new QVBoxLayout(panel);
    layout->setContentsMargins(0, 2, 0, 2);
    layout->setSpacing(4);
    auto *tools = new QHBoxLayout();
    layout->addLayout(tools);

    m_flow = new KisDoubleSliderSpinBox(panel);
    m_flow->setObjectName(QStringLiteral("KritaExBrushFlow"));
    m_flow->setAccessibleName(i18n("Brush flow"));
    m_flow->setPrefix(i18nc("@label brush flow", "Flow: "));
    m_flow->setSuffix(i18nc("@label percent unit", "%"));
    m_flow->setRange(0.0, 100.0, 1);
    m_flow->setSingleStep(5.0);
    m_flow->setMaximumWidth(150);
    tools->addWidget(m_flow);
    connect(m_flow, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double value) {
        auto *resources = brushResources();
        if (resources && resources->currentPreset()) {
            resources->setFlow(value / 100.0);
        }
    });

    tools->addStretch();
    m_clearPreview = new QToolButton(panel);
    m_clearPreview->setText(i18n("Clear Test Area"));
    m_clearPreview->hide();
    tools->addWidget(m_clearPreview);
    connect(m_clearPreview, &QToolButton::clicked, this, [this] {
        if (m_brushPreview) m_brushPreview->fillDefault();
    });

    auto *advanced = new QToolButton(panel);
    advanced->setText(i18n("Engine Settings…"));
    advanced->setToolTip(i18n("Open the current brush engine's settings and supported pressure and texture options."));
    tools->addWidget(advanced);
    connect(advanced, &QToolButton::clicked, this, [this] {
        auto *view = m_canvas ? m_canvas->viewManager() : nullptr;
        auto *box = view ? view->paintOpBox() : nullptr;
        if (box && brushResources()) box->togglePresetEditor();
    });

    m_previewHost = new QWidget(panel);
    auto *previewLayout = new QVBoxLayout(m_previewHost);
    previewLayout->setContentsMargins(0, 0, 0, 0);
    m_previewHost->hide();
    layout->addWidget(m_previewHost);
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
        disconnect(m_correctorDistanceConnection);
        m_correctorTool = brush;
        if (brush) {
            // Tool implementation lives in a different plugin; use its published Qt property and notify signal.
            m_correctorConnection = connect(brush, SIGNAL(smoothingTypeChanged()), this, SLOT(syncCorrector()));
            m_correctorDistanceConnection = connect(brush, SIGNAL(smoothnessQualityChanged()), this, SLOT(syncCorrector()));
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
    if (m_correctorDistance) {
        const QSignalBlocker distanceBlock(m_correctorDistance);
        const QVariant distance = m_correctorTool ? m_correctorTool->property("smoothnessQualityWeightedMin") : QVariant();
        m_correctorDistance->setEnabled(m_corrector->isChecked() && distance.isValid());
        if (distance.isValid()) m_correctorDistance->setValue(distance.toDouble());
    }
}

void KisExBrushStrip::buildStrip()
{
    auto *container = new QWidget(this);
    container->setObjectName(QStringLiteral("KritaEXBrushPanel"));
    container->setStyleSheet(QStringLiteral(
        "QWidget#KritaEXBrushPanel { background: palette(window); }"
        "QTabBar::tab { padding:5px 9px; margin:1px; border-radius:8px; background:palette(button); }"
        "QTabBar::tab:selected { background:palette(highlight); color:palette(highlighted-text); }"
        "QToolButton { padding:4px 7px; border:1px solid palette(mid); border-radius:7px; }"
        "QToolButton:hover { border-color:palette(highlight); }"
        "QLineEdit { border:1px solid palette(mid); border-radius:7px; padding:4px; background:palette(base); }"
        "QListView#KritaExBrushCards { border:0; background:palette(window); }"));
    auto *layout = new QVBoxLayout(container);
    layout->setContentsMargins(7, 4, 7, 4);
    layout->setSpacing(4);
    layout->addWidget(buildBrushControls(container));
    m_brushSettings = buildBrushSettings(container);
    layout->addWidget(m_brushSettings);

    m_presets = new KisTagFilterResourceProxyModel(ResourceType::PaintOpPresets, container);
    m_presets->setFilterInCurrentTag(true);
    m_tags = new KisTagModel(ResourceType::PaintOpPresets, container);

    auto *carriage = new QWidget(container);
    auto *carriageLayout = new QVBoxLayout(carriage);
    carriageLayout->setContentsMargins(0, 0, 0, 0);
    carriageLayout->setSpacing(3);

    auto *toggleRow = new QHBoxLayout;
    auto *title = new QLabel(i18n("Brushes"), container);
    QFont titleFont = title->font();
    titleFont.setBold(true);
    title->setFont(titleFont);
    toggleRow->addWidget(title);
    toggleRow->addStretch();
    auto *toggle = new QToolButton(container);
    toggle->setObjectName(QStringLiteral("KritaExBrushCarouselToggle"));
    toggle->setAutoRaise(true);
    toggle->setFocusPolicy(Qt::TabFocus);
    toggleRow->addWidget(toggle);
    layout->addLayout(toggleRow);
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
    setCollapsed(KisConfig(true).readEntry("KritaEXBrushCarouselCollapsed", false));
    connect(toggle, &QToolButton::clicked, this, [carriage, setCollapsed] {
        const bool collapsed = !carriage->isHidden();
        setCollapsed(collapsed);
        KisConfig(false).writeEntry("KritaEXBrushCarouselCollapsed", collapsed);
    });

    auto *controls = new QHBoxLayout;
    auto *tabs = new QTabBar(carriage);
    tabs->setObjectName(QStringLiteral("KritaExBrushTabs"));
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
