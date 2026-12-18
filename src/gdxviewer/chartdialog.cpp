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
#include "chartdialog.h"
#include "chartwidget.h"
#include "tableviewmodel.h"
#include "gclgms.h"
#include "settings.h"
#include "theme.h"

#include <QApplication>
#include <QGuiApplication>
#include <QBuffer>
#include <QCheckBox>
#include <QCryptographicHash>
#include <QClipboard>
#include <QComboBox>
#include <QHBoxLayout>
#include <QImage>
#include <QLabel>
#include <QMainWindow>
#include <QMimeData>
#include <QPushButton>
#include <QResizeEvent>
#include <QTableView>
#include <QToolButton>
#include <QToolTip>
#include <QScreen>
#include <QStyleOptionButton>
#include <QStyleOptionComboBox>
#include <QStylePainter>
#include <QVBoxLayout>
#include <algorithm>
#include <limits>

namespace gams {
namespace studio {
namespace gdxviewer {

namespace {

// the table cells read for a chart at most, including empty ones, unless more records are allowed by the settings
const qint64 MaxVisitedCells = 1000000;

// all chart dialogs, to count the open ones
QList<ChartDialog*> &charts()
{
    static QList<ChartDialog*> res;
    return res;
}

/// A check box whose text is shortened with "..." when it is narrower than the text.
class ElidingCheckBox : public QCheckBox
{
public:
    ElidingCheckBox(const QString &text, QWidget *parent)
        : QCheckBox(text, parent)
    {
        // Minimum would never get it narrower than its text
        setSizePolicy(QSizePolicy::Preferred, sizePolicy().verticalPolicy());
    }
    QSize minimumSizeHint() const override
    {
        QStyleOptionButton opt;
        initStyleOption(&opt);
        opt.text = shortText();
        return style()->sizeFromContents(QStyle::CT_CheckBox, &opt, opt.fontMetrics.size(0, opt.text), this);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QStylePainter painter(this);
        QStyleOptionButton opt;
        initStyleOption(&opt);
        const QRect textRect = style()->subElementRect(QStyle::SE_CheckBoxContents, &opt, this);
        opt.text = fontMetrics().elidedText(text(), Qt::ElideRight, textRect.width());
        painter.drawControl(QStyle::CE_CheckBox, opt);
    }

private:
    QString shortText() const { return text().left(1) + QChar(0x2026); }
};

/// A push button whose text is shortened with "..." when it is narrower than the text. It asks for the width of its
/// widest text, so changing the text doesn't change its width.
class ElidingButton : public QPushButton
{
public:
    ElidingButton(const QString &text, const QStringList &texts, QWidget *parent)
        : QPushButton(text, parent)
        , mTexts(texts)
    {
        // Minimum would never get it narrower than its text
        setSizePolicy(QSizePolicy::Preferred, sizePolicy().verticalPolicy());
    }
    QSize sizeHint() const override
    {
        QSize res = QPushButton::sizeHint();
        for (const QString &text : mTexts)
            res.setWidth(qMax(res.width(), hintFor(text).width()));
        return res;
    }
    QSize minimumSizeHint() const override
    {
        // without the minimum width of the style for buttons with text
        const QString shortText = text().left(1) + QChar(0x2026);
        return QSize(fontMetrics().horizontalAdvance(shortText) + 2 * fontMetrics().height(), hintFor(shortText).height());
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QStylePainter painter(this);
        QStyleOptionButton opt;
        initStyleOption(&opt);
        // the margins of the style, the minimum width leaves room for them
        opt.text = fontMetrics().elidedText(text(), Qt::ElideRight, width() - fontMetrics().height());
        painter.drawControl(QStyle::CE_PushButton, opt);
    }

private:
    QSize hintFor(const QString &text) const
    {
        QStyleOptionButton opt;
        initStyleOption(&opt);
        opt.text = text;
        return style()->sizeFromContents(QStyle::CT_PushButton, &opt, opt.fontMetrics.size(Qt::TextShowMnemonic, text), this);
    }
    QStringList mTexts;
};

/// A combo box whose text is shortened with "..." when it is narrower than the text.
class ElidingComboBox : public QComboBox
{
public:
    ElidingComboBox(QWidget *parent)
        : QComboBox(parent)
    {
        setMinimumWidth(fontMetrics().horizontalAdvance("Spl" + QString(QChar(0x2026))) + 2 * fontMetrics().height());
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QStylePainter painter(this);
        QStyleOptionComboBox opt;
        initStyleOption(&opt);
        painter.drawComplexControl(QStyle::CC_ComboBox, opt);
        const QRect textRect = style()->subControlRect(QStyle::CC_ComboBox, &opt, QStyle::SC_ComboBoxEditField, this);
        opt.currentText = fontMetrics().elidedText(opt.currentText, Qt::ElideRight, textRect.width() - 4);
        painter.drawControl(QStyle::CE_ComboBoxLabel, opt);
    }
};

/// The row of controls above the chart. The controls get squeezed when it gets narrower, and if they reach their
/// minimum, they are cut off at the right:
/// the controls would make a docked chart so wide that the main window can't fit it next to the editors.
class ControlBar : public QWidget
{
public:
    ControlBar(QLayout *controls, QWidget *parent)
        : QWidget(parent)
        , mRow(new QWidget(this))
    {
        mRow->setLayout(controls);
        mRow->installEventFilter(this);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    }
    QWidget *row() const { return mRow; }
    QSize sizeHint() const override { return mRow->sizeHint(); }
    QSize minimumSizeHint() const override { return QSize(0, mRow->minimumSizeHint().height()); }

protected:
    void resizeEvent(QResizeEvent *event) override
    {
        QWidget::resizeEvent(event);
        placeRow();
    }
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        // the controls changed, e.g. a hidden one is shown
        if (watched == mRow && event->type() == QEvent::LayoutRequest) {
            updateGeometry();
            placeRow();
        }
        return QWidget::eventFilter(watched, event);
    }

private:
    void placeRow()
    {
        mRow->setGeometry(0, 0, qMax(width(), mRow->minimumSizeHint().width()), height());
    }
    QWidget *mRow;
};

QString styleToolTip(ChartWidget::Style style)
{
    switch (style) {
    case ChartWidget::Style::Line: return "Row labels on the x axis, one line per column";
    case ChartWidget::Style::Area: return "Like the line chart, with the area below each line filled";
    case ChartWidget::Style::Bar: return "Row labels on the x axis, one bar per column side by side";
    case ChartWidget::Style::StackedBar: return "Row labels on the x axis, the bars of all columns stacked";
    case ChartWidget::Style::Pie: return "One pie per column, one slice per row";
    case ChartWidget::Style::Net3D: return "Row labels on x, column labels on y, values as height of a wire net";
    case ChartWidget::Style::FilledNet3D: return "Like the 3D net, with the meshes filled in the color of their height";
    case ChartWidget::Style::SplineSurface3D: return "A smooth surface through the values, colored by height";
    }
    return QString();
}

} // namespace

ChartTracker::ChartTracker()
{
    connect(this, &ChartTracker::settingsChanged, this, &ChartTracker::changed);
}

ChartTracker *ChartTracker::instance()
{
    static ChartTracker tracker;
    return &tracker;
}

ChartDialog::~ChartDialog()
{
    charts().removeAll(this);
    emit ChartTracker::instance()->changed();
}

bool ChartDialog::isOpen() const
{
    // unchecked when closed (hidden), checked while shown, also as hidden tab
    return !isHidden() || mDistractionFree;
}

void ChartDialog::hideForDistractionFree(bool hide)
{
    // a copy: hiding and showing may change the list
    const QList<ChartDialog*> all = charts();
    if (hide) {
        // first the tabs in front: hiding one brings another to the front
        for (ChartDialog *chart : all)
            chart->mWasCurrentTab = !chart->isHidden() && chart->isCurrentTab();
        for (ChartDialog *chart : all) {
            if (chart->isHidden()) continue;
            chart->mDistractionFree = true;     // before hiding: it stays open
            chart->hide();
        }
    } else {
        for (ChartDialog *chart : all)
            if (chart->mDistractionFree) chart->showRestored(chart->mWasCurrentTab);
    }
}

ChartDialog *ChartDialog::find(const QString &key)
{
    for (ChartDialog *chart : std::as_const(charts()))
        if (chart->mKey == key) return chart;
    return nullptr;
}

int ChartDialog::openCount()
{
    return int(std::count_if(charts().begin(), charts().end(), [](ChartDialog *c) { return c->isOpen(); }));
}

bool ChartDialog::limitReached()
{
    return openCount() >= qMax(1, Settings::settings()->toInt(skGdxChartMaxOpen));
}

ChartDialog::ChartDialog(const QString &key, QTableView *tableView, int symbolDim, QMainWindow *mainWindow)
    : DockWidget(mainWindow)
    , mKey(key)
    , mTableView(tableView)
    , mChart(new ChartWidget(this))
    , mStyle(new ElidingComboBox(this))
    , mSwap(new ElidingCheckBox("Rows <> Columns", this))
    , mHorizontal(new ElidingCheckBox("Horizontal", this))
    , mCurve(new ElidingComboBox(this))
{
    // the owning GdxSymbolView deletes it, closing only hides it; it must not keep Studio alive on its own
    // the object name is required to save the state of the main window. It is the same in the next session, so the
    // main window can restore the exact place. It needs to be unique if a GDX file is opened twice (pinned view).
    QString name = "gdxChart_" + QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha1).toHex();
    if (find(key)) {
        static int counter = 0;
        name += QString("_%1").arg(++counter);
    }
    setObjectName(name);
    setAttribute(Qt::WA_DeleteOnClose, false);
    setAttribute(Qt::WA_QuitOnClose, false);
    // the top area would squeeze the editors, the chart needs some height
    setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea | Qt::BottomDockWidgetArea);
    setFeatures(DockWidgetClosable | DockWidgetMovable | DockWidgetFloatable);
    charts() << this;
    connect(toggleViewAction(), &QAction::toggled, ChartTracker::instance(), &ChartTracker::changed);
    connect(this, &QDockWidget::dockLocationChanged, this, [this](Qt::DockWidgetArea area) {
        if (area != Qt::NoDockWidgetArea) mArea = area;
    });
    connect(ChartTracker::instance(), &ChartTracker::settingsChanged, this, &ChartDialog::scheduleRefresh);

