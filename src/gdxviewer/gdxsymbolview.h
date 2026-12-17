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
#ifndef GAMS_STUDIO_GDXVIEWER_GDXSYMBOLVIEW_H
#define GAMS_STUDIO_GDXVIEWER_GDXSYMBOLVIEW_H

#include <QFrame>
#include <QMenu>
#include <QList>
#include <QAction>
#include <QCheckBox>
#include <QSpinBox>
#include <QComboBox>
#include <QPointer>
#include "gdxsymboltablemodel.h"
#include "gdxsymbolviewstate.h"
#include "tableviewdomainmodel.h"
#include "tableviewmodel.h"

namespace gams {
namespace studio {
namespace gdxviewer {

namespace Ui {
class GdxSymbolView;
}

class GdxSymbol;
class NestedHeaderView;
class HeatmapDelegate;
class ChartDialog;
class GdxViewer;

class GdxSymbolView : public QWidget
{
    Q_OBJECT

public:
    enum DefaultSymbolView {listView, tableView };

    explicit GdxSymbolView(QWidget *parent = nullptr);
    ~GdxSymbolView() override;

    void setViewer(GdxViewer *viewer);

    QList<QStringList> pendingUncheckedLabels() const;
    GdxSymbol *sym() const;
    void setSym(GdxSymbol *sym, GdxSymbolTableModel* symbolTable, GdxSymbolViewState* symViewState=nullptr);
    void copySelectionToClipboard(const QString &separator, bool copyLabels = true);
    void toggleColumnHidden();
    void syncTvFilterColumns();
    void applyState(GdxSymbolViewState* symViewState);
    void applyFilters(GdxSymbolViewState* symViewState);
    void saveState(GdxSymbolViewState* symViewState);
    void saveFilters(GdxSymbolViewState* symViewState);
    bool eventFilter(QObject *watched, QEvent *event) override;
    QList<QHeaderView*> headers();
    bool dragInProgress() const;
    void setDragInProgress(bool dragInProgress);
    bool isTableViewActive() const;
    TableViewModel *getTvModel() const;
    QList<int> listViewDimOrder();
    void setFocusSearchEdit();

    void applyDefaults();
    QList<bool> showAttributes();
    bool stateInitialized() const;

    void setSymInfo(QString symName, QString text);
    void setHeaderControlsVisible(bool visible);
    void setHeatedAttributes(int heatedAttributes);

signals:
    void openFile(const QString &filename);
    void headerControlsToggled(bool checked);

public slots:
    void enableControls();
    void toggleSqueezeDefaults(bool checked);
    void resetSortFilter();
    void showFilter(QPoint p);
    void autoResizeColumns();
    void autoResizeTableViewColumns(bool force=false);
    void autoResizeListViewColumns();
    void adjustDomainScrollbar();
    void updateTvModel();
    void updateRecordCount();

protected:
    bool event(QEvent *event) override;
    void keyPressEvent(QKeyEvent *e) override;

private slots:
    void showContextMenu(QPoint p);
    void updateNumericalPrecision();
    void tvFilterScrollLeft();
    void tvFilterScrollRight();
    void onResizeColumnsLV();
    void onResizeColumnsTV();
    void onSearch(bool backward=false);
    void setTruncatedDataVisible(bool visible);
    void updateMaxDisplayRecords();

    void on_pbHeaderControls_toggled(bool checked);
    void on_tbHeatmap_toggled(bool checked);

    void on_cbHeatmapFilter_toggled(bool checked);

private:
    // headroom for viewport/offset calculations inside Qt when deriving the max number of displayable records
    static const int RESERVE_PIXELS = 32768;  // 2^15

    Ui::GdxSymbolView *ui;
    GdxViewer *mViewer = nullptr;   // the owner; not always a parent: the view of a deselected symbol has none
    GdxSymbol *mSym = nullptr;
    TableViewModel* mTvModel = nullptr;
    TableViewDomainModel* mTvDomainModel = nullptr;

    QByteArray mInitialHeaderState;
    QMenu mContextMenuLV;
    QMenu mContextMenuTV;

    void showListView();
    void showTableView(int colDim = -1, const QList<int> &tvDimOrder = QList<int>());
    void initTableViewModel(int colDim, const QList<int> &tvDimOrder);
    void showDefaultView(GdxSymbolViewState* symViewState = nullptr);
    void toggleView();
    void heatmapChanged();
    void updateHeatmapButton();
    void updateChartButton();
    void toggleChart(bool checked);
    void showChart(bool activate);
    void showChartMenu(const QPoint &pos);
    QString chartKey() const;

    void selectAll();
    void resetValFormat();
    void saveTableViewHeaderState(GdxSymbolViewState* symViewState);
    void restoreTableViewHeaderState(GdxSymbolViewState* symViewState);
    QString copySelectionToString(const QString &separator, bool copyLabels = true);
    bool matchAndSelect(int row, int col, QTableView *tv, QList<bool> matchInDim);
    void markSearchResults();
    void resetSearchResults();
    void refreshSearchHighlight();

    QList<QCheckBox *> mShowValColActions;
    QCheckBox* mSqDefaults = nullptr;
    QCheckBox* mSqZeroes = nullptr;
    QSpinBox* mPrecision = nullptr;
    QComboBox* mValFormat = nullptr;
    QWidget *mPreferencesWidget = nullptr;
    QWidget *mVisibleValColWidget = nullptr;
    GdxSymbolTableModel* mGdxSymbolTable = nullptr;
    QAbstractItemDelegate *mOriListDelegate = nullptr;
    QAbstractItemDelegate *mOriTableDelegate = nullptr;
    HeatmapDelegate *mHeatmapDelegate = nullptr;
    QPointer<ChartDialog> mChartDialog;  // a dock widget of the main window, which may delete it first
    QVariantMap mChartState;             // the stored state, used when the chart is created
    QString mHeatmapTooltipBase;

    bool mTableView = false;
    int mTVResizePrecision = 500;
    int mTVResizeColNr = 100;
    bool mRestoreSqZeroes = false;
    numerics::DoubleFormatter::Format mDefaultValFormat = numerics::DoubleFormatter::g;
    int mHeatedAttributes = 1;

    int mTvFilterSection=0;
    int mTvFilterSectionMax=0;

    bool mLVFirstInit = true;
    bool mTVFirstInit = true;
    bool mTVResizeOnInit = true;

    bool mTvPendingUpdate = false;

    DefaultSymbolView mDefaultSymbolView;

    // in case of unchecked filter labels in a restored state that could not be applied because the labels have been removed
    // in the meantime, those labels are stored in mPendingUncheckedLabels and are written back as unchecked labels when
    // the state is stored the next time. As soon as a label becomes available again, it gets unchecked when a state is applied.
    QList<QStringList> mPendingUncheckedLabels;

    bool mDragInProgress = false;
    bool mAutoResizeLV;
    bool mAutoResizeTV;

    // set once applyState()/applyDefaults() has run for this view instance
    bool mStateInitialized = false;

    QRegularExpression mSearchRegEx;
    int mTruncatedTooltipLimit = -1;
};


} // namespace gdxviewer
} // namespace studio
} // namespace gams
#endif // GAMS_STUDIO_GDXVIEWER_GDXSYMBOLVIEW_H
