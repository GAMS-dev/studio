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
#include "gdxsymbolview.h"
#include "ui_gdxsymbolview.h"
#include "gdxsymbolheaderview.h"
#include "gdxsymbol.h"
#include "headerviewproxy.h"
#include "nestedheaderview.h"
#include "tableviewmodel.h"
#include "theme.h"
#include "common.h"
#include "tableviewdomainmodel.h"
#include "settings.h"
#include "exportdialog.h"
#include "numericalformatcontroller.h"
#include "valuefilterdialog.h"
#include "labelfilterdialog.h"
#include "heatmapdelegate.h"
#include "chartdialog.h"
#include "gdxviewer.h"

#include <QClipboard>
#include <QMainWindow>
#include <QWidgetAction>
#include <QLabel>
#include <QTimer>
#include <QDir>
#include <QLocale>
#include <numerics/doubleformatter.h>

namespace gams {
namespace studio {
namespace gdxviewer {

GdxSymbolView::GdxSymbolView(QWidget *parent) :
    QWidget(parent),
    ui(new Ui::GdxSymbolView)
{
    ui->setupUi(this);

    ui->tvTableView->hide();
    ui->tvTableViewFilter->hide();
    ui->tbDomLeft->hide();
    ui->tbDomRight->hide();
    ui->laError->hide();
    ui->laTruncatedData->hide();
    ui->laError->setStyleSheet("color:"+toColor(Theme::Normal_Red).name()+";");
    ui->laTruncatedData->setStyleSheet("color:"+toColor(Theme::Normal_Red).name()+";");

    mDefaultSymbolView = DefaultSymbolView(Settings::settings()->toInt(SettingsKey::skGdxDefaultSymbolView));
    mHeatmapDelegate = new HeatmapDelegate(ui->tvTableView);
    ui->tvTableView->setItemDelegate(mHeatmapDelegate);
    ui->tvListView->setItemDelegate(mHeatmapDelegate);
    mHeatmapTooltipBase = ui->tbHeatmap->toolTip();
    if (mHeatmapTooltipBase.endsWith("</body>"))
        mHeatmapTooltipBase = mHeatmapTooltipBase.left(mHeatmapTooltipBase.size() - 7);
    updateHeatmapButton();
    heatmapChanged();

    //create context menu
    QAction* cpComma = mContextMenuLV.addAction("Copy (comma-separated)\tCtrl+C", this, [this]() { copySelectionToClipboard(","); });
    cpComma->setObjectName("edit-copy");
    mContextMenuTV.addAction(cpComma);
    cpComma->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    cpComma->setShortcutVisibleInContextMenu(true);
    cpComma->setShortcutContext(Qt::WidgetShortcut);
    ui->tvListView->addAction(cpComma);
    ui->tvTableView->addAction(cpComma);

    QAction* cpTab = mContextMenuLV.addAction("Copy (tab-separated)", QKeySequence("Ctrl+Shift+C"), this, [this]() { copySelectionToClipboard("\t"); });
    mContextMenuTV.addAction(cpTab);
    cpTab->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    cpTab->setShortcutVisibleInContextMenu(true);
    ui->tvListView->addAction(cpTab);
    ui->tvTableView->addAction(cpTab);

    mContextMenuTV.addAction("Copy Without Labels (comma-separated)", this, [this]() { copySelectionToClipboard(",", false); });
    mContextMenuTV.addAction("Copy Without Labels (tab-separated)", this, [this]() { copySelectionToClipboard("\t", false); });

    mContextMenuLV.addSeparator();
    mContextMenuTV.addSeparator();

    QAction* aResizeColumn = mContextMenuLV.addAction("Auto Resize Columns", QKeySequence("Ctrl+R"), this, [this]() { autoResizeColumns(); });
    mContextMenuTV.addAction(aResizeColumn);
    aResizeColumn->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    aResizeColumn->setShortcutVisibleInContextMenu(true);
    ui->tvListView->addAction(aResizeColumn);
    ui->tvTableView->addAction(aResizeColumn);

    mContextMenuLV.addSeparator();
    mContextMenuTV.addSeparator();

    QAction* aSelectAll = mContextMenuLV.addAction("Select All\tCtrl+A", this, [this]() { selectAll(); });
    aSelectAll->setObjectName("select-all");
    mContextMenuTV.addAction(aSelectAll);
    aSelectAll->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    aSelectAll->setShortcutVisibleInContextMenu(true);
    ui->tvListView->addAction(aSelectAll);
    ui->tvTableView->addAction(aSelectAll);

    // populate preferences
    QWidgetAction* preferences = new QWidgetAction(ui->tbPreferences);
    QVBoxLayout* vLayout = new QVBoxLayout();
    mPreferencesWidget = new QWidget(this);
    mPreferencesWidget->setAutoFillBackground(true);
    mSqDefaults = new QCheckBox("Squeeze Defaults", this);
    vLayout->addWidget(mSqDefaults);
    vLayout->setContentsMargins(6,6,6,6);
    mSqDefaults->setEnabled(false);
    mSqZeroes = new QCheckBox("Squeeze Trailing Zeroes", this);
    mSqZeroes->setChecked(true);
    vLayout->addWidget(mSqZeroes);

    QGridLayout* gridLayout = new QGridLayout();

    QLabel* lblValFormat = new QLabel("Format:", this);
    gridLayout->addWidget(lblValFormat,0,0);
    mValFormat = new QComboBox(this);
    NumericalFormatController::initFormatComboBox(mValFormat);
    resetValFormat();
    gridLayout->addWidget(mValFormat,0,1);

    QLabel* lblPrecision = new QLabel("Precision:", this);
    gridLayout->addWidget(lblPrecision,1,0);
    mPrecision = new QSpinBox(this);
    NumericalFormatController::initPrecisionSpinBox(mPrecision);
    mPrecision->installEventFilter(this);

    gridLayout->addWidget(mPrecision,1,1);

    vLayout->addItem(gridLayout);
    mPreferencesWidget->setLayout(vLayout);
    preferences->setDefaultWidget(mPreferencesWidget);
    ui->tbPreferences->addAction(preferences);

    //create header for list view
    GdxSymbolHeaderView* headerView = new GdxSymbolHeaderView(Qt::Horizontal, GdxSymbolHeaderView::ListView);
    headerView->setEnabled(false);

    ui->tvListView->setHorizontalHeader(headerView);
    ui->tvListView->setSortingEnabled(true);
    ui->tvListView->horizontalHeader()->setSortIndicatorShown(true);
    ui->tvListView->horizontalHeader()->setSortIndicator(-1, Qt::AscendingOrder);
    ui->tvListView->horizontalHeader()->setSectionsClickable(true);
    ui->tvListView->horizontalHeader()->setSectionsMovable(true);
    ui->tvListView->horizontalHeader()->setContextMenuPolicy(Qt::CustomContextMenu);
    ui->tvListView->verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
    ui->tvListView->verticalHeader()->setMinimumSectionSize(1);
    ui->tvListView->verticalHeader()->setDefaultSectionSize(int(fontMetrics().height()*TABLE_ROW_HEIGHT));

    connect(ui->tvListView->horizontalHeader(), &QHeaderView::customContextMenuRequested, this, &GdxSymbolView::showFilter);
    connect(mSqDefaults, &QCheckBox::toggled, this, &GdxSymbolView::toggleSqueezeDefaults);
    connect(ui->pbResetSortFilter, &QPushButton::clicked, this, &GdxSymbolView::resetSortFilter);
    connect(ui->pbToggleView, &QPushButton::clicked, this, &GdxSymbolView::toggleView);
    connect(ui->pbChart, &QPushButton::clicked, this, &GdxSymbolView::toggleChart);
    ui->pbChart->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(ui->pbChart, &QPushButton::customContextMenuRequested, this, &GdxSymbolView::showChartMenu);
    connect(ChartTracker::instance(), &ChartTracker::changed, this, &GdxSymbolView::updateChartButton);

    connect(ui->pbSearchPrev, &QPushButton::clicked, this, [this](){ onSearch(true); });
    connect(ui->pbSearchForw, &QPushButton::clicked, this, [this](){ onSearch(); });

    connect(ui->lineEdit, &FilterLineEdit::regExpChanged, this, [this](const QRegularExpression &regExp) {
        mSearchRegEx = regExp;
        ui->pbSearchPrev->setEnabled(!mSearchRegEx.pattern().isEmpty());
        ui->pbSearchForw->setEnabled(!mSearchRegEx.pattern().isEmpty());
        resetSearchResults();
    });

    connect(ui->lineEdit, &QLineEdit::returnPressed, ui->pbSearchForw, &QPushButton::click);

    connect(mPrecision, static_cast<void (QSpinBox::*)(int)>(&QSpinBox::valueChanged), this, &GdxSymbolView::updateNumericalPrecision);
    connect(mValFormat, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged), this, &GdxSymbolView::updateNumericalPrecision);

