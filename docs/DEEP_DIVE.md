# 物联网边缘智能网关监控系统 —— 深度讲解

> 这是三个项目中最复杂的一个。读完本文后，你能讲清楚：三线程架构为什么这样切分？`QMetaObject::invokeMethod` 和 `BlockingQueuedConnection` 分别用在哪？Modbus RTU vs TCP 的差异如何处理？MQTT 遗嘱消息是什么？断网数据怎么保证不丢？

---

## 一、项目背景 —— 什么是"边缘网关"？

### 1.1 场景

一个中小型工厂有：
- **PLC**（可编程逻辑控制器）通过 Modbus TCP 暴露运行数据（频率、电流、转速）
- **温湿度传感器** 通过 Modbus RTU (RS-485) 连接到串口
- **电机驱动器** 通过 CAN 总线发送状态帧

需求：把这些异构设备的数据统一采集 → 本地可视化监控 → 上报到云端 MQTT 平台。

### 1.2 为什么叫"边缘"？

```
"边缘计算"的核心思想：在数据产生的地方（工厂/车间）做第一轮处理，
而不是把所有原始数据都传到云端再处理。

好处：
1. 减少网络带宽（100 个传感器 × 每秒 1 条 × 全天候 = 太贵了）
2. 降低延迟（本地告警 < 200ms vs 云端往返 500ms+）
3. 断网时本地仍可运行（车间不能因为网络断了就停产）
```

---

## 二、三线程架构 —— 为什么这样切分？

### 2.1 线程分配

```
┌─────────────────────────────────────────────────┐
│  主线程 (GUI Thread)                             │
│  ├── QApplication::exec()                       │
│  ├── MainWindow 渲染                            │
│  ├── 用户交互响应                                │
│  └── 必须保持响应 (< 16ms/帧 = 60fps)            │
├─────────────────────────────────────────────────┤
│  采集线程 (Collector Thread)                     │
│  ├── ModbusCollector: 轮询 Modbus RTU/TCP 设备   │
│  ├── CanCollector: 监听 CAN 总线帧               │
│  └── 可以阻塞等待 I/O，不影响 UI                 │
├─────────────────────────────────────────────────┤
│  网络线程 (Network Thread)                       │
│  ├── MqttClient: MQTT 连接/重连/心跳            │
│  └── 网络 I/O 的延迟不影响 UI 和采集             │
└─────────────────────────────────────────────────┘
```

### 2.2 为什么 Modbus 和 CAN 放在同一个线程？

```
面试要点：
1. 两者共享一个轮询周期——都通过 QTimer 驱动
2. 轮询数据量不大（几个寄存器 × 几台设备），线程瓶颈不在这里
3. 合并为 1 个采集线程减少线程上下文切换开销

真正的瓶颈在 MQTT 网络 I/O（TLS 握手/超时重连），所以给网络单独一个线程。
```

### 2.3 QObject::moveToThread —— 关键机制

```c
// 在 GatewayApp::initCollectors() 中：
m_modbusCollector = std::make_unique<ModbusCollector>(...);
m_modbusCollector->moveToThread(m_collectorThread);
//                          ↑
//  这个调用之后，ModbusCollector 的所有槽函数
//  都会在 m_collectorThread 中执行，
//  包括 QTimer::timeout 触发的 pollAllDevices()
```

**Qt 线程模型的核心规则**：

```
面试黄金知识点：

1. QObject 有"线程亲和性"（thread affinity）——它属于创建它的线程
2. moveToThread(obj, thread) 把 obj 及其所有子对象移到 thread
3. 信号槽连接如果是 Qt::AutoConnection（默认）：
   - 发送者和接收者在同一线程 → 直接调用（Qt::DirectConnection）
   - 在不同线程 → 通过事件队列异步调用（Qt::QueuedConnection）
4. 直接跨线程调用方法不安全（可能两个线程同时访问同一数据）
```

### 2.4 QMetaObject::invokeMethod —— 跨线程安全调用

```c
// 在 start() 中启动采集器——此时这里运行在主线程
QMetaObject::invokeMethod(m_modbusCollector.get(), "startCollection",
                          Qt::QueuedConnection);
//  ↑ 确保 startCollection() 在采集线程中执行，而非主线程
```

```c
// 在 stop() 中停止采集器——需要等它确认停止了
QMetaObject::invokeMethod(m_modbusCollector.get(), "stopCollection",
                          Qt::BlockingQueuedConnection);
//  ↑ BlockingQueuedConnection: 主线程阻塞等待，
//    直到采集线程执行完 stopCollection() 才返回
//    确保 stop() 返回时采集已完全停止
```

