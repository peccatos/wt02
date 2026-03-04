#include "ResourceWidget.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QProcess>
#include <QMouseEvent>
#include <QSvgRenderer>
#include <QPainter>
#include <QPixmap>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QApplication>
#include <QDialog>
#include <QLineEdit>
#include <QFileDialog>
#include <QPushButton>
#include <QLabel>
#include <tlhelp32.h>
#include <psapi.h>
#include <pdhmsg.h>
#include <algorithm>

// Вшитые SVG иконки (Lucide React)
const QString iconVPN = R"(<svg xmlns="http://www.w3.org/2000/svg" width="20" height="20" viewBox="0 0 24 24" fill="none" stroke="#b4b4b4" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><circle cx="7.5" cy="15.5" r="5.5"/><path d="m21 2-9.6 9.6"/><path d="m15.5 7.5 2.3 2.3a1 1 0 0 0 1.4 0l2.1-2.1a1 1 0 0 0 0-1.4L19 4"/></svg>)";
const QString iconTaskMgr = R"(<svg xmlns="http://www.w3.org/2000/svg" width="20" height="20" viewBox="0 0 24 24" fill="none" stroke="#b4b4b4" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="M22 12h-2.48a2 2 0 0 0-1.93 1.46l-2.35 8.36a.25.25 0 0 1-.48 0L9.24 2.18a.25.25 0 0 0-.48 0l-2.35 8.36A2 2 0 0 1 4.48 12H2"/></svg>)";
const QString iconCollapse = R"(<svg xmlns="http://www.w3.org/2000/svg" width="20" height="20" viewBox="0 0 24 24" fill="none" stroke="#b4b4b4" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="m18 15-6-6-6 6"/></svg>)";
const QString iconExpand = R"(<svg xmlns="http://www.w3.org/2000/svg" width="20" height="20" viewBox="0 0 24 24" fill="none" stroke="#b4b4b4" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="m6 9 6 6 6-6"/></svg>)";
const QString iconClose = R"(<svg xmlns="http://www.w3.org/2000/svg" width="20" height="20" viewBox="0 0 24 24" fill="none" stroke="#b4b4b4" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="M18 6 6 18"/><path d="m6 6 12 12"/></svg>)";
const QString iconServer = R"(<svg xmlns="http://www.w3.org/2000/svg" width="16" height="16" viewBox="0 0 24 24" fill="none" stroke="#b4b4b4" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><rect width="20" height="8" x="2" y="2" rx="2" ry="2"/><rect width="20" height="8" x="2" y="14" rx="2" ry="2"/><line x1="6" x2="6.01" y1="6" y2="6"/><line x1="6" x2="6.01" y1="18" y2="18"/></svg>)";
const QString iconChevronDown = R"(<svg xmlns="http://www.w3.org/2000/svg" width="16" height="16" viewBox="0 0 24 24" fill="none" stroke="#b4b4b4" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="m6 9 6 6 6-6"/></svg>)";
const QString iconChevronUp = R"(<svg xmlns="http://www.w3.org/2000/svg" width="16" height="16" viewBox="0 0 24 24" fill="none" stroke="#b4b4b4" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="m18 15-6-6-6 6"/></svg>)";

ResourceWidget::ResourceWidget(QWidget *parent)
    : QWidget(parent), isExpanded(true), hasGPU(true), vpnPath("ms-settings:network-vpn") {
    
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
    setAttribute(Qt::WA_TranslucentBackground);

    loadConfig();
    
    // Инициализация GPU монитора
    hasGPU = gpuMonitor.init();

    setupUI();

#ifdef Q_OS_WIN
    initCPUTracking();
    initDiskTracking();
    lastInOctets = 0;
    lastOutOctets = 0;
    lastNetTime = 0;
#endif

    updateTimer = new QTimer(this);
    connect(updateTimer, &QTimer::timeout, this, &ResourceWidget::updateSystemStats);
    updateTimer->start(1000);
    updateSystemStats();
}