    ui->tvListView->setContextMenuPolicy(Qt::CustomContextMenu);
    ui->tvTableView->setContextMenuPolicy(Qt::CustomContextMenu);

    ui->tvTableView->setVerticalHeader(new NestedHeaderView(Qt::Vertical, this, ui->tvTableView));
    ui->tvTableView->setHorizontalHeader(new NestedHeaderView(Qt::Horizontal, this, ui->tvTableView));
    if (HeaderViewProxy::platformShouldDrawBorder())
        ui->tvTableView->horizontalHeader()->setStyle(HeaderViewProxy::instance());

    ui->tvTableView->verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
    ui->tvTableView->verticalHeader()->setMinimumSectionSize(1);
    ui->tvTableView->verticalHeader()->setDefaultSectionSize(int(fontMetrics().height()*TABLE_ROW_HEIGHT));

    ui->tvTableViewFilter->setHorizontalHeader(new GdxSymbolHeaderView(Qt::Horizontal, GdxSymbolHeaderView::TableViewFilter));
    ui->tvTableViewFilter->horizontalHeader()->setVisible(true);
    ui->tvTableViewFilter->horizontalHeader()->setSectionsClickable(true);
    ui->tvTableViewFilter->horizontalHeader()->setContextMenuPolicy(Qt::CustomContextMenu);

    ui->tvTableViewFilter->horizontalHeader()->installEventFilter(this);
    ui->tvTableViewFilter->horizontalHeader()->viewport()->installEventFilter(this);
    ui->tvListView->viewport()->installEventFilter(this);
    ui->tvListView->installEventFilter(this);
    ui->tvTableView->installEventFilter(this);
    connect(ui->tvTableViewFilter->horizontalHeader(), &QHeaderView::sectionResized, this, &GdxSymbolView::adjustDomainScrollbar);

    connect(ui->tvTableViewFilter->horizontalHeader(), &QHeaderView::customContextMenuRequested, this, &GdxSymbolView::showFilter);

    connect(ui->tbDomLeft, &QToolButton::clicked, this, &GdxSymbolView::tvFilterScrollLeft);
    connect(ui->tbDomRight, &QToolButton::clicked, this, &GdxSymbolView::tvFilterScrollRight);

