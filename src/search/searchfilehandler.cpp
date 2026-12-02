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
#include "searchfilehandler.h"
#include "file/filemeta.h"
#include "viewhelper.h"

namespace gams {
namespace studio {
namespace search {

SearchFileHandler::SearchFileHandler(MainWindow *main)
    : mMain(main)
{ }

FileMeta* SearchFileHandler::fileMeta(QWidget *widget)
{
    return mMain->fileRepo()->fileMeta(widget);
}

FileMeta* SearchFileHandler::fileMeta(FileId fileId)
{
    return mMain->fileRepo()->fileMeta(fileId);
}

QSet<FileMeta*> SearchFileHandler::fileMetas()
{
    QSet<FileMeta*> files;
    auto projects = mMain->projectRepo()->projects();
    for (auto* project : std::as_const(projects)) {
        for (auto* file : project->listFiles()) {
            files << file->file();
        }
    }
    return files;
}

QSet<FileMeta*> SearchFileHandler::openFiles()
{
    return mMain->openedFileMetas();
}

PExFileNode* SearchFileHandler::fileNode(QWidget *widget)
{
    return mMain->projectRepo()->findFileNode(widget);
}

PExFileNode* SearchFileHandler::findFileNode(QString filepath)
{
    return mMain->projectRepo()->findFile(filepath);
}

PExProjectNode* SearchFileHandler::createProject(QString name, QString path)
{
    return mMain->projectRepo()->createProject(name, path, "", onExist_AddNr, "", PExProjectNode::tSearch);
}

PExProjectNode *SearchFileHandler::findProject(QWidget *widget)
{
    return mMain->projectRepo()->findProject(widget);
}

FileMeta* SearchFileHandler::findFile(QString filepath)
{
    return mMain->fileRepo()->fileMeta(filepath);
}

PExFileNode* SearchFileHandler::openFile(QString fileName,  PExProjectNode* knownProject) {
    // files with a special editor (e.g. ref, opt) are opened as text to show the match
    return mMain->openFilePath(fileName, knownProject, ogNone, false, true);
}

void SearchFileHandler::closeNonTextEditors(FileMeta *fileMeta)
{
    // an unmodified file in a special editor (e.g. ref, opt) is closed to be reopened as text
    if (!fileMeta || fileMeta->editors().isEmpty() || fileMeta->isModified())
        return;
    QWidget *edit = fileMeta->editors().constFirst();
    if (ViewHelper::toAbstractEdit(edit) || ViewHelper::toTextView(edit))
        return;
    mMain->closeFileEditors(fileMeta->id(), true);
}

QList<PExProjectNode *> SearchFileHandler::projects()
{
    return mMain->projectRepo()->projects();
}

}
}
}
