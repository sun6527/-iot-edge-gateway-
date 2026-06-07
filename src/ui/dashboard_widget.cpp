/**
 * @file    dashboard_widget.cpp
 * @brief   仪表盘组件实现
 */

#include "ui/dashboard_widget.h"

#include <QPainter>
#include <QPen>
#include <QFont>
#include <QtMath>
#include <QDebug>

/* ================================================================
 * GaugeWidget 实现 - 圆形仪表
 * ================================================================ */

GaugeWidget::GaugeWidget(QWidget *parent)
    : QWidget(parent)
    , m_value(0)
    , m_min(0)
    , m_max(100)
    , m_warnLow(20)
    , m_warnHigh(80)
    , m_title("Gauge")
    , m_unit("")
{
    setMinimumSize(150, 150);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

void GaugeWidget::setRange(double min, double max) { m_min = min; m_max = max; update(); }
void GaugeWidget::setWarningThreshold(double low, double high) { m_warnLow = low; m_warnHigh = high; update(); }
void GaugeWidget::setTitle(const QString &title) { m_title = title; update(); }
void GaugeWidget::setUnit(const QString &unit) { m_unit = unit; update(); }

void GaugeWidget::setValue(double value)
{
    m_value = qBound(m_min, value, m_max + m_max * 0.1);  /* 允许稍微超过 */
    update();
}

void GaugeWidget::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    int side = qMin(width(), height());
    int cx = width() / 2;
    int cy = height() / 2;
    int radius = side / 2 - 20;

    /* 背景弧 (270° -> 90°, 即从 7 点到 5 点) */
    QRectF arcRect(cx - radius, cy - radius, radius * 2, radius * 2);
    int startAngle = 225 * 16;  /* 135° */
    int spanAngle = 270 * 16;   /* 270° */

    /* 安全区 (绿色) */
    painter.setPen(QPen(QColor(76, 175, 80), 12, Qt::SolidLine, Qt::RoundCap));
    painter.drawArc(arcRect, startAngle, spanAngle * 0.5);

    /* 警告区 (黄色) */
    painter.setPen(QPen(QColor(255, 193, 7), 12, Qt::SolidLine, Qt::RoundCap));
    painter.drawArc(arcRect, startAngle + spanAngle * 0.5, spanAngle * 0.3);

    /* 危险区 (红色) */
    painter.setPen(QPen(QColor(244, 67, 54), 12, Qt::SolidLine, Qt::RoundCap));
    painter.drawArc(arcRect, startAngle + spanAngle * 0.8, spanAngle * 0.2);

    /* 指针 */
    double ratio = (m_value - m_min) / (m_max - m_min);
    ratio = qBound(0.0, ratio, 1.0);
    double angle = 225 - ratio * 270;  /* 度 */

    double rad = qDegreesToRadians(angle);
    int pointerLen = radius - 25;
    int px = cx + pointerLen * qCos(rad);
    int py = cy - pointerLen * qSin(rad);

    painter.setPen(QPen(Qt::white, 3));
    painter.drawLine(cx, cy, px, py);

    /* 中心圆点 */
    painter.setBrush(Qt::white);
    painter.drawEllipse(QPoint(cx, cy), 8, 8);

    /* 数值文本 */
    QFont valueFont("Arial", radius / 5, QFont::Bold);
    painter.setFont(valueFont);
    painter.setPen(Qt::white);
    QString valueText = QString::number(m_value, 'f', 1);
    QRectF valueRect(cx - radius / 2, cy + radius / 4, radius, radius / 3);
    painter.drawText(valueRect, Qt::AlignCenter, valueText);

    /* 标题 */
    QFont titleFont("Microsoft YaHei", 11);
    painter.setFont(titleFont);
    painter.setPen(QColor(180, 180, 180));
    QRectF titleRect(cx - radius, cy + radius * 0.6, radius * 2, 20);
    painter.drawText(titleRect, Qt::AlignCenter, m_title);

    /* 单位 */
    if (!m_unit.isEmpty()) {
        QFont unitFont("Arial", 9);
        painter.setFont(unitFont);
        QRectF unitRect(cx - radius / 2, cy + radius / 4 + radius / 8, radius, 20);
        painter.drawText(unitRect, Qt::AlignCenter, m_unit);
    }
}

/* ================================================================
 * StatusIndicator 实现 - 状态指示灯
 * ================================================================ */

StatusIndicator::StatusIndicator(QWidget *parent)
    : QWidget(parent)
    , m_state(Off)
    , m_label("")
{
    setFixedSize(20, 20);
}

void StatusIndicator::setState(State state)
{
    m_state = state;
    update();
}

void StatusIndicator::setLabel(const QString &text)
{
    m_label = text;
    setToolTip(text);
}

