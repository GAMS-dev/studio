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
#include "chartwidget.h"

#include <QPainter>
#include <QMouseEvent>
#include <QWheelEvent>
#include <QToolTip>
#include <QColorDialog>
#include <QContextMenuEvent>
#include <QMenu>
#include <QPointer>
#include <QThread>
#include <QtMath>
#include <algorithm>
#include <cmath>
#include <limits>

namespace gams {
namespace studio {
namespace gdxviewer {

namespace {

const double DefaultYaw = -35.0;
const double DefaultPitch = 25.0;
const int Margin = 8;
const int HitRadius = 6;
const int MaxPies = 12;
const float NetFillAlpha = 0.2f;    // 80% transparent
const QColor DefaultLowColor = QColor::fromHsvF(0.66f, 0.75f, 0.9f);
const QColor DefaultHighColor = QColor::fromHsvF(0.0f, 0.75f, 0.9f);

struct Point3D
{
    double x;
    double y;
    double z;
};

const double NaN = std::numeric_limits<double>::quiet_NaN();

// Catmull-Rom spline between p1 and p2; at borders and gaps the outer points fall back to the inner ones
double catmullRom(double p0, double p1, double p2, double p3, double t)
{
    if (t == 0.0)
        return p1;
    if (std::isnan(p1) || std::isnan(p2))
        return NaN;
    if (std::isnan(p0))
        p0 = p1;
    if (std::isnan(p3))
        p3 = p2;
    const double t2 = t * t, t3 = t2 * t;
    return 0.5 * (2 * p1 + (p2 - p0) * t + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t2 + (3 * p1 - p0 - 3 * p2 + p3) * t3);
}

// inserts k-1 spline points between each pair of values; the original values stay at every k-th position
QList<double> refine(const QList<double> &values, int k)
{
    const int n = int(values.size());
    if (k <= 1 || n < 2)
        return values;
    QList<double> out;
    out.reserve((n - 1) * k + 1);
    for (int i = 0; i + 1 < n; ++i) {
        const double p0 = i > 0 ? values.at(i - 1) : NaN;
        const double p3 = i + 2 < n ? values.at(i + 2) : NaN;
        for (int j = 0; j < k; ++j)
            out << catmullRom(p0, values.at(i), values.at(i + 1), p3, double(j) / k);
    }
    out << values.last();
    return out;
}

// smooth path through all points: Catmull-Rom segments as cubic Bezier curves, ends use the end point as neighbor
QPainterPath splinePath(const QPolygonF &points)
{
    QPainterPath path;
    if (points.isEmpty())
        return path;
    path.moveTo(points.first());
    const int n = int(points.size());
    for (int i = 0; i + 1 < n; ++i) {
        const QPointF &p0 = points.at(qMax(0, i - 1));
        const QPointF &p1 = points.at(i);
        const QPointF &p2 = points.at(i + 1);
        const QPointF &p3 = points.at(qMin(n - 1, i + 2));
        path.cubicTo(p1 + (p2 - p0) / 6.0, p2 - (p3 - p1) / 6.0, p2);
    }
    return path;
}

// smooth path that never leaves the range of two neighbor points (Fritsch-Carlson monotone cubic),
// so every minimum and maximum lies exactly on a data point. The curve is a function of the category
// axis: x for vertical charts, y for horizontal ones.
QPainterPath monotonePath(const QPolygonF &points, bool horizontal)
{
    QPainterPath path;
    const int n = int(points.size());
    if (n == 0)
        return path;
    path.moveTo(points.first());
    if (n < 3) {
        if (n == 2)
            path.lineTo(points.last());
        return path;
    }
    auto u = [&](int i) { return horizontal ? points.at(i).y() : points.at(i).x(); };    // category axis
    auto w = [&](int i) { return horizontal ? points.at(i).x() : points.at(i).y(); };    // value axis
    auto pt = [&](double cu, double cw) { return horizontal ? QPointF(cw, cu) : QPointF(cu, cw); };

    QList<double> d(n - 1), m(n);
    for (int i = 0; i + 1 < n; ++i) {
        double h = u(i + 1) - u(i);
        d[i] = h != 0.0 ? (w(i + 1) - w(i)) / h : 0.0;
    }
    m[0] = d[0];
    m[n - 1] = d[n - 2];
    for (int i = 1; i + 1 < n; ++i)
        m[i] = d[i - 1] * d[i] <= 0.0 ? 0.0 : (d[i - 1] + d[i]) / 2;   // flat at local extremes
    for (int i = 0; i + 1 < n; ++i) {
        if (d[i] == 0.0) {
            m[i] = m[i + 1] = 0.0;
            continue;
        }
        double a = m[i] / d[i], b = m[i + 1] / d[i];
        double r = a * a + b * b;
        if (r > 9.0) {      // limit the tangents to keep the segment monotone
            double t = 3.0 / std::sqrt(r);
            m[i] = t * a * d[i];
            m[i + 1] = t * b * d[i];
        }
    }
    for (int i = 0; i + 1 < n; ++i) {
        double h = u(i + 1) - u(i);
        path.cubicTo(pt(u(i) + h / 3, w(i) + m[i] * h / 3),
                     pt(u(i + 1) - h / 3, w(i + 1) - m[i + 1] * h / 3),
                     points.at(i + 1));
    }
    return path;
}

// spline points per original interval, so that the refined grid stays at about 240 points per axis
int splineSteps(int n)
{
    return n > 1 ? qBound(1, 240 / (n - 1), 8) : 1;
}

} // namespace

struct ChartWidget::PaintJob
{
    ChartPainter chart;         // a copy of the state of the widget
    QFont font;
    QRect contents;
    QSize size;
    qreal ratio = 1.0;
    int dpiX = 96;
    int dpiY = 96;
    std::atomic_bool cancel = false;
    QImage image;

