/* This file is part of the KDE project
 * SPDX-FileCopyrightText: 2018 Scott Petrovic <scottpetrovic@gmail.com>
 * SPDX-FileCopyrightText: 2021 L. E. Segovia <amy@amyspark.me>
 *
 * SPDX-License-Identifier: LGPL-2.0-or-later
 */

#include "KisWelcomePageWidget.h"

#include <QApplication>
#include <QButtonGroup>
#include <QColorDialog>
#include <QGridLayout>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QResizeEvent>
#include <QTimer>
#include <QPointer>
#include <QScopedValueRollback>
#include <QSignalBlocker>
#include <QSpinBox>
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
#include "KisDocument.h"
#include "KisPart.h"
#include "KoColor.h"
#include "KoColorSpaceRegistry.h"
#include "kis_config.h"
#include "kis_icon_utils.h"
#include "kis_image.h"
#include "kis_image_animation_interface.h"
#include "kis_keyframe_channel.h"
#include "kis_node.h"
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
class RecentArtworkDelegate : public QStyledItemDelegate
{
public:
    explicit RecentArtworkDelegate(QObject *parent) : QStyledItemDelegate(parent) {}

    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override
    {
        return QSize(228, 78);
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

        const QRect preview(rect.left() + 8, rect.top() + 8, 76, rect.height() - 16);
        QPainterPath artwork;
        artwork.addRoundedRect(QRectF(preview), 7, 7);
        painter->save();
        painter->setClipPath(artwork);
        painter->fillRect(preview, palette.brush(QPalette::Base));
        const QIcon thumbnail = index.data(Qt::DecorationRole).value<QIcon>();
        thumbnail.paint(painter, preview, Qt::AlignCenter);
        painter->restore();

        const QRect caption(preview.right() + 9, rect.top() + 8, rect.right() - preview.right() - 17, rect.height() - 16);
        const QString filename = option.fontMetrics.elidedText(index.data(Qt::DisplayRole).toString(),
                                                                Qt::ElideMiddle, caption.width());
        painter->setPen(palette.color(QPalette::ButtonText));
        painter->drawText(caption, Qt::AlignLeft | Qt::AlignVCenter, filename);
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
    button->setIconSize(QSize(26, 26));
    button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    button->setCursor(Qt::PointingHandCursor);
    button->setFocusPolicy(Qt::StrongFocus);
    button->setMinimumSize(115, 42);
    button->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);
    return button;
}
}