void StatusIndicator::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    QColor color;
    switch (m_state) {
    case Off:     color = Qt::gray;      break;
    case Normal:  color = QColor(76, 175, 80);  break;
    case Warning: color = QColor(255, 193, 7);  break;
    case Alarm:   color = QColor(244, 67, 54);  break;
    }

    /* 发光效果 */
    painter.setBrush(color);
    painter.setPen(Qt::NoPen);
    QRadialGradient gradient(QPointF(10, 6), 12);
    gradient.setColorAt(0, color.lighter(150));
    gradient.setColorAt(0.5, color);
    gradient.setColorAt(1, color.darker(200));
    painter.setBrush(gradient);
    painter.drawEllipse(QPointF(10, 10), 8, 8);
}

/* ================================================================
 * DashboardWidget 实现 - 仪表盘面板
 * ================================================================ */

DashboardWidget::DashboardWidget(QWidget *parent)
    : QWidget(parent)
    , m_tempGauge(nullptr)
    , m_humiGauge(nullptr)
    , m_speedGauge(nullptr)
    , m_currentGauge(nullptr)
    , m_speedBar(nullptr)
    , m_currentBar(nullptr)
    , m_runningStatus(nullptr)
    , m_deviceNameLabel(nullptr)
    , m_lastUpdateLabel(nullptr)
    , m_alertTimer(new QTimer(this))
{
    setupUi();

    /* 报警弹窗定时器 */
    m_alertTimer->setInterval(500);
    m_alertTimer->setSingleShot(false);
}

DashboardWidget::~DashboardWidget()
{
}

/* ========== UI 构建 ========== */
void DashboardWidget::setupUi()
{
    /* 使用深色背景 */
    setStyleSheet("background-color: #2b2b2b; color: #e0e0e0;");
    setMinimumHeight(400);

    QVBoxLayout *mainLayout = new QVBoxLayout(this);

    /* 顶部：设备名称 + 状态 */
    QHBoxLayout *topLayout = new QHBoxLayout();

    m_deviceNameLabel = new QLabel("未选择设备", this);
    m_deviceNameLabel->setStyleSheet("font-size: 18px; font-weight: bold; color: #4fc3f7;");
    topLayout->addWidget(m_deviceNameLabel);

    topLayout->addStretch();

    m_runningStatus = new StatusIndicator(this);
    topLayout->addWidget(m_runningStatus);

    QLabel *statusLabel = new QLabel("设备状态", this);
    statusLabel->setStyleSheet("color: #aaaaaa;");
    topLayout->addWidget(statusLabel);

    topLayout->addStretch();

    m_lastUpdateLabel = new QLabel("最后更新: --", this);
    m_lastUpdateLabel->setStyleSheet("color: #aaaaaa; font-size: 11px;");
    topLayout->addWidget(m_lastUpdateLabel);

    mainLayout->addLayout(topLayout);

    /* 报警横幅 */
    m_alertLabel = new QLabel(this);
    m_alertLabel->setStyleSheet(
        "background-color: #c62828; color: white; font-weight: bold; "
        "padding: 8px; border-radius: 4px;");
    m_alertLabel->setAlignment(Qt::AlignCenter);
    m_alertLabel->hide();
    mainLayout->addWidget(m_alertLabel);

    /* 仪表区 (网格布局 2x2) */
    QGridLayout *gaugeLayout = new QGridLayout();

    /* 温度仪表 */
    m_tempGauge = new GaugeWidget(this);
    m_tempGauge->setTitle("温度");
    m_tempGauge->setUnit("°C");
    m_tempGauge->setRange(0, 50);
    m_tempGauge->setWarningThreshold(15, 30);
    m_tempGauge->setValue(25.0);
    gaugeLayout->addWidget(m_tempGauge, 0, 0);

    /* 湿度仪表 */
    m_humiGauge = new GaugeWidget(this);
    m_humiGauge->setTitle("湿度");
    m_humiGauge->setUnit("%");
    m_humiGauge->setRange(0, 100);
    m_humiGauge->setWarningThreshold(40, 85);
    m_humiGauge->setValue(60.0);
    gaugeLayout->addWidget(m_humiGauge, 0, 1);

    /* 转速仪表 */
    m_speedGauge = new GaugeWidget(this);
    m_speedGauge->setTitle("转速");
    m_speedGauge->setUnit("RPM");
    m_speedGauge->setRange(0, 3000);
    m_speedGauge->setWarningThreshold(200, 2500);
    m_speedGauge->setValue(1500.0);
    gaugeLayout->addWidget(m_speedGauge, 1, 0);

    /* 电流仪表 */
    m_currentGauge = new GaugeWidget(this);
    m_currentGauge->setTitle("电流");
    m_currentGauge->setUnit("A");
    m_currentGauge->setRange(0, 30);
    m_currentGauge->setWarningThreshold(2, 20);
    m_currentGauge->setValue(10.0);
    gaugeLayout->addWidget(m_currentGauge, 1, 1);

    mainLayout->addLayout(gaugeLayout, 1);

    /* 底部：数值标签 + 进度条 */
    QHBoxLayout *bottomLayout = new QHBoxLayout();

    /* 数值标签组 */
    auto addValueGroup = [&](const QString &title, QLabel *&valueLabel) {
        QVBoxLayout *grp = new QVBoxLayout();
        QLabel *titleLbl = new QLabel(title, this);
        titleLbl->setStyleSheet("color: #888888; font-size: 10px;");
        titleLbl->setAlignment(Qt::AlignCenter);
        grp->addWidget(titleLbl);
        valueLabel = new QLabel("--", this);
        valueLabel->setStyleSheet("font-size: 16px; font-weight: bold; color: #ffffff;");
        valueLabel->setAlignment(Qt::AlignCenter);
        grp->addWidget(valueLabel);
        return grp;
    };

    bottomLayout->addLayout(addValueGroup("温度", m_tempValue));
    bottomLayout->addLayout(addValueGroup("湿度", m_humiValue));
    bottomLayout->addLayout(addValueGroup("转速", m_speedValue));
    bottomLayout->addLayout(addValueGroup("电流", m_currentValue));
    bottomLayout->addLayout(addValueGroup("电压", m_voltageValue));

    mainLayout->addLayout(bottomLayout);
}

