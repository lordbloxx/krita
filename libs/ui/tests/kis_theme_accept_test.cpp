// SPDX-License-Identifier: GPL-2.0-or-later

#include <QAction>
#include <QApplication>
#include <QColorDialog>
#include <QCheckBox>
#include <QSpinBox>
#include <QContextMenuEvent>
#include <QFile>
#include <QDialogButtonBox>
#include <QDir>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QGridLayout>
#include <QIcon>
#include <QLineEdit>
#include <QListView>
#include <QToolButton>
#include <QToolBar>
#include <QPixmap>
#include <QMenu>
#include <QPointer>
#include <QPushButton>
#include <QScopeGuard>
#include <QStringList>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTest>
#include <QTabBar>

#ifdef Q_OS_WIN
#include <windows.h>
#include <cstdio>
#endif

#include <kactioncollection.h>
#include <kconfiggroup.h>
#include <ksharedconfig.h>

#include "KisApplication.h"
#include "KisApplicationArguments.h"
#include "KisMainWindow.h"
#include "KisDocument.h"
#include "KisView.h"
#include "KisWelcomePageWidget.h"
#include "kis_config.h"
#include "kis_canvas2.h"
#include "kis_canvas_controller.h"
#include <KoZoomMode.h>
#include "kis_image.h"
#include "kis_image_config.h"
#include "kis_onion_skin_compositor.h"
#include "kis_image_animation_interface.h"
#include "kis_node.h"
#include "kis_paint_device.h"
#include "kis_raster_keyframe_channel.h"
#include "kis_undo_adapter.h"
#include "KisViewManager.h"
#include "kis_canvas_resource_provider.h"
#include "kis_paintop_preset.h"
#include "kis_scratch_pad.h"
#include <KoCanvasResourceProvider.h>
#include <KoColor.h>
#include <KoColorPatch.h>
#include <KoColorSpaceRegistry.h>
#include "KisPart.h"

namespace {
void startupCheckpoint(const char *message)
{
    const auto path = qEnvironmentVariable("KRITAEX_THEME_TEST_BOOT_LOG");
    if (path.isEmpty()) return;
    QFile log(path);
    if (log.open(QIODevice::Append | QIODevice::Text)) {
        log.write(message);
        log.write("\n");
    }
}
// Capture native widgets, not desktop contents or concept mock-ups.
bool captureNativeWindow(QWidget *window, const QString &fileName)
{
    const QString output = qEnvironmentVariable("KRITAEX_UI_CAPTURE_DIR");
    if (output.isEmpty()) return true;
    const QPixmap contents = window->grab();
    return !contents.isNull() && contents.save(QDir(output).filePath(fileName), "PNG");
}

#ifdef Q_OS_WIN
// QtTest's stripped stack can report the nearest exported function rather than
// the crashing one. Emit a relocatable address for offline symbol lookup.
LONG CALLBACK logAccessViolation(EXCEPTION_POINTERS *info)
{
    const auto *record = info->ExceptionRecord;
    if (record->ExceptionCode != EXCEPTION_ACCESS_VIOLATION) return EXCEPTION_CONTINUE_SEARCH;
    MEMORY_BASIC_INFORMATION region = {};
    if (VirtualQuery(record->ExceptionAddress, &region, sizeof(region)) && region.AllocationBase) {
        char module[MAX_PATH] = {};
        if (GetModuleFileNameA(static_cast<HMODULE>(region.AllocationBase), module, MAX_PATH)) {
            const auto rva = reinterpret_cast<ULONG_PTR>(record->ExceptionAddress)
                - reinterpret_cast<ULONG_PTR>(region.AllocationBase);
            std::fprintf(stderr, "Native theme fault: %s + 0x%llx\n", module,
                         static_cast<unsigned long long>(rva));
            std::fflush(stderr);
        }
    }
    return EXCEPTION_CONTINUE_SEARCH;
}
#endif
}

class KisThemeAcceptTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void testConfirmThemeFromMainWindow()
    {
#ifdef Q_OS_HAIKU
        QSKIP("The Themes menu is not supported on Haiku.");
#else
        // Go through production startup, including asynchronous plugin work,
        // resource discovery and the blank workspace, before touching the UI.
        auto *app = qobject_cast<KisApplication *>(qApp);
        QVERIFY(app);
#ifdef Q_OS_WIN
        KConfigGroup toolboxConfig(KSharedConfig::openConfig(), "KoToolBox");
        const bool testToolbox = !qEnvironmentVariableIsSet("KRITAEX_THEME_VERIFY_RESTART");
        const bool hadExpanded = toolboxConfig.hasKey("KritaEXShowAllTools");
        const bool oldExpanded = toolboxConfig.readEntry("KritaEXShowAllTools", false);
        const bool hadDisabled = toolboxConfig.hasKey("disabledTools");
        const auto oldDisabled = toolboxConfig.readEntry("disabledTools", QStringList());
        const QString disabledToolId = QStringLiteral("KritaShape/KisToolEllipse");
        const auto restoreToolbox = qScopeGuard([&] {
            if (!testToolbox) return;
            if (hadExpanded) toolboxConfig.writeEntry("KritaEXShowAllTools", oldExpanded);
            else toolboxConfig.deleteEntry("KritaEXShowAllTools");
            if (hadDisabled) toolboxConfig.writeEntry("disabledTools", oldDisabled);
            else toolboxConfig.deleteEntry("disabledTools");
        });
        if (testToolbox) {
            toolboxConfig.writeEntry("KritaEXShowAllTools", false);
            toolboxConfig.writeEntry("disabledTools", QStringList{disabledToolId});
        }
#endif
        startupCheckpoint("Starting the installed Krita application");
        QVERIFY(app->start(KisApplicationArguments(*app)));
        QPointer<KisMainWindow> window(KisPart::instance()->currentMainwindow());
        QVERIFY(window);
        QTRY_VERIFY(window->isVisible());
        const QIcon brand(QStringLiteral(":/krita-ex-logo.png"));
        for (const QSize size : {QSize(24, 24), QSize(128, 128)}) {
            const QPixmap pixmap = brand.pixmap(size);
            QVERIFY2(!pixmap.isNull(), "The official KritaEX logo must render real pixels");
            QCOMPARE(qApp->windowIcon().pixmap(size).toImage(), pixmap.toImage());
        }
        if (qEnvironmentVariableIsSet("KRITAEX_THEME_VERIFY_RESTART")) {
            startupCheckpoint("Fresh process: verifying the color applied before restart");
            KConfigGroup restartGroup(KSharedConfig::openConfig(), "theme");
            QCOMPARE(restartGroup.readEntry("Theme", QString()), QStringLiteral("KritaEX #27a6ed"));
            QTRY_COMPARE(qApp->palette().color(QPalette::Highlight), QColor(QStringLiteral("#27a6ed")));
            // Restore the test profile to its default, not the user's profile.
            auto *menuAction = window->actionCollection()->action(QStringLiteral("theme_menu"));
            QVERIFY(menuAction && menuAction->menu() && menuAction->menu()->actions().size() >= 2);
            menuAction->menu()->actions().at(1)->trigger();
            QTRY_COMPARE(restartGroup.readEntry("Theme", QString()), QStringLiteral("KritaEX Default"));
            QVERIFY(window->close());
            return;
        }
        startupCheckpoint("Validating welcome screen and creating a document");
        const auto welcome = window->findChild<KisWelcomePageWidget *>();
        QVERIFY(welcome);
        QTRY_VERIFY(welcome->isVisible());
        auto *welcomeTheme = window->actionCollection()->action(QStringLiteral("theme_menu"));
        QVERIFY(welcomeTheme && welcomeTheme->menu() && welcomeTheme->menu()->actions().size() >= 2);
        welcomeTheme->menu()->actions().at(1)->trigger();
        QTRY_COMPARE(KConfigGroup(KSharedConfig::openConfig(), "theme").readEntry("Theme", QString()),
                     QStringLiteral("KritaEX Default"));
        QVERIFY(captureNativeWindow(window.data(), QStringLiteral("01-welcome.png")));
        auto *document = KisPart::instance()->createDocument();
        QVERIFY(document->newImage(QStringLiteral("Theme regression"), 640, 480,
                                   KoColorSpaceRegistry::instance()->rgb8(),
                                   KoColor(QColor(Qt::white), KoColorSpaceRegistry::instance()->rgb8()),
                                   KisConfig::CANVAS_COLOR, 1, QString(), 96));
        KisPart::instance()->addDocument(document);
        KisView *view = window->addViewAndNotifyLoadingCompleted(document);
        QVERIFY(view);
        QTRY_VERIFY(!welcome->isVisible());
        QTRY_COMPARE(window->activeView(), view);
#ifdef Q_OS_WIN
        auto *workspace = window->findChild<QAction *>(QStringLiteral("KritaEXDrawingWorkspace"));
        QVERIFY(workspace);
        workspace->trigger();
        // Test through the native docker. A hidden secondary tool is re-exposed
        // by the overflow control, but explicitly disabled tools stay disabled.
        auto *toolbox = window->findChild<QDockWidget *>(QStringLiteral("ToolBox"));
        QVERIFY(toolbox);
        QTRY_VERIFY(toolbox->isVisible());
        auto *moreTools = toolbox->findChild<QToolButton *>(QStringLiteral("KritaEXMoreTools"));
        auto *brushTool = toolbox->findChild<QToolButton *>(QStringLiteral("KritaShape/KisToolBrush"));
        auto *lineTool = toolbox->findChild<QToolButton *>(QStringLiteral("KritaShape/KisToolLine"));
        auto *disabledTool = toolbox->findChild<QToolButton *>(disabledToolId);
        QVERIFY(moreTools && brushTool && lineTool && disabledTool);
        QTRY_VERIFY(moreTools->isVisible() && brushTool->isVisible());
        QVERIFY(!moreTools->isChecked() && lineTool->isHidden() && disabledTool->isHidden());
        const auto centerInToolbox = [toolbox](QToolButton *button) {
            return button->mapTo(toolbox, button->rect().center());
        };
        QTRY_COMPARE(centerInToolbox(brushTool).x(), centerInToolbox(moreTools).x());
        QVERIFY(centerInToolbox(brushTool).y() < centerInToolbox(moreTools).y());

        QTest::mouseClick(moreTools, Qt::LeftButton);
        QTRY_VERIFY(lineTool->isVisible() && lineTool->isEnabled());
        QVERIFY(disabledTool->isHidden() && !disabledTool->isEnabled());
        QVERIFY(toolboxConfig.readEntry("KritaEXShowAllTools", false));
        QTest::mouseClick(lineTool, Qt::LeftButton);
        QTRY_VERIFY(lineTool->isChecked());

        QTest::mouseClick(moreTools, Qt::LeftButton);
        QTRY_VERIFY(!moreTools->isChecked() && lineTool->isVisible() && lineTool->isChecked());
        QTRY_COMPARE(centerInToolbox(brushTool).x(), centerInToolbox(lineTool).x());
        QTest::mouseClick(brushTool, Qt::LeftButton);
        QTRY_VERIFY(brushTool->isChecked() && lineTool->isHidden());
        QVERIFY(!toolboxConfig.readEntry("KritaEXShowAllTools", true));
        // Exercise E through the actual canvas shortcut twice, then visit
        // the eraser again to verify its independent size was remembered.
        auto *resources = window->viewManager()->canvasResourceProvider();
        auto *shortcutCanvas = view->canvasBase()->canvasWidget();
        QVERIFY(resources && shortcutCanvas);
        const KisPaintOpPresetSP beforeEraser = resources->currentPreset();
        QVERIFY(beforeEraser);
        QVERIFY(resources->currentCompositeOp() != QStringLiteral("erase"));
        const qreal previousBrushSize = resources->size();
        resources->setSize(18.0);
        auto *eraseAction = window->actionCollection()->action(QStringLiteral("erase_action"));
        QVERIFY(eraseAction);
        QSignalSpy eraserTriggers(eraseAction, &QAction::triggered);
        QVERIFY(eraserTriggers.isValid());
        const auto traceEraser = [&](const char *step) {
            const KisPaintOpPresetSP active = resources->currentPreset();
            const QByteArray presetName = active ? active->name().toUtf8() : QByteArray("<none>");
            const QWidget *focus = QApplication::focusWidget();
            std::fprintf(stderr,
                         "Eraser trace (%s): triggers=%lld enabled=%d checked=%d focus=%s preset=%s size=%.2f composite=%s\n",
                         step, static_cast<long long>(eraserTriggers.count()), int(eraseAction->isEnabled()),
                         int(eraseAction->isChecked()), focus ? focus->metaObject()->className() : "<none>",
                         presetName.constData(), double(resources->size()),
                         resources->currentCompositeOp().toUtf8().constData());
            std::fflush(stderr);
        };
        window->activateWindow();
        shortcutCanvas->setFocus(Qt::OtherFocusReason);
        traceEraser("before E1");
        QTest::keyClick(shortcutCanvas, Qt::Key_E);
        traceEraser("after E1");
        QTRY_COMPARE(eraserTriggers.count(), 1);
        QTRY_VERIFY(resources->currentPreset() != beforeEraser);
        QTRY_COMPARE(resources->currentCompositeOp(), QStringLiteral("erase"));
        const KisPaintOpPresetSP keyboardEraser = resources->currentPreset();
        QVERIFY(keyboardEraser);
        resources->setSize(43.0);
        QTRY_COMPARE(resources->size(), qreal(43.0));

        traceEraser("before E2");
        QTest::keyClick(shortcutCanvas, Qt::Key_E);
        traceEraser("after E2");
        QTRY_COMPARE(eraserTriggers.count(), 2);
        QTRY_VERIFY(resources->currentPreset() == beforeEraser);
        QTRY_COMPARE(resources->size(), qreal(18.0));
        QVERIFY(resources->currentCompositeOp() != QStringLiteral("erase"));

        QTest::keyClick(shortcutCanvas, Qt::Key_E);
        QTRY_VERIFY(resources->currentPreset() == keyboardEraser);
        QTRY_COMPARE(resources->size(), qreal(43.0));
        QTest::keyClick(shortcutCanvas, Qt::Key_E);
        QTRY_VERIFY(resources->currentPreset() == beforeEraser);
        resources->setSize(previousBrushSize);

        auto *carousel = window->findChild<QDockWidget *>(QStringLiteral("KritaExBrushStrip"));
        QVERIFY(carousel);
        QTRY_VERIFY(carousel->isVisible());
        QCOMPARE(window->dockWidgetArea(carousel), Qt::BottomDockWidgetArea);

        // The right-hand tabs must lead to actual dockers, and picking a
        // mixed swatch must update the active document's drawing color.
        auto *colorDock = window->findChild<QDockWidget *>(QStringLiteral("ColorSelectorNg"));
        auto *paletteDock = window->findChild<QDockWidget *>(QStringLiteral("PaletteDocker"));
        auto *mixerDock = window->findChild<QDockWidget *>(QStringLiteral("DigitalMixer"));
        QVERIFY(colorDock && paletteDock && mixerDock);
        QCOMPARE(window->dockWidgetArea(mixerDock), Qt::RightDockWidgetArea);
        QVERIFY(window->tabifiedDockWidgets(colorDock).contains(paletteDock));
        QVERIFY(window->tabifiedDockWidgets(colorDock).contains(mixerDock));
        QTRY_VERIFY(colorDock->isVisible());
        QTabBar *colorTabs = nullptr;
        int mixerIndex = -1;
        int colorIndex = -1;
        for (auto *tabBar : window->findChildren<QTabBar *>()) {
            if (!tabBar->isVisible()) continue;
            int color = -1;
            int mixer = -1;
            for (int i = 0; i < tabBar->count(); ++i) {
                if (tabBar->tabText(i) == QStringLiteral("Color")) color = i;
                if (tabBar->tabText(i) == QStringLiteral("Mixer")) mixer = i;
            }
            if (color >= 0 && mixer >= 0) {
                colorTabs = tabBar;
                colorIndex = color;
                mixerIndex = mixer;
                break;
            }
        }
        QVERIFY(colorTabs);
        QTest::mouseClick(colorTabs, Qt::LeftButton, Qt::NoModifier, colorTabs->tabRect(mixerIndex).center());
        QTRY_COMPARE(colorTabs->currentIndex(), mixerIndex);
        QVERIFY(mixerDock->widget());
        auto *mixerGrid = qobject_cast<QGridLayout *>(mixerDock->widget()->layout());
        QVERIFY(mixerGrid);
        auto *gradientItem = mixerGrid->itemAtPosition(3, 0);
        auto *gradientSwatch = gradientItem ? qobject_cast<KoColorPatch *>(gradientItem->widget()) : nullptr;
        QVERIFY(gradientSwatch && gradientSwatch->isVisible());
        auto *provider = view->canvasBase()->resourceManager();
        QVERIFY(provider);
        const auto beforeMix = provider->foregroundColor();
        const auto mixed = gradientSwatch->color();
        const QColor expectedMixed = mixed.toQColor();
        QVERIFY(expectedMixed.isValid());
        provider->setForegroundColor(KoColor(expectedMixed == QColor(Qt::black) ? Qt::white : Qt::black,
                                             mixed.colorSpace()));
        QVERIFY(provider->foregroundColor().toQColor() != expectedMixed);
        QTest::mouseClick(gradientSwatch, Qt::LeftButton);
        QTRY_COMPARE(provider->foregroundColor().toQColor(), expectedMixed);
        QVERIFY(captureNativeWindow(window.data(), QStringLiteral("07-color-mixer.png")));
        provider->setForegroundColor(beforeMix);
        QTest::mouseClick(colorTabs, Qt::LeftButton, Qt::NoModifier, colorTabs->tabRect(colorIndex).center());
        QTRY_COMPARE(colorTabs->currentIndex(), colorIndex);
        for (const char *name : {"mainToolBar", "editToolBar", "BrushesAndStuff"}) {
            auto *legacyToolbar = window->findChild<QToolBar *>(QString::fromLatin1(name));
            QVERIFY2(legacyToolbar, name);
            QTRY_VERIFY(legacyToolbar->isHidden());
        }
        auto *exToolbar = window->findChild<QToolBar *>(QStringLiteral("KritaEXChrome"));
        QVERIFY(exToolbar && exToolbar->isVisible());
        auto *toggle = carousel->findChild<QToolButton *>(QStringLiteral("KritaExBrushCarouselToggle"));
        auto *cards = carousel->findChild<QListView *>(QStringLiteral("KritaExBrushCards"));
        QVERIFY(toggle && cards && cards->model());
        if (!cards->isVisible()) QTest::mouseClick(toggle, Qt::LeftButton);
        QTRY_VERIFY(cards->isVisible() && cards->model()->rowCount() > 0);
        // The carousel displays the Name column, not column zero.
        QTRY_VERIFY(cards->model()->rowCount() > 1);
        const int row = cards->currentIndex().row() == 0 ? 1 : 0;
        const QPersistentModelIndex selected(cards->model()->index(row, cards->modelColumn()));
        QVERIFY(selected.isValid());
        cards->scrollTo(selected);
        QTRY_VERIFY(cards->visualRect(selected).isValid() &&
                    cards->viewport()->rect().contains(cards->visualRect(selected).center()));
        QTest::mouseClick(cards->viewport(), Qt::LeftButton, Qt::NoModifier,
                          cards->visualRect(selected).center());
        QTRY_COMPARE(cards->currentIndex(), QModelIndex(selected));
        const int expandedHeight = carousel->height();
        const int cardHeight = cards->height();
        QTest::mouseClick(toggle, Qt::LeftButton);
        QTRY_VERIFY(!cards->isVisible() && toggle->isVisible());
        // Collapsing must return the card row's space to the document, not
        // just leave an empty strip at the bottom of the same height.
        QTRY_VERIFY(carousel->height() <= expandedHeight - cardHeight / 2);
        QTest::mouseClick(toggle, Qt::LeftButton);
        QTRY_VERIFY(cards->isVisible());
        QTRY_VERIFY(carousel->height() >= expandedHeight - cardHeight / 4);
        QCOMPARE(cards->currentIndex(), QModelIndex(selected));

        // Repeat the eraser round trip for a preset picked through the
        // actual search UI. Leaky can be an imported resource, so a clean
        // profile without it must exercise the bundled EX Ink instead.
        auto *brushSearch = carousel->findChild<QLineEdit *>(QStringLiteral("KritaExBrushSearch"));
        QVERIFY(brushSearch && brushSearch->isVisible());
        const auto findBrush = [&](const QString &name, Qt::MatchFlag flag) {
            const auto *model = cards->model();
            const auto matches = model->match(model->index(0, cards->modelColumn()),
                                              Qt::DisplayRole, name, 1, flag);
            return matches.isEmpty() ? QModelIndex() : matches.constFirst();
        };
        brushSearch->setFocus();
        QTest::keyClicks(brushSearch, QStringLiteral("Leaky"));
        QString brushName = QStringLiteral("Leaky");
        Qt::MatchFlag match = Qt::MatchContains;
        if (!findBrush(brushName, match).isValid()) {
            brushName = QStringLiteral("Krita EX Ink");
            match = Qt::MatchFixedString;
            brushSearch->selectAll();
            QTest::keyClicks(brushSearch, brushName);
        }
        QTRY_VERIFY(findBrush(brushName, match).isValid());
        const QPersistentModelIndex paintingCard(findBrush(brushName, match));
        const QString expectedName = paintingCard.data(Qt::DisplayRole).toString();
        cards->scrollTo(paintingCard);
        QTRY_VERIFY(cards->viewport()->rect().contains(cards->visualRect(paintingCard).center()));
        QTest::mouseClick(cards->viewport(), Qt::LeftButton, Qt::NoModifier, cards->visualRect(paintingCard).center());
        QTRY_VERIFY(resources->currentPreset() && resources->currentPreset()->name() == expectedName);
        const KisPaintOpPresetSP chosenBrush = resources->currentPreset();
        QVERIFY(chosenBrush != beforeEraser);
        resources->setSize(27.0);
        window->activateWindow();
        shortcutCanvas->setFocus(Qt::OtherFocusReason);
        QTest::keyClick(shortcutCanvas, Qt::Key_E);
        traceEraser("searched preset, active eraser");
        QTRY_VERIFY(resources->currentPreset() == keyboardEraser);
        QTRY_COMPARE(resources->size(), qreal(43.0));
        QTest::keyClick(shortcutCanvas, Qt::Key_E);
        traceEraser("searched preset, restored brush");
        QTRY_VERIFY(resources->currentPreset() == chosenBrush);
        QTRY_COMPARE(resources->size(), qreal(27.0));
        brushSearch->clear();

        {
            startupCheckpoint("Validating native Brush Settings and test strokes");
            auto *button = carousel->findChild<QToolButton *>(QStringLiteral("KritaExBrushSettingsToggle"));
            auto *panel = carousel->findChild<QWidget *>(QStringLiteral("KritaExBrushSettings"));
            QVERIFY(button && button->isVisible() && panel && !panel->isVisible());
            QTest::mouseClick(button, Qt::LeftButton);
            QTRY_VERIFY(panel->isVisible() && button->isChecked());
            const auto slider = [carousel](const char *name) {
                return carousel->findChild<QDoubleSpinBox *>(QString::fromLatin1(name));
            };
            auto *size = slider("KritaExBrushSettingsSize");
            auto *opacity = slider("KritaExBrushSettingsOpacity");
            auto *flow = slider("KritaExBrushFlow");
            auto *compactSize = slider("KritaExBrushSize");
            auto *compactOpacity = slider("KritaExBrushOpacity");
            auto *title = panel->findChild<QLabel *>(QStringLiteral("KritaExBrushSettingsPreset"));
            QVERIFY(size && opacity && flow && compactSize && compactOpacity && title);
            QCOMPARE(title->text(), expectedName);
            const auto oldOpacity = resources->opacity();
            const auto oldFlow = resources->flow();
            size->setValue(33.0);
            QTRY_COMPARE(resources->size(), qreal(33.0));
            QTRY_COMPARE(compactSize->value(), 33.0);
            compactSize->setValue(23.0);
            QTRY_COMPARE(size->value(), 23.0);
            opacity->setValue(76.0);
            QTRY_COMPARE(qRound(resources->opacity() * 100), 76);
            QTRY_COMPARE(compactOpacity->value(), 76.0);
            flow->setValue(83.0);
            QTRY_COMPARE(qRound(resources->flow() * 100), 83);
            resources->setOpacity(0.91);
            QTRY_COMPARE(opacity->value(), 91.0);

            auto *pad = panel->findChild<KisScratchPad *>(QStringLiteral("KritaExBrushTestArea"));
            auto *clearPad = panel->findChild<QToolButton *>(QStringLiteral("KritaExBrushClearTestArea"));
            QTRY_VERIFY(pad && pad->isVisible() && clearPad && clearPad->isVisible());
            QVERIFY(pad->width() >= 80 && pad->height() >= 48);
            const auto foreground = provider->foregroundColor();
            provider->setForegroundColor(KoColor(Qt::black, foreground.colorSpace()));
            const auto documentPaint = view->currentNode()->paintDevice();
            QVERIFY(documentPaint);
            const QRect canvasBounds = documentPaint->exactBounds();
            QTest::mouseClick(clearPad, Qt::LeftButton);
            const QImage blank = pad->copyScratchpadImageData();
            const QPoint penStart(pad->width() / 4, pad->height() / 2);
            QTest::mousePress(pad, Qt::LeftButton, Qt::NoModifier, penStart);
            for (int dx = 4; dx <= 36; dx += 4) {
                QTest::mouseMove(pad, penStart + QPoint(dx, dx / 6), 3);
            }
            QTest::mouseRelease(pad, Qt::LeftButton, Qt::NoModifier, penStart + QPoint(36, 6));
            QTRY_VERIFY(pad->copyScratchpadImageData() != blank);
            QCOMPARE(documentPaint->exactBounds(), canvasBounds);
            QVERIFY(captureNativeWindow(window.data(), QStringLiteral("09-brush-settings.png")));
            QTest::mouseClick(clearPad, Qt::LeftButton);
            QTRY_VERIFY(pad->copyScratchpadImageData() == blank);
            QTest::mouseClick(button, Qt::LeftButton);
            QTRY_VERIFY(!panel->isVisible() && cards->isVisible());
            resources->setSize(27.0);
            resources->setOpacity(oldOpacity);
            resources->setFlow(oldFlow);
            provider->setForegroundColor(foreground);
            startupCheckpoint("Brush Settings synced active parameters; test stroke was painted and cleared");
        }
#endif

        startupCheckpoint("Opening the Themes menu with the canvas active");
        auto *themeAction = window->actionCollection()->action(QStringLiteral("theme_menu"));
        QVERIFY(themeAction && themeAction->menu());
        const auto actions = themeAction->menu()->actions();
        QVERIFY(actions.size() >= 2);

        KConfigGroup group(KSharedConfig::openConfig(), "theme");
        startupCheckpoint("Triggering restore-default action on the active canvas");
        actions.at(1)->trigger(); // Restore the KritaEX default before the test.
        QTRY_COMPARE(group.readEntry("Theme", QString()), QStringLiteral("KritaEX Default"));
        startupCheckpoint("Default theme persisted; preparing picker");
        const QPalette original = qApp->palette();
        QVERIFY(captureNativeWindow(window.data(), QStringLiteral("02-drawing-default.png")));

#ifdef Q_OS_WIN
        // Enter from the real application menu and verify the rendered color,
        // not just the toggle state or scheduler cache.
        auto *extendedCanvas = view->canvasBase();
        QVERIFY(extendedCanvas && extendedCanvas->canvasWidget());
        auto *canvasWidget = extendedCanvas->canvasWidget();
        KisImageSP stageImage = document->image();
        KisNodeSP node = view->currentNode();
        QVERIFY(stageImage && node);
        KisPaintDeviceSP paint = node->paintDevice();
        QVERIFY(paint);

        const QRect stage = stageImage->bounds();
        // Fit-page makes the stage wider when the compact dock frees up
        // height. Use an explicit zoom with room left for the offstage mark
        // even after Qt finishes resizing following the menu transition.
        auto *controller = view->canvasController();
        QVERIFY(controller);
        controller->setZoom(KoZoomMode::ZOOM_CONSTANT, 0.5);
        const QRect mark(-35, stage.center().y() - 8, 30, 17);
        // The compact dock and the extended-canvas toggle can relayout the view.
        // Keep sampling the same image-space mark, not a stale widget coordinate.
        const auto markInWidget = [&] {
            return extendedCanvas->coordinatesConverter()->imageToWidget(QPointF(mark.center())).toPoint();
        };
        QTRY_VERIFY(canvasWidget->rect().contains(markInWidget()));

        auto *gearButton = window->findChild<QToolButton *>(QStringLiteral("KritaEXApplicationMenu"));
        QVERIFY(gearButton && gearButton->menu());
        auto *gearMenu = gearButton->menu();
        const auto popup = [&] {
            gearMenu->popup(gearButton->mapToGlobal(QPoint(0, gearButton->height())));
        };
        const auto requestedAction = [&] {
            return gearMenu->findChild<QAction *>(QStringLiteral("KritaEXExtendedCanvas"));
        };
        const auto pixel = [&] {
            const QPixmap frame = canvasWidget->grab();
            const QPoint physical = (QPointF(markInWidget()) * frame.devicePixelRatio()).toPoint();
            const QImage pixels = frame.toImage();
            return pixels.valid(physical) ? pixels.pixelColor(physical) : QColor();
        };
        const auto magentaLike = [](const QColor &color) {
            return color.isValid() && color.red() > 170 && color.green() < 85 && color.blue() > 170;
        };
        const auto cyanLike = [](const QColor &color) {
            return color.isValid() && color.red() < 95 && color.green() > 170 && color.blue() > 170;
        };

        stageImage->waitForDone();
        paint->fill(mark, KoColor(QColor(Qt::magenta), paint->colorSpace()));
        node->setDirty(mark);
        QVERIFY(!magentaLike(pixel()));
        popup();
        QTRY_VERIFY(gearMenu->isVisible());
        auto *extended = requestedAction();
        QVERIFY(extended && extended->isEnabled() && !extended->isChecked());
        QTest::mouseClick(gearMenu, Qt::LeftButton, Qt::NoModifier, gearMenu->actionGeometry(extended).center());
        QTRY_VERIFY(extendedCanvas->extendedCanvasVisible());
        QTRY_VERIFY(canvasWidget->rect().contains(markInWidget()));
        bool drewOffstageMark = false;
        auto logOffstageFailure = qScopeGuard([&] {
            if (drewOffstageMark) return;
            KoColor layerColor(paint->colorSpace());
            paint->pixel(mark.center().x(), mark.center().y(), &layerColor);
            const KisPaintDeviceSP projection = stageImage->projection();
            KoColor projectionColor(projection->colorSpace());
            projection->pixel(mark.center().x(), mark.center().y(), &projectionColor);
            const QByteArray diagnostic =
                QStringLiteral("Offstage failure: widget sample %1, painted layer %2, projection %3; mark at (%4,%5), viewport %6x%7, LOD %8, wrapping %9")
                    .arg(pixel().name(), layerColor.toQColor().name(), projectionColor.toQColor().name())
                    .arg(markInWidget().x()).arg(markInWidget().y())
                    .arg(canvasWidget->width()).arg(canvasWidget->height())
                    .arg(stageImage->currentLevelOfDetail()).arg(stageImage->wrapAroundModePermitted())
                    .toUtf8();
            startupCheckpoint(diagnostic.constData());
            captureNativeWindow(window.data(), QStringLiteral("04-extended-canvas-failure.png"));
        });
        QTRY_VERIFY(canvasWidget->rect().contains(markInWidget()) && magentaLike(pixel()));
        drewOffstageMark = true;
        QCOMPARE(stageImage->bounds(), stage);
        QVERIFY(captureNativeWindow(window.data(), QStringLiteral("04-extended-canvas.png")));

        stageImage->waitForDone();
        paint->fill(mark, KoColor(QColor(Qt::cyan), paint->colorSpace()));
        node->setDirty(mark);
        QTRY_VERIFY(cyanLike(pixel()));
        popup();
        QTRY_VERIFY(gearMenu->isVisible());
        extended = requestedAction();
        QVERIFY(extended && extended->isChecked());
        QTest::mouseClick(gearMenu, Qt::LeftButton, Qt::NoModifier, gearMenu->actionGeometry(extended).center());
        QTRY_VERIFY(!extendedCanvas->extendedCanvasVisible());
        QTRY_VERIFY(!cyanLike(pixel()));
        QCOMPARE(stageImage->bounds(), stage);

        stageImage->waitForDone();
        paint->clear(mark);
        node->setDirty(mark);
        stageImage->waitForDone();

        const auto traceDrawingLayout = [&](const char *checkpoint) {
            for (const char *name : {"mainToolBar", "editToolBar", "BrushesAndStuff", "PresetDocker",
                                     "KritaExBrushCards", "KritaExBrushTabs"}) {
                const auto *widget = window->findChild<QWidget *>(QString::fromLatin1(name));
                const QByteArray color = widget ? widget->palette().color(QPalette::Highlight).name().toLatin1() : QByteArray("-");
                std::fprintf(stderr, "Drawing layout (%s): %s visible=%d hidden=%d accent=%s\n", checkpoint, name,
                             widget ? int(widget->isVisible()) : -1, widget ? int(widget->isHidden()) : -1, color.constData());
            }
            std::fflush(stderr);
        };
        const auto drawingLayoutIsCompact = [&] {
            for (const char *name : {"mainToolBar", "editToolBar", "BrushesAndStuff", "PresetDocker"}) {
                const auto *widget = window->findChild<QWidget *>(QString::fromLatin1(name));
                if (!widget || !widget->isHidden()) return false;
            }
            return true;
        };
        const auto selectedTabPaintsAccent = [&](const QColor &accent) {
            auto *tabs = window->findChild<QTabBar *>(QStringLiteral("KritaExBrushTabs"));
            if (!tabs || !tabs->isVisible() || tabs->currentIndex() < 0) return false;
            const QRect logical = tabs->tabRect(tabs->currentIndex()).intersected(tabs->rect());
            if (logical.isEmpty()) return false;
            const QImage actual = tabs->grab(logical).toImage();
            if (actual.isNull()) return false;
            int exactMatches = 0;
            for (int y = 0; y < actual.height(); ++y) {
                for (int x = 0; x < actual.width(); ++x) {
                    if (actual.pixelColor(x, y) == accent) ++exactMatches;
                }
            }
            return exactMatches * 10 > actual.width() * actual.height();
        };
        traceDrawingLayout("before animation");
        QVERIFY(drawingLayoutIsCompact());
        QTRY_VERIFY(selectedTabPaintsAccent(original.color(QPalette::Highlight)));
        startupCheckpoint("Validating the native animation workspace and frame strip");
        auto *animation = window->actionCollection()->action(QStringLiteral("kritaex_animation_workspace"));
        QVERIFY(animation && animation->isEnabled());
        auto *timeline = window->findChild<QDockWidget *>(QStringLiteral("TimelineDocker"));
        QVERIFY(timeline);
        const bool timelineWasVisible = timeline->isVisible();
        animation->trigger();
        QTRY_VERIFY(animation->isChecked() && timeline->isVisible());
        QCOMPARE(window->dockWidgetArea(timeline), Qt::BottomDockWidgetArea);
        auto *modes = timeline->findChild<QTabBar *>(QStringLiteral("KritaEXAnimationTimelineModes"));
        auto *frames = timeline->findChild<QListView *>(QStringLiteral("KritaEXAnimationFrameCards"));
        auto *addFrame = timeline->findChild<QToolButton *>(QStringLiteral("KritaEXAnimationAddFrame"));
        QVERIFY(modes && frames && addFrame);
        const int savedTimelineMode = modes->currentIndex();
        QTest::mouseClick(modes, Qt::LeftButton, Qt::NoModifier, modes->tabRect(1).center());
        QTRY_VERIFY(frames->isVisible() && frames->model()->rowCount() > 3);
        const QModelIndex frameThree = frames->model()->index(3, 0);
        QCOMPARE(frameThree.data(Qt::DisplayRole).toInt(), 3);
        QVERIFY(!frameThree.data(Qt::UserRole).toBool());
        frames->scrollTo(frameThree);
        QTRY_VERIFY(frames->viewport()->rect().contains(frames->visualRect(frameThree).center()));
        QTest::mouseClick(frames->viewport(), Qt::LeftButton, Qt::NoModifier, frames->visualRect(frameThree).center());
        QTRY_COMPARE(stageImage->animationInterface()->currentUITime(), 3);
        QTRY_VERIFY(addFrame->isEnabled());
        QTest::mouseClick(addFrame, Qt::LeftButton);
        QTRY_VERIFY(frames->model()->index(3, 0).data(Qt::UserRole).toBool());
        QTRY_VERIFY(!addFrame->isEnabled());
        startupCheckpoint("Exercising frame-card duplicate, lock and delete actions");
        stageImage->waitForDone();
        auto *channel = paint->keyframeChannel();
        QVERIFY(channel && channel->keyframeAt(3));
        const QRect sample(stage.center() - QPoint(24, 24), QSize(48, 48));
        const KoColor sampleColor(QColor(Qt::magenta), paint->colorSpace());
        paint->fill(sample, sampleColor);
        node->setDirty(sample);
        stageImage->waitForDone();
        const auto frameContainsSample = [&](int time) {
            const auto key = channel->keyframeAt<KisRasterKeyframe>(time);
            if (!key) return false;
            KisPaintDeviceSP contents(new KisPaintDevice(paint->colorSpace()));
            key->writeFrameToDevice(contents);
            QColor value;
            contents->pixel(sample.center().x(), sample.center().y(), &value);
            return magentaLike(value) && value.alpha() == 255;
        };
        QVERIFY(frameContainsSample(3));

        const auto frameMenu = []() {
            auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
            return menu && menu->objectName() == QStringLiteral("KritaEXFrameCardMenu") ? menu : nullptr;
        };
        const auto showFrameMenu = [&](int row) {
            const QModelIndex card = frames->model()->index(row, 0);
            if (card.data(Qt::DisplayRole).toInt() != row || !card.isValid()) return false;
            frames->scrollTo(card);
            const QPoint local = frames->visualRect(card).center();
            if (!frames->viewport()->rect().contains(local)) return false;
            QContextMenuEvent event(QContextMenuEvent::Mouse, local, frames->viewport()->mapToGlobal(local));
            QApplication::sendEvent(frames->viewport(), &event);
            return true;
        };
        const auto duplicateAction = [](QMenu *menu) {
            return menu->findChild<QAction *>(QStringLiteral("KritaEXFrameDuplicateHeld"));
        };
        const auto removeAction = [](QMenu *menu) {
            return menu->findChild<QAction *>(QStringLiteral("KritaEXFrameDelete"));
        };

        QVERIFY(showFrameMenu(4));
        QTRY_VERIFY(frameMenu());
        QVERIFY(duplicateAction(frameMenu()) && duplicateAction(frameMenu())->isEnabled());
        QVERIFY(removeAction(frameMenu()) && !removeAction(frameMenu())->isEnabled());
        QTest::mouseClick(frameMenu(), Qt::LeftButton, Qt::NoModifier,
                          frameMenu()->actionGeometry(duplicateAction(frameMenu())).center());
        QTRY_VERIFY(!frameMenu());
        QTRY_VERIFY(frames->model()->index(4, 0).data(Qt::UserRole).toBool());
        stageImage->waitForDone();
        QVERIFY(frameContainsSample(4));
        QVERIFY(frameContainsSample(3));
        QVERIFY(channel->keyframeAt(3) != channel->keyframeAt(4));

        node->setUserLocked(true);
        QVERIFY(showFrameMenu(4));
        QTRY_VERIFY(frameMenu());
        QVERIFY(removeAction(frameMenu()) && !removeAction(frameMenu())->isEnabled());
        QTest::keyClick(frameMenu(), Qt::Key_Escape);
        QTRY_VERIFY(!frameMenu());
        node->setUserLocked(false);

        QVERIFY(showFrameMenu(4));
        QTRY_VERIFY(frameMenu());
        QVERIFY(duplicateAction(frameMenu()) && !duplicateAction(frameMenu())->isEnabled());
        QVERIFY(removeAction(frameMenu()) && removeAction(frameMenu())->isEnabled());
        QTest::mouseClick(frameMenu(), Qt::LeftButton, Qt::NoModifier,
                          frameMenu()->actionGeometry(removeAction(frameMenu())).center());
        QTRY_VERIFY(!frameMenu());
        QTRY_VERIFY(!frames->model()->index(4, 0).data(Qt::UserRole).toBool());
        stageImage->waitForDone();
        QVERIFY(!channel->keyframeAt(4));
        QVERIFY(frameContainsSample(3));
        stageImage->undoAdapter()->undoLastCommand();
        QTRY_VERIFY(frames->model()->index(4, 0).data(Qt::UserRole).toBool());
        stageImage->waitForDone();
        QVERIFY(frameContainsSample(4));
        startupCheckpoint("Frame-card duplicate preserved pixels; delete, undo and layer lock passed");
        startupCheckpoint("Validating compact Onion Skin controls with real raster frames");
        // Add a mark that exists only in the next frame, then return to frame 3.
        const QModelIndex frameFour = frames->model()->index(4, 0);
        frames->scrollTo(frameFour);
        QTRY_VERIFY(frames->viewport()->rect().contains(frames->visualRect(frameFour).center()));
        QTest::mouseClick(frames->viewport(), Qt::LeftButton, Qt::NoModifier, frames->visualRect(frameFour).center());
        QTRY_COMPARE(stageImage->animationInterface()->currentUITime(), 4);
        stageImage->waitForDone();
        const QRect nextMark(sample.translated(72, 0));
        paint->fill(nextMark, KoColor(QColor(Qt::cyan), paint->colorSpace()));
        node->setDirty(nextMark);
        stageImage->waitForDone();
        const QModelIndex frameThreeAgain = frames->model()->index(3, 0);
        frames->scrollTo(frameThreeAgain);
        QTRY_VERIFY(frames->viewport()->rect().contains(frames->visualRect(frameThreeAgain).center()));
        QTest::mouseClick(frames->viewport(), Qt::LeftButton, Qt::NoModifier, frames->visualRect(frameThreeAgain).center());
        QTRY_COMPARE(stageImage->animationInterface()->currentUITime(), 3);
        stageImage->waitForDone();

        auto *onion = window->findChild<QDockWidget *>(QStringLiteral("OnionSkinsDocker"));
        QVERIFY(onion);
        onion->raise();
        auto *master = onion->findChild<QCheckBox *>(QStringLiteral("KritaEXOnionEnabled"));
        auto *past = onion->findChild<QSpinBox *>(QStringLiteral("KritaEXOnionPast"));
        auto *future = onion->findChild<QSpinBox *>(QStringLiteral("KritaEXOnionFuture"));
        auto *opacity = onion->findChild<QSpinBox *>(QStringLiteral("KritaEXOnionOpacity"));
        auto *perFrame = onion->findChild<QToolButton *>(QStringLiteral("KritaEXOnionPerFrame"));
        QVERIFY(master && past && future && opacity && perFrame);
        QTRY_VERIFY(master->isVisible() && past->isVisible() && future->isVisible() && opacity->isVisible());
        QVERIFY(!perFrame->isChecked());
        QTest::mouseClick(perFrame, Qt::LeftButton);
        QVERIFY(perFrame->isChecked());
        QTest::mouseClick(perFrame, Qt::LeftButton);
        QVERIFY(!perFrame->isChecked());

        past->setValue(0);
        future->setValue(1);
        opacity->setValue(73);
        if (!master->isChecked()) QTest::keyClick(master, Qt::Key_Space);
        QTRY_VERIFY(KisImageConfig(true).onionSkinState(0));
        QTRY_VERIFY(KisImageConfig(true).onionSkinState(1));
        QTRY_VERIFY(!KisImageConfig(true).onionSkinState(-1) && !KisImageConfig(true).onionSkinState(2));
        QTRY_COMPARE(KisImageConfig(true).onionSkinOpacity(0), 186);

        const auto nextGhostAlpha = [&]() {
            KisPaintDeviceSP ghosts(new KisPaintDevice(paint->colorSpace()));
            KisOnionSkinCompositor::instance()->composite(paint, ghosts, nextMark);
            QColor value;
            if (!ghosts->pixel(nextMark.center().x(), nextMark.center().y(), &value)) return -1;
            return value.alpha();
        };
        QTRY_VERIFY(nextGhostAlpha() > 0);
        const int highGhostAlpha = nextGhostAlpha();
        opacity->setValue(20);
        QTRY_COMPARE(KisImageConfig(true).onionSkinOpacity(0), 51);
        QTRY_VERIFY(nextGhostAlpha() > 0 && nextGhostAlpha() < highGhostAlpha);
        QTest::keyClick(master, Qt::Key_Space);
        QTRY_VERIFY(!KisImageConfig(true).onionSkinState(0));
        QTRY_COMPARE(nextGhostAlpha(), 0);
        QTest::keyClick(master, Qt::Key_Space);
        QTRY_VERIFY(nextGhostAlpha() > 0);
        future->setValue(0);
        QTRY_VERIFY(!KisImageConfig(true).onionSkinState(1));
        QTRY_COMPARE(nextGhostAlpha(), 0);
        QVERIFY(captureNativeWindow(window.data(), QStringLiteral("08-onion-skin-controls.png")));
        startupCheckpoint("Onion Skin controls changed saved preferences and real next-frame ghost opacity");

        QVERIFY(captureNativeWindow(window.data(), QStringLiteral("05-animation-frame-strip.png")));
        QTest::mouseClick(modes, Qt::LeftButton, Qt::NoModifier, modes->tabRect(0).center());
        QTRY_VERIFY(!frames->isVisible());
        QCOMPARE(stageImage->animationInterface()->currentUITime(), 3);
        QVERIFY(captureNativeWindow(window.data(), QStringLiteral("06-animation-classic.png")));
        modes->setCurrentIndex(savedTimelineMode);
        animation->trigger();
        QTRY_VERIFY(!animation->isChecked());
        QTRY_COMPARE(timeline->isVisible(), timelineWasVisible);
        traceDrawingLayout("after animation restored");
        QTRY_VERIFY(drawingLayoutIsCompact());
        QCOMPARE(window->activeView(), view);
#endif

        QSignalSpy themeChanged(window.data(), &KisMainWindow::themeChanged);
        QVERIFY(themeChanged.isValid());
        const auto picker = [&window]() {
            return window ? window->findChild<QColorDialog *>(QStringLiteral("kritaExThemeColorDialog")) : nullptr;
        };
        const QColor requested(QStringLiteral("#27a6ed"));

        actions.constFirst()->trigger(); // Same menu action used by the application.
        startupCheckpoint("Waiting for color picker to open");
        QTRY_VERIFY(picker() && picker()->isVisible());
        startupCheckpoint("Picker visible; checking live preview");
        QPointer<QColorDialog> dialog(picker());
        dialog->setCurrentColor(requested);
        QTRY_COMPARE(qApp->palette().color(QPalette::Highlight), requested);
        QCOMPARE(group.readEntry("Theme", QString()), QStringLiteral("KritaEX Default"));
#ifdef Q_OS_WIN
        traceDrawingLayout("theme preview");
        QTRY_VERIFY(drawingLayoutIsCompact());
        QTRY_VERIFY(selectedTabPaintsAccent(requested));
#endif
        startupCheckpoint("Canceling preview using Escape");
        QTest::keyClick(dialog.data(), Qt::Key_Escape);
        QTRY_VERIFY(dialog.isNull());
        QTRY_COMPARE(qApp->palette(), original);
#ifdef Q_OS_WIN
        QTRY_VERIFY(selectedTabPaintsAccent(original.color(QPalette::Highlight)));
#endif
        QCOMPARE(group.readEntry("Theme", QString()), QStringLiteral("KritaEX Default"));

        actions.constFirst()->trigger();
        QTRY_VERIFY(picker() && picker()->isVisible());
        dialog = picker();
        dialog->setCurrentColor(requested);
        QTRY_COMPARE(qApp->palette().color(QPalette::Highlight), requested);

        startupCheckpoint("Second picker preview validated; preparing Apply");
        bool checkedAtFinish = false;
        connect(dialog.data(), &QDialog::finished, this, [&] {
            checkedAtFinish = true;
            QCOMPARE(group.readEntry("Theme", QString()), QStringLiteral("KritaEX Default"));
            QCOMPARE(themeChanged.size(), 0);
        });
        auto *buttons = dialog->findChild<QDialogButtonBox *>();
        QVERIFY(buttons && buttons->button(QDialogButtonBox::Ok));
        QTest::mouseClick(buttons->button(QDialogButtonBox::Ok), Qt::LeftButton);
        startupCheckpoint("Apply click returned; checking queued persistence");
        QVERIFY(checkedAtFinish);
        QTRY_VERIFY(dialog.isNull());
        QTRY_VERIFY(themeChanged.size() > 0);
        QVERIFY(window && window->isVisible());
        QCOMPARE(window->activeView(), view);
        QCOMPARE(view->document(), document);
        QCOMPARE(qApp->palette().color(QPalette::Highlight), requested);
#ifdef Q_OS_WIN
        traceDrawingLayout("theme committed");
        QTRY_VERIFY(drawingLayoutIsCompact());
        QTRY_VERIFY(selectedTabPaintsAccent(requested));
#endif
        QCOMPARE(group.readEntry("Theme", QString()), QStringLiteral("KritaEX #27a6ed"));

        QVERIFY(captureNativeWindow(window.data(), QStringLiteral("03-drawing-custom-color.png")));
        if (!qEnvironmentVariableIsSet("KRITAEX_THEME_PRESERVE_FOR_RESTART")) {
            actions.at(1)->trigger();
            QTRY_COMPARE(group.readEntry("Theme", QString()), QStringLiteral("KritaEX Default"));
        }
        group.sync();
        document->setModified(false);
        QVERIFY(window->close());
        QTRY_VERIFY(window.isNull() || !window->isVisible());


#endif
    }
};

