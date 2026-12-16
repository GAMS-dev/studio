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
#ifdef Q_OS_MACOS
#include "../../platform/macos/macoscocoabridge.h"
#endif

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
#include <QSizeGrip>
#include <QTableView>
#include <QToolButton>
#include <QToolTip>
#include <QScreen>
#include <QVBoxLayout>
#include <algorithm>
#include <limits>

namespace gams {
namespace studio {
namespace gdxviewer {

namespace {

// all chart dialogs, to count the open ones
QList<ChartDialog*> &charts()
{
    static QList<ChartDialog*> res;
    return res;
}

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
    return !isHidden();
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
    : QDockWidget(mainWindow)
    , mKey(key)
    , mTableView(tableView)
    , mChart(new ChartWidget(this))
    , mStyle(new QComboBox(this))
    , mSwap(new QCheckBox("Rows <> Columns", this))
    , mHorizontal(new QCheckBox("Horizontal", this))
    , mCurve(new QComboBox(this))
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
    setAllowedAreas(Qt::AllDockWidgetAreas);    // restricted while dragging, see event()
    setFeatures(DockWidgetClosable | DockWidgetMovable | DockWidgetFloatable);
    setTitleBarWidget(createTitleBar());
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
    const ChartWidget::Style fallback = symbolDim >= 3 ? ChartWidget::Style::Net3D : ChartWidget::Style::Bar;
    const ChartWidget::Style initial = ChartWidget::styleFromKey(Settings::settings()->toString(mTypeKey), fallback);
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

    mCopyButton = new QPushButton("Copy Image", this);
    mCopyButton->setToolTip("Copy the chart as image to the clipboard");
    mCopyButton->setAutoDefault(false);
    mCopyButton->setMinimumWidth(mCopyButton->fontMetrics().horizontalAdvance("Copy failed") + 24);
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
    layout->setContentsMargins(6, 4, 2, 2);   // keeps the size grip in the corner
    layout->addLayout(controls);
    layout->addWidget(mChart, 1);
    // the frame of a floating dock widget is too thin to grab: a size grip in the corner
    mSizeGrip = new QSizeGrip(this);
    mSizeGrip->setVisible(false);
    auto *bottom = new QHBoxLayout;
    bottom->addStretch();
    bottom->addWidget(mSizeGrip, 0, Qt::AlignBottom | Qt::AlignRight);
    layout->addLayout(bottom);
    updateHint();

    connect(mStyle, &QComboBox::currentIndexChanged, this, [this]() {
        const ChartWidget::Style style = ChartWidget::Style(mStyle->currentData().toInt());
        mChart->setStyle(style);
        updateControls();
        Settings::settings()->setString(mTypeKey, ChartWidget::styleKey(style));
    });
    connect(mSwap, &QCheckBox::toggled, this, &ChartDialog::refresh);
    connect(mHorizontal, &QCheckBox::toggled, mChart, &ChartWidget::setHorizontal);
    connect(mCurve, &QComboBox::currentIndexChanged, this, [this]() {
        mChart->setCurve(ChartWidget::Curve(mCurve->currentData().toInt()));
    });
    connect(mCopyButton, &QPushButton::clicked, this, &ChartDialog::copyImage);
    connect(mHintButton, &QToolButton::toggled, this, &ChartDialog::showHints);


    // coalesce bursts of model signals (e.g. during pivoting) into one refresh
    mRefreshTimer.setSingleShot(true);
    mRefreshTimer.setInterval(50);
    connect(&mRefreshTimer, &QTimer::timeout, this, &ChartDialog::refresh);