**为什么 stop 要用 BlockingQueuedConnection？**

```
如果不用阻塞等待：
1. stop() 调用 → 发了一个事件到采集线程的消息队列
2. stop() 继续执行 → 开始清理资源
3. 此时采集线程还没收到 stop 事件，还在往已被释放的资源写数据
4. → Segmentation Fault

用 BlockingQueuedConnection：
1. stop() → 发事件 → 线程阻塞
2. 采集线程收到事件 → 执行 stopCollection → 停止轮询
3. 返回给阻塞的线程 → stop() 继续执行 → 安全清理
```

---

## 三、信号槽解耦 —— 模块间通信

### 3.1 数据流向

```
ModbusCollector ──emit dataCollected(data)──┐
                                             ├──► GatewayApp::onDeviceDataReceived(data)
CanCollector    ──emit dataCollected(data)──┘                │
                                                             ├→ database::insertDeviceData (存储)
                                                             ├→ mqttClient::publishDeviceData (上报)
                                                             └→ emit deviceDataReceived(data) → MainWindow (UI)
```

### 3.2 为什么用信号槽而不是直接调用？

```
1. 解耦：采集器不需要知道"数据最终去哪了"，它只管采
2. 线程安全：信号槽按线程亲和性自动选择 Direct/Queued 连接
3. 可扩展：将来想加"把数据写到 Redis"、"触发告警规则引擎"，
   只需要增加 connect()，采集器代码完全不用改
```

---

## 四、Modbus 采集器 —— 多协议统一

### 4.1 Modbus 协议简介

```
Modbus 是工业自动化领域最广泛使用的协议之一，诞生于 1979 年。

数据模型：
- 线圈 (Coil)            : 1 bit, 可读可写 (控制继电器)
- 离散输入 (Discrete Input) : 1 bit, 只读 (限位开关状态)
- 保持寄存器 (Holding Reg)  : 16 bit, 可读可写 (变频器频率设定)
- 输入寄存器 (Input Reg)    : 16 bit, 只读 (温度传感器读数)

传输层：
- Modbus RTU: 通过 RS-485 串口，二进制格式，有 CRC16 校验
- Modbus TCP: 通过以太网，在 MBAP 头 + RTU PDU，用 TCP 校验代替 CRC
```

### 4.2 寄存器映射 —— 把 Modbus 地址翻译成物理量

```c
// 变频器(VFD-001)的寄存器映射
tcpDevice.registers.append({0x1000, 1, 3, "frequency",  0.01, "Hz"});
//                           地址   数量 类型             缩放   单位
// 说明：读保持寄存器 0x1000，原始值 × 0.01 = 实际频率
// 如原始值 = 5000 → 50.00 Hz

tcpDevice.registers.append({0x1003, 1, 3, "speed", 1.0, "RPM"});
// 缩放系数 1.0 → 原始值直接等于实际值

tcpDevice.registers.append({0x0000, 1, 4, "temperature", 0.1, "°C"});
// type=4 是输入寄存器（只读），缩放 0.1
// 如原始值 = 253 → 25.3°C
```

**为什么需要 scale 字段？**

```
工业设备常用的技巧：用整数存浮点数。
如温度 25.3°C → 存为 253（×10），读回来后 253 × 0.1 = 25.3。

原因：
1. Modbus 寄存器是 16 位整数，不支持浮点
2. 整数传输比浮点更可靠（无 IEEE 754 字节序问题）
3. 节约带宽（16 位 vs 32 位 float）
```

### 4.3 Modbus RTU vs TCP 的处理差异

```c
struct ModbusDevice {
    bool tcpMode;    // ← 区分 RTU 和 TCP 的关键字段
    QString tcpHost; // TCP 模式用
    int     tcpPort;
    // RTU 模式共用串口（m_rtuPort），只需从站地址
};
```

**RTU 和 TCP 的差异**：
| 维度 | Modbus RTU | Modbus TCP |
|------|-----------|-----------|
| 物理层 | RS-485 (9.6~115.2kbps) | Ethernet (10/100Mbps) |
| 帧格式 | [地址][功能码][数据][CRC16] | [MBAP头][地址][功能码][数据] |
| 最大距离 | 1200m | 100m(铜线)/光纤更长 |
| 多站 | 一主多从，最多 247 站 | 一个 IP 一个端口一个站 |

### 4.4 轮询调度