ResourceWidget::~ResourceWidget() {
#ifdef Q_OS_WIN
    if (pdhInitialized) {
        PdhCloseQuery(pdhQuery);
    }
#endif
}

void ResourceWidget::loadConfig() {
    QFile configFile("config.json");
    if (configFile.open(QIODevice::ReadOnly)) {
        QByteArray data = configFile.readAll();
        QJsonDocument doc(QJsonDocument::fromJson(data));
        QJsonObject json = doc.object();
        if (json.contains("vpn_path")) {
            vpnPath = json["vpn_path"].toString();
        }
        // Если в конфиге жестко задано скрыть GPU
        if (json.contains("force_hide_gpu") && json["force_hide_gpu"].toBool()) {
            hasGPU = false;
        }
    }
}

QIcon ResourceWidget::createSvgIcon(const QString &svgString) {
    QSvgRenderer renderer(svgString.toUtf8());
    QPixmap pixmap(24, 24);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    renderer.render(&painter);
    return QIcon(pixmap);
}

void ResourceWidget::setupUI() {
    QVBoxLayout *mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(10, 10, 10, 10);
    mainLayout->setSizeConstraint(QLayout::SetFixedSize); // Гарантирует сжатие окна при скрытии элементов

    QWidget *bgWidget = new QWidget(this);
    bgWidget->setObjectName("bgWidget");
    bgWidget->setStyleSheet("#bgWidget { background-color: white; border-radius: 16px; border: 1px solid #e5e5e5; }");
    
    QVBoxLayout *bgLayout = new QVBoxLayout(bgWidget);
    bgLayout->setContentsMargins(16, 12, 16, 16);
    bgLayout->setSpacing(12);

    // --- ВЕРХНЯЯ ПАНЕЛЬ ---
    QHBoxLayout *topLayout = new QHBoxLayout();

    // Wi-Fi
    wifiWidget = new QWidget(this);
    wifiWidget->setObjectName("wifiFrame");
    wifiWidget->setStyleSheet("#wifiFrame { border: 1px solid #e5e5e5; border-radius: 12px; background-color: transparent; }");
    QHBoxLayout *wifiLayout = new QHBoxLayout(wifiWidget);
    wifiLayout->setContentsMargins(12, 4, 12, 4);
    QLabel *wifiIconLabel = new QLabel("Wi-Fi");
    wifiIconLabel->setStyleSheet("color: #a3a3a3; font-weight: bold; font-size: 12px; border: none;");
    wifiValueLabel = new QLabel("0 Мбит/с");
    wifiValueLabel->setStyleSheet("color: #a3a3a3; font-size: 12px; border: none;");
    wifiLayout->addWidget(wifiIconLabel);
    wifiLayout->addSpacing(10);
    wifiLayout->addWidget(wifiValueLabel);

    // Disk
    diskWidget = new QWidget(this);
    diskWidget->setObjectName("diskFrame");
    diskWidget->setStyleSheet("#diskFrame { border: 1px solid #e5e5e5; border-radius: 12px; background-color: transparent; }");
    QHBoxLayout *diskLayout = new QHBoxLayout(diskWidget);
    diskLayout->setContentsMargins(12, 4, 12, 4);
    QLabel *diskIconLabel = new QLabel("Диск");
    diskIconLabel->setStyleSheet("color: #a3a3a3; font-weight: bold; font-size: 12px; border: none;");
    diskValueLabel = new QLabel("0 МБ/с");
    diskValueLabel->setStyleSheet("color: #a3a3a3; font-size: 12px; border: none;");
    diskLayout->addWidget(diskIconLabel);
    diskLayout->addSpacing(10);
    diskLayout->addWidget(diskValueLabel);

    topLayout->addWidget(wifiWidget);
    topLayout->addWidget(diskWidget);
    topLayout->addStretch();

    QPushButton *btnVPN = new QPushButton(createSvgIcon(iconVPN), "", this);
    QPushButton *btnTaskMgr = new QPushButton(createSvgIcon(iconTaskMgr), "", this);
    btnMinimize = new QPushButton(createSvgIcon(iconCollapse), "", this);
    QPushButton *btnClose = new QPushButton(createSvgIcon(iconClose), "", this);

    QString btnStyle = "QPushButton { border: none; background: transparent; padding: 4px; } QPushButton:hover { background: #f0f0f0; border-radius: 4px; }";
    QString btnCloseStyle = "QPushButton { border: none; background: transparent; padding: 4px; } QPushButton:hover { background: #fee2e2; border-radius: 4px; }";
    
    btnVPN->setStyleSheet(btnStyle);
    btnTaskMgr->setStyleSheet(btnStyle);
    btnMinimize->setStyleSheet(btnStyle);
    btnClose->setStyleSheet(btnCloseStyle);

    btnVPN->setCursor(Qt::PointingHandCursor);
    btnTaskMgr->setCursor(Qt::PointingHandCursor);
    btnMinimize->setCursor(Qt::PointingHandCursor);
    btnClose->setCursor(Qt::PointingHandCursor);

    connect(btnVPN, &QPushButton::clicked, this, &ResourceWidget::openVPN);
    connect(btnTaskMgr, &QPushButton::clicked, this, &ResourceWidget::openTaskManager);
    connect(btnMinimize, &QPushButton::clicked, this, &ResourceWidget::toggleState);
    connect(btnClose, &QPushButton::clicked, this, &ResourceWidget::closeApp);

    topLayout->addWidget(btnVPN);
    topLayout->addWidget(btnTaskMgr);
    topLayout->addWidget(btnMinimize);

    QFrame *vLine = new QFrame();
    vLine->setFrameShape(QFrame::VLine);
    vLine->setStyleSheet("color: #e5e5e5; background-color: #e5e5e5; width: 1px; margin-top: 4px; margin-bottom: 4px;");
    topLayout->addWidget(vLine);

    topLayout->addWidget(btnClose);

    // --- НИЖНЯЯ ПАНЕЛЬ (СТАТИСТИКА) ---
    statsContainer = new QWidget(this);
    QHBoxLayout *statsLayout = new QHBoxLayout(statsContainer);
    statsLayout->setContentsMargins(0, 0, 0, 0);
    statsLayout->setSpacing(8);

    QString pillStyle = "background-color: #f5f5f5; border-radius: 14px; color: #a3a3a3; font-weight: bold; font-size: 12px;";

    // GPU & VRAM
    gpuWidget = new QWidget();
    gpuWidget->setStyleSheet(pillStyle);
    QHBoxLayout *gpuLayout = new QHBoxLayout(gpuWidget);
    gpuLayout->setContentsMargins(16, 6, 16, 6);
    
    gpuValueLabel = new QLabel("0%  0°C");
    vramValueLabel = new QLabel("0.00/0.00 GB");
    vramValueLabel->setMinimumWidth(100);
    
    gpuLayout->addWidget(new QLabel("GPU"));
    gpuLayout->addWidget(gpuValueLabel);
    
    QFrame *line = new QFrame();
    line->setFrameShape(QFrame::VLine);
    line->setStyleSheet("color: white; background-color: white; width: 2px;");
    gpuLayout->addWidget(line);
    
    gpuLayout->addWidget(new QLabel("VRAM"));
    gpuLayout->addWidget(vramValueLabel);

    if (!hasGPU) {
        gpuWidget->hide();
    }

    // CPU
    QWidget *cpuWidget = new QWidget();
    cpuWidget->setStyleSheet(pillStyle);
    QHBoxLayout *cpuLayout = new QHBoxLayout(cpuWidget);
    cpuLayout->setContentsMargins(16, 6, 16, 6);
    cpuValueLabel = new QLabel("0%");
    cpuLayout->addWidget(new QLabel("CPU"));
    cpuLayout->addStretch();
    cpuLayout->addWidget(cpuValueLabel);

    // RAM
    QWidget *ramWidget = new QWidget();
    ramWidget->setStyleSheet(pillStyle);
    QHBoxLayout *ramLayout = new QHBoxLayout(ramWidget);
    ramLayout->setContentsMargins(16, 6, 16, 6);
    ramValueLabel = new QLabel("0%");
    ramLayout->addWidget(new QLabel("ОЗУ"));
    ramLayout->addStretch();
    ramLayout->addWidget(ramValueLabel);

    statsLayout->addWidget(gpuWidget);
    statsLayout->addWidget(cpuWidget);
    statsLayout->addWidget(ramWidget);

    bgLayout->addLayout(topLayout);
    bgLayout->addWidget(statsContainer);
    mainLayout->addWidget(bgWidget);

    // --- ПАНЕЛЬ ПРОЦЕССОВ (Вне основного фрейма) ---
    processesContainer = new QWidget(this);
    processesLayout = new QGridLayout(processesContainer);
    processesLayout->setContentsMargins(4, 0, 4, 4);
    processesLayout->setSpacing(16);
    
    for(int i = 0; i < 8; ++i) {
        ProcessUIItem item;
        item.widget = new QWidget();
        item.widget->setObjectName("ProcessItem");
        item.widget->setStyleSheet("QWidget#ProcessItem { background-color: white; border: 1px solid #e5e5e5; border-radius: 8px; }");
        QHBoxLayout *l = new QHBoxLayout(item.widget);
        l->setContentsMargins(10, 6, 10, 6);
        l->setSpacing(6);
        
        item.btnName = new QPushButton("-");
        item.btnName->setStyleSheet("QPushButton { text-align: left; font-size: 11px; color: #9ca3af; border: none; background: transparent; } QPushButton:hover { color: #4b5563; }");
        item.btnName->setCursor(Qt::PointingHandCursor);
        
        item.countLabel = new QLabel("(0)");
        item.countLabel->setStyleSheet("font-size: 11px; color: #9ca3af;");
        
        item.btnKill = new QPushButton(createSvgIcon(iconClose), "");
        item.btnKill->setStyleSheet("QPushButton { border: none; padding: 2px; background: transparent; } QPushButton:hover { background: #fee2e2; border-radius: 4px; }");
        item.btnKill->setCursor(Qt::PointingHandCursor);
        item.btnKill->setFixedSize(16, 16);
        
        l->addWidget(item.btnName, 1);
        l->addWidget(item.countLabel);
        l->addWidget(item.btnKill);
        
        processesLayout->addWidget(item.widget, i / 4, i % 4);
        processUIItems.push_back(item);
        
        connect(item.btnKill, &QPushButton::clicked, this, [this, i]() {
            if (!processUIItems[i].processName.isEmpty()) {
                this->killProcessGroup(processUIItems[i].processName);
            }
        });
        connect(item.btnName, &QPushButton::clicked, this, [this, i]() {
            if (processUIItems[i].mainPid != 0) {
                this->bringProcessToFront(processUIItems[i].mainPid);
            }
        });
    }
    
    mainLayout->addWidget(processesContainer);
}