    refresh();
}

QWidget *ChartDialog::createTitleBar()
{
    // a custom title bar, the native one of a floating window can't hold the stay-on-top button.
    // Mouse events not handled here go to the QDockWidget, which moves, docks, and undocks it.
    auto *bar = new QWidget(this);
    auto *layout = new QHBoxLayout(bar);
    layout->setContentsMargins(6, 2, 2, 2);
    layout->setSpacing(2);
    mTitle = new QLabel(windowTitle(), bar);
    layout->addWidget(mTitle, 1);
    auto button = [bar, layout](const QString &icon, const QString &tip) {
        auto *b = new QToolButton(bar);
        b->setIcon(Theme::icon(icon));
        b->setToolTip(tip);
        b->setAutoRaise(true);
        b->setFocusPolicy(Qt::NoFocus);
        layout->addWidget(b);
        return b;
    };
    mOnTop = button(":/%1/pin", "Keep this chart in front of other windows");
    mOnTop->setCheckable(true);
    mOnTop->setVisible(false);
    QToolButton *close = button(":/%1/remove", "Close the chart");

    connect(this, &QDockWidget::windowTitleChanged, mTitle, &QLabel::setText);
    connect(mOnTop, &QToolButton::toggled, this, &ChartDialog::setStayOnTop);
    connect(close, &QToolButton::clicked, this, &QDockWidget::close);
    auto updateTitleToolTip = [this](bool floating) {
        mTitle->setToolTip(floating ? "Drag to move the chart. Hold Shift while dragging or double-click to dock it."
                                    : "Drag or double-click to undock the chart. Hold Shift while dragging to dock it elsewhere.");
    };
    updateTitleToolTip(false);
    connect(this, &QDockWidget::topLevelChanged, this, [this, updateTitleToolTip](bool floating) {
        // docked charts are part of the main window: a floating one starts without stay-on-top
        if (!floating && mOnTop->isChecked()) {
            mOnTop->blockSignals(true);
            mOnTop->setChecked(false);
            mOnTop->blockSignals(false);
        }
        mOnTop->setVisible(floating);
        mSizeGrip->setVisible(floating);
        updateTitleToolTip(floating);
        updateWindowLevel();
    });
    return bar;
}

bool ChartDialog::event(QEvent *event)
{
    // dragging the chart docks it only while Shift is held: the main window asks for the allowed areas
    // while the chart is dragged over it. A double-click on the title still docks it.
    switch (event->type()) {
    case QEvent::MouseButtonPress:
    case QEvent::MouseMove: {
        const bool shift = QGuiApplication::queryKeyboardModifiers() & Qt::ShiftModifier;
        const Qt::DockWidgetAreas areas = shift ? Qt::AllDockWidgetAreas : Qt::NoDockWidgetArea;
        if (allowedAreas() != areas)
            setAllowedAreas(areas);
        break;
    }
    case QEvent::MouseButtonRelease: {
        const bool res = QDockWidget::event(event);
        setAllowedAreas(Qt::AllDockWidgetAreas);
        return res;
    }
    default:
        break;
    }
    return QDockWidget::event(event);
}

void ChartDialog::setStayOnTop(bool onTop)
{
    if (!isFloating())
        return;
#ifdef Q_OS_MACOS
    Q_UNUSED(onTop)
    updateWindowLevel();
#else
    // changing the window flags hides the window, show it again at the same place
    const bool visible = isVisible();
    const QRect frame = geometry();
    setWindowFlag(Qt::WindowStaysOnTopHint, onTop);
    if (visible) {
        setGeometry(frame);
        show();
    }
#endif
}

/// \brief macOS only: A floating dock widget is a tool window there, which is always in front of normal windows.
/// So the level of the native window is set, depending on the stay-on-top button.
void ChartDialog::updateWindowLevel()
{
#ifdef Q_OS_MACOS
    // delayed: Qt sets the level itself when the window is created or shown
    QTimer::singleShot(0, this, [this]() {
        if (isFloating() && isVisible())
            MacOSCocoaBridge::setWindowStaysOnTop(quintptr(winId()), mOnTop->isChecked());
    });
#endif
}

void ChartDialog::rememberPlace()
{
    if (!isVisible())
        return;
    if (isFloating())
        mFloatRect = geometry();
    else
        mDockSize = size();
}

void ChartDialog::moveEvent(QMoveEvent *event)
{
    QDockWidget::moveEvent(event);
    rememberPlace();
}

void ChartDialog::resizeEvent(QResizeEvent *event)
{
    QDockWidget::resizeEvent(event);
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
    map.insert("onTop", mOnTop->isChecked());
    map.insert("current", isCurrentTab());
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
    if (mFloatRect.isValid())
        map.insert("floatRect", QVariantList {mFloatRect.x(), mFloatRect.y(), mFloatRect.width(), mFloatRect.height()});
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
    if (area == Qt::LeftDockWidgetArea || area == Qt::RightDockWidgetArea || area == Qt::TopDockWidgetArea
            || area == Qt::BottomDockWidgetArea)
        mArea = area;
    const QVariantList size = state.value("dockSize").toList();
    if (size.size() == 2)
        mDockSize = QSize(size.at(0).toInt(), size.at(1).toInt());
    const QVariantList rect = state.value("floatRect").toList();
    if (rect.size() == 4)
        mFloatRect = QRect(rect.at(0).toInt(), rect.at(1).toInt(), rect.at(2).toInt(), rect.at(3).toInt());
    const bool floating = state.value("floating").toBool();
    const QRect floatRect = mFloatRect;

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
        mOnTop->setChecked(state.value("onTop").toBool());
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
        if (watched != mHintButton)
            mHintButton->setChecked(false);
        break;
    case QEvent::KeyPress:
    case QEvent::WindowDeactivate:
        mHintButton->setChecked(false);
        break;
    default:
        break;
    }
    return QDockWidget::eventFilter(watched, event);
}

void ChartDialog::hideEvent(QHideEvent *event)
{
    mHintButton->setChecked(false);
    QDockWidget::hideEvent(event);
}

void ChartDialog::setTableViewActive(bool active)
{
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
    QDockWidget::showEvent(event);
    updateWindowLevel();
    rememberPlace();
    refresh();  // changes while hidden were not tracked
}

void ChartDialog::refresh()
{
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
    connect(mModel, &QAbstractItemModel::headerDataChanged, this, &ChartDialog::scheduleRefresh);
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
    const double nan = std::numeric_limits<double>::quiet_NaN();
    for (int s = 0; s < nSer; ++s) {
        QList<double> values(nCat, nan);
        QList<QString> texts(nCat);
        for (int c = 0; c < nCat; ++c) {
            int row = swap ? serSections.at(s) : catSections.at(c);
            int col = swap ? catSections.at(c) : serSections.at(s);
            QModelIndex index = model->index(row, col);
            QVariant raw = model->data(index, TableViewModel::RawValueRole);
            if (!raw.isValid())
                continue;
            double v = raw.toDouble();
            if (v == GMS_SV_EPS) {
                v = 0.0;
            } else if (v == GMS_SV_UNDEF || v == GMS_SV_NA || v == GMS_SV_PINF || v == GMS_SV_MINF) {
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
    if (!anyValue && specialValues == 0)
        data.categories.clear();

    if (catSections.size() > nCat)
        data.notes << QString("Showing the first %L1 of %L2 %3 on the x axis.")
                          .arg(nCat).arg(catSections.size()).arg(swap ? "columns" : "rows");
    if (serSections.size() > nSer)
        data.notes << QString("Showing the first %L1 of %L2 %3.")
                          .arg(nSer).arg(serSections.size()).arg(swap ? "rows" : "columns");
    if (specialValues > 0)
        data.notes << QString("%L1 special values (INF, -INF, NA, UNDEF) are not shown; EPS is shown as 0.").arg(specialValues);
    return data;
}

void ChartDialog::copyImage()
{
    // an opaque image: pixmaps from grab() can carry an alpha channel that some
    // Windows applications paste as black background or not at all
    const qreal dpr = mChart->devicePixelRatioF();
    QImage image(mChart->size() * dpr, QImage::Format_RGB32);
    image.setDevicePixelRatio(dpr);
    image.fill(mChart->palette().color(QPalette::Base));
    mChart->render(&image, QPoint(), QRegion(), QWidget::DrawChildren);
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
