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
#include "dockwidget.h"
#include "theme.h"
#ifdef Q_OS_MACOS
#include "../platform/macos/macoscocoabridge.h"
#endif

#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>
#include <QShortcut>
#include <QSizeGrip>
#include <QTimer>
#include <QToolButton>
#include <QWindow>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace gams {
namespace studio {

/// The title bar of a dock widget: paints a grip in its middle, as long as the title leaves room for it.
/// Mouse events not handled here go to the QDockWidget, which moves, docks, and undocks it.
/// Moves a floating dock widget by the free area of a widget, see DockWidget::addMoveArea()
class MoveAreaFilter : public QObject
{
public:
    MoveAreaFilter(DockWidget *dock, QWidget *area) : QObject(area), mDock(dock), mArea(area) {}

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched != mArea)
            return false;
        switch (event->type()) {
        case QEvent::MouseButtonPress: {
            auto *me = static_cast<QMouseEvent*>(event);
            if (me->button() != Qt::LeftButton || !mDock->isFloating() || mDock->isFullScreenView())
                break;
            // a press on a control that doesn't take it, e.g. a disabled one, doesn't move the window
            QWidget *child = mArea->childAt(me->position().toPoint());
            if (child && !qobject_cast<QLabel*>(child))
                break;
            // the window system moves it, that's the only way under Wayland. Otherwise it's moved here.
            QWindow *window = mDock->windowHandle();
            if (window && window->startSystemMove())
                return true;
            mOffset = me->globalPosition().toPoint() - mDock->pos();
            mMoving = true;
            return true;
        }
        case QEvent::MouseMove:
            if (mMoving) {
                mDock->move(static_cast<QMouseEvent*>(event)->globalPosition().toPoint() - mOffset);
                return true;
            }
            break;
        case QEvent::MouseButtonRelease:
            if (mMoving) {
                mMoving = false;
                return true;
            }
            break;
        default:
            break;
        }
        return false;
    }

private:
    DockWidget *mDock;
    QWidget *mArea;
    QPoint mOffset;
    bool mMoving = false;
};

class DockTitleBar : public QWidget
{
public:
    DockTitleBar(QWidget *parent) : QWidget(parent) {}
    void setTitle(QLabel *title) { mTitle = title; }
    void setButtons(const QList<QToolButton*> &buttons) { mButtons = buttons; }

protected:
    void paintEvent(QPaintEvent *event) override
    {
        QWidget::paintEvent(event);
        const int gripWidth = 16;
        const int gap = 6;
        int left = mTitle ? mTitle->x() + mTitle->fontMetrics().horizontalAdvance(mTitle->text()) + gap : 0;
        int right = width();
        for (const QToolButton *button : std::as_const(mButtons)) {
            if (button->isVisible()) right = qMin(right, button->x() - gap);
        }
        int center = width() / 2;
        if (center - gripWidth / 2 < left || center + gripWidth / 2 > right)
            center = (left + right) / 2;  // the title reaches the middle: use the free space after it
        if (right - left < gripWidth) return;
        QPainter painter(this);
        painter.setPen(QPen(palette().color(QPalette::Mid), 1));
        const int y = height() / 2;
        painter.drawLine(center - gripWidth / 2, y - 2, center + gripWidth / 2, y - 2);
        painter.drawLine(center - gripWidth / 2, y + 1, center + gripWidth / 2, y + 1);
    }

private:
    QLabel *mTitle = nullptr;
    QList<QToolButton*> mButtons;
};

DockWidget::DockWidget(QWidget *parent)
    : QDockWidget(parent)
{
    init();
}

DockWidget::DockWidget(const QString &title, QWidget *parent)
    : QDockWidget(title, parent)
{
    init();
}

