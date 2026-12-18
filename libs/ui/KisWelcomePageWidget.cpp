/* This file is part of the KDE project
 * SPDX-FileCopyrightText: 2018 Scott Petrovic <scottpetrovic@gmail.com>
 * SPDX-FileCopyrightText: 2021 L. E. Segovia <amy@amyspark.me>
 *
 * SPDX-License-Identifier: LGPL-2.0-or-later
 */

#include "KisWelcomePageWidget.h"

#include <QApplication>
#include <QButtonGroup>
#include <QDesktopServices>
#include <QFileInfo>
#include <QSortFilterProxyModel>
#include <KSharedConfig>
#include <KConfigGroup>
#include <QDebug>
#include <QDragEnterEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QListView>
#include <QMenu>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QPersistentModelIndex>
#include <QScrollBar>
#include <QShortcut>
#include <QStyledItemDelegate>
#include <QTemporaryFile>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <klocalizedstring.h>
#include "KisMainWindow.h"
#include "KisRecentDocumentsModelWrapper.h"
#include "KisRemoteFileFetcher.h"
#include "KisViewManager.h"
#include "dialogs/KisDlgCreateNewDocument.h"
#include "kis_action.h"
#include "kis_action_manager.h"
#include "kis_clipboard.h"
#include "kis_painting_tweaks.h"

