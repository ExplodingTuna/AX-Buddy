#pragma once
#include <QString>
#include <QJsonObject>
#include <QDateTime>
#include <QList>
#include <QMap>
struct ProcessIdentity { qint64 pid=0; QByteArray start; QString cwd; };
struct AutoStatus {
    QList<ProcessIdentity> processes;
    QString raw, commands, phase="No log activity", ppp="Unknown";
    QDateTime lastAttempt,lastConnection,lastUpload,errorStart,lastError;
    bool logReadable=false;
};
QList<ProcessIdentity> autoProcesses(const QJsonObject& settings);
bool sameProcess(const ProcessIdentity& identity);
bool processNamed(const QString& name);
QMap<QString,QString> comMappings(const QString& prefix);
QString deviceFor(const QJsonObject& settings, const QString& com);
AutoStatus autoStatus(const QJsonObject& settings);
QStringList rdpStatus(const QJsonObject& settings);
bool startAuto(const QJsonObject& settings, QString& error);
bool stopAuto(const QJsonObject& settings, const ProcessIdentity& identity, QString& error);
