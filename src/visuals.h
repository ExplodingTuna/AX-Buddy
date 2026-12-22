#pragma once
#include <QtWidgets>

namespace {
class ActionButton : public QPushButton {
public:
    explicit ActionButton(const QString &name):QPushButton(name){
        setFocusPolicy(Qt::TabFocus);
        setAutoDefault(false);
        setCursor(Qt::PointingHandCursor);
    }
protected:
    void mousePressEvent(QMouseEvent *event) override {
        if(hasFocus()) clearFocus();
        QPushButton::mousePressEvent(event);
    }
};
class DiagnosticSwitch : public QCheckBox {
public:
    DiagnosticSwitch():QCheckBox("Enable diagnostics"){
        setCursor(Qt::PointingHandCursor);
        setMinimumHeight(32);
    }
    QSize sizeHint() const override {return {fontMetrics().horizontalAdvance(text())+85,34};}
protected:
    bool hitButton(const QPoint &point) const override {return rect().contains(point);}
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);p.setBrush(QColor(isChecked()?"#078374":"#657788"));
        int y=height()/2;
        p.drawRoundedRect(4,y-12,46,24,12,12);
        p.setBrush(Qt::white);p.drawEllipse(QPoint(isChecked()?38:16,y),9,9);
        p.setPen(palette().color(QPalette::WindowText));auto f=font();f.setBold(true);p.setFont(f);
        p.drawText(rect().adjusted(60,0,0,0),Qt::AlignVCenter|Qt::AlignLeft,text());
        if(hasFocus()){p.setPen(QPen(QColor("#39b9ae"),2));p.setBrush(Qt::NoBrush);p.drawRoundedRect(2,y-14,50,28,14,14);}
    }
};
class TransmissionColors : public QSyntaxHighlighter {
public:
    explicit TransmissionColors(QTextDocument *d):QSyntaxHighlighter(d){}
    void highlightBlock(const QString &line) override {
        auto s=line.toLower();
        QColor c("#c5d7e6");
        if(s.contains("error")||s.contains("fail"))c=QColor("#ff998e");
        else if(s.contains("retry")||s.contains("disconnect")||s.contains("warning"))c=QColor("#ffcc72");
        else if(s.contains("success")||s.contains("uploaded")||s.contains("connected"))c=QColor("#65dfba");
        else if(s.contains("rasdial")||s.contains("ftp"))c=QColor("#80cbff");
        setFormat(0,line.size(),c);
    }
};
QIcon navIcon(int i,const QColor &ink){
    QPixmap image(48,48);image.fill(Qt::transparent);
    QPainter p(&image);p.scale(2,2);p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(ink,1.9,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
    switch(i){
    case 0: for(int x:{3,14})for(int y:{3,14})p.drawRoundedRect(x,y,7,7,1,1);break;
    case 1: p.drawEllipse(3,3,18,18);p.drawLine(12,7,12,12);p.drawLine(12,12,16,15);break;
    case 2: p.drawPolyline(QPolygon({{1,12},{6,12},{9,4},{14,20},{17,12},{23,12}}));break;
    case 3: p.drawRoundedRect(4,3,16,18,2,2);for(int y:{8,12,16})p.drawLine(8,y,16,y);break;
    case 4: p.drawPolygon(QPolygon({{2,5},{9,5},{12,8},{22,8},{22,20},{2,20}}));p.drawLine(2,11,22,11);break;
    case 5: for(int y:{5,12,19}){int x=y==12?16:8;p.drawLine(3,y,x-3,y);p.drawLine(x+3,y,21,y);p.drawEllipse(QPoint(x,y),2,2);}break;
    }
    p.end();return QIcon(image);
}
}

namespace {
class NavigationBar final : public QTabBar {
protected:
    QSize tabSizeHint(int index) const override {
        auto size=QTabBar::tabSizeHint(index);
        // Equal preferred widths let the expanding bar distribute extra pixels.
        size.setWidth(125);
        return size;
    }
    QSize minimumTabSizeHint(int index) const override {return tabSizeHint(index);}
};
class NavigationTabs final : public QTabWidget {
public:
    NavigationTabs(){
        setTabBar(new NavigationBar);
        setDocumentMode(true);
        tabBar()->setExpanding(true);
        tabBar()->setDrawBase(false);
        setElideMode(Qt::ElideRight);
    }
};
QString statusColor(bool dark,bool ok,bool unknown=false){
    if(unknown)return dark?"#b0bdcb":"#566477";
    if(ok)return dark?"#4ade80":"#157537";
    return dark?"#ff7777":"#bc252b";
}
}