namespace
{
class ExRecentFilter : public QSortFilterProxyModel
{
public:
    explicit ExRecentFilter(QObject *parent) : QSortFilterProxyModel(parent) {
        KConfigGroup group(KSharedConfig::openConfig(), "KritaEX Home");
        m_favorites = group.readEntry("Favorites", QStringList());
    }
    void setFavoritesOnly(bool value) { m_onlyFavorites = value; invalidateFilter(); }
    bool favoritesOnly() const { return m_onlyFavorites; }
    bool favorite(const QString &path) const { return m_favorites.contains(path); }
    void toggleFavorite(const QString &path) {
        if (path.isEmpty()) return;
        if (m_favorites.contains(path)) m_favorites.removeAll(path); else m_favorites.append(path);
        KConfigGroup group(KSharedConfig::openConfig(), "KritaEX Home");
        group.writeEntry("Favorites", m_favorites);
        group.sync();
        invalidateFilter();
    }
protected:
    bool filterAcceptsRow(int row, const QModelIndex &parent) const override {
        if (!m_onlyFavorites) return true;
        const QModelIndex index = sourceModel()->index(row, 0, parent);
        return favorite(index.data(Qt::ToolTipRole).toString());
    }
private:
    QStringList m_favorites;
    bool m_onlyFavorites {false};
};
class RecentArtworkDelegate : public QStyledItemDelegate
{
public:
    explicit RecentArtworkDelegate(QObject *parent) : QStyledItemDelegate(parent) {}

    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override
    {
        return QSize(174, 120);
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override
    {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        const QRect rect = option.rect.adjusted(2, 2, -2, -2);
        const auto &palette = option.palette;
        const QColor accent = palette.color(QPalette::Highlight);
        const bool emphatic = option.state & (QStyle::State_Selected | QStyle::State_MouseOver | QStyle::State_HasFocus);
        painter->setBrush(palette.brush(QPalette::Button));
        painter->setPen(emphatic ? accent : palette.color(QPalette::Mid));
        painter->drawRoundedRect(QRectF(rect), 11, 11);

        const QRect preview = rect.adjusted(7, 7, -7, -26);
        QPainterPath artwork;
        artwork.addRoundedRect(QRectF(preview), 7, 7);
        painter->save();
        painter->setClipPath(artwork);
        painter->fillRect(preview, palette.brush(QPalette::Base));
        const QIcon thumbnail = index.data(Qt::DecorationRole).value<QIcon>();
        thumbnail.paint(painter, preview, Qt::AlignCenter);
        painter->restore();

        const QRect caption(rect.left() + 9, preview.bottom() + 3, rect.width() - 18, 19);
        const QString filename = option.fontMetrics.elidedText(index.data(Qt::DisplayRole).toString(),
                                                                Qt::ElideMiddle, caption.width());
        painter->setPen(palette.color(QPalette::ButtonText));
        painter->drawText(caption, Qt::AlignHCenter | Qt::AlignVCenter, filename);
        painter->restore();
    }
};

QIcon actionOutline(bool newFile, const QColor &ink)
{
    // Native vector shapes, rasterized once per palette change for the
    // two tiles; provide standard and HiDPI sizes without disk assets.
    QIcon icon;
    for (int scale : {1, 2}) {
        QPixmap buffer(54 * scale, 54 * scale);
        buffer.setDevicePixelRatio(scale);
        buffer.fill(Qt::transparent);
        QPainter painter(&buffer);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(ink, 2.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        QPainterPath outline;
        if (newFile) {
            outline.moveTo(23, 47);
            outline.lineTo(13, 47);
            outline.quadTo(8, 47, 8, 42);
            outline.lineTo(8, 11);
            outline.quadTo(8, 6, 13, 6);
            outline.lineTo(28, 6);
            outline.lineTo(42, 20);
            outline.lineTo(42, 28);
            outline.moveTo(28, 6);
            outline.lineTo(28, 17);
            outline.quadTo(28, 20, 31, 20);
            outline.lineTo(42, 20);
            outline.moveTo(28, 38);
            outline.lineTo(46, 38);
            outline.moveTo(37, 29);
            outline.lineTo(37, 47);
        } else {
            outline.moveTo(6, 45);
            outline.quadTo(3, 45, 3, 41);
            outline.lineTo(3, 13);
            outline.quadTo(3, 9, 7, 9);
            outline.lineTo(23, 9);
            outline.lineTo(31, 17);
            outline.lineTo(47, 17);
            outline.quadTo(51, 17, 51, 21);
            outline.lineTo(51, 41);
            outline.quadTo(51, 45, 47, 45);
            outline.closeSubpath();
        }
        painter.drawPath(outline);
        painter.end();
        icon.addPixmap(buffer);
    }
    return icon;
}

QToolButton *createAction(QWidget *parent, const QString &name, const QString &text)
{
    auto *button = new QToolButton(parent);
    button->setObjectName(name);
    button->setText(text);
    button->setAccessibleName(text);
    button->setIconSize(QSize(58, 58));
    button->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    button->setCursor(Qt::PointingHandCursor);
    button->setFocusPolicy(Qt::StrongFocus);
    button->setMinimumSize(156, 104);
    button->setMaximumWidth(285);
    button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    return button;
}
}

KisWelcomePageWidget::KisWelcomePageWidget(QWidget *parent)
    : QWidget(parent)
{
    setAcceptDrops(true);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(22, 18, 22, 18);

    // Main window temporarily disables this frame while dispatching a drop.
    dropFrameBorder = new QFrame(this);
    auto *shell = new QHBoxLayout(dropFrameBorder);
    shell->setContentsMargins(0, 0, 0, 0);
    shell->setSpacing(22);
    layout->addWidget(dropFrameBorder);
    auto *side = new QFrame(dropFrameBorder);
    side->setObjectName(QStringLiteral("exHomeSidebar"));
    side->setFixedWidth(174);
    auto *navigation = new QVBoxLayout(side);
    navigation->setContentsMargins(9, 14, 9, 14);
    navigation->setSpacing(7);

    auto *navGroup = new QButtonGroup(side);
    const auto makeNav = [side, navigation](const QString &label) {
        auto *button = new QToolButton(side);
        button->setText(label);
        button->setToolButtonStyle(Qt::ToolButtonTextOnly);
        button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        button->setMinimumHeight(38);
        button->setCursor(Qt::PointingHandCursor);
        navigation->addWidget(button);
        return button;
    };
    auto *home = makeNav(i18n("Home"));
    auto *recent = makeNav(i18n("Recent Documents"));
    auto *favorites = makeNav(i18n("Favorites"));
    for (auto *button : {home, recent, favorites}) {
        button->setCheckable(true);
        navGroup->addButton(button);
    }
    home->setChecked(true);
    auto *templates = makeNav(i18n("Templates"));
    navigation->addStretch();
    auto *settings = makeNav(i18n("Settings"));
    auto *about = makeNav(i18n("About KritaEX"));
    shell->addWidget(side);

    auto *mainPanel = new QWidget(dropFrameBorder);
    auto *body = new QVBoxLayout(mainPanel);
    body->setContentsMargins(0, 12, 8, 12);
    body->setSpacing(16);
    shell->addWidget(mainPanel, 1);

    m_recentProxy = new ExRecentFilter(this);
    auto *hero = new QWidget(mainPanel);
    auto *heroLayout = new QVBoxLayout(hero);
    heroLayout->setContentsMargins(0, 4, 0, 4);
    heroLayout->setSpacing(16);
    auto *brandRow = new QHBoxLayout;
    auto *logo = new QLabel(hero);
    logo->setPixmap(QApplication::windowIcon().pixmap(72, 72));
    logo->setAlignment(Qt::AlignCenter);
    auto *brand = new QLabel(QStringLiteral("KritaEX"), hero);
    brand->setObjectName(QStringLiteral("exHomeBrand"));
    brandRow->addSpacing(12);
    brandRow->addWidget(logo);
    brandRow->addWidget(brand);
    brandRow->addStretch();
    heroLayout->addLayout(brandRow);
    auto *actions = new QHBoxLayout;
    actions->setSpacing(16);
    m_newFile = createAction(this, QStringLiteral("exWelcomeNew"), i18n("New Document"));
    m_openFile = createAction(this, QStringLiteral("exWelcomeOpen"), i18n("Open Document"));
    actions->addWidget(m_newFile);
    actions->addWidget(m_openFile);
    actions->addStretch();
    heroLayout->addLayout(actions);
    body->addWidget(hero);
    connect(home, &QToolButton::clicked, this, [this, hero] {
        hero->show();
        static_cast<ExRecentFilter *>(m_recentProxy)->setFavoritesOnly(false);
        updateRecentFiles();
    });
    connect(recent, &QToolButton::clicked, this, [this, hero] {
        hero->hide();
        static_cast<ExRecentFilter *>(m_recentProxy)->setFavoritesOnly(false);
        updateRecentFiles();
        m_recentFiles->setFocus();
    });
    connect(favorites, &QToolButton::clicked, this, [this, hero] {
        hero->hide();
        static_cast<ExRecentFilter *>(m_recentProxy)->setFavoritesOnly(true);
        updateRecentFiles();
    });
    connect(templates, &QToolButton::clicked, this, [this] { if (m_mainWindow) m_mainWindow->slotFileNew(); });
    connect(settings, &QToolButton::clicked, this, [this] {
        if (m_mainWindow) m_mainWindow->slotPreferences();
    });
    connect(about, &QToolButton::clicked, this, [this] {
        if (m_mainWindow) QMetaObject::invokeMethod(m_mainWindow, "showAboutApplication", Qt::DirectConnection);
    });

    m_recentPanel = new QFrame(this);
    m_recentPanel->setObjectName(QStringLiteral("exWelcomeRecents"));
    auto *recentLayout = new QVBoxLayout(m_recentPanel);
    recentLayout->setContentsMargins(16, 12, 16, 10);
    recentLayout->setSpacing(4);
    auto *recentTitle = new QLabel(i18n("Recent Documents"), m_recentPanel);
    recentTitle->setObjectName(QStringLiteral("exWelcomeRecentsTitle"));
    recentLayout->addWidget(recentTitle);
    m_emptyState = new QLabel(i18n("No recent documents"), m_recentPanel);
    m_emptyState->setObjectName(QStringLiteral("exWelcomeEmpty"));
    m_emptyState->setAlignment(Qt::AlignCenter);
    m_emptyState->setMinimumHeight(75);
    recentLayout->addWidget(m_emptyState);

    auto *row = new QHBoxLayout;
    auto *previous = new QToolButton(m_recentPanel);
    previous->setArrowType(Qt::LeftArrow);
    previous->setAccessibleName(i18n("Previous recent documents"));
    previous->setToolTip(previous->accessibleName());
    auto *next = new QToolButton(m_recentPanel);
    next->setArrowType(Qt::RightArrow);
    next->setAccessibleName(i18n("Next recent documents"));
    next->setToolTip(next->accessibleName());
    m_recentFiles = new QListView(m_recentPanel);
    m_recentFiles->setAccessibleName(i18n("Recent Documents"));
    m_recentFiles->setFrameShape(QFrame::NoFrame);
    m_recentFiles->setFlow(QListView::LeftToRight);
    m_recentFiles->setWrapping(false);
    m_recentFiles->setMovement(QListView::Static);
    m_recentFiles->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_recentFiles->setSelectionMode(QAbstractItemView::SingleSelection);
    m_recentFiles->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    // Keep the horizontal scroll range for the arrows without taking room for a scrollbar.
    m_recentFiles->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_recentFiles->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_recentFiles->setUniformItemSizes(true);
    m_recentFiles->setFixedHeight(126);
    m_recentFiles->setSpacing(3);
    m_recentFiles->setMouseTracking(true);
    m_recentFiles->setContextMenuPolicy(Qt::CustomContextMenu);
    m_recentFiles->setItemDelegate(new RecentArtworkDelegate(m_recentFiles));
    m_recentFiles->viewport()->installEventFilter(this);
    row->addWidget(previous);
    row->addWidget(m_recentFiles, 1);
    row->addWidget(next);
    auto *recentRow = new QWidget(m_recentPanel);
    row->setContentsMargins(0, 0, 0, 0);
    recentRow->setLayout(row);
    recentLayout->addWidget(recentRow);
    body->addWidget(m_recentPanel);
    body->addStretch(1);

    auto *scroll = m_recentFiles->horizontalScrollBar();
    auto updateArrows = [=]() {
        previous->setEnabled(scroll->value() > scroll->minimum());
        next->setEnabled(scroll->value() < scroll->maximum());
    };
    auto movePage = [=](int direction) {
        const int step = qMax(174, m_recentFiles->viewport()->width() - 174);
        scroll->setValue(scroll->value() + direction * step);
    };
    connect(previous, &QToolButton::clicked, this, [=] { movePage(-1); });
    connect(next, &QToolButton::clicked, this, [=] { movePage(1); });
    connect(scroll, &QScrollBar::valueChanged, this, updateArrows);
    connect(scroll, &QScrollBar::rangeChanged, this, updateArrows);
    connect(m_recentFiles, &QListView::clicked, this, &KisWelcomePageWidget::openRecentDocument);
    connect(m_recentFiles, &QListView::customContextMenuRequested, this, &KisWelcomePageWidget::showRecentContextMenu);
    for (const int key : {Qt::Key_Return, Qt::Key_Enter}) {
        auto *openSelected = new QShortcut(QKeySequence(key), m_recentFiles);
        openSelected->setContext(Qt::WidgetShortcut);
        connect(openSelected, &QShortcut::activated, this, [this] {
            openRecentDocument(m_recentFiles->currentIndex());
        });
    }
    updateArrows();
    updateRecentFiles();
    slotUpdateThemeColors();
}

void KisWelcomePageWidget::setMainWindow(KisMainWindow *mainWindow)
{
    if (!mainWindow || m_mainWindow) {
        return;
    }
    m_mainWindow = mainWindow;
    connect(m_newFile, &QToolButton::clicked, this, [this] { m_mainWindow->slotFileNew(); });
    connect(m_openFile, &QToolButton::clicked, this, [this] { m_mainWindow->slotFileOpen(); });

    auto *manager = mainWindow->viewManager()->actionManager();
    const auto attachShortcutHint = [manager](QToolButton *button, const QString &name) {
        if (auto *action = manager->actionByName(name)) {
            const auto shortcut = action->shortcut().toString(QKeySequence::NativeText);
            if (!shortcut.isEmpty()) {
                button->setToolTip(QStringLiteral("%1 (%2)").arg(button->text(), shortcut));
            }
        }
    };
    attachShortcutHint(m_newFile, QStringLiteral("file_new"));
    attachShortcutHint(m_openFile, QStringLiteral("file_open"));
    if (auto *paste = manager->actionByName(QStringLiteral("edit_paste"))) {
        connect(paste, &QAction::triggered, this, &KisWelcomePageWidget::showPasteDialog);
    }

    auto *recents = KisRecentDocumentsModelWrapper::instance();
    m_recentProxy->setSourceModel(&recents->model());
    m_recentFiles->setModel(m_recentProxy);
    connect(recents, &KisRecentDocumentsModelWrapper::sigModelIsUpToDate, this, &KisWelcomePageWidget::updateRecentFiles);
    updateRecentFiles();
}

void KisWelcomePageWidget::updateRecentFiles()
{
    const bool available = m_recentFiles->model() && m_recentFiles->model()->rowCount() > 0;
    m_recentFiles->parentWidget()->setVisible(available);
    m_emptyState->setVisible(!available);
    const bool favorites = static_cast<ExRecentFilter *>(m_recentProxy)->favoritesOnly();
    m_emptyState->setText(favorites ? i18n("No favorite documents") : i18n("No recent documents"));
    if (auto *title = m_recentPanel->findChild<QLabel *>(QStringLiteral("exWelcomeRecentsTitle"))) {
        title->setText(favorites ? i18n("Favorites") : i18n("Recent Documents"));
    }
}

void KisWelcomePageWidget::openRecentDocument(const QModelIndex &index)
{
    if (!m_mainWindow || !index.isValid()) {
        return;
    }
    const auto path = index.data(Qt::ToolTipRole).toString();
    if (!path.isEmpty()) {
        m_mainWindow->openDocument(path, KisMainWindow::None);
    }
}

void KisWelcomePageWidget::showRecentContextMenu(const QPoint &pos)
{
    if (!m_mainWindow) {
        return;
    }
    const QPersistentModelIndex index(m_recentFiles->indexAt(pos));
    QMenu menu(this);
    QAction *forget = nullptr;
    QAction *favorite = nullptr;
    QAction *locate = nullptr;
    const auto path = index.data(Qt::ToolTipRole).toString();
    auto *filter = static_cast<ExRecentFilter *>(m_recentProxy);
    if (index.isValid() && !path.isEmpty()) {
        favorite = menu.addAction(filter->favorite(path) ? i18n("Remove from Favorites") : i18n("Add to Favorites"));
        locate = menu.addAction(i18n("Open Containing Folder"));
        locate->setEnabled(QFileInfo(path).exists());
        forget = menu.addAction(i18n("Forget “%1”", index.data(Qt::DisplayRole).toString()));
    }
    auto *clear = menu.addAction(i18n("Clear Recent Files"));
    auto *chosen = menu.exec(m_recentFiles->viewport()->mapToGlobal(pos));
    if (chosen && chosen == favorite) {
        filter->toggleFavorite(path);
        updateRecentFiles();
    } else if (chosen && chosen == locate) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
    } else if (chosen && chosen == forget && index.isValid()) {
        m_mainWindow->removeRecentFile(index.data(Qt::ToolTipRole).toString());
    } else if (chosen == clear) {
        m_mainWindow->clearRecentFiles();
    }
}

void KisWelcomePageWidget::showPasteDialog()
{
    if (!isVisible() || !KisClipboard::instance()->hasImage()) {
        return;
    }
    KisDlgCreateNewDocument dialog(this);
    dialog.SelectPage(KisDlgCreateNewDocument::Page::CreateFromClipboard);
    dialog.exec();
}

void KisWelcomePageWidget::slotUpdateThemeColors()
{
    const auto colors = QApplication::palette();
    const QColor accent = colors.color(QPalette::Highlight);
    const QColor button = KisPaintingTweaks::blendColors(QColor(QStringLiteral("#201719")), accent, 0.90);
    const QColor foreground(QStringLiteral("#fff6f5"));
    if (!m_newFile || !m_openFile || !m_recentPanel) return;
    if (auto *sidebar = findChild<QFrame *>(QStringLiteral("exHomeSidebar"))) {
        sidebar->setStyleSheet(QStringLiteral(
            "QFrame#exHomeSidebar { background:%1; border:1px solid %2; border-radius:12px; }"
            "QToolButton { text-align:left; color:#fff6f5; font-weight:500; border:1px solid transparent; border-radius:8px; padding:6px 8px; }"
            "QToolButton:hover { border-color:%3; } QToolButton:checked { background:%3; color:white; }")
            .arg(button.name(), KisPaintingTweaks::blendColors(button, accent, 0.68).name(), accent.name()));
    }
    if (auto *brand = findChild<QLabel *>(QStringLiteral("exHomeBrand"))) {
        brand->setStyleSheet(QStringLiteral("QLabel { color:#fff6f5; font-size:38px; font-weight:bold; background:transparent; }"));
    }
    m_newFile->setIcon(actionOutline(true, foreground));
    m_openFile->setIcon(actionOutline(false, foreground));
    const auto edge = KisPaintingTweaks::blendColors(button, accent, 0.62);
    const auto warm = KisPaintingTweaks::blendColors(button, accent, 0.48);
    const QString cards = QStringLiteral(
        "QToolButton { background: %1; color:%2; border:1px solid %3; border-radius:19px; padding:12px; font-weight:600; } "
        "QToolButton:hover,QToolButton:focus { border:2px solid %4; padding:11px; }"
        "QToolButton:pressed { background:%5; }")
        .arg(button.name(), foreground.name(), edge.name(), accent.name(), warm.name());
    m_openFile->setStyleSheet(cards);
    m_newFile->setStyleSheet(cards + QStringLiteral(
        "QToolButton#exWelcomeNew { background:qlineargradient(x1:0,y1:0,x2:1,y2:1,stop:0 %1,stop:1 %2); border-color:%3; }")
        .arg(warm.name(), button.name(), accent.name()));
    m_recentPanel->setStyleSheet(QStringLiteral(
        "QFrame#exWelcomeRecents { background:%1; border:1px solid %2; border-radius:15px; } "
        "QLabel#exWelcomeRecentsTitle { border-left:3px solid %3; padding:3px 0 3px 9px; "
        "color:#fff6f5; font-weight:600; } "
        "QLabel#exWelcomeEmpty { color:#c7b8b8; } "
        "QListView { background:transparent; color:#fff6f5; }")
        .arg(button.name(), edge.name(), accent.name()));
    m_recentFiles->viewport()->setAutoFillBackground(false);
    m_recentFiles->viewport()->update();
    update();
}

void KisWelcomePageWidget::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    // Widget-local palettes can lag behind the selected application accent.
    // Use the same active accent here and on the interactive cards.
    const QColor accent = QApplication::palette().color(QPalette::Highlight);
    const QColor base(QStringLiteral("#130c0e"));
    const QRectF area(rect());
    const qreal w = area.width(), h = area.height();

