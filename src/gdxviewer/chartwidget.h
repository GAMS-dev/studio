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
#ifndef GAMS_STUDIO_GDXVIEWER_CHARTWIDGET_H
#define GAMS_STUDIO_GDXVIEWER_CHARTWIDGET_H

#include <QWidget>
#include <QElapsedTimer>
#include <QImage>
#include <QPalette>
#include <QTimer>
#include <atomic>
#include <memory>
#include <QColor>
#include <QHash>
#include <QSet>
#include <QList>
#include <QPainterPath>
#include <QPointF>
#include <QLineF>
#include <QStringList>
#include <QVariantMap>

class QThread;

namespace gams {
namespace studio {
namespace gdxviewer {

///
/// \brief Data for a chart: one value per series and category.
/// Missing values are NaN.
///
struct ChartData
{
    QStringList categories;             // x axis (slices for pie charts)
    QStringList series;                 // lines/bars, one pie each, or y axis of a 3D net
    QList<QList<double>> values;        // [series][category]
    QList<QList<QString>> texts;        // formatted values for tooltips, same layout as values
    QStringList notes;                  // hints shown below the chart

    bool isEmpty() const { return categories.isEmpty() || series.isEmpty(); }
};

///
/// \brief The state of a chart and its painting. It is separate from the widget, so that a copy
/// of it can paint in a thread. Painting also records where things are, for the mouse actions.
///
class ChartPainter
{
public:
    enum class Style { Line, Area, Bar, StackedBar, Pie, Net3D, FilledNet3D, SplineSurface3D };
    // how line and area charts connect their points
    enum class Curve { Straight, Spline, MonotoneSpline };

    // paints the chart into rect; the painter has the font and the antialiasing set
    void paintChart(QPainter &painter, const QRect &rect);
    void setPaintPalette(const QPalette &palette) { mPalette = palette; }
    const QPalette &paintPalette() const { return mPalette; }
    // painting stops early when the flag is set
    void setCancelFlag(const std::atomic_bool *cancel) { mCancel = cancel; }
    int dataVersion() const { return mDataVersion; }
    int legendScroll() const { return mLegendScroll; }

protected:
    struct HitPoint {
        QPointF pos;
        int series;
        int category;
    };
    struct HitRegion {
        QPainterPath path;
        int series;
        int category;       // -1 for a whole line
    };
    struct HitSegment {     // a net line segment in 3D charts
        QPointF a;
        QPointF b;
        int series;         // >= 0 for a line along the categories
        int category;       // >= 0 for a line along the series
    };
    struct HitLine {        // a segment of a line in line and area charts
        QLineF line;
        int series;
    };
    struct LegendEntry {
        QRect rect;         // the whole entry
        QRect swatch;       // the color square: click changes the color, a click on the name the highlight
        QString label;
        int index;
    };
    struct TruncatedLabel { // an elided axis or pie label, its full text is shown as tooltip
        QRectF rect;
        QString text;
    };

    bool is3D() const;
    bool isZoomed() const;                                       // 2D charts
    QColor colorFor(int index, const QString &label) const;
    const QStringList legendLabels() const;                       // series, or categories for pie charts
    bool isHidden(const QString &label) const;
    bool isHighlighted(const QString &label) const;
    bool isDimmed(const QString &label) const;
    QColor heightColor(double t) const;
    QString pointText(int series, int category) const;
    bool valueRange(double &min, double &max, bool skipHidden = false) const;
    bool stackedRange(double &min, double &max) const;
    static QList<double> niceTicks(double min, double max, int maxTicks);
    static QString tickText(double value, double step);
    static QColor seriesColor(int index);

    // takes what the painting of other recorded for the mouse actions
    void takeResults(const ChartPainter &other);
    void clearResults();
    void paintLegend(QPainter &painter, const QRect &rect, const QStringList &labels);
    bool canceled() const;

    ChartData mData;
    Style mStyle = Style::Line;
    bool mHorizontal = false;
    Curve mCurve = Curve::Straight;
    QString mMessage;
    QPalette mPalette;
    const std::atomic_bool *mCancel = nullptr;  // set while painting in a thread
    int mDataVersion = 0;   // counts the changes of the data or the chart type

    // recorded by the painting
    QList<HitPoint> mHitPoints;
    QList<HitRegion> mHitRegions;
    QList<HitSegment> mHitSegments;
    QList<HitLine> mHitLines;
    QList<LegendEntry> mLegendEntries;
    // a legend with more entries than fit can be scrolled with the wheel or the lines showing the hidden ones
    QRect mLegendRect;
    QRect mLegendUp;
    QRect mLegendDown;
    QRect mLegendUnlisted;
    int mLegendScrollMax = 0;   // 0 if all entries fit
    int mLegendPage = 0;        // the entries shown at once
    QList<TruncatedLabel> mTruncatedLabels;
    QRect mColorBar;
    QRect mPlot;                // plot area of the last painted 2D chart
    bool mHighlightActive = false;

    int mLegendScroll = 0;      // the first shown entry
    int mLegendLimit = 100;

    // colors chosen by the user: per legend label, and the ends of the 3D height gradient
    QHash<QString, QColor> mCustomColors;
    QColor mLowColor;
    QColor mHighColor;

    // highlighted legend labels; the highlight is active if one of them is in the current data
    QSet<QString> mHighlighted;
    QSet<QString> mHighlightedCategories;   // category lines of 3D charts
    // legend labels hidden by the user (2D charts only), kept while the data changes
    QSet<QString> mHidden;

