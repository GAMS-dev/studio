/**
 * GAMS Studio
 *
 * Copyright (c) 2017-2026 GAMS Software GmbH <support@gams.com>
 * Copyright (c) 2017-2026 GAMS Development Corp. <support@gams.com>
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <http://www.gnu.org/licenses/>.
 */
#include <QFileDialog>
#include <QDesktopServices>
#include <QMessageBox>
#include <QScrollArea>
#include <QToolTip>
#include <QLocale>
#include "cleanupfiltermodel.h"
#include "application.h"
#include "mainwindow.h"
#include "theme.h"
#include "settingsdialog.h"
#include "settings.h"
#include "ui_settingsdialog.h"
#include "miro/mirocommon.h"
#include "themewidget.h"
#include "viewhelper.h"
#include "miro/mirocommon.h"
#include "support/checkforupdate.h"
#include <numerics/doubleformatter.h>
#include <gdxviewer/numericalformatcontroller.h>
#include <gdxviewer/chartwidget.h>

namespace gams {
namespace studio {

const float CColorDistScale = 1.9f;

SettingsDialog::SettingsDialog(MainWindow *parent)
    : QDialog(parent)
    , ui(new Ui::SettingsDialog)
    , mMain(parent)
{
    ui->setupUi(this);
    setCheckForUpdateState();
    ui->gamsEdit->setPlaceholderText(QDir::toNativeSeparators(CommonPaths::systemDir()));
    auto app = qobject_cast<Application*>(qApp);
    if (app && app->skipCheckForUpdate()) {
        mC4U.reset(new support::CheckForUpdate(!app->skipCheckForUpdate(), this));
    } else {
        mC4U.reset(new support::CheckForUpdate(Settings::settings()->toInt(skAutoUpdateCheck) > 0, this));
    }
    connect(mC4U.get(), &support::CheckForUpdate::versionInformationAvailable,
            this, [this]{ ui->updateBrowser->setText(mC4U->versionInformation()); });
    connect(mC4U.get(), &support::CheckForUpdate::newErrorMessage,
            mMain, &MainWindow::appendSystemLogError);
    connect(mC4U.get(), &support::CheckForUpdate::newInfoMessage,
            mMain, &MainWindow::appendSystemLogInfo);
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);
    ui->tabWidget->setCurrentIndex(0);
    ui->tb_userLibSelect->setIcon(Theme::icon(":/%1/folder-open-bw"));
    ui->tb_userLibRemove->setIcon(Theme::icon(":/%1/delete-all"));
    ui->tb_userLibOpen->setIcon(Theme::icon(":/%1/forward"));
    ui->sb_highlightMaxLines->setMaximum(std::numeric_limits<int>().max());

    // Load decimal seperator from system language settings
    ui->le_decSepSystem->setText(QLocale::system().decimalPoint());

    // Themes
    ui->cbThemes->clear();
    for (int i = 0; i < Theme::instance()->themeCount(); ++i) {
        ui->cbThemes->insertItem(i, Theme::instance()->themes().at(i));
    }
    mFixedThemeCount = Theme::instance()->fixedThemeCount();

    if (Theme::followOSThemeCount()) {
        ui->cbThemes->insertItem(0, "Follow Operating System");
        ++mFixedThemeCount;
    }

    mSettings = Settings::settings();

    QItemSelectionModel *treeModel = ui->cleanTreeView->selectionModel();
    mCleanupFilterModel = new CleanupFilterModel(ui->cleanTreeView);
    mCleanupFilterModel->setRowHeight(int(fontMetrics().height()*TABLE_ROW_HEIGHT));
    ui->cleanTreeView->setModel(mCleanupFilterModel);
    delete treeModel;
    connect(ui->cleanAddButton, &QPushButton::clicked, this, [this]{
        auto row = ui->cleanTreeView->model()->rowCount();
        ui->cleanTreeView->model()->insertRow(row);
    });
    connect(ui->cleanDelButton, &QPushButton::clicked, this, [this]{
        auto idx = ui->cleanTreeView->currentIndex();
        if (idx.isValid())
            ui->cleanTreeView->model()->removeRow(idx.row());
    });
    connect(ui->cleanFilterSelectAllButton, &QPushButton::clicked, this, [this]{ mCleanupFilterModel->setSelection(Qt::Checked); });
    connect(ui->cleanFilterDeselectAllButton, &QPushButton::clicked, this, [this]{ mCleanupFilterModel->setSelection(Qt::Unchecked); });

    QItemSelectionModel *tableModel = ui->cleanTableView->selectionModel();
    mWorkspaceModel = new CleanupWorkspaceModel(ui->cleanTableView);
    ui->cleanTableView->setModel(mWorkspaceModel);
    ui->cleanTableView->verticalHeader()->setDefaultSectionSize(int(fontMetrics().height()*TABLE_ROW_HEIGHT));
    delete tableModel;
    connect(ui->cleanWsSelectAllButton, &QPushButton::clicked, this, [this]{ mWorkspaceModel->setSelection(Qt::Checked); });
    connect(ui->cleanWsDeselectAllButton, &QPushButton::clicked, this, [this]{ mWorkspaceModel->setSelection(Qt::Unchecked); });

    connect(ui->sbPrecision, &QSpinBox::valueChanged, this, &SettingsDialog::setModified);
    connect(ui->cbFormat, &QComboBox::currentIndexChanged, this, &SettingsDialog::setModified);
    connect(ui->cbSqueezeDefaults, &QCheckBox::checkStateChanged, this, &SettingsDialog::setModified);
    connect(ui->cbSqueezeTrailingZeroes, &QCheckBox::checkStateChanged, this, &SettingsDialog::setModified);
    connect(ui->sbPrecision, &QSpinBox::valueChanged, this, &SettingsDialog::updateNumericalPrecision);
    connect(ui->cbFormat, &QComboBox::currentIndexChanged, this, &SettingsDialog::updateNumericalPrecision);
    connect(ui->cbSqueezeTrailingZeroes, &QCheckBox::checkStateChanged, this, &SettingsDialog::updateNumericalPrecision);

    gdxviewer::NumericalFormatController::initPrecisionSpinBox(ui->sbPrecision);
    gdxviewer::NumericalFormatController::initFormatComboBox(ui->cbFormat);
    for (gdxviewer::ChartWidget::Style style : gdxviewer::ChartWidget::styles()) {
        ui->cb_gdxChartTypeLowDim->addItem(gdxviewer::ChartWidget::styleName(style), gdxviewer::ChartWidget::styleKey(style));
        ui->cb_gdxChartTypeHighDim->addItem(gdxviewer::ChartWidget::styleName(style), gdxviewer::ChartWidget::styleKey(style));
    }

    initColorPage();
    loadSettings();

    QString tip("<p style='white-space:pre'>A comma separated list of extensions (e.g.&quot;gms, inc&quot;)."
    "<br>These files can be executed, selected as main file,<br>and the syntax will be highlighted.<br><br>"
    "<i>The following extensions will be automatically removed:<br>%1</i></p>");
    QStringList invalidGms = FileType::invalidUserGamsTypes();
    invalidGms.removeAll("");
    ui->edUserGamsTypes->setToolTip(tip.arg(invalidGms.join(", ")));
    tip = "<p style='white-space:pre'>A comma separated list of extensions (e.g.&quot;log, put&quot;)<br>"
    "On external changes, files of this type will be reloaded automatically.";
    ui->edAutoReloadTypes->setToolTip(tip);
    ui->cb_EnableLog->setToolTip("Logfile location: " + CommonPaths::studioDocumentsDir() + "/studio.log");