void ResourceWidget::toggleState() {
    isExpanded = !isExpanded;
    wifiWidget->setVisible(isExpanded);
    diskWidget->setVisible(isExpanded);
    statsContainer->setVisible(isExpanded);
    processesContainer->setVisible(isExpanded);
    btnMinimize->setIcon(createSvgIcon(isExpanded ? iconCollapse : iconExpand));
    if (isExpanded) {
        refreshProcessesList();
    }
    adjustSize();
}

void ResourceWidget::killProcessGroup(const QString &name) {
#ifdef Q_OS_WIN
    HANDLE hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (hSnap != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32 pe;
        pe.dwSize = sizeof(PROCESSENTRY32);
        if (Process32First(hSnap, &pe)) {
            do {
                if (QString::fromWCharArray(pe.szExeFile) == name) {
                    HANDLE hProc = OpenProcess(PROCESS_TERMINATE, FALSE, pe.th32ProcessID);
                    if (hProc) {
                        TerminateProcess(hProc, 0);
                        CloseHandle(hProc);
                    }
                }
            } while (Process32Next(hSnap, &pe));
        }
        CloseHandle(hSnap);
    }
    refreshProcessesList();
#endif
}

void ResourceWidget::bringProcessToFront(DWORD pid) {
#ifdef Q_OS_WIN
    struct EnumData {
        DWORD pid;
        HWND hWnd;
    };
    EnumData data = {pid, nullptr};
    EnumWindows([](HWND hWnd, LPARAM lParam) -> BOOL {
        EnumData *pData = (EnumData*)lParam;
        DWORD processId = 0;
        GetWindowThreadProcessId(hWnd, &processId);
        // Ищем видимое окно, принадлежащее процессу
        if (processId == pData->pid && GetWindow(hWnd, GW_OWNER) == 0 && IsWindowVisible(hWnd)) {
            pData->hWnd = hWnd;
            return FALSE;
        }
        return TRUE;
    }, (LPARAM)&data);

    if (data.hWnd) {
        if (IsIconic(data.hWnd)) {
            ShowWindow(data.hWnd, SW_RESTORE);
        }
        SetForegroundWindow(data.hWnd);
    }
#endif
}