    for (ChartWidget::Style style : ChartWidget::styles()) {
        mStyle->addItem(ChartWidget::styleName(style), int(style));
        mStyle->setItemData(mStyle->count() - 1, styleToolTip(style), Qt::ToolTipRole);
    }
    mStyle->setToolTip("<body style='white-space: nowrap;'>Line, area, bar: row labels on the x axis, one series per column<br>"
                       "Pie: one pie per column, one slice per row<br>"
                       "3D net and spline surface: row labels on x, column labels on y, values as height<br>"
                       "The chosen type is used for the next chart of a symbol with the same dimension group (1-2 or 3+)</body>");
    // the chart type is stored separately for symbols with up to two and with three or more dimensions
    mTypeKey = symbolDim >= 3 ? SettingsKey::skGdxChartTypeHighDim : SettingsKey::skGdxChartTypeLowDim;
    const ChartWidget::Style initial = defaultStyle(symbolDim);
    mStyle->setCurrentIndex(mStyle->findData(int(initial)));
    mChart->setStyle(initial);
    mSwap->setToolTip("Swap rows and columns: use the table columns as categories instead of the rows");
    mHorizontal->setToolTip("Turn line, area and bar charts by 90 degrees: categories down the left side, values along the bottom");
    mHorizontal->setEnabled(ChartWidget::hasOrientation(initial));
    mCurve->addItem("Straight", int(ChartWidget::Curve::Straight));
    mCurve->setItemData(0, "Straight lines between the points", Qt::ToolTipRole);
    mCurve->addItem("Spline", int(ChartWidget::Curve::Spline));
    mCurve->setItemData(1, "Smooth curves, may overshoot between the points", Qt::ToolTipRole);
    mCurve->addItem("Spline exact", int(ChartWidget::Curve::MonotoneSpline));
    mCurve->setItemData(2, "<body style='white-space: nowrap;'>Smooth curves that stay within neighboring points,<br>"
                           "so minima and maxima are exactly at the data points</body>", Qt::ToolTipRole);
    mCurve->setToolTip("<body style='white-space: nowrap;'>How line and area charts connect their points:<br>"
                       "Straight: straight lines<br>"
                       "Spline: smooth curves, may overshoot between the points<br>"
                       "Spline exact: smooth curves that stay within neighboring points,<br>"
                       "so minima and maxima are exactly at the data points</body>");
    mCurve->setEnabled(ChartWidget::hasCurve(initial));

