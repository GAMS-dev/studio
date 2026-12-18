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
#ifndef GAMS_STUDIO_DOCKWIDGET_H
#define GAMS_STUDIO_DOCKWIDGET_H

#include <QDockWidget>

class QLabel;
class QToolButton;
class QSizeGrip;
class QShortcut;

namespace gams {
namespace studio {

class DockTitleBar;

///
/// \brief A dock widget with the common title bar of Studio and its docking behavior:
/// - the title bar shows the title, a grip, and the buttons to keep it in front (when floating), to undock it
///   (when docked), and to close it
/// - dragging it over the main window docks it, unless Shift or Ctrl is held
/// - a floating one has a size grip and can stay in front of other windows or go behind the main window
///
class DockWidget : public QDockWidget
{
    Q_OBJECT

public:
    explicit DockWidget(QWidget *parent = nullptr);
    explicit DockWidget(const QString &title, QWidget *parent = nullptr);

    bool isStayOnTop() const;
    void setStayOnTop(bool onTop);
    // the recent place when floating
    QRect floatRect() const { return mFloatRect; }
    void setFloatRect(const QRect &rect) { mFloatRect = rect; }
    // floats at the recent floating place, if it is still on a screen
    void undock();
    // a floating dock widget can cover its screen, the title bar stays visible to leave it again
    bool isFullScreenView() const { return mFullScreen; }
    void setFullScreenView(bool fullScreen);
    // a press on the free area of the widget moves the floating dock widget, like one on the title bar; labels are
    // part of the free area, controls keep the press
    void addMoveArea(QWidget *area);

protected:
    bool event(QEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void moveEvent(QMoveEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    void init();
    void updateTitleBar();
    void applyStayOnTop(bool onTop);
    void updateWindowLevel();
    void applyNativeWindowLevel();
    void placeSizeGrip();

    DockTitleBar *mTitleBar = nullptr;
    QLabel *mTitle = nullptr;
    QToolButton *mOnTop = nullptr;
    QToolButton *mUndock = nullptr;
    QToolButton *mFullScreenButton = nullptr;
    QToolButton *mClose = nullptr;
    QSizeGrip *mSizeGrip = nullptr;
    QShortcut *mLeaveFullScreen = nullptr;
    Qt::DockWidgetAreas mDockAreas = Qt::AllDockWidgetAreas;   // the allowed areas while dragging is restricted
    bool mDragging = false;
    QRect mFloatRect;
    QRect mNormalRect;          // the place before covering the screen
    bool mFullScreen = false;
    bool mRestoreNormal = false;    // docked from the full screen view, see topLevelChanged
    bool mRaiseOnDock = false;  // docked by a double-click: it becomes the current tab
};

} // namespace studio
} // namespace gams

#endif // GAMS_STUDIO_DOCKWIDGET_H
