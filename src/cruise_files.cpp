#include "cruise_files.h"
#include "storage.h"
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QCryptographicHash>
#include <QTemporaryFile>
#include <QRegularExpression>
#include <QJsonArray>
#include <QSet>
#include <algorithm>
#include <archive.h>
#include <archive_entry.h>

namespace {
QDateTime filenameTime(const QString& name) {
    static QRegularExpression rx("(?:XbtCruiseData|_)([0-9]{14})(?:[_.]|$)",QRegularExpression::CaseInsensitiveOption);
    auto m=rx.match(name);
    if(!m.hasMatch())return {};
    auto t=QDateTime::fromString(m.captured(1),"yyyyMMddHHmmss");
    // Cruise acquisition timestamps are treated as UTC. Show that assumption in UI.
    t.setTimeSpec(Qt::UTC);return t;
}
FileMatch matchFor(const QFileInfo& f) {
    FileMatch m{f.absoluteFilePath(),f.lastModified(),filenameTime(f.fileName()),f.isDir()};
    if(f.isDir()) {
        QDirIterator it(f.absoluteFilePath(),QDir::Files|QDir::NoSymLinks,QDirIterator::Subdirectories);
        while(it.hasNext()){
            it.next();auto info=it.fileInfo();auto t=filenameTime(info.fileName());
            if(t.isValid()&&(!m.embeddedTime.isValid()||t>m.embeddedTime))m.embeddedTime=t;
            if(info.lastModified()>m.modified)m.modified=info.lastModified();
        }
    }
    return m;
}
QByteArray hash(const QString& path) {
    QFile f(path);QCryptographicHash h(QCryptographicHash::Sha256);
    if(!f.open(QIODevice::ReadOnly)||!h.addData(&f))return {};
    return h.result();
}
QString archiveError(archive* a) {
    const char* info=archive_error_string(a);
    return info?QString::fromUtf8(info):"Archive operation failed.";
}
}
QList<FileGroup> scanFiles(const QJsonObject&s) {
    QList<FileGroup> groups;
    for(auto value:s.value("files").toArray()){
        auto o=value.toObject();FileGroup g;
        g.name=o.value("name").toString();g.output=o.value("output").toString();
        g.optional=o.value("optional").toBool();g.include=!g.optional;
        QString path=expandPath(o.value("path").toString());
        QFileInfo root(path);
        if(!path.isEmpty() && root.exists()) {
            root=QFileInfo(root.canonicalFilePath());
            path=root.absoluteFilePath();
            if(root.isFile())g.matches<<matchFor(root);
            if(root.isDir()) {
                if(o.value("zip").toBool())g.matches<<matchFor(root);
                else {
                    QStringList filters=o.value("pattern").toString().split(';',Qt::SkipEmptyParts);
                    QDirIterator it(path,filters,QDir::Files|QDir::NoSymLinks,QDirIterator::Subdirectories);
                    while(it.hasNext()){it.next();g.matches<<matchFor(it.fileInfo());}
                }
            }
        }
        std::sort(g.matches.begin(),g.matches.end(),[](const FileMatch&a,const FileMatch&b){
            auto x=a.embeddedTime.isValid()?a.embeddedTime:a.modified;
            auto y=b.embeddedTime.isValid()?b.embeddedTime:b.modified;
            return x>y;
        });
        groups<<g;
    }
    return groups;
}
QString timeStatus(const FileMatch&m,const QDateTime&start,const QDateTime&lastDrop,const QDateTime&end) {
    auto t=m.embeddedTime.isValid()?m.embeddedTime:m.modified;
    if(!t.isValid())return "Timing unverified";
    if(t>QDateTime::currentDateTimeUtc().addSecs(300))return "Review: future time";
    if(start.isValid()&&t<start)return "Review: predates cruise";
    if(lastDrop.isValid()&&m.embeddedTime.isValid()&&QFileInfo(m.path).fileName().startsWith("XbtCruiseData",Qt::CaseInsensitive)&&t<lastDrop)
        return "Review: before last drop";
    if(end.isValid()&&m.embeddedTime.isValid()&&QFileInfo(m.path).fileName().startsWith("XbtCruiseData",Qt::CaseInsensitive)&&t>end.addDays(2))
        return "Review: well after cruise";
    if(!start.isValid())return "Timing unverified";
    if(!m.embeddedTime.isValid())return "Review modification time";
    return "Time in range";
}
QString copyVerified(const QString&source,const QString&dest) {
    QFileInfo src(source);
    if(!src.isFile()||src.isSymLink()||QFileInfo::exists(dest))return "Source unavailable or destination exists.";
    auto before=hash(source);if(before.isEmpty())return "Cannot read source.";
    // QFile::copy refuses existing destinations, including links. Only remove
    // a newly created destination on verification failure.
    if(!QFile::copy(source,dest))return "Copy failed.";
    auto after=hash(source);auto copied=hash(dest);
    if(copied!=before||after!=before){QFile::remove(dest);return "Source changed or checksum mismatch; retry.";}
    return {};
}
QString zipVerified(const QString&source,const QString&dest) {
    QFileInfo src(source);
    if(!src.isDir()||src.isSymLink()||QFileInfo::exists(dest))return "Invalid source folder or destination exists.";
    const QString root=src.canonicalFilePath();
    const QString targetParent=QFileInfo(dest).absoluteDir().canonicalPath();
    if(targetParent==root||targetParent.startsWith(root+"/"))return "Destination must be outside the input folder.";
    QTemporaryFile temp(QFileInfo(dest).absolutePath()+"/.ax-buddy-XXXXXX");
    if(!temp.open())return temp.errorString();
    QString tempName=temp.fileName();temp.close();
    archive* out=archive_write_new();archive_write_set_format_zip(out);
    auto path=QFile::encodeName(tempName);
    QString error;
    if(archive_write_open_filename(out,path.constData())!=ARCHIVE_OK)error=archiveError(out);
    QDir dir(root);
    QList<QPair<QString,QByteArray>> hashes;
    QDirIterator it(root,QDir::Files|QDir::NoSymLinks|QDir::Hidden,QDirIterator::Subdirectories);
    while(error.isEmpty()&&it.hasNext()) {
        it.next();auto info=it.fileInfo();
        if(!info.isFile()||info.isSymLink())continue;
        QFile f(info.absoluteFilePath());
        if(!f.open(QIODevice::ReadOnly)){error="Cannot read "+info.fileName();break;}
        auto* entry=archive_entry_new();
        auto relative=dir.relativeFilePath(info.absoluteFilePath()).toUtf8();
        archive_entry_set_pathname(entry,relative.constData());
        archive_entry_set_size(entry,f.size());
        archive_entry_set_filetype(entry,AE_IFREG);
        archive_entry_set_perm(entry,0644);
        archive_entry_set_mtime(entry,info.lastModified().toSecsSinceEpoch(),0);
        if(archive_write_header(out,entry)!=ARCHIVE_OK)error=archiveError(out);
        QCryptographicHash h(QCryptographicHash::Sha256);
        qint64 written=0;
        while(error.isEmpty()&&!f.atEnd()) {
            QByteArray b=f.read(65536);
            if(b.isEmpty()||archive_write_data(out,b.constData(),size_t(b.size()))!=b.size()) {
                error="Failed writing "+info.fileName();break;
            }
            h.addData(b);written+=b.size();
        }
        if(written!=archive_entry_size(entry)||hash(info.absoluteFilePath())!=h.result())error="Source changed: "+info.fileName();
        hashes.append({QString::fromUtf8(relative),h.result()});
        archive_entry_free(entry);
    }
    if(archive_write_close(out)!=ARCHIVE_OK&&error.isEmpty())error=archiveError(out);
    archive_write_free(out);
    if(error.isEmpty()&&hashes.isEmpty())error="Source folder is empty.";
    if(error.isEmpty()) {
        archive* in=archive_read_new();archive_read_support_format_zip(in);
        if(archive_read_open_filename(in,path.constData(),65536)!=ARCHIVE_OK)error=archiveError(in);
        archive_entry* entry=nullptr;int rc=ARCHIVE_OK;int n=0;
        while(error.isEmpty()&&(rc=archive_read_next_header(in,&entry))==ARCHIVE_OK) {
            QCryptographicHash h(QCryptographicHash::Sha256);
            char buffer[65536];la_ssize_t got;
            while((got=archive_read_data(in,buffer,sizeof buffer))>0)h.addData(buffer,int(got));
            if(got<0||n>=hashes.size()||QString::fromUtf8(archive_entry_pathname(entry))!=hashes[n].first||h.result()!=hashes[n].second)
                error="ZIP integrity verification failed.";
            ++n;
        }
        if(error.isEmpty()&&(rc!=ARCHIVE_EOF||n!=hashes.size()))error="ZIP contents could not be verified.";
        archive_read_free(in);
    }
    if(error.isEmpty()) {
        QSet<QString> current;
        QDirIterator check(root,QDir::Files|QDir::NoSymLinks|QDir::Hidden,QDirIterator::Subdirectories);
        while(check.hasNext()){check.next();current.insert(dir.relativeFilePath(check.filePath()));}
        if(current.size()!=hashes.size())error="Folder contents changed; retry collection.";
        for(const auto& entry:hashes) {
            if(!current.contains(entry.first)||hash(dir.filePath(entry.first))!=entry.second) {
                error="Folder contents changed; retry collection.";break;
            }
        }
    }
    if(error.isEmpty()&&!QFile::rename(tempName,dest))error="Could not publish verified ZIP.";
    return error;
}
