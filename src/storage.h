#pragma once
#include <QJsonObject>
#include <QJsonArray>
#include <QSqlDatabase>
#include <QString>
#include <QDateTime>

QString utcNow();
QString expandPath(QString path);
QString readText(const QString& path, qint64 limit = 1024*1024);
bool saveJson(const QString& path, const QJsonObject& data, QString& error);
QJsonObject loadJson(const QString& path, QString& error);
QJsonObject defaults();
bool validSettings(const QJsonObject& settings, QString& error);
class Storage {
public:
    explicit Storage(QString directory);
    bool open(QString& error);
    QString directory() const { return root; }
    QJsonObject settings() const;
    bool saveSettings(const QJsonObject&, QString& error);
    QJsonObject cruise(const QString& id) const;
    bool saveCruise(const QString& id, const QJsonObject&, QString& error);
    QStringList cruiseIds() const;
    bool exportCruise(const QString& id, const QString& path, QString& error) const;
    bool restoreCruise(const QString& path, const QString& newId, QString& error);
private:
    QString root;
    QSqlDatabase db;
};
