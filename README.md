# 物联网边缘智能网关监控系统

[![C++](https://img.shields.io/badge/C++-17-blue.svg)](https://en.cppreference.com/w/cpp/17)
[![Qt](https://img.shields.io/badge/Qt-6.x-green.svg)](https://www.qt.io/)
[![MQTT](https://img.shields.io/badge/MQTT-✓-orange.svg)]()
[![Modbus](https://img.shields.io/badge/Modbus-RTU%2FTCP-red.svg)]()
[![CAN](https://img.shields.io/badge/CAN-✓-lightgrey.svg)]()

面向工业物联网设备监控场景的**边缘智能网关系统**。基于 **Qt 6 + C++17**，实现 Modbus/RTU/TCP + CAN 多协议设备接入、实时数据采集、可视化监控及 MQTT 云端数据交互，支持 **ARM-Linux** 开发板部署。

---

## 🏗 系统架构

```
┌────────────────────────────────────────────────────────────┐
│                      Edge Gateway                            │
│                                                              │
│  ┌──────────────────┐          ┌──────────────────┐        │
│  │   采集层 (Collectors)│      │   网络层 (Network) │        │
│  ├──────────────────┤          ├──────────────────┤        │
│  │ ModbusCollector   │          │ MqttClient        │        │
│  │ · RTU (RS-485)   │          │ · QoS 0/1/2      │        │
│  │ · TCP (Ethernet) │          │ · 心跳/断线重连   │        │
│  │ · 线圈/寄存器读写│          │ · 云端指令下发    │        │
│  ├──────────────────┤          │ · TLS/SSL 加密    │        │
│  │ CanCollector      │          └────────┬─────────┘        │
│  │ · SocketCAN      │                   │                   │
│  │ · CAN 2.0B       │          ┌────────┴─────────┐        │
│  │ · 帧解析/过滤    │          │   存储层 (Storage) │        │
│  └────────┬─────────┘          ├──────────────────┤        │
│           │                    │ Database          │        │
│  ┌────────┴─────────┐          │ · SQLite 本地存储 │        │
│  │   UI 层 (Qt GUI) │          │ · 断网缓存补传    │        │
│  ├──────────────────┤          │ · 历史数据查询    │        │
│  │ MainWindow        │          └──────────────────┘        │
│  │ DashboardWidget   │                                       │
│  │ · 实时数据显示    │                                       │
│  │ · 历史趋势曲线    │         ┌──────────────────┐        │
│  │ · 告警弹窗        │         │ 网关主控 (App)    │        │
│  │ · 设备管理面板    │         │ · 多线程调度      │        │
│  └──────────────────┘         │ · 模块协调        │        │
│                               └──────────────────┘        │
└────────────────────────────────────────────────────────────┘
      ▲          ▲          ▲           │
      │          │          │           ▼
  ┌───┴──┐ ┌───┴──┐ ┌───┴──┐    ┌──────────┐
  │ PLC  │ │传感器│ │变频器│    │ MQTT云平台 │
  └──────┘ └──────┘ └──────┘    └──────────┘
```

## 📦 目录结构

```
iot-edge-gateway/
├── CMakeLists.txt
├── README.md
├── include/
│   ├── gateway_app.h                    # 网关主控
│   ├── collectors/
│   │   ├── modbus_collector.h           # Modbus 采集器
│   │   └── can_collector.h              # CAN 采集器
│   ├── network/
│   │   └── mqtt_client.h                # MQTT 客户端
│   ├── storage/
│   │   └── database.h                   # SQLite 数据库
│   └── ui/
│       ├── main_window.h                # 主窗口
│       └── dashboard_widget.h           # 仪表盘组件
├── src/
│   ├── main.cpp                         # 入口
│   ├── gateway_app.cpp                  # 网关主控实现
│   ├── collectors/
│   │   ├── modbus_collector.cpp
│   │   └── can_collector.cpp
│   ├── network/
│   │   └── mqtt_client.cpp
│   ├── storage/
│   │   └── database.cpp
│   └── ui/
│       ├── main_window.cpp
│       └── dashboard_widget.cpp
└── resources/
    └── resources.qrc
```

## 🔧 核心功能

### 1. 多协议数据采集
| 协议 | 物理层 | 采集周期 | 应用 |
|------|--------|---------|------|
| Modbus RTU | RS-485 | 500ms | PLC、温湿度传感器、电表 |
| Modbus TCP | Ethernet | 200ms | 变频器、智能仪表 |
| CAN 2.0B | CAN Bus | 100ms | 电机驱动器、编码器 |

### 2. MQTT 云端通信
- **QoS 0/1/2** 三级服务质量
- **Keep Alive + 自动重连**（指数退避）
- **Last Will Testament (LWT)** 遗嘱消息
- **TLS/SSL** 加密传输
- **JSON** 格式数据上报

### 3. 本地 SQLite 存储
- 设备运行数据持久化
- 断网时本地缓存，网络恢复后补传
- 历史数据查询 API

### 4. Qt 可视化监控
- 仪表盘式实时数据展示
- 历史趋势曲线（QChart）
- 设备状态面板
- 告警弹窗通知

## 🚀 快速开始

### 依赖安装

```bash
# Ubuntu/Debian
sudo apt install qt6-base-dev qt6-mqtt-dev \
                 qt6-serialport-dev libsqlite3-dev \
                 libmodbus-dev can-utils

# 编译
mkdir build && cd build
cmake .. -DCMAKE_BUILD_TYPE=Release
make -j$(nproc)
```

### 运行

```bash
./IoTEdgeGateway -c config.json
```

### 配置文件示例 (config.json)

```json
{
  "modbus_rtu": {
    "port": "/dev/ttyUSB0",
    "baud": 9600,
    "slave_id": 1
  },
  "modbus_tcp": {
    "host": "192.168.1.100",
    "port": 502
  },
  "can": {
    "interface": "can0"
  },
  "mqtt": {
    "broker": "mqtt.example.com",
    "port": 8883,
    "client_id": "edge-gateway-001",
    "keep_alive": 60,
    "tls": true
  },
  "database": {
    "path": "/var/lib/gateway/data.db",
    "cache_size": 10000
  }
}
```

## 🧪 测试场景

| 场景 | 说明 | 预期 |
|------|------|------|
| Modbus RTU 读取 | 读取温湿度传感器寄存器 | 500ms 内返回正确值 |
| Modbus TCP 并发 | 3 台设备同时轮询 | 无超时/数据错乱 |
| CAN 帧接收 | 接收电机状态帧 (100ms周期) | 无丢帧 |
| MQTT 断线重连 | 拔网线 30s 后恢复 | 自动重连 + 补传缓存数据 |
| SQLite 断网缓存 | 断网期间写入 1000 条 | 恢复后全部补传 |
| UI 响应 | Modbus 采集线程阻塞 | 界面不卡顿（多线程分离） |
| ARM 部署 | 交叉编译到 ARM-Linux | 正常运行 |

## 🛠 关键技术点

1. **多线程分离**：采集线程(QThread) + 网络线程 + UI 主线程，异步非阻塞
2. **信号槽解耦**：模块间通过 Qt 信号槽通信，低耦合
3. **Modbus RTU/TCP 统一接口**：策略模式抽象协议差异
4. **MQTT 遗嘱消息**：网关异常离线时云端自动感知
5. **SQLite WAL 模式**：提高并发读写性能
6. **本地缓存 + 自动补传**：保证数据不丢失
7. **模块化设计**：采集层 / 网络层 / 存储层 / UI 层独立可替换

## 📄 License

MIT License - 仅供学习与展示使用