void ResourceWidget::refreshProcessesList() {
#ifdef Q_OS_WIN
    if (!isExpanded) return;

    struct ProcessGroup {
        QString name;
        int count;
        SIZE_T totalRam;
        DWORD mainPid;
    };
    std::map<QString, ProcessGroup> groupsMap;

    HANDLE hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (hSnap != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32 pe;
        pe.dwSize = sizeof(PROCESSENTRY32);
        if (Process32First(hSnap, &pe)) {
            do {
                if (pe.th32ProcessID == 0) continue;
                
                QString exeName = QString::fromWCharArray(pe.szExeFile);
                
                HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ, FALSE, pe.th32ProcessID);
                SIZE_T ram = 0;
                if (hProc) {
                    PROCESS_MEMORY_COUNTERS pmc;
                    if (GetProcessMemoryInfo(hProc, &pmc, sizeof(pmc))) {
                        ram = pmc.WorkingSetSize;
                    }
                    CloseHandle(hProc);
                }

                if (groupsMap.find(exeName) == groupsMap.end()) {
                    groupsMap[exeName] = {exeName, 0, 0, pe.th32ProcessID};
                }
                groupsMap[exeName].count++;
                groupsMap[exeName].totalRam += ram;

            } while (Process32Next(hSnap, &pe));
        }
        CloseHandle(hSnap);
    }

    std::vector<ProcessGroup> procList;
    for (const auto& pair : groupsMap) {
        // Фильтруем системные процессы для чистоты UI
        if (pair.first == "svchost.exe" || pair.first == "System" || pair.first == "Registry" || pair.first == "smss.exe" || pair.first == "csrss.exe" || pair.first == "wininit.exe" || pair.first == "services.exe" || pair.first == "lsass.exe") continue;
        procList.push_back(pair.second);
    }

    std::sort(procList.begin(), procList.end(), [](const ProcessGroup& a, const ProcessGroup& b) {
        return a.totalRam > b.totalRam;
    });

    int count = std::min(8, (int)procList.size());
    for (int i = 0; i < 8; ++i) {
        if (i < count) {
            processUIItems[i].widget->show();
            processUIItems[i].mainPid = procList[i].mainPid;
            processUIItems[i].processName = procList[i].name;
            
            QString name = procList[i].name;
            if (name.endsWith(".exe", Qt::CaseInsensitive)) {
                name.chop(4); // Убираем .exe
            }
            if (name.length() > 18) name = name.left(15) + "...";
            processUIItems[i].btnName->setText(name);
            processUIItems[i].countLabel->setText("(" + QString::number(procList[i].count) + ")");
        } else {
            processUIItems[i].widget->hide();
            processUIItems[i].mainPid = 0;
            processUIItems[i].processName = "";
        }
    }