    // zoom of 2D charts: the visible part of the value and the category axis as fractions of the full range
    double mValueLo = 0.0;
    double mValueHi = 1.0;
    double mCategoryLo = 0.0;
    double mCategoryHi = 1.0;

    // 3D view
    double mYaw = 0.0;
    double mPitch = 0.0;
    double mZoom = 1.0;
    double mScaleX = 1.0;     // categories
    double mScaleY = 1.0;     // series
    double mScaleZ = 1.0;     // values

private:
    void paintHighlights3D(QPainter &painter, const QList<QList<QPointF>> &projected,
                           const QList<QList<double>> &grid, int ks, int kc);
    QString elideLabel(const QFontMetrics &fm, const QString &text, int width, const QRectF &rect);
    void paintColorBar(QPainter &painter, const QRect &area, double zMin, double zMax, double step);
    void paintMessage(QPainter &painter, const QRect &rect, const QString &text);
    int paintNotes(QPainter &painter, const QRect &rect, const QStringList &notes);
    int legendWidth(const QFontMetrics &fm, const QStringList &labels, int maxWidth) const;
    void paintCartesian(QPainter &painter, const QRect &rect);
    void paintPie(QPainter &painter, const QRect &rect, QStringList &notes);
    void paintNet3D(QPainter &painter, const QRect &rect);
};

///
/// \brief Shows a ChartData as 2D chart (line, area, bar, stacked bar, pie)
/// or as rotatable 3D chart (wireframe net, filled net, or smooth spline surface).
/// The chart is painted in a thread, so large charts don't block the application.
///
class ChartWidget : public QWidget, public ChartPainter
{
    Q_OBJECT

public:
    explicit ChartWidget(QWidget *parent = nullptr);
    ~ChartWidget() override;

    // all styles in display order, their display names, and stable keys for the settings
    static const QList<Style> &styles();
    static QString styleName(Style style);
    static QString styleKey(Style style);
    static Style styleFromKey(const QString &key, Style fallback);

    void setData(const ChartData &data);
    void setLegendLimit(int limit);            // the most entries listed in the legend
    void setStyle(Style style);
    void setHorizontal(bool horizontal);       // categories on the vertical axis
    static bool hasOrientation(Style style);  // whether setHorizontal() applies
    void setCurve(Curve curve);
    static bool hasCurve(Style style);        // whether setCurve() applies
    Style style() const;
    void setMessage(const QString &message);
    void resetView();       // the 3D view and the zoom of 2D charts
    QVariantMap saveView() const;               // zoom, rotation, hidden legend labels, and colors
    void restoreView(const QVariantMap &map);
    // the current chart with an opaque background, null if a new image is being painted (see painted())
    QImage currentImage();
    bool isPainting() const;                    // a new image of the chart is pending

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

    using ChartPainter::isHidden;

signals:
    void painted();                             // a new image of the chart is shown

protected:
    void paintEvent(QPaintEvent *event) override;
    void changeEvent(QEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;

private:
    struct PaintJob;
    void rerender();                    // the state changed, the chart must be painted again
    void dataChanged();                 // the data or the chart type changed
    void showAllIfAllHidden();          // all legend labels of the data are hidden: they are shown
    void startPainting();
    void paintingFinished();
    std::shared_ptr<PaintJob> createJob();
    void paintLegendOverlay(QPainter &painter);

    void zoom2D(const QPointF &pos, double factor, bool values);
    bool hitAt(const QPointF &pos, int &series, int &category) const;
    bool isOnLegend(const QPoint &pos) const;   // legend, its scroll lines, or the 3D color bar
    void handleClick(const QPointF &pos);
    void toggleHighlight(const QString &label);
    void toggleHidden(const QString &label);
    void showOnly(const QString &label);                          // hides all other legend labels
    bool segmentAt(const QPointF &pos, int &series, int &category) const;
    void handleClick3D(const QPointF &pos);
    void clearHighlight();
    int legendEntryAt(const QPoint &pos) const;
    void scrollLegend(int lines);
    int truncatedLabelAt(const QPointF &pos) const;
    int colorBarSideAt(const QPoint &pos) const;    // -1: none, 0: low end, 1: high end
    void chooseLegendColor(int entry);
    void chooseHeightColor(int side);

    // the last painted image of the chart, and the painting in progress
    QImage mImage;
    QSize mImageSize;
    qreal mImageRatio = 0.0;
    int mImageLegendScroll = 0;         // scrolling the legend only paints the legend over the image
    // the legend places of the image, restored when the legend is scrolled back to the place of the image
    QList<LegendEntry> mImageLegendEntries;
    QRect mImageLegendUp;
    QRect mImageLegendDown;
    bool mDirty = true;
    bool mRepaint = false;              // painting again when the current one is finished
    QThread *mThread = nullptr;
    std::shared_ptr<PaintJob> mJob;
    QElapsedTimer mPaintTime;
    QTimer mBusyTimer;                  // shows a hint if painting takes long

    int mLegendWheel = 0;
    bool mPressed = false;
    QPointF mPressPos;
    bool mDragging = false;
    QPointF mDragStart;
};

} // namespace gdxviewer
} // namespace studio
} // namespace gams

#endif // GAMS_STUDIO_GDXVIEWER_CHARTWIDGET_H