KisWelcomePageWidget::KisWelcomePageWidget(QWidget *parent)
    : QWidget(parent)
{
    setAcceptDrops(true);
    setObjectName(QStringLiteral("KritaEXProjectPicker"));
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);

    // Keep the existing drop target and open/recent-document integration.
    dropFrameBorder = new QFrame(this);
    dropFrameBorder->setFrameShape(QFrame::NoFrame);
    auto *outer = new QVBoxLayout(dropFrameBorder);
    outer->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(dropFrameBorder);

    auto *scrollArea = new QScrollArea(dropFrameBorder);
    scrollArea->setObjectName(QStringLiteral("exProjectScroll"));
    scrollArea->setFrameShape(QFrame::NoFrame);
    scrollArea->setWidgetResizable(true);
    scrollArea->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    scrollArea->setMinimumSize(0, 0);
    auto *scrollContents = new QWidget(scrollArea);
    auto *center = new QHBoxLayout(scrollContents);
    center->setContentsMargins(10, 4, 10, 6);
    center->addStretch();
    auto *content = new QWidget(scrollContents);
    content->setMaximumWidth(880);
    content->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    center->addWidget(content, 10);
    center->addStretch();
    scrollArea->setWidget(scrollContents);
    outer->addWidget(scrollArea);

    auto *body = new QVBoxLayout(content);
    body->setContentsMargins(8, 4, 8, 4);
    body->setSpacing(8);
    body->addStretch(1);

    auto *brandRow = new QHBoxLayout;
    brandRow->addStretch();
    auto *brandIcon = new QLabel(content);
    brandIcon->setPixmap(QApplication::windowIcon().pixmap(48, 48));
    brandRow->addWidget(brandIcon);
    auto *brand = new QLabel(QStringLiteral("KritaEX"), content);
    brand->setObjectName(QStringLiteral("exProjectBrand"));
    brand->setTextFormat(Qt::RichText);
    brandRow->addWidget(brand);
    brandRow->addStretch();
    body->addLayout(brandRow);
    auto *heading = new QLabel(i18n("Create New Project"), content);
    heading->setObjectName(QStringLiteral("exProjectHeading"));
    heading->setAlignment(Qt::AlignCenter);
    body->addWidget(heading);

    auto *modeRow = new QHBoxLayout;
    modeRow->setSpacing(12);
    auto *modeGroup = new QButtonGroup(content);
    modeGroup->setExclusive(true);
    auto *drawingMode = createAction(content, QStringLiteral("exDrawingMode"), i18n("Drawing"));
    m_animationMode = createAction(content, QStringLiteral("exAnimationMode"), i18n("Animation"));
    drawingMode->setIcon(KisIconUtils::loadIcon("freehand"));
    m_animationMode->setIcon(KisIconUtils::loadIcon("render-animation"));
    drawingMode->setToolTip(i18n("Illustration, painting and still artwork"));
    m_animationMode->setToolTip(i18n("Frame-by-frame animation"));
    for (auto *mode : {drawingMode, m_animationMode}) {
        mode->setCheckable(true);
        mode->setMinimumHeight(58);
        mode->setIconSize(QSize(30, 30));
        mode->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        modeGroup->addButton(mode);
        modeRow->addWidget(mode, 1);
    }
    drawingMode->setChecked(true);
    body->addLayout(modeRow);

    auto *configuration = new QBoxLayout(QBoxLayout::LeftToRight);
    m_configurationLayout = configuration;
    configuration->setSpacing(10);
    auto *optionsColumn = new QVBoxLayout;
    auto *optionsTitle = new QLabel(i18n("Project Settings"), content);
    optionsTitle->setObjectName(QStringLiteral("exProjectSection"));
    optionsColumn->addWidget(optionsTitle);
    auto *options = new QFrame(content);
    options->setObjectName(QStringLiteral("exProjectPanel"));
    auto *grid = new QGridLayout(options);
    grid->setContentsMargins(10, 8, 10, 8);
    grid->setHorizontalSpacing(7);
    grid->setVerticalSpacing(6);
    grid->setColumnStretch(1, 1);
    grid->setColumnStretch(4, 1);

    m_projectName = new QLineEdit(i18n("Untitled"), options);
    m_projectName->setObjectName(QStringLiteral("exProjectName"));
    m_projectName->setAccessibleName(i18n("Project Name"));
    m_projectName->setMaxLength(120);
    auto *nameLabel = new QLabel(i18n("Name"), options);
    nameLabel->setBuddy(m_projectName);
    grid->addWidget(nameLabel, 0, 0);
    grid->addWidget(m_projectName, 0, 1, 1, 4);

    auto createDimension = [options](int value, const QString &name) {
        auto *field = new QSpinBox(options);
        field->setRange(1, 30000);
        field->setValue(value);
        field->setSuffix(QStringLiteral(" px"));
        field->setAccelerated(true);
        field->setAccessibleName(name);
        return field;
    };
    m_projectWidth = createDimension(1920, i18n("Width"));
    m_projectHeight = createDimension(1080, i18n("Height"));
    m_projectWidth->setObjectName(QStringLiteral("exProjectWidth"));
    m_projectHeight->setObjectName(QStringLiteral("exProjectHeight"));
    auto *widthLabel = new QLabel(i18n("Width"), options);
    auto *heightLabel = new QLabel(i18n("Height"), options);
    widthLabel->setBuddy(m_projectWidth);
    heightLabel->setBuddy(m_projectHeight);
    auto *swapSize = new QToolButton(options);
    swapSize->setText(QString::fromUtf8("⇄"));
    swapSize->setToolTip(i18n("Swap width and height"));
    swapSize->setAccessibleName(swapSize->toolTip());
    grid->addWidget(widthLabel, 1, 0);
    grid->addWidget(m_projectWidth, 1, 1);
    grid->addWidget(swapSize, 1, 2);
    grid->addWidget(heightLabel, 1, 3);
    grid->addWidget(m_projectHeight, 1, 4);
    connect(swapSize, &QToolButton::clicked, this, [this] {
        const int width = m_projectWidth->value();
        m_projectWidth->setValue(m_projectHeight->value());
        m_projectHeight->setValue(width);
    });

    m_projectDpi = new QSpinBox(options);
    m_projectDpi->setObjectName(QStringLiteral("exProjectDpi"));
    m_projectDpi->setRange(1, 1200);
    m_projectDpi->setValue(72);
    m_projectDpi->setSuffix(QStringLiteral(" DPI"));
    m_projectDpi->setAccessibleName(i18n("Resolution"));
    auto *dpiLabel = new QLabel(i18n("Resolution"), options);
    dpiLabel->setBuddy(m_projectDpi);
    grid->addWidget(dpiLabel, 2, 0);
    grid->addWidget(m_projectDpi, 2, 1, 1, 2);

    m_backgroundButton = new QToolButton(options);
    m_backgroundButton->setObjectName(QStringLiteral("exProjectBackground"));
    m_backgroundButton->setMinimumSize(48, 34);
    m_backgroundButton->setAccessibleName(i18n("Background Color"));
    auto *backgroundLabel = new QLabel(i18n("Background"), options);
    grid->addWidget(backgroundLabel, 3, 0);
    grid->addWidget(m_backgroundButton, 3, 1, Qt::AlignLeft);
    updateBackgroundSwatch();
    connect(m_backgroundButton, &QToolButton::clicked, this, [this] {
        const QColor selected = QColorDialog::getColor(m_backgroundColor, this, i18n("Background Color"),
                                                        QColorDialog::ShowAlphaChannel);
        if (selected.isValid()) {
            m_backgroundColor = selected;
            updateBackgroundSwatch();
        }
    });
    // Animation is one project type, with timing configured before creation.
    auto *timing = new QWidget(options);
    auto *timingLayout = new QGridLayout(timing);
    timingLayout->setContentsMargins(0, 0, 0, 0);
    timingLayout->setColumnStretch(1, 1);
    timingLayout->setColumnStretch(3, 1);
    m_projectFps = new QSpinBox(timing);
    m_projectFps->setObjectName(QStringLiteral("exProjectFps"));
    m_projectFps->setRange(1, 60);
    m_projectFps->setValue(12);
    m_projectFps->setAccessibleName(i18n("Frames per second"));
    m_projectFrames = new QSpinBox(timing);
    m_projectFrames->setObjectName(QStringLiteral("exProjectFrames"));
    m_projectFrames->setRange(1, 10000);
    m_projectFrames->setValue(24);
    m_projectFrames->setAccessibleName(i18n("Initial frame count"));
    auto *fpsLabel = new QLabel(i18n("FPS"), timing);
    fpsLabel->setBuddy(m_projectFps);
    auto *framesLabel = new QLabel(i18n("Frames"), timing);
    framesLabel->setBuddy(m_projectFrames);
    timingLayout->addWidget(fpsLabel, 0, 0);
    timingLayout->addWidget(m_projectFps, 0, 1);
    timingLayout->addWidget(framesLabel, 0, 2);
    timingLayout->addWidget(m_projectFrames, 0, 3);
    grid->addWidget(timing, 4, 0, 1, 5);
    timing->setVisible(m_animationMode->isChecked());
    connect(m_animationMode, &QToolButton::toggled, timing, &QWidget::setVisible);

    optionsColumn->addWidget(options, 1);
    configuration->addLayout(optionsColumn, 3);

    auto *presetsColumn = new QVBoxLayout;
    auto *presetsTitle = new QLabel(i18n("Presets"), content);
    presetsTitle->setObjectName(QStringLiteral("exProjectSection"));
    presetsColumn->addWidget(presetsTitle);
    auto *presets = new QFrame(content);
    presets->setObjectName(QStringLiteral("exProjectPanel"));
    auto *presetsLayout = new QVBoxLayout(presets);
    presetsLayout->setContentsMargins(6, 5, 6, 5);
    presetsLayout->setSpacing(2);
    struct ProjectPreset { QString text; int width; int height; int dpi; };
    const ProjectPreset projectPresets[] = {
        {i18n("Full HD (1920 × 1080)"), 1920, 1080, 72},
        {i18n("HD (1280 × 720)"), 1280, 720, 72},
        {i18n("Square (1080 × 1080)"), 1080, 1080, 72},
        {i18n("Vertical (1080 × 1920)"), 1080, 1920, 72},
        {i18n("A4 (2480 × 3508)"), 2480, 3508, 300},
    };
    auto *presetGroup = new QButtonGroup(presets);
    presetGroup->setExclusive(true);
    for (const auto &preset : projectPresets) {
        auto *button = new QPushButton(preset.text, presets);
        button->setObjectName(QStringLiteral("exProjectPreset"));
        button->setCheckable(true);
        button->setCursor(Qt::PointingHandCursor);
        presetGroup->addButton(button);
        presetsLayout->addWidget(button);
        connect(button, &QPushButton::clicked, this, [this, preset] {
            const QSignalBlocker widthBlocker(m_projectWidth);
            const QSignalBlocker heightBlocker(m_projectHeight);
            const QSignalBlocker dpiBlocker(m_projectDpi);
            m_projectWidth->setValue(preset.width);
            m_projectHeight->setValue(preset.height);
            m_projectDpi->setValue(preset.dpi);
        });
        if (preset.width == 1920 && preset.height == 1080) button->setChecked(true);
    }
    auto *custom = new QPushButton(i18n("Custom"), presets);
    custom->setObjectName(QStringLiteral("exProjectPreset"));
    custom->setCheckable(true);
    presetGroup->addButton(custom);
    presetsLayout->addWidget(custom);
    connect(custom, &QPushButton::clicked, this, [this] { m_projectWidth->setFocus(); });
    for (auto *field : {m_projectWidth, m_projectHeight, m_projectDpi}) {
        connect(field, QOverload<int>::of(&QSpinBox::valueChanged), this, [custom] { custom->setChecked(true); });
    }
    presetsColumn->addWidget(presets, 1);
    configuration->addLayout(presetsColumn, 2);
    body->addLayout(configuration);

    auto *actions = new QHBoxLayout;
    actions->addStretch();
    m_newFile = createAction(content, QStringLiteral("exWelcomeNew"), i18n("Create Project"));
    m_openFile = createAction(content, QStringLiteral("exWelcomeOpen"), i18n("Open File"));
    m_newFile->setMinimumWidth(188);
    m_openFile->setMinimumWidth(120);
    actions->addWidget(m_newFile);
    actions->addWidget(m_openFile);
    actions->addStretch();
    body->addLayout(actions);

    m_recentPanel = new QFrame(content);
    m_recentPanel->setObjectName(QStringLiteral("exWelcomeRecents"));
    auto *recentLayout = new QVBoxLayout(m_recentPanel);
    recentLayout->setContentsMargins(8, 6, 8, 6);
    recentLayout->setSpacing(4);
    auto *recentTitle = new QLabel(i18n("Recent Projects"), m_recentPanel);
    recentTitle->setObjectName(QStringLiteral("exWelcomeRecentsTitle"));
    recentLayout->addWidget(recentTitle);
    m_emptyState = new QLabel(i18n("No recent documents"), m_recentPanel);
    m_emptyState->setObjectName(QStringLiteral("exWelcomeEmpty"));
    m_emptyState->setAlignment(Qt::AlignCenter);
    m_emptyState->setMinimumHeight(34);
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
    m_recentFiles->setFixedHeight(84);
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
        const int step = qMax(228, m_recentFiles->viewport()->width() - 228);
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
    connect(m_newFile, &QToolButton::clicked, this, &KisWelcomePageWidget::createProject);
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
    attachShortcutHint(m_openFile, QStringLiteral("file_open"));
    if (auto *paste = manager->actionByName(QStringLiteral("edit_paste"))) {
        connect(paste, &QAction::triggered, this, &KisWelcomePageWidget::showPasteDialog);
    }

    auto *recents = KisRecentDocumentsModelWrapper::instance();
    m_recentFiles->setModel(&recents->model());
    connect(recents, &KisRecentDocumentsModelWrapper::sigModelIsUpToDate, this, &KisWelcomePageWidget::updateRecentFiles);
    updateRecentFiles();
}