#endif
}

void ResourceWidget::closeApp() {
    QApplication::quit();
}

void ResourceWidget::openTaskManager() {
    QProcess::startDetached("taskmgr.exe");
}

void ResourceWidget::openVPN() {
    QDialog dialog(this);
    dialog.setWindowTitle("Настройка VPN");
    dialog.setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint);
    dialog.setAttribute(Qt::WA_TranslucentBackground);
    
    QVBoxLayout *mainLayout = new QVBoxLayout(&dialog);
    mainLayout->setContentsMargins(0, 0, 0, 0);
    
    QWidget *bgWidget = new QWidget(&dialog);
    bgWidget->setStyleSheet("QWidget { background-color: white; border-radius: 12px; border: 1px solid #e5e5e5; }");
    
    QVBoxLayout *layout = new QVBoxLayout(bgWidget);
    layout->setSpacing(16);
    layout->setContentsMargins(20, 20, 20, 20);
    
    QLabel *titleLabel = new QLabel("Настройка VPN", bgWidget);
    titleLabel->setStyleSheet("color: #1f2937; font-weight: bold; font-size: 16px; border: none;");
    layout->addWidget(titleLabel);
    
    QVBoxLayout *inputLayout = new QVBoxLayout();
    inputLayout->setSpacing(4);
    
    QLabel *label = new QLabel("Путь к VPN (.exe):", bgWidget);
    label->setStyleSheet("color: #6b7280; font-weight: 500; font-size: 12px; border: none;");
    inputLayout->addWidget(label);
    
    QHBoxLayout *pathLayout = new QHBoxLayout();
    pathLayout->setSpacing(8);
    
    QLineEdit *pathEdit = new QLineEdit(bgWidget);
    pathEdit->setText(vpnPath);
    pathEdit->setStyleSheet("QLineEdit { border: 1px solid #e5e7eb; border-radius: 6px; padding: 6px 8px; color: #374151; background: white; font-size: 14px; } QLineEdit:focus { border: 1px solid #6366f1; }");
    pathEdit->setMinimumWidth(220);
    pathLayout->addWidget(pathEdit);
    
    QPushButton *btnBrowse = new QPushButton("Обзор...", bgWidget);
    btnBrowse->setStyleSheet("QPushButton { background-color: #f3f4f6; border: none; border-radius: 6px; padding: 6px 12px; color: #4b5563; font-size: 14px; } QPushButton:hover { background-color: #e5e7eb; }");
    btnBrowse->setCursor(Qt::PointingHandCursor);
    pathLayout->addWidget(btnBrowse);
    
    inputLayout->addLayout(pathLayout);
    layout->addLayout(inputLayout);
    
    QHBoxLayout *btnLayout = new QHBoxLayout();
    btnLayout->setSpacing(8);
    
    QPushButton *btnCancel = new QPushButton("Отмена", bgWidget);
    btnCancel->setStyleSheet("QPushButton { background-color: transparent; border: none; border-radius: 6px; padding: 6px 16px; color: #4b5563; font-size: 14px; } QPushButton:hover { background-color: #f3f4f6; }");
    btnCancel->setCursor(Qt::PointingHandCursor);
    
    QPushButton *btnLaunch = new QPushButton("Запустить", bgWidget);
    btnLaunch->setStyleSheet("QPushButton { background-color: #6366f1; color: white; border: none; border-radius: 6px; padding: 6px 16px; font-weight: 500; font-size: 14px; } QPushButton:hover { background-color: #4f46e5; }");
    btnLaunch->setCursor(Qt::PointingHandCursor);
    
    btnLayout->addStretch();
    btnLayout->addWidget(btnCancel);
    btnLayout->addWidget(btnLaunch);
    layout->addLayout(btnLayout);
    
    mainLayout->addWidget(bgWidget);
    
    connect(btnBrowse, &QPushButton::clicked, [&]() {
        QString path = QFileDialog::getOpenFileName(&dialog, "Выберите исполняемый файл VPN", "", "Executables (*.exe);;All Files (*.*)");
        if (!path.isEmpty()) {
            pathEdit->setText(path);
        }
    });
    
    connect(btnCancel, &QPushButton::clicked, &dialog, &QDialog::reject);
    connect(btnLaunch, &QPushButton::clicked, &dialog, &QDialog::accept);
    
    if (dialog.exec() == QDialog::Accepted) {
        vpnPath = pathEdit->text();
        
        // Сохраняем путь в config.json
        QJsonObject json;
        QFile configFile("config.json");
        if (configFile.open(QIODevice::ReadOnly)) {
            QByteArray data = configFile.readAll();
            QJsonDocument doc(QJsonDocument::fromJson(data));
            json = doc.object();
            configFile.close();
        }
        json["vpn_path"] = vpnPath;
        if (configFile.open(QIODevice::WriteOnly)) {
            configFile.write(QJsonDocument(json).toJson());
            configFile.close();
        }
        
        // Запускаем VPN
        if (vpnPath == "ms-settings:network-vpn") {
            QProcess::startDetached("explorer.exe", {vpnPath});
        } else {
            QProcess::startDetached(vpnPath);
        }
    }
}