    connect(this, &SettingsDialog::finished, this, []() {
       Settings::settings()->unblock();
    });
    // connections to track modified status
    connect(ui->txt_workspace, &QLineEdit::textChanged, this, &SettingsDialog::setModified);
    connect(ui->cb_skipwelcome, &QCheckBox::clicked, this, &SettingsDialog::setModified);
    connect(ui->cb_hideCrashPopup, &QCheckBox::clicked, this, &SettingsDialog::setModified);
    connect(ui->cb_restoretabs, &QCheckBox::clicked, this, &SettingsDialog::setModified);
    connect(ui->cb_autosave, &QCheckBox::clicked, this, &SettingsDialog::setModified);
    connect(ui->cb_openlst, &QCheckBox::clicked, this, &SettingsDialog::setModified);
    connect(ui->cb_jumptoerror, &QCheckBox::clicked, this, &SettingsDialog::setModified);
    connect(ui->cb_foregroundOnDemand, &QCheckBox::clicked, this, &SettingsDialog::setModified);
    connect(ui->cb_EnableLog, &QCheckBox::clicked, this, &SettingsDialog::setModified);
    connect(ui->rb_openInCurrentProject, &QRadioButton::toggled, this, &SettingsDialog::setModified);
    connect(ui->cb_optionsStore, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &SettingsDialog::setModified);
    connect(ui->cb_dynamicMainFile, &QCheckBox::toggled, this, &SettingsDialog::setModified);
    connect(ui->cbGspNeedsMainFile, &QCheckBox::toggled, this, &SettingsDialog::setModified);
    connect(ui->sbGspByFileCount, &QSpinBox::valueChanged, this, [this]() {
        mEvalGspFileCount = true;
        setModified();
    });
    connect(ui->cbThemes, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &SettingsDialog::setModified);
    connect(ui->cbThemes, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &SettingsDialog::appearanceIndexChanged);
    connect(ui->fontComboBox, &QFontComboBox::currentFontChanged, this, &SettingsDialog::setModified);
    connect(ui->sb_fontsize, QOverload<int>::of(&QSpinBox::valueChanged), this, &SettingsDialog::setModified);
    connect(ui->sb_tabsize, QOverload<int>::of(&QSpinBox::valueChanged), this, &SettingsDialog::setModified);
    connect(ui->sb_highlightBound, QOverload<int>::of(&QSpinBox::valueChanged), this, [this]() {
        mNeedRehighlight = true;
        setModified();
    });
    connect(ui->sb_highlightMaxLines, QOverload<int>::of(&QSpinBox::valueChanged), this, [this]() {
        mNeedRehighlight = true;
        setModified();
    });
    connect(ui->cb_showlinenr, &QCheckBox::clicked, this, &SettingsDialog::setModified);
    connect(ui->cb_linewrap_editor, &QCheckBox::clicked, this, &SettingsDialog::setModified);
    connect(ui->cb_linewrap_process, &QCheckBox::clicked, this, &SettingsDialog::setModified);
    connect(ui->cb_clearlog, &QCheckBox::clicked, this, &SettingsDialog::setModified);
    connect(ui->cb_highlightUnderCursor, &QCheckBox::clicked, this, &SettingsDialog::setModified);
    connect(ui->cb_highlightcurrent, &QCheckBox::clicked, this, &SettingsDialog::setModified);
    connect(ui->cb_autoindent, &QCheckBox::clicked, this, &SettingsDialog::setModified);
    connect(ui->cb_writeLog, &QCheckBox::clicked, this, &SettingsDialog::setModified);
    connect(ui->sb_nrLogBackups, QOverload<int>::of(&QSpinBox::valueChanged), this, &SettingsDialog::setModified);
    connect(ui->cb_autoclose, &QCheckBox::clicked, this, &SettingsDialog::setModified);
    connect(ui->cb_completerAutoOpen, &QCheckBox::clicked, this, &SettingsDialog::setModified);
    connect(ui->cb_completerCasing, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &SettingsDialog::setModified);
    connect(ui->cb_autoFoldDco, &QCheckBox::clicked, this, &SettingsDialog::setModified);
    connect(ui->cb_smartTooltip, &QCheckBox::clicked, this, &SettingsDialog::setModified);
    connect(ui->confirmNeosCheckBox, &QCheckBox::clicked, this, &SettingsDialog::setModified);
    connect(ui->cbEngineStoreToken, &QCheckBox::clicked, this, &SettingsDialog::setModified);
    connect(ui->sbEngineExpireValue, QOverload<int>::of(&QSpinBox::valueChanged), this, &SettingsDialog::setModified);
    connect(ui->cbEngineExpireType, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &SettingsDialog::setModified);

    connect(ui->cb_gdxDefaultSymbolView, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &SettingsDialog::setModified);
    connect(ui->cb_gdxChartTypeLowDim, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &SettingsDialog::setModified);
    connect(ui->cb_gdxChartTypeHighDim, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &SettingsDialog::setModified);
    connect(ui->cb_gdxChartFloating, &QCheckBox::clicked, this, &SettingsDialog::setModified);
    connect(ui->sb_gdxChartMaxOpen, QOverload<int>::of(&QSpinBox::valueChanged), this, &SettingsDialog::setModified);
    connect(ui->sb_gdxChartMaxCategories, QOverload<int>::of(&QSpinBox::valueChanged), this, &SettingsDialog::setModified);
    connect(ui->sb_gdxChartMaxSeries, QOverload<int>::of(&QSpinBox::valueChanged), this, &SettingsDialog::setModified);
    connect(ui->sb_gdxChartMaxRecords, QOverload<int>::of(&QSpinBox::valueChanged), this, &SettingsDialog::setModified);
    connect(ui->rb_decSepStudio, &QRadioButton::toggled, this, &SettingsDialog::setModified);
    connect(ui->rb_decSepLocale, &QRadioButton::toggled, this, &SettingsDialog::setModified);
    connect(ui->rb_decSepCustom, &QRadioButton::toggled, this, &SettingsDialog::setModified);
    connect(ui->cbLevel, &QCheckBox::checkStateChanged, this, &SettingsDialog::setModified);
    connect(ui->cbMarginal, &QCheckBox::checkStateChanged, this, &SettingsDialog::setModified);
    connect(ui->cbLower, &QCheckBox::checkStateChanged, this, &SettingsDialog::setModified);
    connect(ui->cbUpper, &QCheckBox::checkStateChanged, this, &SettingsDialog::setModified);
    connect(ui->cbScale, &QCheckBox::checkStateChanged, this, &SettingsDialog::setModified);

    connect(ui->edUserGamsTypes, &QLineEdit::textEdited, this, &SettingsDialog::setModified);
    connect(ui->cbSwitchDefaultWorkDir, &QCheckBox::clicked, this, &SettingsDialog::setModified);
    connect(ui->edAutoReloadTypes, &QLineEdit::textEdited, this, &SettingsDialog::setModified);
    connect(ui->cleanWsBox, &QCheckBox::clicked, this, &SettingsDialog::setModified);
    connect(mCleanupFilterModel, &CleanupFilterModel::dataChanged, this, &SettingsDialog::setModified);
    connect(mWorkspaceModel, &CleanupWorkspaceModel::dataChanged, this, &SettingsDialog::setModified);
    connect(ui->cleanDryButton, &QPushButton::clicked, this, [this]{ cleanupWorkspaces(true); });
    connect(ui->cleanNowButton, &QPushButton::clicked, this, [this]{ cleanupWorkspaces(false); });
    connect(ui->cb_userLib, &QComboBox::editTextChanged, this, &SettingsDialog::setAndCheckUserLib);
    connect(ui->overrideExistingOptionCheckBox, &QCheckBox::clicked, this, &SettingsDialog::setModified);
    connect(ui->addCommentAboveCheckBox, &QCheckBox::clicked, this, &SettingsDialog::setModified);
    connect(ui->addEOLCommentCheckBox, &QCheckBox::clicked, this, &SettingsDialog::setModified);
    connect(ui->deleteCommentAboveCheckbox, &QCheckBox::clicked, this, &SettingsDialog::setModified);
    connect(ui->miroEdit, &QLineEdit::textChanged, this, &SettingsDialog::setModified);
    connect(ui->miroEdit, &QLineEdit::textChanged, this, &SettingsDialog::miroPathTextChanged);
    connect(ui->updateBrowser, &QTextBrowser::anchorClicked, this, &SettingsDialog::anchorClicked);
    connect(ui->autoUpdateBox, &QCheckBox::clicked, this, [this](bool checked){
        ui->updateIntervalBox->setEnabled(checked);
        bool current = mSettings->toInt(skAutoUpdateCheck) > 0 ? true : false;
        setModifiedStatus(checked != current);
    });
    adjustSize();

    connect(ui->checkUpdateButton, &QPushButton::clicked, this, &SettingsDialog::checkForUpdates);
    connect(ui->updateIntervalBox, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged), this, [this]{
        ui->nextCheckLabel->setText(nextCheckDate().toString());
        setModifiedStatus(true);
    });
    connect(ui->gamsEdit, &QLineEdit::textChanged, this, [this]() {
        setModifiedStatus(true);
        checkGamsSystemDir(false);
    } );

    ui->edUserGamsTypes->installEventFilter(this);
    ui->edAutoReloadTypes->installEventFilter(this);
    ui->gamsEdit->installEventFilter(this);
    setModifiedStatus(false);
}

