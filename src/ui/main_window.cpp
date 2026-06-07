/**
 * @file    main_window.cpp
 * @brief   主窗口实现
 */

#include "ui/main_window.h"
#include "ui/dashboard_widget.h"

#include <QApplication>
#include <QMenuBar>
#include <QToolBar>
#include <QStatusBar>
#include <QMessageBox>
#include <QFileDialog>
#include <QCloseEvent>
#include <QSplitter>
#include <QHeaderView>
#include <QJsonDocument>
#include <QJsonArray>
#include <QFile>
#include <QTextStream>
#include <QDebug>

/* ========== 构造与析构 ========== */
MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , m_centralWidget(nullptr)
    , m_dashboard(nullptr)
    , m_dataTable(nullptr)
    , m_deviceDock(nullptr)
    , m_deviceList(nullptr)
    , m_logDock(nullptr)
    , m_logView(nullptr)
    , m_mqttStatus(nullptr)
    , m_modbusStatus(nullptr)
    , m_canStatus(nullptr)
    , m_uptimeLabel(nullptr)
    , m_msgCountLabel(nullptr)
    , m_statusTimer(new QTimer(this))
    , m_messageCount(0)
    , m_startTime(QDateTime::currentDateTime())
{
    setupUi();
    setupMenuBar();
    setupToolBar();
    setupStatusBar();

    /* 状态更新定时器 */
    m_statusTimer->setInterval(1000);
    connect(m_statusTimer, &QTimer::timeout, this, &MainWindow::onStatusTimerTick);
    m_statusTimer->start();

    /* 初始设备列表 */
    QStringList initDevices = {"VFD-001", "TH-Sensor-001", "Motor-001"};
    updateDeviceList(initDevices);

    appendLog("边缘智能网关监控系统 v1.0 启动完成");
    appendLog("等待设备连接...");
}

MainWindow::~MainWindow()
{
}

/* ========== UI 构建 ========== */
void MainWindow::setupUi()
{
    setWindowTitle(tr("边缘智能网关监控系统 v1.0"));
    resize(1280, 800);
    setMinimumSize(1024, 600);

    /* 中央组件 */
    m_centralWidget = new QWidget(this);
    setCentralWidget(m_centralWidget);

    QVBoxLayout *mainLayout = new QVBoxLayout(m_centralWidget);

    /* 仪表盘 */
    m_dashboard = new DashboardWidget(this);
    mainLayout->addWidget(m_dashboard);

    /* 数据表格 */
    m_dataTable = new QTableWidget(this);
    m_dataTable->setColumnCount(8);
    m_dataTable->setHorizontalHeaderLabels({
        tr("时间"), tr("设备"), tr("类型"),
        tr("温度(°C)"), tr("湿度(%)"), tr("转速(RPM)"),
        tr("电压(V)"), tr("状态")
    });
    m_dataTable->horizontalHeader()->setStretchLastSection(true);
    m_dataTable->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_dataTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_dataTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_dataTable->setAlternatingRowColors(true);
    m_dataTable->setRowCount(0);
    mainLayout->addWidget(m_dataTable, 1);

    /* 设备面板 */
    setupDevicePanel();

    /* 日志面板 */
    setupLogPanel();
}

/* ========== 菜单栏 ========== */
void MainWindow::setupMenuBar()
{
    /* 文件菜单 */
    QMenu *fileMenu = menuBar()->addMenu(tr("文件(&F)"));
    QAction *exportAct = fileMenu->addAction(tr("导出数据(&E)"));
    connect(exportAct, &QAction::triggered, this, &MainWindow::onExportClicked);
    fileMenu->addSeparator();
    QAction *exitAct = fileMenu->addAction(tr("退出(&X)"));
    connect(exitAct, &QAction::triggered, this, &QMainWindow::close);

    /* 视图菜单 */
    QMenu *viewMenu = menuBar()->addMenu(tr("视图(&V)"));
    viewMenu->addAction(tr("显示仪表盘"));
    viewMenu->addAction(tr("显示设备面板"));

    /* 帮助菜单 */
    QMenu *helpMenu = menuBar()->addMenu(tr("帮助(&H)"));
    QAction *aboutAct = helpMenu->addAction(tr("关于(&A)"));
    connect(aboutAct, &QAction::triggered, this, &MainWindow::onAboutClicked);
}