```c
// 不同设备的轮询间隔不同
tcpDevice.pollIntervalMs = 200;  // 变频器状态变化快，200ms 轮询
rtuDevice.pollIntervalMs = 500;  // 温湿度变化慢，500ms 就够了

// 轮询时检查每个设备的上次轮询时间：
for (auto it = m_devices.begin(); it != m_devices.end(); ++it) {
    qint64 elapsed = now - lastPollTime[slaveId];
    if (elapsed < device.pollIntervalMs) {
        continue;  // 还没到该设备的轮询时间，跳过
    }
    // 到了就读取寄存器
}
```

---

## 五、CAN 采集器 —— SocketCAN + 帧解析

### 5.1 CAN 总线简介

```
CAN (Controller Area Network) 是汽车和工业自动化中
广泛使用的现场总线协议。

CAN 2.0B 特点：
- 多主架构：任意节点可随时发送
- 优先级仲裁：ID 越小优先级越高
- 最大 8 字节数据/帧
- 速度：最高 1 Mbps (@ 40m)
- 可靠性：每帧 CRC15 校验 + 自动重发

常用 CAN ID 约定（CANopen 协议族）：
- 0x181: 电机状态（转速、电流、温度、状态字）
- 0x281: 编码器位置
- 0x381: 驱动器控制字
```

### 5.2 CAN 帧解析规则

```c
CanFrameRule motorRule;
motorRule.canId      = 0x181;   // 匹配这个 CAN ID
motorRule.canMask    = 0x7FF;   // 标准帧(11-bit)全匹配
// canId & canMask == 0x181 & 0x7FF → 匹配

// 如果是扩展帧(29-bit)：
motorRule.canMask = 0x1FFFFFFF; // 匹配全部 29 位
```

**canMask 的作用**：

```
如果我只关心 ID 0x180~0x18F 范围的所有电机状态帧：
  canId = 0x180, canMask = 0x7F0
  0x181 & 0x7F0 = 0x180 → 匹配 ✓
  0x182 & 0x7F0 = 0x180 → 匹配 ✓
  0x190 & 0x7F0 = 0x190 → 不匹配 ✗

这在 CANopen 中很常见——一批设备用连续的 ID 范围。
```

### 5.3 字节解析 —— 从 CAN 帧提取物理量

```c
DeviceData CanCollector::extractMotorData(uint32_t canId, const QByteArray &data)
{
    // CANopen 电机状态帧 (8 字节)：
    // Byte 0-1: 转速 (int16, 单位 1 RPM, Little Endian)
    // Byte 2-3: 电流 (int16, 单位 0.1A, LE)
    // Byte 4-5: 电压 (int16, 单位 0.1V, LE)
    // Byte 6:   温度 (int8, 单位 1°C, 有符号)
    // Byte 7:   状态标志

    d.motorSpeed  = extractInt16LE(data, 0, 1.0);  // RPM
    d.current     = extractInt16LE(data, 2, 0.1);  // A
    d.voltage     = extractInt16LE(data, 4, 0.1);  // V
    d.temperature = (int8_t)data.at(6);             // °C (可为负)
}
```

**为什么 CAN 帧用 Little Endian 而自定义协议（项目1）用 Big Endian？**

```
这是历史原因，不是技术优劣：
- CAN 由 Bosch（德国）开发，但实际实现中大部分设备用 LE
  因为主流 MCU 是 ARM/Intel（LE）
- TCP/IP 网络协议（RFC 标准）规定 Big Endian（"网络字节序"）
- 写解析代码时，必须查设备手册确认字节序——不能想当然
```

---

## 六、MQTT 客户端 —— 可靠云端通信

### 6.1 遗嘱消息 (Last Will Testament)

```c
void GatewayApp::initNetwork()
{
    QJsonObject will;
    will["client_id"] = m_config.mqttClientId;
    will["status"] = "offline";
    will["timestamp"] = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    QJsonDocument willDoc(will);
    m_mqttClient->setWillMessage(
        "gateway/edge-gateway-001/will",
        willDoc.toJson(QJsonDocument::Compact),
        1,   // QoS 1
        true // retain: 新订阅者也能收到这条遗嘱
    );
}
```

**遗嘱消息解决什么问题？**

```
场景：网关突然断电/进程崩溃 → 没有机会发"我下线了"的消息。

MQTT broker 会：
1. 检测到 TCP 连接断开（Keep Alive 超时）
2. 自动把遗嘱消息发布到指定 topic
3. 云端收到 → 触发告警："边缘网关-001 离线！"

如果不设遗嘱：云端不知道网关是正常离线还是故障离线，
可能等了几分钟才发现数据断流。
```

### 6.2 指数退避重连