    connect(ui->pbResetSortFilter, &QPushButton::clicked, this, &GdxSymbolView::updateRecordCount);
}

GdxSymbolView::~GdxSymbolView()
{
    // deleting the chart notifies the tracker, which must not call back into this view
    disconnect(ChartTracker::instance(), nullptr, this, nullptr);
    delete mChartDialog;  // dock widget of the main window that refers to ui->tvTableView
    delete mHeatmapDelegate;
    if (mTvModel)
        delete mTvModel;
    delete ui;
}

void GdxSymbolView::setViewer(GdxViewer *viewer)
{
    mViewer = viewer;
}

bool GdxSymbolView::event(QEvent *event)
{
    if (event->type() == QEvent::FontChange) {
        if (mPreferencesWidget) mPreferencesWidget->setFont(font());
        if (mVisibleValColWidget) mVisibleValColWidget->setFont(font());
        if (mTvModel) {
            int height = ui->tvTableViewFilter->horizontalHeader()->height()+2;
            ui->tvTableViewFilter->setMaximumHeight(height);
            ui->tbDomLeft->setMaximumHeight(height);
            ui->tbDomRight->setMaximumHeight(height);
            ui->tbDomLeft->setIconSize(QSize(height/2, height/2));
            ui->tbDomRight->setIconSize(QSize(height/2, height/2));
        }
        // deferred, as the parent's AbstractView updates the row height after the children got the FontChange
        QTimer::singleShot(0, this, &GdxSymbolView::updateMaxDisplayRecords);
    }
    return QWidget::event(event);
}

void GdxSymbolView::showFilter(QPoint p)
{
    if (mSym->hasInvalidUel()) return;
    QTableView* tableView = mTableView ? ui->tvTableViewFilter : ui->tvListView;
    int column = tableView->horizontalHeader()->logicalIndexAt(p);

    if(mSym->isLoaded() && column>=0 && column<mSym->filterColumnCount()) {
        bool isLabelColumn = column < mSym->dim();
        QDialog *d;
        if (isLabelColumn)
            d = new LabelFilterDialog(mSym, column, mSym->labelFilter(column), this);
        else
            d = new ValueFilterDialog(mSym, column-mSym->dim(), mSym->valueFilter(column-mSym->dim()), this);
        d->move(tableView->mapToGlobal(p));
        d->show();
    }
}

void GdxSymbolView::toggleSqueezeDefaults(bool checked)
{
    if (mSym->type() != GMS_DT_VAR && mSym->type() != GMS_DT_EQU)
        return;
    if (mSym) {
        if (mTableView) {
            ui->tvTableView->setUpdatesEnabled(false);
            // squeeze/show-attribute applies to whichever axis currently holds the attribute
            Qt::Orientation attrOrient = mTvModel->attrOrientation();
            if (attrOrient == Qt::Horizontal) {
                for (int col=0; col<mTvModel->columnCount(); col++) {
                    int valIdx = mTvModel->attrValueForSection(col, Qt::Horizontal);
                    bool hide = valIdx>=0 && ((checked && mTvModel->isAllDefault(col, Qt::Horizontal)) || !mShowValColActions[valIdx]->isChecked());
                    ui->tvTableView->setColumnHidden(col, hide);
                }
                for (int row=0; row<mTvModel->rowCount(); row++)
                    ui->tvTableView->setRowHidden(row, false);
            } else {
                for (int row=0; row<mTvModel->rowCount(); row++) {
                    int valIdx = mTvModel->attrValueForSection(row, Qt::Vertical);
                    bool hide = valIdx>=0 && ((checked && mTvModel->isAllDefault(row, Qt::Vertical)) || !mShowValColActions[valIdx]->isChecked());
                    ui->tvTableView->setRowHidden(row, hide);
                }
                for (int col=0; col<mTvModel->columnCount(); col++)
                    ui->tvTableView->setColumnHidden(col, false);
            }
            for (int col=0; col<GMS_VAL_MAX; col++)
                ui->tvTableViewFilter->setColumnHidden(mSym->dim()+col, !mShowValColActions[col]->isChecked());
            ui->tvTableViewFilter->horizontalHeader()->viewport()->update();
            ui->tvTableView->setUpdatesEnabled(true);
        } else {
            ui->tvListView->setUpdatesEnabled(false);
            if (checked) {
                for (int i=0; i<GMS_VAL_MAX; i++) {
                    if (mSym->isAllDefault(i) || !mShowValColActions[i]->isChecked())
                        ui->tvListView->setColumnHidden(mSym->dim()+i, true);
                    else
                        ui->tvListView->setColumnHidden(mSym->dim()+i, false);
                }
            }
            else {
                for(int i=0; i<GMS_VAL_MAX; i++)
                    ui->tvListView->setColumnHidden(mSym->dim()+i, !mShowValColActions[i]->isChecked());
            }
            ui->tvListView->setUpdatesEnabled(true);
        }
    }
    updateRecordCount();
    updateHeatmapButton();
    if (mChartDialog)
        mChartDialog->scheduleRefresh();
}

void GdxSymbolView::resetSortFilter()
{
    if(mSym) {
        NumericalFormatController::initFormatComboBox(mValFormat);
        NumericalFormatController::initPrecisionSpinBox(mPrecision);
        mSqZeroes->setChecked(true);
        if (mSym->type() == GMS_DT_VAR || mSym->type() == GMS_DT_EQU) {
            for (int i=0; i<GMS_VAL_MAX; i++)
                mShowValColActions[i]->setChecked(true);
        }
        ui->cbHeatmapFilter->setChecked(false);
        ui->tbHeatmap->setChecked(false);
        updateHeatmapButton();
        showListView();
        if (mTvModel) {
            ui->tvTableViewFilter->setModel(nullptr);
            mHeatmapDelegate->setTableModel(nullptr);
            delete mTvDomainModel;
            mTvDomainModel = nullptr;
            delete mTvModel;
            mTvModel = nullptr;
            ui->tvTableView->setModel(nullptr);
        }
        ui->tvListView->horizontalHeader()->restoreState(mInitialHeaderState);
        mSym->resetSortFilter();
        mSqDefaults->setChecked(false);
        mLVFirstInit = true;
        mTVFirstInit = true;
        mTVResizeOnInit = true;
        mPendingUncheckedLabels.clear();
        ui->lineEdit->setText("");
        ui->lineEdit->setOptionState(FilterLineEdit::foExact, 0);
        ui->lineEdit->setOptionState(FilterLineEdit::foRegEx, 0);
        showDefaultView();
        applyDefaults();
    }
}

GdxSymbol *GdxSymbolView::sym() const
{
    return mSym;
}

void GdxSymbolView::setSym(GdxSymbol *sym, GdxSymbolTableModel* symbolTable, GdxSymbolViewState* symViewState)
{
    mSym = sym;
    mHeatmapDelegate->setSymbolModel(mSym);
    mGdxSymbolTable = symbolTable;
    ui->laSymbolName->setText(sym->name());
    ui->laSymbolText->setText(sym->explText());
    connect(mSym, &GdxSymbol::truncatedData, this, &GdxSymbolView::setTruncatedDataVisible);
    connect(mSym, &GdxSymbol::loadFinished, this, &GdxSymbolView::enableControls);
    connect(mSym, &GdxSymbol::triggerListViewAutoResize, this, &GdxSymbolView::autoResizeColumns);
    connect(mSym, &GdxSymbol::filterChanged, this, &GdxSymbolView::toggleColumnHidden);

    connect(mSym, &GdxSymbol::loadFinished, this, &GdxSymbolView::updateRecordCount);
    connect(mSym, &GdxSymbol::filterChanged, this, &GdxSymbolView::updateRecordCount);
    connect(mSym, &GdxSymbol::truncatedData, this, &GdxSymbolView::updateRecordCount);

    showDefaultView(symViewState);
    updateMaxDisplayRecords();
    ui->tvListView->setModel(mSym);

    if (mSym->type() == GMS_DT_EQU || mSym->type() == GMS_DT_VAR) {
        QList<QString> valColNames;
        valColNames<< "Level" << "Marginal" << "Lower Bound" << "Upper Bound" << "Scale";
        QWidgetAction *checkableAction = new QWidgetAction(ui->tbVisibleValCols);
        mVisibleValColWidget = new QWidget();
        mVisibleValColWidget->setFont(font());
        mVisibleValColWidget->setAutoFillBackground(true);
        QVBoxLayout *layout = new QVBoxLayout();
        layout->setContentsMargins(6,6,6,6);
        mVisibleValColWidget->setLayout(layout);
        checkableAction->setDefaultWidget(mVisibleValColWidget);
        QCheckBox *cb;
        for(int i=0; i<GMS_VAL_MAX; i++) {
            cb = new QCheckBox(valColNames[i]);
            cb->setChecked(true);
            layout->addWidget(cb);
            connect(cb, &QCheckBox::toggled, this, [this]() {toggleColumnHidden();});
            cb->installEventFilter(this);
            mShowValColActions.append(cb);
        }
        QPushButton *invert = new QPushButton("  Invert Selection  ", mVisibleValColWidget);
        connect(invert, &QPushButton::clicked, this, [this]() {
            for (QCheckBox *cb : std::as_const(mShowValColActions))
                cb->setChecked(!cb->isChecked());
        });
        layout->addWidget(invert);
        ui->tbVisibleValCols->addAction(checkableAction);
    }

    connect(ui->tvListView, &QTableView::customContextMenuRequested, this, &GdxSymbolView::showContextMenu);
    connect(ui->tvTableView, &QTableView::customContextMenuRequested, this, &GdxSymbolView::showContextMenu);
    connect(mSqZeroes, &QCheckBox::checkStateChanged, this, &GdxSymbolView::updateNumericalPrecision);
    updateHeatmapButton();
}

void GdxSymbolView::copySelectionToClipboard(const QString &separator, bool copyLabels)
{
    QString data = copySelectionToString(separator, copyLabels);
    QClipboard* clip = QApplication::clipboard();
    clip->setText(data);
}

void GdxSymbolView::toggleColumnHidden()
{
    toggleSqueezeDefaults(mSqDefaults->isChecked());
}

void GdxSymbolView::syncTvFilterColumns()
{
    QHeaderView *fh = ui->tvTableViewFilter->horizontalHeader();
    QList<int> target;
    for (int g : mTvModel->tvDimOrder()) {
        if (g < mSym->dim())
            target << g;
        else
            for (int v=0; v<GMS_VAL_MAX; v++)
                target << mSym->dim()+v;
    }
    for (int pos=0; pos<target.size(); pos++) {
        int visPos = fh->visualIndex(target.at(pos));
        if (visPos != pos)
            fh->moveSection(visPos, pos);
    }
}

void GdxSymbolView::updateNumericalPrecision()
{
    if (!mSym)
        return;
    mRestoreSqZeroes = NumericalFormatController::update(mValFormat, mPrecision, mSqZeroes, mRestoreSqZeroes);

    numerics::DoubleFormatter::Format format = static_cast<numerics::DoubleFormatter::Format>(mValFormat->currentData().toInt());
    this->mSym->setNumericalFormat(format);
    this->mSym->setNumericalPrecision(mPrecision->value(), mSqZeroes->isChecked());
    if (mTvModel)
        ui->tvTableView->reset();
}

void GdxSymbolView::tvFilterScrollLeft()
{
    mTvFilterSection--;
    ui->tbDomRight->setEnabled(true);
    ui->tbDomLeft->setEnabled(true);
    if (mTvFilterSection<=0) {
        mTvFilterSection=0;
        ui->tbDomLeft->setEnabled(false);
    }
    ui->tvTableViewFilter->horizontalHeader()->setOffsetToSectionPosition(mTvFilterSection);
}

void GdxSymbolView::tvFilterScrollRight()
{
    mTvFilterSection++;
    ui->tbDomRight->setEnabled(true);
    ui->tbDomLeft->setEnabled(true);
    if (mTvFilterSection >= mTvFilterSectionMax) {
        mTvFilterSection=mTvFilterSectionMax;
        ui->tbDomRight->setEnabled(false);
    }
    ui->tvTableViewFilter->horizontalHeader()->setOffsetToSectionPosition(mTvFilterSection);
}

void GdxSymbolView::onResizeColumnsLV()
{
    mAutoResizeLV = false;
}

void GdxSymbolView::onResizeColumnsTV()
{
    mAutoResizeTV = false;
}

TableViewModel *GdxSymbolView::getTvModel() const
{
    return mTvModel;
}

QList<int> GdxSymbolView::listViewDimOrder()
{
    QList<int> dimOrder;
    for (int i=0; i<mSym->columnCount(); i++) {
        int idx = ui->tvListView->horizontalHeader()->logicalIndex(i);
        if (idx<mSym->dim())
            dimOrder << idx;
    }
    return dimOrder;
}

void GdxSymbolView::setFocusSearchEdit()
{
    on_pbHeaderControls_toggled(true);
    ui->lineEdit->setFocus();
}

void GdxSymbolView::applyDefaults()
{
    if (mSym->type() == GMS_DT_VAR || mSym->type() == GMS_DT_EQU) {
        for(int i=0; i<GMS_VAL_MAX; i++) {
            if (i == GMS_VAL_LEVEL)
                mShowValColActions.at(i)->setChecked(Settings::settings()->toBool(SettingsKey::skGdxDefaultShowLevel));
            else if (i == GMS_VAL_MARGINAL)
                mShowValColActions.at(i)->setChecked(Settings::settings()->toBool(SettingsKey::skGdxDefaultShowMarginal));
            else if (i == GMS_VAL_LOWER)
                mShowValColActions.at(i)->setChecked(Settings::settings()->toBool(SettingsKey::skGdxDefaultShowLower));
            else if (i == GMS_VAL_UPPER)
                mShowValColActions.at(i)->setChecked(Settings::settings()->toBool(SettingsKey::skGdxDefaultShowUpper));
            else if (i == GMS_VAL_SCALE)
                mShowValColActions.at(i)->setChecked(Settings::settings()->toBool(SettingsKey::skGdxDefaultShowScale));
        }
        mSqDefaults->setChecked(Settings::settings()->toBool(SettingsKey::skGdxDefaultSqueezeDefaults));

        // default to heating Level, falling back to the first shown attribute if Level is hidden
        int defaultHeated = 0;
        if (mShowValColActions.at(GMS_VAL_LEVEL)->isChecked())
            defaultHeated = 1 << GMS_VAL_LEVEL;
        else {
            for (int i=0; i<GMS_VAL_MAX; i++) {
                if (mShowValColActions.at(i)->isChecked()) {
                    defaultHeated = 1 << i;
                    break;
                }
            }
        }
        setHeatedAttributes(defaultHeated);
    }

    mSqZeroes->setChecked(Settings::settings()->toBool(SettingsKey::skGdxDefaultSqueezeZeroes));
    mValFormat->setCurrentIndex(Settings::settings()->toInt(SettingsKey::skGdxDefaultFormat));
    mPrecision->setValue(Settings::settings()->toInt(SettingsKey::skGdxDefaultPrecision));
    mRestoreSqZeroes = Settings::settings()->toBool(SettingsKey::skGdxDefaultRestoreSqueezeZeroes);
    updateNumericalPrecision();
    updateHeatmapButton();
    mStateInitialized = true;
}

bool GdxSymbolView::stateInitialized() const
{
    return mStateInitialized;
}

QList<bool> GdxSymbolView::showAttributes()
{
    QList<bool> showAttributes;
    for (QCheckBox* cb : std::as_const(mShowValColActions))
        showAttributes.append(cb->isChecked());
    return showAttributes;
}

void GdxSymbolView::setSymInfo(QString symName, QString text)
{
    ui->laSymbolName->setText(symName);
    ui->laSymbolText->setText(text);
}

void GdxSymbolView::setHeaderControlsVisible(bool visible)
{
    QSignalBlocker blocker(ui->pbHeaderControls);
    ui->pbHeaderControls->setChecked(visible);

    auto layout = ui->horizontalLayout_3;
    for (int i = 0; i < layout->count(); ++i) {
        if (QWidget* widget = layout->itemAt(i)->widget())
            widget->setVisible(visible);
    }
    layout = ui->horizontalLayout_4;
    for (int i = 0; i < layout->count(); ++i) {
        if (QWidget* widget = layout->itemAt(i)->widget())
            widget->setVisible(visible);
    }
}

void GdxSymbolView::showContextMenu(QPoint p)
{
    //mContextMenu.exec(ui->tvListView->mapToGlobal(p));
    if (mTableView) {
        mContextMenuTV.setFont(font());
        mContextMenuTV.exec(mapToGlobal(p)+ QPoint(ui->tvTableView->verticalHeader()->width(), ui->tvTableView->horizontalHeader()->height()+ui->tvTableView->y()));
    } else {
        mContextMenuLV.setFont(font());
        mContextMenuLV.exec(mapToGlobal(p)+ QPoint(ui->tvListView->verticalHeader()->width(), ui->tvListView->horizontalHeader()->height()+ui->tvListView->y()));
    }
}

void GdxSymbolView::autoResizeColumns()
{
    disconnect(ui->tvListView->horizontalHeader(), &QHeaderView::sectionResized, this, &GdxSymbolView::onResizeColumnsLV);
    if (mTableView) {
        autoResizeTableViewColumns();
        ui->tvTableViewFilter->resizeColumnsToContents();
    }
    else
        autoResizeListViewColumns();
    connect(ui->tvListView->horizontalHeader(), &QHeaderView::sectionResized, this, &GdxSymbolView::onResizeColumnsLV);
}

void GdxSymbolView::autoResizeTableViewColumns(bool force)
{
    disconnect(ui->tvTableView->horizontalHeader(), &QHeaderView::sectionResized, this, &GdxSymbolView::onResizeColumnsTV);
    if (mTableView || force) {
        ui->tvTableView->horizontalHeader()->setResizeContentsPrecision(mTVResizePrecision);
        for (int i=0; i<mTVResizeColNr; i++)
            ui->tvTableView->resizeColumnToContents(ui->tvTableView->columnAt(0)+i);
        mAutoResizeTV = true;
    }
    connect(ui->tvTableView->horizontalHeader(), &QHeaderView::sectionResized, this, &GdxSymbolView::onResizeColumnsTV);
}

void GdxSymbolView::autoResizeListViewColumns()
{
    ui->tvListView->resizeColumnsToContents();
    mAutoResizeLV = true;
}

void GdxSymbolView::adjustDomainScrollbar()
{
    if (!ui->tvTableViewFilter->model()) return;
    int colCount = ui->tvTableViewFilter->model()->columnCount();
    QList<int> accSecWidth(colCount);
    int tableWidth = ui->tvTableViewFilter->horizontalHeader()->width();
    int last = 0;
    for (int i=0; i<colCount; ++i) {
        last += ui->tvTableViewFilter->horizontalHeader()->sectionSize(i);
        accSecWidth[i] = last;
    }
    if (accSecWidth.last() > tableWidth) {
        mTvFilterSectionMax = 1;

        int diff = accSecWidth.last() - tableWidth;
        for (int i=0; i<colCount; ++i) {
            if (accSecWidth[i]>=diff) {
                mTvFilterSectionMax = i+1;
                break;
            }
        }
        ui->tbDomLeft->setEnabled(mTvFilterSection != 0);
        ui->tbDomRight->setEnabled(mTvFilterSection != mTvFilterSectionMax);
    } else {
        mTvFilterSectionMax = 0;
        mTvFilterSection = 0;
        ui->tbDomLeft->setEnabled(false);
        ui->tbDomRight->setEnabled(false);
    }
}

void GdxSymbolView::updateTvModel()
{
    if (mTableView) {
        mTvModel->setTableViewNoArgs();
    }
    else
        mTvPendingUpdate = true;
}

void GdxSymbolView::updateRecordCount()
{
    QString current = QString("%L1").arg(mSym->visibleRecordCount());
    QString total = QString("%L1").arg(mSym->recordCount());
    ui->laRecordCount->setText(current + "/" + total);
    QString recStr = (mSym->recordCount() == 1) ? " record" : " records";
    QString toolTip = "Showing " + current + " of " + total + recStr;
    if (this->mSqDefaults->isChecked())
        toolTip += " (default values squeezed)";
    toolTip += ".";
    ui->laRecordCount->setToolTip(toolTip);
}

void GdxSymbolView::showListView()
{
    mTableView = false;
    ui->tvTableView->hide();
    ui->tvTableViewFilter->hide();
    ui->tbDomLeft->hide();
    ui->tbDomRight->hide();
    ui->tvListView->show();
    ui->pbToggleView->setText("Table View");
    if (mLVFirstInit) {
        autoResizeColumns();
        mLVFirstInit = false;
    }
    updateChartButton();
}

void GdxSymbolView::showTableView(int colDim, const QList<int> &tvDimOrder)
{
    if (!mTvModel)
        initTableViewModel(colDim, tvDimOrder);
    else if (colDim != -1)
        mTvModel->setTableView(colDim, tvDimOrder);
    else if (mTvPendingUpdate)
        mTvModel->setTableViewNoArgs();
    mTvPendingUpdate = false;

    ui->pbToggleView->setText("List View");
    ui->tvListView->hide();
    mTableView = true;
    ui->tvTableView->show();
    QTimer::singleShot(0,this, [this](){ ui->tvTableViewFilter->show(); });
    ui->tbDomLeft->show();
    ui->tbDomRight->show();
    if (mTVFirstInit) {
        autoResizeColumns();
        mTVFirstInit = false;
    }
    updateChartButton();
}

void GdxSymbolView::initTableViewModel(int colDim, const QList<int> &tvDimOrder)
{
    mTvModel = new TableViewModel(mSym, mGdxSymbolTable);

    connect(mSym, &GdxSymbol::modelReset, this, &GdxSymbolView::updateTvModel);
    connect(mSym, &GdxSymbol::loadFinished, this, &GdxSymbolView::updateTvModel);


    mTvModel->setTableView(colDim, tvDimOrder);
    if (mDefaultSymbolView == DefaultSymbolView::tableView)
        connect(mTvModel, &TableViewModel::initFinished, this, [this](){ if(mTVResizeOnInit) { autoResizeColumns(); mTVResizeOnInit=false;}} );
    ui->tvTableView->setModel(mTvModel);

    mTvDomainModel = new TableViewDomainModel(mTvModel);
    ui->tvTableViewFilter->setModel(mTvDomainModel);
    mHeatmapDelegate->setTableModel(mTvModel);
    heatmapChanged();

    ui->tbDomLeft->setIcon(Theme::icon(":/%1/triangle-left"));
    ui->tbDomRight->setIcon(Theme::icon(":/%1/triangle-right"));
    QTimer::singleShot(0,this, [this](){
        int height = ui->tvTableViewFilter->horizontalHeader()->height()+2;
        ui->tvTableViewFilter->setMaximumHeight(height);
        ui->tbDomLeft->setMaximumHeight(height);
        ui->tbDomRight->setMaximumHeight(height);
        ui->tbDomLeft->setIconSize(QSize(height/2, height/2));
        ui->tbDomRight->setIconSize(QSize(height/2, height/2));
    });
}

void GdxSymbolView::showDefaultView(GdxSymbolViewState* symViewState)
{
    if (symViewState) {
        if (symViewState->tableViewActive())
            showTableView(symViewState->tvColDim(), symViewState->tvDimOrder());
        else
            showListView();
    } else {
        if (mSym->dim() >= 1 && DefaultSymbolView::tableView == Settings::settings()->toInt(SettingsKey::skGdxDefaultSymbolView)) {
            showTableView();
        }
        else
            showListView();
    }
}

void GdxSymbolView::toggleView()
{
    if (mTableView)
        showListView();
    else
        showTableView();
    toggleSqueezeDefaults(mSqDefaults->isChecked());
}

void GdxSymbolView::heatmapChanged()
{
    bool allowHeatmap = mHeatmapDelegate->symbolCanShowHeatmap();
    mHeatmapDelegate->setActive(ui->tbHeatmap->isChecked() && ui->tbHeatmap->isEnabled() && allowHeatmap);
    mHeatmapDelegate->setUseFilterBounds(ui->cbHeatmapFilter->isChecked());

    if (mTvModel && mTvDomainModel) {
        int heatedAttribute = mHeatmapDelegate->active() ? mHeatedAttributes : 0;
        mTvModel->setHeatedAttributes(heatedAttribute);
        mTvDomainModel->setHeatedAttributes(heatedAttribute);
    }

    if (mTableView)
        ui->tvTableView->viewport()->update();
    else
        ui->tvListView->viewport()->update();
}

void GdxSymbolView::updateHeatmapButton()
{
    bool allowHeatmap = mHeatmapDelegate->symbolCanShowHeatmap();
    if (!mSym)
        ui->tbHeatmap->setToolTip(mHeatmapTooltipBase + "<br>Disabled: no symbol.</body>");
    else if(!allowHeatmap)
        ui->tbHeatmap->setToolTip(mHeatmapTooltipBase + "<br>Disabled: equal values per attribute.</body>");
    else
        ui->tbHeatmap->setToolTip(mHeatmapTooltipBase + "</body>");

    if (ui->tbHeatmap->isEnabled() != allowHeatmap) {
        ui->tbHeatmap->setEnabled(allowHeatmap);
        ui->cbHeatmapFilter->setEnabled(allowHeatmap);
        heatmapChanged();
    }
}

void GdxSymbolView::updateChartButton()
{
    bool numeric = mSym && (mSym->type() == GMS_DT_PAR || mSym->type() == GMS_DT_VAR || mSym->type() == GMS_DT_EQU);
    bool enabled = numeric && mSym->isLoaded() && mSym->dim() >= 1 && mTableView;
    // the chart of this symbol can always be closed, a new one is only opened below the limit
    const bool open = mChartDialog && mChartDialog->isOpen();
    const bool limited = !open && ChartDialog::limitReached();
    ui->pbChart->setEnabled(open || (enabled && !limited));
    ui->pbChart->setChecked(open);
    if (open && mChartDialog->isHiddenForDistractionFree())
        ui->pbChart->setToolTip("Shows the chart of this symbol, hidden in the distraction free mode, "
                                "right-click to change the chart type");
    else if (open)
        ui->pbChart->setToolTip("Closes the chart of this symbol, right-click to change the chart type");
    else if (!numeric)
        ui->pbChart->setToolTip("Chart: only available for parameters, variables and equations");
    else if (!mTableView)
        ui->pbChart->setToolTip("Chart: switch to the table view to show its content as chart");
    else if (limited)
        ui->pbChart->setToolTip(QString("Chart: the maximum of %1 open charts is reached, close a chart to open another one "
                                        "(the maximum can be changed in Settings, GDX Viewer)")
                                .arg(Settings::settings()->toInt(skGdxChartMaxOpen)));
    else
        ui->pbChart->setToolTip("Shows the visible content of the table view as chart, right-click to choose the chart type");
    if (mChartDialog)
        mChartDialog->setTableViewActive(mTableView);
}

/// \brief The context menu of the chart button: opens the chart with the chosen type, or changes the type of the open chart.
void GdxSymbolView::showChartMenu(const QPoint &pos)
{
    if (!ui->pbChart->isEnabled())
        return;
    const bool open = mChartDialog && mChartDialog->isOpen();
    const ChartWidget::Style current = open ? mChartDialog->chartStyle() : ChartDialog::defaultStyle(mSym->dim());
    // the file may be released while the menu is open, which deletes this view and the menu
    const QPointer<GdxSymbolView> self(this);
    QMenu *menu = new QMenu(this);
    menu->setToolTipsVisible(true);
    menu->addSection(open ? "Change the chart type" : "Show the chart as");
    for (ChartWidget::Style style : ChartWidget::styles()) {
        QAction *action = menu->addAction(ChartWidget::styleName(style));
        action->setCheckable(true);
        action->setChecked(style == current);
        action->setToolTip(ChartDialog::styleDescription(style));
        action->setData(int(style));
    }
    QAction *chosen = menu->exec(ui->pbChart->mapToGlobal(pos));
    if (!self)
        return;
    menu->deleteLater();
    if (!chosen)
        return;
    const ChartWidget::Style style = ChartWidget::Style(chosen->data().toInt());
    if (!mChartDialog) {
        // a new chart starts with the chosen type right away
        const SettingsKey key = mSym->dim() >= 3 ? SettingsKey::skGdxChartTypeHighDim : SettingsKey::skGdxChartTypeLowDim;
        Settings::settings()->setString(key, ChartWidget::styleKey(style));
        Settings::settings()->save();
    }
    if (!open)
        showChart(true);
    if (mChartDialog)
        mChartDialog->setChartStyle(style);   // a restored chart state may have brought another type
    updateChartButton();
}

void GdxSymbolView::toggleChart(bool checked)
{
    if (checked || (mChartDialog && mChartDialog->isHiddenForDistractionFree()))
        showChart(true);    // a chart hidden in the distraction free mode is shown
    else if (mChartDialog)
        mChartDialog->close();
    updateChartButton();    // the chart may not have been opened
}

QString GdxSymbolView::chartKey() const
{
    return mViewer->gdxFile() + '|' + mSym->name();
}

/// \brief Opens the chart of this symbol.
/// \param activate <c>false</c> if the chart is restored, so it must not take the focus.
void GdxSymbolView::showChart(bool activate)
{
    if (!(mChartDialog && mChartDialog->isOpen()) && ChartDialog::limitReached())
        return;
    if (!mChartDialog) {
        mChartDialog = new ChartDialog(chartKey(), ui->tvTableView, mSym->dim(), qobject_cast<QMainWindow*>(mViewer->window()));
        if (mChartState.isEmpty())
            mChartDialog->place(Settings::settings()->toBool(skGdxChartFloating));
        else
            mChartDialog->restoreState(mChartState);
    }
    // window title and tab name: the project and the symbol
    const QString project = mViewer->projectName();
    mChartDialog->setWindowTitle(project.isEmpty() ? mSym->name() : project + " - " + mSym->name());
    mChartDialog->setTableViewActive(mTableView);
    if (activate) {
        mChartDialog->showRestored(true);
        mChartDialog->activateWindow();
    } else {
        mChartDialog->showRestored(mChartState.value("current").toBool());
    }
}

void GdxSymbolView::selectAll()
{
    if (mTableView)
        ui->tvTableView->selectAll();
    else
        ui->tvListView->selectAll();
}

void GdxSymbolView::resetValFormat()
{
    int index = mValFormat->findData(mDefaultValFormat);
    if (index != -1)
        mValFormat->setCurrentIndex(index);
}

void GdxSymbolView::saveTableViewHeaderState(GdxSymbolViewState* symViewState)
{
    QList<int> widths;
    for(int col=0; col<ui->tvTableView->horizontalHeader()->count(); col++) {
        if (ui->tvTableView->horizontalHeader()->isSectionHidden(col))
            widths.append(-1);
        else
            widths.append(ui->tvTableView->horizontalHeader()->sectionSize(col));
    }
    symViewState->setTableViewColumnWidths(widths);
}

void GdxSymbolView::restoreTableViewHeaderState(GdxSymbolViewState* symViewState)
{
    QList<int> widths = symViewState->getTableViewColumnWidths();
    for(int col=0; col<ui->tvTableView->horizontalHeader()->count(); col++) {
        if (col < widths.size()) {
            if (widths.at(col) != -1)
                ui->tvTableView->horizontalHeader()->resizeSection(col, widths.at(col));
        }
    }
}

bool GdxSymbolView::dragInProgress() const
{
    return mDragInProgress;
}

void GdxSymbolView::setDragInProgress(bool dragInProgress)
{
    mDragInProgress = dragInProgress;
}

QString GdxSymbolView::copySelectionToString(const QString &separator, bool copyLabels)
{
    mSym->updateDecSepCopy();
    if (!ui->tvListView->model())
        return "" ;
    // row -> column -> QModelIndex
    QMap<int, QMap<int, QString>> sortedSelection;
    QTableView *tv = nullptr;
    if (mTableView)
        tv = ui->tvTableView;
    else {
        tv = ui->tvListView;
        copyLabels = false; // copy labels only available in table view mode
    }

    QModelIndexList selection = tv->selectionModel()->selection().indexes();
    if (selection.isEmpty())
        return "";

    int minRow = std::numeric_limits<int>::max();
    int maxRow = std::numeric_limits<int>::min();
    int minCol = std::numeric_limits<int>::max();
    int maxCol = std::numeric_limits<int>::min();

    for (const QModelIndex &idx : std::as_const(selection)) {
        int currentRow = idx.row();
        int currentCol = idx.column();
        if (tv->isColumnHidden(currentCol))
            continue;

        currentCol = tv->horizontalHeader()->visualIndex(currentCol);
        QString currenText = idx.data(Qt::EditRole).toString();
        if (currenText.contains(separator)) {
            if (currenText.contains("\'"))
                currenText = "\"" + currenText + "\"";
            else
                currenText = "\'" + currenText + "\'";
        }
        sortedSelection[currentRow][currentCol] = currenText;

        minRow = qMin(minRow, currentRow);
        maxRow = qMax(maxRow, currentRow);
        minCol = qMin(minCol, currentCol);
        maxCol = qMax(maxCol, currentCol);
    }

    QStringList sList;
    if (copyLabels) { // copy labels as well in table view mode
        int colHeaderDim = (static_cast<NestedHeaderView*>(tv->horizontalHeader()))->dim();
        int rowHeaderDim = (static_cast<NestedHeaderView*>(tv->verticalHeader()))->dim();
        for (int i=0; i<colHeaderDim; i++) {
            for (int j=0; j<rowHeaderDim; j++)
                sList << separator;
            for(int c=minCol; c<maxCol+1; c++) {
                if (tv->isColumnHidden(tv->horizontalHeader()->logicalIndex(c)))
                    continue;
                sList << tv->model()->headerData(c, Qt::Horizontal).toStringList()[i] << separator;
            }
            sList.pop_back(); // remove last separator
            sList << "\n";
        }
    }

    for(int r=minRow; r<maxRow+1; r++) {
        if (copyLabels) { // copy labels as well in table view mode
            const auto labels = tv->model()->headerData(r, Qt::Vertical).toStringList();
            for (const QString &label : labels)
                sList << label << separator;
        }
        for(int c=minCol; c<maxCol+1; c++) {
            if (tv->isColumnHidden(tv->horizontalHeader()->logicalIndex(c)))
                continue;
            sList << sortedSelection[r][c] << separator;
        }
        sList.pop_back(); // remove last separator
        sList << "\n";
    }
    sList.pop_back();  // remove last newline
    return sList.join("");
}

bool GdxSymbolView::isTableViewActive() const
{
    return mTableView;
}

QList<QStringList> GdxSymbolView::pendingUncheckedLabels() const
{
    return mPendingUncheckedLabels;
}

void GdxSymbolView::keyPressEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_Escape) {
        if (ui->tvListView->hasFocus())
            ui->tvListView->selectionModel()->clearSelection();
        else if (ui->tvTableView->hasFocus())
            ui->tvTableView->selectionModel()->clearSelection();
        e->accept();
    }
    QWidget::keyPressEvent(e);
}

