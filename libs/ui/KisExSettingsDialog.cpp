// SPDX-License-Identifier: GPL-2.0-or-later
#include "KisExSettingsDialog.h"
#include "kis_config.h"

#include <QAction>
#include <QCheckBox>
#include <QColorDialog>
#include <QColor>
#include <QFont>
#include <QIcon>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPixmap>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <klocalizedstring.h>

void showKisExSettings(QWidget *parent, QAction *advanced, QAction *shortcuts,
                       QAction *about, const std::function<void()> &applied)
{
    QDialog dialog(parent);
    dialog.setObjectName(QStringLiteral("KritaEXSettings"));
    dialog.setWindowTitle(i18n("KritaEX Settings"));
    dialog.setWindowModality(Qt::WindowModal);
    dialog.resize(680, 470);
    auto *outer = new QVBoxLayout(&dialog);
    outer->setContentsMargins(14, 14, 14, 12);
    outer->setSpacing(10);
    auto *body = new QHBoxLayout;
    auto *categories = new QListWidget(&dialog);
    categories->setObjectName(QStringLiteral("KritaEXSettingsCategories"));
    categories->setMaximumWidth(160);
    categories->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *pages = new QStackedWidget(&dialog);
    body->addWidget(categories);
    body->addWidget(pages, 1);
    outer->addLayout(body, 1);

    const auto makePage = [&](const QString &name) {
        categories->addItem(name);
        auto *scroll = new QScrollArea(pages);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidgetResizable(true);
        auto *panel = new QWidget(scroll);
        auto *column = new QVBoxLayout(panel);
        auto *title = new QLabel(name, panel);
        QFont font = title->font();
        font.setBold(true);
        font.setPointSizeF(qMax(12.0, font.pointSizeF() * 1.25));
        title->setFont(font);
        column->addWidget(title);
        auto *form = new QFormLayout;
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        form->setRowWrapPolicy(QFormLayout::WrapLongRows);
        form->setSpacing(12);
        column->addLayout(form);
        column->addStretch();
        scroll->setWidget(panel);
        pages->addWidget(scroll);
        return form;
    };
    const auto check = [&](QFormLayout *page, const QString &label) {
        auto *box = new QCheckBox(label, &dialog);
        page->addRow(box);
        return box;
    };
    const auto note = [&](QFormLayout *page, const QString &message) {
        auto *label = new QLabel(message, &dialog);
        label->setWordWrap(true);
        page->addRow(label);
    };
    QPointer<QAction> requested;
    const auto link = [&](QFormLayout *page, QAction *action, const QString &label) {
        if (!action) return;
        auto *button = new QPushButton(label, &dialog);
        button->setEnabled(action->isEnabled());
        page->addRow(button);
        QObject::connect(button, &QPushButton::clicked, &dialog, [&, action] {
            requested = action;
            dialog.reject();
        });
    };

    auto *general = makePage(i18n("General"));
    auto *session = check(general, i18n("Save session on exit"));
    auto *discord = check(general, i18n("Show activity in Discord"));
    discord->setObjectName(QStringLiteral("KritaEXDiscordEnabled"));
#ifndef Q_OS_WIN
    discord->setEnabled(false);
#endif
    note(general, i18n("Discord is optional and shares only the application version and workspace, never document names."));

    auto *appearance = makePage(i18n("Appearance"));
    auto *accentButton = new QPushButton(&dialog);
    accentButton->setObjectName(QStringLiteral("KritaEXAccentButton"));
    appearance->addRow(i18n("Accent color"), accentButton);
    QColor accent;
    const auto updateAccent = [&] {
        QPixmap swatch(22, 16);
        swatch.fill(accent);
        accentButton->setIcon(QIcon(swatch));
        accentButton->setText(accent.name().toUpper());
    };
    QObject::connect(accentButton, &QPushButton::clicked, &dialog, [&] {
        const QColor color = QColorDialog::getColor(accent, &dialog, i18n("Accent color"), QColorDialog::DontUseNativeDialog);
        if (color.isValid()) { accent = color; updateAccent(); }
    });
    auto *hideScrollbars = check(appearance, i18n("Hide canvas scrollbars"));
    note(appearance, i18n("The background stays neutral. Accent color is applied to selections and value controls."));

    auto *drawing = makePage(i18n("Drawing"));
    auto *touch = new QComboBox(&dialog);
    touch->addItem(i18n("Automatic"));
    touch->addItem(i18n("Enabled"));
    touch->addItem(i18n("Disabled"));
    drawing->addRow(i18n("Touch painting"), touch);
    auto *separateEraser = check(drawing, i18n("Use a separate eraser cursor"));
    auto *cumulativeUndo = check(drawing, i18n("Group successive strokes in undo history"));
    link(drawing, advanced, i18n("Advanced drawing and cursor settings"));

    auto *tablet = makePage(i18n("Tablet"));
#ifdef Q_OS_WIN
    auto *tabletApi = new QComboBox(&dialog);
    tabletApi->addItems({i18n("WinTab"), i18n("Windows Ink")});
    tablet->addRow(i18n("Tablet input"), tabletApi);
    note(tablet, i18n("Restart KritaEX after changing the tablet input API."));
#endif
    auto *tabletWorkaround = check(tablet, i18n("Work around swapped tablet side buttons"));
    link(tablet, advanced, i18n("Pressure curve and advanced tablet settings"));

    auto *animation = makePage(i18n("Animation"));
    auto *dropFrames = check(animation, i18n("Drop frames when playback cannot keep up"));
    auto *autoPin = check(animation, i18n("Pin new layers to the timeline"));
    auto *bgCache = check(animation, i18n("Build animation cache in background"));
    link(animation, advanced, i18n("Advanced animation and cache settings"));

    auto *performance = makePage(i18n("Performance"));
    auto *undo = new QSpinBox(&dialog);
    undo->setRange(0, 10000);
    performance->addRow(i18n("Undo history limit"), undo);
    note(performance, i18n("Lower undo limits can save memory. Applies according to the engine's document settings."));
    link(performance, advanced, i18n("Memory, rendering and storage limits"));

    auto *keys = makePage(i18n("Shortcuts"));
    link(keys, shortcuts, i18n("Configure keyboard shortcuts"));
    link(keys, advanced, i18n("Canvas input and gesture settings"));

    auto *files = makePage(i18n("Files"));
    auto *autosave = new QSpinBox(&dialog);
    autosave->setRange(0, 86400);
    autosave->setSuffix(i18n(" s"));
    autosave->setSpecialValueText(i18n("Disabled"));
    files->addRow(i18n("Autosave interval"), autosave);
    auto *backup = check(files, i18n("Keep a backup when saving"));
    link(files, advanced, i18n("Advanced file handling"));

    auto *info = makePage(i18n("About"));
    note(info, QStringLiteral("KritaEX 0.7"));
    note(info, i18n("An independent, GPL-licensed derivative of Krita. The original project and its contributors retain their credits."));
    link(info, about, i18n("Licenses and credits"));

    QObject::connect(categories, &QListWidget::currentRowChanged, pages, &QStackedWidget::setCurrentIndex);
    categories->setCurrentRow(0);

    const auto load = [&](bool defaults) {
        KisConfig cfg(true);
        session->setChecked(cfg.saveSessionOnQuit(defaults));
        discord->setChecked(!defaults && cfg.readEntry(QStringLiteral("KritaEXDiscordEnabled"), false));
        accent = QColor(defaults ? QStringLiteral("#da4149") :
            cfg.readEntry(QStringLiteral("KritaEXAccent"), QStringLiteral("#da4149")));
        if (!accent.isValid()) accent = QColor(QStringLiteral("#da4149"));
        updateAccent();
        hideScrollbars->setChecked(cfg.hideScrollbars(defaults));
        touch->setCurrentIndex(int(cfg.touchPainting(defaults)));
        separateEraser->setChecked(cfg.separateEraserCursor(defaults));
        cumulativeUndo->setChecked(cfg.useCumulativeUndoRedo(defaults));
#ifdef Q_OS_WIN
        tabletApi->setCurrentIndex(cfg.useWin8PointerInput(defaults) ? 1 : 0);
#endif
        tabletWorkaround->setChecked(cfg.useRightMiddleTabletButtonWorkaround(defaults));
        dropFrames->setChecked(cfg.animationDropFrames(defaults));
        autoPin->setChecked(cfg.autoPinLayersToTimeline(defaults));
        bgCache->setChecked(cfg.calculateAnimationCacheInBackground(defaults));
        undo->setValue(cfg.undoStackLimit(defaults));
        autosave->setValue(cfg.autoSaveInterval(defaults));
        backup->setChecked(cfg.backupFile(defaults));
    };
    const auto apply = [&] {
        {
            KisConfig cfg(false);
            cfg.setSaveSessionOnQuit(session->isChecked());
            cfg.writeEntry(QStringLiteral("KritaEXDiscordEnabled"), discord->isChecked());
            cfg.writeEntry(QStringLiteral("KritaEXAccent"), accent.name());
            cfg.setHideScrollbars(hideScrollbars->isChecked());
            cfg.setTouchPainting(KisConfig::TouchPainting(touch->currentIndex()));
            cfg.setSeparateEraserCursor(separateEraser->isChecked());
            cfg.setCumulativeUndoRedo(cumulativeUndo->isChecked());
#ifdef Q_OS_WIN
            cfg.setUseWin8PointerInput(tabletApi->currentIndex() == 1);
#endif
            cfg.setUseRightMiddleTabletButtonWorkaround(tabletWorkaround->isChecked());
            cfg.setAnimationDropFrames(dropFrames->isChecked());
            cfg.setAutoPinLayersToTimeline(autoPin->isChecked());
            cfg.setCalculateAnimationCacheInBackground(bgCache->isChecked());
            cfg.setUndoStackLimit(undo->value());
            cfg.setAutoSaveInterval(autosave->value());
            cfg.setBackupFile(backup->isChecked());
        }
        if (applied) applied();
    };
    load(false);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Apply |
        QDialogButtonBox::Cancel | QDialogButtonBox::RestoreDefaults, &dialog);
    outer->addWidget(buttons);
    QObject::connect(buttons->button(QDialogButtonBox::Apply), &QPushButton::clicked, &dialog, apply);
    QObject::connect(buttons->button(QDialogButtonBox::RestoreDefaults), &QPushButton::clicked, &dialog, [&] { load(true); });
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] { apply(); dialog.accept(); });
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    dialog.exec();
    if (requested) QTimer::singleShot(0, parent, [requested] { if (requested) requested->trigger(); });
}