    void run()
    {
        image = QImage((QSizeF(size) * ratio).toSize(), QImage::Format_ARGB32_Premultiplied);
        image.setDevicePixelRatio(ratio);
        // the fonts must have the size they have on the screen
        image.setDotsPerMeterX(qRound(dpiX / 0.0254));
        image.setDotsPerMeterY(qRound(dpiY / 0.0254));
        image.fill(Qt::transparent);
        chart.setCancelFlag(&cancel);
        QPainter painter(&image);
        painter.setFont(font);
        painter.setRenderHint(QPainter::Antialiasing);
        chart.paintChart(painter, contents);
        chart.setCancelFlag(nullptr);
    }
};

ChartWidget::ChartWidget(QWidget *parent)
    : QWidget(parent)
{
    setMouseTracking(true);
    setBackgroundRole(QPalette::Base);
    setAutoFillBackground(true);
    mLowColor = DefaultLowColor;
    mHighColor = DefaultHighColor;
    resetView();
    mBusyTimer.setSingleShot(true);
    mBusyTimer.setInterval(300);
    connect(&mBusyTimer, &QTimer::timeout, this, [this]() { QWidget::update(); });
}

ChartWidget::~ChartWidget()
{
    if (mThread) {
        mJob->cancel = true;
        mThread->wait();
        delete mThread;
    }
}

void ChartWidget::showAllIfAllHidden()
{
    // e.g. a filter of the table leaves only hidden series: the chart would be empty without a hint,
    // with a single series even without a legend
    if (is3D() || mHidden.isEmpty())
        return;
    const QStringList labels = legendLabels();
    if (labels.isEmpty())
        return;
    for (const QString &label : labels) {
        if (!mHidden.contains(label))
            return;
    }
    for (const QString &label : labels)
        mHidden.remove(label);
}

void ChartWidget::dataChanged()
{
    // the recorded places refer to the series and categories of the painted data: they are
    // invalid now, also those of a painting in progress
    ++mDataVersion;
    clearResults();
}

void ChartWidget::rerender()
{
    mDirty = true;
    QWidget::update();
}

std::shared_ptr<ChartWidget::PaintJob> ChartWidget::createJob()
{
    auto job = std::make_shared<PaintJob>();
    job->chart = *this;
    job->chart.setPaintPalette(palette());
    job->font = font();
    job->contents = contentsRect();
    job->size = size();
    job->ratio = devicePixelRatioF();
    job->dpiX = logicalDpiX();
    job->dpiY = logicalDpiY();
    return job;
}

void ChartWidget::startPainting()
{
    if (mThread) {
        // the running painting is outdated: paint again when it ended; a long one is stopped,
        // a short one is finished, so that e.g. rotating a 3D chart keeps showing new images
        mRepaint = true;
        if (mPaintTime.elapsed() > 1000)
            mJob->cancel = true;
        return;
    }
    mDirty = false;
    mRepaint = false;
    mJob = createJob();
    mImageSize = mJob->size;
    mImageRatio = mJob->ratio;
    std::shared_ptr<PaintJob> job = mJob;
    mThread = QThread::create([job]() { job->run(); });
    connect(mThread, &QThread::finished, this, &ChartWidget::paintingFinished);
    mPaintTime.start();
    mBusyTimer.start();
    mThread->start();
}

void ChartWidget::paintingFinished()
{
    mThread->deleteLater();
    mThread = nullptr;
    mBusyTimer.stop();
    std::shared_ptr<PaintJob> job = std::move(mJob);
    if (!job->cancel) {
        mImage = job->image;
        mImageLegendScroll = job->chart.legendScroll();
        if (job->chart.dataVersion() == mDataVersion) {
            takeResults(job->chart);
            mImageLegendEntries = mLegendEntries;
            mImageLegendUp = mLegendUp;
            mImageLegendDown = mLegendDown;
        }
        else
            mDirty = true;
    }
    if (mRepaint || job->cancel)
        mDirty = true;
    QWidget::update();
    if (!mDirty)
        emit painted();
}

bool ChartWidget::isPainting() const
{
    return mThread || (mDirty && isVisible());
}

QImage ChartWidget::currentImage()
{
    if (mDirty || mThread || mImage.isNull() || mImage.deviceIndependentSize().toSize() != size())
        return QImage();
    // opaque: some Windows applications paste an alpha channel as black background or not at all
    QImage image(mImage.size(), QImage::Format_RGB32);
    image.setDevicePixelRatio(mImage.devicePixelRatio());
    image.fill(palette().color(QPalette::Base));
    QPainter painter(&image);
    painter.drawImage(rect(), mImage);
    paintLegendOverlay(painter);
    return image;
}

void ChartWidget::paintLegendOverlay(QPainter &painter)
{
    if (mImage.isNull() || mImage.deviceIndependentSize().toSize() != size() || mLegendRect.isEmpty())
        return;
    if (mLegendScroll == mImageLegendScroll) {
        // scrolled back: the image shows the legend, its places apply again
        mLegendEntries = mImageLegendEntries;
        mLegendUp = mImageLegendUp;
        mLegendDown = mImageLegendDown;
        return;
    }
    // the legend was scrolled: it is painted again over the image, the chart itself is unchanged
    painter.save();
    painter.fillRect(mLegendRect, palette().color(QPalette::Base));
    painter.setFont(font());
    painter.setRenderHint(QPainter::Antialiasing);
    setPaintPalette(palette());
    mLegendEntries.clear();
    mLegendUp = QRect();
    mLegendDown = QRect();
    mLegendUnlisted = QRect();
    paintLegend(painter, mLegendRect, legendLabels());
    painter.restore();
}

void ChartWidget::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event)
    if (mDirty || mImageSize != size() || !qFuzzyCompare(mImageRatio, devicePixelRatioF()))
        startPainting();
    QPainter painter(this);
    // while the new image is painted, the last one is shown, scaled if the size changed
    if (!mImage.isNull())
        painter.drawImage(rect(), mImage);
    paintLegendOverlay(painter);
    if (mThread && mPaintTime.elapsed() >= mBusyTimer.interval()) {
        const QString text = "Drawing the chart...";
        QFontMetrics fm(font());
        QRect box(0, 0, fm.horizontalAdvance(text) + 4 * Margin, fm.height() + 2 * Margin);
        box.moveCenter(rect().center());
        painter.setRenderHint(QPainter::Antialiasing);
        QColor back = palette().color(QPalette::Base);
        back.setAlphaF(0.85f);
        painter.setPen(palette().color(QPalette::Mid));
        painter.setBrush(back);
        painter.drawRoundedRect(box, 4, 4);
        painter.setPen(palette().color(QPalette::Text));
        painter.drawText(box, Qt::AlignCenter, text);
    }
}

void ChartWidget::changeEvent(QEvent *event)
{
    if (event->type() == QEvent::PaletteChange || event->type() == QEvent::FontChange
            || event->type() == QEvent::StyleChange)
        rerender();
    QWidget::changeEvent(event);
}

void ChartPainter::takeResults(const ChartPainter &other)
{
    mHitPoints = other.mHitPoints;
    mHitRegions = other.mHitRegions;
    mHitSegments = other.mHitSegments;
    mHitLines = other.mHitLines;
    mLegendEntries = other.mLegendEntries;
    mLegendRect = other.mLegendRect;
    mLegendUp = other.mLegendUp;
    mLegendDown = other.mLegendDown;
    mLegendUnlisted = other.mLegendUnlisted;
    mLegendScrollMax = other.mLegendScrollMax;
    mLegendPage = other.mLegendPage;
    mTruncatedLabels = other.mTruncatedLabels;
    mColorBar = other.mColorBar;
    mPlot = other.mPlot;
    mHighlightActive = other.mHighlightActive;
}

bool ChartPainter::canceled() const
{
    return mCancel && mCancel->load(std::memory_order_relaxed);
}

void ChartWidget::setData(const ChartData &data)
{
    mData = data;
    mMessage.clear();
    showAllIfAllHidden();
    dataChanged();
    rerender();
}

void ChartWidget::setStyle(Style style)
{
    mStyle = style;
    setCursor(is3D() ? Qt::OpenHandCursor : Qt::ArrowCursor);
    showAllIfAllHidden();
    dataChanged();
    rerender();
}

void ChartWidget::setHorizontal(bool horizontal)
{
    mHorizontal = horizontal;
    rerender();
}

void ChartWidget::setCurve(Curve curve)
{
    mCurve = curve;
    rerender();
}

bool ChartWidget::hasCurve(Style style)
{
    return style == Style::Line || style == Style::Area;
}

bool ChartWidget::hasOrientation(Style style)
{
    return style == Style::Line || style == Style::Area || style == Style::Bar || style == Style::StackedBar;
}

ChartWidget::Style ChartWidget::style() const
{
    return mStyle;
}

void ChartWidget::setMessage(const QString &message)
{
    mMessage = message;
    dataChanged();
    rerender();
}

void ChartWidget::resetView()
{
    mValueLo = 0.0;
    mValueHi = 1.0;
    mCategoryLo = 0.0;
    mCategoryHi = 1.0;
    mYaw = DefaultYaw;
    mPitch = DefaultPitch;
    mZoom = 1.0;
    mScaleX = 1.0;
    mScaleY = 1.0;
    mScaleZ = 1.0;
    rerender();
}

QVariantMap ChartWidget::saveView() const
{
    QVariantMap map;
    map.insert("zoom2D", QVariantList {mValueLo, mValueHi, mCategoryLo, mCategoryHi});
    map.insert("view3D", QVariantList {mYaw, mPitch, mZoom, mScaleX, mScaleY, mScaleZ});
    if (!mHidden.isEmpty())
        map.insert("hidden", QStringList(mHidden.cbegin(), mHidden.cend()));
    if (!mCustomColors.isEmpty()) {
        QVariantMap colors;
        for (auto it = mCustomColors.cbegin(); it != mCustomColors.cend(); ++it)
            colors.insert(it.key(), it.value().name());
        map.insert("colors", colors);
    }
    if (mLowColor != QColor(DefaultLowColor) || mHighColor != QColor(DefaultHighColor))
        map.insert("heightColors", QStringList {mLowColor.name(), mHighColor.name()});
    return map;
}

void ChartWidget::restoreView(const QVariantMap &map)
{
    resetView();
    // invalid values are ignored, the limits are those of the mouse actions
    auto numbers = [&map](const QString &key, int count) {
        QList<double> res;
        const QVariantList list = map.value(key).toList();
        for (const QVariant &value : list) {
            bool ok;
            res << value.toDouble(&ok);
            if (!ok || !qIsFinite(res.last())) return QList<double>();
        }
        return res.size() == count ? res : QList<double>();
    };
    const QList<double> zoom = numbers("zoom2D", 4);
    if (!zoom.isEmpty() && zoom.at(0) >= 0.0 && zoom.at(0) < zoom.at(1) && zoom.at(1) <= 1.0
            && zoom.at(2) >= 0.0 && zoom.at(2) < zoom.at(3) && zoom.at(3) <= 1.0) {
        mValueLo = zoom.at(0);
        mValueHi = zoom.at(1);
        mCategoryLo = zoom.at(2);
        mCategoryHi = zoom.at(3);
    }
    const QList<double> view = numbers("view3D", 6);
    if (!view.isEmpty()) {
        mYaw = view.at(0);
        mPitch = qBound(-89.0, view.at(1), 89.0);
        mZoom = qBound(0.2, view.at(2), 10.0);
        mScaleX = qBound(0.1, view.at(3), 10.0);
        mScaleY = qBound(0.1, view.at(4), 10.0);
        mScaleZ = qBound(0.1, view.at(5), 10.0);
    }
    const QStringList hidden = map.value("hidden").toStringList();
    mHidden = QSet<QString>(hidden.cbegin(), hidden.cend());
    mCustomColors.clear();
    const QVariantMap colors = map.value("colors").toMap();
    for (auto it = colors.cbegin(); it != colors.cend(); ++it) {
        const QColor color = QColor::fromString(it.value().toString());
        if (color.isValid())
            mCustomColors.insert(it.key(), color);
    }
    const QStringList heightColors = map.value("heightColors").toStringList();
    if (heightColors.size() == 2 && QColor::isValidColorName(heightColors.first())
            && QColor::isValidColorName(heightColors.last())) {
        mLowColor = QColor::fromString(heightColors.first());
        mHighColor = QColor::fromString(heightColors.last());
    }
    rerender();
}

QSize ChartWidget::sizeHint() const
{
    return QSize(800, 500);
}

QSize ChartWidget::minimumSizeHint() const
{
    return QSize(200, 150);
}

bool ChartPainter::is3D() const
{
    return mStyle == Style::Net3D || mStyle == Style::FilledNet3D || mStyle == Style::SplineSurface3D;
}

void ChartPainter::clearResults()
{
    mHitPoints.clear();
    mHitRegions.clear();
    mHitSegments.clear();
    mHitLines.clear();
    mLegendEntries.clear();
    mLegendRect = QRect();
    mLegendUp = QRect();
    mLegendDown = QRect();
    mLegendUnlisted = QRect();
    mLegendScrollMax = 0;
    mTruncatedLabels.clear();
    mColorBar = QRect();
    mPlot = QRect();
    mHighlightActive = false;
}

void ChartPainter::paintChart(QPainter &painter, const QRect &contents)
{
    clearResults();
    for (const QString &label : legendLabels()) {
        if (mHighlighted.contains(label)) {
            mHighlightActive = true;
            break;
        }
    }
    if (is3D() && !mHighlightActive) {
        for (const QString &label : std::as_const(mData.categories)) {
            if (mHighlightedCategories.contains(label)) {
                mHighlightActive = true;
                break;
            }
        }
    }

    QRect rect = contents.adjusted(Margin, Margin, -Margin, -Margin);
    if (!mMessage.isEmpty()) {
        paintMessage(painter, rect, mMessage);
        return;
    }
    if (mData.isEmpty()) {
        paintMessage(painter, rect, "No numerical data to show.");
        return;
    }
    double min, max;
    if (!valueRange(min, max)) {
        paintMessage(painter, rect, "All values are missing or special values.");
        return;
    }

    QStringList notes = mData.notes;
    if (mStyle == Style::Pie) {
        // pies add up to two notes of their own: reserve space for them below the pies
        QRect pieRect = rect;
        QStringList pieNotes;
        QFontMetrics fm(painter.font());
        int reserve = notes.isEmpty() ? 0 : fm.height() * int(notes.size()) + Margin;
        pieRect.setBottom(pieRect.bottom() - reserve - 2 * fm.height());
        paintPie(painter, pieRect, pieNotes);
        paintNotes(painter, rect, notes + pieNotes);
        return;
    }
    rect.setBottom(rect.bottom() - paintNotes(painter, rect, notes));
    if (is3D())
        paintNet3D(painter, rect);
    else
        paintCartesian(painter, rect);
}

void ChartPainter::paintMessage(QPainter &painter, const QRect &rect, const QString &text)
{
    painter.setPen(mPalette.color(QPalette::PlaceholderText));
    painter.drawText(rect, Qt::AlignCenter | Qt::TextWordWrap, text);
}

int ChartPainter::paintNotes(QPainter &painter, const QRect &rect, const QStringList &notes)
{
    if (notes.isEmpty())
        return 0;
    QFontMetrics fm(painter.font());
    int height = fm.height() * int(notes.size());
    QRect noteRect(rect.left(), rect.bottom() - height, rect.width(), height);
    painter.setPen(mPalette.color(QPalette::PlaceholderText));
    painter.drawText(noteRect, Qt::AlignLeft | Qt::AlignBottom, notes.join("\n"));
    return height + Margin;
}

int ChartPainter::legendWidth(const QFontMetrics &fm, const QStringList &labels, int maxWidth) const
{
    int width = 0;
    for (const QString &label : labels)
        width = qMax(width, fm.horizontalAdvance(label));
    width += fm.height();   // the color square
    // the lines about entries hidden by scrolling or not listed at all, see paintLegend()
    width = qMax(width, fm.horizontalAdvance(QString("%1 %L2 more").arg(QChar(0x25BC)).arg(labels.size())));
    if (labels.size() > mLegendLimit)
        width = qMax(width, fm.horizontalAdvance(QString("+%L1 not listed").arg(labels.size() - mLegendLimit)));
    return qMin(width + 2 * Margin, maxWidth);
}

void ChartPainter::paintLegend(QPainter &painter, const QRect &rect, const QStringList &labels)
{
    QFontMetrics fm(painter.font());
    const QColor textColor = mPalette.color(QPalette::Text);
    const int sw = fm.height() - 4;
    const int textWidth = rect.width() - sw - 4 - Margin;
    // the legend lists up to the limit, the last line tells about the others
    const int n = qMin(int(labels.size()), mLegendLimit);
    const int unlisted = int(labels.size()) - n;
    const int rows = qMax(1, rect.height() / fm.height() - (unlisted > 0 ? 1 : 0));
    mLegendRect = rect;
    int first = 0;
    int count = n;
    if (n > rows) {
        // the first and the last line tell how many entries are hidden above and below
        count = qMax(1, rows - 2);
        mLegendScrollMax = n - count;
        mLegendPage = count;
        first = qBound(0, mLegendScroll, mLegendScrollMax);
    }
    int y = rect.top();
    auto moreLine = [&](const QString &arrow, int hidden) {
        const QRect line(rect.left() + Margin, y, rect.width() - Margin, fm.height());
        if (hidden > 0) {
            painter.setPen(mPalette.color(QPalette::PlaceholderText));
            painter.drawText(line, Qt::AlignLeft | Qt::AlignVCenter, QString("%1 %L2 more").arg(arrow).arg(hidden));
        }
        y += fm.height();
        return hidden > 0 ? line : QRect();
    };
    if (n > rows)
        mLegendUp = moreLine(QString(QChar(0x25B2)), first);
    for (int i = first; i < first + count; ++i) {
        const QString &label = labels.at(i);
        const bool hidden = isHidden(label);
        QColor swatchColor = colorFor(i, label);
        if (isDimmed(label))
            swatchColor.setAlphaF(0.3f);
        const QRect swatch(rect.left() + Margin, y + 2, sw, sw);
        if (hidden) {   // only the outline of the color
            painter.setPen(swatchColor);
            painter.setBrush(Qt::NoBrush);
            painter.drawRect(swatch.adjusted(0, 0, -1, -1));
        } else {
            painter.fillRect(swatch, swatchColor);
        }
        mLegendEntries << LegendEntry{QRect(rect.left() + Margin, y, sw + 4 + textWidth, fm.height()),
                                      swatch.adjusted(-2, -2, 2, 2), label, i};
        painter.save();
        if (isHighlighted(label) || hidden) {
            QFont font = painter.font();
            font.setBold(!hidden);
            font.setStrikeOut(hidden);
            painter.setFont(font);
        }
        painter.setPen(isDimmed(label) || hidden ? mPalette.color(QPalette::PlaceholderText) : textColor);
        painter.drawText(QRect(rect.left() + Margin + sw + 4, y, textWidth, fm.height()),
                         Qt::AlignLeft | Qt::AlignVCenter,
                         QFontMetrics(painter.font()).elidedText(label, Qt::ElideRight, textWidth));
        painter.restore();
        y += fm.height();
    }
    if (n > rows)
        mLegendDown = moreLine(QString(QChar(0x25BC)), n - first - count);
    if (unlisted > 0) {
        painter.setPen(mPalette.color(QPalette::PlaceholderText));
        mLegendUnlisted = QRect(rect.left() + Margin, y, rect.width() - Margin, fm.height());
        painter.drawText(mLegendUnlisted, Qt::AlignLeft | Qt::AlignVCenter, QString("+%L1 not listed").arg(unlisted));
    }
}

void ChartWidget::setLegendLimit(int limit)
{
    if (mLegendLimit == limit) return;
    mLegendLimit = qMax(1, limit);
    rerender();
}

void ChartWidget::scrollLegend(int lines)
{
    const int scroll = qBound(0, qBound(0, mLegendScroll, mLegendScrollMax) + lines, mLegendScrollMax);
    if (scroll == mLegendScroll) return;
    mLegendScroll = scroll;
    QWidget::update();  // only the legend, see paintEvent()
}

bool ChartPainter::valueRange(double &min, double &max, bool skipHidden) const
{
    min = std::numeric_limits<double>::max();
    max = std::numeric_limits<double>::lowest();
    for (int s = 0; s < mData.values.size(); ++s) {
        if (skipHidden && isHidden(mData.series.value(s)))
            continue;
        for (double v : mData.values.at(s)) {
            if (std::isnan(v))
                continue;
            min = qMin(min, v);
            max = qMax(max, v);
        }
    }
    return min <= max;
}

bool ChartPainter::stackedRange(double &min, double &max) const
{
    min = 0.0;
    max = 0.0;
    bool any = false;
    for (int c = 0; c < mData.categories.size(); ++c) {
        double pos = 0.0, neg = 0.0;
        for (int s = 0; s < mData.series.size(); ++s) {
            double v = mData.values[s][c];
            if (std::isnan(v) || isHidden(mData.series.at(s)))
                continue;
            (v >= 0 ? pos : neg) += v;
            any = true;
        }
        min = qMin(min, neg);
        max = qMax(max, pos);
    }
    return any;
}

QString ChartPainter::pointText(int series, int category) const
{
    if (series < 0 || series >= mData.series.size() || series >= mData.values.size()
            || category >= mData.categories.size() || category >= mData.values.at(series).size())
        return QString();
    if (category < 0)   // a line between the points
        return QString("<b>%1</b>").arg(mData.series.at(series).toHtmlEscaped());
    QString value = mData.texts.value(series).value(category);
    if (value.isEmpty())
        value = QString::number(mData.values[series][category], 'g', 10);
    return QString("<b>%1</b><br>%2: %3").arg(mData.categories.at(category).toHtmlEscaped(),
                                              mData.series.at(series).toHtmlEscaped(),
                                              value.toHtmlEscaped());
}

void ChartPainter::paintCartesian(QPainter &painter, const QRect &area)
{
    const bool stacked = mStyle == Style::StackedBar;
    const bool bars = mStyle == Style::Bar || stacked;
    const bool fromZero = bars || mStyle == Style::Area;
    const bool horizontal = mHorizontal;
    double min, max;
    // the axis fits the shown series; if all are hidden, it keeps the range of all values
    const bool shown = stacked ? stackedRange(min, max) : valueRange(min, max, true);
    if (!shown)
        valueRange(min, max);
    if (fromZero) {
        min = qMin(min, 0.0);
        max = qMax(max, 0.0);
    }
    QFontMetrics fm(painter.font());
    const int maxTicks = horizontal ? qMax(2, area.width() / 90) : qMax(2, area.height() / 40);
    QList<double> ticks = niceTicks(min, max, maxTicks);
    double vMin = ticks.first();
    double vMax = ticks.last();
    double step = ticks.size() > 1 ? ticks.at(1) - ticks.at(0) : 1.0;
    if (mValueLo > 0.0 || mValueHi < 1.0) {
        // zoomed: the axis shows exactly the zoomed range, with the ticks inside of it
        const double lo = vMin + (vMax - vMin) * mValueLo;
        const double hi = vMin + (vMax - vMin) * mValueHi;
        ticks = niceTicks(lo, hi, maxTicks);
        step = ticks.size() > 1 ? ticks.at(1) - ticks.at(0) : 1.0;
        const double eps = step * 1e-9;
        ticks.removeIf([lo, hi, eps](double t) { return t < lo - eps || t > hi + eps; });
        vMin = lo;
        vMax = hi;
    }

    const int nCat = int(mData.categories.size());
    const int nSer = int(mData.series.size());
    const int legend = nSer > 1 ? legendWidth(fm, mData.series, area.width() / 3) : 0;
    int tickWidth = 0;
    for (double t : ticks)
        tickWidth = qMax(tickWidth, fm.horizontalAdvance(tickText(t, step)));
    int maxLabelWidth = 0;
    for (const QString &c : std::as_const(mData.categories))
        maxLabelWidth = qMax(maxLabelWidth, fm.horizontalAdvance(c));
    const int labelWidth = qMin(maxLabelWidth, 150);

    // vertical: categories along the bottom, values up the left side
    // horizontal: categories down the left side, values along the bottom
    QRect plot = horizontal
            ? area.adjusted(labelWidth + Margin, fm.height() / 2, -legend - tickWidth / 2, -(fm.height() + Margin))
            : area.adjusted(tickWidth + Margin, fm.height() / 2, -legend, -(fm.height() + Margin));
    if (plot.width() < 20 || plot.height() < 20)
        return;

    const QColor textColor = mPalette.color(QPalette::Text);
    QColor gridColor = textColor;
    gridColor.setAlphaF(0.15f);
    mPlot = plot;
    // the visible part of the categories (all if not zoomed), in category units
    const double catFirst = nCat * mCategoryLo;
    const double slot = double(horizontal ? plot.height() : plot.width()) / (nCat * (mCategoryHi - mCategoryLo));
    auto catPos = [&](double i) { return (horizontal ? plot.top() : plot.left()) + slot * (i + 0.5 - catFirst); };
    const QRectF plotF = QRectF(plot).adjusted(-1, -1, 1, 1);
    auto valPos = [&](double v) {
        double f = (v - vMin) / (vMax - vMin);
        return horizontal ? plot.left() + f * plot.width() : plot.bottom() - f * plot.height();
    };
    // point from a position on the category axis and one on the value axis
    auto pt = [&](double c, double v) { return horizontal ? QPointF(v, c) : QPointF(c, v); };

    // grid and value ticks
    for (double t : ticks) {
        double v = valPos(t);
        painter.setPen(gridColor);
        if (horizontal)
            painter.drawLine(QPointF(v, plot.top()), QPointF(v, plot.bottom()));
        else
            painter.drawLine(QPointF(plot.left(), v), QPointF(plot.right(), v));
        painter.setPen(textColor);
        if (horizontal)
            painter.drawText(QRectF(v - tickWidth / 2.0 - Margin, plot.bottom() + 4, tickWidth + 2 * Margin, fm.height()),
                             Qt::AlignHCenter | Qt::AlignTop, tickText(t, step));
        else
            painter.drawText(QRectF(area.left(), v - fm.height() / 2.0, tickWidth, fm.height()),
                             Qt::AlignRight | Qt::AlignVCenter, tickText(t, step));
    }

    // category labels: thin out to avoid overlaps
    const double labelExtent = horizontal ? fm.height() * 1.2 : labelWidth + Margin;
    const int every = qMax(1, int(std::ceil(labelExtent / slot)));
    painter.setPen(textColor);
    for (int i = 0; i < nCat; i += every) {
        double c = catPos(i);
        if (c < (horizontal ? plotF.top() : plotF.left()) || c > (horizontal ? plotF.bottom() : plotF.right()))
            continue;   // zoomed out of view
        const QRectF labelRect = horizontal ? QRectF(area.left(), c - fm.height() / 2.0, labelWidth, fm.height())
                                            : QRectF(c - labelExtent / 2.0, plot.bottom() + 4, labelExtent, fm.height());
        QString label = elideLabel(fm, mData.categories.at(i), labelWidth, labelRect);
        if (horizontal) {
            painter.drawLine(QPointF(plot.left() - 3, c), QPointF(plot.left(), c));
            painter.drawText(labelRect, Qt::AlignRight | Qt::AlignVCenter, label);
        } else {
            painter.drawLine(QPointF(c, plot.bottom()), QPointF(c, plot.bottom() + 3));
            painter.drawText(labelRect, Qt::AlignHCenter | Qt::AlignTop, label);
        }
    }

    painter.save();
    // when zoomed, the data must not cover the axis labels
    painter.setClipRect(isZoomed() ? plot : plot.adjusted(-HitRadius, -HitRadius, HitRadius, HitRadius));
    const double baseline = valPos(qBound(vMin, 0.0, vMax));
    if (bars) {
        QList<int> shownSeries;
        for (int s = 0; s < nSer; ++s)
            if (!isHidden(mData.series.at(s)))
                shownSeries << s;
        const double group = slot * 0.8;
        const double barWidth = stacked ? group : group / qMax(1, int(shownSeries.size()));
        QList<double> posTop(nCat, 0.0), negTop(nCat, 0.0);
        for (int k = 0; k < shownSeries.size() && !canceled(); ++k) {
            const int s = shownSeries.at(k);
            QColor barColor = colorFor(s, mData.series.at(s));
            if (isDimmed(mData.series.at(s)))
                barColor.setAlphaF(0.2f);
            painter.setPen(Qt::NoPen);
            painter.setBrush(barColor);
            for (int c = 0; c < nCat; ++c) {
                double v = mData.values[s][c];
                if (std::isnan(v))
                    continue;
                double from = 0.0, to = v;
                if (stacked) {
                    double &top = v >= 0 ? posTop[c] : negTop[c];
                    from = top;
                    to = top + v;
                    top = to;
                }
                double start = catPos(c) - group / 2 + (stacked ? 0.0 : k * barWidth);
                QRectF bar = QRectF(pt(start, valPos(from)), pt(start + qMax(1.0, barWidth), valPos(to))).normalized();
                painter.drawRect(bar);
                QPainterPath path;
                if (!bar.intersects(plotF))
                    continue;
                path.addRect(bar.intersected(plotF).adjusted(-1, -1, 1, 1));
                mHitRegions << HitRegion{path, s, c};
            }
        }
    } else {
        const bool markers = slot >= 6;
        const bool dense = slot < 4;    // more than one point per 4 pixels
        auto curvePath = [&](const QPolygonF &r) {
            if (mCurve == Curve::Spline)
                return splinePath(r);
            if (mCurve == Curve::MonotoneSpline)
                return monotonePath(r, horizontal);
            QPainterPath path;
            path.addPolygon(r);
            return path;
        };
        // contiguous runs of values per series; missing values break lines and areas
        QList<QList<QPolygonF>> runs(nSer);
        for (int s = 0; s < nSer && !canceled(); ++s) {
            if (isHidden(mData.series.at(s)))
                continue;
            QPolygonF run;
            for (int c = 0; c < nCat; ++c) {
                double v = mData.values[s][c];
                if (std::isnan(v)) {
                    if (!run.isEmpty())
                        runs[s] << run;
                    run.clear();
                    continue;
                }
                QPointF p = pt(catPos(c), valPos(v));
                run << p;
                if (plotF.contains(p))
                    mHitPoints << HitPoint{p, s, c};
            }
            if (!run.isEmpty())
                runs[s] << run;
        }
        // all areas first, so no fill covers the line of another series
        if (mStyle == Style::Area) {
            painter.setPen(Qt::NoPen);
            // antialiasing a jagged area is very slow; the line on top covers the edges
            painter.setRenderHint(QPainter::Antialiasing, !dense);
            for (int s = 0; s < nSer; ++s) {
                QColor fill = colorFor(s, mData.series.at(s));
                fill.setAlphaF(isDimmed(mData.series.at(s)) ? 0.05f : isHighlighted(mData.series.at(s)) ? 0.3f : 0.18f);
                painter.setBrush(fill);
                for (const QPolygonF &r : std::as_const(runs[s])) {
                    QPainterPath area = curvePath(r);
                    const QPointF last = r.last(), first = r.first();
                    area.lineTo(pt(horizontal ? last.y() : last.x(), baseline));
                    area.lineTo(pt(horizontal ? first.y() : first.x(), baseline));
                    area.closeSubpath();
                    painter.drawPath(area);
                }
            }
        }
        painter.setRenderHint(QPainter::Antialiasing);
        // dimmed series first, so the highlighted ones are on top
        QList<int> order;
        for (int s = 0; s < nSer; ++s)
            if (isDimmed(mData.series.at(s)))
                order << s;
        for (int s = 0; s < nSer; ++s)
            if (!isDimmed(mData.series.at(s)))
                order << s;
        for (int s : std::as_const(order)) {
            if (canceled())
                break;
            QColor color = colorFor(s, mData.series.at(s));
            const bool dimmed = isDimmed(mData.series.at(s));
            if (dimmed)
                color.setAlphaF(0.25f);
            const qreal width = isHighlighted(mData.series.at(s)) ? 3.5 : 2.0;
            for (const QPolygonF &r : std::as_const(runs[s])) {
                painter.setPen(QPen(color, width));
                painter.setBrush(Qt::NoBrush);
                const QPainterPath curve = curvePath(r);
                if (dense) {
                    // a wide pen on a path with many points is very slow (the outline crosses itself very often),
                    // the single segments are fast; flat caps, because round ones are slow, too
                    QPen pen = painter.pen();
                    pen.setCapStyle(Qt::FlatCap);
                    painter.setPen(pen);
                    QList<QLineF> lines;
                    const QList<QPolygonF> polygons = curve.toSubpathPolygons();
                    for (const QPolygonF &polygon : polygons) {
                        for (int i = 1; i < polygon.size(); ++i)
                            lines << QLineF(polygon.at(i - 1), polygon.at(i));
                    }
                    painter.drawLines(lines);
                } else {
                    painter.drawPath(curve);
                }
                // the line itself can be clicked to highlight it, not only its points: its visible segments
                if (r.size() > 1) {
                    const QList<QPolygonF> polygons = curve.toSubpathPolygons();
                    for (const QPolygonF &polygon : polygons) {
                        for (int i = 1; i < polygon.size(); ++i) {
                            if ((i & 1023) == 0 && canceled())
                                break;
                            const QPointF &a = polygon.at(i - 1);
                            const QPointF &b = polygon.at(i);
                            if (qMax(a.x(), b.x()) < plotF.left() || qMin(a.x(), b.x()) > plotF.right()
                                    || qMax(a.y(), b.y()) < plotF.top() || qMin(a.y(), b.y()) > plotF.bottom())
                                continue;
                            mHitLines << HitLine{QLineF(a, b), s};
                        }
                    }
                }
                if (markers) {
                    painter.setPen(Qt::NoPen);
                    painter.setBrush(color);
                    for (const QPointF &p : r)
                        painter.drawEllipse(p, 2.5, 2.5);
                } else if (r.size() == 1) {
                    // a point without neighbors has no line: without its marker it would not be seen
                    painter.setPen(Qt::NoPen);
                    painter.setBrush(color);
                    painter.drawEllipse(r.first(), 2.5, 2.5);
                }
            }
        }
    }
    painter.restore();

    // value axis and the zero line
    painter.setPen(textColor);
    if (horizontal) {
        painter.drawLine(QPointF(baseline, plot.top()), QPointF(baseline, plot.bottom()));
        painter.drawLine(plot.bottomLeft(), plot.bottomRight());
    } else {
        painter.drawLine(QPointF(plot.left(), baseline), QPointF(plot.right(), baseline));
        painter.drawLine(plot.bottomLeft(), plot.topLeft());
    }

    if (legend > 0)
        paintLegend(painter, QRect(plot.right() + (horizontal ? tickWidth / 2 : 0) + Margin, area.top(), legend, area.height()),
                    mData.series);
}

void ChartPainter::paintPie(QPainter &painter, const QRect &area, QStringList &notes)
{
    QFontMetrics fm(painter.font());
    const QColor textColor = mPalette.color(QPalette::Text);
    const int nSer = int(mData.series.size());
    const int nCat = int(mData.categories.size());
    const int nPies = qMin(nSer, MaxPies);
    const int legend = legendWidth(fm, mData.categories, area.width() / 3);
    QRect pies = area.adjusted(0, 0, -legend, 0);
    if (pies.width() < 40 || pies.height() < 40)
        return;

    // grid of pies with a roughly square cell shape
    int cols = qBound(1, int(std::round(std::sqrt(nPies * double(pies.width()) / pies.height()))), nPies);
    int rows = (nPies + cols - 1) / cols;
    const double cellW = double(pies.width()) / cols;
    const double cellH = double(pies.height()) / rows;
    const bool titles = nSer > 1;
    const double titleH = titles ? fm.height() + 4 : 0;
    const double radius = qMax(10.0, qMin(cellW, cellH - titleH) / 2 - Margin);

    int negatives = 0;
    for (int s = 0; s < nPies; ++s) {
        const int col = s % cols;
        const int row = s / cols;   // integer division intended: the grid row of this pie
        const QRectF cell(pies.left() + col * cellW, pies.top() + row * cellH, cellW, cellH);
        if (titles) {
            painter.setPen(textColor);
            const QRectF titleRect(cell.left(), cell.top(), cell.width(), titleH);
            painter.drawText(titleRect, Qt::AlignCenter, elideLabel(fm, mData.series.at(s), int(cell.width()), titleRect));
        }
        const QPointF center(cell.center().x(), cell.top() + titleH + (cell.height() - titleH) / 2);
        const QRectF circle(center.x() - radius, center.y() - radius, 2 * radius, 2 * radius);
        double total = 0.0;
        for (int c = 0; c < nCat; ++c) {
            double v = mData.values[s][c];
            if (std::isnan(v) || isHidden(mData.categories.at(c)))
                continue;
            if (v < 0)
                ++negatives;
            else
                total += v;
        }
        if (total <= 0.0) {
            paintMessage(painter, circle.toRect(), "No positive values");
            continue;
        }
        double angle = 90.0;    // start at 12 o'clock, clockwise
        painter.setPen(QPen(mPalette.color(QPalette::Base), 1));
        for (int c = 0; c < nCat; ++c) {
            double v = mData.values[s][c];
            if (std::isnan(v) || v <= 0 || isHidden(mData.categories.at(c)))
                continue;
            double span = v / total * 360.0;
            QPainterPath path(center);
            path.arcTo(circle, angle, -span);
            path.closeSubpath();
            QColor color = colorFor(c, mData.categories.at(c));
            if (isDimmed(mData.categories.at(c)))
                color.setAlphaF(0.25f);
            if (isHighlighted(mData.categories.at(c))) {
                // pull highlighted slices out of the pie
                const double mid = qDegreesToRadians(angle - span / 2);
                path.translate(std::cos(mid) * radius * 0.08, -std::sin(mid) * radius * 0.08);
            }
            painter.setBrush(color);
            painter.drawPath(path);
            mHitRegions << HitRegion{path, s, c};
            angle -= span;
        }
    }
    paintLegend(painter, QRect(pies.right() + Margin, pies.top(), legend, pies.height()), mData.categories);

    if (nSer > nPies)
        notes << QString("Showing pies for the first %1 of %2 series.").arg(nPies).arg(nSer);
    if (negatives > 0)
        notes << QString("%L1 negative values are not part of the pies.").arg(negatives);
}

void ChartPainter::paintNet3D(QPainter &painter, const QRect &area)
{
    const bool spline = mStyle == Style::SplineSurface3D;
    const bool filled = mStyle == Style::FilledNet3D;
    const int nCat = int(mData.categories.size());
    const int nSer = int(mData.series.size());

    // the spline surface works on a refined grid: first along the categories, then along the series
    const int kc = spline ? splineSteps(nCat) : 1;
    const int ks = spline ? splineSteps(nSer) : 1;
    QList<QList<double>> grid;
    if (spline) {
        QList<QList<double>> rows;
        for (const QList<double> &values : std::as_const(mData.values))
            rows << refine(values, kc);
        const int nFc = int(rows.first().size());
        QList<QList<double>> cols;
        for (int fc = 0; fc < nFc; ++fc) {
            QList<double> col;
            for (const QList<double> &row : std::as_const(rows))
                col << row.at(fc);
            cols << refine(col, ks);
        }
        const int nFs = int(cols.first().size());
        grid = QList<QList<double>>(nFs, QList<double>(nFc));
        for (int fc = 0; fc < nFc; ++fc)
            for (int fs = 0; fs < nFs; ++fs)
                grid[fs][fc] = cols[fc][fs];
    } else {
        grid = mData.values;
    }
    const int nFs = int(grid.size());
    const int nFc = int(grid.first().size());

    // splines can overshoot the data, so the range comes from the refined grid
    double min = std::numeric_limits<double>::max(), max = std::numeric_limits<double>::lowest();
    for (const QList<double> &row : std::as_const(grid)) {
        for (double v : row) {
            if (!std::isnan(v)) {
                min = qMin(min, v);
                max = qMax(max, v);
            }
        }
    }
    const QList<double> ticks = niceTicks(min, max, 6);
    const double zMin = ticks.first();
    const double zMax = ticks.last();
    const double step = ticks.size() > 1 ? ticks.at(1) - ticks.at(0) : 1.0;
    QFontMetrics fm(painter.font());
    const QColor textColor = mPalette.color(QPalette::Text);
    QColor gridColor = textColor;
    gridColor.setAlphaF(0.25f);

    // normalized model coordinates: x = category, y = series, z = value
    auto modelPoint = [&](double cat, double ser, double value) {
        double x = nCat > 1 ? cat / (nCat - 1) - 0.5 : 0.0;
        double y = nSer > 1 ? ser / (nSer - 1) - 0.5 : 0.0;
        double z = (value - zMin) / (zMax - zMin) - 0.5;
        return Point3D{x, y, z * 0.8};
    };
    const double yaw = qDegreesToRadians(mYaw);
    const double pitch = qDegreesToRadians(mPitch);
    const double scale = qMin(area.width(), area.height()) * 0.68 * mZoom;
    const QPointF center = QRectF(area).center();
    // the axis scales stretch everything in model space: net, floor, walls and labels alike
    auto project = [&](const Point3D &p) {
        const double px = p.x * mScaleX, py = p.y * mScaleY, pz = p.z * mScaleZ;
        double x1 = px * std::cos(yaw) - py * std::sin(yaw);
        double y1 = px * std::sin(yaw) + py * std::cos(yaw);
        double up = pz * std::cos(pitch) + y1 * std::sin(pitch);
        return QPointF(center.x() + scale * x1, center.y() - scale * up);
    };
    // larger is farther away from the viewer
    auto depth = [&](const Point3D &p) {
        const double px = p.x * mScaleX, py = p.y * mScaleY, pz = p.z * mScaleZ;
        double y1 = px * std::sin(yaw) + py * std::cos(yaw);
        return y1 * std::cos(pitch) - pz * std::sin(pitch);
    };
    auto rawPoint = [&](double x, double y, double z) { return project(Point3D{x, y, z}); };

    // floor and back walls
    const double zb = -0.4, zt = 0.4;
    painter.setPen(gridColor);
    painter.setBrush(Qt::NoBrush);
    QPolygonF floor;
    floor << rawPoint(-0.5, -0.5, zb) << rawPoint(0.5, -0.5, zb) << rawPoint(0.5, 0.5, zb) << rawPoint(-0.5, 0.5, zb);
    painter.drawPolygon(floor);
    painter.drawLine(rawPoint(-0.5, 0.5, zb), rawPoint(-0.5, 0.5, zt));
    for (double t : ticks) {
        double z = (t - zMin) / (zMax - zMin) * 0.8 - 0.4;
        painter.setPen(gridColor);
        painter.drawLine(rawPoint(-0.5, 0.5, z), rawPoint(0.5, 0.5, z));
        painter.drawLine(rawPoint(-0.5, 0.5, z), rawPoint(-0.5, -0.5, z));
        QPointF p = rawPoint(-0.5, 0.5, z);
        QString text = tickText(t, step);
        painter.setPen(textColor);
        painter.drawText(QRectF(p.x() - fm.horizontalAdvance(text) - 6, p.y() - fm.height() / 2.0,
                                fm.horizontalAdvance(text) + 2, fm.height()),
                         Qt::AlignRight | Qt::AlignVCenter, text);
    }

    // axis labels along the front floor edges, thinned out
    auto drawEdgeLabels = [&](const QStringList &labels, bool alongX) {
        const int n = int(labels.size());
        if (n == 0)
            return;
        QPointF a = alongX ? rawPoint(-0.5, -0.5, zb) : rawPoint(0.5, -0.5, zb);
        QPointF b = alongX ? rawPoint(0.5, -0.5, zb) : rawPoint(0.5, 0.5, zb);
        double edgeLen = std::hypot(b.x() - a.x(), b.y() - a.y());
        int every = qMax(1, int(std::ceil(n * (fm.height() * 1.5) / qMax(1.0, edgeLen))));
        painter.setPen(textColor);
        for (int i = 0; i < n; i += every) {
            Point3D mp = alongX ? modelPoint(i, 0, zMin) : modelPoint(nCat - 1, i, zMin);
            // place the labels outside of the floor, away from its center, so both axes don't collide at the corner
            QPointF edge = alongX ? rawPoint(mp.x, -0.5, zb) : rawPoint(0.5, mp.y, zb);
            QPointF out = alongX ? rawPoint(mp.x, -0.6, zb) : rawPoint(0.6, mp.y, zb);
            QString text = fm.elidedText(labels.at(i), Qt::ElideRight, 120);
            int w = fm.horizontalAdvance(text);
            QPointF dir = out - edge;
            double x = dir.x() >= 0 ? out.x() : out.x() - w;
            double y = out.y() + (dir.y() >= 0 ? fm.ascent() : 0.0);
            elideLabel(fm, labels.at(i), 120, QRectF(x, y - fm.ascent(), w, fm.height()));
            painter.drawText(QPointF(x, y), text);
        }
    };
    drawEdgeLabels(mData.categories, true);
    drawEdgeLabels(mData.series, false);

    // project the (refined) grid; grid position (fs, fc) is at series fs/ks and category fc/kc
    QList<QList<Point3D>> model(nFs, QList<Point3D>(nFc));
    QList<QList<QPointF>> projected(nFs, QList<QPointF>(nFc));
    for (int fs = 0; fs < nFs; ++fs) {
        for (int fc = 0; fc < nFc; ++fc) {
            double v = grid[fs][fc];
            if (std::isnan(v))
                continue;
            model[fs][fc] = modelPoint(double(fc) / kc, double(fs) / ks, v);
            projected[fs][fc] = project(model[fs][fc]);
        }
    }
    // tooltips for the data points only; the spline passes through them
    for (int s = 0; s < nSer; ++s) {
        for (int c = 0; c < nCat; ++c) {
            if (!std::isnan(mData.values[s][c]))
                mHitPoints << HitPoint{projected[s * ks][c * kc], s, c};
        }
    }
    // the net lines through the data points, for clicks on lines
    for (int s = 0; s < nSer && !canceled(); ++s) {
        const int fs = s * ks;
        for (int fc = 0; fc + 1 < nFc; ++fc) {
            if (!std::isnan(grid[fs][fc]) && !std::isnan(grid[fs][fc + 1]))
                mHitSegments << HitSegment{projected[fs][fc], projected[fs][fc + 1], s, -1};
        }
    }
    for (int c = 0; c < nCat && !canceled(); ++c) {
        const int fc = c * kc;
        for (int fs = 0; fs + 1 < nFs; ++fs) {
            if (!std::isnan(grid[fs][fc]) && !std::isnan(grid[fs + 1][fc]))
                mHitSegments << HitSegment{projected[fs][fc], projected[fs + 1][fc], -1, c};
        }
    }
    auto heightT = [&](double v) { return (v - zMin) / (zMax - zMin); };
    auto cellComplete = [&](int fs, int fc) {
        return !std::isnan(grid[fs][fc]) && !std::isnan(grid[fs][fc + 1])
                && !std::isnan(grid[fs + 1][fc]) && !std::isnan(grid[fs + 1][fc + 1]);
    };
    const bool hasArea = nFs > 1 && nFc > 1;

    if ((filled || spline) && hasArea) {
        // cells painted back to front
        struct Cell { double depth; int fs; int fc; };
        QList<Cell> cells;
        cells.reserve((nFs - 1) * (nFc - 1));
        for (int fs = 0; fs + 1 < nFs; ++fs) {
            for (int fc = 0; fc + 1 < nFc; ++fc) {
                if (!cellComplete(fs, fc))
                    continue;
                double d = (depth(model[fs][fc]) + depth(model[fs][fc + 1])
                            + depth(model[fs + 1][fc]) + depth(model[fs + 1][fc + 1])) / 4;
                cells << Cell{d, fs, fc};
            }
        }
        std::sort(cells.begin(), cells.end(), [](const Cell &a, const Cell &b) { return a.depth > b.depth; });

        for (const Cell &cell : std::as_const(cells)) {
            if (canceled())
                break;
            const int fs = cell.fs, fc = cell.fc;
            const double avg = (grid[fs][fc] + grid[fs][fc + 1] + grid[fs + 1][fc] + grid[fs + 1][fc + 1]) / 4;
            QColor color = heightColor(heightT(avg));
            const QPointF &a = projected[fs][fc], &b = projected[fs][fc + 1];
            const QPointF &c = projected[fs + 1][fc + 1], &d = projected[fs + 1][fc];
            QPolygonF quad;
            quad << a << b << c << d;
            if (spline) {
                // opaque, shaded surface: brightness from the angle between cell normal and a fixed light
                const Point3D &pa = model[fs][fc], &pb = model[fs][fc + 1], &pd = model[fs + 1][fc];
                const double ux = (pb.x - pa.x) * mScaleX, uy = (pb.y - pa.y) * mScaleY, uz = (pb.z - pa.z) * mScaleZ;
                const double vx = (pd.x - pa.x) * mScaleX, vy = (pd.y - pa.y) * mScaleY, vz = (pd.z - pa.z) * mScaleZ;
                double nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
                const double len = std::sqrt(nx * nx + ny * ny + nz * nz);
                double light = 1.0;
                if (len > 0) {
                    const double lx = -0.4, ly = -0.5, lz = 0.77;   // normalized
                    light = 0.55 + 0.45 * qAbs((nx * lx + ny * ly + nz * lz) / len);
                }
                color = QColor::fromHsvF(color.hsvHueF(), color.hsvSaturationF(), float(double(color.valueF()) * light));
                // the pen closes the hairline gaps antialiasing leaves between neighbor cells
                painter.setPen(QPen(color, 1));
                painter.setBrush(color);
                painter.drawPolygon(quad);
                // grid lines through the data points, painted with their cell so the surface hides them
                QColor lineColor = color.darker(150);
                painter.setPen(QPen(lineColor, 1));
                if (fs % ks == 0) painter.drawLine(a, b);
                if ((fs + 1) % ks == 0) painter.drawLine(d, c);
                if (fc % kc == 0) painter.drawLine(a, d);
                if ((fc + 1) % kc == 0) painter.drawLine(b, c);
            } else {
                color.setAlphaF(NetFillAlpha);
                painter.setPen(Qt::NoPen);
                painter.setBrush(color);
                painter.drawPolygon(quad);
            }
        }
    }

    // net lines colored by height; a spline surface already has its lines, unless it has no area
    if (!spline || !hasArea) {
        auto segment = [&](int s1, int c1, int s2, int c2) {
            double v1 = grid[s1][c1];
            double v2 = grid[s2][c2];
            if (std::isnan(v1) || std::isnan(v2))
                return;
            painter.setPen(QPen(heightColor(heightT((v1 + v2) / 2)), 1.5));
            painter.drawLine(projected[s1][c1], projected[s2][c2]);
        };
        for (int fs = 0; fs < nFs; ++fs) {
            for (int fc = 0; fc < nFc; ++fc) {
                if (canceled())
                    return;
                if (fc + 1 < nFc)
                    segment(fs, fc, fs, fc + 1);
                if (fs + 1 < nFs)
                    segment(fs, fc, fs + 1, fc);
            }
        }
    }
    // whether a net line or a surface cell goes through the data point
    auto connected = [&](int s, int c) {
        const int fs = s * ks, fc = c * kc;
        if (spline && hasArea) {
            for (int cs = fs - 1; cs <= fs; ++cs) {
                for (int cc = fc - 1; cc <= fc; ++cc) {
                    if (cs >= 0 && cc >= 0 && cs + 1 < nFs && cc + 1 < nFc && cellComplete(cs, cc))
                        return true;
                }
            }
            return false;
        }
        auto valid = [&](int s2, int c2) { return s2 >= 0 && c2 >= 0 && s2 < nFs && c2 < nFc && !std::isnan(grid[s2][c2]); };
        return valid(fs, fc - 1) || valid(fs, fc + 1) || valid(fs - 1, fc) || valid(fs + 1, fc);
    };
    // data points without a line or cell are marked, so sparse data is not shown as empty chart;
    // a single row or column has no area: all its data points are marked
    painter.setPen(Qt::NoPen);
    for (const HitPoint &hp : std::as_const(mHitPoints)) {
        if (canceled())
            return;
        if (hasArea && connected(hp.series, hp.category))
            continue;
        painter.setBrush(heightColor(heightT(mData.values[hp.series][hp.category])));
        painter.drawEllipse(hp.pos, 3, 3);
    }

    paintHighlights3D(painter, projected, grid, ks, kc);
    paintColorBar(painter, area, zMin, zMax, step);
}

void ChartPainter::paintHighlights3D(QPainter &painter, const QList<QList<QPointF>> &projected,
                                    const QList<QList<double>> &grid, int ks, int kc)
{
    if (!mHighlightActive)
        return;
    const QColor color = mPalette.color(QPalette::Highlight);
    const QPen pen(color, 3.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    // one line of the (refined) grid, broken at missing values
    auto drawLine = [&](bool alongCategories, int index) {
        QPolygonF run;
        auto flush = [&]() {
            if (run.size() > 1) {
                painter.setPen(pen);
                painter.setBrush(Qt::NoBrush);
                painter.drawPolyline(run);
            }
            run.clear();
        };
        const int n = alongCategories ? int(grid.at(index).size()) : int(grid.size());
        for (int i = 0; i < n; ++i) {
            const int fs = alongCategories ? index : i;
            const int fc = alongCategories ? i : index;
            if (std::isnan(grid[fs][fc]))
                flush();
            else
                run << projected[fs][fc];
        }
        flush();
    };
    QList<bool> seriesOn(mData.series.size()), categoryOn(mData.categories.size());
    for (int s = 0; s < mData.series.size(); ++s) {
        seriesOn[s] = mHighlighted.contains(mData.series.at(s));
        if (seriesOn[s] && !canceled())
            drawLine(true, s * ks);
    }
    for (int c = 0; c < mData.categories.size(); ++c) {
        categoryOn[c] = mHighlightedCategories.contains(mData.categories.at(c));
        if (categoryOn[c] && !canceled())
            drawLine(false, c * kc);
    }
    painter.setPen(Qt::NoPen);
    painter.setBrush(color);
    for (const HitPoint &hp : std::as_const(mHitPoints)) {
        if (canceled())
            return;
        if (seriesOn[hp.series] || categoryOn[hp.category])
            painter.drawEllipse(hp.pos, 3.5, 3.5);
    }
}

bool ChartWidget::segmentAt(const QPointF &pos, int &series, int &category) const
{
    series = -1;
    category = -1;
    double best = 4.0 * 4.0;
    for (const HitSegment &seg : std::as_const(mHitSegments)) {
        const QPointF ab = seg.b - seg.a;
        const double len2 = ab.x() * ab.x() + ab.y() * ab.y();
        double t = len2 > 0 ? QPointF::dotProduct(pos - seg.a, ab) / len2 : 0.0;
        t = qBound(0.0, t, 1.0);
        const QPointF d = seg.a + t * ab - pos;
        const double dist = d.x() * d.x() + d.y() * d.y();
        if (dist <= best) {
            best = dist;
            series = seg.series;
            category = seg.category;
        }
    }
    return series >= 0 || category >= 0;
}

void ChartWidget::handleClick3D(const QPointF &pos)
{
    int series, category;
    if (hitAt(pos, series, category)) {
        // a node: both of its lines, toggled together
        const QString &s = mData.series.at(series);
        const QString &c = mData.categories.at(category);
        if (mHighlighted.contains(s) && mHighlightedCategories.contains(c)) {
            mHighlighted.remove(s);
            mHighlightedCategories.remove(c);
        } else {
            mHighlighted.insert(s);
            mHighlightedCategories.insert(c);
        }
    } else if (segmentAt(pos, series, category)) {
        if (series >= 0) {
            const QString &s = mData.series.at(series);
            if (!mHighlighted.remove(s))
                mHighlighted.insert(s);
        } else {
            const QString &c = mData.categories.at(category);
            if (!mHighlightedCategories.remove(c))
                mHighlightedCategories.insert(c);
        }
    } else {
        clearHighlight();
        return;
    }
    rerender();
}

void ChartWidget::clearHighlight()
{
    if (mHighlighted.isEmpty() && mHighlightedCategories.isEmpty())
        return;
    mHighlighted.clear();
    mHighlightedCategories.clear();
    rerender();
}

void ChartWidget::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        const QPoint pos = event->position().toPoint();
        if (mLegendUp.contains(pos) || mLegendDown.contains(pos)) {
            scrollLegend(mLegendUp.contains(pos) ? -mLegendPage : mLegendPage);
            return;
        }
        int entry = legendEntryAt(pos);
        if (entry >= 0) {
            if (event->modifiers() & Qt::ControlModifier)
                showOnly(mLegendEntries.at(entry).label);
            else if (mLegendEntries.at(entry).swatch.contains(pos))
                chooseLegendColor(entry);
            else
                toggleHidden(mLegendEntries.at(entry).label);
            return;
        }
        int side = colorBarSideAt(pos);
        if (side >= 0) {
            chooseHeightColor(side);
            return;
        }
    }
    if (event->button() == Qt::LeftButton) {
        mPressed = true;
        mPressPos = event->position();
    }
    if (is3D() && event->button() == Qt::LeftButton) {
        mDragging = true;
        mDragStart = event->position();
        setCursor(Qt::ClosedHandCursor);
        QToolTip::hideText();
    }
    QWidget::mousePressEvent(event);
}

