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
#ifndef CRASHREPORT_H
#define CRASHREPORT_H
#include <QString>

namespace gams {
namespace studio {

// Detects whether the previous run ended without a clean exit and immediately
// zips its log (plus the newest dump younger than the lock file) next to the log.
class CrashReport
{
public:
    CrashReport() = delete;

    struct PreviousRun
    {
        bool failed = false; // last run did not exit cleanly
        bool closedEditors = false; // the lock file was left over, but the shutdown marker is in the last log lines
        bool zipped = false; // zipFile was written
        QString dumpFile;    // dump included in the zip, may be empty
        QString dumpInfo;    // why no dump was found (where it was searched), empty if found
        QString zipFile;
    };

    // Call once at startup, after CrashHandler::install() and setSystemDirectory()
    // (gmszip), and BEFORE the log file is renamed or opened. Blocks until gmszip is done.
    static PreviousRun checkPreviousRun(const QString& logFile);

    // Call on regular exit when all editors have been closed. Writes the shutdown marker to the log. If the
    // process dies after this point (e.g. in destructors) the next run doesn't report a crash.
    static QString editorsClosedMarker();

    // Call on regular exit right after the event loop ended: removes the lock file of this session and logs
    // the result. Crashes after this point aren't reported on the next start.
    static void releaseLock();

    // Call on regular exit: zips the log and the dumps written by CrashHandler::writeDump() in
    // this session next to the log. Returns the zip file or an empty string if there were no dumps.
    static QString zipSessionDumps();
};

} // namespace studio
} // namespace gams

#endif  // CRASHREPORT_H