void SettingsDialog::loadSettings()
{
    mSettings->loadFile(Settings::scUser);
    mSettings->loadFile(Settings::scTheme);
    int pickedTheme = mSettings->toInt(skEdAppearance);
    ViewHelper::changeAppearance(pickedTheme);

    // general tab page
    ui->txt_workspace->setText(mSettings->toString(skDefaultWorkspace));
    ui->cb_skipwelcome->setChecked(mSettings->toBool(skSkipWelcomePage));
    ui->cb_hideCrashPopup->setChecked(mSettings->toBool(skHideCrashPopup));
    ui->cb_restoretabs->setChecked(mSettings->toBool(skRestoreTabs));
    ui->cb_autosave->setChecked(mSettings->toBool(skAutosaveOnRun));
    ui->cb_openlst->setChecked(mSettings->toBool(skOpenLst));
    ui->cb_jumptoerror->setChecked(mSettings->toBool(skJumpToError));
    ui->cb_foregroundOnDemand->setChecked(mSettings->toBool(skForegroundOnDemand));
    (mSettings->toBool(skOpenInCurrent) ? ui->rb_openInCurrentProject : ui->rb_openInAnyProject)->setChecked(true);
    ui->cb_EnableLog->setChecked(mSettings->toBool(skEnableLog));
    ui->cb_optionsStore->setCurrentIndex(mSettings->toBool(skOptionsPerMainFile) ? 1: 0);
    ui->cb_dynamicMainFile->setChecked(mSettings->toBool(skDynamicMainFile));
    ui->cbGspNeedsMainFile->setChecked(mSettings->toBool(skProGspNeedsMain));
    ui->sbGspByFileCount->setValue(mSettings->toInt(skProGspByFileCount));

    // editor tab page
    ui->fontComboBox->setCurrentFont(QFont(mSettings->toString(skEdFontFamily)));
    ui->sb_fontsize->setValue(mSettings->toInt(skEdFontSize));
    ui->cb_showlinenr->setChecked(mSettings->toBool(skEdShowLineNr));
    ui->sb_tabsize->setValue(mSettings->toInt(skEdTabSize));
    ui->sb_highlightBound->setValue(mSettings->toInt(skEdHighlightBound));
    ui->sb_highlightMaxLines->setValue(mSettings->toInt(skEdHighlightMaxLines));
    ui->cb_linewrap_editor->setChecked(mSettings->toBool(skEdLineWrapEditor));
    ui->cb_linewrap_process->setChecked(mSettings->toBool(skEdLineWrapProcess));
    ui->cb_clearlog->setChecked(mSettings->toBool(skEdClearLog));
    ui->cb_highlightUnderCursor->setChecked(mSettings->toBool(skEdWordUnderCursor));
    ui->cb_highlightcurrent->setChecked(mSettings->toBool(skEdHighlightCurrentLine));
    ui->cb_autoSelectCopy->setChecked(mSettings->toBool(skEdAutoSelectCopy));
    ui->cb_autoindent->setChecked(mSettings->toBool(skEdAutoIndent));
    ui->cb_writeLog->setChecked(mSettings->toBool(skEdWriteLog));
    ui->sb_nrLogBackups->setValue(mSettings->toInt(skEdLogBackupCount));
    ui->cb_autoclose->setChecked(mSettings->toBool(skEdAutoCloseBraces));
    ui->cb_completerAutoOpen->setChecked(mSettings->toBool(skEdCompleterAutoOpen));
    ui->cb_completerCasing->setCurrentIndex(mSettings->toInt(skEdCompleterCasing));
    ui->cb_autoFoldDco->setChecked(mSettings->toBool(skEdFoldedDcoOnOpen));
    ui->cb_smartTooltip->setChecked(mSettings->toBool(skEdSmartTooltipHelp));

    // Remote page
    ui->miroEdit->setText(QDir::toNativeSeparators(mSettings->toString(skMiroInstallPath)));
    if (ui->miroEdit->text().isEmpty()) {
        auto path = QDir::toNativeSeparators(miro::MiroCommon::path());
        ui->miroEdit->setText(path);
        mSettings->setString(skMiroInstallPath, path);
    }
    ui->confirmNeosCheckBox->setChecked(mSettings->toBool(skNeosAutoConfirm));
    ui->cbEngineStoreToken->setChecked(mSettings->toBool(skEngineStoreUserToken));
    mEngineInitialExpire = mSettings->toInt(skEngineAuthExpire);
    if (mEngineInitialExpire % (60*24) == 0) ui->cbEngineExpireType->setCurrentIndex(2);
    else if (mEngineInitialExpire % 60 == 0) ui->cbEngineExpireType->setCurrentIndex(1);
    ui->cbEngineExpireType->setCurrentIndex(mEngineInitialExpire % (60*24) ? mEngineInitialExpire % 60 ? 0 : 1 : 2);
    ui->sbEngineExpireValue->setValue(mEngineInitialExpire / (mEngineInitialExpire % (60*24) ? mEngineInitialExpire % 60 ? 1 : 60 : (60*24)));

    // color page
    Theme::instance()->readUserThemes(mSettings->toList(SettingsKey::skUserThemes));
    disconnect(ui->cbThemes, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &SettingsDialog::appearanceIndexChanged);
    while (ui->cbThemes->count() > mFixedThemeCount)
        ui->cbThemes->removeItem(ui->cbThemes->count()-1);
    QStringList themes = Theme::instance()->themes();
    for (int i = mFixedThemeCount; i < Theme::instance()->themeCount(); ++i) {
        ui->cbThemes->addItem(themes.at(i));
    }
    connect(ui->cbThemes, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &SettingsDialog::appearanceIndexChanged);
    ui->cbThemes->setCurrentIndex(mSettings->toInt(skEdAppearance));
    setThemeEditable(mSettings->toInt(skEdAppearance) >= mFixedThemeCount);

    // GDX Viewer
    ui->cb_gdxDefaultSymbolView->setCurrentIndex(mSettings->toInt(skGdxDefaultSymbolView));
    ui->cb_gdxChartTypeLowDim->setCurrentIndex(qMax(0, ui->cb_gdxChartTypeLowDim->findData(mSettings->toString(skGdxChartTypeLowDim))));
    ui->cb_gdxChartTypeHighDim->setCurrentIndex(qMax(0, ui->cb_gdxChartTypeHighDim->findData(mSettings->toString(skGdxChartTypeHighDim))));
    ui->cb_gdxChartFloating->setChecked(mSettings->toBool(skGdxChartFloating));
    ui->sb_gdxChartMaxOpen->setValue(mSettings->toInt(skGdxChartMaxOpen));
    ui->sb_gdxChartMaxCategories->setValue(mSettings->toInt(skGdxChartMaxCategories));
    ui->sb_gdxChartMaxSeries->setValue(mSettings->toInt(skGdxChartMaxSeries));
    ui->sb_gdxChartMaxRecords->setValue(mSettings->toInt(skGdxChartMaxRecords));
    int decimalSeparator = mSettings->toInt(skGdxDecSepCopy);
    switch (decimalSeparator) {
        case 0: ui->rb_decSepStudio->setChecked(true); break;
        case 1: ui->rb_decSepLocale->setChecked(true); break;
        case 2: ui->rb_decSepCustom->setChecked(true); break;
        default: ui->rb_decSepStudio->setChecked(true); break;
    }
    ui->le_decSepCustom->setText(mSettings->toString(skGdxCustomDecSepCopy));

    ui->cbLevel->setChecked(mSettings->toBool(skGdxDefaultShowLevel));
    ui->cbMarginal->setChecked(mSettings->toBool(skGdxDefaultShowMarginal));
    ui->cbLower->setChecked(mSettings->toBool(skGdxDefaultShowLower));
    ui->cbUpper->setChecked(mSettings->toBool(skGdxDefaultShowUpper));
    ui->cbScale->setChecked(mSettings->toBool(skGdxDefaultShowScale));
    ui->cbSqueezeDefaults->setChecked(mSettings->toBool(skGdxDefaultSqueezeDefaults));
    ui->cbSqueezeTrailingZeroes->setChecked(mSettings->toBool(skGdxDefaultSqueezeZeroes));
    ui->cbFormat->setCurrentIndex(mSettings->toInt(skGdxDefaultFormat));
    ui->sbPrecision->setValue(mSettings->toInt(skGdxDefaultPrecision));
    mRestoreSqZeroes = mSettings->toBool(skGdxDefaultRestoreSqueezeZeroes);

    // misc page
    ui->edUserGamsTypes->setText(changeSeparators(mSettings->toString(skUserGamsTypes), ", "));
    ui->edAutoReloadTypes->setText(changeSeparators(mSettings->toString(skAutoReloadTypes), ", "));
    ui->cb_userLib->clear();
    ui->cb_userLib->addItems(mSettings->toString(skUserModelLibraryDir).split(',', Qt::SkipEmptyParts));
    ui->cb_userLib->setCurrentIndex(0);
    ui->cleanWsBox->setChecked(mSettings->toBool(skCleanUpWorkspace));
    ui->enableHelpCheckBox->setChecked(mSettings->toBool(skSupressWebEngine));

    // workspace page
    ui->cbSwitchDefaultWorkDir->setChecked(mSettings->toBool(skSwitchDefaultWorkDir));
    QVariantMap filters = mSettings->toMap(skCleanUpWorkspaceFilter);
    updateCleanupFilterList(filters);
    QVariantMap workspaces = mSettings->toMap(skCleanUpWorkspaceDirectories);
    updateWorkspaceList(workspaces);

    // solver option editor
    ui->overrideExistingOptionCheckBox->setChecked(mSettings->toBool(skSoOverrideExisting));
    ui->addCommentAboveCheckBox->setChecked(mSettings->toBool(skSoAddCommentAbove));
    ui->addEOLCommentCheckBox->setChecked(mSettings->toBool(skSoAddEOLComment));
    ui->deleteCommentAboveCheckbox->setChecked(mSettings->toBool(skSoDeleteCommentsAbove));

    // update page
    ui->autoUpdateBox->setCheckState(mSettings->toInt(skAutoUpdateCheck) > 0 ? Qt::Checked : Qt::Unchecked);
    ui->updateIntervalBox->setEnabled(mSettings->toInt(skAutoUpdateCheck) > 0);
    ui->updateIntervalBox->setCurrentIndex(mSettings->toInt(skUpdateInterval));
    mLastCheckDate = mSettings->toDate(skLastUpdateCheckDate);
    ui->lastCheckLabel->setText(mLastCheckDate.toString());
    ui->nextCheckLabel->setText(nextCheckDate().toString());

    // GAMS system directory
    QString sysdir = mSettings->toString(skSystemDirectory);
    ui->gamsEdit->setText(QDir::toNativeSeparators(sysdir));

    QTimer::singleShot(0, this, &SettingsDialog::afterLoad);
}