    QLinearGradient backdrop(area.topLeft(), area.bottomRight());
    backdrop.setColorAt(0, KisPaintingTweaks::blendColors(base, accent, 0.73));
    backdrop.setColorAt(0.46, base);
    backdrop.setColorAt(1, KisPaintingTweaks::blendColors(base, accent, 0.70));
    painter.fillRect(area, backdrop);

    auto band = [&](bool top) {
        auto point = [=](qreal x, qreal y) -> QPointF {
            return top ? QPointF(w * x, h * y) : QPointF(w * (1 - x), h * (1 - y));
        };
        QPainterPath path;
        path.moveTo(point(0, 0));
        path.lineTo(point(0.68, 0));
        path.cubicTo(point(0.45, 0.02), point(0.27, 0.31), point(0, 0.35));
        path.closeSubpath();
        QColor tint(accent);
        tint.setAlpha(178);
        QColor transparent(accent);
        transparent.setAlpha(0);
        QLinearGradient sweep(point(0.08, 0.05), point(0.48, 0.3));
        sweep.setColorAt(0, tint);
        QColor mid(accent);
        mid.setAlpha(72);
        sweep.setColorAt(0.61, mid);
        sweep.setColorAt(1, transparent);
        painter.fillPath(path, sweep);
    };
    band(true);
    band(false);
    if (m_dropActive) {
        painter.setPen(QPen(accent, 2, Qt::DashLine));
        painter.drawRoundedRect(area.adjusted(6, 6, -6, -6), 10, 10);
    }
}

