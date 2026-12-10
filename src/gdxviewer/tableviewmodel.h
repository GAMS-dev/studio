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
#ifndef GAMS_STUDIO_GDXVIEWER_TABLEVIEWMODEL_H
#define GAMS_STUDIO_GDXVIEWER_TABLEVIEWMODEL_H

#include <QAbstractTableModel>
#include "gdxsymbol.h"
#include "gdxsymboltablemodel.h"

namespace gams {
namespace studio {
namespace gdxviewer {

class TableViewModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    // raw double of a cell regardless of heatmap settings; invalid for empty cells and sets
    static const int RawValueRole = Qt::UserRole + 1;

    explicit TableViewModel(GdxSymbol* sym, GdxSymbolTableModel* gdxSymbolTable, QObject *parent = nullptr);
    ~TableViewModel();

    // Header:
    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;

    // Basic functionality:
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;

    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;

    QList<int> tvDimOrder() const;

    int dim();

    // Symbol dimension + 1 for the attributes (var/equ only)
    int tvDimExt() const;

    int tvColDim() const;

    int type();

    void setTableView(int colDim = -1, const QList<int> &tvDims = QList<int>());

    void setTableViewNoArgs();

    // position of the attribute pseudo-dim within tvDimOrder(), -1 if not var/equ
    int attrPos() const;

    // attrPos() relative to its own orientation, -1 if elsewhere
    int attrLocalIndex(Qt::Orientation orientation) const;

    // orientation the attribute currently resides in
    Qt::Orientation attrOrientation() const;

    // GMS_VAL_LEVEL, GMS_VAL_MARGINAL, GMS_VAL_LOWER, GMS_VAL_UPPER, GMS_VAL_SCALE or -1
    int attrValueForSection(int section, Qt::Orientation orientation) const;

    bool isAllDefault(int section, Qt::Orientation orientation) const;

    // whether the dim at this logical filter-strip column (0..dim()-1 for an index dim,
    // dim()..dim()+GMS_VAL_MAX-1 for any attribute column) is currently pivoted into columns
    bool dimInColumns(int logicalFilterColumn) const;

    bool needDummyRow() const;

    bool needDummyColumn() const;

    QList<QList<QString> > labelsInRows() const;

    QStringList domains() const;

    GdxSymbol *sym() const;

    void setHeatedAttributes(int heatedAttribute);

public slots:
    void scrollHTriggered();
    void scrollVTriggered();
signals:
    void initFinished();

private:
    bool isVarEqu() const;
    static QString attrLabel(uint valIdx);

    void calcDefaultSectionsTableView();

    void calcLabelsInRows();
    QList<QList<QString>> mlabelsInRows;

    void initTableView(int nrColDim, QList<int> dimOrder);

    GdxSymbol* mSym;
    GdxSymbolTableModel* mGdxSymbolTable;

    int mTvColDim;
    QList<int> mTvDimOrder;
    QList<QList<uint>> mTvRowHeaders;
    QList<QList<uint>> mTvColHeaders;
    QHash<QList<uint>, int> mTvKeysToValIdx;

    QList<bool> mDefaultSectionsTableView;
    int mHeatedAttributes = 1;

    bool mNeedDummyRow = false;
    bool mNeedDummyColumn = false;
};

} // namespace gdxviewer
} // namespace studio
} // namespace gams

#endif // GAMS_STUDIO_GDXVIEWER_TABLEVIEWMODEL_H