```c
// 初始 1 秒
m_reconnectDelayMs = 1000;  // MQTT_RECONNECT_BASE_MS

// 每次失败后 ×2
m_reconnectDelayMs = qMin(m_reconnectDelayMs * 2, 60000);
// 1s → 2s → 4s → 8s → 16s → 32s → 60s(上限) → ...

// 连接成功后重置
m_reconnectAttempts = 0;
m_reconnectDelayMs = 1000;
```

**为什么是指数退避而不是固定间隔？**

```
如果 MQTT broker 因为过载而拒绝连接，2000 个边缘网关同时用
固定 5 秒间隔重连 → 等于对 broker 发起 DDoS。

指数退避让每个网关的随机错开（加上不同初始连接时刻的抖动），
broker 的压力呈指数衰减。
```

### 6.3 离线消息缓存

```c
// 在 onDeviceDataReceived 中：
if (m_mqttClient && m_mqttClient->isConnected()) {
    m_mqttClient->publishDeviceData(data);  // 在线：直接发
} else {
    m_mqttClient->cacheMessage(topic, payload, qos); // 离线：缓存
}
```

**两级缓存策略**：

```
第一级：MQTT 客户端内存队列
  → m_cachedMessages（QQueue）
  → 上限 10000 条，超出则淘汰最旧的
  → MQTT 重连成功后调用 flushCachedMessages() 补发

第二级：SQLite 数据库
  → sync_status 表标记 "synced = 0"
  → 定时器 onCacheFlushTick() 每 5s 扫描未同步记录
  → 批量补传到云端后标记为 "synced = 1"
```

**为什么需要两级缓存？**

```
内存队列存不下太久的数据（网关可能断网几小时）。
SQLite 可以存几十万条断网期间的历史数据——网络恢复后按
先入先出顺序补传，保证数据完整性。
```

---

## 七、SQLite 数据库 —— 断网不丢数据

### 7.1 WAL 模式

```sql
PRAGMA journal_mode=WAL;
```

```
SQLite 默认使用"回滚日志"模式：写操作时锁定整个数据库，
其他读操作必须等待。

WAL (Write-Ahead Logging)：
- 写操作追加到 WAL 文件（顺序写，快）
- 读操作可以同时读取数据库文件（不受写锁影响）
- 多线程下一读一写可以同时进行

我们的场景正合适：采集线程在写数据，UI 线程同时在读数据做趋势图。
```

### 7.2 设备数据表设计

```sql
CREATE TABLE device_data (
    id              INTEGER PRIMARY KEY AUTOINCREMENT,
    device_id       TEXT    NOT NULL,
    device_type     TEXT    NOT NULL,   -- "modbus_rtu" | "modbus_tcp" | "can"
    timestamp       TEXT    NOT NULL,   -- ISO 8601 格式
    temperature     REAL,
    humidity        REAL,
    motor_speed     REAL,
    voltage         REAL,
    current         REAL,
    running_status  INTEGER DEFAULT 0,  -- 0=停机 1=运行 2=告警 3=故障
    extra_data      TEXT,               -- JSON 扩展字段
    created_at      TEXT    DEFAULT (datetime('now'))
);
```

**为什么用 TEXT 存时间而不是 INTEGER？**

```
SQLite 没有 DATETIME 类型。两种做法：
- INTEGER: 存 Unix 时间戳 → 可比较大小，但不能直接用 SQL 函数
- TEXT: 存 ISO 8601 字符串("2025-06-15T14:30:00") → 人类可读，SQLite 的 datetime() 函数支持

选 TEXT 的原因：
1. 调试时直接看数据库就知道时间，不需要转换
2. SQLite datetime 函数对 TEXT 格式支持最好
3. 查询去年今天的数据：WHERE timestamp >= datetime('now', '-1 year')
```

### 7.3 extra_data（JSON 扩展字段）

```sql
extra_data TEXT  -- 存 JSON 字符串
```

**为什么不给每个可能的字段都建一列？**

```
因为不同设备的字段差异很大：
- Modbus 设备：有 frequency, slave_id
- CAN 设备：有 can_id, position, status_byte
- 将来接入 Zigbee 设备：可能有 battery_level, link_quality

如果给每种设备各建一张表 → 联表查询复杂
如果建超大宽表（50 列）→ 大部分列是 NULL，浪费

JSON 扩展字段：
1. 灵活的 schema——新接入设备类型不需要 ALTER TABLE
2. SQLite 支持 json_extract() 函数做 JSON 内查询
3. 缺点是不能建索引 → 不能按 JSON 内字段高效查询
   解决方案：关键查询字段（temperature, running_status 等）
   仍然用独立列
```