void ChartWidget::mouseMoveEvent(QMouseEvent *event)
{
    if (mDragging) {
        QPointF delta = event->position() - mDragStart;
        mDragStart = event->position();
        mYaw += delta.x() * 0.5;
        mPitch = qBound(-89.0, mPitch + delta.y() * 0.5, 89.0);
        rerender();
        return;
    }
    const QPointF pos = event->position();
    if (mLegendUp.contains(pos.toPoint()) || mLegendDown.contains(pos.toPoint())) {
        setCursor(Qt::PointingHandCursor);
        QToolTip::showText(event->globalPosition().toPoint(), "Click or use the wheel to scroll the legend", this);
        return;
    }
    if (mLegendUnlisted.contains(pos.toPoint())) {
        setCursor(Qt::ArrowCursor);
        QToolTip::showText(event->globalPosition().toPoint(),
                           QString("The legend lists up to %L1 entries (see Max columns in Settings, GDX Viewer)").arg(mLegendLimit), this);
        return;
    }
    const int entry = legendEntryAt(pos.toPoint());
    const int side = colorBarSideAt(pos.toPoint());
    if (entry >= 0 || side >= 0) {
        setCursor(Qt::PointingHandCursor);
        QString tip;
        if (entry >= 0) {
            const LegendEntry &e = mLegendEntries.at(entry);
            const QString label = e.label.toHtmlEscaped();
            if (e.swatch.contains(pos.toPoint()))
                tip = QString("Click to change the color of <b>%1</b>").arg(label);
            else
                tip = QString(isHidden(e.label) ? "Click to show <b>%1</b>" : "Click to hide <b>%1</b>").arg(label)
                      + "<br>Ctrl+click: show only this one";
        } else {
            tip = QString("Click to change the color of the %1 values").arg(side ? "highest" : "lowest");
        }
        QToolTip::showText(event->globalPosition().toPoint(), tip, this);
        return;
    }
    setCursor(is3D() ? Qt::OpenHandCursor : Qt::ArrowCursor);
    int series = -1, category = -1;
    const int truncated = truncatedLabelAt(pos);
    if (truncated >= 0) {
        QToolTip::showText(event->globalPosition().toPoint(),
                           QString("<b>%1</b>").arg(mTruncatedLabels.at(truncated).text.toHtmlEscaped()), this);
    } else if (hitAt(pos, series, category)) {
        QToolTip::showText(event->globalPosition().toPoint(), pointText(series, category), this);
    } else if (is3D() && segmentAt(pos, series, category)) {
        const QString label = series >= 0 ? mData.series.at(series) : mData.categories.at(category);
        QToolTip::showText(event->globalPosition().toPoint(), QString("<b>%1</b>").arg(label.toHtmlEscaped()), this);
    } else {
        QToolTip::hideText();
    }
}