    mCopyButton = new ElidingButton("Copy Image", {"Copying...", "Copied", "Copy failed"}, this);
    mCopyButton->setToolTip("Copy the chart as image to the clipboard");
    mCopyButton->setAutoDefault(false);
    mCopyFeedback.setSingleShot(true);
    mCopyFeedback.setInterval(1500);
    connect(&mCopyFeedback, &QTimer::timeout, this, [this]() { mCopyButton->setText("Copy Image"); });

    auto *controls = new QHBoxLayout;
    controls->addWidget(new QLabel("Style:", this));
    controls->addWidget(mStyle);
    controls->addWidget(mCurve);
    controls->addSpacing(6);
    controls->addWidget(mSwap);
    controls->addWidget(mHorizontal);
    controls->addStretch();
    controls->addWidget(mCopyButton);
    // usage hints live outside the chart, so they don't end up in copied images: shown by the "?" button
    mHintButton = new QToolButton(this);
    mHintButton->setText("?");
    mHintButton->setToolTip("Show how to use the chart");
    mHintButton->setCheckable(true);
    mHintButton->setFocusPolicy(Qt::NoFocus);
    controls->addWidget(mHintButton);
    mHintPopup = new QLabel(this, Qt::ToolTip | Qt::FramelessWindowHint);
    mHintPopup->setPalette(QToolTip::palette());
    mHintPopup->setFont(QToolTip::font());
    mHintPopup->setFrameStyle(QFrame::Box | QFrame::Plain);
    mHintPopup->setMargin(4);
    mHintPopup->setTextFormat(Qt::PlainText);

