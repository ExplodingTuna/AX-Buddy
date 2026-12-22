#include "storage.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QJsonDocument>
#include <QSqlQuery>
#include <QSqlError>
#include <QSet>
#include <QVariant>
#include <cmath>

QString utcNow() { return QDateTime::currentDateTimeUtc().toString(Qt::ISODate); }
QString expandPath(QString path) {
    path=path.trimmed();
    if(path=="~") return QDir::homePath();
    if(path.startsWith("~/")) return QDir::homePath()+path.mid(1);
    return path;
}
QString readText(const QString& path,qint64 limit) {
    QFile f(path);
    if(!f.open(QIODevice::ReadOnly)) return {};
    return QString::fromUtf8(f.read(limit));
}
bool saveJson(const QString& path,const QJsonObject& data,QString& error) {
    QSaveFile f(path);
    auto bytes=QJsonDocument(data).toJson();
    if(!f.open(QIODevice::WriteOnly) || f.write(bytes)!=bytes.size() || !f.commit()) {
        error=f.errorString();return false;
    }
    return true;
}
QJsonObject loadJson(const QString& path,QString& error) {
    QFile f(path);
    if(!f.open(QIODevice::ReadOnly)) {error=f.errorString();return {};}
    if(f.size()>50*1024*1024) {error="JSON file exceeds 50 MB.";return {};}
    QJsonParseError parse;
    auto doc=QJsonDocument::fromJson(f.readAll(),&parse);
    if(parse.error!=QJsonParseError::NoError||!doc.isObject()) {
        error="Invalid JSON: "+parse.errorString();return {};
    }
    return doc.object();
}
QJsonObject defaults() {
    QString publicPath="~/.wine/drive_c/users/Public/";
    QString archive=publicPath+"Documents/AMVERSEAS_V10/Archive/";
    QJsonArray files{
        QJsonObject{{"name","Compressed cruise data"},{"path",archive},{"pattern","XbtCruiseData*.zip"},{"output",""},{"zip",false},{"optional",false}},
        QJsonObject{{"name","XBT Data Recorder"},{"path",archive+"XbtDataRecorder"},{"pattern","XbtDataRecorder.zip"},{"output","XbtDataRecorder.zip"},{"zip",true},{"optional",false}},
        QJsonObject{{"name","Profile history"},{"path",publicPath+"Documents/AMVERSEAS_V10/Report/XbtDataRecorder"},{"pattern","HistoryProfiles.txt"},{"output",""},{"zip",false},{"optional",false}},
        QJsonObject{{"name","Cruise report"},{"path",archive},{"pattern","*.rtf"},{"output",""},{"zip",false},{"optional",false}},
        QJsonObject{{"name","Weather station"},{"path",""},{"pattern","AXWeatherStation.zip"},{"output","AXWeatherStation.zip"},{"zip",true},{"optional",false}},
        QJsonObject{{"name","Transmission queue"},{"path",publicPath+"Public Documents/transmissionQueue"},{"pattern","TransmissionQueue.zip"},{"output","TransmissionQueue.zip"},{"zip",true},{"optional",true}}
    };
    QJsonArray equipment{
        QJsonObject{{"name","Transmission"},{"com","COM7"},{"baud",4800}},
        QJsonObject{{"name","GPS"},{"com","COM8"},{"baud",4800}},
        QJsonObject{{"name","Autolauncher"},{"com","COM9"},{"baud",0}},
        QJsonObject{{"name","Spare"},{"com","COM10"},{"baud",0}},
        QJsonObject{{"name","Weather Station"},{"com","COM11"},{"baud",0}}
    };
    return {{"reserve",0},{"historyPath",""},{"historySince",""},{"schema",1},{"cruiseId",""},{"winePrefix","~/.wine"},{"jar",publicPath+"Documents/AMVERSEAS_V10/AutoFTP/AutoFTP.jar"},
        {"java","/usr/bin/java"},{"autoLog","~/auto_ftp_logs/log.txt"},{"queue","~/auto_ftp_queue"},
        {"amverseasMatch","AMVERSEAS"},{"autoThreshold",30},{"transitionLead",30},
        {"equipment",equipment},{"hostIP","192.168.1.80"},{"piIP","192.168.1.1"},{"clientIP","10.42.0.198"},
        {"sharedFolder",""},{"sampleCount",8},{"spacingThreshold",20},{"forwardDirection",1},{"plan",QJsonArray{}},
        {"scanSeconds",3},{"files",files},{"destination",""},{"dark",false},{"fontSize",10}};
}
bool validSettings(const QJsonObject&s,QString& error) {
    auto num=[&](const char* key,int low,int high){
        return s.value(key).isDouble() && s.value(key).toDouble()==s.value(key).toInt() &&
            s.value(key).toInt()>=low&&s.value(key).toInt()<=high;};
    if((s.contains("reserve")&&!num("reserve",0,99))||s.value("schema").toInt()!=1||!num("sampleCount",2,100)||!num("spacingThreshold",0,100)||
       !num("autoThreshold",1,1440)||!num("transitionLead",1,1440)||!num("scanSeconds",1,60)||
       !num("fontSize",8,18)||!s.value("equipment").isArray()||!s.value("files").isArray()||
       !s.value("plan").isArray()||std::abs(s.value("forwardDirection").toInt())!=1) {
        error="Settings file contains invalid or unsupported values.";return false;
    }
    if(s.value("files").toArray().size()!=6||s.value("equipment").toArray().size()!=5) {
        error="Settings must contain the six cruise file groups and five equipment labels.";return false;
    }
    for(auto v:s.value("plan").toArray()) {
        auto o=v.toObject();
        int basis=o.value("basis").toInt(-1);
        if(basis<0||basis>2||!o.value("spacing").isDouble()||o.value("spacing").toDouble()<=0||
           !o.value("boundary").isDouble()||
           (o.value("boundaryAxis").toString()!="Latitude"&&o.value("boundaryAxis").toString()!="Longitude")||
           std::abs(o.value("latitudeCrossing").toInt())!=1) {
            error="Invalid drop plan segment.";return false;
        }
    }
    for(auto v:s.value("equipment").toArray()) {
        auto o=v.toObject();
        if(!o.value("name").isString()||!o.value("com").isString()||!o.value("baud").isDouble()) {
            error="Invalid equipment settings.";return false;
        }
    }
    for(auto v:s.value("files").toArray()) {
        auto o=v.toObject();
        if(!o.value("name").isString()||!o.value("path").isString()||!o.value("pattern").isString()||
           !o.value("output").isString()||!o.value("zip").isBool()) {
            error="Invalid file settings.";return false;
        }
        QString output=o.value("output").toString();
        if(o.value("zip").toBool()&&(output.isEmpty()||QFileInfo(output).fileName()!=output||!output.endsWith(".zip",Qt::CaseInsensitive))) {
            error="ZIP output must be a simple .zip filename.";return false;
        }
    }
    return true;
}
Storage::Storage(QString directory):root(std::move(directory)) {}
bool Storage::open(QString& error) {
    if(!QDir().mkpath(root)) {error="Cannot create application data directory.";return false;}
    db=QSqlDatabase::addDatabase("QSQLITE");
    db.setDatabaseName(root+"/cruises.sqlite");
    if(!db.open()) {error=db.lastError().text();return false;}
    QSqlQuery q(db);
    if(!q.exec("CREATE TABLE IF NOT EXISTS cruises (id TEXT PRIMARY KEY, data TEXT NOT NULL)")) {
        error=q.lastError().text();return false;
    }
    return true;
}
QJsonObject Storage::settings() const {
    QJsonObject s=defaults();
    QString error;
    if(QFileInfo::exists(root+"/settings.json")) {
        auto saved=loadJson(root+"/settings.json",error);
        for(auto it=saved.begin();it!=saved.end();++it) s.insert(it.key(),it.value());
        if(!validSettings(s,error)) return defaults();
    }
    return s;
}
bool Storage::saveSettings(const QJsonObject&s,QString&error) {
    return validSettings(s,error)&&saveJson(root+"/settings.json",s,error);
}
QJsonObject Storage::cruise(const QString&id) const {
    QSqlQuery q(db);q.prepare("SELECT data FROM cruises WHERE id=?");q.addBindValue(id);
    if(q.exec()&&q.next()) return QJsonDocument::fromJson(q.value(0).toByteArray()).object();
    return {};
}
bool Storage::saveCruise(const QString&id,const QJsonObject&data,QString&error) {
    if(id.isEmpty()){error="Set up an active cruise first.";return false;}
    QSqlQuery q(db);q.prepare("INSERT INTO cruises(id,data) VALUES(?,?) ON CONFLICT(id) DO UPDATE SET data=excluded.data");
    q.addBindValue(id);q.addBindValue(QString::fromUtf8(QJsonDocument(data).toJson(QJsonDocument::Compact)));
    if(!q.exec()){error=q.lastError().text();return false;}return true;
}
QStringList Storage::cruiseIds() const {
    QSqlQuery q(db);QStringList ids;
    if(q.exec("SELECT id FROM cruises ORDER BY id DESC")) while(q.next()) ids<<q.value(0).toString();
    return ids;
}
bool Storage::exportCruise(const QString&id,const QString&path,QString&error) const {
    auto c=cruise(id);
    if(c.isEmpty()){error="No active cruise to back up.";return false;}
    return saveJson(path,{{"schema",1},{"id",id},{"cruise",c}},error);
}
bool Storage::restoreCruise(const QString&path,const QString&newId,QString&error) {
    auto o=loadJson(path,error);auto c=o.value("cruise").toObject();
    if(o.value("schema").toInt()!=1||c.isEmpty()||!c.value("notes").isArray()||
        !c.value("events").isArray()||!c.value("drops").isArray()||!c.value("name").isString()) {
        error="Invalid cruise backup.";return false;
    }
    if(!cruise(newId).isEmpty()) {error="Backup ID already exists.";return false;}
    return saveCruise(newId,c,error);
}