void SettingsDialog::on_tabWidget_currentChanged(int index)
{
    if (mInitializing && ui->tabWidget->widget(index) == ui->tabColors) {
        mInitializing = false;
        for (ThemeWidget *wid : std::as_const(mColorWidgets)) {
            wid->refresh();
        }
    }
}

void SettingsDialog::setModified()
{
    setModifiedStatus(true);
}

void SettingsDialog::setModifiedStatus(bool status)
{
    isModified = status;
    ui->buttonBox->button(QDialogButtonBox::Apply)->setEnabled(status);
}

bool SettingsDialog::miroSettingsEnabled() const
{
    return mMiroSettingsEnabled;
}

void SettingsDialog::setMiroSettingsEnabled(bool enabled)
{
    mMiroSettingsEnabled = enabled;
    ui->miroEdit->setEnabled(enabled);
    ui->miroBrowseButton->setEnabled(enabled);
}

bool SettingsDialog::preventThemeChanging()
{
    if (isVisible()) return true;
    return false;
}

bool SettingsDialog::hasDelayedBaseThemeChange()
{
    return mDelayedBaseThemeChange;
}

// save settings from ui to qsettings
void SettingsDialog::saveSettings()
{
    // general page
    mSettings->setString(skDefaultWorkspace, ui->txt_workspace->text());
    CommonPaths::setDefaultWorkingDir(ui->txt_workspace->text());
    QDir workspace(ui->txt_workspace->text());
    if (!workspace.exists())
        workspace.mkpath(".");

    mSettings->setBool(skSkipWelcomePage, ui->cb_skipwelcome->isChecked());
    mSettings->setBool(skHideCrashPopup, ui->cb_hideCrashPopup->isChecked());
    mSettings->setBool(skRestoreTabs, ui->cb_restoretabs->isChecked());
    mSettings->setBool(skAutosaveOnRun, ui->cb_autosave->isChecked());
    mSettings->setBool(skOpenLst, ui->cb_openlst->isChecked());
    mSettings->setBool(skJumpToError, ui->cb_jumptoerror->isChecked());
    mSettings->setBool(skForegroundOnDemand, ui->cb_foregroundOnDemand->isChecked());
    mSettings->setBool(skOpenInCurrent, ui->rb_openInCurrentProject->isChecked());
    mSettings->setBool(skEnableLog, ui->cb_EnableLog->isChecked());
    mSettings->setBool(skOptionsPerMainFile, ui->cb_optionsStore->currentIndex() == 1);
    mSettings->setBool(skDynamicMainFile, ui->cb_dynamicMainFile->isChecked());
    mSettings->setBool(skProGspNeedsMain, ui->cbGspNeedsMainFile->isChecked());
    mSettings->setInt(skProGspByFileCount, ui->sbGspByFileCount->value());

    // editor page
    mSettings->setString(skEdFontFamily, ui->fontComboBox->currentFont().family());
    mSettings->setInt(skEdFontSize, ui->sb_fontsize->value());
    mSettings->setBool(skEdShowLineNr, ui->cb_showlinenr->isChecked());
    mSettings->setInt(skEdTabSize, ui->sb_tabsize->value());
    mSettings->setInt(skEdHighlightBound, ui->sb_highlightBound->value());
    mSettings->setInt(skEdHighlightMaxLines, ui->sb_highlightMaxLines->value());
    mSettings->setBool(skEdLineWrapEditor, ui->cb_linewrap_editor->isChecked());
    mSettings->setBool(skEdLineWrapProcess, ui->cb_linewrap_process->isChecked());
    mSettings->setBool(skEdClearLog, ui->cb_clearlog->isChecked());
    mSettings->setBool(skEdWordUnderCursor, ui->cb_highlightUnderCursor->isChecked());
    mSettings->setBool(skEdHighlightCurrentLine, ui->cb_highlightcurrent->isChecked());
    mSettings->setBool(skEdAutoSelectCopy, ui->cb_autoSelectCopy->isChecked());
    mSettings->setBool(skEdAutoIndent, ui->cb_autoindent->isChecked());
    mSettings->setBool(skEdWriteLog, ui->cb_writeLog->isChecked());
    mSettings->setInt(skEdLogBackupCount, ui->sb_nrLogBackups->value());
    mSettings->setBool(skEdAutoCloseBraces, ui->cb_autoclose->isChecked());
    mSettings->setBool(skEdCompleterAutoOpen, ui->cb_completerAutoOpen->isChecked());
    mSettings->setInt(skEdCompleterCasing, ui->cb_completerCasing->currentIndex());
    mSettings->setBool(skEdFoldedDcoOnOpen, ui->cb_autoFoldDco->isChecked());
    mSettings->setBool(skEdSmartTooltipHelp, ui->cb_smartTooltip->isChecked());

    // Remote page
    auto miroPath = ui->miroEdit->text();
#ifdef __APPLE__
    if (miroPath.contains(miro::MIRO_MACOS_APP_BUNDLE_NAME) &&
            !miroPath.endsWith(miro::MIRO_MACOS_APP_BUNDLE_POSTFIX)) {
        miroPath.append(miro::MIRO_MACOS_APP_BUNDLE_POSTFIX);
        ui->miroEdit->setText(QDir(miroPath).absolutePath());
    }
#endif
    mSettings->setString(skMiroInstallPath, miroPath);
    mSettings->setBool(skNeosAutoConfirm, ui->confirmNeosCheckBox->isChecked());
    mSettings->setBool(skEngineStoreUserToken, ui->cbEngineStoreToken->isChecked());
    if (mEngineInitialExpire != mSettings->toInt(skEngineAuthExpire) || !ui->cbEngineStoreToken->isChecked()) {
        mEngineInitialExpire = mSettings->toInt(skEngineAuthExpire);
        mSettings->setString(skEngineUserToken, QString());
        QVariantList recent = mSettings->toList(skEngineRecent);
        for (QVariant &item : recent) {
            QVariantHash hash = item.toHash();
            hash.remove("userToken");
            item = hash;
        }
        mSettings->setList(skEngineRecent, recent);
    } else
        emit persistToken();
    int factor = ui->cbEngineExpireType->currentIndex() ? ui->cbEngineExpireType->currentIndex()>1 ? (60*24) : 60 : 1;
    mSettings->setInt(skEngineAuthExpire, ui->sbEngineExpireValue->value() * factor);

    // colors page
    mSettings->setInt(skEdAppearance, ui->cbThemes->currentIndex());
    mSettings->setInt(skCurrentTheme, ui->cbThemes->currentIndex());
    mSettings->setList(SettingsKey::skUserThemes, Theme::instance()->writeUserThemes());

    // GDX Viewer
    mSettings->setInt(skGdxDefaultSymbolView, ui->cb_gdxDefaultSymbolView->currentIndex());
    mSettings->setString(skGdxChartTypeLowDim, ui->cb_gdxChartTypeLowDim->currentData().toString());
    mSettings->setString(skGdxChartTypeHighDim, ui->cb_gdxChartTypeHighDim->currentData().toString());
    mSettings->setBool(skGdxChartFloating, ui->cb_gdxChartFloating->isChecked());
    mSettings->setInt(skGdxChartMaxOpen, ui->sb_gdxChartMaxOpen->value());
    mSettings->setInt(skGdxChartMaxCategories, ui->sb_gdxChartMaxCategories->value());
    mSettings->setInt(skGdxChartMaxSeries, ui->sb_gdxChartMaxSeries->value());
    mSettings->setInt(skGdxChartMaxRecords, ui->sb_gdxChartMaxRecords->value());
    int decimalSeparator = 0;
    if (ui->rb_decSepStudio->isChecked())
        decimalSeparator = 0;
    else if (ui->rb_decSepLocale->isChecked())
        decimalSeparator = 1;
    else if (ui->rb_decSepCustom->isChecked())
        decimalSeparator = 2;
    mSettings->setInt(skGdxDecSepCopy, decimalSeparator);
    mSettings->setString(skGdxCustomDecSepCopy, ui->le_decSepCustom->text());

    mSettings->setBool(skGdxDefaultShowLevel, ui->cbLevel->isChecked());
    mSettings->setBool(skGdxDefaultShowMarginal, ui->cbMarginal->isChecked());
    mSettings->setBool(skGdxDefaultShowLower, ui->cbLower->isChecked());
    mSettings->setBool(skGdxDefaultShowUpper, ui->cbUpper->isChecked());
    mSettings->setBool(skGdxDefaultShowScale, ui->cbScale->isChecked());

    mSettings->setBool(skGdxDefaultSqueezeDefaults, ui->cbSqueezeDefaults->isChecked());
    mSettings->setBool(skGdxDefaultSqueezeZeroes, ui->cbSqueezeTrailingZeroes->isChecked());
    mSettings->setInt(skGdxDefaultFormat, ui->cbFormat->currentIndex());
    mSettings->setInt(skGdxDefaultPrecision, ui->sbPrecision->value());
    mSettings->setBool(skGdxDefaultRestoreSqueezeZeroes, mRestoreSqZeroes);

    // misc page
    QStringList suffs = FileType::validateSuffixList(ui->edUserGamsTypes->text());
    ui->edUserGamsTypes->setText(suffs.join(", "));
    mSettings->setString(skUserGamsTypes, suffs.join(","));
    ui->edAutoReloadTypes->setText(changeSeparators(ui->edAutoReloadTypes->text(), ", "));
    mSettings->setString(skAutoReloadTypes, changeSeparators(ui->edAutoReloadTypes->text(), ","));
    mSettings->setBool(skCleanUpWorkspace, ui->cleanWsBox->isChecked());
    mSettings->setBool(skSupressWebEngine, ui->enableHelpCheckBox->isChecked());

    // workspace page
    mSettings->setBool(skSwitchDefaultWorkDir, ui->cbSwitchDefaultWorkDir->isChecked());
    QVariantMap filters;
    for (const auto& filter : mCleanupFilterModel->data()->items()) {
        QList<QVariant> values { filter->checked() ? true : false, filter->description() };
        filters[filter->filter()] = values;
    }
    mSettings->setMap(skCleanUpWorkspaceFilter, filters);
    QVariantMap workspaces;
    for (const auto& workspace : mWorkspaceModel->workspaces()) {
        if (workspace.checkState)
            workspaces[workspace.workspace] = QVariant::fromValue(true);
    }
    mSettings->setMap(skCleanUpWorkspaceDirectories, workspaces);

    // user model library
    prependUserLib();
    QStringList userModelHist;
    for (int i = 0; i < ui->cb_userLib->model()->rowCount(); ++i) {
        QString path = ui->cb_userLib->itemText(i).trimmed();
        if (!path.isEmpty())
            userModelHist << path;
    }
    mSettings->setString(skUserModelLibraryDir, userModelHist.join(','));

    // solver option editor
    mSettings->setBool(skSoOverrideExisting, ui->overrideExistingOptionCheckBox->isChecked());
    mSettings->setBool(skSoAddCommentAbove, ui->addCommentAboveCheckBox->isChecked());
    mSettings->setBool(skSoAddEOLComment, ui->addEOLCommentCheckBox->isChecked());
    mSettings->setBool(skSoDeleteCommentsAbove, ui->deleteCommentAboveCheckbox->isChecked());

    // Check gams update
    mSettings->setInt(skAutoUpdateCheck, ui->autoUpdateBox->isChecked());
    mSettings->setInt(skUpdateInterval, ui->updateIntervalBox->currentIndex());
    mSettings->setDate(skLastUpdateCheckDate, mLastCheckDate);
    mSettings->setDate(skNextUpdateCheckDate, nextCheckDate());

    // GAMS system directory
    QString path = ui->gamsEdit->text().isEmpty() ? CommonPaths::systemDir()
                                                  : QDir::fromNativeSeparators(ui->gamsEdit->text());
    QDir gamsDir(path);
    QFileInfo fi(path + "/gamsstmp.txt");

    if (gamsDir.exists() && fi.exists()
        && QDir::fromNativeSeparators(ui->gamsEdit->text()) != mSettings->toString(skSystemDirectory)) {
        QString msg("The GAMS system directory has changed. Please restart Studio.");
        mMain->appendSystemLogWarning(msg);
        mSettings->setString(skSystemDirectory, QDir::fromNativeSeparators(ui->gamsEdit->text()));
        CommonPaths::setSystemDir(path);
    } else {
        ui->gamsEdit->setText(QDir::toNativeSeparators(mSettings->toString(skSystemDirectory)));
        ui->gamsLabel->setText(QString());
    }

    // done
    mSettings->unblock();
    mSettings->save();
    mSettings->block();
    setModifiedStatus(false);
    if (mNeedRehighlight) {
        emit rehighlight();
        mNeedRehighlight = false;
    }
    if (mEvalGspFileCount) {
        emit evalGspFileCount();
        mEvalGspFileCount = false;
    }
}