/* ========== 工具栏 ========== */
void MainWindow::setupToolBar()
{
    QToolBar *toolbar = addToolBar(tr("主工具栏"));
    toolbar->setMovable(false);

    QAction *refreshAct = toolbar->addAction(tr("刷新"));
    connect(refreshAct, &QAction::triggered, this, &MainWindow::onRefreshClicked);

    QAction *exportAct = toolbar->addAction(tr("导出"));
    connect(exportAct, &QAction::triggered, this, &MainWindow::onExportClicked);

    toolbar->addSeparator();

    /* 连接状态指示 */
    m_mqttStatus = new QLabel("● MQTT", this);
    m_modbusStatus = new QLabel("● Modbus", this);
    m_canStatus = new QLabel("● CAN", this);

    toolbar->addWidget(m_mqttStatus);
    toolbar->addSeparator();
    toolbar->addWidget(m_modbusStatus);
    toolbar->addSeparator();
    toolbar->addWidget(m_canStatus);
}

/* ========== 状态栏 ========== */
void MainWindow::setupStatusBar()
{
    m_uptimeLabel = new QLabel(tr("运行时间: 00:00:00"), this);
    m_msgCountLabel = new QLabel(tr("消息: 0"), this);

    statusBar()->addPermanentWidget(m_uptimeLabel);
    statusBar()->addPermanentWidget(m_msgCountLabel);

    QLabel *versionLabel = new QLabel(tr("v1.0.0 | ARM-Linux"), this);
    statusBar()->addPermanentWidget(versionLabel);
}

/* ========== 设备面板 ========== */
void MainWindow::setupDevicePanel()
{
    m_deviceDock = new QDockWidget(tr("设备列表"), this);
    m_deviceDock->setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);

    QWidget *deviceWidget = new QWidget(m_deviceDock);
    QVBoxLayout *layout = new QVBoxLayout(deviceWidget);

    m_deviceList = new QListWidget(deviceWidget);
    connect(m_deviceList, &QListWidget::itemClicked,
            this, &MainWindow::onDeviceSelected);
    layout->addWidget(m_deviceList);

    QPushButton *refreshBtn = new QPushButton(tr("刷新设备"), deviceWidget);
    connect(refreshBtn, &QPushButton::clicked, this, &MainWindow::onRefreshClicked);
    layout->addWidget(refreshBtn);

    m_deviceDock->setWidget(deviceWidget);
    addDockWidget(Qt::LeftDockWidgetArea, m_deviceDock);
}

/* ========== 日志面板 ========== */
void MainWindow::setupLogPanel()
{
    m_logDock = new QDockWidget(tr("系统日志"), this);
    m_logDock->setAllowedAreas(Qt::BottomDockWidgetArea);

    m_logView = new QTextEdit(m_logDock);
    m_logView->setReadOnly(true);
    m_logView->setMaximumBlockCount(1000);  /* 最多显示 1000 条 */
    m_logView->setFont(QFont("Consolas", 9));

    m_logDock->setWidget(m_logView);
    addDockWidget(Qt::BottomDockWidgetArea, m_logDock);
}

/* ========== 设备列表更新 ========== */
void MainWindow::updateDeviceList(const QList<QString> &devices)
{
    m_deviceList->clear();
    for (const auto &dev : devices) {
        QListWidgetItem *item = new QListWidgetItem(dev, m_deviceList);
        item->setIcon(QIcon()); /* 可加设备类型图标 */
    }
}

