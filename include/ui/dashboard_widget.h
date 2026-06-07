/**
 * @file    dashboard_widget.h
 * @brief   仪表盘组件 - 实时数据可视化展示
 *
 * 显示：
 *   - 温度/湿度数字仪表
 *   - 电机转速/电流条形图
 *   - 设备运行状态指示灯
 *   - 报警弹窗提示
 */

#ifndef DASHBOARD_WIDGET_H
#define DASHBOARD_WIDGET_H

#include <QWidget>
#include <QLabel>
#include <QProgressBar>
#include <QGroupBox>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QPen>
#include <QPainter>
#include <QTimer>
#include <QMap>

#include "gateway_app.h"

/* ========== 圆形仪表组件 ========== */
class GaugeWidget : public QWidget
{
    Q_OBJECT
    Q_PROPERTY(double value READ value WRITE setValue)
    Q_PROPERTY(QString title READ title WRITE setTitle)
    Q_PROPERTY(QString unit READ unit WRITE setUnit)

public:
    explicit GaugeWidget(QWidget *parent = nullptr);

    void setRange(double min, double max);
    void setWarningThreshold(double low, double high);
    void setValue(double value);
    void setTitle(const QString &title);
    void setUnit(const QString &unit);

    double value() const { return m_value; }
    QString title() const { return m_title; }
    QString unit() const { return m_unit; }

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    double  m_value;
    double  m_min;
    double  m_max;
    double  m_warnLow;
    double  m_warnHigh;
    QString m_title;
    QString m_unit;
};

/* ========== 状态指示灯 ========== */
class StatusIndicator : public QWidget
{
    Q_OBJECT
public:
    enum State { Off, Normal, Warning, Alarm };
    explicit StatusIndicator(QWidget *parent = nullptr);
    void setState(State state);
    void setLabel(const QString &text);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    State   m_state;
    QString m_label;
};

/* ========== 仪表盘面板 ========== */
class DashboardWidget : public QWidget
{
    Q_OBJECT

public:
    explicit DashboardWidget(QWidget *parent = nullptr);
    ~DashboardWidget();

    /* 更新数据 */
    void updateData(const DeviceData &data);

    /* 更新设备状态指示 */
    void updateDeviceStatus(int runningStatus);

    /* 设置设备名称 */
    void setDeviceName(const QString &name);

    /* 获取历史数据引用（供绘制曲线） */
    const QList<QPair<QDateTime, double>>& temperatureHistory() const;
    const QList<QPair<QDateTime, double>>& humidityHistory() const;

private:
    void setupUi();

    /* 仪表 */
    GaugeWidget     *m_tempGauge;
    GaugeWidget     *m_humiGauge;
    GaugeWidget     *m_speedGauge;
    GaugeWidget     *m_currentGauge;

    /* 进度条 */
    QProgressBar    *m_speedBar;
    QProgressBar    *m_currentBar;

    /* 状态指示 */
    StatusIndicator *m_runningStatus;
    QLabel          *m_deviceNameLabel;
    QLabel          *m_lastUpdateLabel;

    /* 数值标签 */
    QLabel          *m_tempValue;
    QLabel          *m_humiValue;
    QLabel          *m_speedValue;
    QLabel          *m_currentValue;
    QLabel          *m_voltageValue;

    /* 报警弹窗 */
    QLabel          *m_alertLabel;
    QTimer          *m_alertTimer;

    /* 历史数据 */
    QList<QPair<QDateTime, double>> m_tempHistory;
    QList<QPair<QDateTime, double>> m_humiHistory;

    static const int MAX_HISTORY_POINTS = 3600;  /* 最多保存 1 小时数据 (每秒) */
};

#endif /* DASHBOARD_WIDGET_H */
