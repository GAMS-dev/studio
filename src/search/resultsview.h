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
#ifndef RESULTSVIEW_H
#define RESULTSVIEW_H

#include <QWidget>

namespace gams {
namespace studio {
namespace search {

class SearchDialog;

namespace Ui {
class ResultsView;
}

class Result;
class ResultItem;
class SearchResultModel;
class SearchResultViewItemDelegate;

class ResultsView : public QWidget
{
    Q_OBJECT

public:
    explicit ResultsView(SearchResultModel* searchResultList, SearchDialog *dialog, QWidget *parent = nullptr);
    ~ResultsView();

    bool eventFilter(QObject *watched, QEvent *event) override;
    void resizeColumnsToContent();

    void selectItem(int row);
    int selectedItem();

    void setOutdated();
    bool isOutdated();

    void expandAll();
    void zoomIn();
    void zoomOut();
    void resetZoom();

    void updateTheme();

signals:
    void updateMatchLabel(int row, int max);

protected:
    void keyPressEvent(QKeyEvent* event) override;

private slots:
    void handleDoubleClick();

private:
    void selectResult(const QModelIndex &index);
    int prevSibling(ResultItem *parent);
    int nextSibling();
    void jumpToResult(bool focus = true);

private:
    Ui::ResultsView *ui;
    int mWheelZoomSum = 0;  // see ViewHelper::wheelZoomSteps
    SearchDialog *mDialog;
    SearchResultModel* mResultModel;
    SearchResultViewItemDelegate *mDelegate = nullptr;
    bool mOutdated = false;
};

}
}
}

#endif // RESULTSVIEW_H