void ChartWidget::mouseReleaseEvent(QMouseEvent *event)
{
    if (mPressed && event->button() == Qt::LeftButton) {
        mPressed = false;
        // a click, not the end of a 3D rotation
        if ((event->position() - mPressPos).manhattanLength() <= 3)
            handleClick(event->position());
    }
    if (mDragging && event->button() == Qt::LeftButton) {
        mDragging = false;
        setCursor(Qt::OpenHandCursor);
    }
    QWidget::mouseReleaseEvent(event);
}

bool ChartPainter::isZoomed() const
{
    return mValueLo > 0.0 || mValueHi < 1.0 || mCategoryLo > 0.0 || mCategoryHi < 1.0;
}

void ChartWidget::zoom2D(const QPointF &pos, double factor, bool values)
{
    double &lo = values ? mValueLo : mCategoryLo;
    double &hi = values ? mValueHi : mCategoryHi;
    // position of the mouse along the axis, as fraction of the plot: values grow upwards, categories downwards
    double f;
    if (values == mHorizontal)  // the axis runs along x
        f = (pos.x() - mPlot.left()) / qMax(1, mPlot.width());
    else
        f = values ? (mPlot.bottom() - pos.y()) / qMax(1, mPlot.height())
                   : (pos.y() - mPlot.top()) / qMax(1, mPlot.height());
    f = qBound(0.0, f, 1.0);
    // at least one category, and a value range of at least a millionth of the full one
    const double minSpan = values ? 1e-6 : qMin(1.0, 1.0 / qMax(1, int(mData.categories.size())));
    const double fixed = lo + f * (hi - lo);    // stays under the mouse
    const double span = qBound(minSpan, (hi - lo) / factor, 1.0);
    lo = qBound(0.0, fixed - f * span, 1.0 - span);
    hi = lo + span;
    if (span >= 1.0) {
        lo = 0.0;
        hi = 1.0;
    }
    rerender();
}

