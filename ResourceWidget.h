#pragma once

#ifdef _WIN32
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#undef NTDDI_VERSION
#define NTDDI_VERSION 0x0A000000
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <windows.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <pdh.h>
#endif

#include <QtGlobal>
#include <QWidget>
#include <QLabel>
#include <QPushButton>
#include <QTimer>
#include <QPoint>
#include <QVBoxLayout>
#include <QGridLayout>
#include <vector>
#include <map>
#include <algorithm>
#include "GpuMonitor.h"

class ResourceWidget : public QWidget {
    Q_OBJECT

public:
    ResourceWidget(QWidget *parent = nullptr);
    ~ResourceWidget();

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;

private slots:
    void toggleState();
    void openTaskManager();
    void openVPN();
    void updateSystemStats();
    void closeApp();

private:
    void setupUI();
    QIcon createSvgIcon(const QString &svgString);
    void loadConfig();

    // Состояние виджета
    bool isExpanded;
    bool hasGPU;
    QPoint dragPosition;
    QString vpnPath; // Путь к VPN из конфига

    // Монитор GPU
    GpuMonitor gpuMonitor;

    // Элементы UI
    QWidget *wifiWidget;
    QWidget *diskWidget;
    QPushButton *btnMinimize;
    QWidget *statsContainer;
    QLabel *cpuValueLabel;
    QLabel *ramValueLabel;
    QLabel *gpuValueLabel;
    QLabel *vramValueLabel;
    QLabel *wifiValueLabel;
    QLabel *diskValueLabel;
    QWidget *gpuWidget; // Контейнер GPU для скрытия, если GPU нет

    // Процессы
    QWidget *processesContainer;
    QGridLayout *processesLayout;

    struct ProcessUIItem {
        QWidget *widget;
        QPushButton *btnName;
        QLabel *countLabel;
        QPushButton *btnKill;
        DWORD mainPid;
        QString processName;
    };
    std::vector<ProcessUIItem> processUIItems;

    void refreshProcessesList();
    void killProcessGroup(const QString &name);
    void bringProcessToFront(DWORD pid);

    QTimer *updateTimer;

#ifdef Q_OS_WIN
    // Для расчета CPU
    ULARGE_INTEGER lastCPU, lastSysCPU, lastUserCPU;
    int numProcessors;
    HANDLE self;
    void initCPUTracking();
    double getCPULoad();

    // Для сети
    ULONGLONG lastInOctets;
    ULONGLONG lastOutOctets;
    DWORD lastNetTime;
    void updateNetworkSpeed();

    // Для диска
    PDH_HQUERY pdhQuery;
    PDH_HCOUNTER pdhDiskRead;
    PDH_HCOUNTER pdhDiskWrite;
    bool pdhInitialized;
    void initDiskTracking();
    void updateDiskSpeed();
#endif
};
