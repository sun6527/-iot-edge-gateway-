/**
 * @file    main_window.h
 * @brief   主窗口 - 网关监控中心
 *
 * 布局：
 *   ┌─────────────────────────────────────────┐
 *   │  [标题栏] 边缘智能网关监控系统 v1.0      │
 *   ├──────────┬──────────────────────────────┤
 *   │ 设备列表  │                              │
 *   │ ┌──────┐ │     仪表盘区域                │
 *   │ │PLC-01│ │   ┌──────┐ ┌──────┐         │
 *   │ │PLC-02│ │   │ 温度  │ │ 湿度  │         │
 *   │ │VFD-01│ │   └──────┘ └──────┘         │
 *   │ │   .  │ │   ┌──────┐ ┌──────┐         │
 *   │ │   .  │ │   │ 转速  │ │ 电流  │         │
 *   │ └──────┘ │   └──────┘ └──────┘         │
 *   │          │                              │
 *   │ 连接状态  │     实时数据表格              │
 *   │ ● MQTT   │   ┌────────────────────────┐ │
 *   │ ● Modbus │   │时间 │设备│温度│湿度│... │ │
 *   │ ● CAN    │   └────────────────────────┘ │
 *   ├──────────┴──────────────────────────────┤
 *   │  [状态栏] 运行时间 | 消息计数 | ...     │
 *   └─────────────────────────────────────────┘
 */

#ifndef MAIN_WINDOW_H
#define MAIN_WINDOW_H

#include <QMainWindow>
#include <QTimer>
#include <QLabel>
#include <QListWidget>
#include <QTableWidget>
#include <QStatusBar>
#include <QMenuBar>
#include <QToolBar>
#include <QAction>
#include <QDockWidget>
#include <QTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

#include "gateway_app.h"
#include "dashboard_widget.h"

class DashboardWidget;

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow();

    /* 更新设备列表 */
    void updateDeviceList(const QList<QString> &devices);

    /* 更新设备数据 */
    void updateDeviceData(const DeviceData &data);

    /* 更新连接状态 */
    void updateConnectionStatus(bool mqtt, bool modbus, bool can);

    /* 添加日志 */
    void appendLog(const QString &message);

    /* 显示告警 */
    void showAlert(const QString &title, const QString &message);

signals:
    void windowClosed();

protected:
    void closeEvent(QCloseEvent *event) override;

private slots:
    void onDeviceSelected(QListWidgetItem *item);
    void onRefreshClicked();
    void onExportClicked();
    void onAboutClicked();
    void onStatusTimerTick();

private:
    void setupUi();
    void setupMenuBar();
    void setupToolBar();
    void setupStatusBar();
    void setupCentralWidget();
    void setupDevicePanel();
    void setupLogPanel();
    void connectSignals();
    void updateStatusBar();

    /* 中央组件 */
    QWidget        *m_centralWidget;
    DashboardWidget *m_dashboard;
    QTableWidget   *m_dataTable;

    /* 设备面板 */
    QDockWidget    *m_deviceDock;
    QListWidget    *m_deviceList;

    /* 日志面板 */
    QDockWidget    *m_logDock;
    QTextEdit      *m_logView;

    /* 状态栏 */
    QLabel         *m_mqttStatus;
    QLabel         *m_modbusStatus;
    QLabel         *m_canStatus;
    QLabel         *m_uptimeLabel;
    QLabel         *m_msgCountLabel;

    /* 统计 */
    QTimer         *m_statusTimer;
    int             m_messageCount;
    QDateTime       m_startTime;
    QString         m_currentDevice;
};

#endif /* MAIN_WINDOW_H */
