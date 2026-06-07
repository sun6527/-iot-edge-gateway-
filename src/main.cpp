/**
 * @file    main.cpp
 * @brief   物联网边缘智能网关 - 主入口
 *
 * 启动流程：
 *   1. 解析命令行参数与配置文件
 *   2. 初始化 QApplication
 *   3. 创建 GatewayApp 实例
 *   4. 初始化各子系统
 *   5. 启动数据采集与通信
 *   6. 进入 Qt 事件循环
 */

#include <QApplication>
#include <QCommandLineParser>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QDebug>

#include "gateway_app.h"
#include "ui/main_window.h"

/* ========== 默认配置 ========== */
static GatewayConfig defaultConfig()
{
    GatewayConfig cfg;
    cfg.modbusRtuPort      = "/dev/ttyUSB0";
    cfg.modbusRtuBaud      = 9600;
    cfg.modbusRtuSlaveId   = 1;
    cfg.modbusTcpHost      = "192.168.1.100";
    cfg.modbusTcpPort      = 502;
    cfg.canInterface       = "can0";
    cfg.mqttBroker         = "localhost";
    cfg.mqttPort           = 1883;
    cfg.mqttClientId       = "edge-gateway-001";
    cfg.mqttKeepAlive      = 60;
    cfg.mqttTls            = false;
    cfg.dbPath             = "gateway_data.db";
    cfg.dbCacheSize        = 10000;
    return cfg;
}

/* ========== 读取 JSON 配置文件 ========== */
static GatewayConfig loadConfig(const QString &path)
{
    GatewayConfig cfg = defaultConfig();

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        qWarning() << "Cannot open config file:" << path << ", using defaults";
        return cfg;
    }

    QByteArray data = file.readAll();
    file.close();

    QJsonParseError parseError;
    QJsonDocument doc = QJsonDocument::fromJson(data, &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        qWarning() << "JSON parse error:" << parseError.errorString();
        return cfg;
    }

    return GatewayConfig::fromJson(doc.object());
}

/* ========== 程序入口 ========== */
int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    app.setApplicationName("IoT Edge Gateway");
    app.setApplicationVersion("1.0.0");
    app.setOrganizationName("IndustrialIoT");

    /* 命令行解析 */
    QCommandLineParser parser;
    parser.setApplicationDescription("工业物联网边缘智能网关监控系统");
    parser.addHelpOption();
    parser.addVersionOption();

    QCommandLineOption configOption(
        QStringList() << "c" << "config",
        "配置文件路径 (JSON)",
        "config",
        "config.json"
    );
    parser.addOption(configOption);

    QCommandLineOption verboseOption(
        QStringList() << "v" << "verbose",
        "详细日志模式"
    );
    parser.addOption(verboseOption);

    parser.process(app);

    /* 加载配置 */
    QString configPath = parser.value(configOption);
    GatewayConfig config = loadConfig(configPath);

    qInfo() << "===========================================";
    qInfo() << "  IoT Edge Gateway v1.0";
    qInfo() << "  Config:" << configPath;
    qInfo() << "  Modbus RTU:" << config.modbusRtuPort;
    qInfo() << "  Modbus TCP:" << config.modbusTcpHost << config.modbusTcpPort;
    qInfo() << "  CAN:" << config.canInterface;
    qInfo() << "  MQTT:" << config.mqttBroker << config.mqttPort;
    qInfo() << "  Database:" << config.dbPath;
    qInfo() << "===========================================";

    /* 创建网关实例 */
    GatewayApp gateway(config);

    if (!gateway.initialize()) {
        QMessageBox::critical(nullptr, "Error",
            "网关初始化失败，请检查配置和设备连接。");
        return 1;
    }

    gateway.start();

    int ret = app.exec();

    gateway.stop();
    return ret;
}