void ResourceWidget::mousePressEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton) {
        dragPosition = event->globalPosition().toPoint() - frameGeometry().topLeft();
        event->accept();
    }
}

void ResourceWidget::mouseMoveEvent(QMouseEvent *event) {
    if (event->buttons() & Qt::LeftButton) {
        move(event->globalPosition().toPoint() - dragPosition);
        event->accept();
    }
}

#ifdef Q_OS_WIN
void ResourceWidget::initDiskTracking() {
    pdhInitialized = false;
    if (PdhOpenQuery(NULL, 0, &pdhQuery) == ERROR_SUCCESS) {
        // Используем английские счетчики для избежания проблем с локализацией ОС
        if (PdhAddCounterW(pdhQuery, L"\\PhysicalDisk(_Total)\\Disk Read Bytes/sec", 0, &pdhDiskRead) == ERROR_SUCCESS &&
            PdhAddCounterW(pdhQuery, L"\\PhysicalDisk(_Total)\\Disk Write Bytes/sec", 0, &pdhDiskWrite) == ERROR_SUCCESS) {
            PdhCollectQueryData(pdhQuery);
            pdhInitialized = true;
        }
    }
}

void ResourceWidget::updateDiskSpeed() {
    if (pdhInitialized) {
        PdhCollectQueryData(pdhQuery);
        PDH_FMT_COUNTERVALUE valRead, valWrite;
        if (PdhGetFormattedCounterValue(pdhDiskRead, PDH_FMT_LARGE, NULL, &valRead) == ERROR_SUCCESS &&
            PdhGetFormattedCounterValue(pdhDiskWrite, PDH_FMT_LARGE, NULL, &valWrite) == ERROR_SUCCESS) {
            double totalMBps = (valRead.largeValue + valWrite.largeValue) / (1024.0 * 1024.0);
            diskValueLabel->setText(QString::number(totalMBps, 'f', 1) + " МБ/с");
        }
    }
}

