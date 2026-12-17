// SPDX-License-Identifier: GPL-2.0-or-later

#include <QAction>
#include <QApplication>
#include <QColorDialog>
#include <QDialogButtonBox>
#include <QMenu>
#include <QPointer>
#include <QPushButton>
#include <QSignalSpy>
#include <QTest>

#include <kactioncollection.h>
#include <kconfiggroup.h>
#include <ksharedconfig.h>

#include "KisMainWindow.h"
#include "KisDocument.h"
#include "KisView.h"
#include "KisWelcomePageWidget.h"
#include "kis_config.h"
#include <KoColor.h>
#include <KoColorSpaceRegistry.h>
#include "KisPart.h"
#include <testui.h>

class KisThemeAcceptTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void testConfirmThemeFromMainWindow()
    {
#ifdef Q_OS_HAIKU
        QSKIP("The Themes menu is not supported on Haiku.");
#else
        Q_INIT_RESOURCE(krita);
        KisConfig(false).disableOpenGL(); // CI must not depend on driver capabilities.

        QPointer<KisMainWindow> window(KisPart::instance()->createMainWindow());
        QVERIFY(window);
        window->show();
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
        window->hide();
        delete window.data();
#endif
    }
};

KISTEST_MAIN(KisThemeAcceptTest)
#include "kis_theme_accept_test.moc"
