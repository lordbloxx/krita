// SPDX-License-Identifier: LGPL-2.0-or-later
#include "kis_ex_brush_strip.h"

#include <QAction>
#include <QHBoxLayout>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QPainter>
#include <QScrollBar>
#include <QShowEvent>
#include <QStyleOptionViewItem>
#include <QStyledItemDelegate>
#include <QTabBar>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <klocalizedstring.h>

#include <KoCanvasResourceProvider.h>
#include <KisResourceThumbnailCache.h>
#include <KisResourceTypes.h>
#include <KisTagFilterResourceProxyModel.h>
#include <KisTagModel.h>
#include <KisViewManager.h>
#include <brushengine/kis_paintop_preset.h>
#include <kis_paintop_box.h>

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

void KisExBrushStrip::buildStrip()
{
    auto *container = new QWidget(this);
    auto *layout = new QVBoxLayout(container);
    layout->setSpacing(3);

    m_presets = new KisTagFilterResourceProxyModel(ResourceType::PaintOpPresets, container);
    m_presets->setFilterInCurrentTag(true);
    m_tags = new KisTagModel(ResourceType::PaintOpPresets, container);

    auto *controls = new QHBoxLayout;
    auto *tabs = new QTabBar(container);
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

    auto *custom = new QToolButton(container);
    custom->setText(i18n("Custom"));
    custom->setPopupMode(QToolButton::InstantPopup);
    auto *tagMenu = new QMenu(custom);
    custom->setMenu(tagMenu);
    controls->addWidget(custom);

    auto *search = new QLineEdit(container);
    search->setPlaceholderText(i18n("Search brushes"));
    search->setAccessibleName(i18n("Search brushes"));
    search->setClearButtonEnabled(true);
    search->setMaximumWidth(142);
    search->setMinimumWidth(64);
    controls->addWidget(search);
    layout->addLayout(controls);

    m_empty = new QLabel(i18n("No brushes match this filter."), container);
    m_empty->setAlignment(Qt::AlignCenter);
    layout->addWidget(m_empty);

    auto *row = new QHBoxLayout;
    m_view = new StripView(container);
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

    const auto addArrow = [this, container, row](Qt::ArrowType arrow, const QString &name) {
        auto *button = new QToolButton(container);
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
    layout->addLayout(row);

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
}

void KisExBrushStrip::setCanvas(KoCanvasBase *canvas)
{
    disconnect(m_presetConnection);
    m_canvas = dynamic_cast<KisCanvas2 *>(canvas);
    auto *manager = m_canvas ? m_canvas->resourceManager() : nullptr;
    setEnabled(manager != nullptr);
    if (manager) {
        m_presetConnection = connect(manager, &KoCanvasResourceProvider::canvasResourceChanged, this,
                                     [this](int key, const QVariant &) {
            if (key == KoCanvasResource::CurrentPaintOpPreset) syncPreset();
        });
    }
    syncPreset();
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