void ResourceWidget::updateNetworkSpeed() {
    ULONG tableSize = 0;
    const DWORD firstCallStatus = GetIfTable(nullptr, &tableSize, FALSE);
    if (firstCallStatus != ERROR_INSUFFICIENT_BUFFER || tableSize == 0) {
        return;
    }

    std::vector<BYTE> buffer(tableSize);
    MIB_IFTABLE *table = reinterpret_cast<MIB_IFTABLE *>(buffer.data());
    if (GetIfTable(table, &tableSize, FALSE) != NO_ERROR) {
        return;
    }

    ULONGLONG inOctets = 0;
    ULONGLONG outOctets = 0;
    for (DWORD i = 0; i < table->dwNumEntries; i++) {
        const MIB_IFROW &row = table->table[i];
        if (row.dwType != 24) { // 24 = IF_TYPE_SOFTWARE_LOOPBACK
            inOctets += row.dwInOctets;
            outOctets += row.dwOutOctets;
        }
    }

    const DWORD now = GetTickCount();
    if (lastNetTime != 0) {
        const double dt = (now - lastNetTime) / 1000.0;
        if (dt > 0) {
            const double rxSpeed = (inOctets - lastInOctets) / dt;
            const double txSpeed = (outOctets - lastOutOctets) / dt;
            const double totalMbps = (rxSpeed + txSpeed) * 8 / 1000000.0; // Конвертация в Мегабиты
            wifiValueLabel->setText(QString::number(totalMbps, 'f', 1) + " Мбит/с");
        }
    }
    lastInOctets = inOctets;
    lastOutOctets = outOctets;
    lastNetTime = now;
}