// Let QTest and the native application parse their own separate argument lists.
int main(int argc, char *argv[])
{
    qputenv("LANGUAGE", "en");
    qputenv("NOSPLASH", "1");
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
    QStandardPaths::setTestModeEnabled(true);
    int appArgc = 1;
    char *appArgv[] = {argv[0], nullptr};

    startupCheckpoint("main: before Qt resources");
    Q_INIT_RESOURCE(krita);
    startupCheckpoint("main: before KisApplication");
    const QString instanceKey = qEnvironmentVariableIsSet("KRITAEX_THEME_VERIFY_RESTART")
        ? QStringLiteral("org.krita.KritaEX.ThemeAcceptTest.Restart")
        : QStringLiteral("org.krita.KritaEX.ThemeAcceptTest");
    KisApplication app(instanceKey, appArgc, appArgv);
    startupCheckpoint("main: after KisApplication");
    app.setApplicationName(QStringLiteral("krita"));
    const QIcon officialIcon(QStringLiteral(":/krita-ex-logo.png"));
    if (!officialIcon.isNull()) app.setWindowIcon(officialIcon);
    KisConfig(false).disableOpenGL(); // CI must not depend on the video driver.
    KisThemeAcceptTest test;
    startupCheckpoint("main: entering Qt test");
#ifdef Q_OS_WIN
    const auto handler = AddVectoredExceptionHandler(1, logAccessViolation);
#endif
    const int result = QTest::qExec(&test, argc, argv);
#ifdef Q_OS_WIN
    if (handler) RemoveVectoredExceptionHandler(handler);
#endif
    return result;
}
#include "kis_theme_accept_test.moc"
