// SPDX-License-Identifier: GPL-2.0-or-later

#include "KisEXAnimationFilmstrip.h"

#include <QAbstractListModel>
#include <QCache>
#include <QHBoxLayout>
#include <QImage>
#include <QItemSelectionModel>
#include <QAction>
#include <QLabel>
#include <QListView>
#include <QMenu>
#include <QPainter>
#include <QPixmap>
#include <QScrollBar>
#include <QShowEvent>
#include <QScopedValueRollback>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QToolButton>
#include <QVBoxLayout>

#include <klocalizedstring.h>

#include "KisAnimTimelineFramesModel.h"
#include "KisAnimUtils.h"

namespace {
constexpr int pageSize = 24;
constexpr int frameLimit = 10000;
const QSize cardSize(83, 60);

class FrameCard : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override
    {
        return cardSize;
    }

    void paint(QPainter *p, const QStyleOptionViewItem &o, const QModelIndex &index) const override
    {
        const bool selected = o.state & QStyle::State_Selected;
        const bool focused = o.state & QStyle::State_HasFocus;
        const QRect card = o.rect.adjusted(3, 3, -3, -3);
        const QRect preview = card.adjusted(5, 4, -5, -o.fontMetrics.height() - 6);
        p->save();
        p->setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        // Accent outline, neutral card: thumbnails and numbers remain readable.
        p->setPen(QPen(o.palette.color(selected || focused ? QPalette::Highlight : QPalette::Mid), selected ? 2 : 1));
        p->setBrush(o.palette.brush(QPalette::Button));
        p->drawRoundedRect(card, 7, 7);

        const QPixmap thumbnail = index.data(Qt::DecorationRole).value<QPixmap>();
        if (!thumbnail.isNull()) {
            p->fillRect(preview, o.palette.brush(QPalette::Base));
            const QSize size = thumbnail.size().scaled(preview.size(), Qt::KeepAspectRatio);
            QRect thumbnailRect(QPoint(), size);
            thumbnailRect.moveCenter(preview.center());
            p->drawPixmap(thumbnailRect, thumbnail);
        } else if (index.data(Qt::UserRole).toBool()) {
            // Blank keyframes still differ from cells that hold the earlier drawing.
            p->setPen(o.palette.color(QPalette::Text));
            p->drawEllipse(preview.center(), 3, 3);
        }

        p->setPen(o.palette.color(QPalette::ButtonText));
        const QRect label(card.left(), preview.bottom() + 2, card.width(), o.fontMetrics.height());
        p->drawText(label, Qt::AlignCenter, index.data(Qt::DisplayRole).toString());
        p->restore();
    }
};
}

class KisEXAnimationFilmstrip::Frames final : public QAbstractListModel
{
public:
    Frames(KisAnimTimelineFramesModel *model, QObject *parent)
        : QAbstractListModel(parent)
        , source(model)
    {}

    int rowCount(const QModelIndex &parent = {}) const override
    {
        return parent.isValid() ? 0 : qBound(0, count - pageStart, pageSize);
    }

    QVariant data(const QModelIndex &idx, int role) const override
    {
        if (!idx.isValid() || idx.row() >= rowCount()) return {};
        const int time = pageStart + idx.row();
        const QModelIndex src = source->index(activeLayer, time);
        if (!src.isValid()) return {};

        if (role == Qt::DisplayRole) return time;
        const bool hasKey = src.data(KisTimeBasedItemModel::FrameExistsRole).toBool();
        if (role == Qt::UserRole) return hasKey;
        if (role == Qt::ToolTipRole || role == Qt::AccessibleTextRole) {
            return hasKey ? i18n("Keyframe %1", time) : i18n("Frame %1", time);
        }
        if (role == Qt::DecorationRole && hasKey) {
            if (const auto *cached = thumbnails.object(time)) return *cached;
            KisNodeSP node = source->nodeAt(src);
            if (!node) return {};
            // Allocate thumbnails only when the delegate paints a real raster
            // keyframe, never for the entire clip or hidden classic mode.
            const QPixmap frame = QPixmap::fromImage(
                node->createPreferredThumbnailForFrame(144, 96, time, Qt::KeepAspectRatio));
            thumbnails.insert(time, new QPixmap(frame));
            return frame;
        }
        return {};
    }

