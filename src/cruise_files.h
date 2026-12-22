#pragma once
#include <QJsonObject>
#include <QStringList>
#include <QDateTime>
#include <QList>
struct FileMatch {
    QString path;
    QDateTime modified, embeddedTime;
    bool folder=false;
};
struct FileGroup {
    QString name, output;
    bool optional=false;
    QList<FileMatch> matches;
    int selected=0;
    bool include=true;
};
QList<FileGroup> scanFiles(const QJsonObject& settings);
QString timeStatus(const FileMatch& match,const QDateTime& start,const QDateTime& lastDrop,const QDateTime& end = {});
QString copyVerified(const QString& source,const QString& destination);
QString zipVerified(const QString& source,const QString& destination);