    auto *content = new QWidget(this);
    setWidget(content);
    auto *layout = new QVBoxLayout(content);
    layout->setContentsMargins(6, 4, 2, 2);
    auto *controlBar = new ControlBar(controls, content);
    // less space above and below the controls than the style's default
    QMargins margins = controls->contentsMargins();
    margins.setTop(4);
    margins.setBottom(4);
    controls->setContentsMargins(margins);
    layout->addWidget(controlBar);
    // the title bar may be out of reach, e.g. behind a panel: the free area of the controls moves the window, too
    addMoveArea(controlBar->row());
    layout->addWidget(mChart, 1);
    updateHint();

    connect(mStyle, &QComboBox::currentIndexChanged, this, [this]() {
        const ChartWidget::Style style = ChartWidget::Style(mStyle->currentData().toInt());
        mChart->setStyle(style);
        updateControls();
        Settings::settings()->setString(mTypeKey, ChartWidget::styleKey(style));
        Settings::settings()->save();   // otherwise e.g. opening the settings dialog reloads the previous type
    });
    connect(mSwap, &QCheckBox::toggled, this, &ChartDialog::scheduleRefresh);
    connect(mHorizontal, &QCheckBox::toggled, mChart, &ChartWidget::setHorizontal);
    connect(mCurve, &QComboBox::currentIndexChanged, this, [this]() {
        mChart->setCurve(ChartWidget::Curve(mCurve->currentData().toInt()));
    });
    connect(mCopyButton, &QPushButton::clicked, this, &ChartDialog::copyImage);
    connect(mChart, &ChartWidget::painted, this, [this]() {
        if (mCopyPending)
            copyImage();
    });
    connect(mHintButton, &QToolButton::toggled, this, &ChartDialog::showHints);


    // coalesce bursts of model signals (e.g. during pivoting) into one refresh
    mRefreshTimer.setSingleShot(true);
    mRefreshTimer.setInterval(50);
    connect(&mRefreshTimer, &QTimer::timeout, this, &ChartDialog::refresh);
    // the data is read when the chart is shown
}

void ChartDialog::rememberPlace()
{
    // the place when floating is remembered by the DockWidget
    if (isVisible() && !isFloating())
        mDockSize = size();
}

void ChartDialog::moveEvent(QMoveEvent *event)
{
    DockWidget::moveEvent(event);
    rememberPlace();
}

void ChartDialog::resizeEvent(QResizeEvent *event)
{
    DockWidget::resizeEvent(event);
    rememberPlace();
}

void ChartDialog::updateControls()
{
    const ChartWidget::Style style = mChart->style();
    mHorizontal->setEnabled(ChartWidget::hasOrientation(style));
    mCurve->setEnabled(ChartWidget::hasCurve(style));
    updateHint();
}

bool ChartDialog::isCurrentTab() const
{
    if (mRaisePending)
        return true;
    const QMainWindow *main = qobject_cast<QMainWindow*>(parentWidget());
    if (main && !isFloating()) {
        const QList<QDockWidget*> tabs = main->tabifiedDockWidgets(const_cast<ChartDialog*>(this));
        for (const QDockWidget *tab : tabs) {
            const ChartDialog *chart = qobject_cast<const ChartDialog*>(tab);
            if (chart && chart->mRaisePending) return false;
        }
    }
    return !visibleRegion().isEmpty();
}