void SettingsDialog::on_btn_browse_clicked()
{
    QString workspace = ui->txt_workspace->text();
    QFileDialog filedialog(this, "Choose default working directory", workspace);
    filedialog.setOption(QFileDialog::ShowDirsOnly, true);
    filedialog.setFileMode(QFileDialog::Directory);

    if (filedialog.exec())
        workspace = filedialog.selectedFiles().at(0);

    ui->txt_workspace->setText(workspace);
}

void SettingsDialog::on_buttonBox_clicked(QAbstractButton *button)
{
    if (button != ui->buttonBox->button(QDialogButtonBox::Cancel)) {
        saveSettings();
        emit userGamsTypeChanged();
    } else { // reject
        loadSettings(); // reset instantly applied changes (such as colors, font and -size)
        themeModified();
    }
    emit updateExtraSelections();
    emit editorLineWrappingChanged();
}

void SettingsDialog::on_fontComboBox_currentIndexChanged(int index)
{
    emit editorFontChanged(ui->sb_fontsize->value(), ui->fontComboBox->itemText(index));
}

void SettingsDialog::on_sb_fontsize_valueChanged(int size)
{
    emit editorFontChanged(size, ui->fontComboBox->currentFont().family());
}

void SettingsDialog::on_sb_tabsize_valueChanged(int size)
{
    emit editorTabSizeChanged(size);
}

void SettingsDialog::prepareModifyTheme()
{
    if (Theme::instance()->activeTheme() < mFixedThemeCount)
        on_btCopyTheme_clicked();
}

void SettingsDialog::appearanceIndexChanged(int index)
{
    ViewHelper::changeAppearance(index);
    setThemeEditable(index >= mFixedThemeCount);
    QTimer::singleShot(0, this, [this]() {
        themeModified();
    });
}

void SettingsDialog::editorBaseColorChanged()
{
    QColor color = Theme::color(Theme::Edit_text);
    Theme::setColor(Theme::Syntax_formula, color);
    Theme::setColor(Theme::Syntax_neutral, color);
}

void SettingsDialog::afterLoad()
{
    setModifiedStatus(false);
    checkGamsSystemDir(true);
    mNeedRehighlight = false;
}

void SettingsDialog::hintTextChanged(const QString &text)
{
    ui->laHint->setText(text);
}

void SettingsDialog::themeModified(bool emitThemeChange)
{
    setModified();
    if (emitThemeChange)
        emit themeChanged(true);
    for (ThemeWidget *wid : std::as_const(mColorWidgets)) {
        wid->refresh();
    }
}

void SettingsDialog::on_tb_userLibSelect_clicked()
{
    QString path = ui->cb_userLib->currentText();
    if (!QFileInfo::exists(path))
        path = mSettings->toString(skUserModelLibraryDir).split(",", Qt::SkipEmptyParts).first();

    QFileDialog *fd = new QFileDialog(this, "Select User Library Folder", path);
    fd->setAcceptMode(QFileDialog::AcceptOpen);
    fd->setFileMode(QFileDialog::Directory);
    connect(fd, &QFileDialog::finished, this, [this, fd](int res) {
        const QStringList selFiles = fd->selectedFiles();
        if (res && !selFiles.isEmpty())
            setAndCheckUserLib(selFiles.first());
        fd->deleteLater();
    });
    fd->open();
}

void SettingsDialog::on_tb_userLibRemove_clicked()
{
    QString path = ui->cb_userLib->currentText().trimmed();
    if (path.endsWith('/') || path.endsWith('\\'))
        path = path.left(path.length()-1);
    while (true) {
        int i = ui->cb_userLib->findText(path);
        if (i < 0) break;
        ui->cb_userLib->removeItem(i);
    }
    if (ui->cb_userLib->count() == 0)
        ui->cb_userLib->addItem(CommonPaths::userModelLibraryDir());
    ui->cb_userLib->setCurrentIndex(0);
}

void SettingsDialog::on_tb_userLibOpen_clicked()
{
    QDesktopServices::openUrl(QUrl::fromLocalFile(ui->cb_userLib->currentText().trimmed()));
}

int SettingsDialog::engineInitialExpire() const
{
    return mEngineInitialExpire;
}

void SettingsDialog::focusUpdateTab()
{
    setCheckForUpdateState();
    ui->tabWidget->setCurrentIndex(ui->tabWidget->count()-2);
    auto app = qobject_cast<Application*>(qApp);
    if (app && !app->skipCheckForUpdate()) {
        mC4U->checkForUpdate(Settings::settings()->toInt(skAutoUpdateCheck) > 0);
    }
}

void SettingsDialog::focusMiscTab()
{
    ui->tabWidget->setCurrentIndex(ui->tabWidget->count()-3);
}

void SettingsDialog::focusWorkspaceTab()
{
    ui->tabWidget->setCurrentIndex(ui->tabWidget->count()-1);
}