bool ChartWidget::isOnLegend(const QPoint &pos) const
{
    return mLegendRect.contains(pos) || mLegendUnlisted.contains(pos) || colorBarSideAt(pos) >= 0;
}

void ChartWidget::mouseDoubleClickEvent(QMouseEvent *event)
{
    const QPoint pos = event->position().toPoint();
    if (event->button() == Qt::LeftButton && (mLegendUp.contains(pos) || mLegendDown.contains(pos))) {
        // the second click of a fast double click scrolls, too
        scrollLegend(mLegendUp.contains(pos) ? -mLegendPage : mLegendPage);
        return;
    }
    if (event->button() == Qt::LeftButton && !isOnLegend(pos) && (is3D() || isZoomed()))
        resetView();
    QWidget::mouseDoubleClickEvent(event);
}

void ChartWidget::wheelEvent(QWheelEvent *event)
{
    if (mLegendScrollMax > 0 && mLegendRect.contains(event->position().toPoint())) {
        // three entries per notch of the wheel, a touchpad sends smaller steps
        mLegendWheel += event->angleDelta().y();
        const int lines = mLegendWheel / 40;
        mLegendWheel -= lines * 40;
        scrollLegend(-lines);
        event->accept();
        return;
    }
    // some platforms turn the wheel into a horizontal one while Shift or Alt is held
    const QPoint angle = event->angleDelta();
    const double factor = std::pow(1.0015, angle.y() != 0 ? angle.y() : angle.x());
    const Qt::KeyboardModifiers mods = event->modifiers();
    if (!is3D()) {
        // 2D: Shift zooms the values, Ctrl the categories, at the mouse position
        const bool values = mods & Qt::ShiftModifier;
        if (mStyle == Style::Pie || mPlot.isEmpty() || !(values || (mods & Qt::ControlModifier))) {
            QWidget::wheelEvent(event);
            return;
        }
        zoom2D(event->position(), factor, values);
        event->accept();
        return;
    }
    if (mods & Qt::ShiftModifier)
        mScaleZ = qBound(0.1, mScaleZ * factor, 10.0);
    else if (mods & Qt::ControlModifier)
        mScaleX = qBound(0.1, mScaleX * factor, 10.0);
    else if (mods & Qt::AltModifier)
        mScaleY = qBound(0.1, mScaleY * factor, 10.0);
    else
        mZoom = qBound(0.2, mZoom * factor, 10.0);
    rerender();
    event->accept();
}

