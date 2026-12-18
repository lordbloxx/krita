// SPDX-License-Identifier: GPL-2.0-or-later

#include <QAction>
#include <QApplication>
#include <QColorDialog>
#include <QFile>
#include <QDialogButtonBox>
#include <QMenu>
#include <QPointer>
#include <QProcess>
#include <QProcessEnvironment>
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
#include "KisWelcomePageWidget.h"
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
        auto *document = KisPart::instance()->createDocument();
        QVERIFY(document->newImage(QStringLiteral("Theme regression"), 64, 64,
                                   KoColorSpaceRegistry::instance()->rgb8(), KoColor(),
                                   KisConfig::CANVAS_COLOR, 1, QString(), 96));
        KisPart::instance()->addDocument(document);
        KisView *view = window->addViewAndNotifyLoadingCompleted(document);
        QVERIFY(view);
        QTRY_VERIFY(!welcome->isVisible());
        QTRY_COMPARE(window->activeView(), view);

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

        group.sync();
        document->setModified(false);
        QVERIFY(window->close());
        QTRY_VERIFY(window.isNull() || !window->isVisible());

        // Same native runtime and test profile, but a fresh process which
        // must read the persisted scheme rather than reuse a Qt palette.
        startupCheckpoint("Launching a fresh application process");
        QProcess restart;
        auto restartEnvironment = QProcessEnvironment::systemEnvironment();
        restartEnvironment.insert(QStringLiteral("KRITAEX_THEME_VERIFY_RESTART"), QStringLiteral("1"));
        restart.setProcessEnvironment(restartEnvironment);
        restart.setProcessChannelMode(QProcess::MergedChannels);
        restart.start(QCoreApplication::applicationFilePath(), {QStringLiteral("-v1")});
        QVERIFY2(restart.waitForStarted(), qPrintable(restart.errorString()));
        QVERIFY2(restart.waitForFinished(100000), qPrintable(restart.errorString()));
        const QByteArray result = restart.readAll();
        QVERIFY2(restart.exitStatus() == QProcess::NormalExit && restart.exitCode() == 0, result.constData());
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