void KisWelcomePageWidget::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::PaletteChange || event->type() == QEvent::ApplicationPaletteChange) {
        slotUpdateThemeColors();
    }
}

bool KisWelcomePageWidget::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_recentFiles->viewport() && event->type() == QEvent::Wheel) {
        auto *wheel = static_cast<QWheelEvent *>(event);
        const auto pixels = wheel->pixelDelta();
        const auto angle = wheel->angleDelta();
        const int delta = !pixels.isNull() ? (pixels.x() ? pixels.x() : pixels.y())
                                         : (angle.x() ? angle.x() : angle.y());
        auto *bar = m_recentFiles->horizontalScrollBar();
        if (delta && bar->maximum() > bar->minimum()) {
            bar->setValue(bar->value() - delta);
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void KisWelcomePageWidget::showDropAreaIndicator(bool show)
{
    m_dropActive = show;
    update();
}

void KisWelcomePageWidget::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasUrls()) {
        showDropAreaIndicator(true);
        event->acceptProposedAction();
    } else {
        event->ignore();
    }
}

void KisWelcomePageWidget::dragMoveEvent(QDragMoveEvent *event)
{
    if (m_mainWindow) {
        m_mainWindow->dragMoveEvent(event);
    }
    if (event->mimeData()->hasUrls()) {
        event->acceptProposedAction();
    } else {
        event->ignore();
    }
}