/* ========== 设备数据更新 ========== */
void MainWindow::updateDeviceData(const DeviceData &data)
{
    m_messageCount++;

    /* 更新仪表盘 */
    m_dashboard->updateData(data);
    m_dashboard->updateDeviceStatus(data.runningStatus);

    /* 更新数据表格 */
    int row = m_dataTable->rowCount();
    if (row >= 500) {
        m_dataTable->removeRow(0);  /* 保留最近 500 条 */
        row--;
    }
    m_dataTable->insertRow(row);

    m_dataTable->setItem(row, 0, new QTableWidgetItem(data.timestamp.toString("HH:mm:ss.zzz")));
    m_dataTable->setItem(row, 1, new QTableWidgetItem(data.deviceId));
    m_dataTable->setItem(row, 2, new QTableWidgetItem(data.deviceType));
    m_dataTable->setItem(row, 3, new QTableWidgetItem(QString::number(data.temperature, 'f', 1)));
    m_dataTable->setItem(row, 4, new QTableWidgetItem(QString::number(data.humidity, 'f', 1)));
    m_dataTable->setItem(row, 5, new QTableWidgetItem(QString::number(data.motorSpeed, 'f', 1)));
    m_dataTable->setItem(row, 6, new QTableWidgetItem(QString::number(data.voltage, 'f', 1)));

    QString statusStr;
    switch (data.runningStatus) {
    case 0: statusStr = "停机"; break;
    case 1: statusStr = "运行"; break;
    case 2: statusStr = "告警"; break;
    case 3: statusStr = "故障"; break;
    default: statusStr = "未知"; break;
    }
    QTableWidgetItem *statusItem = new QTableWidgetItem(statusStr);
    if (data.runningStatus >= 2) {
        statusItem->setForeground(Qt::red);
    } else if (data.runningStatus == 1) {
        statusItem->setForeground(Qt::darkGreen);
    }
    m_dataTable->setItem(row, 7, statusItem);

    /* 自动滚动到最新 */
    m_dataTable->scrollToBottom();

    /* 告警检测 */
    if (data.runningStatus == 3) {
        showAlert(tr("设备故障"), tr("设备 %1 报告故障状态！").arg(data.deviceId));
        appendLog(QString("[ALERT] Device %1 fault!").arg(data.deviceId));
    }
}

/* ========== 连接状态 ========== */
void MainWindow::updateConnectionStatus(bool mqtt, bool modbus, bool can)
{
    m_mqttStatus->setText(mqtt   ? "● MQTT (已连接)"  : "○ MQTT (断开)");
    m_modbusStatus->setText(modbus ? "● Modbus (已连接)" : "○ Modbus (断开)");
    m_canStatus->setText(can    ? "● CAN (已连接)"    : "○ CAN (断开)");

    QPalette pal;
    m_mqttStatus->setStyleSheet(mqtt   ? "color: green; font-weight: bold;" : "color: red;");
    m_modbusStatus->setStyleSheet(modbus ? "color: green; font-weight: bold;" : "color: red;");
    m_canStatus->setStyleSheet(can    ? "color: green; font-weight: bold;" : "color: red;");
}

/* ========== 日志 ========== */
void MainWindow::appendLog(const QString &message)
{
    QString timestamp = QDateTime::currentDateTime().toString("hh:mm:ss");
    m_logView->append(QString("[%1] %2").arg(timestamp, message));
}

/* ========== 告警弹窗 ========== */
void MainWindow::showAlert(const QString &title, const QString &message)
{
    /* 使用非阻塞方式，避免干扰主循环 */
    QMessageBox::warning(this, title, message);
}

/* ========== 槽函数 ========== */
void MainWindow::onDeviceSelected(QListWidgetItem *item)
{
    if (item) {
        m_currentDevice = item->text();
        m_dashboard->setDeviceName(m_currentDevice);
        appendLog(QString("选中设备: %1").arg(m_currentDevice));
    }
}

void MainWindow::onRefreshClicked()
{
    appendLog("手动刷新...");
    /* 触发采集器重读 */
}