void ChartWidget::leaveEvent(QEvent *event)
{
    QToolTip::hideText();
    QWidget::leaveEvent(event);
}

QList<double> ChartPainter::niceTicks(double min, double max, int maxTicks)
{
    // an (almost) constant range: the ticks would collapse, it is treated as constant
    if (!(max - min > qMax(qAbs(min), qAbs(max)) * 1e-12)) {
        const double mid = (min + max) / 2;
        double delta = mid == 0.0 ? 1.0 : qAbs(mid) * 0.1;
        min = mid - delta;
        max = mid + delta;
    }
    auto niceNum = [](double range, bool round) {
        double exponent = std::floor(std::log10(range));
        double fraction = range / std::pow(10.0, exponent);
        double nice;
        if (round)
            nice = fraction < 1.5 ? 1 : fraction < 3 ? 2 : fraction < 7 ? 5 : 10;
        else
            nice = fraction <= 1 ? 1 : fraction <= 2 ? 2 : fraction <= 5 ? 5 : 10;
        return nice * std::pow(10.0, exponent);
    };
    double range = niceNum(max - min, false);
    double step = niceNum(range / qMax(1, maxTicks - 1), true);
    // ticks are integer multiples of the step: no accumulated rounding errors, and zero is exactly 0
    const qint64 first = qint64(std::floor(min / step));
    const qint64 last = qMax(first + 1, qint64(std::ceil(max / step)));
    QList<double> ticks;
    for (qint64 i = first; i <= last; ++i)
        ticks << double(i) * step;
    return ticks;
}