---

## 八、Qt GUI —— 自绘仪表盘

### 8.1 圆形仪表 (GaugeWidget)

使用 `QPainter` 在 `paintEvent()` 中自绘：

```
组件结构：
1. 背景弧（270° 扇形）→ drawArc()
2. 色带：绿色（正常）→ 黄色（警告）→ 红色（危险）
3. 指针：计算角度 = 225° - ratio × 270°，画线
4. 中心圆点 + 数值文本
```

**为什么不直接用 QProgressBar 或现成的仪表库？**

```
1. QProgressBar 是水平的，工业监控习惯用圆形仪表
2. 第三方库（如 Qwt）引入依赖，ARM-Linux 交叉编译麻烦
3. 自绘的代码 ~100 行，可控性强，面试时还是加分项
```

### 8.2 状态指示灯 (StatusIndicator)

```c
// 用径向渐变模拟 LED 发光效果
QRadialGradient gradient(QPointF(10, 6), 12);
gradient.setColorAt(0, color.lighter(150));  // 中心高亮
gradient.setColorAt(0.5, color);              // 中间正常
gradient.setColorAt(1, color.darker(200));    // 边缘变暗
```

---

## 九、数据流全链路 —— 从设备到云端

```
  PLC (Modbus TCP)
     │
     ▼
  ModbusCollector (采集线程, 200ms 轮询)
     │
     │ emit dataCollected(DeviceData)
     ▼
  GatewayApp::onDeviceDataReceived() (主线程)
     │
     ├──► Database::insertDeviceData()      → SQLite 持久化
     │
     ├──► MqttClient::publishDeviceData()   → 云端 (在线时)
     │    或 MqttClient::cacheMessage()     → 内存队列 (离线时)
     │
     └──► emit deviceDataReceived(data)     → MainWindow::updateDeviceData()
                                              → DashboardWidget::updateData()
                                              → GaugeWidget::setValue()
```

**面试时可以说**：整个链路的延迟从采集到 UI 刷新 < 300ms（200ms 轮询 + 信号槽传递 ~几微秒 + 渲染 ~16ms）。

---

## 十、面试模拟

### Q1: "三线程架构是怎么通信的？"

```
A: 通过 Qt 信号槽机制：
- ModbusCollector 的数据通过 emit dataCollected(data) 发出
- GatewayApp 在主线程接收（Qt::AutoConnection 自动判断用 QueuedConnection）
- 跨线程的方法调用（如云端下发写寄存器指令）用
  QMetaObject::invokeMethod + Qt::QueuedConnection 确保线程安全

不会出现两个线程同时访问同一对象的情况。
```

### Q2: "如果 MQTT broker 挂了怎么办？"

```
A: 三层保障：
1. 指数退避重连（1s→2s→4s→...→60s），不给 broker 造成二次伤害
2. 重连期间数据存入内存队列（最多 10000 条） + SQLite（无上限）
3. 边缘网关的本地监控功能不受影响——UI 显示、数据库存储都正常
   这就是"边缘计算"的核心价值：网络断了也能独立工作
```

### Q3: "Modbus RTU 和 TCP 有什么不同？你怎么统一处理的？"

```
A:
RTU: RS-485 串口，半双工，一条总线上可以挂多个从站（通过 slave ID 区分）
TCP: 以太网，全双工，每个 IP:Port 一个从站

统一处理：ModbusDevice 结构体中的 tcpMode 字段区分模式。
轮询时走不同的 modbus context（RTU 共享串口，TCP 各自连接）。

寄存器读写接口是一样的——libmodbus 封装了传输层差异。
```

### Q4: "SQLite 在 ARM-Linux 上性能怎么样？"

```
A: 实测写入性能：
- 单条 insert: ~500 条/秒
- 事务批量 insert (100 条/事务): ~50000 条/秒

本系统每秒产生约 10 条数据（几台设备 × 500ms 轮询），
SQLite 完全够用。WAL 模式保证了写入不阻塞读取。
```

### Q5: "为什么用 Qt 6 而不是用 Electron/Web 前端？"

```
A:
1. 目标平台是 ARM-Linux 嵌入式板（如树莓派 CM4、i.MX6ULL），
   Electron 内存占用 200MB+，Qt 可以控制在 50MB 以内
2. 需要直接访问串口 (/dev/ttyUSB0) 和 SocketCAN——浏览器做不到
3. Qt 的 QMqttClient 和 QCanBus 是官方模块，不需要额外集成
4. C++ 性能比 JS 好，PI 控制算法和数据库操作都更快
```
