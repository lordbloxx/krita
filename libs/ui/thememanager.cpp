/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2004-08-02
 * Description : theme manager
 *
 * SPDX-FileCopyrightText: 2006-2011 Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#include "thememanager.h"
// Qt includes

#include <QStringList>
#include <QFileInfo>
#include <QFile>
#include <QApplication>
#include <QPalette>
#include <QColor>
#include <QActionGroup>
#include <QBitmap>
#include <QPainter>
#include <QPixmap>
#include <QDate>
#include <QScreen>
#include <QMenu>
#include <QMenuBar>
#include <QStatusBar>
#include <QDebug>
#include <QAction>
#include <QMessageBox>
#include <QColorDialog>
#include <QPointer>
#include <QTimer>
#include <QMap>
#include <QDir>
#include <QSaveFile>
#include <QWidget>
#include <QVariant>
#include <cmath>

// KDE includes

#include <klocalizedstring.h>
#include <kcolorscheme.h>
#include <kactioncollection.h>
#include <KoResourcePaths.h>
#include <kactionmenu.h>
#include <kconfig.h>
#include <kconfiggroup.h>

// Calligra
#include <kis_icon.h>
#include <kis_config_notifier.h>

#ifdef __APPLE__
#include <QStyle>
#endif

namespace Digikam
{


namespace {

const QColor defaultAccent(213, 39, 54);

QColor mixColor(const QColor &from, const QColor &to, qreal amount)
{
    const auto interpolate = [amount](int a, int b) {
        return qRound(a + (b - a) * amount);
    };
    return QColor(interpolate(from.red(), to.red()),
                  interpolate(from.green(), to.green()),
                  interpolate(from.blue(), to.blue()));
}

qreal luminance(const QColor &color)
{
    const auto linear = [](qreal value) {
        return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * linear(color.redF()) + 0.7152 * linear(color.greenF()) + 0.0722 * linear(color.blueF());
}

QColor readableText(const QColor &background)
{
    return luminance(background) >= 0.1791287847 ? QColor(Qt::black) : QColor(Qt::white);
}

QPalette exPalette(QPalette palette, const QColor &seed)
{
    const QColor ink(22, 19, 21);
    const QColor window = mixColor(ink, seed, 0.045);
    const QColor view = mixColor(QColor(27, 24, 26), seed, 0.04);
    const QColor button = mixColor(QColor(38, 33, 35), seed, 0.07);
    const QColor border = mixColor(QColor(70, 61, 65), seed, 0.12);
    const QColor text(248, 241, 243);
    const QColor muted(183, 169, 175);
    QColor accent = seed.toRgb();
    const qreal contrastTarget = 3.0 * (luminance(button) + 0.05) - 0.05;
    for (int step = 1; step <= 16 && luminance(accent) < contrastTarget; ++step) {
        accent = mixColor(seed, QColor(Qt::white), step / 16.0);
    }
    const QColor link = mixColor(accent, QColor(Qt::white), 0.32);
    const QColor selectedText = readableText(accent);

    for (const auto group : {QPalette::Active, QPalette::Inactive, QPalette::Disabled}) {
        const QColor foreground = group == QPalette::Disabled ? muted : text;
        palette.setColor(group, QPalette::Window, window);
        palette.setColor(group, QPalette::WindowText, foreground);
        palette.setColor(group, QPalette::Base, view);
        palette.setColor(group, QPalette::AlternateBase, mixColor(view, button, 0.5));
        palette.setColor(group, QPalette::Text, foreground);
        palette.setColor(group, QPalette::PlaceholderText, muted);
        palette.setColor(group, QPalette::Button, button);
        palette.setColor(group, QPalette::ButtonText, foreground);
        palette.setColor(group, QPalette::Highlight, accent);
        palette.setColor(group, QPalette::HighlightedText, selectedText);
        palette.setColor(group, QPalette::ToolTipBase, button);
        palette.setColor(group, QPalette::ToolTipText, text);
        palette.setColor(group, QPalette::Light, mixColor(button, text, 0.26));
        palette.setColor(group, QPalette::Midlight, mixColor(button, text, 0.16));
        palette.setColor(group, QPalette::Mid, border);
        palette.setColor(group, QPalette::Dark, ink);
        palette.setColor(group, QPalette::Shadow, QColor(11, 9, 11));
        palette.setColor(group, QPalette::Link, link);
        palette.setColor(group, QPalette::LinkVisited, link);
    }
    return palette;
}

QColor normalizeSeed(const QColor &color)
{
    return QColor(color.red(), color.green(), color.blue());
}

void traceColorCommit(const char *stage)
{
    if (qEnvironmentVariableIntValue("KRITAEX_THEME_TRACE") == 1) {
        qInfo().noquote() << "[KritaEX theme]" << stage;
    }
}

} // namespace

class ThemeManager::ThemeManagerPriv
{
public:

    ThemeManagerPriv()
        : themeMenuActionGroup(0)
        , themeMenuAction(0)
    {
    }

    QString                currentThemeName;
    QMap<QString, QString> themeMap;
    QPointer<QColorDialog> colorDialog;
    bool colorCommitPending = false;
    QPointer<QMenu> savedThemeMenu;
    QColor activeAccent;

    QActionGroup*          themeMenuActionGroup;
    KActionMenu*           themeMenuAction;
};

ThemeManager::ThemeManager(const QString &theme, QObject *parent)
    : QObject(parent)
    , d(new ThemeManagerPriv)
{
    //qDebug() << "Creating theme manager with theme" << theme;
    d->currentThemeName = theme.isEmpty() ? defaultThemeName() : theme;
    populateThemeMap();
}

ThemeManager::~ThemeManager()
{
    delete d;
}

QString ThemeManager::defaultThemeName()
{
    return QStringLiteral("KritaEX Default");
}

QString ThemeManager::currentThemeName() const
{
    return d->currentThemeName;
}

void ThemeManager::setCurrentTheme(const QString &name)
{
    QString selected = name;
    if (selected != defaultThemeName() && selected != QStringLiteral("System") && !d->themeMap.contains(selected)) {
        // Another document window may have saved a scheme since this menu was built.
        populateThemeMap();
        if (!d->themeMap.contains(selected)) selected = defaultThemeName();
        else addSavedThemeAction(selected);
    }

    d->currentThemeName = selected;
    if (d->themeMenuActionGroup) {
        for (QAction *action : d->themeMenuActionGroup->actions()) {
            if (action->data().toString() == selected) {
                action->setChecked(true);
                break;
            }
        }
    }
    slotChangePalette();
}

void ThemeManager::slotChangePalette()
{
    if (currentThemeName() == QStringLiteral("System")) {
        d->activeAccent = QColor();
        KisIconUtils::clearIconCache();
        qApp->setProperty("KDE_COLOR_SCHEME_PATH", QVariant());
        qApp->setPalette(QPalette());
        Q_EMIT signalThemeChanged();
        return;
    }

    //qDebug() << "slotChangePalette" << sender();

    // We must clear the icon cache before the palette is changed. That way
    // The widgets can change the icons properly when they receive the
    // PaletteChange event if needed.
    KisIconUtils::clearIconCache();

    const QString theme = currentThemeName();
    const QString filename = d->themeMap.value(theme);
    if (theme == defaultThemeName()) {
        d->activeAccent = defaultAccent;
    } else {
        const auto config = KSharedConfig::openConfig(filename);
        const KConfigGroup metadata(config, "KritaEX");
        d->activeAccent = QColor(metadata.readEntry("Accent", QString()));
    }
    if (d->activeAccent.isValid()) {
        const QPointer<ThemeManager> guard(this);
        const QPalette palette = exPalette(qApp->palette(), d->activeAccent);
        traceColorCommit("palette update");
        qApp->setProperty("KDE_COLOR_SCHEME_PATH", filename.isEmpty() ? QVariant() : QVariant(filename));
        if (!guard) return;
        // If the last live preview already applied this palette, don't dispatch it twice.
        if (qApp->palette() != palette) qApp->setPalette(palette);
        if (!guard) return;
        traceColorCommit("notify theme observers");
        KisConfigNotifier::instance()->notifyColorThemeChanged(filename);
        if (!guard) return;
        traceColorCommit("queue main window refresh");
        Q_EMIT signalThemeChanged();
        return;
    }
    KSharedConfigPtr config = KSharedConfig::openConfig(filename);

    QPalette palette               = qApp->palette();
    QPalette::ColorGroup states[3] = { QPalette::Active, QPalette::Inactive, QPalette::Disabled };
    // TT thinks tooltips shouldn't use active, so we use our active colors for all states
    KColorScheme schemeTooltip(QPalette::Active, KColorScheme::Tooltip, config);

    for ( int i = 0; i < 3 ; ++i ) {

        QPalette::ColorGroup state = states[i];
        KColorScheme schemeView(state,      KColorScheme::View,      config);
        KColorScheme schemeWindow(state,    KColorScheme::Window,    config);
        KColorScheme schemeButton(state,    KColorScheme::Button,    config);
        KColorScheme schemeSelection(state, KColorScheme::Selection, config);

        palette.setBrush(state, QPalette::WindowText,      schemeWindow.foreground());
        palette.setBrush(state, QPalette::Window,          schemeWindow.background());
        palette.setBrush(state, QPalette::Base,            schemeView.background());
        palette.setBrush(state, QPalette::Text,            schemeView.foreground());
        palette.setBrush(state, QPalette::Button,          schemeButton.background());
        palette.setBrush(state, QPalette::ButtonText,      schemeButton.foreground());
        palette.setBrush(state, QPalette::Highlight,       schemeSelection.background());
        palette.setBrush(state, QPalette::HighlightedText, schemeSelection.foreground());
        palette.setBrush(state, QPalette::ToolTipBase,     schemeTooltip.background());
        palette.setBrush(state, QPalette::ToolTipText,     schemeTooltip.foreground());
        palette.setBrush(state, QPalette::PlaceholderText, schemeView.foreground(KColorScheme::InactiveText));

        palette.setColor(state, QPalette::Light,           schemeWindow.shade(KColorScheme::LightShade));
        palette.setColor(state, QPalette::Midlight,        schemeWindow.shade(KColorScheme::MidlightShade));
        palette.setColor(state, QPalette::Mid,             schemeWindow.shade(KColorScheme::MidShade));
        palette.setColor(state, QPalette::Dark,            schemeWindow.shade(KColorScheme::DarkShade));
        palette.setColor(state, QPalette::Shadow,          schemeWindow.shade(KColorScheme::ShadowShade));

        palette.setBrush(state, QPalette::AlternateBase,   schemeView.background(KColorScheme::AlternateBackground));
        palette.setBrush(state, QPalette::Link,            schemeView.foreground(KColorScheme::LinkText));
        palette.setBrush(state, QPalette::LinkVisited,     schemeView.foreground(KColorScheme::VisitedText));
    }
    
    //qDebug() << ">>>>>>>>>>>>>>>>>> going to set palette on app" << theme;
    // hint for the style to synchronize the color scheme with the window manager/compositor
    qApp->setProperty("KDE_COLOR_SCHEME_PATH", filename);
    qApp->setPalette(palette);
    KisConfigNotifier::instance()->notifyColorThemeChanged(filename);

    Q_EMIT signalThemeChanged();
}

void ThemeManager::setThemeMenuAction(KActionMenu* const action)
{
    d->themeMenuAction = action;
    populateThemeMenu();
}

void ThemeManager::registerThemeActions(KisKActionCollection *actionCollection)
{
    if (!d->themeMenuAction) return;
    actionCollection->addAction("theme_menu", d->themeMenuAction);
}

void ThemeManager::populateThemeMenu()
{
    if (!d->themeMenuAction) return;

    QMenu *menu = d->themeMenuAction->menu();
    menu->clear();
    delete d->themeMenuActionGroup;

    d->themeMenuActionGroup = new QActionGroup(d->themeMenuAction);
    connect(d->themeMenuActionGroup, &QActionGroup::triggered, this, [this](QAction *action) {
        setCurrentTheme(action->data().toString());
    });

    QAction *customize = menu->addAction(i18n("Choose Theme Color…"));
    connect(customize, &QAction::triggered, this, &ThemeManager::customizeColors, Qt::QueuedConnection);

    QAction *reset = new QAction(i18n("Restore KritaEX Default Theme"), d->themeMenuActionGroup);
    reset->setData(defaultThemeName());
    reset->setCheckable(true);
    reset->setChecked(currentThemeName() == defaultThemeName());
    menu->addAction(reset);

    d->savedThemeMenu = menu->addMenu(i18n("Saved and Classic Themes"));
    for (const QString &name : d->themeMap.keys()) {
        if (name != defaultThemeName()) addSavedThemeAction(name);
    }
#ifdef Q_OS_MAC
    addSavedThemeAction(QStringLiteral("System"));
#endif
}

void ThemeManager::addSavedThemeAction(const QString &name)
{
    if (!d->savedThemeMenu || !d->themeMenuActionGroup) return;
    for (QAction *action : d->themeMenuActionGroup->actions()) {
        if (action->data().toString() == name) return;
    }

    auto *action = new QAction(name, d->themeMenuActionGroup);
    action->setData(name);
    const QString filename = d->themeMap.value(name);
    if (!filename.isEmpty()) action->setIcon(createSchemePreviewIcon(KSharedConfig::openConfig(filename)));
    action->setCheckable(true);
    action->setChecked(currentThemeName() == name);
    d->savedThemeMenu->addAction(action);
}

void ThemeManager::customizeColors()
{
    if (d->colorCommitPending) return;
    if (d->colorDialog) {
        d->colorDialog->raise();
        d->colorDialog->activateWindow();
        return;
    }

    // The menu popup may be closed by the time this queued action executes.
    // Use the stable owner; avoid native dialogs and nested exec() loops.
    QWidget *owner = qobject_cast<QWidget *>(parent());
    if (!owner) return;
    const QPalette original = qApp->palette();
    const QColor initial = d->activeAccent.isValid() ? d->activeAccent : original.color(QPalette::Highlight);
    auto *dialog = new QColorDialog(initial, owner);
    d->colorDialog = dialog;
    dialog->setObjectName(QStringLiteral("kritaExThemeColorDialog"));
    dialog->setWindowTitle(i18n("Choose Theme Color"));
    dialog->setOption(QColorDialog::DontUseNativeDialog);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowModality(Qt::ApplicationModal);

    // Coalesce drag events to one palette update per frame; no writes or
    // action regeneration during live preview.
    auto *previewTimer = new QTimer(dialog);
    previewTimer->setSingleShot(true);
    previewTimer->setInterval(16);
    connect(dialog, &QColorDialog::currentColorChanged, previewTimer, [previewTimer](const QColor &) {
        if (!previewTimer->isActive()) previewTimer->start();
    });
    connect(previewTimer, &QTimer::timeout, this, [this, dialog, original]() {
        const QColor color = dialog->currentColor();
        if (color.isValid()) {
            const QPointer<ThemeManager> guard(this);
            qApp->setPalette(exPalette(original, normalizeSeed(color)));
            if (guard) Q_EMIT signalThemePreviewChanged();
        }
    });
    connect(dialog, &QDialog::finished, this, [this, dialog, previewTimer, original](int result) {
        previewTimer->stop();
        const QColor seed = dialog->selectedColor();
        const bool accepted = result == QDialog::Accepted && seed.isValid();
        d->colorCommitPending = true;
        traceColorCommit(accepted ? "picker accepted" : "picker canceled");

        // QColorDialog::done is still unwinding at finished(). Wait until the
        // window has actually been destroyed, then deliver the value-only
        // transaction on the event loop. No file/menu/palette work runs from done().
        connect(dialog, &QObject::destroyed, this, [this, accepted, seed, original]() {
            d->colorCommitPending = false;
            const QPointer<ThemeManager> guard(this);
            traceColorCommit("picker destroyed");
            if (accepted && saveCustomColors(normalizeSeed(seed))) return;
            if (!guard) return;

            if (qApp->palette() != original) qApp->setPalette(original);
            if (!guard) return;
            Q_EMIT signalThemePreviewChanged();
            if (!guard || !accepted) return;

            auto *warning = new QMessageBox(QMessageBox::Warning, i18n("Customize Theme Colors"),
                                            i18n("Could not save the custom color theme."), QMessageBox::Ok,
                                            qobject_cast<QWidget *>(parent()));
            warning->setAttribute(Qt::WA_DeleteOnClose);
            warning->open();
        }, Qt::QueuedConnection);
    });
    dialog->show();
}

bool ThemeManager::saveCustomColors(const QColor &seed)
{
    const QString name = QStringLiteral("KritaEX %1").arg(seed.name());
    const QDir dir(KoResourcePaths::getAppDataLocation());
    const QString path = dir.filePath(QStringLiteral("color-schemes/KritaEX-%1.colors").arg(seed.name().mid(1)));
    const QPalette palette = exPalette(qApp->palette(), seed);
    // In QStringBuilder builds, an auto return of a + b would retain
    // references to temporary QByteArrays from number(), past the return.
    const auto rgb = [](const QColor &c) -> QByteArray {
        QByteArray value = QByteArray::number(c.red());
        value.append(',').append(QByteArray::number(c.green()));
        value.append(',').append(QByteArray::number(c.blue()));
        return value;
    };

    // Keep an ordinary KDE .colors file for previews and backwards compatibility.
    QByteArray data("[General]\nName=");
    const QByteArray utf8Name = name.toUtf8();
    data.append(utf8Name).append("\nColorScheme=").append(utf8Name);
    data.append("\n\n[KritaEX]\nAccent=").append(seed.name().toLatin1()).append('\n');
    const QByteArray accent = rgb(palette.highlight().color());
    const auto section = [&](const char *role, QPalette::ColorRole backgroundRole, QPalette::ColorRole foregroundRole) {
        const QByteArray background = rgb(palette.color(QPalette::Active, backgroundRole));
        const QByteArray foreground = rgb(palette.color(QPalette::Active, foregroundRole));
        data.append("\n[Colors:").append(role).append("]\nBackgroundNormal=").append(background);
        data.append("\nBackgroundAlternate=").append(background).append("\nForegroundNormal=").append(foreground);
        data.append("\nForegroundInactive=").append(foreground).append("\nDecorationFocus=").append(accent);
        data.append("\nDecorationHover=").append(accent).append('\n');
    };
    section("Window", QPalette::Window, QPalette::WindowText);
    section("Complementary", QPalette::Window, QPalette::WindowText);
    section("View", QPalette::Base, QPalette::Text);
    section("Button", QPalette::Button, QPalette::ButtonText);
    section("Tooltip", QPalette::ToolTipBase, QPalette::ToolTipText);
    section("Selection", QPalette::Highlight, QPalette::HighlightedText);

    traceColorCommit("write color scheme");
    QSaveFile file(path);
    if (!dir.mkpath(QStringLiteral("color-schemes")) || !file.open(QIODevice::WriteOnly)
        || file.write(data) != data.size() || !file.commit()) {
        traceColorCommit("color scheme write failed");
        return false;
    }
    if (d->themeMap.contains(name)) KSharedConfig::openConfig(path)->reparseConfiguration();
    d->themeMap.insert(name, path);
    const QPointer<ThemeManager> guard(this);
    traceColorCommit("register saved theme menu entry");
    addSavedThemeAction(name);
    if (guard) setCurrentTheme(name);
    traceColorCommit("commit transaction returned");
    return true;
}

QPixmap ThemeManager::createSchemePreviewIcon(const KSharedConfigPtr& config)
{
    // code taken from kdebase/workspace/kcontrol/colors/colorscm.cpp
    const uchar bits1[] = { 0xff, 0xff, 0xff, 0x2c, 0x16, 0x0b };
    const uchar bits2[] = { 0x68, 0x34, 0x1a, 0xff, 0xff, 0xff };
    const QSize bitsSize(24, 2);
    const QBitmap b1    = QBitmap::fromData(bitsSize, bits1);
    const QBitmap b2    = QBitmap::fromData(bitsSize, bits2);

    QPixmap pixmap(23, 16);
    pixmap.fill(Qt::black); // FIXME use some color other than black for borders?

    KConfigGroup group(config, "WM");
    QPainter p(&pixmap);
    KColorScheme windowScheme(QPalette::Active, KColorScheme::Window, config);
    p.fillRect(1,  1, 7, 7, windowScheme.background());
    p.fillRect(2,  2, 5, 2, QBrush(windowScheme.foreground().color(), b1));

    KColorScheme buttonScheme(QPalette::Active, KColorScheme::Button, config);
    p.fillRect(8,  1, 7, 7, buttonScheme.background());
    p.fillRect(9,  2, 5, 2, QBrush(buttonScheme.foreground().color(), b1));

    p.fillRect(15,  1, 7, 7, group.readEntry("activeBackground", QColor(96, 148, 207)));
    p.fillRect(16,  2, 5, 2, QBrush(group.readEntry("activeForeground", QColor(255, 255, 255)), b1));

    KColorScheme viewScheme(QPalette::Active, KColorScheme::View, config);
    p.fillRect(1,  8, 7, 7, viewScheme.background());
    p.fillRect(2, 12, 5, 2, QBrush(viewScheme.foreground().color(), b2));

    KColorScheme selectionScheme(QPalette::Active, KColorScheme::Selection, config);
    p.fillRect(8,  8, 7, 7, selectionScheme.background());
    p.fillRect(9, 12, 5, 2, QBrush(selectionScheme.foreground().color(), b2));

    p.fillRect(15,  8, 7, 7, group.readEntry("inactiveBackground", QColor(224, 223, 222)));
    p.fillRect(16, 12, 5, 2, QBrush(group.readEntry("inactiveForeground", QColor(20, 19, 18)), b2));

    p.end();
    return pixmap;
}

void ThemeManager::populateThemeMap()
{
    QStringList schemeFiles = KoResourcePaths::findAllAssets("data", "color-schemes/*.colors");
    schemeFiles += KoResourcePaths::findAllAssets("genericdata", "color-schemes/*.colors");
    
    for (int i = 0; i < schemeFiles.size(); ++i) {
        const QString filename  = schemeFiles.at(i);
        const QFileInfo info(filename);
        KSharedConfigPtr config = KSharedConfig::openConfig(filename);
        KConfigGroup group(config, "General");
        const QString name = group.readEntry("Name", info.completeBaseName());
        d->themeMap.insert(name, filename);
    }


}

}  // namespace Digikam