bool GdxSymbolView::eventFilter(QObject *watched, QEvent *event)
{
    // Allow to select Full precision using the F-key
    if (watched == mPrecision && event->type() == QEvent::KeyPress) {
        QKeyEvent *keyEvent = static_cast<QKeyEvent*>(event);
        if (keyEvent->key() == Qt::Key_F) {
            numerics::DoubleFormatter::Format currentFormat = static_cast<numerics::DoubleFormatter::Format>(mValFormat->currentData().toInt());
            if (currentFormat != numerics::DoubleFormatter::f)
                mPrecision->setValue(mPrecision->minimum());
            return true;
        }
    }
    if (event->type() == QEvent::Resize) {
        this->adjustDomainScrollbar();
    }
    if (event->type() == QEvent::MouseButtonDblClick) {
        if (watched == ui->tvListView->viewport()) {
            if (ui->tvListView->currentIndex().data().toString().endsWith(".gdx", Qt::CaseInsensitive))
                emit openFile(QDir::fromNativeSeparators(ui->tvListView->currentIndex().data().toString()));
        }
    }

    if (event->type() == QEvent::MouseButtonRelease && mHeatmapDelegate->active()
        && watched == ui->tvTableViewFilter->horizontalHeader()->viewport()) {
        QMouseEvent *mouseEvent = static_cast<QMouseEvent*>(event);
        int section = ui->tvTableViewFilter->horizontalHeader()->logicalIndexAt(mouseEvent->pos());
        if (section >= mSym->dim()) {
            int heatMask = mouseEvent->modifiers().testFlag(Qt::ControlModifier) ? mHeatedAttributes : 0;
            heatMask ^= (1 << (section - mSym->dim()));
            if (!heatMask) heatMask = mHeatedAttributes;
            setHeatedAttributes(heatMask);
        }
    }

    // Quick select feature for attributes
    QCheckBox* checkbox = qobject_cast<QCheckBox*>(watched);
    if (checkbox && mShowValColActions.contains(checkbox) && event->type() == QEvent::MouseButtonPress) {
        QMouseEvent *mouseEvent = static_cast<QMouseEvent*>(event);
        if (mouseEvent->button() == Qt::MiddleButton || (mouseEvent->modifiers() & Qt::ControlModifier && mouseEvent->button() == Qt::LeftButton)) {
            for (QCheckBox* cb : mShowValColActions)
                cb->setChecked(cb == checkbox);
            mVisibleValColWidget->window()->close();
            return true;
        }
    }

    // Ctrl+Shift+Home and Ctrl+Shift+End
    if (event->type() == QEvent::KeyPress) {
        QTableView* tv = qobject_cast<QTableView*>(watched);

        if (tv && (tv == ui->tvTableView || tv == ui->tvListView) && tv->model()) {
            QKeyEvent *keyEvent = static_cast<QKeyEvent*>(event);
            Qt::KeyboardModifiers mods = keyEvent->modifiers();

            if ((mods & Qt::ControlModifier) && (mods & Qt::ShiftModifier)) {
                int key = keyEvent->key();

                if (key == Qt::Key_End || key == Qt::Key_Home) {
                    QModelIndex current = tv->currentIndex();

                    if (current.isValid()) {
                        QHeaderView* header = tv->horizontalHeader();
                        int currentVisualCol = header->visualIndex(current.column());

                        int targetRow = 0;
                        int targetVisualCol = 0;

                        if (key == Qt::Key_End) {
                            targetRow = tv->model()->rowCount() - 1;
                            targetVisualCol = header->count() - 1;
                            while (targetVisualCol >= 0 && header->isSectionHidden(header->logicalIndex(targetVisualCol)))
                                targetVisualCol--;
                        } else { // Qt::Key_Home
                            targetRow = 0;
                            targetVisualCol = 0;
                            while (targetVisualCol < header->count() && header->isSectionHidden(header->logicalIndex(targetVisualCol)))
                                targetVisualCol++;
                        }

                        int targetLogicalCol = header->logicalIndex(targetVisualCol);
                        QModelIndex targetIndex = tv->model()->index(targetRow, targetLogicalCol);

                        if (targetIndex.isValid()) {
                            int minRow = qMin(current.row(), targetRow);
                            int maxRow = qMax(current.row(), targetRow);
                            int minVisualCol = qMin(currentVisualCol, targetVisualCol);
                            int maxVisualCol = qMax(currentVisualCol, targetVisualCol);

                            QItemSelection selection;

                            for (int vCol = minVisualCol; vCol <= maxVisualCol; ++vCol) {
                                int lCol = header->logicalIndex(vCol);

                                if (header->isSectionHidden(lCol))
                                    continue;

                                QModelIndex topCell = tv->model()->index(minRow, lCol);
                                QModelIndex bottomCell = tv->model()->index(maxRow, lCol);

                                if (topCell.isValid() && bottomCell.isValid())
                                    selection.select(topCell, bottomCell);
                            }
                            tv->selectionModel()->select(selection, QItemSelectionModel::ClearAndSelect);
                            tv->selectionModel()->setCurrentIndex(targetIndex, QItemSelectionModel::NoUpdate);
                            return true;
                        }
                    }
                }
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}

void GdxSymbolView::applyState(GdxSymbolViewState* symViewState)
{
    ui->tvListView->horizontalHeader()->restoreState(symViewState->listViewHeaderState());

    mAutoResizeLV = symViewState->autoResizeLV();
    mAutoResizeTV = symViewState->autoResizeTV();

    mSqDefaults->setChecked(symViewState->sqDefaults());
    mSqZeroes->setChecked(symViewState->sqTrailingZeroes());
    mRestoreSqZeroes = symViewState->restoreSqZeroes();
    mPrecision->setValue(symViewState->numericalPrecision());
    mValFormat->setCurrentIndex(symViewState->valFormatIndex());
    setHeatedAttributes(symViewState->heatedAttributes());

    if (mAutoResizeLV)
        autoResizeListViewColumns();

    if (symViewState->tableViewLoaded()) {
        if (!symViewState->tableViewActive()) {
            initTableViewModel(symViewState->tvColDim(), symViewState->tvDimOrder());
            if (mAutoResizeTV)
                autoResizeTableViewColumns(true);
        }
        if (!mAutoResizeTV)
            restoreTableViewHeaderState(symViewState);
        else
            autoResizeTableViewColumns();
        ui->tvTableViewFilter->horizontalHeader()->restoreState(symViewState->tableViewFilterHeaderState());
        ui->tvTableViewFilter->resizeColumnsToContents();
        mTVFirstInit = false;
    }
    mLVFirstInit = false;
    if (mSym->type() == GMS_DT_EQU || mSym->type() == GMS_DT_VAR) {
        for (int i=0; i< GMS_VAL_MAX; i++)
            mShowValColActions.at(i)->setChecked(symViewState->getShowAttributes().at(i));
    }
    ui->tbHeatmap->setChecked(symViewState->showHeatmap());
    ui->cbHeatmapFilter->setChecked(symViewState->heatmapUseFilter());
    updateHeatmapButton();
    mStateInitialized = true;

    mChartState = symViewState->chartState();
    // if another view of the same file has the chart (open or closed), the stored state is outdated for this
    // view, e.g. a newly pinned view starts from a state that can be older than the closing of the chart
    if (ChartDialog::isOpen(mChartState) && !ChartDialog::find(chartKey()))
        showChart(false);
}

void GdxSymbolView::applyFilters(GdxSymbolViewState *symViewState)
{
    // apply uel filters
    mPendingUncheckedLabels.resize(mSym->dim());
    for (int i=0; i<mSym->dim(); i++) {
        bool filterActive = false;
        LabelFilter *lf = mSym->labelFilter(i);
        if (!symViewState->uncheckedLabels().at(i).empty()) {
            for (const QString &l : symViewState->uncheckedLabels().at(i)) {
                int uel = mGdxSymbolTable->label2Uel(l);
                if (uel != -1) {
                    bool labelExistsInColumn = lf->isUelShown(uel);
                    if (!labelExistsInColumn)
                        mPendingUncheckedLabels[i].append(l);
                    filterActive = filterActive || labelExistsInColumn;
                    lf->setUelShown(uel, false);
                } else
                    mPendingUncheckedLabels[i].append(l);
            }
        }
        lf->setActive(filterActive);
    }

    // apply value filters
    for (int i=0; i<mSym->numericalColumnCount(); i++) {
        ValueFilter vf = symViewState->getValueFilter(i);
        if (vf.active)
            mSym->setValueFilter(i, vf);
    }

    mSym->filterRows();
    heatmapChanged();
}

void GdxSymbolView::saveState(GdxSymbolViewState* symViewState)
{
    if (!symViewState) return;
    saveFilters(symViewState);
    symViewState->setSqDefaults(mSqDefaults->isChecked());
    symViewState->setSqTrailingZeroes(mSqZeroes->isChecked());
    symViewState->setRestoreSqZeroes(mRestoreSqZeroes);
    symViewState->setNumericalPrecision(mPrecision->value());
    symViewState->setValFormatIndex(mValFormat->currentIndex());
    symViewState->setHeatedAttributes(mHeatedAttributes);

    symViewState->setDim(mSym->dim());
    symViewState->setType(mSym->type());

    symViewState->setTableViewActive(mTableView);
    symViewState->setListViewHeaderState(ui->tvListView->horizontalHeader()->saveState());

    symViewState->setAutoResizeLV(mAutoResizeLV);
    symViewState->setAutoResizeTV(mAutoResizeTV);

    QList<bool> showAttributes;
    for (QCheckBox* cb : std::as_const(mShowValColActions))
        showAttributes.append(cb->isChecked());
    symViewState->setShowAttributes(showAttributes);

    symViewState->setTableViewLoaded(mTvModel != nullptr);
    if (mTvModel && symViewState->tableViewLoaded()) {
        symViewState->setTvColDim(mTvModel->tvColDim());
        symViewState->setTvDimOrder(mTvModel->tvDimOrder());
        symViewState->setTableViewFilterHeaderState(ui->tvTableViewFilter->horizontalHeader()->saveState());
        saveTableViewHeaderState(symViewState);
    }
    symViewState->setShowHeatmap(ui->tbHeatmap->isChecked());
    symViewState->setHeatmapUseFilter(ui->cbHeatmapFilter->isChecked());
    // only the view that owns the chart stores it as open: another view of the same file (a tab and the pinned
    // view) must not reopen it, e.g. after the owner was closed, or take it over when the file is reloaded
    QVariantMap chartState = mChartDialog ? mChartDialog->saveState() : mChartState;
    if (!mChartDialog && !chartState.isEmpty())
        chartState.insert("open", false);
    symViewState->setChartState(chartState);
}

void GdxSymbolView::saveFilters(GdxSymbolViewState *symViewState)
{
    // save uel filters
    QList<QStringList> uncheckedLabels;
    for (int i=0; i<mSym->dim(); i++) {
        LabelFilter *lf = mSym->labelFilter(i);
        QStringList labels;
        if (mSym->filterActive(i)) {
            for (int u : *mSym->uelsInColumn().at(i)) {
                if (!lf->isUelShown(u))
                    labels.append(mGdxSymbolTable->uel2Label(u));
            }
        }
        uncheckedLabels.append(labels);
    }
    symViewState->setUncheckedLabels(uncheckedLabels);

    // save value filters
    int colCount = mSym->numericalColumnCount();

    QList<ValueFilter> valueFilters;
    for (int i=0; i<colCount; i++)
        valueFilters.append(mSym->valueFilter(i));
    symViewState->setValueFilter(valueFilters);
}

QList<QHeaderView *> GdxSymbolView::headers()
{
    return QList<QHeaderView*>() << ui->tvListView->horizontalHeader()
                                 << ui->tvTableView->horizontalHeader()
                                 << ui->tvTableViewFilter->horizontalHeader()
                                 << ui->tvListView->verticalHeader()
                                 << ui->tvTableView->verticalHeader();
}

void GdxSymbolView::enableControls()
{
    if (mSym->hasInvalidUel()) {
        ui->tvListView->setSortingEnabled(false);
        ui->tvListView->horizontalHeader()->setSortIndicatorShown(false);
        ui->laError->setVisible(true);
    }

    ui->tvListView->horizontalHeader()->setEnabled(true);
    mInitialHeaderState = ui->tvListView->horizontalHeader()->saveState();
    if (mSym->type() != GMS_DT_SET && mSym->type() != GMS_DT_ALIAS) {
        ui->tbPreferences->setEnabled(true);
        if(mSym->type() == GMS_DT_VAR || mSym->type() == GMS_DT_EQU) {
            mSqDefaults->setEnabled(true);
            ui->tbVisibleValCols->setEnabled(true);
        }
    }
    ui->pbResetSortFilter->setEnabled(true);
    ui->lineEdit->setEnabled(true);
    if (mSym->dim()>=1)
        ui->pbToggleView->setEnabled(true);
    ui->pbHeaderControls->setEnabled(true);
    updateHeatmapButton();
    updateChartButton();
}

bool GdxSymbolView::matchAndSelect(int row, int col, QTableView *tv, QList<bool> matchInDim) {

    // match in data for list view and table view
    if (mSearchRegEx.match(tv->model()->index(row, col).data().toString()).hasMatch())
        return true;

    // match in header for table view only
    if (mTableView) {
        bool searchRowLabels = false;
        bool searchColLabels = false;

        int rowDimCount = mSym->dim() - mTvModel->tvColDim();
        for (int i = 0; i < mTvModel->tvColDim(); i++) {
            if (matchInDim[mTvModel->tvDimOrder().at(rowDimCount + i)]) {
                searchColLabels = true;
                break;
            }
        }

        int firstVisVisualIdx = 0;
        while (firstVisVisualIdx < tv->horizontalHeader()->count() &&
               tv->horizontalHeader()->isSectionHidden(tv->horizontalHeader()->logicalIndex(firstVisVisualIdx))) {
            firstVisVisualIdx++;
        }

        // Only search row labels when evaluating the first visible column of the row
        if (tv->horizontalHeader()->visualIndex(col) == firstVisVisualIdx) {
            for (int i = 0; i < rowDimCount; i++) {
                if (matchInDim[mTvModel->tvDimOrder().at(i)]) {
                    searchRowLabels = true;
                    break;
                }
            }
        }

        if (!searchRowLabels && !searchColLabels)
            return false;

        if (searchRowLabels) {
            QStringList rowLabels = mTvModel->headerData(row, Qt::Vertical).toStringList();

            // exclude dummy headers from search
            if (mTvModel->needDummyRow() && !rowLabels.isEmpty())
                rowLabels.pop_back();

            for (const QString &s : rowLabels) {
                if (mSearchRegEx.match(s).hasMatch())
                    return true;
            }
        }

        if (searchColLabels) {
            QStringList colLabels = mTvModel->headerData(col, Qt::Horizontal).toStringList();

            // exclude dummy headers and level/equation attributes from search
            if (mTvModel->needDummyColumn() && !colLabels.isEmpty())
                colLabels.pop_back();
            if ((mSym->type() == GMS_DT_EQU || mSym->type() == GMS_DT_VAR) && !colLabels.isEmpty())
                colLabels.pop_back();

            for (const QString &s : colLabels) {
                if (mSearchRegEx.match(s).hasMatch())
                    return true;
            }
        }
    }
    return false;
}

void GdxSymbolView::onSearch(bool backward)
{
    if (mSearchRegEx.pattern().isEmpty())
        return;

    markSearchResults();

    QTableView *tv = mTableView ? ui->tvTableView : ui->tvListView;
    if (tv->model()->rowCount() == 0)
        return;
    QModelIndex idx = tv->currentIndex();

    QList<bool> matchInDim;
    for (int d=0; d<mSym->dim(); d++) {
        bool match = false;
        for (int uel : *mSym->uelsInColumn().at(d)) {
            QString label = mSym->gdxSymbolTable()->uel2Label(uel);
            if (mSearchRegEx.match(label).hasMatch()) {
                match = true;
                break;
            }
        }
        matchInDim.append(match);
    }

    QMap<int, int> vToL;  // visual index -> logical index
    for (int i=0; i<tv->model()->columnCount(); i++) {
        if (!tv->horizontalHeader()->isSectionHidden(i)) {
            if (tv == ui->tvListView && i < mSym->dim() && !matchInDim[i])
                continue;
            vToL.insert(tv->horizontalHeader()->visualIndex(i), i);
        }
    }
    if (vToL.isEmpty())
        return;

    int row = idx.row();
    int visualCol = tv->horizontalHeader()->visualIndex(idx.column());
    if (!idx.isValid()) {
        if (backward) {
            row = tv->model()->rowCount();
            visualCol = vToL.firstKey();
        } else {
            row = -1;
            visualCol = vToL.lastKey();
        }
    }
    int startRow = -1;
    int startCol = -1;
    bool first = true;
    while (true) {
        auto iter = vToL.find(visualCol);
        if (backward) {
             if (iter == vToL.begin()) {
                 iter = vToL.end();
                 row--;
             }
             --iter;
        } else {
            ++iter;
            if (iter == vToL.end()) {
                iter = vToL.begin();
                row++;
            }
        }
        visualCol = iter.key();
        if (backward) {
            if (row < 0)
                row = tv->model()->rowCount()-1;
        } else {
            if (row >= tv->model()->rowCount())
                row = 0;
        }
        if (startRow == row && startCol == visualCol) {
            if (idx.isValid())  // restore previous selection if any
                tv->selectionModel()->setCurrentIndex(idx, QItemSelectionModel::SelectCurrent);
            return;
        }
        if (first) {
            startRow = row;
            startCol = visualCol;
            first = false;
        }
        int col = vToL[visualCol];
        if (matchAndSelect(row, col, tv, matchInDim)) {
            tv->selectionModel()->setCurrentIndex(tv->model()->index(row, col), QItemSelectionModel::SelectCurrent);
            return;
        }
    }
}

void GdxSymbolView::setTruncatedDataVisible(bool visible)
{
    // called on every rowCount(), so only rebuild the tooltip when the limit changed
    if (visible && mSym && mSym->maxDisplayRecords() != mTruncatedTooltipLimit) {
        mTruncatedTooltipLimit = mSym->maxDisplayRecords();
        ui->laTruncatedData->setToolTip(QString("Symbol exceeds the maximum number of records (%1) that can be displayed "
                                                "with the current row height and is visually truncated. Zooming out increases this limit.")
                                        .arg(QLocale().toString(mSym->maxDisplayRecords())));
    }
    ui->laTruncatedData->setVisible(visible);
}

void GdxSymbolView::updateMaxDisplayRecords()
{
    if (!mSym)
        return;
    // QHeaderView keeps section positions as int pixels, so rowCount*rowHeight must not exceed INT_MAX
    int rowHeight = qMax(1, ui->tvListView->verticalHeader()->defaultSectionSize());
    mSym->setMaxDisplayRecords((INT_MAX - RESERVE_PIXELS) / rowHeight);
}

void GdxSymbolView::markSearchResults()
{
    mSym->setSearchRegEx(mSearchRegEx);
    refreshSearchHighlight();
}

void GdxSymbolView::resetSearchResults()
{
    mSym->setSearchRegEx(QRegularExpression());
    refreshSearchHighlight();
}

void GdxSymbolView::refreshSearchHighlight()
{
    if (mTableView) {
        ui->tvTableView->setUpdatesEnabled(false);
        ui->tvTableView->setUpdatesEnabled(true);
    } else
        ui->tvListView->viewport()->update();
}

void GdxSymbolView::setHeatedAttributes(int heatedAttributes)
{
    mHeatedAttributes = heatedAttributes;
    heatmapChanged();
}

void GdxSymbolView::on_pbHeaderControls_toggled(bool checked)
{
    emit headerControlsToggled(checked);
}

void GdxSymbolView::on_tbHeatmap_toggled(bool checked)
{
    Q_UNUSED(checked)
    heatmapChanged();
}

void GdxSymbolView::on_cbHeatmapFilter_toggled(bool checked)
{
    Q_UNUSED(checked)
    heatmapChanged();
}




} // namespace gdxviewer
} // namespace studio
} // namespace gams
