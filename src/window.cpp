#include "window.h"
#include "visuals.h"
#include <QtConcurrent/QtConcurrentRun>
#include <QDateTime>
#include <QStorageInfo>
#include <QNetworkInterface>
#include <QSaveFile>
#include <QRegularExpression>
#include <QFileInfo>
#include <QSettings>
#include <QFile>
#include <QDir>
#include <QTextStream>
#include <QDropEvent>
#include <QSet>
#include <QUuid>
#include <QCloseEvent>
#include <QClipboard>
#include <QTextDocument>
#include <cmath>
#include <functional>
#include <algorithm>
namespace {
QPushButton* button(const QString& text,QLayout* layout,const std::function<void()>& action) {
    auto* b=new ActionButton(text);
    if(QStringList{"Calculate refill time","Save settings","Save note","Collect cruise files","Connect","Scan folders","Save entry"}.contains(text))
        b->setProperty("primary",true);
    layout->addWidget(b);QObject::connect(b,&QPushButton::clicked,b,action);return b;
}
QGroupBox* group(const QString& title,QVBoxLayout*& layout) {
    auto* g=new QGroupBox(title);layout=new QVBoxLayout(g);layout->setContentsMargins(12,10,12,10);layout->setSpacing(6);return g;
}
QTableWidget* table(const QStringList& headers,bool edit=false) {
    auto* t=new QTableWidget(0,headers.size());t->setHorizontalHeaderLabels(headers);
    t->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    t->verticalHeader()->hide();t->verticalHeader()->setDefaultSectionSize(29);
    t->setSelectionBehavior(QAbstractItemView::SelectRows);t->setSelectionMode(QAbstractItemView::SingleSelection);
    t->setAlternatingRowColors(true);
    if(!edit)t->setEditTriggers(QAbstractItemView::NoEditTriggers);
    return t;
}
void cell(QTableWidget*t,int row,int col,const QString& text) {
    t->setItem(row,col,new QTableWidgetItem(text));
}
QString at(QTableWidget*t,int r,int c) {return t->item(r,c)?t->item(r,c)->text():QString();}
void row(QTableWidget*t,const QStringList& values) {
    int r=t->rowCount();t->insertRow(r);for(int i=0;i<values.size();++i)cell(t,r,i,values[i]);
}
QLabel* label(const QString&text="",bool wrap=false) {
    auto* l=new QLabel(text);l->setWordWrap(wrap);l->setTextInteractionFlags(Qt::TextSelectableByMouse);return l;
}
QLabel* largeLabel(const QString&text="—") {
    auto*l=label(text);l->setObjectName("large");return l;
}
QString timeString(const QDateTime&t) {return t.isValid()?t.toUTC().toString("MMM dd  HH:mm:ss 'UTC'"):"—";}
QString duration(qint64 seconds) {
    if(seconds<0)return "Due";
    return QString("%1h %2m").arg(seconds/3600).arg((seconds%3600)/60,2,10,QChar('0'));
}
QString basisName(ax::Basis basis) {
    if(basis==ax::Basis::Latitude)return "Latitude (arcmin)";
    if(basis==ax::Basis::Longitude)return "Longitude (arcmin)";
    return "Distance (km)";
}
QDateTime dateTime(const QJsonValue& v) {return QDateTime::fromString(v.toString(),Qt::ISODate).toUTC();}
QString sectionName(const ax::Plan&p,int index) {
    if(index<0||index>=int(p.segments.size()))return "—";
    const auto&s=p.segments[index];
    return QString("%1 · %2 %3").arg(basisName(s.basis)).arg(s.spacing,0,'g',6)
        .arg(s.basis==ax::Basis::Distance?"km":"arcmin");
}
ax::Plan loadPlan(const QJsonObject&s) {
    ax::Plan p;p.forwardDirection=s.value("forwardDirection").toInt(1);
    for(auto v:s.value("plan").toArray()) {
        auto o=v.toObject();
        p.segments.push_back({o.value("boundaryAxis").toString()=="Latitude"?ax::Axis::Latitude:ax::Axis::Longitude,
            o.value("boundary").toDouble(),ax::Basis(o.value("basis").toInt()),o.value("spacing").toDouble(),
            o.value("latitudeCrossing").toInt(1)});
    }
    return p;
}
QDateTimeEdit* utcEdit() {
    auto* e=new QDateTimeEdit(QDateTime::currentDateTimeUtc());e->setTimeSpec(Qt::UTC);
    e->setDisplayFormat("yyyy-MM-dd HH:mm:ss");e->setCalendarPopup(true);return e;
}
QString safeName(QString s) {
    s.replace(QRegularExpression("[^A-Za-z0-9._ -]"),"_");s=s.trimmed();
    return (s.isEmpty()||s=="."||s=="..")?"Cruise":s.left(100);
}
bool writeText(const QString& path,const QString& contents) {
    QSaveFile f(path);if(!f.open(QIODevice::WriteOnly))return false;
    auto b=contents.toUtf8();return f.write(b)==b.size()&&f.commit();
}
QString notesExport(const QJsonArray& entries) {
    QStringList out;
    for(auto v:entries) {
        auto n=v.toObject();out<<n.value("time").toString()+"  "+n.value("text").toString();
    }
    return out.join("\n")+"\n";
}
QString deploymentCsv(const QJsonArray& entries) {
    QString s="utc,latitude,longitude,excluded\n";
    for(auto v:entries) {
        auto d=v.toObject();s+=QString("%1,%2,%3,%4\n").arg(d.value("time").toString())
            .arg(d.value("lat").toDouble(),0,'f',6).arg(d.value("lon").toDouble(),0,'f',6)
            .arg(d.value("excluded").toBool()?"yes":"no");
    }return s;
}
bool coordinate(QString input,bool lat,double& degrees) {
    input=input.trimmed().toUpper();
    bool neg=input.startsWith('-')||input.endsWith('W')||input.endsWith('S');
    if((lat&&(input.endsWith('E')||input.endsWith('W')))||(!lat&&(input.endsWith('N')||input.endsWith('S'))))return false;
    input.remove(QRegularExpression("[NSEW]$"));input=input.trimmed();
    bool ok;degrees=input.toDouble(&ok);
    if(ok){if(neg)degrees=-std::abs(degrees);}
    else {
        input.replace(QRegularExpression("[°'′\"″:]")," ");
        auto parts=input.simplified().split(' ');
        if(parts.size()!=2)return false;
        bool a,b;double d=parts[0].toDouble(&a),m=parts[1].toDouble(&b);
        if(!a||!b||m<0||m>=60)return false;
        degrees=(neg||d<0?-1:1)*(std::abs(d)+m/60.);
    }
    return std::isfinite(degrees)&&std::abs(degrees)<=(lat?90:180);
}
class ReorderTable:public QTableWidget {
public:
    std::function<void()> changed;
    explicit ReorderTable(const QStringList& headers):QTableWidget(0,headers.size()) {
        setHorizontalHeaderLabels(headers);horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        verticalHeader()->hide();verticalHeader()->setDefaultSectionSize(29);
        setSelectionBehavior(SelectRows);setSelectionMode(SingleSelection);setAlternatingRowColors(true);
        setDragEnabled(true);setAcceptDrops(true);setDropIndicatorShown(true);setDragDropMode(InternalMove);
        setDragDropOverwriteMode(false);
    }
    void moveRow(int from,int to) {
        if(from<0||to<0||from>=rowCount()||to>=rowCount()||from==to)return;
        QList<QTableWidgetItem*> items;
        QSignalBlocker block(this);
        for(int c=0;c<columnCount();++c)items<<takeItem(from,c);
        removeRow(from);insertRow(to);
        for(int c=0;c<items.size();++c)setItem(to,c,items[c]);
        selectRow(to);
        block.unblock();if(changed)changed();
    }
protected:
    void dropEvent(QDropEvent*e) override {
        if(e->source()!=this){e->ignore();return;}
        int from=currentRow(),to=rowAt(e->pos().y());
        if(to<0)to=rowCount()-1;
        moveRow(from,to);e->acceptProposedAction();
    }
};
}
MainWindow::MainWindow(Storage& storage):store(storage) {
    settings=store.settings();cruiseId=settings.value("cruiseId").toString();cruise=store.cruise(cruiseId);
    if(cruise.isEmpty()){
        cruiseId=QUuid::createUuid().toString(QUuid::WithoutBraces);
        cruise={{"name","Field records"},{"notes",QJsonArray{}},{"events",QJsonArray{}},{"drops",QJsonArray{}}};
        settings["cruiseId"]=cruiseId;
        QString error;
        if(!store.saveCruise(cruiseId,cruise,error)||!store.saveSettings(settings,error)){
            QMessageBox::critical(this,"Storage",error);std::exit(1);
        }
    }
    build();
    applyStyle();
    QSettings window("AX Buddy","Window");
    restoreGeometry(window.value("geometry").toByteArray());
    refreshDrops();refreshNotes();refreshClock();refreshCom();renderEstimate();
    connect(&tick,&QTimer::timeout,this,[this]{refreshClock();renderEstimate();refreshWarnings();});tick.start(1000);
    connect(&monitorTimer,&QTimer::timeout,this,[this]{refreshMonitor();refreshCom();});monitorTimer.start(5000);
    connect(&rdpTimer,&QTimer::timeout,this,[this]{refreshRdp();});rdpTimer.start(15000);
    connect(&autoWatcher,&QFutureWatcher<AutoStatus>::finished,this,[this]{
        checkedAt=QTime::currentTime().toString("HH:mm:ss");        autoState=autoWatcher.result();displayAuto();refreshWarnings();
    });
    connect(&rdpWatcher,&QFutureWatcher<QStringList>::finished,this,[this]{
        rdpAt=QTime::currentTime().toString("HH:mm:ss");        auto values=rdpWatcher.result();
        for(int i=0;i<values.size();++i){
            if(lastRdpStatus.size()==values.size()&&lastRdpStatus[i]!=values[i])event("AX-RDP "+at(rdpTable,i,0)+": "+values[i]);
            cell(rdpTable,i,1,values[i]);
            auto item=rdpTable->item(i,1);item->setToolTip(values[i]);
            bool ok=values[i]=="host"||values[i]=="client"||values[i].startsWith("Running")||
                values[i]=="TCP session active"||(values[i].contains("xrdp",Qt::CaseInsensitive)&&values[i].contains("RUNNING"));
            if(!rdpTable->isRowHidden(i)){item->setText("● "+values[i]);item->setData(Qt::UserRole,ok);
                item->setData(Qt::UserRole+1,values[i]=="Unknown"||values[i]=="Not configured"||values[i]=="none");
                item->setForeground(QColor(statusColor(settings.value("dark").toBool(),ok,item->data(Qt::UserRole+1).toBool())));}
        }
        lastRdpStatus=values;
    });
    refreshMonitor();refreshRdp();
    auto historyTimer=new QTimer(this);
    connect(historyTimer,&QTimer::timeout,this,[this]{pollHistory();});
    historyTimer->start(30000);pollHistory();
}
void MainWindow::build() {
    setWindowTitle("AX Buddy 0.2.2");resize(1260,680);setMinimumSize(950,580);
    auto shell=new QWidget;setCentralWidget(shell);
    auto outer=new QVBoxLayout(shell);outer->setContentsMargins(0,0,0,0);outer->setSpacing(0);
    auto banner=new QWidget;banner->setObjectName("banner");
    auto head=new QHBoxLayout(banner);head->setContentsMargins(14,4,16,4);
    auto logo=label();logo->setPixmap(qApp->windowIcon().pixmap(44,44));head->addWidget(logo);
    head->addWidget(label("<b style='font-size:19px'>AX Buddy</b><br><span style='font-size:10px'>FIELD OPERATIONS</span>"));
    head->addStretch();themeButton=button("Dark mode",head,[this]{
        auto s=settings;s["dark"]=!settings.value("dark").toBool();QString error;
        if(!store.saveSettings(s,error)){QMessageBox::warning(this,"Appearance",error);return;}
        settings=s;dark->setChecked(settings.value("dark").toBool());applyStyle();
    });
    themeButton->setObjectName("theme");
    outer->addWidget(banner);tabs=new NavigationTabs;outer->addWidget(tabs,1);
    tabs->addTab(dashboard(),"Dashboard");tabs->addTab(estimatorPage(),"Refill Estimator");
    tabs->addTab(diagnostics(),"Diagnostics");tabs->addTab(riderLog(),"Rider Log");
    tabs->addTab(cruiseFiles(),"Cruise Files");
    settingsPage=settingsWidget();tabs->addTab(settingsPage,"Settings");
    status=label();status->setTextFormat(Qt::RichText);statusBar()->addWidget(status,1);statusBar()->setSizeGripEnabled(false);
    connect(tabs,&QTabWidget::currentChanged,this,[this](int index){
        if(rebuilding)return;
        if(previousTab==2 && index!=2)unlock->setChecked(false);
        previousTab=index;
        if(index==3)refreshNotes();
    });
}
void MainWindow::applyStyle() {
    auto f=qApp->font();f.setPointSize(settings.value("fontSize").toInt(10));qApp->setFont(f);
    bool d=settings.value("dark").toBool();
    for(int r=0;r<rdpTable->rowCount();++r){
        auto item=rdpTable->item(r,1);
        if(item&&item->data(Qt::UserRole).isValid())
            item->setForeground(QColor(statusColor(d,item->data(Qt::UserRole).toBool(),item->data(Qt::UserRole+1).toBool())));
    }
    refreshCom();refreshClock();refreshWarnings();
    themeButton->setText(d?"Light mode":"Dark mode");
    auto palette=qApp->style()->standardPalette();
    palette.setColor(QPalette::Window,QColor(d?"#152331":"#edf3f7"));
    palette.setColor(QPalette::Base,QColor(d?"#223343":"#ffffff"));
    palette.setColor(QPalette::Text,QColor(d?"#e5edf5":"#223246"));qApp->setPalette(palette);
    QString bg=d?"#10161e":"#eef3f7",panel=d?"#1b232e":"#ffffff",fg=d?"#e6edf4":"#1b3146",edge=d?"#354453":"#ccd9e4";
    QString accent=d?"#65ddce":"#066d70", tint=d?"#203d43":"#dcf3f0";
    palette.setColor(QPalette::WindowText,QColor(fg));palette.setColor(QPalette::ButtonText,QColor(fg));
    palette.setColor(QPalette::Button,QColor(panel));palette.setColor(QPalette::Window,QColor(bg));
    palette.setColor(QPalette::Highlight,QColor("#11776f"));palette.setColor(QPalette::HighlightedText,Qt::white);
    qApp->setPalette(palette);
    tabs->setIconSize(QSize(18,18));
    for(int i=0;i<tabs->count();++i)tabs->setTabIcon(i,navIcon(i,QColor(accent)));
    setStyleSheet(QString(R"(
        QWidget {color:%3;}
        QMainWindow,QTabWidget::pane,QTabWidget QStackedWidget,QTabWidget QStackedWidget > QWidget {background:%1;border:0;}
        QWidget#banner {background:#10283d;} QWidget#banner QLabel {color:white;}
        QTabBar::tab {background:%2;padding:10px 13px;border-bottom:3px solid %4;}
        QTabBar::tab:selected {background:%6;color:%5;border-bottom:3px solid %5;font-weight:bold;}
        QTabBar::tab:hover {background:%6;}
        QGroupBox {background:%2;border:1px solid %4;border-radius:11px;margin:0;padding-top:23px;font-weight:bold;}
        QGroupBox::title {subcontrol-origin:padding;subcontrol-position:top left;left:13px;top:9px;color:%5;}
        QGroupBox:disabled,QGroupBox:disabled::title,QWidget:disabled {color:#83919f;}
        QLabel {font-weight:normal;background:transparent;color:%3;}
        QLabel#large {font: bold 29px 'DejaVu Sans Mono';}
        QLabel#result {font-size:17px;font-weight:bold;}
        QLabel#hint {color:%5;font-weight:bold;}
        QTableWidget,QLineEdit,QSpinBox,QDoubleSpinBox,QDateEdit,QDateTimeEdit,QComboBox,QPlainTextEdit,QListWidget {background:%2;border:1px solid %4;border-radius:5px;padding:3px;selection-background-color:#116f72;selection-color:white;}
        QTableWidget {alternate-background-color:%1;gridline-color:%4;}
        QHeaderView::section {background:%1;padding:4px;border:none;font-weight:bold;}
        QListWidget::item {padding:10px 6px;border-radius:4px;}
        QListWidget::item:selected {background:%6;color:%5;font-weight:bold;}
        QPushButton {background:%2;color:%3;border:1px solid %4;border-radius:6px;padding:5px 10px;}
        QPushButton[primary="true"] {background:#08766f;color:white;border-color:#08766f;}
        QPushButton:hover {background:%6;color:%5;border-color:%5;}
        QPushButton:focus,QLineEdit:focus,QPlainTextEdit:focus {border:1px solid %5;}
        QPushButton:pressed {background:#13596a;color:white;}
        QPushButton:disabled,QLabel:disabled,QCheckBox:disabled {color:#8996a3;background:%1;}
        QPushButton#theme {background:#10283d;color:white;border:1px solid #738da3;border-radius:14px;padding:6px 15px;}
        QPushButton#theme:hover {background:#22435b;}
        QPushButton#theme:focus {border:1px solid #6de5cc;}
        QPlainTextEdit#terminal {background:#0c1520;color:#cee2f2;font-family:monospace;padding:6px;}
        QStatusBar {background:%2;border-top:1px solid %4;padding:3px;}
        QStatusBar::item {border:none;}
    )").arg(bg,panel,fg,edge,accent,tint));

}
QWidget* MainWindow::dashboard() {
    auto* w=new QWidget;auto* grid=new QGridLayout(w);grid->setContentsMargins(10,5,10,5);grid->setSpacing(9);
    QVBoxLayout*l;
    auto* pc=group("PC Clock",l);auto* clock=new QHBoxLayout;l->addLayout(clock);
    auto* a=new QVBoxLayout;a->addWidget(label("UTC"));clockUtc=largeLabel();a->addWidget(clockUtc);clock->addLayout(a);
    auto* b=new QVBoxLayout;b->addWidget(label("PC local"));clockLocal=largeLabel();b->addWidget(clockLocal);clock->addLayout(b);
    clockDate=label();l->addWidget(clockDate);
    grid->addWidget(pc,0,0);
    auto* warnings=group("Warnings",l);warnLabel=label("No active warnings",true);l->addWidget(warnLabel);l->addStretch();grid->addWidget(warnings,0,1);
    auto* com=group("COM Port Assignments",l);comTable=table({"Equipment","COM","Linux device","Status"});
    for(int column:{0,1,3})comTable->horizontalHeader()->setSectionResizeMode(column,QHeaderView::ResizeToContents);
    l->addWidget(comTable);grid->addWidget(com,1,0);
    auto* rdp=group("AX-RDP",l);rdpTable=table({"Check","Status"});
    for(auto name:{"Laptop role","Ethernet / host IP","Raspberry Pi","Cabin laptop","XRDP port","Remote session","Shared folder","Remmina","XRDP audio"})row(rdpTable,{name,"Checking…"});
    l->addWidget(rdpTable);
    for(auto t:{comTable,rdpTable}){
        t->verticalHeader()->setMinimumSectionSize(17);t->verticalHeader()->setDefaultSectionSize(20);
    }
    for(int i:{1,2,3,4,6})rdpTable->hideRow(i);
    auto actions=new QHBoxLayout;l->addLayout(actions);
    button("Details",actions,[this]{
        QString info="Local checks at "+rdpAt;
        for(int i=0;i<rdpTable->rowCount();++i)info+="<br>"+at(rdpTable,i,0)+": "+at(rdpTable,i,1).toHtmlEscaped();
        QMessageBox::information(this,"AX-RDP",info);
    });
    button("Switch role",actions,[this]{
        QString current=readText("/etc/rdp-dual-role/role").trimmed();
        QString target=current=="host"?"client":"host";
        if((current!="host"&&current!="client")||!QFileInfo("/usr/local/bin/rdp-role").isExecutable()){
            QMessageBox::warning(this,"AX-RDP","Verify AX-RDP installation and current role first.");return;
        }
        if(QMessageBox::warning(this,"Switch local laptop role",
           "Switch from "+current+" to "+target+"? This may disconnect remote access. Use the local laptop. Authentication will open in a terminal.",
           QMessageBox::Yes|QMessageBox::Cancel,QMessageBox::Cancel)!=QMessageBox::Yes)return;
        if(!QProcess::startDetached("xfce4-terminal",{"--hold","-x","sudo","/usr/local/bin/rdp-role",target}))
            QMessageBox::warning(this,"AX-RDP","Could not open XFCE Terminal.");
    });
    button("Export diagnostics",actions,[this]{
        auto path=QFileDialog::getSaveFileName(this,"Save diagnostic report","AX-Buddy-diagnostics.txt");
        if(path.isEmpty())return;
        QString report="AX Buddy 0.2.2  "+utcNow()+"\n"+status->text()+"\n"+autoInfo->text()+"\n"+warnLabel->text()+"\n";
        for(auto t:{comTable,rdpTable})for(int r=0;r<t->rowCount();++r){
            for(int c=0;c<t->columnCount();++c)report+=at(t,r,c)+"  ";
            report+="\n";
        }
        if(!writeText(path,report))QMessageBox::warning(this,"Report","Could not write report.");
    });
    grid->addWidget(rdp,2,0);
    auto* ftp=group("AutoFTP / Transmission",l);autoInfo=label("Checking process and log…",true);l->addWidget(autoInfo);
    auto* controls=new QHBoxLayout;l->addLayout(controls);
    autoStart=button("Start AutoFTP",controls,[this]{
        QString error;if(!startAuto(settings,error))QMessageBox::warning(this,"AutoFTP",error);
        else event("AutoFTP start requested by rider.");
        refreshMonitor();
    });
    autoStop=button("Stop AutoFTP",controls,[this]{
        if(autoState.processes.size()!=1)return;
        auto pid=autoState.processes.first();
        if(QMessageBox::question(this,"Stop AutoFTP","Stop the AutoFTP process? An active upload may be interrupted.")!=QMessageBox::Yes)return;
        QString error;if(!stopAuto(settings,pid,error))QMessageBox::warning(this,"AutoFTP",error);
        else event("AutoFTP stop requested by rider.");
        refreshMonitor();
    });
    autoStart->setEnabled(false);autoStop->setEnabled(false);controls->addStretch();
    rawLog=new QCheckBox("Raw log");controls->addWidget(rawLog);
    connect(rawLog,&QCheckBox::toggled,this,[this]{clearedAutoText.clear();displayAuto();});
    autoOutput=new QPlainTextEdit;autoOutput->setReadOnly(true);autoOutput->setObjectName("terminal");l->addWidget(autoOutput,1);
    new TransmissionColors(autoOutput->document());
    auto* logControls=new QHBoxLayout;l->addLayout(logControls);
    auto* pause=button("Pause",logControls,[]{});pause->setCheckable(true);
    connect(pause,&QPushButton::toggled,this,[this,pause](bool on){autoPaused=on;pause->setText(on?"Resume":"Pause");if(!on)displayAuto();});
    button("Clear display",logControls,[this]{clearedAutoText=rawLog->isChecked()?autoState.raw:autoState.commands;autoOutput->clear();});
    button("Copy",logControls,[this]{QApplication::clipboard()->setText(autoOutput->toPlainText());});
    button("Save",logControls,[this]{auto p=QFileDialog::getSaveFileName(this,"Save displayed AutoFTP log","AutoFTP_Log.txt");
        if(!p.isEmpty()&&!writeText(p,autoOutput->toPlainText()))QMessageBox::warning(this,"Save log","Could not save output.");});
    grid->addWidget(ftp,1,1);
    auto* rider=group("Quick Rider Note",l);quickNote=new QPlainTextEdit;quickNote->setPlaceholderText("Enter a cruise note…");l->addWidget(quickNote);
    auto* qbuttons=new QHBoxLayout;l->addLayout(qbuttons);qbuttons->addStretch();
    button("Save note",qbuttons,[this]{if(requireCruise()&&!quickNote->toPlainText().trimmed().isEmpty()){
        addNote(quickNote->toPlainText(),QDateTime::currentDateTimeUtc());quickNote->clear();}});
    button("View log",qbuttons,[this]{tabs->setCurrentIndex(3);});
    auto* help=label("Notes use UTC. Event times can be edited in Rider Log.",true);l->addWidget(help);
    grid->addWidget(rider,2,1);
    grid->setColumnStretch(0,43);grid->setColumnStretch(1,57);
    grid->setRowStretch(1,10);grid->setRowStretch(2,9);quickNote->setMinimumHeight(45);
    return w;
}
void MainWindow::refreshClock() {
    auto now=QDateTime::currentDateTime();clockUtc->setText(now.toUTC().toString("HH:mm:ss"));clockLocal->setText(now.toString("HH:mm:ss"));
    clockDate->setText(now.toUTC().toString("ddd, MMM d yyyy")+" · "+now.timeZoneAbbreviation());
    auto dot=[this](bool ok,bool unknown=false){
        return QString("<span style='color:%1'>●</span> ").arg(statusColor(settings.value("dark").toBool(),ok,unknown));
    };
    status->setText(dot(amverseasDetected)+(amverseasDetected?"AMVERSEAS detected":"AMVERSEAS not detected")+
        " &nbsp; &nbsp; "+dot(autoState.processes.size()==1,checkedAt=="pending")+"AutoFTP "+(checkedAt=="pending"?"checking":autoState.processes.isEmpty()?"stopped":autoState.processes.size()==1?"running":"multiple")+
        " · "+checkedAt+" &nbsp; &nbsp; AX-RDP checked "+rdpAt+" local &nbsp; &nbsp; "+
        QString::number(QStorageInfo(store.directory()).bytesAvailable()/1073741824)+" GB free &nbsp; &nbsp; "+
        (lastWarnings.isEmpty()?dot(true):QString("<span style='color:#d39a24'>●</span> "))+QString::number(lastWarnings.size())+" warnings");

}
void MainWindow::refreshCom() {
    auto mappings=comMappings(settings.value("winePrefix").toString());auto entries=settings.value("equipment").toArray();
    comTable->setRowCount(0);
    for(auto v:entries) {
        auto e=v.toObject();auto c=e.value("com").toString().toUpper();auto path=mappings.value(c);
        QString stat=path.isEmpty()?"Unmapped":QFileInfo::exists(path)?"Device present":"Disconnected";
        QStringList aliases;for(auto it=mappings.begin();it!=mappings.end();++it)if(!path.isEmpty()&&it.value()==path&&it.key()!=c)aliases<<it.key();
        if(!aliases.isEmpty())stat+=" · "+aliases.join(", ");
        QString name=e.value("name").toString();
        QString key=path+" | "+stat;
        if(previousComStatus.contains(name)&&previousComStatus.value(name)!=key)event(name+" serial mapping: "+key);
        previousComStatus[name]=key;
        row(comTable,{name,c,path.isEmpty()?"—":path,stat});
        auto item=comTable->item(comTable->rowCount()-1,3);
        item->setText("● "+stat.section(" · ",0,0));item->setToolTip(stat);
        comTable->item(comTable->rowCount()-1,2)->setToolTip(path);
        item->setForeground(QColor(statusColor(settings.value("dark").toBool(),stat.startsWith("Device present"))));
    }
}
void MainWindow::refreshMonitor() {
    amverseasDetected=processNamed(settings.value("amverseasMatch").toString());
    if(!autoWatcher.isRunning())autoWatcher.setFuture(QtConcurrent::run([s=settings]{return autoStatus(s);}));
}
void MainWindow::refreshRdp() {
    if(!rdpWatcher.isRunning())rdpWatcher.setFuture(QtConcurrent::run([s=settings]{return rdpStatus(s);}));
}
void MainWindow::displayAuto() {
    const auto&a=autoState;
    QString run=a.processes.isEmpty()?"Stopped":a.processes.size()==1?"Running (PID "+QString::number(a.processes.first().pid)+")":"Multiple processes detected";
    if(!lastAutoProcess.isEmpty()&&lastAutoProcess!=run)event("AutoFTP process: "+run);
    lastAutoProcess=run;
    autoInfo->setText(run+" · "+a.ppp+" · "+(a.logReadable?a.phase:"Log unavailable")+
        "\nLast connection: "+timeString(a.lastConnection)+"   |   Last upload: "+timeString(a.lastUpload));
    autoStart->setEnabled(a.processes.isEmpty());autoStop->setEnabled(a.processes.size()==1);
    if(autoPaused)return;
    QString text=rawLog->isChecked()?a.raw:a.commands;
    if(!clearedAutoText.isEmpty()&&text.startsWith(clearedAutoText))text=text.mid(clearedAutoText.size()).trimmed();
    if(autoOutput->toPlainText()!=text){
        autoOutput->setPlainText(text);autoOutput->verticalScrollBar()->setValue(autoOutput->verticalScrollBar()->maximum());
    }
}
void MainWindow::refreshWarnings() {
    QStringList warnings;
    auto now=QDateTime::currentDateTimeUtc();
    if(autoState.processes.size()>1)warnings<<"AutoFTP — multiple processes detected";
    if(!autoState.processes.isEmpty()&&autoState.errorStart.isValid()&&
        autoState.errorStart.secsTo(now)>=settings.value("autoThreshold").toInt()*60 &&
        autoState.lastError.isValid() && autoState.lastError>autoState.errorStart &&
        autoState.lastError.secsTo(now)>=0 && autoState.lastError.secsTo(now)<=30*60)
        warnings<<"AutoFTP — Unknown Error · "+duration(autoState.errorStart.secsTo(now))+" since first error";
    if(estimate.error.empty()&&estimateAt.isValid()) {
        auto plan=loadPlan(settings);
        for(auto t:estimate.transitions) {
            qint64 seconds=now.secsTo(QDateTime::fromSecsSinceEpoch(t.utc,Qt::UTC));
            if(seconds>=0&&seconds<=settings.value("transitionLead").toInt()*60) {
                warnings<<"Drop Plan Transition · "+timeString(QDateTime::fromSecsSinceEpoch(t.utc,Qt::UTC))+
                    "\n"+sectionName(plan,t.from)+" → "+sectionName(plan,t.to);break;
            }
        }
    }
    warnLabel->setText(warnings.isEmpty()?"No active warnings":warnings.join("\n\n"));
    warnLabel->setStyleSheet(QString("color:%1;font-weight:bold;").arg(warnings.isEmpty()?statusColor(settings.value("dark").toBool(),true):QString("#cc9022")));
    for(const auto&w:warnings) {
        QString key=w.section(" · ",0,0);
        bool found=false;for(const auto&old:lastWarnings)if(old.section(" · ",0,0)==key)found=true;
        if(!found)event("Warning: "+w);
    }
    for(const auto&old:lastWarnings) {
        QString key=old.section(" · ",0,0);bool found=false;
        for(const auto&w:warnings)if(w.section(" · ",0,0)==key)found=true;
        if(!found)event("Warning cleared: "+key);
    }
    lastWarnings=warnings;
}
bool MainWindow::persist() {
    if(cruiseId.isEmpty())return false;
    QString error;
    if(!store.saveCruise(cruiseId,cruise,error)){QMessageBox::critical(this,"Save failed",error);return false;}return true;
}
bool MainWindow::requireCruise() {
    if(!cruiseId.isEmpty())return true;
    QMessageBox::information(this,"Cruise","Create or select a cruise in Settings → General.");
    tabs->setCurrentIndex(5);return false;
}
void MainWindow::event(QString message) {
    if(cruiseId.isEmpty())return;
    auto events=cruise.value("events").toArray();events.prepend(QJsonObject{{"time",utcNow()},{"text",message}});
    cruise["events"]=events;persist();if(noteMode&&noteMode->currentIndex()==1)refreshNotes();
}
QWidget* MainWindow::estimatorPage() {
    auto*w=new QWidget;auto*g=new QGridLayout(w);g->setContentsMargins(10,5,10,5);QVBoxLayout*l;
    auto* inputs=group("Deployment Information",l);auto* form=new QFormLayout;l->addLayout(form);
    probes=new QSpinBox;probes->setRange(0,100);probes->setValue(cruise.value("probes").toInt(8));form->addRow("Probes remaining",probes);
    nextMinutes=new QDoubleSpinBox;nextMinutes->setRange(0,10080);nextMinutes->setDecimals(1);nextMinutes->setSuffix(" min");
    nextMinutes->setValue(cruise.value("nextMinutes").toDouble());form->addRow("Time until next launch",nextMinutes);
    direction=new QComboBox;direction->addItems({"Automatic","Eastbound","Westbound"});form->addRow("Travel direction",direction);
    auto* recalc=new QHBoxLayout;l->addLayout(recalc);recalc->addStretch();
    button("Calculate refill time",recalc,[this]{calculate();});
    connect(probes,QOverload<int>::of(&QSpinBox::valueChanged),this,[this]{estimateAt={};projectTable->setRowCount(0);refill->setText("Update calculation");refreshWarnings();});
    connect(nextMinutes,QOverload<double>::of(&QDoubleSpinBox::valueChanged),this,[this]{estimateAt={};projectTable->setRowCount(0);refill->setText("Update calculation");refreshWarnings();});
    connect(direction,QOverload<int>::of(&QComboBox::currentIndexChanged),this,[this]{estimateAt={};projectTable->setRowCount(0);refill->setText("Update calculation");refreshWarnings();});
    g->addWidget(inputs,0,0);
    auto* history=group("Recent Deployments",l);
    historyStatus=label("Checking history…",true);l->addWidget(historyStatus);historyStatus->setObjectName("hint");
    auto* reorder=new ReorderTable({"UTC time","Latitude","Longitude","Exclude","Used"});dropTable=reorder;
    reorder->changed=[this]{saveDropOrder();};
    connect(dropTable,&QTableWidget::itemChanged,this,[this](QTableWidgetItem*){if(!updatingDrops)saveDropOrder();});
    l->addWidget(dropTable,1);
    auto* moves=new QHBoxLayout;l->addLayout(moves);
    button("↑",moves,[this,reorder]{reorder->moveRow(dropTable->currentRow(),dropTable->currentRow()-1);});
    button("↓",moves,[this,reorder]{reorder->moveRow(dropTable->currentRow(),dropTable->currentRow()+1);});
    button("Reverse order",moves,[this]{auto a=cruise.value("drops").toArray();QJsonArray r;
        for(int i=a.size()-1;i>=0;--i)r.append(a[i]);
        cruise["drops"]=r;persist();refreshDrops();estimateAt={};calculate(false);});
    button("Remove row",moves,[this]{int i=dropTable->currentRow();if(i<0)return;auto a=cruise.value("drops").toArray();
        a.removeAt(i);cruise["drops"]=a;persist();refreshDrops();estimateAt={};calculate(false);});
    moves->addStretch();button("Clear all",moves,[this]{
        if(QMessageBox::question(this,"Clear deployments","Clear this cruise's AX Buddy deployment history?")!=QMessageBox::Yes)return;
        cruise["drops"]=QJsonArray{};cruise["cutoff"]=utcNow();persist();refreshDrops();estimateAt={};calculate(false);
    });
    auto* fields=new QGridLayout;l->addLayout(fields);
    dropTime=utcEdit();dropLat=new QLineEdit;dropLat->setPlaceholderText("25.1234 N");dropLon=new QLineEdit;dropLon->setPlaceholderText("79 30.0 W");
    fields->addWidget(label("UTC timestamp"),0,0);fields->addWidget(label("Latitude"),0,1);fields->addWidget(label("Longitude"),0,2);
    fields->addWidget(dropTime,1,0);fields->addWidget(dropLat,1,1);fields->addWidget(dropLon,1,2);
    auto* add=new ActionButton("Add drop");fields->addWidget(add,1,3);connect(add,&QPushButton::clicked,this,[this]{addDrop();});
    g->addWidget(history,1,0,2,1);
    auto* result=group("Refill forecast",l);
    reserveInfo=label();reserveInfo->setObjectName("hint");l->addWidget(reserveInfo);
    refill=label("Recommended refill  —",true);emptyTime=label("Empty  —",true);
    for(auto item:{refill,emptyTime}){item->setObjectName("result");l->addWidget(item);}
    transition=label("Drop Plan Transition: —",true);l->addWidget(transition);g->addWidget(result,0,1);
    auto* movement=group("Calculated Navigation",l);motion=label("Awaiting valid deployment history.",true);l->addWidget(motion);g->addWidget(movement,1,1);
    auto* projected=group("Projected Remaining Deployments",l);
    projectTable=table({"Probe","Time (UTC)","Method / spacing","Latitude","Longitude"});l->addWidget(projectTable);
    g->addWidget(projected,2,1);g->setColumnStretch(0,1);g->setColumnStretch(1,1);g->setRowStretch(2,1);
    return w;
}
void MainWindow::addDrop() {
    if(!requireCruise())return;
    double lat,lon;
    if(!coordinate(dropLat->text(),true,lat)||!coordinate(dropLon->text(),false,lon)) {
        QMessageBox::warning(this,"Deployment","Enter valid signed decimal coordinates or degrees and minutes.");return;
    }
    auto t=dropTime->dateTime().toUTC();auto a=cruise.value("drops").toArray();
    if(t>QDateTime::currentDateTimeUtc()){QMessageBox::warning(this,"Deployment","Deployment cannot be in the future.");return;}
    for(auto v:a)if(dateTime(v.toObject().value("time"))==t){QMessageBox::warning(this,"Deployment","This timestamp is already in the history.");return;}
    a.prepend(QJsonObject{{"time",t.toString(Qt::ISODate)},{"lat",lat},{"lon",lon},{"excluded",false}});
    cruise["drops"]=a;persist();refreshDrops();dropLat->clear();dropLon->clear();dropTime->setDateTime(QDateTime::currentDateTimeUtc());
    estimateAt={};calculate(false);
    statusBar()->showMessage("Deployment saved. Confirm remaining probes and minutes until next launch, then Calculate.",9000);
}
void MainWindow::refreshDrops() {
    updatingDrops=true;QSignalBlocker b(dropTable);dropTable->setRowCount(0);
    for(auto v:cruise.value("drops").toArray()) {
        auto d=v.toObject();
        row(dropTable,{d.value("time").toString(),QString::number(d.value("lat").toDouble(),'f',6),
            QString::number(d.value("lon").toDouble(),'f',6),"","—"});
        int r=dropTable->rowCount()-1;auto* check=dropTable->item(r,3);
        check->setFlags(Qt::ItemIsSelectable|Qt::ItemIsEnabled|Qt::ItemIsUserCheckable|Qt::ItemIsDragEnabled);
        check->setCheckState(d.value("excluded").toBool()?Qt::Checked:Qt::Unchecked);
        dropTable->item(r,4)->setFlags(Qt::ItemIsEnabled|Qt::ItemIsSelectable);
    }
    updatingDrops=false;
}
void MainWindow::saveDropOrder() {
    if(updatingDrops||cruiseId.isEmpty())return;
    QJsonArray drops;
    for(int r=0;r<dropTable->rowCount();++r) {
        auto t=QDateTime::fromString(at(dropTable,r,0),Qt::ISODate);
        double lat,lon;
        if(!t.isValid()||!coordinate(at(dropTable,r,1),true,lat)||!coordinate(at(dropTable,r,2),false,lon)) {
            motion->setText("Invalid deployment entry. Correct the edited row.");estimateAt={};estimate.error="Invalid deployment entry.";projectTable->setRowCount(0);renderEstimate();refreshWarnings();return;
        }
        if(t.timeSpec()==Qt::LocalTime)t.setTimeSpec(Qt::UTC);
        drops.append(QJsonObject{{"time",t.toUTC().toString(Qt::ISODate)},{"lat",lat},{"lon",lon},
            {"excluded",dropTable->item(r,3)->checkState()==Qt::Checked}});
    }
    cruise["drops"]=drops;persist();estimateAt={};calculate(false);
}
void MainWindow::calculate(bool resetCountdown) {
    if(resetCountdown&&!requireCruise())return;
    if(resetCountdown){
        for(int r=0;r<dropTable->rowCount();++r){
            double lat,lon;
            if(!QDateTime::fromString(at(dropTable,r,0),Qt::ISODate).isValid()||
                !coordinate(at(dropTable,r,1),true,lat)||!coordinate(at(dropTable,r,2),false,lon)){
                refill->setText("Correct the invalid deployment row.");return;
            }
        }
    }
    auto p=loadPlan(settings);std::vector<ax::Drop> d;auto now=QDateTime::currentDateTimeUtc();
    for(auto v:cruise.value("drops").toArray()) {
        auto o=v.toObject();auto t=dateTime(o.value("time"));
        d.push_back({{o.value("lat").toDouble(),o.value("lon").toDouble()},t.isValid()?t.toSecsSinceEpoch():0,o.value("excluded").toBool()});
    }
    estimate=ax::estimate(d,p,now.toSecsSinceEpoch(),probes->value(),nextMinutes->value(),
        settings.value("sampleCount").toInt(),settings.value("spacingThreshold").toInt(),
        direction->currentIndex()==0?0:direction->currentIndex()==1?1:-1);
    if(resetCountdown){
        cruise["probes"]=probes->value();cruise["nextMinutes"]=nextMinutes->value();persist();
    }
    if(resetCountdown&&estimate.error.empty()){
        estimateAt=now;cruise["probes"]=probes->value();cruise["nextMinutes"]=nextMinutes->value();cruise["calculated"]=now.toString(Qt::ISODate);persist();
    } else if(!resetCountdown)estimateAt={};
    QSignalBlocker block(dropTable);updatingDrops=true;
    for(int r=0;r<dropTable->rowCount();++r){
        cell(dropTable,r,4,r<int(estimate.used.size())&&estimate.used[r]?"Included":"—");
        dropTable->item(r,4)->setFlags(Qt::ItemIsEnabled|Qt::ItemIsSelectable);
    }
    updatingDrops=false;
    if(!estimate.error.empty())motion->setText(QString::fromStdString(estimate.error));
    else motion->setText(QString("%1 kn average   ·   %2° course   ·   %3\nSpeed range: %4–%5 kn    ·    %6 of %7 deployments used\n%8")
        .arg(estimate.speedKnots,0,'f',1).arg(estimate.course,0,'f',0)
        .arg(estimate.direction>0?"Eastbound":"Westbound").arg(estimate.minSpeed,0,'f',1).arg(estimate.maxSpeed,0,'f',1)
        .arg(estimate.samples).arg(estimate.considered).arg(QString::fromStdString(estimate.warning)));
    projectTable->setRowCount(0);
    if(estimateAt.isValid())for(int i=0;i<int(estimate.drops.size());++i) {
        auto x=estimate.drops[i];row(projectTable,{QString::number(i+1),timeString(QDateTime::fromSecsSinceEpoch(x.utc,Qt::UTC)),
            sectionName(p,x.segment),QString::number(x.position.lat,'f',4),QString::number(x.position.lon,'f',4)});
    }
    renderEstimate();refreshWarnings();
}
void MainWindow::renderEstimate() {
    int reserve=settings.value("reserve").toInt();
    reserveInfo->setText(reserve==0?"Refill when empty":QString("Refill with %1 probe%2 remaining").arg(reserve).arg(reserve==1?"":"s"));
    emptyTime->setText("Empty  —");
    if(!estimateAt.isValid()) {
        refill->setText(!estimate.error.empty()?QString::fromStdString(estimate.error):"Recommended refill  —  Calculate to update");
        transition->setText("Drop Plan Transition: —");return;
    }
    auto now=QDateTime::currentDateTimeUtc();auto p=loadPlan(settings);
    if(probes->value()==0){refill->setText("Refill due now");emptyTime->setText("Empty  ·  0 remaining");}
    else if(int(estimate.drops.size())!=probes->value()){refill->setText("Projection incomplete");}
    else {
        auto end=QDateTime::fromSecsSinceEpoch(estimate.drops.back().utc,Qt::UTC);
        int index=probes->value()-settings.value("reserve").toInt()-1;
        auto target=index<0?now:QDateTime::fromSecsSinceEpoch(estimate.drops.at(index).utc,Qt::UTC);
        refill->setText("Recommended refill  ·  "+(target<=now?QString("Due now"):duration(now.secsTo(target))+" · "+timeString(target)));
        emptyTime->setText("Empty  ·  "+duration(now.secsTo(end))+" · "+timeString(end));

    }
    QString text="Drop Plan Transition: no upcoming boundary predicted";
    for(auto t:estimate.transitions)if(t.utc>=now.toSecsSinceEpoch()) {
        text="Drop Plan Transition · "+timeString(QDateTime::fromSecsSinceEpoch(t.utc,Qt::UTC))+
            "\n"+sectionName(p,t.from)+" → "+sectionName(p,t.to);break;
    }
    transition->setText(text);
}
QWidget* MainWindow::diagnostics() {
    auto*w=new QWidget;auto*g=new QGridLayout(w);g->setContentsMargins(10,5,10,5);QVBoxLayout*l;
    unlock=new DiagnosticSwitch;g->addWidget(unlock,0,0);
    diagStatus=label("Diagnostics locked",true);g->addWidget(diagStatus,0,1);
    connect(unlock,&QCheckBox::toggled,this,[this,w](bool enabled){
        if(enabled&&QMessageBox::question(this,"Enable diagnostics","Confirm AMVERSEAS is closed before accessing serial ports.",
                QMessageBox::Yes|QMessageBox::Cancel,QMessageBox::Cancel)!=QMessageBox::Yes){
            unlock->setChecked(false);return;
        }
        if(enabled){diagnosticConfirmed=true;refreshSerialDevices();diagStatus->setText("AMVERSEAS closure confirmed");}
        else stopDiagnostics();
        for(auto box:w->findChildren<QGroupBox*>())box->setEnabled(enabled);
    });
    auto* connection=group("Serial Connection",l);auto*f=new QFormLayout;l->addLayout(f);
    preset=new QComboBox;preset->addItems({"Manual","GPS","Weather Station"});f->addRow("Preset",preset);
    serialDevice=new QComboBox;serialDevice->setEditable(false);f->addRow("COM / Linux device",serialDevice);
    baud=new QComboBox;baud->setEditable(true);baud->addItems({"4800","9600","19200","38400","57600","115200"});f->addRow("Baud",baud);
    bits=new QComboBox;bits->addItems({"8","7","6","5"});f->addRow("Data bits",bits);
    parity=new QComboBox;parity->addItems({"None","Even","Odd"});f->addRow("Parity",parity);
    stopBits=new QComboBox;stopBits->addItems({"1","2"});f->addRow("Stop bits",stopBits);
    auto* con=new QHBoxLayout;l->addLayout(con);
    button("Refresh",con,[this]{refreshSerialDevices();});
    button("Connect",con,[this]{if(!scanning&&diagnosticConfirmed){bool ok;int rate=baud->currentText().toInt(&ok);
        if(!ok||rate<=0||!openSerial(serialDevice->currentData().toString(),rate,false))
            diagStatus->setText("Connection failed: "+serial.errorString());}});
    button("Disconnect",con,[this]{scanning=false;scanTimer.stop();serial.close();diagStatus->setText("Disconnected");});
    connect(preset,QOverload<int>::of(&QComboBox::currentIndexChanged),this,[this]{setSerialPreset();});
    g->addWidget(connection,1,0);
    auto* scanner=group("Port / Baud Rate Scanner",l);scanPorts=new QComboBox;l->addWidget(scanPorts);
    auto* rates=new QGridLayout;l->addLayout(rates);
    int ix=0;for(auto r:{"4800","9600","19200","38400","57600","115200"}){
        auto*c=new QCheckBox(r);c->setChecked(true);baudChecks<<c;rates->addWidget(c,ix/3,ix%3);++ix;}
    auto* scanButtons=new QHBoxLayout;l->addLayout(scanButtons);button("Start scan",scanButtons,[this]{startScan();});
    button("Stop scan",scanButtons,[this]{scanning=false;scanTimer.stop();serial.close();diagStatus->setText("Scan stopped.");});
    l->addWidget(label("Receive-only scan. Transmission port is unavailable while AutoFTP is running.",true));
    g->addWidget(scanner,2,0);
    auto* results=group("Scan Results",l);scanResults=table({"Port","Baud","Result"});l->addWidget(scanResults);
    connect(scanResults,&QTableWidget::cellDoubleClicked,this,[this](int r,int){
        int index=serialDevice->findData(at(scanResults,r,0));if(index>=0)serialDevice->setCurrentIndex(index);
        baud->setCurrentText(at(scanResults,r,1));});
    g->addWidget(results,1,1);
    auto* monitor=group("Serial Monitor",l);auto* opts=new QHBoxLayout;l->addLayout(opts);
    hexView=new QCheckBox("HEX");timestamps=new QCheckBox("Timestamps");timestamps->setChecked(true);
    serialPause=new QCheckBox("Pause");opts->addWidget(hexView);opts->addWidget(timestamps);opts->addWidget(serialPause);opts->addStretch();
    serialOutput=new QPlainTextEdit;serialOutput->setReadOnly(true);serialOutput->setObjectName("terminal");serialOutput->document()->setMaximumBlockCount(5000);l->addWidget(serialOutput);
    auto* edit=new QHBoxLayout;l->addLayout(edit);button("Clear",edit,[this]{serialOutput->clear();});
    button("Copy",edit,[this]{QApplication::clipboard()->setText(serialOutput->toPlainText());});
    button("Save",edit,[this]{auto p=QFileDialog::getSaveFileName(this,"Save serial output","Serial.txt");if(!p.isEmpty()&&!writeText(p,serialOutput->toPlainText()))QMessageBox::warning(this,"Serial","Save failed.");});
    g->addWidget(monitor,2,1);g->setColumnStretch(0,36);g->setColumnStretch(1,64);g->setRowStretch(2,1);
    scanTimer.setSingleShot(true);connect(&scanTimer,&QTimer::timeout,this,[this]{endScanJob();});
    connect(&serial,&QSerialPort::readyRead,this,[this]{
        auto b=serial.readAll();
        if(scanning){if(scanData.size()<65536)scanData+=b;return;}
        if(serialPause->isChecked())return;
        QString text=hexView->isChecked()?QString::fromLatin1(b.toHex(' ')):QString::fromLatin1(b);
        if(timestamps->isChecked())text=QDateTime::currentDateTimeUtc().toString("[HH:mm:ss.zzz] ")+text;
        auto cursor=serialOutput->textCursor();cursor.movePosition(QTextCursor::End);cursor.insertText(text);
        serialOutput->setTextCursor(cursor);serialOutput->ensureCursorVisible();
    });
    connect(&serial,&QSerialPort::errorOccurred,this,[this](QSerialPort::SerialPortError e){
        if(e==QSerialPort::ResourceError){diagStatus->setText("Serial device disconnected");serial.close();}
    });
    for(auto box:w->findChildren<QGroupBox*>())box->setEnabled(false);
    return w;
}
void MainWindow::refreshSerialDevices() {
    auto prior=serialDevice->currentData().toString();serialDevice->clear();scanPorts->clear();scanPorts->addItem("All available serial devices");
    QMap<QString,QStringList> devices;auto maps=comMappings(settings.value("winePrefix").toString());
    for(auto it=maps.begin();it!=maps.end();++it)if(QFileInfo::exists(it.value()))devices[it.value()]<<it.key();
    for(auto name:QDir("/dev").entryList({"ttyUSB*","ttyACM*"},QDir::System|QDir::Files))if(!devices.contains("/dev/"+name))devices["/dev/"+name]=QStringList{};
    for(auto it=devices.begin();it!=devices.end();++it) {
        auto text=(it.value().isEmpty()?QString():it.value().join(", ")+" — ")+it.key();
        serialDevice->addItem(text,it.key());scanPorts->addItem(text,it.key());
    }
    int index=serialDevice->findData(prior);if(index>=0)serialDevice->setCurrentIndex(index);
}
void MainWindow::setSerialPreset() {
    if(preset->currentIndex()==0)return;
    for(auto v:settings.value("equipment").toArray()) {
        auto e=v.toObject();if(e.value("name").toString()!=preset->currentText())continue;
        int i=serialDevice->findData(deviceFor(settings,e.value("com").toString()));if(i>=0)serialDevice->setCurrentIndex(i);
        int rate=e.value("baud").toInt();baud->setCurrentText(rate?QString::number(rate):"");
        if(!rate)diagStatus->setText("Baud rate is unconfirmed. Enter the baud or scan.");
    }
}
bool MainWindow::openSerial(const QString& dev,int rate,bool forScan) {
    if(!diagnosticConfirmed||dev.isEmpty()||rate<=0||!QFileInfo::exists(dev))return false;
    QString transmission;
    for(auto v:settings.value("equipment").toArray()) {
        auto e=v.toObject();if(e.value("name").toString()=="Transmission")transmission=deviceFor(settings,e.value("com").toString());
    }
    if(!autoProcesses(settings).isEmpty()&&(transmission.isEmpty()||transmission==dev)) {
        diagStatus->setText("AutoFTP running · transmission port excluded.");return false;
    }
    serial.close();serial.setPortName(dev);serial.setBaudRate(rate);
    serial.setDataBits(forScan?QSerialPort::Data8:QSerialPort::DataBits(bits->currentText().toInt()));
    serial.setParity(forScan?QSerialPort::NoParity:parity->currentIndex()==1?QSerialPort::EvenParity:parity->currentIndex()==2?QSerialPort::OddParity:QSerialPort::NoParity);
    serial.setStopBits(!forScan&&stopBits->currentIndex()==1?QSerialPort::TwoStop:QSerialPort::OneStop);
    serial.setFlowControl(QSerialPort::NoFlowControl);
    if(!serial.open(QIODevice::ReadOnly))return false;
    diagStatus->setText(dev+" · "+QString::number(rate)+" baud · receiving");
    return true;
}
void MainWindow::stopDiagnostics() {
    scanning=false;scanTimer.stop();serial.close();diagnosticConfirmed=false;
    if(diagStatus)diagStatus->setText("Serial connections closed.");
}
void MainWindow::startScan() {
    if(!diagnosticConfirmed||scanning)return;
    serial.close();scanResults->setRowCount(0);scanJobs.clear();
    for(int i=1;i<scanPorts->count();++i)if(scanPorts->currentIndex()==0||scanPorts->currentIndex()==i)
        for(auto*c:baudChecks)if(c->isChecked())scanJobs.append({scanPorts->itemData(i).toString(),c->text().toInt()});
    scanning=true;nextScan();
}
void MainWindow::nextScan() {
    if(!scanning)return;
    if(scanJobs.isEmpty()){scanning=false;serial.close();diagStatus->setText("Scan complete.");return;}
    auto job=scanJobs.takeFirst();currentScanDevice=job.first;currentScanBaud=job.second;scanData.clear();
    if(!openSerial(job.first,job.second,true)){
        row(scanResults,{job.first,QString::number(job.second),"Unavailable / busy / excluded"});
        QTimer::singleShot(0,this,[this]{nextScan();});return;}
    scanTimer.start(settings.value("scanSeconds").toInt()*1000);
}
void MainWindow::endScanJob() {
    if(!scanning)return;
    serial.close();QString result="No data";
    if(!scanData.isEmpty()){
        int printable=0;for(auto ch:scanData)if((ch>=32&&ch<=126)||ch=='\r'||ch=='\n'||ch=='\t')++printable;
        // NMEA checksum recognition only for complete sentences.
        bool valid=false;
        for(auto line:scanData.split('\n')){
            line=line.trimmed();int star=line.lastIndexOf('*');int dollar=line.indexOf('$');
            if(dollar<0||star<=dollar||line.size()!=star+3)continue;
            unsigned char check=0;for(int i=dollar+1;i<star;++i)check^=static_cast<unsigned char>(line[i]);
            bool ok;int expected=line.mid(star+1,2).toInt(&ok,16);
            if(ok&&expected==check){valid=true;break;}
        }
        result=valid?"Valid NMEA":printable*100/scanData.size()>85?"Data received":"Unreadable / binary data";
    }
    row(scanResults,{currentScanDevice,QString::number(currentScanBaud),result});nextScan();
}
QWidget* MainWindow::riderLog() {
    auto*w=new QWidget;auto*g=new QGridLayout(w);g->setContentsMargins(10,5,10,5);QVBoxLayout*l;
    auto* history=group("Log History",l);auto* tools=new QHBoxLayout;l->addLayout(tools);
    noteMode=new QComboBox;noteMode->addItems({"Rider notes","System events"});tools->addWidget(noteMode);
    noteSearch=new QLineEdit;noteSearch->setPlaceholderText("Search log…");tools->addWidget(noteSearch,1);
    button("Export text",tools,[this]{
        if(!requireCruise())return;
        QString key=noteMode->currentIndex()==0?"notes":"events";
        auto p=QFileDialog::getSaveFileName(this,"Export log",key+".txt");
        if(!p.isEmpty()&&!writeText(p,notesExport(cruise.value(key).toArray())))QMessageBox::warning(this,"Log","Export failed.");
    });
    notesTable=table({"UTC event time","Note"});notesTable->horizontalHeader()->setSectionResizeMode(0,QHeaderView::ResizeToContents);
    l->addWidget(notesTable);g->addWidget(history,0,0,2,1);
    auto* entry=group("New / Edit Note",l);noteTime=utcEdit();l->addWidget(label("Event time (UTC)"));l->addWidget(noteTime);
    noteText=new QPlainTextEdit;noteText->setPlaceholderText("Enter cruise note…");l->addWidget(noteText,1);
    auto* actions=new QHBoxLayout;l->addLayout(actions);button("Use current time",actions,[this]{noteTime->setDateTime(QDateTime::currentDateTimeUtc());});
    button("Clear",actions,[this]{editingNote=-1;noteText->clear();noteTime->setDateTime(QDateTime::currentDateTimeUtc());});
    button("Save note",actions,[this]{if(!requireCruise())return;addNote(noteText->toPlainText(),noteTime->dateTime().toUTC(),editingNote);
        editingNote=-1;noteText->clear();noteTime->setDateTime(QDateTime::currentDateTimeUtc());});
    g->addWidget(entry,0,1);
    auto* manage=group("Selected Entry",l);auto* operations=new QHBoxLayout;l->addLayout(operations);
    button("Edit",operations,[this]{
        if(noteMode->currentIndex()!=0||notesTable->currentRow()<0)return;
        editingNote=notesTable->item(notesTable->currentRow(),0)->data(Qt::UserRole).toInt();
        auto o=cruise.value("notes").toArray()[editingNote].toObject();
        noteText->setPlainText(o.value("text").toString());noteTime->setDateTime(dateTime(o.value("time")));
    });
    button("Delete",operations,[this]{
        if(noteMode->currentIndex()!=0||notesTable->currentRow()<0)return;
        if(QMessageBox::question(this,"Delete note","Delete the selected rider note?")!=QMessageBox::Yes)return;
        auto a=cruise.value("notes").toArray();a.removeAt(notesTable->item(notesTable->currentRow(),0)->data(Qt::UserRole).toInt());
        cruise["notes"]=a;persist();editingNote=-1;refreshNotes();
    });
    button("Copy",operations,[this]{int r=notesTable->currentRow();if(r>=0)QApplication::clipboard()->setText(at(notesTable,r,0)+"  "+at(notesTable,r,1));});
    l->addWidget(label("Double-click a note to edit. System events are read-only.",true));l->addStretch();g->addWidget(manage,1,1);
    connect(noteSearch,&QLineEdit::textChanged,this,[this]{refreshNotes();});
    connect(noteMode,QOverload<int>::of(&QComboBox::currentIndexChanged),this,[this]{refreshNotes();});
    connect(notesTable,&QTableWidget::cellDoubleClicked,this,[this](int r,int){
        if(noteMode->currentIndex()!=0)return;
        editingNote=notesTable->item(r,0)->data(Qt::UserRole).toInt();
        auto o=cruise.value("notes").toArray()[editingNote].toObject();noteText->setPlainText(o.value("text").toString());noteTime->setDateTime(dateTime(o.value("time")));
    });
    g->setColumnStretch(0,3);g->setColumnStretch(1,2);g->setRowStretch(0,3);g->setRowStretch(1,1);return w;
}
void MainWindow::refreshNotes() {
    if(!notesTable)return;
    notesTable->setRowCount(0);
    auto entries=cruise.value(noteMode->currentIndex()==0?"notes":"events").toArray();
    for(int i=0;i<entries.size();++i){
        auto e=entries[i].toObject();QString t=e.value("time").toString(),body=e.value("text").toString();
        if(!(t+" "+body).contains(noteSearch->text(),Qt::CaseInsensitive))continue;
        row(notesTable,{t,body});notesTable->item(notesTable->rowCount()-1,0)->setData(Qt::UserRole,i);
    }
    notesTable->resizeRowsToContents();
}
void MainWindow::addNote(QString body,QDateTime time,int index) {
    body=body.trimmed();if(body.isEmpty()||!time.isValid())return;
    auto entries=cruise.value("notes").toArray();
    QJsonObject n{{"time",time.toUTC().toString(Qt::ISODate)},{"created",utcNow()},{"text",body}};
    if(index>=0&&index<entries.size()){
        n["created"]=entries[index].toObject().value("created");n["edited"]=utcNow();entries.replace(index,n);
    }else{
        entries.prepend(n);
        if(editingNote>=0)++editingNote;
    }
    cruise["notes"]=entries;persist();refreshNotes();statusBar()->showMessage("Note saved",3000);
}
QWidget* MainWindow::cruiseFiles() {
    auto*w=new QWidget;auto*l=new QVBoxLayout(w);
    QVBoxLayout* recordsPanel;auto archive=group("Post-cruise records",recordsPanel);l->addWidget(archive);
    auto records=new QHBoxLayout;recordsPanel->addLayout(records);
    cruiseSelect=new QComboBox;records->addWidget(cruiseSelect,1);
    button("Open records",records,[this]{loadCruise(cruiseSelect->currentData().toString());});
    button("Archive copy",records,[this]{backupCruise();});
    button("Clear working records",records,[this]{
        if(exportWatcher.isRunning()||fileWatcher.isRunning())return;
        if(QMessageBox::question(this,"Clear working records","Keep the current records in the list and reset notes, drops and probe inputs? Source files stay untouched.",
           QMessageBox::Yes|QMessageBox::Cancel,QMessageBox::Cancel)!=QMessageBox::Yes)return;
        auto id=QUuid::createUuid().toString(QUuid::WithoutBraces);QString error;
        QJsonObject c{{"name","Field records"},{"drops",QJsonArray{}},{"events",QJsonArray{}},{"notes",QJsonArray{}},{"cutoff",utcNow()}};
        if(store.saveCruise(id,c,error))loadCruise(id);else QMessageBox::warning(this,"Records",error);
    });
    auto meta=new QHBoxLayout;recordsPanel->addLayout(meta);
    cruiseName=new QLineEdit;
    startDate=new QDateEdit;startDate->setCalendarPopup(true);startDate->setDisplayFormat("yyyy-MM-dd");

    startDate->setMinimumDate(QDate(1900,1,1));startDate->setSpecialValueText("Optional");startDate->setDate(startDate->minimumDate());
    meta->addWidget(label("Export folder name"));meta->addWidget(cruiseName,1);
    meta->addWidget(label("Check files from (UTC)"));meta->addWidget(startDate);

    button("Save details",meta,[this]{setCruise();});
    auto collection=group("Collect copies",recordsPanel);l->addWidget(collection,1);
    l=recordsPanel;
    auto* top=new QHBoxLayout;l->addLayout(top);top->addWidget(label("Destination"));destination=new QLineEdit(settings.value("destination").toString());top->addWidget(destination,1);
    button("Browse",top,[this]{auto p=QFileDialog::getExistingDirectory(this,"Export destination",expandPath(destination->text()));if(!p.isEmpty())destination->setText(p);});
    scanFilesButton=button("Scan folders",top,[this]{scanCruise();});
    exportButton=button("Collect cruise files",top,[this]{collectFiles();});exportButton->setEnabled(false);
    l->addWidget(label("Generate the cruise report, profile history and compressed cruise data in AMVERSEAS. Source paths are configured in Settings.",true));
    filesTable=table({"Include","File group","Selected source","Timestamp / coverage","Status"});
    filesTable->horizontalHeader()->setSectionResizeMode(0,QHeaderView::ResizeToContents);
    filesTable->horizontalHeader()->setSectionResizeMode(2,QHeaderView::Stretch);
    l->addWidget(filesTable,1);
    auto* controls=new QHBoxLayout;l->addLayout(controls);
    button("View other matches",controls,[this]{
        int r=filesTable->currentRow();if(r<0||r>=fileGroups.size()||fileGroups[r].matches.isEmpty())return;
        QStringList opts;for(const auto&m:fileGroups[r].matches)opts<<m.path+"  |  "+timeString(m.embeddedTime.isValid()?m.embeddedTime:m.modified);
        bool ok;auto choice=QInputDialog::getItem(this,"Choose source","Candidate",opts,fileGroups[r].selected,false,&ok);
        if(ok){fileGroups[r].selected=opts.indexOf(choice);renderFiles();}
    });
    controls->addStretch();button("File path settings",controls,[this]{tabs->setCurrentIndex(5);settingStack->setCurrentIndex(6);});
    fileStatus=label("Scan to review the newest matching files. Filename times are interpreted as UTC. Folder ZIPs include their contents.",true);l->addWidget(fileStatus);
    connect(filesTable,&QTableWidget::itemChanged,this,[this](QTableWidgetItem* item){
        if(item->column()==0&&item->row()<fileGroups.size())fileGroups[item->row()].include=item->checkState()==Qt::Checked;
    });
    connect(&fileWatcher,&QFutureWatcher<QList<FileGroup>>::finished,this,[this]{
        fileGroups=fileWatcher.result();renderFiles();scanFilesButton->setEnabled(true);exportButton->setEnabled(true);
        fileStatus->setText("Review timestamps and selected sources. Missing or questionable files can be reviewed before copying.");
    });
    connect(&exportWatcher,&QFutureWatcher<QStringList>::finished,this,[this]{
        auto result=exportWatcher.result();scanFilesButton->setEnabled(true);exportButton->setEnabled(true);
        fileStatus->setText(result.join("\n"));event("Cruise file collection: "+result.join(" | "));
        QMessageBox::information(this,"Cruise Files",result.join("\n"));
    });
    return w;
}
void MainWindow::scanCruise() {
    if(!requireCruise()||fileWatcher.isRunning()||exportWatcher.isRunning())return;
    scanFilesButton->setEnabled(false);exportButton->setEnabled(false);fileStatus->setText("Scanning configured paths…");
    fileWatcher.setFuture(QtConcurrent::run([s=settings]{return scanFiles(s);}));
}
void MainWindow::renderFiles() {
    QSignalBlocker b(filesTable);filesTable->setRowCount(0);
    auto start=QDateTime::fromString(cruise.value("start").toString()+"T00:00:00Z",Qt::ISODate);
    QDateTime lastDrop;
    QDateTime end;
    for(auto v:cruise.value("drops").toArray()) {
        auto t=dateTime(v.toObject().value("time"));if(t>lastDrop)lastDrop=t;
    }
    for(auto group:fileGroups) {
        QString source="—",time="—",stat="Missing";
        if(group.selected>=0&&group.selected<group.matches.size()) {
            auto m=group.matches[group.selected];source=m.path;
            time=timeString(m.embeddedTime.isValid()?m.embeddedTime:m.modified);
            stat=timeStatus(m,start,lastDrop,end);if(m.folder)stat="ZIP folder · "+stat;
        }
        row(filesTable,{"",group.name,source,time,stat});
        auto*c=filesTable->item(filesTable->rowCount()-1,0);c->setFlags(Qt::ItemIsEnabled|Qt::ItemIsUserCheckable|Qt::ItemIsSelectable);
        c->setCheckState(group.include?Qt::Checked:Qt::Unchecked);
        filesTable->item(filesTable->rowCount()-1,2)->setToolTip(source);
    }
}
void MainWindow::collectFiles() {
    if(!requireCruise()||fileWatcher.isRunning()||exportWatcher.isRunning())return;
    QString dest=expandPath(destination->text());if(dest.isEmpty()||!QFileInfo(dest).isDir()){
        QMessageBox::warning(this,"Cruise files","Choose an existing destination directory.");return;
    }
    QStringList advisories;
    auto start=QDateTime::fromString(cruise.value("start").toString()+"T00:00:00Z",Qt::ISODate);
    QDateTime end;
    QDateTime last;for(auto v:cruise.value("drops").toArray())if(dateTime(v.toObject().value("time"))>last)last=dateTime(v.toObject().value("time"));
    for(auto& f:fileGroups)if(f.include){
        if(f.matches.isEmpty())advisories<<f.name+": missing";
        else {auto status=timeStatus(f.matches[f.selected],start,last,end);if(status!="Time in range")advisories<<f.name+": "+status;}
    }
    if(!advisories.isEmpty()&&QMessageBox::question(this,"Review cruise files",
        advisories.join("\n")+"\n\nCollect available files anyway?")!=QMessageBox::Yes)return;
    QString root=QDir(dest).absoluteFilePath(safeName(cruise.value("name").toString())+"_"+QDateTime::currentDateTimeUtc().toString("yyyyMMdd_HHmmss_zzz"));
    // A new directory per collection avoids overwriting earlier backups.
    QDir parent(dest);if(!parent.mkdir(QFileInfo(root).fileName())){QMessageBox::warning(this,"Cruise files","Cannot create a new export folder.");return;}
    settings["destination"]=destination->text();QString err;store.saveSettings(settings,err);
    scanFilesButton->setEnabled(false);exportButton->setEnabled(false);fileStatus->setText("Copying and verifying cruise files…");
    exportWatcher.setFuture(QtConcurrent::run([groups=fileGroups,c=cruise,s=settings,root]{
        QStringList result;QString submission=root+"/Cruise Submission",logs=root+"/AX Buddy Logs";
        if(!QDir().mkpath(submission)||!QDir().mkpath(logs))return QStringList{"Failed to create export folders."};
        int success=0,failures=0;
        for(const auto& f:groups)if(f.include){
            if(f.matches.isEmpty()){result<<f.name+": missing";++failures;continue;}
            const auto&m=f.matches[f.selected];
            QString name=m.folder?f.output:QFileInfo(m.path).fileName();
            if(name.isEmpty()||QFileInfo(name).fileName()!=name){result<<f.name+": invalid output name";++failures;continue;}
            QString target=submission+"/"+name;
            QString e=m.folder?zipVerified(m.path,target):copyVerified(m.path,target);
            if(e.isEmpty()){++success;result<<name+": verified";}else{++failures;result<<name+": "+e;}
        }
        if(!writeText(logs+"/Rider_Notes.txt",notesExport(c.value("notes").toArray()))){++failures;result<<"Rider notes: save failed";}
        if(!writeText(logs+"/System_Events.txt",notesExport(c.value("events").toArray()))){++failures;result<<"System events: save failed";}
        if(!writeText(logs+"/Deployment_History.csv",deploymentCsv(c.value("drops").toArray()))){++failures;result<<"Deployment history: save failed";}
        auto log=expandPath(s.value("autoLog").toString());
        if(QFileInfo(log).isFile()){
            auto err=copyVerified(log,logs+"/AutoFTP_Log.txt");if(!err.isEmpty()){++failures;result<<"AutoFTP log: "+err;}
        }else result<<"AutoFTP log: unavailable";
        result.prepend(QString("%1 submission files verified · %2 issues\n%3").arg(success).arg(failures).arg(root));return result;
    }));
}
QWidget* MainWindow::settingsWidget() {
    auto*w=new QWidget;auto* layout=new QHBoxLayout(w);layout->setContentsMargins(10,8,10,8);
    auto* list=new QListWidget;list->addItems({"General","Drop Plan","Refill Estimator","AutoFTP & Warnings","COM Port Labels","AX-RDP","Cruise File Paths","Appearance & Backup"});list->setFixedWidth(212);layout->addWidget(list);
    settingStack=new QStackedWidget;layout->addWidget(settingStack,1);
    auto page=[&](QString name,QVBoxLayout*&l){
        auto*g=group(name,l);auto* scroll=new QScrollArea;scroll->setWidgetResizable(true);scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidget(g);settingStack->addWidget(scroll);return g;
    };
    auto field=[&](QFormLayout*f,QString title,QString key,bool browse=false){
        auto* e=new QLineEdit;pathFields[key]=e;
        if(!browse){f->addRow(title,e);return e;}
        auto* area=new QWidget;auto*h=new QHBoxLayout(area);h->setContentsMargins(0,0,0,0);h->addWidget(e,1);
        button("Browse",h,[this,e,key]{QString p;
            if(key=="historyPath"||key=="jar"||key=="java"||key=="autoLog")p=QFileDialog::getOpenFileName(this,"Select file",expandPath(e->text()));
            else p=QFileDialog::getExistingDirectory(this,"Select folder",expandPath(e->text()));
            if(!p.isEmpty())e->setText(p);});
        f->addRow(title,area);return e;
    };
    auto number=[&](QFormLayout*f,QString title,QString key,int low,int high,QString suffix=""){
        auto* n=new QSpinBox;n->setRange(low,high);n->setSuffix(suffix);numberFields[key]=n;f->addRow(title,n);
    };
    QVBoxLayout*l;page("Local configuration",l);
    QFormLayout*f;QHBoxLayout*save;
    l->addWidget(label("Wine prefix and AMVERSEAS process detection",true));f=new QFormLayout;l->addLayout(f);
    field(f,"Wine prefix","winePrefix",true);field(f,"AMVERSEAS executable match","amverseasMatch");
    l->addStretch();save=new QHBoxLayout;l->addLayout(save);save->addStretch();button("Save settings",save,[this]{saveSettings();});
    page("Drop Plan Configuration",l);
    l->addWidget(label("Enter the segments in the forward travel direction. Each row defines its spacing and the boundary where the following segment begins. The final segment has no exit boundary. Reverse travel uses this same plan.",true));
    f=new QFormLayout;l->addLayout(f);forwardDirection=new QComboBox;forwardDirection->addItems({"Eastbound","Westbound"});f->addRow("Stored plan direction",forwardDirection);
    planTable=new ReorderTable({"Drop basis","Spacing (km / arcmin)","Exit axis (Longitude / Latitude)","Exit coordinate (signed)","Latitude crossing (N / S)"});l->addWidget(planTable,1);
    auto* planReorder=static_cast<ReorderTable*>(planTable);
    auto* pbuttons=new QHBoxLayout;l->addLayout(pbuttons);
    button("Add segment",pbuttons,[this]{row(planTable,{"Distance","","Longitude","","N"});});
    button("Remove",pbuttons,[this]{if(planTable->currentRow()>=0)planTable->removeRow(planTable->currentRow());});
    button("↑",pbuttons,[this,planReorder]{planReorder->moveRow(planTable->currentRow(),planTable->currentRow()-1);});
    button("↓",pbuttons,[this,planReorder]{planReorder->moveRow(planTable->currentRow(),planTable->currentRow()+1);});
    pbuttons->addStretch();button("Save plan",pbuttons,[this]{saveSettings();});
    l->addWidget(label("AX10 geographic boundaries and spacing are awaiting your cruise plan. Leave the table empty until they are known.",true));
    page("Refill Estimator",l);f=new QFormLayout;l->addLayout(f);
    number(f,"Target deployment samples","sampleCount",2,100);number(f,"Deployment spacing threshold","spacingThreshold",0,100," %");
    number(f,"Refill with probes left","reserve",0,99);
    field(f,"HistoryProfiles.txt","historyPath",true);
    field(f,"Import from UTC (yyyy-MM-dd)","historySince");
    l->addWidget(label("Leave the file blank for manual entry. Automatic import reads complete records only. Probe count stays manual.",true));
    l->addWidget(label("Short intervals are filtered relative to the active plan spacing. The latest actual launch remains the projection anchor.",true));
    l->addStretch();save=new QHBoxLayout;l->addLayout(save);save->addStretch();button("Save settings",save,[this]{saveSettings();});
    page("AutoFTP & Warning Settings",l);f=new QFormLayout;l->addLayout(f);
    field(f,"Java executable","java",true);field(f,"AutoFTP JAR","jar",true);field(f,"AutoFTP log","autoLog",true);field(f,"Queue directory","queue",true);
    number(f,"Unknown error warning threshold","autoThreshold",1,1440," min");
    number(f,"Drop plan transition warning lead","transitionLead",1,1440," min");
    l->addWidget(label("Start and Stop are manual. Command view is reconstructed from log events; raw log preserves original text.",true));
    l->addStretch();save=new QHBoxLayout;l->addLayout(save);save->addStretch();button("Save settings",save,[this]{saveSettings();});
    page("COM Port Labels",l);equipmentTable=table({"Equipment","Wine COM","Baud (0 = unknown)"},true);l->addWidget(equipmentTable);
    f=new QFormLayout;l->addLayout(f);number(f,"Scanner listen time per baud","scanSeconds",1,60," s");
    l->addWidget(label("Actual Linux device mappings are resolved from the Wine prefix. GPS is 4800 baud. Weather station baud is awaiting confirmation.",true));
    save=new QHBoxLayout;l->addLayout(save);save->addStretch();button("Save settings",save,[this]{saveSettings();});
    page("AX-RDP",l);f=new QFormLayout;l->addLayout(f);
    field(f,"Expected host IPv4","hostIP");field(f,"Raspberry Pi Ethernet IP","piIP");field(f,"Cabin laptop IP","clientIP");field(f,"Shared folder","sharedFolder",true);
    l->addWidget(label("Addresses are based on the current AX-RDP routed network. Checks run from the host laptop.",true));
    l->addStretch();save=new QHBoxLayout;l->addLayout(save);save->addStretch();button("Save settings",save,[this]{saveSettings();});
    page("Cruise File Paths",l);pathsTable=table({"File group","File or directory path","Match pattern","ZIP folder","Output ZIP","Optional"},true);
    pathsTable->horizontalHeader()->setSectionResizeMode(1,QHeaderView::Stretch);l->addWidget(pathsTable,1);
    auto* pathsButtons=new QHBoxLayout;l->addLayout(pathsButtons);
    button("Browse folder",pathsButtons,[this]{int r=pathsTable->currentRow();if(r<0)return;auto p=QFileDialog::getExistingDirectory(this,"Source directory",expandPath(at(pathsTable,r,1)));if(!p.isEmpty())cell(pathsTable,r,1,p);});
    button("Browse file",pathsButtons,[this]{int r=pathsTable->currentRow();if(r<0)return;auto p=QFileDialog::getOpenFileName(this,"Source file",expandPath(at(pathsTable,r,1)));if(!p.isEmpty())cell(pathsTable,r,1,p);});
    pathsButtons->addStretch();button("Save settings",pathsButtons,[this]{saveSettings();});
    l->addWidget(label("For a generated ZIP, choose the ZIP or its containing directory and leave ZIP folder unchecked. For data folders, select the folder and enable ZIP folder. Existing files are copied directly.",true));
    page("Appearance & Backup",l);f=new QFormLayout;l->addLayout(f);dark=new QCheckBox("Dark mode");f->addRow("Theme",dark);
    number(f,"Font size","fontSize",8,18," pt");
    auto* appearance=new QHBoxLayout;l->addLayout(appearance);button("Save settings",appearance,[this]{saveSettings();});
    l->addWidget(label("Configuration"));auto* backup=new QHBoxLayout;l->addLayout(backup);
    button("Export settings",backup,[this]{exportSettings();});button("Import settings",backup,[this]{importSettings();});
    button("Restore defaults",backup,[this]{
        if(QMessageBox::question(this,"Restore defaults","Replace application settings with AX10 defaults? Cruise records are preserved.")!=QMessageBox::Yes)return;
        auto s=defaults();s["cruiseId"]=cruiseId;QString error;
        if(!store.saveSettings(s,error)){QMessageBox::warning(this,"Settings",error);return;}
        settings=s;syncSettings();applyStyle();estimateAt={};calculate(false);
    });
    l->addWidget(label("Cruise records"));backup=new QHBoxLayout;l->addLayout(backup);
    button("Backup active cruise",backup,[this]{backupCruise();});button("Restore cruise backup",backup,[this]{restoreCruise();});
    l->addWidget(label("Restoring a backup creates a separate saved cruise, preserving existing records.",true));l->addStretch();
    connect(list,&QListWidget::currentRowChanged,settingStack,&QStackedWidget::setCurrentIndex);
    connect(settingStack,&QStackedWidget::currentChanged,list,QOverload<int>::of(&QListWidget::setCurrentRow));
    list->setCurrentRow(0);
    syncSettings();return w;
}
void MainWindow::syncSettings() {
    for(auto it=pathFields.begin();it!=pathFields.end();++it)it.value()->setText(settings.value(it.key()).toString());
    for(auto it=numberFields.begin();it!=numberFields.end();++it)it.value()->setValue(settings.value(it.key()).toInt());
    dark->setChecked(settings.value("dark").toBool());
    forwardDirection->setCurrentIndex(settings.value("forwardDirection").toInt()==1?0:1);
    planTable->setRowCount(0);
    for(auto v:settings.value("plan").toArray()){
        auto o=v.toObject();row(planTable,{QStringList{"Distance","Longitude","Latitude"}.value(o.value("basis").toInt()),QString::number(o.value("spacing").toDouble()),
            o.value("boundaryAxis").toString(),QString::number(o.value("boundary").toDouble()),o.value("latitudeCrossing").toInt()==1?"N":"S"});
    }
    equipmentTable->setRowCount(0);for(auto v:settings.value("equipment").toArray()){
        auto e=v.toObject();row(equipmentTable,{e.value("name").toString(),e.value("com").toString(),QString::number(e.value("baud").toInt())});
        equipmentTable->item(equipmentTable->rowCount()-1,0)->setFlags(Qt::ItemIsEnabled|Qt::ItemIsSelectable);
    }
    pathsTable->setRowCount(0);for(auto v:settings.value("files").toArray()){
        auto o=v.toObject();row(pathsTable,{o.value("name").toString(),o.value("path").toString(),o.value("pattern").toString(),"",o.value("output").toString(),""});
        int r=pathsTable->rowCount()-1;pathsTable->item(r,0)->setFlags(Qt::ItemIsEnabled|Qt::ItemIsSelectable);
        for(int k:{3,5}){auto*c=pathsTable->item(r,k);c->setFlags(Qt::ItemIsEnabled|Qt::ItemIsSelectable|Qt::ItemIsUserCheckable);c->setCheckState(o.value(k==3?"zip":"optional").toBool()?Qt::Checked:Qt::Unchecked);}
    }
    cruiseSelect->clear();
    for(auto id:store.cruiseIds()){auto c=store.cruise(id);cruiseSelect->addItem(c.value("name").toString()+" · "+c.value("start").toString()+" "+id.left(6),id);}
    int i=cruiseSelect->findData(cruiseId);cruiseSelect->setCurrentIndex(qMax(0,i));
    cruiseName->setText(cruise.value("name").toString());
    auto begin=QDate::fromString(cruise.value("start").toString(),Qt::ISODate);startDate->setDate(begin.isValid()?begin:startDate->minimumDate());

}
void MainWindow::saveSettings() {
    if(fileWatcher.isRunning()||exportWatcher.isRunning()){QMessageBox::information(this,"Settings","Wait for the file operation to finish.");return;}
    auto s=settings;for(auto it=pathFields.begin();it!=pathFields.end();++it)s[it.key()]=it.value()->text().trimmed();
    for(auto it=numberFields.begin();it!=numberFields.end();++it)s[it.key()]=it.value()->value();
    s["dark"]=dark->isChecked();s["forwardDirection"]=forwardDirection->currentIndex()==0?1:-1;
    QJsonArray plan;
    for(int r=0;r<planTable->rowCount();++r){
        bool ok2,ok3;int basis=QStringList{"Distance","Longitude","Latitude"}.indexOf(at(planTable,r,0).trimmed());double spacing=at(planTable,r,1).toDouble(&ok2),boundary=at(planTable,r,3).toDouble(&ok3);
        auto axis=at(planTable,r,2).trimmed();auto sign=at(planTable,r,4).trimmed().toUpper();
        if(basis<0||basis>2||!ok2||spacing<=0||
           (r+1<planTable->rowCount()&&(!ok3||(axis!="Longitude"&&axis!="Latitude")||(sign!="N"&&sign!="S")))){
            QMessageBox::warning(this,"Drop Plan","Check segment "+QString::number(r+1)+": method, spacing and exit boundary.");return;}
        plan.append(QJsonObject{{"basis",basis},{"spacing",spacing},{"boundaryAxis",axis=="Latitude"?"Latitude":"Longitude"},{"boundary",boundary},{"latitudeCrossing",sign=="S"?-1:1}});
    }
    s["plan"]=plan;
    std::string planError;if(!plan.isEmpty()&&!ax::validatePlan(loadPlan(s),planError)){
        QMessageBox::warning(this,"Drop Plan",QString::fromStdString(planError));return;}
    QJsonArray equipment;QRegularExpression comRx("^COM[1-9][0-9]*$");
    QSet<QString> ports;
    for(int r=0;r<equipmentTable->rowCount();++r){
        auto com=at(equipmentTable,r,1).trimmed().toUpper();bool ok;int rate=at(equipmentTable,r,2).toInt(&ok);
        if(!comRx.match(com).hasMatch()||!ok||rate<0||ports.contains(com)){
            QMessageBox::warning(this,"COM Port Labels","Use unique COM numbers and nonnegative baud rates.");return;}
        ports.insert(com);equipment.append(QJsonObject{{"name",at(equipmentTable,r,0)},{"com",com},{"baud",rate}});
    }
    s["equipment"]=equipment;QJsonArray paths;
    for(int r=0;r<pathsTable->rowCount();++r)paths.append(QJsonObject{{"name",at(pathsTable,r,0)},{"path",at(pathsTable,r,1)},
        {"pattern",at(pathsTable,r,2)},{"zip",pathsTable->item(r,3)->checkState()==Qt::Checked},{"output",at(pathsTable,r,4)},
        {"optional",pathsTable->item(r,5)->checkState()==Qt::Checked}});
    s["files"]=paths;QString error;
    if(!store.saveSettings(s,error)){QMessageBox::warning(this,"Settings",error);return;}
    settings=s;pollHistory();applyStyle();estimateAt={};calculate(false);refreshCom();refreshMonitor();refreshRdp();
    fileGroups.clear();renderFiles();exportButton->setEnabled(false);statusBar()->showMessage("Settings saved",3500);
}
void MainWindow::setCruise() {
    auto name=cruiseName->text().trimmed();if(name.isEmpty()){
        QMessageBox::warning(this,"Cruise","Enter an export folder name.");return;}
    auto id=cruiseId;auto c=cruise;c["probes"]=probes->value();c["nextMinutes"]=nextMinutes->value();
    c["name"]=name;c["start"]=startDate->date()==startDate->minimumDate()?QString():startDate->date().toString(Qt::ISODate);
    c.remove("end");
    QString error;if(!store.saveCruise(id,c,error)){QMessageBox::warning(this,"Cruise",error);return;}
    loadCruise(id);
}
void MainWindow::loadCruise(QString id) {
    if(fileWatcher.isRunning()||exportWatcher.isRunning()){QMessageBox::information(this,"Cruise","Wait for the file operation to finish.");return;}
    auto c=store.cruise(id);if(c.isEmpty())return;
    auto s=settings;s["cruiseId"]=id;QString error;if(!store.saveSettings(s,error)){QMessageBox::warning(this,"Cruise",error);return;}
    settings=s;cruise=c;cruiseId=id;editingNote=-1;estimateAt={};lastWarnings.clear();
    probes->setValue(c.value("probes").toInt(8));nextMinutes->setValue(c.value("nextMinutes").toDouble());direction->setCurrentIndex(0);
    refreshDrops();refreshNotes();calculate(false);syncSettings();fileGroups.clear();renderFiles();exportButton->setEnabled(false);
    statusBar()->showMessage("Active cruise: "+c.value("name").toString(),3000);
}
void MainWindow::exportSettings() {
    QString path=QFileDialog::getSaveFileName(this,"Export settings","AXBuddy_Settings.json","JSON (*.json)");
    if(path.isEmpty())return;
    auto s=settings;s.remove("cruiseId");QString error;
    if(!saveJson(path,s,error))QMessageBox::warning(this,"Export settings",error);
}
void MainWindow::importSettings() {
    if(fileWatcher.isRunning()||exportWatcher.isRunning()){QMessageBox::information(this,"Settings","Wait for the file operation to finish.");return;}
    QString path=QFileDialog::getOpenFileName(this,"Import settings",QString(),"JSON (*.json)");
    if(path.isEmpty())return;
    QString error;auto s=loadJson(path,error);
    if(!error.isEmpty()||!validSettings(s,error)){QMessageBox::warning(this,"Import settings",error);return;}
    QString summary="Apply imported settings?\n\n";
    for(auto key:{"winePrefix","jar","autoLog","hostIP","piIP","clientIP"})summary+=QString(key)+": "+s.value(key).toString()+"\n";
    summary+="\nPlan segments: "+QString::number(s.value("plan").toArray().size());
    if(QMessageBox::question(this,"Import preview",summary)!=QMessageBox::Yes)return;
    s["cruiseId"]=cruiseId;
    std::string planError;
    if(!s.value("plan").toArray().isEmpty()&&!ax::validatePlan(loadPlan(s),planError)){QMessageBox::warning(this,"Import settings",QString::fromStdString(planError));return;}
    if(!store.saveSettings(s,error)){QMessageBox::warning(this,"Import settings",error);return;}
    settings=s;syncSettings();applyStyle();calculate(false);refreshCom();refreshMonitor();refreshRdp();
    fileGroups.clear();renderFiles();exportButton->setEnabled(false);
}
void MainWindow::backupCruise() {
    if(!requireCruise())return;
    auto path=QFileDialog::getSaveFileName(this,"Backup cruise","AXBuddy_Cruise.json","JSON (*.json)");
    QString error;if(!path.isEmpty()&&!store.exportCruise(cruiseId,path,error))QMessageBox::warning(this,"Backup",error);
}
void MainWindow::restoreCruise() {
    auto path=QFileDialog::getOpenFileName(this,"Restore cruise",QString(),"JSON (*.json)");if(path.isEmpty())return;
    if(QMessageBox::question(this,"Restore cruise","Restore as a separate saved cruise and make it active?")!=QMessageBox::Yes)return;
    auto id=QUuid::createUuid().toString(QUuid::WithoutBraces);QString error;
    if(!store.restoreCruise(path,id,error)){QMessageBox::warning(this,"Restore",error);return;}loadCruise(id);
}
void MainWindow::closeEvent(QCloseEvent* e) {
    if(exportWatcher.isRunning()||fileWatcher.isRunning()){
        QMessageBox::information(this,"AX Buddy","Wait for the cruise file operation to finish.");e->ignore();return;
    }
    if(!cruiseId.isEmpty()){cruise["probes"]=probes->value();cruise["nextMinutes"]=nextMinutes->value();persist();}
    stopDiagnostics();tick.stop();monitorTimer.stop();rdpTimer.stop();
    autoWatcher.waitForFinished();rdpWatcher.waitForFinished();
    QSettings window("AX Buddy","Window");window.setValue("geometry",saveGeometry());
    e->accept();
}
// Capture only stable, complete records. Keep the byte cursor in local SQLite.
void MainWindow::pollHistory(){
    QString path=expandPath(settings.value("historyPath").toString());
    QString since=settings.value("historySince").toString();
    if(path.isEmpty()){historyStatus->setText("History import off · newest first · drag rows to reorder");return;}
    QDate from=QDate::fromString(since,Qt::ISODate);
    if(!since.isEmpty()&&!from.isValid()){historyStatus->setText("Check UTC date in Settings (yyyy-MM-dd)");return;}
    QFileInfo before(path);
    if(!before.isFile()){historyStatus->setText("HistoryProfiles unavailable · check file path");return;}
    auto size=before.size();auto modified=before.lastModified();auto id=cruiseId;
    QTimer::singleShot(5100,this,[=]{
        if(id!=cruiseId||path!=expandPath(settings.value("historyPath").toString())||
           since!=settings.value("historySince").toString()||(qApp->focusWidget()&&dropTable->isAncestorOf(qApp->focusWidget())))return;
        auto stable=[&]{
            QFileInfo current(path);
            return current.isFile()&&current.size()==size&&current.lastModified()==modified;
        };
        QFile file(path);
        if(!stable()){historyStatus->setText("History changing · retrying next check");return;}
        if(!file.open(QIODevice::ReadOnly)){historyStatus->setText("History unreadable");return;}
        auto cursor=cruise.value("historyCursor").toObject();
        auto offset=cursor.value("offset").toString().toLongLong();
        auto signature=[&](qint64 pos){
            auto n=qMin<qint64>(128,pos);
            if(!file.seek(pos-n))return QString();
            return QString::fromLatin1(file.read(n).toHex());
        };
        bool resume=offset>0&&offset<=size&&cursor.value("path").toString()==path&&
            cursor.value("since").toString()==since&&signature(offset)==cursor.value("tail").toString();
        constexpr qint64 limit=256*1024;
        bool tailOnly=!resume||size-offset>limit;
        if(tailOnly)offset=qMax<qint64>(0,size-limit);
        if(!file.seek(offset))return;
        QByteArray snapshot=file.read(size-offset);
        if(snapshot.size()!=size-offset||!stable())return;
        int end=snapshot.lastIndexOf('\n')+1;
        auto rows=snapshot.left(end).split('\n');
        if(offset&&tailOnly&&!rows.isEmpty())rows.removeFirst();
        QJsonArray drops=cruise.value("drops").toArray();
        QSet<QString> times;
        for(auto entry:drops)times.insert(entry.toObject().value("time").toString());
        auto cutoff=dateTime(cruise.value("cutoff"));
        QList<QJsonObject> additions;
        for(auto it=rows.crbegin();it!=rows.crend()&&additions.size()<100;++it){
            auto cols=QString::fromLatin1(*it).split(',');
            if(cols.size()<11||!cols.at(9).trimmed().endsWith(".bin",Qt::CaseInsensitive))continue;
            auto t=QDateTime::fromString(cols.at(1).trimmed()+" UTC","MM/dd/yyyy HH:mm:ss t");
            double lat,lon;
            if(!t.isValid()||t>QDateTime::currentDateTimeUtc()||(from.isValid()&&t.date()<from)||
               (cutoff.isValid()&&t<=cutoff)||!coordinate(cols.at(2),true,lat)||!coordinate(cols.at(3),false,lon))continue;
            QString stamp=t.toUTC().toString(Qt::ISODate);
            if(times.contains(stamp))continue;
            times.insert(stamp);additions.append(QJsonObject{{"time",stamp},{"lat",lat},{"lon",lon},{"excluded",false},{"source","HistoryProfiles"}});
        }
        QJsonObject next{{"path",path},{"since",since},{"offset",QString::number(offset+end)},{"tail",signature(offset+end)}};
        if(!stable())return;
        if(next!=cursor||!additions.isEmpty()){
            auto prior=cruise;
            for(auto entry:additions){
                int i=0;
                while(i<drops.size()&&drops.at(i).toObject().value("time").toString()>entry.value("time").toString())++i;
                drops.insert(i,entry);
            }
            cruise["drops"]=drops;cruise["historyCursor"]=next;
            if(!persist()){cruise=prior;return;}
            if(!additions.isEmpty()){refreshDrops();calculate(false);statusBar()->showMessage("History updated. Confirm probe count and next launch, then Calculate.",10000);}
        }
        historyStatus->setText("History checked "+QDateTime::currentDateTimeUtc().toString("HH:mm:ss 'UTC'")+" · "+QString::number(additions.size())+" added · newest first");
    });
}