QString ChartPainter::tickText(double value, double step)
{
    if (qAbs(value) >= 1e7 || (value != 0.0 && qAbs(value) < 1e-4)) {
        // enough digits to tell neighboring ticks apart
        const int digits = int(std::floor(std::log10(qAbs(value)))) - int(std::floor(std::log10(step))) + 1;
        return QString::number(value, 'g', qBound(4, digits, 15));
    }
    int decimals = qMax(0, int(-std::floor(std::log10(step))));
    return QString::number(value, 'f', decimals);
}

QColor ChartPainter::seriesColor(int index)
{
    static const QList<QColor> colors {
        QColor(0x4e79a7), QColor(0xf28e2b), QColor(0xe15759), QColor(0x76b7b2), QColor(0x59a14f),
        QColor(0xedc948), QColor(0xb07aa1), QColor(0xff9da7), QColor(0x9c755f), QColor(0xbab0ac)
    };
    QColor color = colors.at(index % colors.size());
    int cycle = index / int(colors.size());
    return cycle ? color.darker(100 + 25 * cycle) : color;
}

QColor ChartPainter::heightColor(double t) const
{
    // interpolate in HSV, so the default blue to red passes through green and yellow
    t = qBound(0.0, t, 1.0);
    float h1 = mLowColor.hsvHueF(), h2 = mHighColor.hsvHueF();
    if (h1 < 0) h1 = h2 < 0 ? 0.f : h2;     // achromatic colors have no hue
    if (h2 < 0) h2 = h1;
    const float ft = float(t);
    auto mix = [ft](float a, float b) { return a + (b - a) * ft; };
    return QColor::fromHsvF(mix(h1, h2), mix(mLowColor.hsvSaturationF(), mHighColor.hsvSaturationF()),
                            mix(mLowColor.valueF(), mHighColor.valueF()));
}