void KisWelcomePageWidget::updateRecentFiles()
{
    const bool available = m_recentFiles->model() && m_recentFiles->model()->rowCount() > 0;
    m_recentFiles->parentWidget()->setVisible(available);
    m_emptyState->setVisible(!available);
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
    if (index.isValid()) {
        forget = menu.addAction(i18n("Forget “%1”", index.data(Qt::DisplayRole).toString()));
    }
    auto *clear = menu.addAction(i18n("Clear Recent Files"));
    auto *chosen = menu.exec(m_recentFiles->viewport()->mapToGlobal(pos));
    if (chosen && chosen == forget && index.isValid()) {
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

void KisWelcomePageWidget::createProject()
{
    if (!m_mainWindow) return;

    const int width = m_projectWidth->value();
    const int height = m_projectHeight->value();
    if (qint64(width) * height > 80000000LL) {
        const auto answer = QMessageBox::warning(this, i18n("Large Project"),
            i18n("This project may use a lot of memory. Create it anyway?"),
            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
        if (answer != QMessageBox::Yes) return;
    }

    const KoColorSpace *colorSpace = KoColorSpaceRegistry::instance()->rgb8();
    if (!colorSpace) {
        QMessageBox::critical(this, i18n("Create Project"), i18n("RGB color space is not available."));
        return;
    }
    QString name = m_projectName->text().trimmed();
    if (name.isEmpty()) name = i18n("Untitled");

    auto *document = KisPart::instance()->createDocument();
    if (!document) return;
    KoColor background(m_backgroundColor, colorSpace);
    background.setOpacity(static_cast<quint8>(m_backgroundColor.alpha()));
    if (!document->newImage(name, width, height, colorSpace, background,
                           KisConfig::RASTER_LAYER, 2, QString(), m_projectDpi->value() / 72.0)) {
        delete document;
        QMessageBox::critical(this, i18n("Create Project"), i18n("The project could not be created."));
        return;
    }

    if (m_animationMode->isChecked()) {
        auto image = document->image();
        auto layer = image->root()->lastChild();
        if (!layer || !layer->getKeyframeChannel(KisKeyframeChannel::Raster.id(), true)) {
            delete document;
            QMessageBox::critical(this, i18n("Create Project"), i18n("The animation layer could not be initialized."));
            return;
        }
        layer->setPinnedToTimeline(true);
        image->animationInterface()->setFramerate(m_projectFps->value());
        image->animationInterface()->setDocumentRangeStartFrame(0);
        image->animationInterface()->setDocumentRangeEndFrame(m_projectFrames->value() - 1);
    }
    document->setModified(false);
    KisPart::instance()->addDocument(document);
    m_mainWindow->addViewAndNotifyLoadingCompleted(document);
    // Fit the newly created project after the drawing/animation docks settle.
    // Existing documents and their saved zoom are not modified.
    const QPointer<KisMainWindow> window(m_mainWindow);
    QTimer::singleShot(0, m_mainWindow, [window] {
        if (!window) return;
        if (auto *fit = window->viewManager()->actionManager()->actionByName(QStringLiteral("zoom_to_fit"))) {
            if (fit->isEnabled()) fit->trigger();
        }
    });
}

void KisWelcomePageWidget::updateBackgroundSwatch()
{
    if (!m_backgroundButton) return;
    if (m_backgroundColor.alpha() == 0) {
        m_backgroundButton->setText(i18n("Transparent"));
        m_backgroundButton->setStyleSheet(QStringLiteral("QToolButton { background:#333333; border:1px solid #777777; border-radius:8px; }"));
    } else {
        m_backgroundButton->setText(QString());
        m_backgroundButton->setStyleSheet(QStringLiteral("QToolButton { background: %1; border:1px solid #666666; border-radius:8px; }")
                                          .arg(m_backgroundColor.name()));
    }
    m_backgroundButton->setToolTip(i18n("Background color: %1, opacity: %2%", m_backgroundColor.name(),
                                        qRound(m_backgroundColor.alphaF() * 100)));
}

void KisWelcomePageWidget::slotUpdateThemeColors()
{
    if (m_updatingTheme || m_fixedStyleApplied || !m_newFile || !m_openFile || !m_recentFiles) return;
    QScopedValueRollback<bool> guard(m_updatingTheme, true);
    // The theme is fixed. Reapplying styles during PaletteChange can trigger
    // recursive polishing/relayout while Windows exposes the first frame.
    m_fixedStyleApplied = true;
    const QColor foreground(QStringLiteral("#f7f7f7"));
    m_newFile->setIcon(actionOutline(true, foreground));
    m_openFile->setIcon(actionOutline(false, foreground));
    setStyleSheet(QStringLiteral(
        "QWidget#KritaEXProjectPicker { background:#202020; color:#f5f5f5; }"
        "QScrollArea#exProjectScroll, QScrollArea#exProjectScroll > QWidget > QWidget { background:#202020; border:none; }"
        "QLabel { color:#eeeeee; }"
        "QLabel#exProjectBrand { font-size:36px; font-weight:700; }"
        "QLabel#exProjectHeading { font-size:20px; font-weight:600; }"
        "QLabel#exProjectSection, QLabel#exWelcomeRecentsTitle { font-size:16px; font-weight:600; }"
        "QFrame#exProjectPanel { background:#202020; border:1px solid #333333; border-radius:14px; }"
        "QToolButton#exDrawingMode, QToolButton#exAnimationMode { background:#222222; border:1px solid #393939; border-radius:16px; font-size:16px; font-weight:600; padding:6px 12px; }"
        "QToolButton#exDrawingMode:checked, QToolButton#exAnimationMode:checked { background:#4b4b4b; border:2px solid #b0b0b0; }"
        "QToolButton#exDrawingMode:hover, QToolButton#exDrawingMode:focus, QToolButton#exAnimationMode:hover, QToolButton#exAnimationMode:focus { border:1px solid #b0b0b0; }"
        "QLineEdit, QSpinBox { background:#292929; color:#ffffff; border:1px solid #3c3c3c; border-radius:8px; padding:4px 6px; }"
        "QLineEdit:focus, QSpinBox:focus { border-color:#b0b0b0; }"
        "QPushButton#exProjectPreset { text-align:left; color:#f5f5f5; background:transparent; border:1px solid transparent; border-radius:7px; padding:4px 7px; }"
        "QPushButton#exProjectPreset:checked { background:#474747; border-color:#777777; }"
        "QPushButton#exProjectPreset:hover, QPushButton#exProjectPreset:focus { border-color:#b0b0b0; }"
        "QToolButton#exWelcomeNew, QToolButton#exWelcomeOpen { border:1px solid #444444; border-radius:13px; font-size:15px; font-weight:600; padding:7px 12px; }"
        "QToolButton#exWelcomeNew { background:#525252; border-color:#525252; }"
        "QToolButton#exWelcomeOpen { background:#272727; }"
        "QToolButton#exWelcomeNew:hover, QToolButton#exWelcomeOpen:hover, QToolButton#exWelcomeNew:focus, QToolButton#exWelcomeOpen:focus { border-color:#c2c2c2; }"
        "QFrame#exWelcomeRecents { border-top:1px solid #343434; }"
        "QLabel#exWelcomeEmpty { color:#b2b2b2; }"
        "QListView { background:transparent; color:#eeeeee; }"));
    updateBackgroundSwatch();
    m_recentFiles->viewport()->setAutoFillBackground(false);
    m_recentFiles->viewport()->update();
    update();
}

void KisWelcomePageWidget::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.fillRect(rect(), QColor(QStringLiteral("#202020")));
    if (m_dropActive) {
        painter.setPen(QPen(QColor(QStringLiteral("#b0b0b0")), 2, Qt::DashLine));
        painter.drawRoundedRect(QRectF(rect()).adjusted(6, 6, -6, -6), 10, 10);
    }
}

void KisWelcomePageWidget::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    if (!m_configurationLayout) return;
    // When the window is not maximized, stack project settings above presets
    // instead of forcing the whole picker wider than the available client area.
    const auto direction = event->size().width() < 760
        ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight;
    if (m_configurationLayout->direction() != direction) {
        m_configurationLayout->setDirection(direction);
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