QVariantMap ChartDialog::saveState() const
{
    if (!mRestoring.isEmpty() && isOpen())
        return mRestoring;      // the file is reloaded again before the chart got its place
    QVariantMap map;
    map.insert("open", isOpen());
    map.insert("floating", isFloating());
    map.insert("onTop", isStayOnTop());
    map.insert("current", mDistractionFree ? mWasCurrentTab : isCurrentTab());
    const QMainWindow *main = qobject_cast<QMainWindow*>(parentWidget());
    const Qt::DockWidgetArea area = main && !isFloating() ? main->dockWidgetArea(const_cast<ChartDialog*>(this))
                                                          : Qt::NoDockWidgetArea;
    map.insert("area", int(area == Qt::NoDockWidgetArea ? mArea : area));
    QSize dockSize = mDockSize;
    if (main && isOpen() && !isFloating()) {
        // a background tab hasn't been resized, so it takes the size of the current tab
        const QList<QDockWidget*> tabs = main->tabifiedDockWidgets(const_cast<ChartDialog*>(this));
        for (const QDockWidget *tab : tabs)
            if (!tab->visibleRegion().isEmpty()) dockSize = tab->size();
    }
    if (dockSize.isValid())
        map.insert("dockSize", QVariantList {dockSize.width(), dockSize.height()});
    const QRect floatRect = this->floatRect();
    if (floatRect.isValid())
        map.insert("floatRect", QVariantList {floatRect.x(), floatRect.y(), floatRect.width(), floatRect.height()});
    map.insert("type", ChartWidget::styleKey(mChart->style()));
    map.insert("swap", mSwap->isChecked());
    map.insert("horizontal", mHorizontal->isChecked());
    map.insert("curve", mCurve->currentData().toInt());
    map.insert("view", mChart->saveView());
    return map;
}

bool ChartDialog::isOpen(const QVariantMap &state)
{
    return state.value("open").toBool();
}

void ChartDialog::restoreState(const QVariantMap &state)
{
    mRestoring = state;
    // controls: the chart type must not change the default type in the settings
    {
        QSignalBlocker styleBlocker(mStyle);
        mChart->setStyle(ChartWidget::styleFromKey(state.value("type").toString(), mChart->style()));
        mStyle->setCurrentIndex(mStyle->findData(int(mChart->style())));
    }
    mSwap->setChecked(state.value("swap").toBool());
    mHorizontal->setChecked(state.value("horizontal").toBool());
    mCurve->setCurrentIndex(qMax(0, mCurve->findData(state.value("curve").toInt())));
    mChart->restoreView(state.value("view").toMap());
    updateControls();

    // place
    const Qt::DockWidgetArea area = Qt::DockWidgetArea(state.value("area").toInt());
    if (area == Qt::LeftDockWidgetArea || area == Qt::RightDockWidgetArea || area == Qt::BottomDockWidgetArea)
        mArea = area;
    const QVariantList size = state.value("dockSize").toList();
    if (size.size() == 2)
        mDockSize = QSize(size.at(0).toInt(), size.at(1).toInt());
    const QVariantList rect = state.value("floatRect").toList();
    if (rect.size() == 4)
        setFloatRect(QRect(rect.at(0).toInt(), rect.at(1).toInt(), rect.at(2).toInt(), rect.at(3).toInt()));
    const bool floating = state.value("floating").toBool();
    const QRect floatRect = this->floatRect();

    QMainWindow *main = qobject_cast<QMainWindow*>(parentWidget());
    // the main window knows the place if the chart has been there at the end of the previous session
    if (!main || !main->restoreDockWidget(this) || isFloating() != floating)
        dock(mArea, mDockSize);
    if (floating) {
        setFloating(true);
        // the screen may be gone
        const bool onScreen = floatRect.isValid() && QGuiApplication::screenAt(floatRect.center());
        resize(floatRect.isValid() ? floatRect.size() : QSize(900, 560));
        if (onScreen)
            move(floatRect.topLeft());
        else if (main)
            move(main->geometry().center() - this->rect().center());
        setStayOnTop(state.value("onTop").toBool());
    }
}

void ChartDialog::showRestored(bool current)
{
    // charts are restored in any order, so the new tab may have to go behind the current one
    ChartDialog *front = nullptr;
    QMainWindow *main = qobject_cast<QMainWindow*>(parentWidget());
    if (main && !isFloating() && !current) {
        const QList<QDockWidget*> tabs = main->tabifiedDockWidgets(this);
        for (QDockWidget *tab : tabs) {
            ChartDialog *chart = qobject_cast<ChartDialog*>(tab);
            if (chart && chart->isOpen() && chart->isCurrentTab())
                front = chart;
        }
    }
    setAttribute(Qt::WA_ShowWithoutActivating, true);
    show();
    setAttribute(Qt::WA_ShowWithoutActivating, false);
    if (front)
        front->raiseTab();
    else if (current || isFloating())
        raiseTab();
    // delayed: the size can't be set before the main window has updated its layout
    const QVariantList size = mRestoring.value("dockSize").toList();
    QTimer::singleShot(0, this, [this, size]() {
        mRestoring.clear();
        QMainWindow *main = qobject_cast<QMainWindow*>(parentWidget());
        if (main && isOpen() && !isFloating() && size.size() == 2) {
            main->resizeDocks({this}, {size.at(0).toInt()}, Qt::Horizontal);
            main->resizeDocks({this}, {size.at(1).toInt()}, Qt::Vertical);
        }
    });
}

