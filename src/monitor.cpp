#include "monitor.h"
#include "storage.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QNetworkInterface>
#include <QHostAddress>
#include <QJsonArray>
#include <QTextStream>
#include <QSet>
#include <QLocale>
#include <unistd.h>
#include <signal.h>
#include <cerrno>
#include <cstring>

namespace {
QByteArray procFile(qint64 pid,const QString& file) {
    QFile f(QString("/proc/%1/%2").arg(pid).arg(file));
    if(!f.open(QIODevice::ReadOnly)) return {};
    return f.readAll();
}
QByteArray startTime(qint64 pid) {
    auto stat=procFile(pid,"stat");
    int end=stat.lastIndexOf(')');
    if(end<0)return {};
    auto fields=stat.mid(end+2).split(' ');
    return fields.size()>19?fields[19]:QByteArray{};
}
QStringList command(qint64 pid) {
    QStringList result;
    for(auto arg:procFile(pid,"cmdline").split('\0')) if(!arg.isEmpty())result<<QString::fromLocal8Bit(arg);
    return result;
}
QList<qint64> pids() {
    QList<qint64> out;
    for(auto name:QDir("/proc").entryList(QDir::Dirs|QDir::NoDotAndDotDot)) {
        bool ok;auto pid=name.toLongLong(&ok);
        if(ok && pid!=::getpid()) out<<pid;
    }
    return out;
}
QDateTime parseLogTime(QString line) {
    // AutoFTP 2.1 getDate() uses "d MMM yyyy HH:mm:ss z" in GMT.
    static QRegularExpression actual(R"((\d{1,2} [A-Za-z]{3} \d{4} \d{2}:\d{2}:\d{2})\s+(?:GMT|UTC))");
    auto exact=actual.match(line);
    if(exact.hasMatch()){
        auto t=QLocale::c().toDateTime(exact.captured(1),"d MMM yyyy HH:mm:ss");
        t.setTimeSpec(Qt::UTC);return t;
    }
    // Accept other historic log formats as well.
    line=line.trimmed();
    static QRegularExpression iso(R"((\d{4}-\d{2}-\d{2})[ T](\d{2}:\d{2}:\d{2}))");
    auto m=iso.match(line);
    if(m.hasMatch()) return QDateTime::fromString(m.captured(1)+"T"+m.captured(2)+"Z",Qt::ISODate);
    static QRegularExpression java(R"(([A-Za-z]{3} [A-Za-z]{3}\s+\d{1,2} \d{2}:\d{2}:\d{2})\s+(?:GMT|UTC)\s+(\d{4}))");
    m=java.match(line);
    if(m.hasMatch()) {
        auto t=QLocale::c().toDateTime(m.captured(1).simplified()+" "+m.captured(2),"ddd MMM d HH:mm:ss yyyy");
        t.setTimeSpec(Qt::UTC);return t;
    }
    static QRegularExpression md(R"((\d{1,2}/\d{1,2}/\d{4})\s+(\d{2}:\d{2}:\d{2})\s*(?:GMT|UTC))");
    m=md.match(line);
    if(m.hasMatch()) {
        auto t=QDateTime::fromString(m.captured(1)+" "+m.captured(2),"M/d/yyyy HH:mm:ss");
        t.setTimeSpec(Qt::UTC);return t;
    }
    return {};
}
QString ping(const QString& addr) {
    QHostAddress ip;
    if(!ip.setAddress(addr))return "Not configured";
    QProcess p;p.start("ping",{"-n","-c","1","-W","1",addr});
    if(!p.waitForStarted(1000))return "Check unavailable";
    if(!p.waitForFinished(1800)){p.kill();p.waitForFinished();return "No response";}
    return p.exitCode()==0?"Reachable":"No response";
}
}
QList<ProcessIdentity> autoProcesses(const QJsonObject&s) {
    QList<ProcessIdentity> out;
    QString configured=expandPath(s.value("jar").toString());
    QString jarName=QFileInfo(configured).fileName();
    for(auto pid:pids()) {
        auto args=command(pid);
        if(args.isEmpty())continue;
        if(QFileInfo(args[0]).fileName()!="java")continue;
        int i=args.indexOf("-jar");
        if(i<0||i+1>=args.size())continue;
        auto name=QFileInfo(args[i+1]).fileName();
        if(name.compare(jarName,Qt::CaseInsensitive)!=0 && name.compare("AutoFTP.jar",Qt::CaseInsensitive)!=0)continue;
        auto start=startTime(pid);
        if(!start.isEmpty())out<<ProcessIdentity{pid,start,QFileInfo(QString("/proc/%1/cwd").arg(pid)).symLinkTarget()};
    }
    return out;
}
bool sameProcess(const ProcessIdentity&i){return i.pid>0&&!i.start.isEmpty()&&startTime(i.pid)==i.start;}
bool processNamed(const QString& name) {
    if(name.trimmed().isEmpty())return false;
    for(auto pid:pids()) {
        auto args=command(pid);
        // Compare individual executable basenames and Wine executable arguments.
        if(args.isEmpty())continue;
        for(auto arg:args.mid(0,3)) {
            auto base=arg; base.replace('\\','/');
            if(QFileInfo(base).fileName().contains(name,Qt::CaseInsensitive))return true;
        }
    }
    return false;
}
QMap<QString,QString> comMappings(const QString&prefix) {
    QDir dir(expandPath(prefix)+"/dosdevices");
    QMap<QString,QString> out;
    QRegularExpression rx("^com[0-9]+$",QRegularExpression::CaseInsensitiveOption);
    for(auto f:dir.entryInfoList(QDir::AllEntries|QDir::System|QDir::NoDotAndDotDot)) {
        if(rx.match(f.fileName()).hasMatch()&&f.isSymLink())out[f.fileName().toUpper()]=f.symLinkTarget();
    }
    return out;
}
QString deviceFor(const QJsonObject&s,const QString&com) {
    return comMappings(s.value("winePrefix").toString()).value(com.toUpper());
}
AutoStatus autoStatus(const QJsonObject&s) {
    AutoStatus a;a.processes=autoProcesses(s);
    QFile f(expandPath(s.value("autoLog").toString()));
    if(f.open(QIODevice::ReadOnly)) {
        a.logReadable=true;
        // Read-only file handle, bounded to 2 MiB, discard partial tail line.
        if(f.size()>2*1024*1024){f.seek(f.size()-2*1024*1024);f.readLine();}
        auto buf=f.readAll();int end=buf.lastIndexOf('\n');
        if(end>=0)buf.truncate(end+1); else buf.clear();
        QStringList raw,formatted;
        for(QString line:QString::fromUtf8(buf).split('\n',Qt::SkipEmptyParts)) {
            line=line.trimmed();raw<<line;
            auto t=parseLogTime(line);
            auto lower=line.toLower();
            if(lower.contains("dialing phonebook entry")) {
                a.phase="Connecting";a.lastAttempt=t;
                formatted<<"[Inferred from AutoFTP log] rasdial Iridium";
            }
            if(lower.contains("ppp connection successful")) {
                a.phase="PPP connected";a.lastConnection=t;a.errorStart={};a.lastError={};
            }
            if(lower.contains("login successful")) a.phase="FTP authenticated";
            if(lower.contains("attempting to upload"))a.phase="Uploading";
            if(lower.contains("successfully uploaded")){a.phase="Upload successful";a.lastUpload=t;a.errorStart={};a.lastError={};}
            if(lower.contains("unknown error")||lower.contains("unknown error has occured")) {
                if(!a.errorStart.isValid())a.errorStart=t;
                a.lastError=t;a.phase="Unknown error";
            }
            if(lower.contains("could not connect")||lower.contains("unable to connect"))a.phase="FTP connection failed";
            if(lower.contains("is now closed")) {
                formatted<<"[Inferred from AutoFTP log] rasdial /disconnect";
                a.phase="Disconnected";
            }
            if(lower.contains("was already closed")&&a.phase!="Unknown error")a.phase="Disconnected";
            formatted<<line;
        }
        while(raw.size()>300)raw.removeFirst();
        while(formatted.size()>300)formatted.removeFirst();
        a.raw=raw.join('\n');
        a.commands=formatted.join('\n');
    }
    for(const auto& iface:QNetworkInterface::allInterfaces()) {
        if(iface.name().startsWith("ppp") && iface.flags().testFlag(QNetworkInterface::IsUp)) {
            a.ppp=iface.name()+" up";break;
        }
    }
    if(a.ppp=="Unknown") a.ppp="No active PPP interface";
    return a;
}
QStringList rdpStatus(const QJsonObject&s) {
    QString role=readText("/etc/rdp-dual-role/role").trimmed();
    bool host=false,eth=false,rdpListen=false,rdpActive=false;
    for(const auto& iface:QNetworkInterface::allInterfaces()) {
        for(const auto& a:iface.addressEntries()) if(a.ip().toString()==s.value("hostIP").toString()) {
            host=true;eth=iface.flags().testFlag(QNetworkInterface::IsUp)&&iface.flags().testFlag(QNetworkInterface::IsRunning);
        }
    }
    for(auto path:{"/proc/net/tcp","/proc/net/tcp6"}) {
        for(QString line:readText(path).split('\n')){
            auto cols=line.simplified().split(' ');
            if(cols.size()>3&&cols[1].endsWith(":0D3D")) {
                rdpListen|=cols[3]=="0A";rdpActive|=cols[3]=="01";
            }
        }
    }
    QString shared=expandPath(s.value("sharedFolder").toString());
    QString sink="Unavailable";
    QProcess audio;audio.start("pactl",{"list","short","sinks"});
    if(audio.waitForFinished(1600)&&audio.exitCode()==0){
        QStringList names;
        for(auto line:audio.readAllStandardOutput().split('\n')){
            auto fields=line.simplified().split(' ');
            if(fields.size()>2&&fields[1].toLower().contains("xrdp"))names<<QString::fromUtf8(fields[1]+" "+fields.last());
        }
        sink=names.isEmpty()?"No local XRDP sink":names.join(", ");
    }else if(audio.state()!=QProcess::NotRunning){audio.kill();audio.waitForFinished(500);}
    return {role.isEmpty()?"Unknown":role,host?(eth?"Connected":"Host IP present; link down"):"Host IP not found",
        ping(s.value("piIP").toString()),ping(s.value("clientIP").toString()),
        rdpListen?"Listening (3389)":"Not detected",rdpActive?"TCP session active":"No active TCP session",
        shared.isEmpty()?"Not configured":QFileInfo(shared).isDir()?"Folder available":"Folder missing",
        processNamed("remmina")?"Running locally":"Not seen locally",sink};
}
bool startAuto(const QJsonObject&s,QString&error) {
    if(!autoProcesses(s).isEmpty()){error="AutoFTP is already running.";return false;}
    auto jar=expandPath(s.value("jar").toString()); auto java=expandPath(s.value("java").toString());
    if(!QFileInfo(jar).isFile()||!QFileInfo(java).isExecutable()) {error="Check the JAR and Java paths in Settings.";return false;}
    qint64 pid;
    if(!QProcess::startDetached(java,{"-jar",jar},QFileInfo(jar).absolutePath(),&pid)) {error="Failed to launch AutoFTP.";return false;}
    return true;
}
bool stopAuto(const QJsonObject&s,const ProcessIdentity&i,QString&error) {
    bool verified=false;
    for(const auto& p:autoProcesses(s))if(p.pid==i.pid&&p.start==i.start)verified=true;
    if(!verified||!sameProcess(i)){error="AutoFTP process changed. Refresh and try again.";return false;}
    if(::kill(pid_t(i.pid),SIGTERM)!=0){error=QString::fromLocal8Bit(strerror(errno));return false;}
    return true;
}