    void reset(int layer, int frames, int page, bool force = false)
    {
        const int first = frames > 0 ? qBound(0, page, (frames - 1) / pageSize) * pageSize : 0;
        if (!force && layer == activeLayer && frames == count && first == pageStart) return;
        beginResetModel();
        activeLayer = layer;
        count = frames;
        pageStart = first;
        thumbnails.clear();
        endResetModel();
    }

    void updateFrames(int first, int last)
    {
        first = qMax(first, pageStart);
        last = qMin(last, pageStart + rowCount() - 1);
        if (first > last) return;
        for (int frame = first; frame <= last; ++frame) thumbnails.remove(frame);
        Q_EMIT dataChanged(index(first - pageStart), index(last - pageStart));
    }

    QModelIndex cell(int time) const
    {
        if (time < 0 || activeLayer < 0 || activeLayer >= source->rowCount()) return {};
        return source->index(activeLayer, time);
    }

    KisAnimTimelineFramesModel *const source;
    mutable QCache<int,QPixmap> thumbnails {pageSize};
    int pageStart {0};
    int count {0};
    int activeLayer {-1};
};

KisEXAnimationFilmstrip::KisEXAnimationFilmstrip(KisAnimTimelineFramesModel *source, QWidget *parent)
    : QWidget(parent)
    , m_model(new Frames(source, this))
    , m_view(new QListView(this))
    , m_layer(new QLabel(this))
    , m_play(new QToolButton(this))
    , m_add(new QToolButton(this))
    , m_previous(new QToolButton(this))
    , m_next(new QToolButton(this))
{
    setObjectName(QStringLiteral("KritaEXAnimationFilmstrip"));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(3, 2, 3, 3);
    layout->setSpacing(2);
    m_layer->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    layout->addWidget(m_layer);

    auto *row = new QHBoxLayout;
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(3);
    layout->addLayout(row);
    row->addWidget(m_play);
    row->addWidget(m_previous);
    row->addWidget(m_view, 1);
    row->addWidget(m_next);
    row->addWidget(m_add);

    m_view->setObjectName(QStringLiteral("KritaEXAnimationFrameCards"));
    m_view->setAccessibleName(i18n("Animation frames of the active layer"));
    m_view->setModel(m_model);
    m_view->setItemDelegate(new FrameCard(m_view));
    m_view->setViewMode(QListView::IconMode);
    m_view->setFlow(QListView::LeftToRight);
    m_view->setMovement(QListView::Static);
    m_view->setWrapping(false);
    m_view->setGridSize(cardSize);
    m_view->setUniformItemSizes(true);
    m_view->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_view->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_view->setSelectionMode(QAbstractItemView::SingleSelection);
    m_view->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_view, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        const QModelIndex card = m_view->indexAt(pos);
        if (!card.isValid() || m_playing) return;
        const int frame = card.data(Qt::DisplayRole).toInt();
        const QPersistentModelIndex cell(m_model->cell(frame));
        const auto node = cell.isValid() ? m_model->source->nodeAt(cell) : KisNodeSP();
        if (!node || !KisAnimUtils::supportsContentFrames(node)) return;
        const auto canEdit = [this, cell, node] {
            return !m_playing && cell.isValid() && m_model->source->nodeAt(cell) == node
                && cell.data(KisTimeBasedItemModel::FrameEditableRole).toBool();
        };

        auto *menu = new QMenu(m_view);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        menu->setObjectName(QStringLiteral("KritaEXFrameCardMenu"));
        auto *duplicate = menu->addAction(i18nc("@action:inmenu", "Duplicate Held Drawing Here"));
        duplicate->setObjectName(QStringLiteral("KritaEXFrameDuplicateHeld"));
        duplicate->setEnabled(canEdit() && !cell.data(KisTimeBasedItemModel::FrameExistsRole).toBool());
        connect(duplicate, &QAction::triggered, this, [this, cell, canEdit] {
            if (canEdit() && !cell.data(KisTimeBasedItemModel::FrameExistsRole).toBool()) {
                m_model->source->copyFrame(cell);
            }
        });
        auto *remove = menu->addAction(i18nc("@action:inmenu", "Delete Keyframe"));
        remove->setObjectName(QStringLiteral("KritaEXFrameDelete"));
        remove->setEnabled(canEdit() && frame > 0 && cell.data(KisTimeBasedItemModel::FrameExistsRole).toBool());
        connect(remove, &QAction::triggered, this, [this, cell, frame, canEdit] {
            if (canEdit() && frame > 0 && cell.data(KisTimeBasedItemModel::FrameExistsRole).toBool()) {
                m_model->source->removeFrames({cell});
            }
        });
        menu->popup(m_view->viewport()->mapToGlobal(pos));
    });
    // Fit a single horizontal row with a native scrollbar at any DPI.
    m_view->setMinimumHeight(cardSize.height() + style()->pixelMetric(QStyle::PM_ScrollBarExtent) + 4);
    m_view->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

    const auto nameButton = [](QToolButton *button, const QString &name) {
        button->setAccessibleName(name);
        button->setToolTip(name);
    };
    m_previous->setArrowType(Qt::LeftArrow);
    nameButton(m_previous, i18n("Previous frame page"));
    m_next->setArrowType(Qt::RightArrow);
    nameButton(m_next, i18n("Next frame page"));
    m_add->setText(QStringLiteral("+"));
    m_add->setObjectName(QStringLiteral("KritaEXAnimationAddFrame"));
    nameButton(m_add, i18n("Add a blank frame at the playhead or next free frame"));
    connect(m_previous, &QToolButton::clicked, this, [this] { changePage(m_model->pageStart / pageSize - 1); });
    connect(m_next, &QToolButton::clicked, this, [this] { changePage(m_model->pageStart / pageSize + 1); });
    connect(m_add, &QToolButton::clicked, this, &KisEXAnimationFilmstrip::addBlankFrame);
    connect(m_play, &QToolButton::clicked, this, &KisEXAnimationFilmstrip::playbackRequested);
    connect(m_view->selectionModel(), &QItemSelectionModel::currentChanged, this, [this](const QModelIndex &current) {
        if (!current.isValid() || m_playing || m_syncingSelection) return;
        const int time = m_model->pageStart + current.row();
        updateControls();
        if (m_frame != time) Q_EMIT seekRequested(time);
    });

    const auto reset = [this] { refresh(); };
    connect(source, &QAbstractItemModel::modelReset, this, [this] {
        m_model->reset(-1, 0, 0, true);
        refresh();
    });
    connect(source, &QAbstractItemModel::rowsInserted, this, reset);
    connect(source, &QAbstractItemModel::rowsRemoved, this, reset);
    connect(source, &QAbstractItemModel::columnsInserted, this, reset);
    connect(source, &QAbstractItemModel::columnsRemoved, this, reset);
    connect(source, &KisAnimTimelineFramesModel::sigEnsureRowVisible, this, reset);
    connect(source, &QAbstractItemModel::dataChanged, this, [this](const QModelIndex &first, const QModelIndex &last) {
        if (m_model->activeLayer != m_model->source->activeLayerRow()) refresh();
        const int row = m_model->activeLayer;
        if (first.isValid() && last.isValid() && first.row() <= row && row <= last.row()) {
            m_model->updateFrames(first.column(), last.column());
            updateControls();
        }
    });
    setPlaybackRunning(false);
    refresh();
}