void MainWindow::onExportClicked()
{
    QString fileName = QFileDialog::getSaveFileName(
        this,
        tr("导出数据"),
        QString("gateway_data_%1.csv")
            .arg(QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss")),
        tr("CSV 文件 (*.csv);;JSON 文件 (*.json)")
    );

    if (fileName.isEmpty()) return;

    QFile file(fileName);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::critical(this, tr("错误"), tr("无法打开文件: %1").arg(fileName));
        return;
    }

    QTextStream stream(&file);

    if (fileName.endsWith(".csv")) {
        /* CSV 格式 */
        stream << "时间,设备ID,设备类型,温度,湿度,转速,电压,电流,状态\n";
        for (int row = 0; row < m_dataTable->rowCount(); row++) {
            for (int col = 0; col < m_dataTable->columnCount(); col++) {
                if (col > 0) stream << ",";
                QTableWidgetItem *item = m_dataTable->item(row, col);
                stream << (item ? item->text() : "");
            }
            stream << "\n";
        }
    } else {
        /* JSON 格式 */
        QJsonArray arr;
        for (int row = 0; row < m_dataTable->rowCount(); row++) {
            QJsonObject obj;
            obj["time"]    = m_dataTable->item(row, 0) ? m_dataTable->item(row, 0)->text() : "";
            obj["device"]  = m_dataTable->item(row, 1) ? m_dataTable->item(row, 1)->text() : "";
            obj["type"]    = m_dataTable->item(row, 2) ? m_dataTable->item(row, 2)->text() : "";
            obj["temp"]    = m_dataTable->item(row, 3) ? m_dataTable->item(row, 3)->text().toDouble() : 0;
            obj["humidity"]= m_dataTable->item(row, 4) ? m_dataTable->item(row, 4)->text().toDouble() : 0;
            obj["speed"]   = m_dataTable->item(row, 5) ? m_dataTable->item(row, 5)->text().toDouble() : 0;
            obj["voltage"] = m_dataTable->item(row, 6) ? m_dataTable->item(row, 6)->text().toDouble() : 0;
            arr.append(obj);
        }
        QJsonDocument doc(arr);
        stream << doc.toJson(QJsonDocument::Indented);
    }

    file.close();
    appendLog(QString("数据已导出到: %1").arg(fileName));
}

void MainWindow::onAboutClicked()
{
    QMessageBox::about(this, tr("关于"),
        tr("<h2>边缘智能网关监控系统 v1.0</h2>"
           "<p>面向工业物联网设备监控场景的边缘智能网关系统</p>"
           "<p>技术栈: C++17 / Qt 6 / MQTT / Modbus / CAN / SQLite</p>"
           "<p>支持 ARM-Linux 开发板部署</p>"
           "<hr>"
           "<p>Author: Sun Zhuang</p>"));
}

void MainWindow::onStatusTimerTick()
{
    qint64 elapsed = m_startTime.secsTo(QDateTime::currentDateTime());
    int hours = elapsed / 3600;
    int mins = (elapsed % 3600) / 60;
    int secs = elapsed % 60;
    m_uptimeLabel->setText(tr("运行时间: %1:%2:%3")
        .arg(hours, 2, 10, QChar('0'))
        .arg(mins, 2, 10, QChar('0'))
        .arg(secs, 2, 10, QChar('0')));
    m_msgCountLabel->setText(tr("消息: %1").arg(m_messageCount));
}

/* ========== 关闭事件 ========== */
void MainWindow::closeEvent(QCloseEvent *event)
{
    QMessageBox::StandardButton reply = QMessageBox::question(
        this, tr("确认退出"),
        tr("确定要关闭网关监控系统吗？\n关闭后将停止所有数据采集。"),
        QMessageBox::Yes | QMessageBox::No,
        QMessageBox::No
    );

    if (reply == QMessageBox::Yes) {
        m_statusTimer->stop();
        emit windowClosed();
        event->accept();
    } else {
        event->ignore();
    }
}