void ChartDialog::raiseTab()
{
    // delayed: a new tab can't be raised before the main window has updated its layout
    mRaisePending = true;
    QTimer::singleShot(0, this, [this]() {
        mRaisePending = false;
        raise();
    });
}

void ChartDialog::dock(Qt::DockWidgetArea area, const QSize &size)
{
    QMainWindow *main = qobject_cast<QMainWindow*>(parentWidget());
    if (!main)
        return;
    main->addDockWidget(area, this);
    // further charts become tabs of a chart that is already docked to this area
    const QList<ChartDialog*> charts = main->findChildren<ChartDialog*>();
    for (ChartDialog *chart : charts) {
        if (chart != this && chart->isVisible() && !chart->isFloating() && main->dockWidgetArea(chart) == area) {
            main->tabifyDockWidget(chart, this);
            return;
        }
    }
    if (area == Qt::TopDockWidgetArea || area == Qt::BottomDockWidgetArea)
        main->resizeDocks({this}, {size.height() > 0 ? size.height() : qMax(300, main->height() * 2 / 5)}, Qt::Vertical);
    else
        main->resizeDocks({this}, {size.width() > 0 ? size.width() : qMax(400, main->width() * 2 / 5)}, Qt::Horizontal);
}

void ChartDialog::place(bool floating)
{
    QMainWindow *main = qobject_cast<QMainWindow*>(parentWidget());
    if (main && !floating) {
        dock(Qt::RightDockWidgetArea, QSize());
        return;
    }
    // a floating chart is also added, so it can be docked later
    if (main)
        main->addDockWidget(Qt::RightDockWidgetArea, this);
    setFloating(true);
    resize(900, 560);
    if (main)
        move(main->geometry().center() - rect().center());
}

void ChartDialog::updateHint()
{
    // one hint per line
    const ChartWidget::Style style = mChart->style();
    QStringList hints;
    if (style == ChartWidget::Style::Net3D || style == ChartWidget::Style::FilledNet3D
            || style == ChartWidget::Style::SplineSurface3D)
        hints << "Drag to rotate, wheel to zoom"
              << "Shift+wheel: scale the values"
              << "Ctrl+wheel: scale the x axis"
              << "Alt+wheel: scale the y axis"
              << "Double-click: reset the view"
              << "Click a line or node to highlight it, empty space to clear"
              << "Click the color bar to change the colors";
    else
        hints << "Click a line, bar, or slice to highlight it, empty space to clear"
              << "Click a legend name to hide or show it, Ctrl+click to show only this one"
              << "Click a legend color to change it"
              << "Shift+wheel: zoom the values"
              << "Ctrl+wheel: zoom the categories"
              << "Double-click: reset the zoom"
              << "Right-click for more";
    hints << "Hover a truncated label to see its full text";
    mHintPopup->setText(hints.join('\n'));
    if (mHintPopup->isVisible())
        showHints(true);
}

void ChartDialog::showHints(bool show)
{
    // a tooltip that stays until the next click or key press, or until the window is left
    if (!show) {
        mHintPopup->hide();
        qApp->removeEventFilter(this);
        return;
    }
    // the size is only final once the popup is polished: show it first, then place it
    mHintPopup->show();
    mHintPopup->adjustSize();
    QPoint pos = mHintButton->mapToGlobal(QPoint(mHintButton->width() - mHintPopup->width(), mHintButton->height() + 2));
    if (QScreen *screen = mHintButton->screen()) {
        const QRect avail = screen->availableGeometry();
        pos.setX(qBound(avail.left(), pos.x(), avail.right() - mHintPopup->width()));
        pos.setY(qMin(pos.y(), avail.bottom() - mHintPopup->height()));
    }
    mHintPopup->move(pos);
    qApp->installEventFilter(this);
}

bool ChartDialog::eventFilter(QObject *watched, QEvent *event)
{
    // closes the hints, a click on the "?" button toggles them by itself
    switch (event->type()) {
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonDblClick:
    case QEvent::Wheel:
        // the window gets the event before the widget does: only the widget tells whether it is the button
        if (watched->isWidgetType() && watched != mHintButton)
            mHintButton->setChecked(false);
        break;
    case QEvent::KeyPress:
    case QEvent::WindowDeactivate:
        mHintButton->setChecked(false);
        break;
    default:
        break;
    }
    return DockWidget::eventFilter(watched, event);
}