QColor ChartPainter::colorFor(int index, const QString &label) const
{
    return mCustomColors.value(label, seriesColor(index));
}

const QStringList ChartPainter::legendLabels() const
{
    return mStyle == Style::Pie ? mData.categories : mData.series;
}

bool ChartWidget::hitAt(const QPointF &pos, int &series, int &category) const
{
    series = -1;
    category = -1;
    double bestDist = HitRadius * HitRadius;
    for (const HitPoint &hp : std::as_const(mHitPoints)) {
        QPointF d = hp.pos - pos;
        double dist = d.x() * d.x() + d.y() * d.y();
        if (dist <= bestDist) {
            bestDist = dist;
            series = hp.series;
            category = hp.category;
        }
    }
    if (series < 0) {
        // topmost region wins: regions are stored in paint order
        for (auto it = mHitRegions.crbegin(); it != mHitRegions.crend(); ++it) {
            if (it->path.contains(pos)) {
                series = it->series;
                category = it->category;
                break;
            }
        }
    }
    if (series < 0 && !mHitLines.isEmpty() && (!isZoomed() || mPlot.contains(pos.toPoint()))) {
        // topmost line wins: lines are stored in paint order
        const double radius2 = HitRadius * HitRadius;
        for (auto it = mHitLines.crbegin(); it != mHitLines.crend(); ++it) {
            const QPointF ab = it->line.p2() - it->line.p1();
            const double len2 = ab.x() * ab.x() + ab.y() * ab.y();
            const double t = len2 > 0 ? qBound(0.0, QPointF::dotProduct(pos - it->line.p1(), ab) / len2, 1.0) : 0.0;
            const QPointF d = it->line.p1() + t * ab - pos;
            if (d.x() * d.x() + d.y() * d.y() <= radius2) {
                series = it->series;
                break;
            }
        }
    }
    return series >= 0;
}

void ChartWidget::handleClick(const QPointF &pos)
{
    if (is3D()) {
        handleClick3D(pos);
        return;
    }
    int series, category;
    if (hitAt(pos, series, category))
        toggleHighlight(mStyle == Style::Pie ? mData.categories.at(category) : mData.series.at(series));
    else
        clearHighlight();   // a click into empty space
}

void ChartWidget::toggleHighlight(const QString &label)
{
    if (!mHighlighted.remove(label))
        mHighlighted.insert(label);
    rerender();
}

void ChartWidget::toggleHidden(const QString &label)
{
    // a hidden entry loses its highlight
    if (!mHidden.remove(label)) {
        mHidden.insert(label);
        mHighlighted.remove(label);
    }
    rerender();
}

void ChartWidget::showOnly(const QString &label)
{
    const QStringList labels = legendLabels();
    bool othersHidden = !mHidden.contains(label);
    for (const QString &other : labels) {
        if (other != label && !mHidden.contains(other)) {
            othersHidden = false;
            break;
        }
    }
    if (othersHidden) {     // repeated: show all again
        for (const QString &other : labels)
            mHidden.remove(other);
    } else {
        for (const QString &other : labels) {
            if (other == label)
                continue;
            mHidden.insert(other);
            mHighlighted.remove(other);
        }
        mHidden.remove(label);
    }
    rerender();
}

bool ChartPainter::isHidden(const QString &label) const
{
    return !is3D() && mHidden.contains(label);
}

bool ChartPainter::isHighlighted(const QString &label) const
{
    return mHighlightActive && mHighlighted.contains(label);
}

bool ChartPainter::isDimmed(const QString &label) const
{
    return mHighlightActive && !mHighlighted.contains(label);
}

int ChartWidget::legendEntryAt(const QPoint &pos) const
{
    for (int i = 0; i < mLegendEntries.size(); ++i) {
        if (mLegendEntries.at(i).rect.contains(pos))
            return i;
    }
    return -1;
}

QString ChartPainter::elideLabel(const QFontMetrics &fm, const QString &text, int width, const QRectF &rect)
{
    // a truncated label shows its full text as tooltip, see mouseMoveEvent. The widths are rounded, elidedText
    // measures exactly: a label that fits the rounded width isn't elided by a fraction of a pixel
    if (fm.horizontalAdvance(text) <= width)
        return text;
    const QString res = fm.elidedText(text, Qt::ElideRight, width);
    if (res != text)
        mTruncatedLabels << TruncatedLabel{rect, text};
    return res;
}

int ChartWidget::truncatedLabelAt(const QPointF &pos) const
{
    for (int i = 0; i < mTruncatedLabels.size(); ++i) {
        if (mTruncatedLabels.at(i).rect.contains(pos))
            return i;
    }
    return -1;
}

int ChartWidget::colorBarSideAt(const QPoint &pos) const
{
    if (!mColorBar.contains(pos))
        return -1;
    return pos.x() >= mColorBar.center().x() ? 1 : 0;
}

void ChartWidget::chooseLegendColor(int entry)
{
    const LegendEntry e = mLegendEntries.at(entry);
    // the file may be released while the dialog is open, which deletes this chart
    const QPointer<ChartWidget> self(this);
    QColor color = QColorDialog::getColor(colorFor(e.index, e.label), this, QString("Color of %1").arg(e.label));
    if (!self || !color.isValid())
        return;
    mCustomColors.insert(e.label, color);
    rerender();
}

void ChartWidget::chooseHeightColor(int side)
{
    const QPointer<ChartWidget> self(this);     // see chooseLegendColor
    QColor color = QColorDialog::getColor(side ? mHighColor : mLowColor, this, side ? "Color of the highest values" : "Color of the lowest values");
    if (!self || !color.isValid())
        return;
    (side ? mHighColor : mLowColor) = color;
    rerender();
}

void ChartPainter::paintColorBar(QPainter &painter, const QRect &area, double zMin, double zMax, double step)
{
    QFontMetrics fm(painter.font());
    const int height = qMax(8, fm.height() - 4);
    mColorBar = QRect(area.left(), area.top() + 2, 120, height);
    QLinearGradient gradient(mColorBar.topLeft(), mColorBar.topRight());
    for (int i = 0; i <= 10; ++i)
        gradient.setColorAt(i / 10.0, heightColor(i / 10.0));
    painter.setPen(mPalette.color(QPalette::Mid));
    painter.setBrush(gradient);
    painter.drawRect(mColorBar);
    painter.setPen(mPalette.color(QPalette::Text));
    const int y = mColorBar.bottom() + 2 + fm.ascent();
    painter.drawText(QPoint(mColorBar.left(), y), tickText(zMin, step));
    QString max = tickText(zMax, step);
    painter.drawText(QPoint(mColorBar.right() - fm.horizontalAdvance(max), y), max);
}

void ChartWidget::contextMenuEvent(QContextMenuEvent *event)
{
    // the file may be released while the menu is open, which deletes this chart and the menu
    const QPointer<ChartWidget> self(this);
    QMenu *menu = new QMenu(this);
    QAction *clear = menu->addAction("Clear Highlight");
    clear->setEnabled(!mHighlighted.isEmpty() || !mHighlightedCategories.isEmpty());
    QAction *showAll = menu->addAction("Show All");
    showAll->setEnabled(!is3D() && !mHidden.isEmpty());
    QAction *resetZoom = menu->addAction("Reset Zoom");
    resetZoom->setEnabled(!is3D() && isZoomed());
    QAction *reset = menu->addAction("Reset Colors");
    reset->setEnabled(!mCustomColors.isEmpty() || mLowColor != DefaultLowColor || mHighColor != DefaultHighColor);
    QAction *chosen = menu->exec(event->globalPos());
    if (!self)
        return;
    menu->deleteLater();
    if (chosen == clear) {
        clearHighlight();
    } else if (chosen == resetZoom) {
        resetView();
    } else if (chosen == showAll) {
        mHidden.clear();
        rerender();
    } else if (chosen == reset) {
        mCustomColors.clear();
        mLowColor = DefaultLowColor;
        mHighColor = DefaultHighColor;
        rerender();
    }
}

const QList<ChartWidget::Style> &ChartWidget::styles()
{
    static const QList<Style> all { Style::Line, Style::Area, Style::Bar, Style::StackedBar, Style::Pie,
                                    Style::Net3D, Style::FilledNet3D, Style::SplineSurface3D };
    return all;
}

QString ChartWidget::styleName(Style style)
{
    switch (style) {
    case Style::Line: return "Line Chart";
    case Style::Area: return "Area Chart";
    case Style::Bar: return "Bar Chart";
    case Style::StackedBar: return "Stacked Bar Chart";
    case Style::Pie: return "Pie Chart";
    case Style::Net3D: return "3D Net";
    case Style::FilledNet3D: return "3D Net (filled)";
    case Style::SplineSurface3D: return "3D Spline Surface";
    }
    return QString();
}

QString ChartWidget::styleKey(Style style)
{
    switch (style) {
    case Style::Line: return "line";
    case Style::Area: return "area";
    case Style::Bar: return "bar";
    case Style::StackedBar: return "stackedBar";
    case Style::Pie: return "pie";
    case Style::Net3D: return "net3d";
    case Style::FilledNet3D: return "filledNet3d";
    case Style::SplineSurface3D: return "spline3d";
    }
    return QString();
}

ChartWidget::Style ChartWidget::styleFromKey(const QString &key, Style fallback)
{
    for (Style style : styles()) {
        if (styleKey(style) == key)
            return style;
    }
    return fallback;
}

} // namespace gdxviewer
} // namespace studio
} // namespace gams