void KisEXAnimationFilmstrip::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    refresh();
    if (m_frame >= 0) {
        changePage(m_frame / pageSize);
        m_view->scrollTo(m_view->currentIndex(), QAbstractItemView::EnsureVisible);
    }
}

void KisEXAnimationFilmstrip::refresh()
{
    if (!isVisible()) return;
    const int row = m_model->source->activeLayerRow();
    const int count = row >= 0 && row < m_model->source->rowCount()
        ? qMin(frameLimit, m_model->source->columnCount()) : 0;
    const bool layerChanged = row != m_model->activeLayer;
    const int page = layerChanged ? qMax(0, m_frame) / pageSize : m_model->pageStart / pageSize;
    {
        const QScopedValueRollback<bool> lockSelection(m_syncingSelection, true);
        m_model->reset(row, count, page);
        const int local = m_frame - m_model->pageStart;
        if (local >= 0 && local < m_model->rowCount()) {
            m_view->setCurrentIndex(m_model->index(local));
        } else {
            m_view->selectionModel()->clear();
        }
    }
    const QString name = count > 0
        ? m_model->source->headerData(row, Qt::Vertical, Qt::ToolTipRole).toString() : QString();
    m_layer->setText(name.isEmpty() ? i18n("No active animation layer") : name);
    m_layer->setToolTip(name);
    updateControls();
}