void DockWidget::init()
{
    // a custom title bar, the native one of a floating window can't hold the stay-on-top button
    mTitleBar = new DockTitleBar(this);
    auto *layout = new QHBoxLayout(mTitleBar);
    layout->setContentsMargins(6, 1, 2, 1);
    layout->setSpacing(2);
    mTitle = new QLabel(windowTitle(), mTitleBar);
    layout->addWidget(mTitle, 1);
    const int iconSize = qMax(10, mTitle->fontMetrics().height() - 4);
    auto button = [this, layout, iconSize](const QString &icon, const QString &tip) {
        auto *b = new QToolButton(mTitleBar);
        b->setIcon(Theme::icon(icon));
        b->setIconSize(QSize(iconSize, iconSize));
        b->setToolTip(tip);
        b->setAutoRaise(true);
        b->setFocusPolicy(Qt::NoFocus);
        layout->addWidget(b);
        return b;
    };
    mOnTop = button(":/%1/pin", "Keep this window in front of other windows");
    mOnTop->setCheckable(true);
    mFullScreenButton = button(":/%1/fullscreen", "Show this window on the whole screen");
    mUndock = button(":/%1/undock", "Undock this window");
    mClose = button(":/%1/remove", "Close this window");
    mTitleBar->setTitle(mTitle);
    mTitleBar->setButtons({mOnTop, mFullScreenButton, mUndock, mClose});
    setTitleBarWidget(mTitleBar);

    // Esc leaves the full screen view, also when the title bar with its button can't be reached
    mLeaveFullScreen = new QShortcut(QKeySequence(Qt::Key_Escape), this);
    mLeaveFullScreen->setContext(Qt::WindowShortcut);
    mLeaveFullScreen->setEnabled(false);
    connect(mLeaveFullScreen, &QShortcut::activated, this, [this]() { setFullScreenView(false); });

    // the frame of a floating dock widget is too thin to grab: a size grip in the corner
    mSizeGrip = new QSizeGrip(this);

    connect(this, &QDockWidget::windowTitleChanged, mTitle, &QLabel::setText);
    connect(mOnTop, &QToolButton::toggled, this, &DockWidget::applyStayOnTop);
    connect(mUndock, &QToolButton::clicked, this, &DockWidget::undock);
    connect(mFullScreenButton, &QToolButton::clicked, this, [this]() { setFullScreenView(!mFullScreen); });
    connect(mClose, &QToolButton::clicked, this, &QDockWidget::close);
    connect(this, &QDockWidget::featuresChanged, this, &DockWidget::updateTitleBar);
    connect(this, &QDockWidget::topLevelChanged, this, [this](bool floating) {
        // docked widgets are part of the main window: a floating one starts without stay-on-top
        if (!floating && mOnTop->isChecked()) {
            mOnTop->blockSignals(true);
            mOnTop->setChecked(false);
            mOnTop->blockSignals(false);
        }
        if (!floating && mFullScreen) {
            // docked from the full screen view: undocked again, it gets its normal size
            mFullScreen = false;
            mRestoreNormal = mNormalRect.isValid();
        }
        if (floating && mRestoreNormal) {
            mRestoreNormal = false;
            const QRect normal = mNormalRect;
            QTimer::singleShot(0, this, [this, normal]() {
                if (isFloating() && QGuiApplication::screenAt(normal.center()))
                    setGeometry(normal);
            });
        }
        if (!floating && mRaiseOnDock) {
            // a tab of the dock area that is docked by a double-click becomes the current one
            mRaiseOnDock = false;
            QTimer::singleShot(0, this, [this]() {
                if (!isFloating()) {
                    raise();
                    activateWindow();
                }
            });
        }
        updateTitleBar();
        updateWindowLevel();
    });
    updateTitleBar();
}

void DockWidget::updateTitleBar()
{
    const bool floating = isFloating();
    mOnTop->setVisible(floating);
    mFullScreenButton->setVisible(floating);
    mFullScreenButton->setIcon(Theme::icon(mFullScreen ? ":/%1/fullscreen-exit" : ":/%1/fullscreen"));
    mFullScreenButton->setToolTip(mFullScreen ? "Restore the previous size of this window (Esc)" : "Show this window on the whole screen");
    mSizeGrip->setEnabled(!mFullScreen);
    mLeaveFullScreen->setEnabled(floating && mFullScreen);
    mUndock->setVisible(!floating && features().testFlag(DockWidgetFloatable));
    mClose->setVisible(features().testFlag(DockWidgetClosable));
    mSizeGrip->setVisible(floating);
    placeSizeGrip();
    mTitle->setToolTip(floating ? "Drag to move or dock the window, hold Shift or Ctrl to prevent docking. Double-click to dock it."
                                : "Drag or double-click to undock the window. Hold Shift or Ctrl while dragging to keep it floating.");
    mTitleBar->update();
}

