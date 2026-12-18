/*
 * SPDX-FileCopyrightText: 2005 Thomas Zander <zander@kde.org>
 * SPDX-FileCopyrightText: 2005 C. Boemann <cbo@boemann.dk>
 * SPDX-FileCopyrightText: 2007 Boudewijn Rempt <boud@valdyas.org>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "widgets/kis_custom_image_widget.h"

#include <QMimeData>
#include <QSlider>
#include <QApplication>
#include <QScreen>
#include <QDialogButtonBox>
#include <QFile>
#include <QSpacerItem>
#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QGridLayout>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QTimer>
#include <QPointer>
#include <kactioncollection.h>
#include "KisMainWindow.h"
#include <kis_image_animation_interface.h>

#include <QMessageBox>
#include <KoResourcePaths.h>

#include <KFormat>
#include <kstandardguiitem.h>

#include <kis_debug.h>

#include <kis_icon.h>
#include <KoCompositeOp.h>
#include <KoColorProfile.h>
#include <KoColorSpace.h>
#include <KoID.h>
#include <KoColor.h>
#include <KoUnit.h>
#include <KoColorModelStandardIds.h>

#include <kis_fill_painter.h>
#include <kis_image.h>
#include <kis_layer.h>
#include <kis_group_layer.h>
#include <kis_paint_layer.h>
#include <kis_paint_device.h>
#include <kis_painter.h>

#include "kis_config.h"
#include "KisPart.h"
#include "KisDocument.h"
#include <KisSpinBoxI18nHelper.h>
#include <KisSqueezedComboBox.h>
#include "kis_signals_blocker.h"

static QString pixelsInchStr()
{
    static QString str = i18n("Pixels/Inch");
    return str;
}

static const QString pixelsCentimeterStr()
{
    static QString str = i18n("Pixels/Centimeter");
    return str;
}

KisCustomImageWidget::KisCustomImageWidget(QWidget* parent, const QString& imageName, const QLatin1String &dialogType)
    : WdgNewImage(parent)
    , m_dialogType(dialogType)
{
    setObjectName("KisCustomImageWidget");
    m_openPane = qobject_cast<KisOpenPane*>(parent);
    Q_ASSERT(m_openPane);

    KisConfig cfg(true);

    const qint32 defWidth = cfg.defImageWidth();
    const qint32 defHeight = cfg.defImageHeight();
    const double resolution = cfg.defImageResolution();
    const QString& defColorModel = cfg.defColorModel();
    const QString& defColorDepth = cfg.defaultColorDepth();
    const QString& defColorProfile = cfg.defColorProfile();

    txtName->setText(imageName);
    m_widthUnit = KoUnit(KoUnit::Pixel, resolution);
    doubleWidth->setValue(defWidth);
    doubleWidth->setDecimals(0);
    m_width = m_widthUnit.fromUserValue(defWidth);
    cmbWidthUnit->addItems(KoUnit::listOfUnitNameForUi(KoUnit::ListAll));
    cmbWidthUnit->setCurrentIndex(m_widthUnit.indexInListForUi(KoUnit::ListAll));

    m_heightUnit = KoUnit(KoUnit::Pixel, resolution);
    doubleHeight->setValue(defHeight);
    doubleHeight->setDecimals(0);
    m_height = m_heightUnit.fromUserValue(defHeight);
    cmbHeightUnit->addItems(KoUnit::listOfUnitNameForUi(KoUnit::ListAll));
    cmbHeightUnit->setCurrentIndex(m_heightUnit.indexInListForUi(KoUnit::ListAll));

    cmbResolutionUnit->addItem(pixelsInchStr());
    cmbResolutionUnit->addItem(pixelsCentimeterStr());

    doubleResolution->setValue(72.0 * resolution);
    doubleResolution->setDecimals(2);

    grpClipboard->hide();

    sliderOpacity->setRange(0, 100, 0);
    sliderOpacity->setValue(100);
    KisSpinBoxI18nHelper::setText(sliderOpacity, i18nc("{n} is the number value, % is the percent sign", "{n}%"));

    connect(cmbPredefined, SIGNAL(activated(int)), SLOT(predefinedClicked(int)));
    connect(doubleResolution, SIGNAL(valueChanged(double)),
            this, SLOT(resolutionChanged(double)));
    connect(cmbWidthUnit, SIGNAL(activated(int)),
            this, SLOT(widthUnitChanged(int)));
    connect(doubleWidth, SIGNAL(valueChanged(double)),
            this, SLOT(widthChanged(double)));
    connect(cmbHeightUnit, SIGNAL(activated(int)),
            this, SLOT(heightUnitChanged(int)));
    connect(doubleHeight, SIGNAL(valueChanged(double)),
            this, SLOT(heightChanged(double)));
    connect(cmbResolutionUnit, SIGNAL(currentIndexChanged(int)),
            this, SLOT(resolutionUnitChanged()));


    // Create image
    newDialogConfirmationButtonBox->button(QDialogButtonBox::Ok)->setText(i18n("&Create"));
    KGuiItem::assign(newDialogConfirmationButtonBox->button(QDialogButtonBox::Cancel), KStandardGuiItem::cancel());
    connect(newDialogConfirmationButtonBox, SIGNAL(accepted()), this, SLOT(createImage()));


    // Cancel Create image button
    connect(newDialogConfirmationButtonBox, SIGNAL(rejected()), m_openPane, SLOT(reject()));



    bnPortrait->setIcon(KisIconUtils::loadIcon("portrait"));
    connect(bnPortrait, SIGNAL(clicked()), SLOT(setPortrait()));
    connect(bnLandscape, SIGNAL(clicked()), SLOT(setLandscape()));
    bnLandscape->setIcon(KisIconUtils::loadIcon("landscape"));

    connect(doubleWidth, SIGNAL(valueChanged(double)), this, SLOT(switchPortraitLandscape()));
    connect(doubleHeight, SIGNAL(valueChanged(double)), this, SLOT(switchPortraitLandscape()));
    connect(bnSaveAsPredefined, SIGNAL(clicked()), this, SLOT(saveAsPredefined()));

    colorSpaceSelector->setCurrentColorModel(KoID(defColorModel));
    colorSpaceSelector->setCurrentColorDepth(KoID(defColorDepth));
    colorSpaceSelector->setCurrentProfile(defColorProfile);
    connect(colorSpaceSelector, SIGNAL(colorSpaceChanged(const KoColorSpace*)), this, SLOT(changeDocumentInfoLabel()));

    connect(colorSpaceSelector, SIGNAL(selectionChanged(bool)), newDialogConfirmationButtonBox->button(QDialogButtonBox::Ok), SLOT(setEnabled(bool)));

    intNumLayers->setValue(cfg.numDefaultLayers(m_dialogType));
    KoColor bcol(KoColorSpaceRegistry::instance()->rgb8());
    bcol.fromQColor(cfg.defaultBackgroundColor(m_dialogType));
    cmbColor->setColor(bcol);
    setBackgroundOpacity(cfg.defaultBackgroundOpacity(m_dialogType));

    KisConfig::BackgroundStyle bgStyle = cfg.defaultBackgroundStyle(m_dialogType);

    if (bgStyle == KisConfig::RASTER_LAYER) {
      radioBackgroundAsRaster->setChecked(true);
    } else if (bgStyle == KisConfig::FILL_LAYER) {
      radioBackgroundAsFill->setChecked(true);
    } else {
      radioBackgroundAsProjection->setChecked(true);
    }

    fillPredefined();
    switchPortraitLandscape();

    // this makes the portrait and landscape buttons more
    // obvious what is selected by changing the highlight color
    QPalette p = QApplication::palette();
    QPalette palette_highlight(p );
    QColor c = p.color(QPalette::Highlight);
    palette_highlight.setColor(QPalette::Button, c);
    bnLandscape->setPalette(palette_highlight);
    bnPortrait->setPalette(palette_highlight);
    changeDocumentInfoLabel();

    if (m_dialogType.isEmpty()) {
        auto *quick = new QWidget(this);
        quick->setObjectName(QStringLiteral("KritaEXNewDocumentCards"));
        auto *columns = new QVBoxLayout(quick);
        columns->setContentsMargins(4, 4, 4, 4);
        columns->setSpacing(6);
        auto *modes = new QHBoxLayout;
        auto *mode = new QComboBox(quick);
        mode->setObjectName(QStringLiteral("KritaEXNewDocumentMode"));
        mode->addItem(i18n("Drawing"));
        mode->addItem(QStringLiteral("Animator"));
        modes->addWidget(mode, 1);
        auto *fpsLabel = new QLabel(i18n("FPS"), quick);
        auto *fps = new QSpinBox(quick);
        fps->setObjectName(QStringLiteral("KritaEXNewDocumentFPS"));
        fps->setRange(1, 120);
        fps->setValue(24);
        modes->addWidget(fpsLabel);
        modes->addWidget(fps);
        fpsLabel->hide();
        fps->hide();
        connect(mode, qOverload<int>(&QComboBox::currentIndexChanged), this, [fpsLabel, fps](int index) {
            fpsLabel->setVisible(index == 1);
            fps->setVisible(index == 1);
        });
        columns->addLayout(modes);
        auto *heading = new QLabel(i18n("Document Presets"), quick);
        heading->setObjectName(QStringLiteral("exNewHeading"));
        columns->addWidget(heading);
        auto *grid = new QGridLayout;
        grid->setSpacing(6);
        const struct { QString name; int width, height; } presets[] = {
            {i18n("HD"), 1280, 720}, {i18n("Full HD"), 1920, 1080}, {i18n("4K"), 3840, 2160},
            {i18n("Square"), 2048, 2048}, {i18n("Vertical"), 1080, 1920}, {i18n("A4"), 2480, 3508}
        };
        auto *lock = new QCheckBox(i18n("Link proportions"), quick);
        for (int index = 0; index < 6; ++index) {
            const int width = presets[index].width;
            const int height = presets[index].height;
            const auto name = presets[index].name;
            auto *tile = new QPushButton(QStringLiteral("%1\n%2 × %3").arg(name).arg(width).arg(height), quick);
            tile->setObjectName(QStringLiteral("KritaEXPreset%1").arg(index));
            tile->setMinimumHeight(46);
            tile->setAutoDefault(false);
            grid->addWidget(tile, index / 3, index % 3);
            connect(tile, &QPushButton::clicked, this, [this, width, height, lock] {
                const bool linked = lock->isChecked();
                lock->setChecked(false);
                const KoUnit pixel(KoUnit::Pixel, doubleResolution->value() / 72.0);
                cmbWidthUnit->setCurrentIndex(pixel.indexInListForUi(KoUnit::ListAll));
                cmbHeightUnit->setCurrentIndex(pixel.indexInListForUi(KoUnit::ListAll));
                widthUnitChanged(cmbWidthUnit->currentIndex());
                heightUnitChanged(cmbHeightUnit->currentIndex());
                doubleWidth->setValue(width);
                doubleHeight->setValue(height);
                lock->setChecked(linked);
            });
        }
        columns->addLayout(grid);
        auto *background = new QHBoxLayout;
        auto *white = new QPushButton(i18n("White Background"), quick);
        auto *clear = new QPushButton(i18n("Transparent"), quick);
        white->setAutoDefault(false);
        clear->setAutoDefault(false);
        background->addWidget(white);
        background->addWidget(clear);
        background->addWidget(lock);
        columns->addLayout(background);
        connect(white, &QPushButton::clicked, this, [this] {
            KoColor color(KoColorSpaceRegistry::instance()->rgb8());
            color.fromQColor(Qt::white);
            cmbColor->setColor(color);
            setBackgroundOpacity(255);
        });
        connect(clear, &QPushButton::clicked, this, [this] { setBackgroundOpacity(0); });
        // Update the existing native dimension fields rather than maintaining
        // parallel state. The original DPI/profile/template tabs remain available.
        auto *busy = new QObject(lock);
        busy->setProperty("updating", false);
        busy->setProperty("ratio", 1.0);
        connect(lock, &QCheckBox::toggled, this, [this, busy](bool value) {
            if (value) busy->setProperty("ratio", doubleWidth->value() / qMax(1.0, doubleHeight->value()));
        });
        connect(doubleWidth, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this, lock, busy](double value) {
            if (!lock->isChecked() || busy->property("updating").toBool() ||
                m_widthUnit.type() != KoUnit::Pixel || m_heightUnit.type() != KoUnit::Pixel) return;
            busy->setProperty("updating", true);
            doubleHeight->setValue(value / busy->property("ratio").toDouble());
            busy->setProperty("updating", false);
        });
        connect(doubleHeight, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this, lock, busy](double value) {
            if (!lock->isChecked() || busy->property("updating").toBool() ||
                m_widthUnit.type() != KoUnit::Pixel || m_heightUnit.type() != KoUnit::Pixel) return;
            busy->setProperty("updating", true);
            doubleWidth->setValue(value * busy->property("ratio").toDouble());
            busy->setProperty("updating", false);
        });
        auto *remember = new QCheckBox(i18n("Remember my last settings"), quick);
        remember->setObjectName(QStringLiteral("KritaEXRememberNewDocument"));
        remember->setChecked(true);
        columns->addWidget(remember);
        quick->setStyleSheet(QStringLiteral(
            "QWidget#KritaEXNewDocumentCards { background: palette(window); }"
            "QLabel#exNewHeading { font-weight: bold; border-left: 3px solid palette(highlight); padding-left: 7px; }"
            "QPushButton { background: palette(button); border:1px solid palette(mid); border-radius:8px; padding:5px; }"
            "QPushButton:hover, QPushButton:focus { border-color: palette(highlight); }"
            "QPushButton:pressed { background: palette(highlight); color: palette(highlighted-text); }"));
        verticalLayout->insertWidget(0, quick);
    }
}

void KisCustomImageWidget::showEvent(QShowEvent *)
{
    fillPredefined();
    newDialogConfirmationButtonBox->button(QDialogButtonBox::Ok)->setFocus();
    newDialogConfirmationButtonBox->button(QDialogButtonBox::Ok)->setEnabled(true);
}

KisCustomImageWidget::~KisCustomImageWidget()
{
    m_predefined.clear();
}

void KisCustomImageWidget::resolutionChanged(double res)
{  
    if (m_widthUnit.type() == KoUnit::Pixel) {
        m_widthUnit.setFactor(res / 72.0);
        m_width = m_widthUnit.fromUserValue(doubleWidth->value());
    }

    if (m_heightUnit.type() == KoUnit::Pixel) {
        m_heightUnit.setFactor(res / 72.0);
        m_height = m_heightUnit.fromUserValue(doubleHeight->value());
    }
    changeDocumentInfoLabel();
}

void KisCustomImageWidget::resolutionUnitChanged()
{
    qreal resolution = doubleResolution->value();

    if (cmbResolutionUnit->currentText() == pixelsInchStr()) {
        resolution = KoUnit::convertFromUnitToUnit(resolution, KoUnit(KoUnit::Inch), KoUnit(KoUnit::Centimeter));
    } else {
        resolution = KoUnit::convertFromUnitToUnit(resolution, KoUnit(KoUnit::Centimeter), KoUnit(KoUnit::Inch));
    }

    {
        KisSignalsBlocker b(doubleResolution);
        doubleResolution->setValue(resolution);
    }
}

void KisCustomImageWidget::widthUnitChanged(int index)
{
    doubleWidth->blockSignals(true);

    m_widthUnit = KoUnit::fromListForUi(index, KoUnit::ListAll);
    if (m_widthUnit.type() == KoUnit::Pixel) {
        doubleWidth->setDecimals(0);
        m_widthUnit.setFactor(doubleResolution->value() / 72.0);
    } else {
        doubleWidth->setDecimals(2);
    }

    doubleWidth->setValue(m_widthUnit.toUserValuePrecise(m_width));

    doubleWidth->blockSignals(false);
    changeDocumentInfoLabel();
}

void KisCustomImageWidget::widthChanged(double value)
{
    m_width = m_widthUnit.fromUserValue(value);
    changeDocumentInfoLabel();
}

void KisCustomImageWidget::heightUnitChanged(int index)
{
    doubleHeight->blockSignals(true);

    m_heightUnit = KoUnit::fromListForUi(index, KoUnit::ListAll);
    if (m_heightUnit.type() == KoUnit::Pixel) {
        doubleHeight->setDecimals(0);
        m_heightUnit.setFactor(doubleResolution->value() / 72.0);
    } else {
        doubleHeight->setDecimals(2);
    }

    doubleHeight->setValue(m_heightUnit.toUserValuePrecise(m_height));

    doubleHeight->blockSignals(false);
    changeDocumentInfoLabel();
}

void KisCustomImageWidget::heightChanged(double value)
{
    m_height = m_heightUnit.fromUserValue(value);
    changeDocumentInfoLabel();
}

void KisCustomImageWidget::createImage()
{
    newDialogConfirmationButtonBox->button(QDialogButtonBox::Ok)->setEnabled(false);
    KisDocument *doc = createNewImage();
    if (doc) {
        const auto *mode = findChild<QComboBox *>(QStringLiteral("KritaEXNewDocumentMode"));
        const auto *fps = findChild<QSpinBox *>(QStringLiteral("KritaEXNewDocumentFPS"));
        const bool animator = mode && mode->currentIndex() == 1;
        if (animator && fps && doc->image()) doc->image()->animationInterface()->setFramerate(fps->value());
        doc->setModified(false);
        QPointer<KisMainWindow> window(KisPart::instance()->currentMainwindow());
        Q_EMIT m_openPane->documentSelected(doc);
        m_openPane->accept();
        if (animator && window) {
            QTimer::singleShot(0, window.data(), [window] {
                if (!window) return;
                auto *action = window->actionCollection()->action(QStringLiteral("kritaex_animation_workspace"));
                if (action && action->isEnabled() && !action->isChecked()) action->trigger();
            });
        }
    } else {
        newDialogConfirmationButtonBox->button(QDialogButtonBox::Ok)->setEnabled(true);
    }
}

KisDocument* KisCustomImageWidget::createNewImage()
{
    const KoColorSpace * cs = colorSpaceSelector->currentColorSpace();

    if (cs->colorModelId() == RGBAColorModelID &&
        cs->colorDepthId() == Integer8BitsColorDepthID) {

        const KoColorProfile *profile = cs->profile();

        if (profile->name().contains("linear") ||
            profile->name().contains("scRGB") ||
            profile->info().contains("linear") ||
            profile->info().contains("scRGB")) {

            int result =
                QMessageBox::warning(this,
                                     i18nc("@title:window", "Krita"),
                                     i18n("Linear gamma RGB color spaces are not supposed to be used "
                                          "in 8-bit integer modes. It is suggested to use 16-bit integer "
                                          "or any floating point colorspace for linear profiles.\n\n"
                                          "Press \"Ok\" to create a 8-bit integer linear RGB color space "
                                          "or \"Cancel\" to return to the settings dialog."),
                                     QMessageBox::Ok | QMessageBox::Cancel, QMessageBox::Cancel);

            if (result == QMessageBox::Cancel) {
                dbgKrita << "Model RGB8" << "NOT SUPPORTED";
                dbgKrita << ppVar(cs->name());
                dbgKrita << ppVar(cs->profile()->name());
                dbgKrita << ppVar(cs->profile()->info());
                return 0;
            }
        }
    }
    KisDocument *doc = static_cast<KisDocument*>(KisPart::instance()->createDocument());

    qint32 width, height;
    double resolution ;
    KIS_SAFE_ASSERT_RECOVER(cmbResolutionUnit->currentText() == pixelsInchStr() || cmbResolutionUnit->currentText() == pixelsCentimeterStr()) { resolution = 1.0; }
    if (cmbResolutionUnit->currentText() == pixelsInchStr()) {
        resolution = doubleResolution->value() / 72.0;  // internal resolution is in pixels per pt
    } else if (cmbResolutionUnit->currentText() == pixelsCentimeterStr()) {
        resolution = doubleResolution->value() / 28.34;
    } else {
        resolution = 1.0;
    }
    width = static_cast<qint32>(0.5  + KoUnit(KoUnit::Pixel, resolution).toUserValuePrecise(m_width));
    height = static_cast<qint32>(0.5 + KoUnit(KoUnit::Pixel, resolution).toUserValuePrecise(m_height));

    KoColor bgColor(cmbColor->color(), cs);
    bgColor.setOpacity(backgroundOpacity());

    KisConfig::BackgroundStyle bgStyle = KisConfig::CANVAS_COLOR;
    if( radioBackgroundAsRaster->isChecked() ){
        bgStyle = KisConfig::RASTER_LAYER;
    } else if( radioBackgroundAsFill->isChecked() ){
        bgStyle = KisConfig::FILL_LAYER;
    }

    doc->newImage(txtName->text(), width, height, cs, bgColor, bgStyle, intNumLayers->value(), txtDescription->toPlainText(), resolution);

    const auto *remember = findChild<QCheckBox *>(QStringLiteral("KritaEXRememberNewDocument"));
    if (remember && !remember->isChecked()) return doc;
    KisConfig cfg(false);
    cfg.setNumDefaultLayers(m_dialogType, intNumLayers->value());
    cfg.setDefaultBackgroundOpacity(m_dialogType, backgroundOpacity());
    cfg.setDefaultBackgroundColor(m_dialogType, cmbColor->color().toQColor());
    cfg.setDefaultBackgroundStyle(m_dialogType, bgStyle);

    if (shouldSaveImageDimensions()) {
        cfg.defImageWidth(width);
        cfg.defImageHeight(height);
        cfg.defImageResolution(resolution);
        if (!cfg.useDefaultColorSpace()) {
            cfg.defColorModel(cs->colorModelId().id());
            cfg.setDefaultColorDepth(cs->colorDepthId().id());
            cfg.defColorProfile(cs->profile() ? cs->profile()->name() : "");
        }
    }

    return doc;
}

bool KisCustomImageWidget::shouldSaveImageDimensions() const
{
    return true;
}

void KisCustomImageWidget::setNumberOfLayers(int layers)
{
    intNumLayers->setValue(layers);
}

quint8 KisCustomImageWidget::backgroundOpacity() const
{
    qint32 opacity = sliderOpacity->value();

    if (!opacity)
        return 0;

    return qRound(opacity * 255 / 100.0);
}

void KisCustomImageWidget::setBackgroundOpacity(quint8 value)
{
    sliderOpacity->setValue(value * 100 / 255.0);
}

void KisCustomImageWidget::fillPredefined()
{
    cmbPredefined->clear();
    m_predefined.clear();

    cmbPredefined->addItem("");

    QStringList definitions = KoResourcePaths::findAllAssets("data", "predefined_image_sizes/*.predefinedimage", KoResourcePaths::Recursive);
    definitions.sort();

    if (!definitions.empty()) {

        Q_FOREACH (const QString &definition, definitions) {
            QFile f(definition);
            if (f.open(QIODevice::ReadOnly)) {
                QString xml = QString::fromUtf8(f.readAll());
                KisPropertiesConfigurationSP predefined = new KisPropertiesConfiguration;
                predefined->fromXML(xml);
                if (predefined->hasProperty("name")
                        && predefined->hasProperty("width")
                        && predefined->hasProperty("height")
                        && predefined->hasProperty("resolution")
                        && predefined->hasProperty("x-unit")
                        && predefined->hasProperty("y-unit")) {
                    m_predefined << predefined;
                    cmbPredefined->addItem(predefined->getString("name"));
                }
            }
        }
    }

    cmbPredefined->setCurrentIndex(0);

}


void KisCustomImageWidget::predefinedClicked(int index)
{
    if (index < 1 || index > m_predefined.size()) return;

    KisPropertiesConfigurationSP predefined = m_predefined[index - 1];
    txtPredefinedName->setText(predefined->getString("name"));
    if (cmbResolutionUnit->currentText() == pixelsInchStr()) {
        doubleResolution->setValue(predefined->getDouble("resolution"));
    } else {
        doubleResolution->setValue(KoUnit::convertFromUnitToUnit(predefined->getDouble("resolution"), KoUnit(KoUnit::Centimeter), KoUnit(KoUnit::Inch)));
    }
    cmbWidthUnit->setCurrentIndex(predefined->getInt("x-unit"));
    cmbHeightUnit->setCurrentIndex(predefined->getInt("y-unit"));

    widthUnitChanged(cmbWidthUnit->currentIndex());
    heightUnitChanged(cmbHeightUnit->currentIndex());

    doubleWidth->setValue(predefined->getDouble("width"));
    doubleHeight->setValue(predefined->getDouble("height"));
    changeDocumentInfoLabel();

}

void KisCustomImageWidget::saveAsPredefined()
{
    QString fileName = txtPredefinedName->text();
    if (fileName.isEmpty()) {
        return;
    }
    QString saveLocation = KoResourcePaths::saveLocation("data", "predefined_image_sizes/", true);
    QFile f(saveLocation + '/' + fileName.replace(' ', '_').replace('(', '_').replace(')', '_').replace(':', '_') + ".predefinedimage");

    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        QMessageBox::warning(this, i18nc("@title:window", "Krita"),
            i18n("Could not save %1.\nReason: %2.", f.fileName(), f.errorString()));
        return;
    }
    KisPropertiesConfigurationSP predefined = new KisPropertiesConfiguration();
    predefined->setProperty("name", txtPredefinedName->text());
    predefined->setProperty("width", doubleWidth->value());
    predefined->setProperty("height", doubleHeight->value());
    predefined->setProperty("resolution", doubleResolution->value());
    predefined->setProperty("x-unit", cmbWidthUnit->currentIndex());
    predefined->setProperty("y-unit", cmbHeightUnit->currentIndex());

    QString xml = predefined->toXML();

    f.write(xml.toUtf8());
    f.flush();
    f.close();

    int i = 0;
    bool found = false;
    Q_FOREACH (KisPropertiesConfigurationSP pr, m_predefined) {
        if (pr->getString("name") == txtPredefinedName->text()) {
            found = true;
            break;
        }
        ++i;
    }
    if (found) {
        m_predefined[i] = predefined;
    }
    else {
        m_predefined.append(predefined);
        cmbPredefined->addItem(txtPredefinedName->text());
    }

}

void KisCustomImageWidget::setLandscape()
{
    if (doubleWidth->value() < doubleHeight->value()) {
        switchWidthHeight();
    }
}

void KisCustomImageWidget::setPortrait()
{
    if (doubleWidth->value() > doubleHeight->value()) {
        switchWidthHeight();
    }
}

void KisCustomImageWidget::switchWidthHeight()
{
    double width = doubleWidth->value();
    double height = doubleHeight->value();

    doubleHeight->clearFocus();
    doubleWidth->clearFocus();

    doubleHeight->blockSignals(true);
    doubleWidth->blockSignals(true);
    cmbWidthUnit->blockSignals(true);
    cmbHeightUnit->blockSignals(true);

    doubleWidth->setValue(height);
    doubleHeight->setValue(width);
    cmbWidthUnit->setCurrentIndex(m_heightUnit.indexInListForUi(KoUnit::ListAll));
    cmbHeightUnit->setCurrentIndex(m_widthUnit.indexInListForUi(KoUnit::ListAll));

    doubleHeight->blockSignals(false);
    doubleWidth->blockSignals(false);
    cmbWidthUnit->blockSignals(false);
    cmbHeightUnit->blockSignals(false);
    switchPortraitLandscape();

    widthChanged(doubleWidth->value());
    heightChanged(doubleHeight->value());
    changeDocumentInfoLabel();
}

void KisCustomImageWidget::switchPortraitLandscape()
{
    if(doubleWidth->value() > doubleHeight->value())
        bnLandscape->setChecked(true);
    else
        bnPortrait->setChecked(true);
}

void KisCustomImageWidget::changeDocumentInfoLabel()
{

    qint64 width, height;
    double resolution;
    resolution = doubleResolution->value() / 72.0;  // internal resolution is in pixels per pt

    width = static_cast<qint64>(0.5  + KoUnit(KoUnit::Pixel, resolution).toUserValuePrecise(m_width));
    height = static_cast<qint64>(0.5 + KoUnit(KoUnit::Pixel, resolution).toUserValuePrecise(m_height));

    qint64 layerSize = width * height;
    const KoColorSpace *cs = colorSpaceSelector->currentColorSpace();
    int bitSize = 8 * cs->pixelSize(); //pixelsize is in bytes.
    layerSize = layerSize * cs->pixelSize();
    QString text = i18nc("arg1: width. arg2: height. arg3: colorspace name. arg4: size of a channel in bits. arg5: image size",
                         "This document will be %1 pixels by %2 pixels in %3. The pixel size is %4 bit. A single paint layer will use %5 of RAM.",
                         width,
                         height,
                         cs->name(),
                         bitSize,
                         KFormat().formatByteSize(layerSize));
    lblDocumentInfo->setText(text);
}

