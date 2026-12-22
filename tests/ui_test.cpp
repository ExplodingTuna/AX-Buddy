#include "window.h"
#include <cassert>
#include <QDebug>
int main(int argc,char**argv){
    QApplication app(argc,argv);
    app.setStyle("Fusion");
    QTemporaryDir dir;
    app.setWindowIcon(QIcon("packaging/ax-buddy.svg"));
    QSettings::setPath(QSettings::NativeFormat,QSettings::UserScope,dir.path());
    Storage store(dir.path());QString error;
    assert(store.open(error));
    QFile file(dir.filePath("HistoryProfiles.txt"));
    assert(file.open(QIODevice::WriteOnly));
    if(argc>1){QFile input(argv[1]);assert(input.open(QIODevice::ReadOnly));file.write(input.readAll());}
    else file.write("1, 11/16/2026 10:28:00, 30 22.21 N, 081 10.46 W, ALC, 4, Probe, 1, 22, test.bin, 1234\r\n");
    file.write("191, 11/16/2026 11:28:00, 30 24.21 N, 081 14.46 W, ALC, 4, Probe, 1, 22, last.bin, 1234");
    auto size=file.size();file.close();
    auto settings=defaults();settings["historyPath"]=file.fileName();
    assert(store.saveSettings(settings,error));
    MainWindow w(store);w.resize(1280,680);w.show();
    auto tabs=w.findChild<QTabWidget*>();assert(tabs&&tabs->count()==6);
    for(int width:{1024,1366,1600,1280}){
        w.resize(width,680);app.processEvents();
        auto bar=tabs->tabBar();
        qDebug()<<"Navigation"<<width<<bar->width()<<bar->tabRect(5);
        assert(qAbs(bar->tabRect(5).right()+1-tabs->width())<=2);
        for(int j=1;j<6;++j)assert(qAbs(bar->tabRect(j).width()-bar->tabRect(0).width())<=1);
    }
    for(int i=0;i<6;i++){
        tabs->setCurrentIndex(i);app.processEvents();
        qDebug()<<tabs->tabText(i)<<w.size()<<tabs->widget(i)->minimumSizeHint();
        if(argc>1)w.grab().save("/tmp/ax"+QString::number(i)+".png");
    }
    assert(w.size()==QSize(1280,680));
    auto lock=tabs->widget(2)->findChild<QCheckBox*>();assert(lock&&!lock->isChecked());
    tabs->setCurrentIndex(2);
    auto answer=[](QMessageBox::StandardButton choice){QTimer::singleShot(50,[choice]{auto box=qobject_cast<QMessageBox*>(QApplication::activeModalWidget());assert(box);box->button(choice)->click();});};
    answer(QMessageBox::Cancel);lock->click();assert(!lock->isChecked());
    answer(QMessageBox::Yes);lock->click();assert(lock->isChecked());
    tabs->setCurrentIndex(0);assert(!lock->isChecked());
    for(auto b:w.findChildren<QPushButton*>())if(b->text()=="Dark mode"){assert(b->focusPolicy()==Qt::TabFocus);b->setFocus();QMouseEvent down(QEvent::MouseButtonPress,QPointF(5,5),Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);QMouseEvent up(QEvent::MouseButtonRelease,QPointF(5,5),Qt::LeftButton,Qt::NoButton,Qt::NoModifier);app.sendEvent(b,&down);app.sendEvent(b,&up);app.processEvents();assert(!b->hasFocus());assert(store.settings().value("dark").toBool());if(argc>1)w.grab().save("/tmp/axdark.png");b->click();assert(!store.settings().value("dark").toBool());break;}
    tabs->setCurrentIndex(0);
    auto records=[&]{return store.cruise(store.settings().value("cruiseId").toString()).value("drops").toArray();};
    int expected=argc>1?100:1;
    QTimer::singleShot(6200,[&]{
        auto a=records();qDebug()<<a.size()<<"records";
        assert(file.size()==size&&a.size()==expected);
        assert(a.first().toObject().value("lon").toDouble()<-81.17);
        assert(file.open(QIODevice::Append));file.write("\r\n");file.close();
        for(auto timer:w.findChildren<QTimer*>())if(timer->interval()==30000)QMetaObject::invokeMethod(timer,"timeout");
    });
    QTimer::singleShot(12400,[&]{
        assert(records().size()==expected+1);qDebug()<<"Append passed";w.close();
    });
    return app.exec();
}