void DockWidget::placeSizeGrip()
{
    if (mSizeGrip->isHidden()) return;
    mSizeGrip->adjustSize();
    mSizeGrip->move(width() - mSizeGrip->width(), height() - mSizeGrip->height());
    mSizeGrip->raise();
}

bool DockWidget::isStayOnTop() const
{
    return mOnTop->isChecked();
}

void DockWidget::setStayOnTop(bool onTop)
{
    mOnTop->setChecked(onTop);
}

void DockWidget::setFullScreenView(bool fullScreen)
{
    // the geometry is changed instead of the window state: a floating dock widget is a tool window, which can't be
    // a full screen window on all platforms
    if (!isFloating() || fullScreen == mFullScreen)
        return;
    if (fullScreen) {
        QScreen *scr = screen();
        if (!scr) return;
        mNormalRect = geometry();
        mFullScreen = true;
#if defined(Q_OS_MACOS) || defined(Q_OS_LINUX)
        // the window has no frame, the menu bar of macOS or a panel of a Linux desktop would cover its title bar with
        // the button to leave the full screen view, and the Dock or a bottom panel its bottom. (Under Wayland, Qt
        // doesn't know the panels, then the available geometry is the whole screen.)
        setGeometry(scr->availableGeometry());
#else
        setGeometry(scr->geometry());
#endif
        // active, so Esc leaves it
        activateWindow();
    } else {
        mFullScreen = false;
        if (mNormalRect.isValid())
            setGeometry(mNormalRect);
    }
    updateTitleBar();
}

void DockWidget::addMoveArea(QWidget *area)
{
    area->installEventFilter(new MoveAreaFilter(this, area));
}

void DockWidget::undock()
{
    const QRect floatRect = mFloatRect;
    setFloating(true);
    if (floatRect.isValid() && QGuiApplication::screenAt(floatRect.center()))
        setGeometry(floatRect);
}

bool DockWidget::event(QEvent *event)
{
    // dragging over the main window docks it, unless Shift or Ctrl is held: the main window asks for the allowed
    // areas while the dock widget is dragged over it. A double-click on the title always docks it.
    switch (event->type()) {
    case QEvent::MouseButtonDblClick:
        // a double-click on the title of a floating dock widget docks it
        if (isFloating() && mTitleBar->geometry().contains(static_cast<QMouseEvent*>(event)->position().toPoint()))
            mRaiseOnDock = true;
        break;
    case QEvent::MouseButtonPress:
    case QEvent::MouseMove: {
        if (event->type() == QEvent::MouseButtonPress && !mDragging) {
            // only the title bar moves the dock widget
            const QPoint pos = static_cast<QMouseEvent*>(event)->position().toPoint();
            if (!mTitleBar->geometry().contains(pos)) break;
            mDockAreas = allowedAreas();
            mDragging = true;
        }
        if (!mDragging) break;
        // on macOS Ctrl is the MetaModifier (ControlModifier is Cmd)
        const bool block = QGuiApplication::queryKeyboardModifiers()
                           & (Qt::ShiftModifier | Qt::ControlModifier | Qt::MetaModifier);
        const Qt::DockWidgetAreas areas = block ? Qt::NoDockWidgetArea : mDockAreas;
        if (allowedAreas() != areas)
            setAllowedAreas(areas);
        break;
    }
    case QEvent::MouseButtonRelease: {
        const bool res = QDockWidget::event(event);
        if (mDragging) {
            mDragging = false;
            setAllowedAreas(mDockAreas);
        }
        return res;
    }
    default:
        break;
    }
    return QDockWidget::event(event);
}

