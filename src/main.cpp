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
#include "application.h"
#include "exception.h"
#include "crash/crashhandler.h"
#include "crash/crashreport.h"

#include <QSystemSemaphore>

using gams::studio::Application;

enum STUDIO_EXITCODES {
    EXIT_SINGLE  = EXIT_SUCCESS,    // another instance of Studio exists
    EXIT_NORMAL  = -1,              // normal exit
    EXIT_NO_GAMS = -2,              // no valid GAMS found
    EXIT_FATAL   = -3,              // a fatal exeption was thrown
};

bool prepareScaling()
{
    bool res = false;
    QString studioScale = qgetenv("GAMS_STUDIO_SCALE_FACTOR");
    QString studioScalePerMonitor = qgetenv("GAMS_STUDIO_SCREEN_SCALE_FACTORS");
    if (qEnvironmentVariableIsEmpty("QT_SCALE_FACTOR") && !studioScale.isEmpty()) {
        qputenv("QT_SCALE_FACTOR", studioScale.toUtf8());
        res = true;
    }
    if (qEnvironmentVariableIsEmpty("QT_SCREEN_SCALE_FACTORS") && !studioScalePerMonitor.isEmpty()) {
        qputenv("QT_SCREEN_SCALE_FACTORS", studioScalePerMonitor.toUtf8());
        res = true;
    }
    return res;
}

int main(int argc, char *argv[])
{
#ifdef _WIN64
    qputenv("QT_QPA_PLATFORM", "windows:darkmode=1");
#endif
    QApplication::setApplicationVersion(STUDIO_VERSION_STRING);
    // to temporarily add additional information enable the following line
//    qSetMessagePattern("[%{function}:%{line}]  %{message}");

    Application app(argc, argv);
    app.setStyle(QStyleFactory::create(PaletteStyleManager::uniformStyleKey()));
    app.setAttribute(Qt::AA_DontShowIconsInMenus, false);
    gams::studio::CrashHandler::install();

    QSystemSemaphore sem(app.serverName(), 1, QSystemSemaphore::Open);
    sem.acquire();
    if (app.checkForOtherInstance()) {
        sem.release();
        return EXIT_SINGLE; // terminate since another instance of studio is already running
    }
    if (!app.init()) {
        sem.release();
        return EXIT_NO_GAMS;
    }
    sem.release();

    try {
        app.mainWindow()->show();
        const int res = app.exec();
        gams::studio::CrashReport::releaseLock();
        gams::studio::CrashReport::zipSessionDumps();
        return res;
    } catch (gams::studio::FatalException &e) {
        Application::showExceptionMessage(QObject::tr("fatal exception"), e.what());
        return EXIT_FATAL;
    } catch (gams::studio::Exception &e) {
        Application::showExceptionMessage(QObject::tr("error"), e.what());
    } catch (QException &e) {
        Application::showExceptionMessage(QObject::tr("external exception"), e.what());
        e.raise();
    } catch (std::exception &e) {
        QString title(QObject::tr("standard exception"));
        Application::showExceptionMessage(title, e.what());
        FATAL() << title << " - " << e.what();
    } catch (...) {
        QString msg(QObject::tr("An exception occured. Due to its unknown type the message can't be shown"));
        Application::showExceptionMessage(QObject::tr("unknown exception"), msg);
        FATAL() << msg;
    }
    return EXIT_NORMAL;
}