void KisEXAnimationFilmstrip::changePage(int page)
{
    {
        const QScopedValueRollback<bool> lockSelection(m_syncingSelection, true);
        m_model->reset(m_model->activeLayer, m_model->count, page);
        m_view->horizontalScrollBar()->setValue(0);
    }
    refresh();
}

void KisEXAnimationFilmstrip::setCurrentFrame(int frame)
{
    if (m_frame == frame) return;
    m_frame = frame;
    if (!isVisible()) return;
    if (frame >= 0 && (frame < m_model->pageStart || frame >= m_model->pageStart + pageSize)) {
        changePage(frame / pageSize);
    } else {
        refresh();
    }
    if (m_view->currentIndex().isValid()) {
        m_view->scrollTo(m_view->currentIndex(), QAbstractItemView::EnsureVisible);
    }
}

void KisEXAnimationFilmstrip::setPlaybackRunning(bool playing)
{
    m_playing = playing;
    const QString name = playing ? i18n("Pause animation") : i18n("Play animation");
    m_play->setAccessibleName(name);
    m_play->setToolTip(name);
    m_play->setIcon(style()->standardIcon(playing ? QStyle::SP_MediaPause : QStyle::SP_MediaPlay));
    m_view->setEnabled(!playing);
    updateControls();
}

int KisEXAnimationFilmstrip::nextBlankFrame() const
{
    if (m_playing || m_frame < 0 || m_frame >= m_model->count) return -1;
    const QModelIndex current = m_model->cell(m_frame);
    const auto node = current.isValid() ? m_model->source->nodeAt(current) : KisNodeSP();
    if (!node || !KisAnimUtils::supportsContentFrames(node)) return -1;
    // The plus button always has a useful meaning on an editable paint layer:
    // use the selected empty cell, or append at the next unoccupied time.
    for (int frame = m_frame; frame < m_model->count; ++frame) {
        const QModelIndex cell = m_model->cell(frame);
        if (!cell.isValid() || !cell.data(KisTimeBasedItemModel::FrameEditableRole).toBool()) return -1;
        if (!cell.data(KisTimeBasedItemModel::FrameExistsRole).toBool()) return frame;
    }
    return -1;
}

void KisEXAnimationFilmstrip::updateControls()
{
    const int target = nextBlankFrame();
    m_add->setEnabled(target >= 0);
    m_add->setToolTip(target >= 0 ? i18n("Create blank frame %1 and select it", target)
                                 : i18n("Select an editable paint layer to add frames"));
    m_previous->setEnabled(!m_playing && m_model->pageStart > 0);
    m_next->setEnabled(!m_playing && m_model->pageStart + pageSize < m_model->count);
}

void KisEXAnimationFilmstrip::addBlankFrame()
{
    const int target = nextBlankFrame();
    if (target >= 0 && m_model->source->createFrame({m_model->cell(target)})) {
        // The normal engine command is undoable and owns the raster keyframe.
        // Seek only after it succeeds, so the next brush stroke lands there.
        Q_EMIT seekRequested(target);
    }
}