void DockWidget::showEvent(QShowEvent *event)
{
    QDockWidget::showEvent(event);
    updateWindowLevel();
    placeSizeGrip();
    if (isFloating() && !mFullScreen)
        mFloatRect = geometry();
}

void DockWidget::moveEvent(QMoveEvent *event)
{
    QDockWidget::moveEvent(event);
    if (isFloating() && isVisible() && !mFullScreen)
        mFloatRect = geometry();
}

void DockWidget::resizeEvent(QResizeEvent *event)
{
    QDockWidget::resizeEvent(event);
    placeSizeGrip();
    if (isFloating() && isVisible() && !mFullScreen)
        mFloatRect = geometry();
}

void DockWidget::applyStayOnTop(bool onTop)
{
    if (!isFloating())
        return;
#if defined(Q_OS_MACOS)
    Q_UNUSED(onTop)
    updateWindowLevel();
#elif defined(Q_OS_WIN)
    // natively and immediately: changing the window flags would recreate the window
    Q_UNUSED(onTop)
    applyNativeWindowLevel();
#else
    // changing the window flags hides the window, show it again at the same place
    const bool visible = isVisible();
    const QRect frame = geometry();
    setWindowFlag(Qt::WindowStaysOnTopHint, onTop);
    if (visible) {
        setGeometry(frame);
        show();
    }
    updateWindowLevel();
#endif
}

/// \brief A floating dock widget is a tool window, which is always in front of the main window.
/// macOS: the level of the native window is set, depending on the stay-on-top button.
/// Windows: the owner is the main window, which keeps it in front. Without stay-on-top the owner is removed and the
///          window gets a taskbar button, so it can go behind the main window and be brought back.
void DockWidget::updateWindowLevel()
{
#if defined(Q_OS_MACOS)
    // delayed: Qt sets the level itself when the window is created or shown
    QTimer::singleShot(0, this, [this]() {
        if (isFloating() && isVisible())
            MacOSCocoaBridge::setWindowStaysOnTop(quintptr(winId()), mOnTop->isChecked());
    });
#elif defined(Q_OS_WIN)
    // delayed: Qt sets the owner and the styles itself when the window is created or shown
    QTimer::singleShot(0, this, &DockWidget::applyNativeWindowLevel);
#endif
}

/// \brief Windows only: sets the owner, the taskbar button, and the topmost state of the floating window.
void DockWidget::applyNativeWindowLevel()
{
#ifdef Q_OS_WIN
    if (!isFloating() || !isVisible())
        return;
    HWND hwnd = reinterpret_cast<HWND>(winId());
    const bool onTop = mOnTop->isChecked();
    QWidget *main = parentWidget() ? parentWidget()->window() : nullptr;
    HWND owner = onTop && main ? reinterpret_cast<HWND>(main->winId()) : nullptr;
    if (reinterpret_cast<HWND>(GetWindowLongPtr(hwnd, GWLP_HWNDPARENT)) != owner)
        SetWindowLongPtr(hwnd, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(owner));
    const LONG_PTR exStyle = GetWindowLongPtr(hwnd, GWL_EXSTYLE);
    const LONG_PTR newStyle = onTop ? (exStyle & ~WS_EX_APPWINDOW) | WS_EX_TOOLWINDOW
                                    : (exStyle & ~WS_EX_TOOLWINDOW) | WS_EX_APPWINDOW;
    if (newStyle != exStyle) {
        // the taskbar only notices the changed style when the window is shown again. Hiding the active window
        // activates another one, so it needs to be activated again
        const bool active = GetForegroundWindow() == hwnd;
        ShowWindow(hwnd, SW_HIDE);
        SetWindowLongPtr(hwnd, GWL_EXSTYLE, newStyle);
        ShowWindow(hwnd, active ? SW_SHOW : SW_SHOWNA);
        if (active && GetForegroundWindow() != hwnd)
            SetForegroundWindow(hwnd);
    }
    // in front of all windows, or a normal window that goes behind others when they are activated
    SetWindowPos(hwnd, onTop ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
#endif
}

} // namespace studio
} // namespace gams