void SettingsDialog::closeEvent(QCloseEvent *event) {
    if (isModified) {
        QMessageBox msgBox;
        msgBox.setText("You have unsaved changes.");
        msgBox.setStandardButtons(QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
        int answer = msgBox.exec();

        if (answer == QMessageBox::Save) {
            saveSettings();
        } else if (answer == QMessageBox::Discard) {
            loadSettings();
        } else {
            event->setAccepted(false);
        }
    }
    mSettings->unblock();
    emit editorLineWrappingChanged();
}

bool SettingsDialog::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == ui->cbThemes && ui->cbThemes->isEditable()) {
        bool rename = false;
        if (event->type() == QEvent::KeyPress) {
            auto ke = static_cast<QKeyEvent*>(event);
            if (ke->key() == Qt::Key_Escape) {
                ui->cbThemes->setEditable(false);
                ui->cbThemes->removeEventFilter(this);
                return true;
            }
            if (ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter) {
                rename = true;
            }
        }
        if (event->type() == QEvent::FocusOut) {
            rename = true;
        }

        if (rename) {
            QString name = ui->cbThemes->currentText();
            name = Theme::instance()->renameActiveTheme(name);
            bool conflict = name != ui->cbThemes->currentText();
            int i = ui->cbThemes->currentIndex();
            ui->cbThemes->removeItem(i);
            i = Theme::instance()->themes().indexOf(name);
            int shift = mFixedThemeCount-Theme::instance()->fixedThemeCount();
            ui->cbThemes->insertItem(i+shift, name);
            ui->cbThemes->setCurrentIndex(i+shift);
            if (conflict) {
                ui->cbThemes->setFocus();
                ui->label_currentTheme->setStyleSheet("color:red;");
            } else {
                ui->label_currentTheme->setStyleSheet(QString());
                ui->cbThemes->setEditable(false);
                ui->cbThemes->removeEventFilter(this);
            }
            return true;
        }

    } else if ((watched == ui->edUserGamsTypes || watched == ui->edAutoReloadTypes) && event->type() == QEvent::ToolTip) {
        QWidget *edit = static_cast<QWidget*>(watched);
        QToolTip::showText(edit->mapToGlobal(QPoint(0, 6)), edit->toolTip());
        event->ignore();
        return true;

    } else if (watched == ui->gamsEdit && ui->gamsEdit->text().isEmpty() && event->type() == QEvent::MouseButtonDblClick) {
        ui->gamsEdit->setText(ui->gamsEdit->placeholderText());
        return true;
    }

    return false;
}

void SettingsDialog::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape)
        close();
    else
        QDialog::keyPressEvent(event);
}

void SettingsDialog::delayBaseThemeChange(bool valid)
{
    mDelayedBaseThemeChange = valid;
}

void SettingsDialog::open()
{
    loadSettings();
    setModifiedStatus(false);
    setWindowOpacity(0.0);  // hide the flicker if dark/light theme differs from OS
    QDialog::open();
    QTimer::singleShot(0, this, [this]() {
        setWindowOpacity(1.0);
    });
    mSettings->block();     // prevent changes from outside this dialog
}

SettingsDialog::~SettingsDialog()
{
    delete ui;
}

void SettingsDialog::on_btn_export_clicked()
{
    QString filePath = QFileDialog::getSaveFileName(this, "Export Settings",
                                                    CommonPaths::defaultWorkingDir()
                                                    + "/studiosettings.gus",
                                                    ViewHelper::dialogSettingsFileFilter());
    QFileInfo fi(filePath);
    if (fi.suffix().isEmpty()) filePath += ".gus";

    mSettings->exportSettings(filePath);
}

void SettingsDialog::on_btn_import_clicked()
{
    QString filePath = QFileDialog::getOpenFileName(this, "Import Settings",
                                                    CommonPaths::defaultWorkingDir(),
                                                    ViewHelper::dialogSettingsFileFilter());
    if (filePath == "") return;

    QMessageBox msgBox;
    msgBox.setIcon(QMessageBox::Warning);
    msgBox.setText("You are about to overwrite your local settings. Are you sure?");
    msgBox.setStandardButtons(QMessageBox::Ok | QMessageBox::Cancel);
    int answer = msgBox.exec();

    if (answer == QMessageBox::Ok) {
        mSettings->importSettings(filePath);
    }

    emit editorLineWrappingChanged();
    emit editorFontChanged(mSettings->toInt(skEdFontSize), mSettings->toString(skEdFontFamily));
    ViewHelper::setAppearance(); // update ui
    close();
}

void SettingsDialog::on_btn_resetView_clicked()
{
    mMain->resetViews();
}

void SettingsDialog::on_cb_writeLog_toggled(bool checked)
{
    ui->lbl_nrBackups->setEnabled(checked);
    ui->sb_nrLogBackups->setEnabled(checked);
    mSettings->setBool(skEdWriteLog, checked);
}

void SettingsDialog::on_sb_nrLogBackups_valueChanged(int value)
{
    mSettings->setInt(skEdLogBackupCount, value);
}

void SettingsDialog::on_miroBrowseButton_clicked()
{
    QString dir;
    if (mSettings->toString(skMiroInstallPath).isEmpty())
        dir = CommonPaths::defaultWorkingDir();
    else
        dir = mSettings->toString(skMiroInstallPath);
    auto miro = QFileDialog::getOpenFileName(this, "MIRO location", dir);

    if (miro.isEmpty()) return;

    auto path = QDir::toNativeSeparators(miro);
#ifdef __APPLE__
    if (!path.endsWith(miro::MIRO_MACOS_APP_BUNDLE_POSTFIX))
        path.append(miro::MIRO_MACOS_APP_BUNDLE_POSTFIX);
#endif
    ui->miroEdit->setText(path);
}