void ChartDialog::hideEvent(QHideEvent *event)
{
    mHintButton->setChecked(false);
    // a copy that waits for the painting is dropped, it must not replace the clipboard later
    if (mCopyPending) {
        mCopyPending = false;
        mCopyButton->setText("Copy Image");
    }
    DockWidget::hideEvent(event);
}

ChartWidget::Style ChartDialog::defaultStyle(int symbolDim)
{
    const SettingsKey key = symbolDim >= 3 ? SettingsKey::skGdxChartTypeHighDim : SettingsKey::skGdxChartTypeLowDim;
    const ChartWidget::Style fallback = symbolDim >= 3 ? ChartWidget::Style::Net3D : ChartWidget::Style::Bar;
    return ChartWidget::styleFromKey(Settings::settings()->toString(key), fallback);
}

QString ChartDialog::styleDescription(ChartWidget::Style style)
{
    return styleToolTip(style);
}

ChartWidget::Style ChartDialog::chartStyle() const
{
    return mChart->style();
}

void ChartDialog::setChartStyle(ChartWidget::Style style)
{
    // the combobox applies the type and stores it for the next chart
    mStyle->setCurrentIndex(mStyle->findData(int(style)));
}

void ChartDialog::setTableViewActive(bool active)
{
    if (mTableViewActive == active)
        return;
    mTableViewActive = active;
    scheduleRefresh();
}

void ChartDialog::scheduleRefresh()
{
    if (isVisible())
        mRefreshTimer.start();
}

void ChartDialog::showEvent(QShowEvent *event)
{
    mDistractionFree = false;   // also when shown in the distraction free mode
    DockWidget::showEvent(event);
    rememberPlace();
    refresh();  // changes while hidden were not tracked
}

void ChartDialog::refresh()
{
    mRefreshTimer.stop();   // a scheduled refresh is done now
    QAbstractItemModel *model = mTableView->model();
    if (model != mModel)
        connectModel(model);
    if (!mTableViewActive) {
        mChart->setMessage("The chart shows the content of the table view.\nSwitch the symbol to table view to see it.");
        return;
    }
    if (!mModel) {
        mChart->setMessage("No table data available.");
        return;
    }
    mChart->setLegendLimit(qMax(1, Settings::settings()->toInt(skGdxChartMaxSeries)));
    mChart->setData(collectData());
}

void ChartDialog::connectModel(QAbstractItemModel *model)
{
    if (mModel)
        disconnect(mModel, nullptr, this, nullptr);
    mModel = model;
    if (!mModel)
        return;
    connect(mModel, &QAbstractItemModel::modelReset, this, &ChartDialog::scheduleRefresh);
    connect(mModel, &QAbstractItemModel::layoutChanged, this, &ChartDialog::scheduleRefresh);
    connect(mModel, &QAbstractItemModel::dataChanged, this, &ChartDialog::scheduleRefresh);
    // not headerDataChanged: the table model emits it to repaint the headers, e.g. whenever the table is scrolled
}

