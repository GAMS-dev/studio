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

#include "chartwidget.h"
#include "dockwidget.h"
#include <QPointer>
#include <QTimer>
#include <QVariantMap>
#include "settings.h"

class QTableView;
class QAbstractItemModel;
class QComboBox;
class QCheckBox;
class QPushButton;
class QToolButton;
class QMainWindow;
class QLabel;
class QImage;
class QMimeData;

namespace gams {
namespace studio {
namespace gdxviewer {

struct ChartData;

///
/// \brief Emits changed() when a chart is opened or closed, or the maximal number of open charts has changed.
///
class ChartTracker : public QObject
{
    Q_OBJECT
public:
    static ChartTracker *instance();
signals:
    void changed();
    void settingsChanged();     // the chart settings may have changed, also emits changed()
private:
    ChartTracker();
};

///
/// \brief Dock widget that shows the visible content of a GDX table view as chart.
/// It follows changes of the table view (pivoting, filters, squeezed defaults) while open.
/// It is docked to the right area of the main window or floating.
///
class ChartDialog : public DockWidget
{
    Q_OBJECT

public:
    // the key identifies the symbol of a GDX file
    ChartDialog(const QString &key, QTableView *tableView, int symbolDim, QMainWindow *mainWindow);
    ~ChartDialog() override;

    bool isOpen() const;                // shown, also as a hidden tab of the dock area; closing only hides it
    // the distraction free mode hides the open charts, they stay open and are shown again when it is left
    static void hideForDistractionFree(bool hide);
    bool isHiddenForDistractionFree() const { return mDistractionFree; }
    static ChartDialog *find(const QString &key);
    static int openCount();
    static bool limitReached();         // the maximal number of open charts (see the settings) is reached

    // docks the chart to the right area of the main window (as tab of other charts there) or lets it float
    void place(bool floating);
    // the complete state: open, docked or floating, position and size, the controls, and the view of the chart
    QVariantMap saveState() const;
    static bool isOpen(const QVariantMap &state);
    void restoreState(const QVariantMap &state);    // everything but whether it is open
    void showRestored(bool current);                // shows the chart without taking the focus or hiding the current tab
    void setTableViewActive(bool active);
    ChartWidget::Style chartStyle() const;
    void setChartStyle(ChartWidget::Style style);
    // the type a new chart of a symbol with this dimension starts with
    static ChartWidget::Style defaultStyle(int symbolDim);
    static QString styleDescription(ChartWidget::Style style);   // tooltip text

public slots:
    void scheduleRefresh();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void moveEvent(QMoveEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private slots:
    void refresh();
    void copyImage();

private:
    void rememberPlace();
    void raiseTab();
    bool isCurrentTab() const;
    void dock(Qt::DockWidgetArea area, const QSize &size);
    void updateControls();
    void connectModel(QAbstractItemModel *model);
    void setClipboardImage(const QImage &image);
    void updateHint();
    void showHints(bool show);
    static QMimeData *createImageMimeData(const QImage &image);
    ChartData collectData() const;

    QString mKey;
    QTableView *mTableView;
    QPointer<QAbstractItemModel> mModel;
    ChartWidget *mChart;
    QComboBox *mStyle;
    QCheckBox *mSwap;
    QCheckBox *mHorizontal;
    QComboBox *mCurve;
    QPushButton *mCopyButton;
    QToolButton *mHintButton = nullptr;
    QLabel *mHintPopup = nullptr;
    QTimer mCopyFeedback;
    int mCopyAttempt = 0;
    bool mCopyPending = false;      // copied when the chart is painted
    QTimer mRefreshTimer;
    bool mTableViewActive = true;
    bool mRaisePending = false;
    QVariantMap mRestoring;                                 // the state to be restored until this is completed
    Qt::DockWidgetArea mArea = Qt::RightDockWidgetArea;     // the recent place when docked
    QSize mDockSize;
    SettingsKey mTypeKey;
    bool mDistractionFree = false;      // hidden by the distraction free mode, but open
    bool mWasCurrentTab = false;        // when it was hidden by the distraction free mode
};

} // namespace gdxviewer
} // namespace studio
} // namespace gams

#endif // GAMS_STUDIO_GDXVIEWER_CHARTDIALOG_H