void SettingsDialog::on_gamsBrowseButton_clicked()
{
    QString dir;
    if (mSettings->toString(skSystemDirectory).isEmpty())
        dir = CommonPaths::systemDir();
    else
        dir = mSettings->toString(skSystemDirectory);

    auto gams = QFileDialog::getExistingDirectory(this, "Select GAMS Directory", dir,
                                                  QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
    if (gams.isEmpty())
        return;
    setModifiedStatus(true);
    ui->gamsEdit->setText(QDir::toNativeSeparators(gams));
}

void SettingsDialog::miroPathTextChanged(const QString &text)
{
    if (text.trimmed().isEmpty())
        return;
    QFile file(text);
    if (file.exists()) {
        ui->miroEdit->setPalette(qApp->palette());
    } else {
        QPalette pal = qApp->palette();
        pal.setColor(QPalette::Text, Theme::color(Theme::Mark_errorFg));
        ui->miroEdit->setPalette(pal);
    }
}

void SettingsDialog::initColorGroups(QWidget *box, QList<QList<Theme::ColorSlot>> colorSlots,  ThemeWidgetType type,
                                     QList<int> seperators)
{
    QVBoxLayout *vertLay = qobject_cast<QVBoxLayout*>(box->layout());
    QHBoxLayout *rowLay = nullptr;
    ThemeWidget *wid = nullptr;
    int cols = 2;
    for (int i = 0; i < colorSlots.size(); ++i) {
        int col = i % cols;
        int row = i / cols;
        if (colorSlots.at(i).isEmpty()) {
            if (rowLay) {
                QWidget* spacer = new QWidget(this);
                rowLay->addWidget(spacer, 4);
                if (col+1 == cols) {
                    QWidget* spacer = new QWidget(this);
                    rowLay->addWidget(spacer, 1);
                }
            }
            continue;
        }
        Theme::ColorSlot fg   = colorSlots.at(i).at(0);
        Theme::ColorSlot bg1  = colorSlots.at(i).at(1);
        if (type == twColors) {
            Theme::ColorSlot bg2  = colorSlots.at(i).at(2);
            wid = new ThemeWidget(fg, bg1, bg2, box);
        } else {
            wid = new ThemeWidget(colorSlots.at(i), box);
        }
        wid->setAlignment(Qt::AlignRight);
        if (col == 0) {
            if (seperators.contains(row)) {
                QFrame* line = new QFrame(box);
                line->setFrameShape(QFrame::HLine);
                line->setFrameShadow(QFrame::Sunken);
                vertLay->addWidget(line, 0);
            }
            rowLay = new QHBoxLayout();
            vertLay->addLayout(rowLay);
        }
        if (!rowLay) continue; // to silent clang
        rowLay->addWidget(wid, 4, Qt::AlignRight | Qt::AlignHCenter);
        if (col+1 == cols) {
            QWidget* spacer = new QWidget(this);
            rowLay->addWidget(spacer, 1);
        }
        connect(wid, &ThemeWidget::hintTextChanged, this, &SettingsDialog::hintTextChanged);
        connect(wid, &ThemeWidget::aboutToChange, this, &SettingsDialog::prepareModifyTheme);
        connect(wid, &ThemeWidget::changed, this, [this]() {
            themeModified(true);
        });
        mColorWidgets << wid;
    }
    vertLay->addStretch(1);
    vertLay->activate();
    box->setMaximumHeight(qRound(float(vertLay->minimumSize().height()) * CColorDistScale));
}

void SettingsDialog::initColorPage()
{
    if (!mColorWidgets.isEmpty()) return;
    QList<QList<Theme::ColorSlot>> colorSlots;
    ui->toolBox->setCurrentIndex(0);

    // SYNTAX colors
    colorSlots = {
        {Theme::Syntax_declaration,  Theme::Syntax_declaration_bg},
        {Theme::Syntax_identifier,   Theme::Syntax_identifier_bg},
        {Theme::Syntax_assignLabel,  Theme::Syntax_assignLabel_bg},
        {Theme::Syntax_description,  Theme::Syntax_description_bg},
        {Theme::Syntax_assignValue,  Theme::Syntax_assignValue_bg},
        {Theme::Syntax_tableHeader,  Theme::Syntax_tableHeader_bg},

        {Theme::Syntax_dco,          Theme::Syntax_dco_bg},
        {Theme::Syntax_dcoBody,      Theme::Syntax_dcoBody_bg},
        {Theme::Syntax_embedded,     Theme::Syntax_embedded_bg},
        {Theme::Syntax_comment,      Theme::Syntax_comment_bg},
        {Theme::Syntax_keyword,      Theme::Syntax_keyword_bg},
        {},
    };
    initColorGroups(ui->pageSyntax, colorSlots, twFont, {3});

    // EDITOR colors
    colorSlots = {
        {Theme::Edit_text,                  Theme::Edit_background,             Theme::Edit_logRemoteBk},
        {Theme::Edit_linenrAreaFg,          Theme::Edit_linenrAreaBg,           Theme::invalid},
        {Theme::invalid,                    Theme::Edit_currentLineBg,          Theme::invalid},
        {Theme::Edit_linenrAreaMarkFg,      Theme::Edit_linenrAreaMarkBg,       Theme::invalid},
        {Theme::invalid,                    Theme::Edit_currentWordBg,          Theme::invalid},
        {Theme::invalid,                    Theme::Edit_linenrAreaFoldBg,       Theme::invalid},
        {Theme::invalid,                    Theme::Edit_errorBg,                Theme::invalid},
        {Theme::Edit_foldLineFg,            Theme::Edit_foldLineBg,             Theme::invalid},
        {Theme::Edit_findFg,                Theme::Edit_findBg,                 Theme::invalid},
        {Theme::Mark_errorFg,               Theme::invalid,                     Theme::invalid},
        {Theme::Edit_searchFg,              Theme::Edit_searchBg,               Theme::invalid},
        {Theme::Mark_listingFg,             Theme::invalid,                     Theme::invalid},
        {Theme::Edit_parenthesesValidFg,    Theme::Edit_parenthesesValidBg,     Theme::Edit_parenthesesValidBgBlink},
        {Theme::Mark_fileFg,                Theme::invalid,                     Theme::invalid},
        {Theme::Edit_parenthesesInvalidFg,  Theme::Edit_parenthesesInvalidBg,   Theme::Edit_parenthesesInvalidBgBlink},
        {},
    };
    initColorGroups(ui->pageEditor, colorSlots, twColors, {8});

    // General colors
    colorSlots = {
        {Theme::Window_windowText,             Theme::Window_window,            Theme::invalid},
        {Theme::Window_disable_windowText,     Theme::Window_disable_window,    Theme::invalid},
        {Theme::Window_text,                   Theme::Window_base,              Theme::Window_alternateBase},
        {Theme::Window_disable_text,           Theme::Window_disable_base,      Theme::Window_disable_alternateBase},
        {Theme::Window_buttonText,             Theme::Window_button,            Theme::invalid},
        {Theme::Window_disable_buttonText,     Theme::Window_disable_button,    Theme::invalid},
        {Theme::Window_highlightedText,        Theme::Window_highlight,         Theme::invalid},
        {Theme::Window_disable_hightlightText, Theme::Window_disable_highlight, Theme::invalid},
        {Theme::Icon_Back,                     Theme::invalid,                  Theme::Active_Back},
        {Theme::Disable_Back,                  Theme::invalid,                  Theme::invalid},

        {Theme::Window_placeHolderText,         Theme::invalid,                 Theme::invalid},
        {Theme::Window_disable_placeholderText, Theme::invalid,                 Theme::invalid},
        {Theme::Window_link,                    Theme::invalid,                 Theme::invalid},
        {Theme::Window_disable_link,            Theme::invalid,                 Theme::invalid},

        {Theme::Window_tooltipText,            Theme::Window_tooltipBase,       Theme::invalid},
        {Theme::Window_labelHighlightText,     Theme::Window_labelHighlight,    Theme::invalid},

    };
    initColorGroups(ui->pageGeneral, colorSlots, twColors, {5, 7});

    // GRADIENT colors
    colorSlots = {
        {Theme::invalid,                    Theme::Edit_profilingBg3,           Theme::invalid},
        {Theme::invalid,                    Theme::Edit_heatmapHighBg,          Theme::invalid},
        {Theme::invalid,                    Theme::Edit_profilingBg2,           Theme::invalid},
        {Theme::invalid,                    Theme::Edit_heatmapLowBg,           Theme::invalid},
        {Theme::invalid,                    Theme::Edit_profilingBg1,           Theme::invalid},
        {},
    };
    initColorGroups(ui->pageGradient, colorSlots, twColors);


    // ICON colors
//    box = ui->groupIconColors;
//    grid = qobject_cast<QGridLayout*>(box->layout());
//    QList<Theme::ColorSlot> slot1;
//    slot1 = {Theme::Icon_Gray, Theme::Disable_Gray, Theme::Active_Gray, Theme::Select_Gray,
//            Theme::Icon_Back, Theme::Disable_Back, Theme::Active_Back, Theme::Select_Back};
//    for (int i = 0; i < slot1.size(); ++i) {
//        ThemeWidget *wid = new ThemeWidget(slot1.at(i), box, true);
//        wid->setTextVisible(false);
//        grid->addWidget(wid, (i/4)+1, (i%4)+1);
//        connect(wid, &ThemeWidget::aboutToChange, this, &SettingsDialog::prepareModifyTheme);
//        connect(wid, &ThemeWidget::changed, this, &SettingsDialog::themeModified);
//        mColorWidgets.insert(slot1.at(i), wid);
    //    }
}

void SettingsDialog::setThemeEditable(bool editable)
{
    for (ThemeWidget *wid : std::as_const(mColorWidgets)) {
        wid->refresh();
    }
    ui->btRenameTheme->setEnabled(editable);
    ui->btRemoveTheme->setEnabled(editable);
    ui->btExportTheme->setEnabled(editable);
}

bool SettingsDialog::setAndCheckUserLib(const QString &path)
{
    QString veriPath = path.isEmpty() ? ui->cb_userLib->currentText() : path;
    bool res = QFileInfo::exists(veriPath);
    ui->cb_userLib->setEditText(veriPath);
    ui->cb_userLib->setStyleSheet( res ? "" : "color:"+toColor(Theme::Normal_Red).name()+";");
    ui->tb_userLibRemove->setEnabled(veriPath != CommonPaths::userModelLibraryDir());
    setModified();
    return res;
}

void SettingsDialog::prependUserLib()
{
    QString path = ui->cb_userLib->currentText().trimmed();
    if (path.endsWith('/') || path.endsWith('\\'))
        path = path.left(path.length()-1);
    while (true) {
        int i = ui->cb_userLib->findText(path);
        if (i < 0) break;
        ui->cb_userLib->removeItem(i);
    }
    ui->cb_userLib->insertItem(0, path);
    while (ui->cb_userLib->count() > 10)
        ui->cb_userLib->removeItem(ui->cb_userLib->count()-1);
    ui->cb_userLib->setCurrentIndex(0);
}

void SettingsDialog::updateCleanupFilterList(const QVariantMap &prevFilters)
{
    if (prevFilters.isEmpty())
        return;
    QList<CleanupFilterItem*> entries;
    for (auto iter=prevFilters.cbegin(); iter!=prevFilters.cend(); ++iter) {
        if (!iter.value().isValid())
            continue;
        auto list = iter.value().toList();
        if (list.count() != 2)
            continue;
        auto state = list.first().toBool() ? Qt::Checked : Qt::Unchecked;
        auto description = list.last().toString();
        entries.append(new CleanupFilterItem(state, iter.key(), description));
    }
    mCleanupFilterModel->setData(entries);
}

void SettingsDialog::updateWorkspaceList(const QVariantMap &prevWorkspaces)
{
    QSet<QString> workspaces;
    for (const auto& dir : mMain->projectWorkspaces())
        workspaces.insert(dir);
    auto prevWs = prevWorkspaces;
    QList<CleanupWorkspaceItem> data;
    for (const auto& workspace : workspaces) {
        if (prevWs.contains(workspace)) {
            auto val = prevWs.take(workspace);
            data.append({workspace, val.toBool() ? Qt::Checked : Qt::Unchecked});
        } else {
            data.append({workspace, Qt::Unchecked});
        }
    }
    for (auto iter=prevWs.cbegin(); iter!=prevWs.cend(); ++iter)
        data.append({iter.key(), iter.value().toBool() ? Qt::Checked : Qt::Unchecked});
    std::sort(data.begin(), data.end(), [](const CleanupWorkspaceItem &a, const CleanupWorkspaceItem &b) {
        return a.workspace < b.workspace;
    });
    mWorkspaceModel->setWorkspaces(data);
}

bool SettingsDialog::isFollowOS()
{
    return Theme::followOSThemeCount() && ui->cbThemes->currentIndex() == 0;
}

QString SettingsDialog::changeSeparators(const QString &commaSeparatedList, const QString &newSeparator)
{
    return commaSeparatedList.split(QRegularExpression("\\h*,\\h*"), Qt::SkipEmptyParts).join(newSeparator);
}

QDate SettingsDialog::nextCheckDate() const
{
    if (!mLastCheckDate.isValid())
        return QDate();
    if (!ui->updateIntervalBox->currentText().compare("Daily", Qt::CaseInsensitive))
        return mLastCheckDate.addDays(1);
    if (!ui->updateIntervalBox->currentText().compare("Weekly", Qt::CaseInsensitive))
        return mLastCheckDate.addDays(7);
    return mLastCheckDate.addMonths(1);
}

void SettingsDialog::setCheckForUpdateState()
{
    auto app = qobject_cast<Application*>(qApp);
    if (app && app->skipCheckForUpdate())
        ui->updateBrowser->setPlainText("All online check for update actions have beens skipped. Please start Studio without --skip-check-for-update.");
    else
        setCheckForUpdateSettingsState();
}

void SettingsDialog::setCheckForUpdateSettingsState()
{
    if (Settings::settings()->toInt(skAutoUpdateCheck) > 0)
        ui->updateBrowser->setPlainText("Checking for updates...");
    else
        ui->updateBrowser->setPlainText("Please press the Check Now button to manually trigger the update check.");
}

void SettingsDialog::on_btn_resetHistory_clicked()
{
    mMain->resetHistory();
    mSettings->setList(skHistory, QVariantList());
}

void SettingsDialog::on_btRenameTheme_clicked()
{
    ui->cbThemes->setEditable(true);
    ui->cbThemes->setFocus();
    ui->cbThemes->installEventFilter(this);
}

void SettingsDialog::on_btCopyTheme_clicked()
{
    Theme *theme = Theme::instance();
    int i = theme->copyTheme(theme->activeTheme(), theme->activeThemeName());
    int shift = mFixedThemeCount-Theme::instance()->fixedThemeCount();
    ui->cbThemes->insertItem(i+shift, Theme::instance()->themes().at(i));
    ui->cbThemes->setCurrentIndex(i+shift);
    for (ThemeWidget *wid : std::as_const(mColorWidgets)) {
        wid->refresh();
    }
}

void SettingsDialog::on_btRemoveTheme_clicked()
{
    int old = Theme::instance()->activeTheme();
    int i = Theme::instance()->removeTheme(old);
    int shift = mFixedThemeCount-Theme::instance()->fixedThemeCount();
    ui->cbThemes->removeItem(old+shift);
    ui->cbThemes->setCurrentIndex(i+shift);
    for (ThemeWidget *wid : std::as_const(mColorWidgets)) {
        wid->refresh();
    }
}

void SettingsDialog::on_btImportTheme_clicked()
{
    QFileDialog *fd = new QFileDialog(this, "Import theme(s)", CommonPaths::defaultWorkingDir(), "usertheme*.json");
    fd->setAcceptMode(QFileDialog::AcceptOpen);
    fd->setFileMode(QFileDialog::ExistingFiles);
    connect(fd, &QFileDialog::finished, this, [this, fd](int res) {
        const QStringList selFiles = fd->selectedFiles();
        if (res && !selFiles.isEmpty()) {
            int shift = mFixedThemeCount-Theme::instance()->fixedThemeCount();
            int index = ui->cbThemes->currentIndex() - shift;
            for (const QString &fName : selFiles) {
                index = Theme::instance()->readUserTheme(Settings::settings()->importTheme(fName));
                if (index < 0) {
                    // error
                } else {
                    ui->cbThemes->insertItem(index + shift, Theme::instance()->themes().at(index));
                }
            }
            ui->cbThemes->setCurrentIndex(index + shift);
        }
        fd->deleteLater();
    });
    fd->open();
}

void SettingsDialog::on_btExportTheme_clicked()
{
    QFileDialog *fd = new QFileDialog(this, "Export theme", CommonPaths::defaultWorkingDir(), "usertheme*.json");
    fd->selectFile(Settings::themeFileName(Theme::instance()->activeThemeName()));
    fd->setAcceptMode(QFileDialog::AcceptSave);
    connect(fd, &QFileDialog::finished, [fd](int res) {
        if (res && !fd->selectedFiles().isEmpty()) {
            Settings::settings()->exportTheme(Theme::instance()->writeCurrentTheme(), fd->selectedFiles().at(0));
        }
        fd->deleteLater();
    });
    fd->open();
}

void SettingsDialog::on_btEngineDialog_clicked()
{
    emit reactivateEngineDialog();
}

void SettingsDialog::checkGamsVersion(const QString &text)
{
    mLastCheckDate = QDate::currentDate();
    ui->lastCheckLabel->setText(mLastCheckDate.toString());
    ui->nextCheckLabel->setText(nextCheckDate().toString());
    ui->updateBrowser->setText(text);
}

void SettingsDialog::anchorClicked(const QUrl &link)
{
    auto urlStr = link.url(QUrl::DecodeReserved);
    if (urlStr.startsWith("https://")) {
        QDesktopServices::openUrl(QUrl(urlStr));
    } else {
        auto path = QDir::toNativeSeparators(QFileInfo(urlStr).absoluteFilePath().toLatin1());
        QDesktopServices::openUrl(QUrl::fromLocalFile(path));
    }
}

void SettingsDialog::on_rb_decSepCustom_toggled(bool checked)
{
    if (checked)
        ui->le_decSepCustom->setEnabled(true);
}

void SettingsDialog::on_rb_decSepLocale_toggled(bool checked)
{
    if (checked)
        ui->le_decSepCustom->setEnabled(false);
}

void SettingsDialog::on_rb_decSepStudio_toggled(bool checked)
{
    if (checked)
        ui->le_decSepCustom->setEnabled(false);
}

void SettingsDialog::updateNumericalPrecision()
{
    mRestoreSqZeroes = gdxviewer::NumericalFormatController::update(ui->cbFormat, ui->sbPrecision, ui->cbSqueezeTrailingZeroes, mRestoreSqZeroes);
}

void SettingsDialog::checkGamsSystemDir(bool fromLoad)
{
    QString path = ui->gamsEdit->text().isEmpty() ? CommonPaths::systemDir()
                                                  : QDir::fromNativeSeparators(ui->gamsEdit->text());
    QDir dir(path);
    QFileInfo fi(path + "/gamsstmp.txt");
    QString restoreHint = fromLoad ? " Please remove the entry or select a valid GAMS directory."
                                   : " Please update the system directory path, otherwise the previous value will be restored.";
    if (!dir.exists())
        ui->gamsLabel->setText(QString("The given directory does not exist.%1").arg(restoreHint));
    else if (!fi.exists())
        ui->gamsLabel->setText(QString("The given directory does not seem to be a valid GAMS system directory.%1").arg(restoreHint));
    else if (QDir::fromNativeSeparators(ui->gamsEdit->text()) != mSettings->toString(skSystemDirectory))
        ui->gamsLabel->setText("<b>The GAMS system directory has changed. Please restart Studio.</b>");
    else
        ui->gamsLabel->setText("");
}

void SettingsDialog::checkForUpdates()
{
    mLastCheckDate = QDate::currentDate();
    ui->lastCheckLabel->setText(mLastCheckDate.toString());
    setCheckForUpdateSettingsState();
    ui->tabWidget->setCurrentIndex(ui->tabWidget->count()-2);
    mC4U->checkForUpdate(true);
}

QStringList SettingsDialog::cleanupWorkspaces(bool dryRun)
{
    QStringList filters = mCleanupFilterModel->activeFilters();
    QStringList workspaces = mWorkspaceModel->activeWorkspaces();

    QStringList files, dirs;
    for (const auto& ws : std::as_const(workspaces)) {
        QDir dir(ws);
        auto fList = dir.entryList(filters, QDir::Files | QDir::NoDotAndDotDot);
        for (const auto& f : std::as_const(fList)) {
            files << QDir::toNativeSeparators(ws + "/" + f);
        }
        auto dList = dir.entryList(filters, QDir::Dirs | QDir::NoDotAndDotDot);
        for (const auto& d : std::as_const(dList)) {
            dirs << QDir::toNativeSeparators(ws + "/" + d);
        }
    }

    QString filesMsg = dryRun ? "Files that would be deleted with the current configuration (dry run):\n"
                              : "Deleting files:\n";
    QString dirMsg =   dryRun ? "Directories that would be deleted with the current configuration (dry run):\n"
                              : "Deleting files:\n";
    if (!files.isEmpty())
        mMain->appendSystemLogInfo(filesMsg + files.join("\n"));
    if (!dirs.isEmpty())
        mMain->appendSystemLogInfo(dirMsg + dirs.join("\n"));
    if (dryRun)
        return files + dirs;
    for (const auto& file : std::as_const(files)) {
        if (!QFile::remove(file))
            mMain->appendSystemLogError("Failed deleting file: " + file);
    }
    for (const auto& dir : std::as_const(dirs)) {
        QDir d(dir);
        if (!d.removeRecursively())
            mMain->appendSystemLogError("Failed deleting scrtach directory: " + dir);
    }
    return files + dirs;
}

}
}
