// SPDX-License-Identifier: GPL-2.0-or-later

#include <QAction>
#include <QApplication>
#include <QColorDialog>
#include <QFile>
#include <QDialogButtonBox>
#include <QDir>
#include <QDockWidget>
#include <QIcon>
#include <QListView>
#include <QToolButton>
#include <QToolBar>
#include <QTabBar>
#include <QDoubleSpinBox>
#include <QComboBox>
#include <QPixmap>
#include <QMenu>
#include <QPointer>
#include <QPushButton>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTest>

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
#include "KisViewManager.h"
#include "KisResourceServerProvider.h"
#include "kis_paintop_box.h"
#include "kis_canvas_resource_provider.h"
#include <brushengine/kis_paintop_preset.h>
#include <KoCompositeOpRegistry.h>
#include "KisWelcomePageWidget.h"
#include <QTimer>
#include "kis_config.h"
#include <KoColor.h>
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
        QVERIFY(welcome->findChild<QWidget *>(QStringLiteral("exHomeSidebar")));
        QVERIFY(captureNativeWindow(window.data(), QStringLiteral("01-welcome.png")));
        {
            bool presetVerified = false;
            bool captured = false;
            QTimer probe;
            probe.setInterval(100);
            connect(&probe, &QTimer::timeout, window.data(), [&] {
                auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                if (!dialog) return;
                probe.stop();
                auto *fullHd = dialog->findChild<QPushButton *>(QStringLiteral("KritaEXPreset1"));
                if (fullHd && fullHd->isVisible()) {
                    QTest::mouseClick(fullHd, Qt::LeftButton);
                    auto *width = dialog->findChild<QDoubleSpinBox *>(QStringLiteral("doubleWidth"));
                    auto *height = dialog->findChild<QDoubleSpinBox *>(QStringLiteral("doubleHeight"));
                    presetVerified = width && height && width->value() == 1920.0 && height->value() == 1080.0;
                    captured = captureNativeWindow(dialog, QStringLiteral("04-new-document.png"));
                }
                dialog->reject();
            });
            probe.start();
            window->slotFileNew();
            probe.stop();
            QVERIFY(presetVerified && captured);
        }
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
        startupCheckpoint("Checking E eraser and return to the previous brush");
        auto *provider = view->viewManager()->canvasResourceProvider();
        auto *paintBox = view->viewManager()->paintOpBox();
        QVERIFY(provider && paintBox);
        auto *erase = window->actionCollection()->action(QStringLiteral("erase_action"));
        QVERIFY(erase);
        const auto brush = KisResourceServerProvider::instance()->paintOpPresetServer()->resource(
            "", "", QStringLiteral("b) Basic-5 Size Opacity"));
        QVERIFY(brush && brush->valid());
        paintBox->restoreResource(brush);
        QTRY_VERIFY(provider->currentPreset() == brush);
        provider->setEraserMode(false);
        provider->setSize(37.0);
        for (int cycle = 0; cycle < 2; ++cycle) {
            erase->trigger(); // The same QAction invoked by the E shortcut.
            QTRY_VERIFY(provider->currentPreset() != brush);
            QTRY_VERIFY(provider->currentCompositeOp() == COMPOSITE_ERASE);
            QTRY_VERIFY(erase->isChecked());
            // A duplicate pen notification must not discard the saved brush.
            paintBox->slotInputDeviceChanged(KoInputDevice::invalid());
            QTRY_VERIFY(provider->currentCompositeOp() == COMPOSITE_ERASE);
            provider->setSize(19.0);
            erase->trigger();
            QTRY_VERIFY(provider->currentPreset() == brush);
            QTRY_VERIFY(provider->currentCompositeOp() != COMPOSITE_ERASE);
            QTRY_VERIFY(!provider->eraserMode() && !erase->isChecked());
            QTRY_VERIFY(qAbs(provider->size() - 37.0) < 0.01);
        }

        auto *workspace = window->findChild<QAction *>(QStringLiteral("KritaEXDrawingWorkspace"));
        QVERIFY(workspace);
        workspace->trigger();
        auto *carousel = window->findChild<QDockWidget *>(QStringLiteral("KritaExBrushStrip"));
        QVERIFY(carousel);
        QTRY_VERIFY(carousel->isVisible());
        QCOMPARE(window->dockWidgetArea(carousel), Qt::BottomDockWidgetArea);
        auto *legacyToolbar = window->findChild<QToolBar *>(QStringLiteral("mainToolBar"));
        QVERIFY(legacyToolbar);
        QTRY_VERIFY(legacyToolbar->isHidden());
        auto *exToolbar = window->findChild<QToolBar *>(QStringLiteral("KritaEXChrome"));
        QVERIFY(exToolbar && exToolbar->isVisible());
        auto *headerTabs = exToolbar->findChild<QTabBar *>(QStringLiteral("KritaEXHeaderTabs"));
        QVERIFY(headerTabs);
        QTRY_COMPARE(headerTabs->count(), 1);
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
        QTest::mouseClick(toggle, Qt::LeftButton);
        QTRY_VERIFY(!cards->isVisible() && toggle->isVisible());
        QTest::mouseClick(toggle, Qt::LeftButton);
        QTRY_VERIFY(cards->isVisible());
        QCOMPARE(cards->currentIndex(), QModelIndex(selected));
        auto *animator = window->actionCollection()->action(QStringLiteral("kritaex_animation_workspace"));
        QVERIFY(animator);
        animator->trigger();
        auto *timeline = window->findChild<QDockWidget *>(QStringLiteral("TimelineDocker"));
        QVERIFY(timeline);
        QTRY_VERIFY(timeline->isVisible());
        QVERIFY(captureNativeWindow(window.data(), QStringLiteral("05-animator.png")));
        animator->trigger();
        QTRY_VERIFY(carousel->isVisible());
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
        startupCheckpoint("Canceling preview using Escape");
        QTest::keyClick(dialog.data(), Qt::Key_Escape);
        QTRY_VERIFY(dialog.isNull());
        QTRY_COMPARE(qApp->palette(), original);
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
        QCOMPARE(group.readEntry("Theme", QString()), QStringLiteral("KritaEX #27a6ed"));

        if (!qEnvironmentVariableIsSet("KRITAEX_THEME_PRESERVE_FOR_RESTART")) {
            actions.at(1)->trigger();
            QTRY_COMPARE(group.readEntry("Theme", QString()), QStringLiteral("KritaEX Default"));
        }
        QVERIFY(captureNativeWindow(window.data(), QStringLiteral("03-drawing-custom-color.png")));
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