void KisWelcomePageWidget::dragLeaveEvent(QDragLeaveEvent *)
{
    showDropAreaIndicator(false);
    if (m_mainWindow) {
        m_mainWindow->dragLeave();
    }
}

void KisWelcomePageWidget::dropEvent(QDropEvent *event)
{
    showDropAreaIndicator(false);
    if (!m_mainWindow || !event->mimeData()->hasUrls()) {
        event->ignore();
        return;
    }
    event->acceptProposedAction();
    for (const QUrl &url : event->mimeData()->urls()) {
        if (url.toLocalFile().endsWith(QStringLiteral(".bundle"), Qt::CaseInsensitive)) {
            if (!m_mainWindow->installBundle(url.toLocalFile())) {
                qWarning() << "Could not install bundle" << url.toLocalFile();
            }
        } else if (url.isLocalFile()) {
            m_mainWindow->openDocument(url.toLocalFile(), KisMainWindow::None);
        } else {
            // Preserve the original direct user-initiated URL drop. On startup,
            // the page itself never requests remote content.
            QTemporaryFile local;
            local.setFileName(url.fileName());
            KisRemoteFileFetcher fetcher;
            if (fetcher.fetchFile(url, &local)) {
                m_mainWindow->openDocument(local.fileName(), KisMainWindow::None);
            }
        }
    }
}
