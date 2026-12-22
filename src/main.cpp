#include "window.h"
#include <QApplication>
#include <QStandardPaths>
#include <QLockFile>
#include <QDir>
#include <QMessageBox>
#include <QIcon>

int main(int argc,char** argv) {
    QApplication app(argc,argv);
    app.setStyle("Fusion");
    app.setApplicationName("AX Buddy");
    app.setApplicationVersion("0.2.2");
    app.setOrganizationName("AX Buddy");
    app.setWindowIcon(QIcon::fromTheme("ax-buddy",QIcon("/usr/share/icons/hicolor/scalable/apps/ax-buddy.svg")));
    QString root=QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    QDir().mkpath(root);
    QLockFile lock(root+"/instance.lock");
    lock.setStaleLockTime(0);
    if(!lock.tryLock(0)) {
        QMessageBox::information(nullptr,"AX Buddy","AX Buddy is already open in another session or cannot acquire its data lock.");
        return 1;
    }
    Storage store(root);
    QString error;
    if(!store.open(error)){QMessageBox::critical(nullptr,"AX Buddy",error);return 1;}
    MainWindow w(store);w.show();
    return app.exec();
}
