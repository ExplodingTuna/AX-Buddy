#pragma once
#include "storage.h"
#include "estimator.h"
#include "monitor.h"
#include "cruise_files.h"
#include <QtWidgets>
#include <QSerialPort>
#include <QFutureWatcher>
#include <QTimer>
#include <QJsonArray>

class MainWindow : public QMainWindow {
public:
    explicit MainWindow(Storage& store);
protected:
    void closeEvent(QCloseEvent*) override;
private:
    Storage& store;
    QJsonObject settings, cruise;
    QString cruiseId;
    QTabWidget* tabs=nullptr;
    QLabel *clockUtc=nullptr,*clockLocal=nullptr,*clockDate=nullptr,*warnLabel=nullptr,*autoInfo=nullptr,*status=nullptr;
    QTableWidget *comTable=nullptr,*rdpTable=nullptr;
    QPlainTextEdit *autoOutput=nullptr,*quickNote=nullptr;
    QPushButton *autoStart=nullptr,*autoStop=nullptr;
    QCheckBox* rawLog=nullptr;
    bool autoPaused=false;
    bool rebuilding=false;
    bool amverseasDetected=false;
    QString clearedAutoText;
    AutoStatus autoState;
    QFutureWatcher<QStringList> rdpWatcher;
    QFutureWatcher<AutoStatus> autoWatcher;
    QTimer tick,monitorTimer,rdpTimer;
    // estimator
    QSpinBox* probes=nullptr;
    QDoubleSpinBox* nextMinutes=nullptr;
    QComboBox* direction=nullptr;
    QTableWidget *dropTable=nullptr,*projectTable=nullptr;
    QLabel *emptyTime=nullptr,*reserveInfo=nullptr;
    QLabel *motion=nullptr,*refill=nullptr,*transition=nullptr;
    QDateTimeEdit* dropTime=nullptr;
    QLineEdit *dropLat=nullptr,*dropLon=nullptr;
    ax::Estimate estimate;
    QDateTime estimateAt;
    bool updatingDrops=false;
    // notes
    QTableWidget *notesTable=nullptr;
    QPlainTextEdit* noteText=nullptr;
    QDateTimeEdit* noteTime=nullptr;
    QLineEdit* noteSearch=nullptr;
    QComboBox* noteMode=nullptr;
    int editingNote=-1;
    // serial
    QSerialPort serial;
    QComboBox *serialDevice=nullptr,*baud=nullptr,*preset=nullptr,*parity=nullptr,*bits=nullptr,*stopBits=nullptr,*scanPorts=nullptr;
    QPlainTextEdit* serialOutput=nullptr;
    QTableWidget* scanResults=nullptr;
    QCheckBox *hexView=nullptr,*serialPause=nullptr,*timestamps=nullptr;
    QList<QCheckBox*> baudChecks;
    QLabel *diagStatus=nullptr;
    QCheckBox *unlock=nullptr;
    QLabel *historyStatus=nullptr;
    QPushButton *themeButton=nullptr;
    QString checkedAt="pending",rdpAt="pending";
    void pollHistory();
    bool diagnosticConfirmed=false, scanning=false;
    QList<QPair<QString,int>> scanJobs;
    QByteArray scanData;
    QTimer scanTimer;
    QString currentScanDevice;
    int currentScanBaud=0;
    // files
    QList<FileGroup> fileGroups;
    QTableWidget* filesTable=nullptr;
    QLineEdit* destination=nullptr;
    QLabel* fileStatus=nullptr;
    QFutureWatcher<QList<FileGroup>> fileWatcher;
    QFutureWatcher<QStringList> exportWatcher;
    QPushButton *scanFilesButton=nullptr,*exportButton=nullptr;
    // settings
    QWidget* settingsPage=nullptr;
    QStackedWidget* settingStack=nullptr;
    QLineEdit *cruiseName=nullptr;
    QDateEdit *startDate=nullptr;
    QComboBox* cruiseSelect=nullptr;
    QTableWidget *planTable=nullptr,*equipmentTable=nullptr,*pathsTable=nullptr;
    QComboBox* forwardDirection=nullptr;
    QMap<QString,QLineEdit*> pathFields;
    QMap<QString,QSpinBox*> numberFields;
    QCheckBox* dark=nullptr;
    QStringList lastWarnings;
    QMap<QString,QString> previousComStatus;
    QString lastAutoProcess;
    QStringList lastRdpStatus;
    int previousTab=0;
    void build();
    QWidget* dashboard();
    QWidget* estimatorPage();
    QWidget* diagnostics();
    QWidget* riderLog();
    QWidget* cruiseFiles();
    QWidget* settingsWidget();
    void applyStyle();
    void refreshClock();
    void refreshMonitor();
    void displayAuto();
    void refreshRdp();
    void refreshWarnings();
    void refreshCom();
    void event(QString message);
    bool persist();
    void loadCruise(QString id);
    bool requireCruise();
    void refreshDrops();
    void calculate(bool resetCountdown=true);
    void renderEstimate();
    void saveDropOrder();
    void addDrop();
    void refreshNotes();
    void addNote(QString body,QDateTime time,int index=-1);
    void refreshSerialDevices();
    void setSerialPreset();
    bool openSerial(const QString& device,int rate,bool scanningPort);
    void stopDiagnostics();
    void startScan();
    void nextScan();
    void endScanJob();
    void scanCruise();
    void renderFiles();
    void collectFiles();
    void saveSettings();
    void syncSettings();
    void setCruise();
    void importSettings();
    void exportSettings();
    void backupCruise();
    void restoreCruise();
};
