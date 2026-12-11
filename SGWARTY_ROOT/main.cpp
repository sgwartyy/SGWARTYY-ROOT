#include <QApplication>
#include <QMainWindow>
#include <QWidget>
#include <QFrame>
#include <QLabel>
#include <QPushButton>
#include <QProgressBar>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QTableWidget>
#include <QHeaderView>
#include <QTextEdit>
#include <QTimer>
#include <QDateTime>
#include <QMessageBox>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QSysInfo>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QHostInfo>
#include <QNetworkInterface>
#include <QDesktopServices>
#include <QUrl>
#include <QScrollArea>
#include <QStyle>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QElapsedTimer>
#include <cstring>
#include <cstdlib>

#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#include <tlhelp32.h>
#include <psapi.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <dxgi.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <intrin.h>
#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "pdh.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "psapi.lib")
#endif

static const char *APP_STYLE = R"(
* { font-family: "Segoe UI"; }
QMainWindow, QWidget#root { background:#090c13; color:#e9ecf5; }
QFrame#sidebar { background:#0e1420; border:1px solid #1e293b; border-radius:18px; }
QFrame#card { background:#111927; border:1px solid #202d42; border-radius:16px; }
QFrame#hero { background:qlineargradient(x1:0,y1:0,x2:1,y2:1,stop:0 #21183d,stop:0.55 #151d32,stop:1 #10243a); border:1px solid #40356a; border-radius:18px; }
QLabel#brand { color:#c2a8ff; font-size:24px; font-weight:900; letter-spacing:2px; }
QLabel#eyebrow { color:#8f9bb2; font-size:11px; font-weight:700; letter-spacing:1px; }
QLabel#pageTitle { color:#f5f3ff; font-size:25px; font-weight:800; }
QLabel#metric { color:#f4f2ff; font-size:30px; font-weight:800; }
QLabel#muted { color:#8793aa; font-size:12px; }
QLabel#good { color:#75e0b0; font-weight:700; }
QPushButton { background:#151f30; color:#dce4f5; border:1px solid #293852; border-radius:10px; padding:11px 13px; text-align:left; font-weight:600; }
QPushButton:hover { background:#222e45; border-color:#9474f4; }
QPushButton#activeNav { background:#302451; color:#d9caff; border:1px solid #7054b9; }
QPushButton#primary { background:#7858dc; color:white; border:0; font-weight:800; padding:13px 16px; }
QPushButton#primary:hover { background:#9275ed; }
QPushButton#danger { background:#3a202b; color:#ffb6c4; border:1px solid #754052; }
QProgressBar { background:#263248; border:0; border-radius:5px; height:9px; text-align:center; }
QProgressBar::chunk { background:#a78bfa; border-radius:5px; }
QTextEdit, QTableWidget { background:#0c121d; color:#d5deef; border:1px solid #26334a; border-radius:12px; padding:8px; gridline-color:#202b3d; }
QHeaderView::section { background:#151f30; color:#aebbd1; border:0; padding:8px; font-weight:700; }
QTableWidget::item { padding:6px; }
QScrollBar:vertical { background:#0b111b; width:9px; margin:0; }
QScrollBar::handle:vertical { background:#35425b; min-height:25px; border-radius:4px; }
QStatusBar { background:#0e1420; color:#8290a8; border-top:1px solid #1e293b; }
)";

struct Stats {
    double cpu=0, ram=0, ramUsed=0, ramTotal=0, diskUsed=0, diskFree=0, diskTotal=0;
    double gpu=0, downKB=0, upKB=0;
    QString cpuName="Определяется...", gpuName="Определяется...", os=QSysInfo::prettyProductName();
    QString cpuTemp="Недоступно", gpuTemp="Недоступно";
};

class HardwareReader {
public:
#ifdef Q_OS_WIN
    ULONGLONG prevIdle=0, prevKernel=0, prevUser=0;
    bool cpuFirst=true;
    ULONG64 prevRx=0, prevTx=0;
    bool netFirst=true;
    PDH_HQUERY gpuQuery=nullptr;
    PDH_HCOUNTER gpuCounter=nullptr;
    bool gpuPdhReady=false;
    HardwareReader() {
        int regs[4]={}; char brand[49]={};
        for(int i=0;i<3;i++){ __cpuid(regs,0x80000002+i); memcpy(brand+i*16,regs,16); }
        cpuName=QString::fromLocal8Bit(brand).trimmed();
        IDXGIFactory *factory=nullptr;
        if(SUCCEEDED(CreateDXGIFactory(__uuidof(IDXGIFactory),(void**)&factory))){
            IDXGIAdapter *adapter=nullptr;
            if(factory->EnumAdapters(0,&adapter)==S_OK){
                DXGI_ADAPTER_DESC desc{};
                if(SUCCEEDED(adapter->GetDesc(&desc))) gpuName=QString::fromWCharArray(desc.Description);
                adapter->Release();
            }
            factory->Release();
        }
        if(PdhOpenQueryW(nullptr,0,&gpuQuery)==ERROR_SUCCESS) {
            if(PdhAddEnglishCounterW(gpuQuery,L"\\GPU Engine(*)\\Utilization Percentage",0,&gpuCounter)==ERROR_SUCCESS)
                gpuPdhReady=true;
        }
    }
    ~HardwareReader(){ if(gpuQuery) PdhCloseQuery(gpuQuery); }
#endif
    Stats read() {
        Stats s;
#ifdef Q_OS_WIN
        s.cpuName=cpuName; s.gpuName=gpuName; s.os=QSysInfo::prettyProductName();
        MEMORYSTATUSEX m{}; m.dwLength=sizeof(m);
        if(GlobalMemoryStatusEx(&m)){
            s.ram=double(m.dwMemoryLoad);
            s.ramTotal=double(m.ullTotalPhys)/(1024.0*1024*1024);
            s.ramUsed=double(m.ullTotalPhys-m.ullAvailPhys)/(1024.0*1024*1024);
        }
        FILETIME idle{},kernel{},user{};
        if(GetSystemTimes(&idle,&kernel,&user)){
            auto cv=[](FILETIME f)->ULONGLONG{return (ULONGLONG(f.dwHighDateTime)<<32)|f.dwLowDateTime;};
            ULONGLONG i=cv(idle),k=cv(kernel),u=cv(user);
            if(!cpuFirst){
                ULONGLONG total=(k-prevKernel)+(u-prevUser), id=i-prevIdle;
                if(total) s.cpu=qBound(0.0,100.0*double(total-id)/double(total),100.0);
            }
            prevIdle=i;prevKernel=k;prevUser=u;cpuFirst=false;
        }
        QStorageInfo d(QStorageInfo::root());
        if(d.isValid()&&d.isReady()&&d.bytesTotal()>0){
            s.diskTotal=double(d.bytesTotal())/1073741824.0;
            s.diskFree=double(d.bytesAvailable())/1073741824.0;
            s.diskUsed=100.0*(1.0-double(d.bytesAvailable())/double(d.bytesTotal()));
        }
        if(gpuPdhReady && PdhCollectQueryData(gpuQuery)==ERROR_SUCCESS){
            DWORD bytes=0,count=0;
            PdhGetFormattedCounterArrayW(gpuCounter,PDH_FMT_DOUBLE,&bytes,&count,nullptr);
            if(bytes>0){
                auto *items=(PDH_FMT_COUNTERVALUE_ITEM_W*)malloc(bytes);
                if(items && PdhGetFormattedCounterArrayW(gpuCounter,PDH_FMT_DOUBLE,&bytes,&count,items)==ERROR_SUCCESS){
                    double total=0;
                    for(DWORD i=0;i<count;i++) if(items[i].FmtValue.CStatus==ERROR_SUCCESS) total+=items[i].FmtValue.doubleValue;
                    s.gpu=qBound(0.0,total,100.0);
                }
                free(items);
            }
        }
        MIB_IF_TABLE2 *table=nullptr;
        if(GetIfTable2(&table)==NO_ERROR && table){
            ULONG64 rx=0,tx=0;
            for(ULONG i=0;i<table->NumEntries;i++){
                auto &r=table->Table[i];
                if(r.OperStatus==IfOperStatusUp && r.Type!=IF_TYPE_SOFTWARE_LOOPBACK){
                    rx+=r.InOctets; tx+=r.OutOctets;
                }
            }
            if(!netFirst){
                s.downKB=double(rx-prevRx)/1024.0;
                s.upKB=double(tx-prevTx)/1024.0;
            }
            prevRx=rx;prevTx=tx;netFirst=false;
            FreeMibTable(table);
        }
#else
        s.os=QSysInfo::prettyProductName();
#endif
        return s;
    }
private:
#ifdef Q_OS_WIN
    QString cpuName, gpuName;
#endif
};

static QLabel *makeLabel(QString text, QString id={}) {
    auto *l=new QLabel(text); if(!id.isEmpty()) l->setObjectName(id); return l;
}
static QFrame *metricCard(QString caption,QLabel **value,QProgressBar **bar=nullptr) {
    auto *f=new QFrame; f->setObjectName("card");
    auto *v=new QVBoxLayout(f); v->setContentsMargins(17,15,17,15); v->setSpacing(8);
    v->addWidget(makeLabel(caption,"eyebrow"));
    *value=makeLabel("--","metric"); v->addWidget(*value);
    if(bar){*bar=new QProgressBar;(*bar)->setRange(0,100);(*bar)->setTextVisible(false);v->addWidget(*bar);}
    else v->addStretch();
    f->setMinimumHeight(125); return f;
}

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    MainWindow() {
        setWindowTitle("SGWARTY ROOT"); setMinimumSize(1080,700); resize(1280,820);
        setStyleSheet(APP_STYLE);
        auto *root=new QWidget; root->setObjectName("root"); setCentralWidget(root);
        auto *outer=new QHBoxLayout(root); outer->setContentsMargins(18,18,18,14); outer->setSpacing(16);
        auto *side=new QFrame; side->setObjectName("sidebar"); side->setFixedWidth(225);
        auto *sv=new QVBoxLayout(side); sv->setContentsMargins(16,22,16,16); sv->setSpacing(9);
        sv->addWidget(makeLabel("SGWARTY","brand"));
        sv->addWidget(makeLabel("ROOT  /  PC CONTROL","eyebrow"));
        sv->addSpacing(25);
        const QStringList nav={"⌂   Обзор","▦   Оборудование","⌁   Интернет","⚡   Оптимизация","▤   Процессы","ⓘ   О программе"};
        for(int i=0;i<nav.size();++i){
            auto *b=new QPushButton(nav[i]); b->setCursor(Qt::PointingHandCursor);
            if(i==0)b->setObjectName("activeNav");
            navButtons<<b;
            connect(b,&QPushButton::clicked,this,[this,i]{showPage(i);});
            sv->addWidget(b);
        }
        sv->addStretch();
        sv->addWidget(makeLabel("BUILD 1.0  •  WINDOWS","eyebrow"));
        auto *right=new QVBoxLayout; right->setSpacing(10);
        pages=new QStackedWidget;
        pages->addWidget(dashboard()); pages->addWidget(hardwarePage()); pages->addWidget(networkPage());
        pages->addWidget(optimizerPage()); pages->addWidget(processPage()); pages->addWidget(aboutPage());
        right->addWidget(pages,1);
        outer->addWidget(side); outer->addLayout(right,1);
        statusBar()->showMessage("● SGWARTY ROOT запущен • мониторинг обновляется каждую секунду");
        connect(&timer,&QTimer::timeout,this,[this]{updateStats();});
        timer.start(1000); updateStats();
    }
private:
    HardwareReader reader;
    QTimer timer;
    QStackedWidget *pages=nullptr;
    QList<QPushButton*> navButtons;
    QLabel *cpuVal=nullptr,*ramVal=nullptr,*diskVal=nullptr,*gpuVal=nullptr,*netVal=nullptr;
    QProgressBar *cpuBar=nullptr,*ramBar=nullptr,*diskBar=nullptr,*gpuBar=nullptr;
    QLabel *cpuInfo=nullptr,*gpuInfo=nullptr,*osInfo=nullptr,*tempInfo=nullptr,*diskInfo=nullptr,*netInfo=nullptr;
    QTextEdit *networkText=nullptr;
    QTableWidget *processTable=nullptr;
    Stats last;

    QWidget *dashboard(){
        auto *w=new QWidget;auto *v=new QVBoxLayout(w);v->setSpacing(15);
        v->addWidget(makeLabel("Обзор системы","pageTitle"));
        auto *hero=new QFrame;hero->setObjectName("hero");auto *hv=new QVBoxLayout(hero);hv->setContentsMargins(22,18,22,18);
        hv->addWidget(makeLabel("SGWARTY ROOT  /  LIVE SYSTEM STATUS","eyebrow"));
        auto *big=makeLabel("Ваш компьютер под контролем","pageTitle");big->setStyleSheet("font-size:23px;color:#eee8ff;font-weight:800;");
        hv->addWidget(big);
        hv->addWidget(makeLabel("Мониторинг ресурсов, диагностика сети и безопасные инструменты обслуживания.","muted"));
        v->addWidget(hero);
        auto *g=new QGridLayout;g->setSpacing(12);
        g->addWidget(metricCard("CPU LOAD",&cpuVal,&cpuBar),0,0);
        g->addWidget(metricCard("RAM USAGE",&ramVal,&ramBar),0,1);
        g->addWidget(metricCard("GPU LOAD",&gpuVal,&gpuBar),0,2);
        g->addWidget(metricCard("SYSTEM DRIVE",&diskVal,&diskBar),1,0);
        g->addWidget(metricCard("NETWORK DOWNLOAD",&netVal),1,1);
        auto *info=new QFrame;info->setObjectName("card");auto *iv=new QVBoxLayout(info);
        iv->addWidget(makeLabel("СВЕДЕНИЯ О СИСТЕМЕ","eyebrow"));
        cpuInfo=makeLabel("CPU: —","muted");gpuInfo=makeLabel("GPU: —","muted");osInfo=makeLabel("OS: —","muted");
        iv->addWidget(cpuInfo);iv->addWidget(gpuInfo);iv->addWidget(osInfo);
        g->addWidget(info,1,2);
        v->addLayout(g);v->addStretch();return w;
    }
    QWidget *hardwarePage(){
        auto *w=new QWidget;auto *v=new QVBoxLayout(w);v->addWidget(makeLabel("Мониторинг оборудования","pageTitle"));
        auto *f=new QFrame;f->setObjectName("card");auto *l=new QVBoxLayout(f);
        cpuInfo=makeLabel("Процессор: —","muted");gpuInfo=makeLabel("Видеокарта: —","muted");
        tempInfo=makeLabel("Температуры CPU/GPU: стандартный API Windows не предоставляет универсальные показания датчиков.","muted");
        diskInfo=makeLabel("Диск: —","muted");
        l->addWidget(cpuInfo);l->addWidget(gpuInfo);l->addWidget(diskInfo);l->addWidget(tempInfo);
        l->addWidget(makeLabel("Загрузка GPU доступна, если драйвер предоставляет счётчики Windows GPU Engine.","muted"));
        v->addWidget(f);v->addStretch();return w;
    }
    QWidget *networkPage(){
        auto *w=new QWidget;auto *v=new QVBoxLayout(w);v->addWidget(makeLabel("Диагностика интернета","pageTitle"));
        v->addWidget(makeLabel("Проверка DNS, сетевых адаптеров, ping и текущей скорости передачи данных.","muted"));
        auto *run=new QPushButton("ЗАПУСТИТЬ ПОЛНУЮ ДИАГНОСТИКУ");run->setObjectName("primary");
        connect(run,&QPushButton::clicked,this,[this]{runNetworkTest();});v->addWidget(run);
        networkText=new QTextEdit;networkText->setReadOnly(true);networkText->setPlaceholderText("Нажмите кнопку, чтобы проверить соединение...");v->addWidget(networkText,1);
        return w;
    }
    QWidget *optimizerPage(){
        auto *w=new QWidget;auto *v=new QVBoxLayout(w);v->addWidget(makeLabel("Оптимизация и обслуживание","pageTitle"));
        v->addWidget(makeLabel("Только прозрачные действия с подтверждением. Никаких скрытых твиков реестра или отключения служб.","muted"));
        auto *clean=new QPushButton("Очистить временные файлы пользователя");clean->setObjectName("primary");
        connect(clean,&QPushButton::clicked,this,[this]{cleanTemp();});v->addWidget(clean);
        auto *startup=new QPushButton("Открыть настройки автозагрузки Windows");
        connect(startup,&QPushButton::clicked,this,[]{QDesktopServices::openUrl(QUrl("ms-settings:startupapps"));});v->addWidget(startup);
        auto *storage=new QPushButton("Открыть параметры хранилища");
        connect(storage,&QPushButton::clicked,this,[]{QDesktopServices::openUrl(QUrl("ms-settings:storagesense"));});v->addWidget(storage);
        auto *task=new QPushButton("Открыть Диспетчер задач");
        connect(task,&QPushButton::clicked,this,[]{QProcess::startDetached("taskmgr");});v->addWidget(task);
        v->addStretch();return w;
    }
    QWidget *processPage(){
        auto *w=new QWidget;auto *v=new QVBoxLayout(w);v->addWidget(makeLabel("Запущенные процессы","pageTitle"));
        auto *refresh=new QPushButton("Обновить список");refresh->setObjectName("primary");
        connect(refresh,&QPushButton::clicked,this,[this]{loadProcesses();});v->addWidget(refresh);
        processTable=new QTableWidget(0,3);processTable->setHorizontalHeaderLabels({"Процесс","PID","Память"});
        processTable->horizontalHeader()->setSectionResizeMode(0,QHeaderView::Stretch);
        processTable->horizontalHeader()->setSectionResizeMode(1,QHeaderView::ResizeToContents);
        processTable->horizontalHeader()->setSectionResizeMode(2,QHeaderView::ResizeToContents);
        processTable->setEditTriggers(QAbstractItemView::NoEditTriggers);processTable->setSelectionBehavior(QAbstractItemView::SelectRows);
        v->addWidget(processTable,1);
        auto *end=new QPushButton("Завершить выбранный процесс");end->setObjectName("danger");
        connect(end,&QPushButton::clicked,this,[this]{endSelectedProcess();});v->addWidget(end);
        return w;
    }
    QWidget *aboutPage(){
        auto *w=new QWidget;auto *v=new QVBoxLayout(w);v->addWidget(makeLabel("О программе","pageTitle"));
        auto *f=new QFrame;f->setObjectName("hero");auto *l=new QVBoxLayout(f);
        l->addWidget(makeLabel("SGWARTY ROOT","brand"));
        l->addWidget(makeLabel("Windows utility suite • Version 1.0","muted"));
        l->addWidget(makeLabel("Мониторинг CPU/RAM/GPU, место на диске, скорость сети, DNS и ping, безопасная очистка временных файлов, быстрые системные переходы и просмотр процессов.","muted"));
        l->addWidget(makeLabel("Ограничения датчиков: показания температур зависят от оборудования и драйверов. Если универсальный доступ отсутствует, приложение не выдумывает температуру.","muted"));
        v->addWidget(f);v->addStretch();return w;
    }
    void showPage(int n){
        pages->setCurrentIndex(n);
        for(int i=0;i<navButtons.size();++i)navButtons[i]->setObjectName(i==n?"activeNav":"");
        for(auto *b:navButtons){b->style()->unpolish(b);b->style()->polish(b);}
        if(n==4)loadProcesses();
    }
    void updateStats(){
        last=reader.read();
        if(cpuVal){cpuVal->setText(QString::number(last.cpu,'f',0)+"%");cpuBar->setValue(int(last.cpu));}
        if(ramVal){ramVal->setText(QString::number(last.ram,'f',0)+"%");ramBar->setValue(int(last.ram));}
        if(gpuVal){gpuVal->setText(QString::number(last.gpu,'f',0)+"%");gpuBar->setValue(int(last.gpu));}
        if(diskVal){diskVal->setText(QString::number(last.diskUsed,'f',0)+"%");diskBar->setValue(int(last.diskUsed));}
        if(netVal)netVal->setText(QString::number(last.downKB/1024.0,'f',2)+" MB/s");
        if(cpuInfo)cpuInfo->setText("CPU: "+last.cpuName+"   |   загрузка "+QString::number(last.cpu,'f',0)+"%");
        if(gpuInfo)gpuInfo->setText("GPU: "+last.gpuName+"   |   загрузка "+QString::number(last.gpu,'f',0)+"%");
        if(osInfo)osInfo->setText("ОС: "+last.os+"   |   RAM "+QString::number(last.ramUsed,'f',1)+" / "+QString::number(last.ramTotal,'f',1)+" ГБ");
        if(diskInfo)diskInfo->setText("Системный диск: "+QString::number(last.diskTotal-last.diskFree,'f',1)+" ГБ занято из "+QString::number(last.diskTotal,'f',1)+" ГБ; свободно "+QString::number(last.diskFree,'f',1)+" ГБ");
    }
    void runNetworkTest(){
        QString r="SGWARTY ROOT — ОТЧЁТ ДИАГНОСТИКИ\n"+QDateTime::currentDateTime().toString("dd.MM.yyyy hh:mm:ss")+"\n\n";
        r+="1. СЕТЕВЫЕ АДАПТЕРЫ\n";
        for(const auto &iface:QNetworkInterface::allInterfaces()){
            if(!(iface.flags()&QNetworkInterface::IsUp))continue;
            r+="• "+iface.humanReadableName()+" | "+iface.hardwareAddress()+"\n";
            for(const auto &a:iface.addressEntries())r+="   IP: "+a.ip().toString()+"\n";
        }
        r+="\n2. DNS lookup example.com\n";
        auto dns=QHostInfo::fromName("example.com");
        if(dns.error()==QHostInfo::NoError){for(auto ip:dns.addresses())r+="• "+ip.toString()+"\n";}
        else r+="Ошибка DNS: "+dns.errorString()+"\n";
        r+="\n3. PING 1.1.1.1 (4 пакета)\n";
        QProcess p;
#ifdef Q_OS_WIN
        p.start("ping",{"-n","4","-w","1800","1.1.1.1"});
#else
        p.start("ping",{"-c","4","-W","2","1.1.1.1"});
#endif
        if(p.waitForStarted(2000)&&p.waitForFinished(11000)){
            r+=QString::fromLocal8Bit(p.readAllStandardOutput());
            r+=QString::fromLocal8Bit(p.readAllStandardError());
        }else{p.kill();r+="Ping завершился по тайм-ауту или недоступен.\n";}
        r+="\n4. ТЕКУЩАЯ СКОРОСТЬ ИНТЕРФЕЙСА\n";
        r+="Download: "+QString::number(last.downKB/1024.0,'f',2)+" MB/s\n";
        r+="Upload: "+QString::number(last.upKB/1024.0,'f',2)+" MB/s\n";
        r+="\nПримечание: скорость — текущий сетевой трафик устройства, а не максимальная скорость тарифа.\n";
        networkText->setPlainText(r);
    }
    void cleanTemp(){
        auto answer=QMessageBox::warning(this,"Подтверждение очистки",
          "Удалить файлы из временной папки текущего пользователя?\nЗанятые системой файлы будут пропущены.",
          QMessageBox::Yes|QMessageBox::No,QMessageBox::No);
        if(answer!=QMessageBox::Yes)return;
        QDir d(QStandardPaths::writableLocation(QStandardPaths::TempLocation));
        int removed=0;
        for(const auto &name:d.entryList(QDir::Files|QDir::NoDotAndDotDot))
            if(QFile::remove(d.filePath(name)))removed++;
        QMessageBox::information(this,"Очистка завершена","Удалено файлов: "+QString::number(removed));
    }
    void loadProcesses(){
#ifdef Q_OS_WIN
        processTable->setRowCount(0);
        HANDLE snap=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
        if(snap==INVALID_HANDLE_VALUE)return;
        PROCESSENTRY32W pe{};pe.dwSize=sizeof(pe);
        if(Process32FirstW(snap,&pe)){
            do{
                SIZE_T mem=0;HANDLE h=OpenProcess(PROCESS_QUERY_INFORMATION|PROCESS_VM_READ,FALSE,pe.th32ProcessID);
                if(h){PROCESS_MEMORY_COUNTERS pm{};pm.cb=sizeof(pm);if(GetProcessMemoryInfo(h,&pm,sizeof(pm)))mem=pm.WorkingSetSize;CloseHandle(h);}
                int row=processTable->rowCount();processTable->insertRow(row);
                processTable->setItem(row,0,new QTableWidgetItem(QString::fromWCharArray(pe.szExeFile)));
                processTable->setItem(row,1,new QTableWidgetItem(QString::number(pe.th32ProcessID)));
                processTable->setItem(row,2,new QTableWidgetItem(QString::number(double(mem)/1048576.0,'f',1)+" MB"));
            }while(Process32NextW(snap,&pe));
        }
        CloseHandle(snap);
#endif
    }
    void endSelectedProcess(){
#ifdef Q_OS_WIN
        int row=processTable->currentRow();if(row<0)return;
        DWORD pid=processTable->item(row,1)->text().toULong();
        QString name=processTable->item(row,0)->text();
        if(pid==0||pid==4){QMessageBox::warning(this,"Запрещено","Этот системный процесс нельзя завершить из приложения.");return;}
        if(QMessageBox::question(this,"Завершение процесса","Завершить "+name+"?\nНесохранённые данные приложения могут быть потеряны.",
           QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return;
        HANDLE h=OpenProcess(PROCESS_TERMINATE,FALSE,pid);
        if(!h){QMessageBox::warning(this,"Ошибка","Нет прав для завершения процесса.");return;}
        BOOL ok=TerminateProcess(h,1);CloseHandle(h);
        QMessageBox::information(this,"Результат",ok?"Команда завершения отправлена.":"Не удалось завершить процесс.");
        loadProcesses();
#endif
    }
};

#include "main.moc"

int main(int argc,char *argv[]){
    QApplication app(argc,argv);
    QApplication::setApplicationName("SGWARTY ROOT");
    QApplication::setOrganizationName("SGWARTY");
    MainWindow w;w.show();
    return app.exec();
}