void ResourceWidget::initCPUTracking() {
    SYSTEM_INFO sysInfo;
    FILETIME ftime, fsys, fuser;

    GetSystemInfo(&sysInfo);
    numProcessors = sysInfo.dwNumberOfProcessors;

    GetSystemTimeAsFileTime(&ftime);
    memcpy(&lastCPU, &ftime, sizeof(FILETIME));

    self = GetCurrentProcess();
    GetProcessTimes(self, &ftime, &ftime, &fsys, &fuser);
    memcpy(&lastSysCPU, &fsys, sizeof(FILETIME));
    memcpy(&lastUserCPU, &fuser, sizeof(FILETIME));
}

double ResourceWidget::getCPULoad() {
    FILETIME ftime, fsys, fuser;
    ULARGE_INTEGER now, sys, user;
    double percent;

    GetSystemTimeAsFileTime(&ftime);
    memcpy(&now, &ftime, sizeof(FILETIME));

    GetProcessTimes(self, &ftime, &ftime, &fsys, &fuser);
    memcpy(&sys, &fsys, sizeof(FILETIME));
    memcpy(&user, &fuser, sizeof(FILETIME));

    percent = (sys.QuadPart - lastSysCPU.QuadPart) + (user.QuadPart - lastUserCPU.QuadPart);
    percent /= (now.QuadPart - lastCPU.QuadPart);
    percent /= numProcessors;

    lastCPU = now;
    lastUserCPU = user;
    lastSysCPU = sys;

    return percent * 100.0;
}
#endif

void ResourceWidget::updateSystemStats() {
#ifdef Q_OS_WIN
    MEMORYSTATUSEX memInfo;
    memInfo.dwLength = sizeof(MEMORYSTATUSEX);
    GlobalMemoryStatusEx(&memInfo);
    DWORD ramUsage = memInfo.dwMemoryLoad;
    ramValueLabel->setText(QString::number(ramUsage) + "%");

    double cpuUsage = getCPULoad();
    cpuValueLabel->setText(QString::number((int)(cpuUsage * 10)) + "%"); 

    // Обновление GPU (если доступно)
    if (hasGPU) {
        GpuStats stats = gpuMonitor.getStats();
        if (stats.isAvailable) {
            gpuValueLabel->setText(QString::number(stats.loadPercent) + "%  " + QString::number(stats.temperatureC) + "°C");
            vramValueLabel->setText(QString::number(stats.vramUsedGB, 'f', 2) + "/" + QString::number(stats.vramTotalGB, 'f', 2) + " GB");
        }
    }

    updateDiskSpeed();
    updateNetworkSpeed();

    if (isExpanded) {
        refreshProcessesList();
    }
#endif
}