ChartData ChartDialog::collectData() const
{
    ChartData data;
    const QAbstractItemModel *model = mModel;

    // only what is visible in the table: squeezed defaults and hidden attributes are skipped
    QList<int> rows, cols;
    for (int r = 0; r < model->rowCount(); ++r) {
        if (!mTableView->isRowHidden(r))
            rows << r;
    }
    for (int c = 0; c < model->columnCount(); ++c) {
        if (!mTableView->isColumnHidden(c))
            cols << c;
    }
    const bool swap = mSwap->isChecked();
    const QList<int> &catSections = swap ? cols : rows;
    const QList<int> &serSections = swap ? rows : cols;
    const Qt::Orientation catOrient = swap ? Qt::Horizontal : Qt::Vertical;
    const Qt::Orientation serOrient = swap ? Qt::Vertical : Qt::Horizontal;

    // the limits are set in the settings
    const int nCat = qMin(int(catSections.size()), qMax(1, Settings::settings()->toInt(skGdxChartMaxCategories)));
    const int nSer = qMin(int(serSections.size()), qMax(1, Settings::settings()->toInt(skGdxChartMaxSeries)));
    auto label = [model](int section, Qt::Orientation orient) {
        return model->headerData(section, orient, Qt::DisplayRole).toStringList().join(".");
    };
    for (int i = 0; i < nCat; ++i)
        data.categories << label(catSections.at(i), catOrient);
    for (int i = 0; i < nSer; ++i)
        data.series << label(serSections.at(i), serOrient);

    int specialValues = 0;
    bool anyValue = false;
    // reading many records takes long: it stops at the limit of the settings
    const int maxRecords = qMax(1, Settings::settings()->toInt(skGdxChartMaxRecords));
    int records = 0;
    // looking up the empty cells of a sparse table takes time as well
    const qint64 maxCells = qMax(qint64(maxRecords), MaxVisitedCells);
    qint64 cells = 0;
    bool cropped = false;
    const double nan = std::numeric_limits<double>::quiet_NaN();
    for (int s = 0; s < nSer && !cropped; ++s) {
        QList<double> values(nCat, nan);
        QList<QString> texts(nCat);
        for (int c = 0; c < nCat; ++c) {
            if (records >= maxRecords || cells >= maxCells) {
                cropped = true;
                break;
            }
            ++cells;
            int row = swap ? serSections.at(s) : catSections.at(c);
            int col = swap ? catSections.at(c) : serSections.at(s);
            QModelIndex index = model->index(row, col);
            QVariant raw = model->data(index, TableViewModel::RawValueRole);
            if (!raw.isValid())
                continue;
            ++records;
            double v = raw.toDouble();
            if (v == GMS_SV_EPS) {
                v = 0.0;
            } else if (v >= GMS_SV_UNDEF) {     // all other special values, including acronyms
                ++specialValues;
                continue;
            }
            values[c] = v;
            texts[c] = model->data(index, Qt::DisplayRole).toString();
            anyValue = true;
        }
        data.values << values;
        data.texts << texts;
    }
    // series after the last read one are left out
    while (data.series.size() > data.values.size())
        data.series.removeLast();
    if (!anyValue && specialValues == 0)
        data.categories.clear();

    if (catSections.size() > nCat)
        data.notes << QString("Showing the first %L1 of %L2 %3 on the x axis (see Max rows in Settings, GDX Viewer).")
                          .arg(nCat).arg(catSections.size()).arg(swap ? "columns" : "rows");
    if (serSections.size() > nSer)
        data.notes << QString("Showing the first %L1 of %L2 %3 (see Max columns in Settings, GDX Viewer).")
                          .arg(nSer).arg(serSections.size()).arg(swap ? "rows" : "columns");
    if (cropped && records < maxRecords)
        data.notes << QString("Reading stopped after %L1 table cells, most of them empty. The rest is not shown (see Max rows and Max columns in Settings, GDX Viewer).")
                          .arg(cells);
    else if (cropped)
        data.notes << QString("Reading stopped after %L1 records, the rest is not shown (see Max records in Settings, GDX Viewer).")
                          .arg(records);
    if (specialValues > 0)
        data.notes << QString("%L1 special values (INF, -INF, NA, UNDEF, acronyms) are not shown; EPS is shown as 0.").arg(specialValues);
    return data;
}

void ChartDialog::copyImage()
{
    // an opaque image: pixmaps from grab() can carry an alpha channel that some
    // Windows applications paste as black background or not at all
    // the shown image is copied; if a new one is being painted, it is copied when it is ready
    const QImage image = mChart->currentImage();
    if (image.isNull()) {
        mCopyPending = true;
        mCopyButton->setText("Copying...");
        mChart->update();
        return;
    }
    mCopyPending = false;
    mCopyAttempt = 0;
    setClipboardImage(image);
}

QMimeData *ChartDialog::createImageMimeData(const QImage &image)
{
    // PNG as primary format, the plain image data stays as fallback for applications that only accept bitmaps
    QByteArray png;
    QBuffer buffer(&png);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    auto *mimeData = new QMimeData;
    mimeData->setData("image/png", png);
#ifdef Q_OS_WIN
    mimeData->setData("application/x-qt-windows-mime;value=\"PNG\"", png);
#endif
    mimeData->setImageData(image);
    return mimeData;
}

void ChartDialog::setClipboardImage(const QImage &image)
{
    // the clipboard can be locked by another application for a moment (e.g. clipboard managers
    // or remote desktop on Windows), then setting it fails silently: check and retry a few times
    QClipboard *clipboard = QApplication::clipboard();
    clipboard->setMimeData(createImageMimeData(image));
    const bool ok = clipboard->ownsClipboard() || clipboard->image().size() == image.size();
    if (ok || ++mCopyAttempt >= 5) {
        mCopyButton->setText(ok ? "Copied" : "Copy failed");
        mCopyButton->setToolTip(ok ? "Copy the chart as image to the clipboard"
                                   : "The clipboard is used by another application, please try again");
        mCopyFeedback.start();
        return;
    }
    QTimer::singleShot(100, this, [this, image]() { setClipboardImage(image); });
}

} // namespace gdxviewer
} // namespace studio
} // namespace gams
