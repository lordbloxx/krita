// SPDX-License-Identifier: GPL-2.0-or-later

#include <QAction>
#include <QApplication>
#include <QColorDialog>
#include <QFile>
#include <QDialogButtonBox>
#include <QMenu>
#include <QPointer>
#include <QPushButton>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTest>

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
        actions.at(1)->trigger(); // Restore the KritaEX default before the test.
        QTRY_COMPARE(group.readEntry("Theme", QString()), QStringLiteral("KritaEX Default"));
        const QPalette original = qApp->palette();

        QSignalSpy themeChanged(window.data(), &KisMainWindow::themeChanged);
        QVERIFY(themeChanged.isValid());
        const auto picker = [&window]() {
            return window ? window->findChild<QColorDialog *>(QStringLiteral("kritaExThemeColorDialog")) : nullptr;
        };
        const QColor requested(QStringLiteral("#27a6ed"));

        actions.constFirst()->trigger(); // Same menu action used by the application.
        QTRY_VERIFY(picker() && picker()->isVisible());
        QPointer<QColorDialog> dialog(picker());
        dialog->setCurrentColor(requested);
        QTRY_COMPARE(qApp->palette().color(QPalette::Highlight), requested);
        QCOMPARE(group.readEntry("Theme", QString()), QStringLiteral("KritaEX Default"));
        QTest::keyClick(dialog.data(), Qt::Key_Escape);
        QTRY_VERIFY(dialog.isNull());
        QTRY_COMPARE(qApp->palette(), original);
        QCOMPARE(group.readEntry("Theme", QString()), QStringLiteral("KritaEX Default"));

        actions.constFirst()->trigger();
        QTRY_VERIFY(picker() && picker()->isVisible());
        dialog = picker();
        dialog->setCurrentColor(requested);
        QTRY_COMPARE(qApp->palette().color(QPalette::Highlight), requested);

        bool checkedAtFinish = false;
        connect(dialog.data(), &QDialog::finished, this, [&] {
            checkedAtFinish = true;
            QCOMPARE(group.readEntry("Theme", QString()), QStringLiteral("KritaEX Default"));
            QCOMPARE(themeChanged.size(), 0);
        });
        auto *buttons = dialog->findChild<QDialogButtonBox *>();
        QVERIFY(buttons && buttons->button(QDialogButtonBox::Ok));
        QTest::mouseClick(buttons->button(QDialogButtonBox::Ok), Qt::LeftButton);
        QVERIFY(checkedAtFinish);
        QTRY_VERIFY(dialog.isNull());
        QTRY_VERIFY(themeChanged.size() > 0);
        QVERIFY(window && window->isVisible());
        QCOMPARE(window->activeView(), view);
        QCOMPARE(view->document(), document);
        QCOMPARE(qApp->palette().color(QPalette::Highlight), requested);
        QCOMPARE(group.readEntry("Theme", QString()), QStringLiteral("KritaEX #27a6ed"));

        actions.at(1)->trigger();
        QTRY_COMPARE(group.readEntry("Theme", QString()), QStringLiteral("KritaEX Default"));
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
    KisApplication app(QStringLiteral("org.krita.KritaEX.ThemeAcceptTest"), appArgc, appArgv);
    startupCheckpoint("main: after KisApplication");
    app.setApplicationName(QStringLiteral("krita"));
    KisConfig(false).disableOpenGL(); // CI must not depend on the video driver.
    KisThemeAcceptTest test;
    startupCheckpoint("main: entering Qt test");
    return QTest::qExec(&test, argc, argv);
}
#include "kis_theme_accept_test.moc"