/* ========== 更新数据 ========== */
void DashboardWidget::updateData(const DeviceData &data)
{
    /* 更新仪表 */
    m_tempGauge->setValue(data.temperature);
    m_humiGauge->setValue(data.humidity);
    m_speedGauge->setValue(data.motorSpeed);
    m_currentGauge->setValue(data.current);

    /* 更新数值标签 */
    m_tempValue->setText(QString::number(data.temperature, 'f', 1) + " °C");
    m_humiValue->setText(QString::number(data.humidity, 'f', 1) + " %");
    m_speedValue->setText(QString::number(data.motorSpeed, 'f', 0) + " RPM");
    m_currentValue->setText(QString::number(data.current, 'f', 1) + " A");
    m_voltageValue->setText(QString::number(data.voltage, 'f', 1) + " V");

    /* 温度颜色警告 */
    if (data.temperature > 35.0) {
        m_tempValue->setStyleSheet("font-size: 16px; font-weight: bold; color: #f44336;");
    } else if (data.temperature > 30.0) {
        m_tempValue->setStyleSheet("font-size: 16px; font-weight: bold; color: #ff9800;");
    } else {
        m_tempValue->setStyleSheet("font-size: 16px; font-weight: bold; color: #4caf50;");
    }

    /* 保存历史数据 */
    m_tempHistory.append(qMakePair(data.timestamp, data.temperature));
    m_humiHistory.append(qMakePair(data.timestamp, data.humidity));

    /* 裁剪历史数据 */
    while (m_tempHistory.size() > MAX_HISTORY_POINTS) m_tempHistory.removeFirst();
    while (m_humiHistory.size() > MAX_HISTORY_POINTS) m_humiHistory.removeFirst();

    /* 更新最后更新时间 */
    m_lastUpdateLabel->setText("最后更新: " + data.timestamp.toString("hh:mm:ss"));

    /* 更新设备名称 */
    if (!data.deviceId.isEmpty()) {
        setDeviceName(data.deviceId);
    }
}

/* ========== 更新设备状态 ========== */
void DashboardWidget::updateDeviceStatus(int runningStatus)
{
    switch (runningStatus) {
    case 0:
        m_runningStatus->setState(StatusIndicator::Off);
        m_runningStatus->setLabel("停机");
        break;
    case 1:
        m_runningStatus->setState(StatusIndicator::Normal);
        m_runningStatus->setLabel("运行中");
        break;
    case 2:
        m_runningStatus->setState(StatusIndicator::Warning);
        m_runningStatus->setLabel("告警");
        /* 显示报警横幅 */
        m_alertLabel->setText("⚠ 设备告警！请检查设备状态");
        m_alertLabel->show();
        break;
    case 3:
        m_runningStatus->setState(StatusIndicator::Alarm);
        m_runningStatus->setLabel("故障");
        m_alertLabel->setText("⛔ 设备故障！需要立即处理");
        m_alertLabel->show();
        break;
    }

    /* 正常状态下隐藏报警 */
    if (runningStatus <= 1) {
        m_alertLabel->hide();
    }
}

/* ========== 设置设备名称 ========== */
void DashboardWidget::setDeviceName(const QString &name)
{
    m_deviceNameLabel->setText(name);
}

/* ========== 历史数据访问 ========== */
const QList<QPair<QDateTime, double>>& DashboardWidget::temperatureHistory() const
{
    return m_tempHistory;
}

const QList<QPair<QDateTime, double>>& DashboardWidget::humidityHistory() const
{
    return m_humiHistory;
}
