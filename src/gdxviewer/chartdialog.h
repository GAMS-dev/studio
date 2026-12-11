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
#ifndef GAMS_STUDIO_GDXVIEWER_CHARTDIALOG_H
#define GAMS_STUDIO_GDXVIEWER_CHARTDIALOG_H

#include <QDockWidget>
#include <QPointer>
#include <QTimer>
#include "settings.h"

class QTableView;
class QAbstractItemModel;
class QComboBox;
class QCheckBox;
class QPushButton;
class QToolButton;
class QSizeGrip;
class QMainWindow;
class QLabel;
class QImage;
class QMimeData;

namespace gams {
namespace studio {
namespace gdxviewer {

class ChartWidget;
class ElidedLabel;
struct ChartData;

///
/// \brief Dock widget that shows the visible content of a GDX table view as chart.
/// It follows changes of the table view (pivoting, filters, squeezed defaults) while open.
/// It is docked to the right area of the main window or floating.
///
class ChartDialog : public QDockWidget
{
    Q_OBJECT

public:
    ChartDialog(QTableView *tableView, int symbolDim, QMainWindow *mainWindow);

    // docks the chart to the right area of the main window (as tab of other charts there) or lets it float
    void place(bool floating);
    void setTableViewActive(bool active);

public slots:
    void scheduleRefresh();

protected:
    bool event(QEvent *event) override;
    void showEvent(QShowEvent *event) override;

private slots:
    void refresh();
    void copyImage();

private:
    QWidget *createTitleBar();
    void setStayOnTop(bool onTop);
    void connectModel(QAbstractItemModel *model);
    void setClipboardImage(const QImage &image);
    void updateHint();
    static QMimeData *createImageMimeData(const QImage &image);
    ChartData collectData() const;

    static constexpr int MaxSeries = 100;
    static constexpr int MaxCategories = 2000;

    QTableView *mTableView;
    QPointer<QAbstractItemModel> mModel;
    ChartWidget *mChart;
    QComboBox *mStyle;
    QCheckBox *mSwap;
    QCheckBox *mHorizontal;
    QComboBox *mCurve;
    QLabel *mTitle;
    QToolButton *mOnTop;
    QToolButton *mFloat;
    QPushButton *mCopyButton;
    ElidedLabel *mHint = nullptr;
    QSizeGrip *mSizeGrip = nullptr;
    QTimer mCopyFeedback;
    int mCopyAttempt = 0;
    QTimer mRefreshTimer;
    bool mTableViewActive = true;
    SettingsKey mTypeKey;
};

} // namespace gdxviewer
} // namespace studio
} // namespace gams

#endif // GAMS_STUDIO_GDXVIEWER_CHARTDIALOG_H
