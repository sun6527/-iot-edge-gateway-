cmake_minimum_required(VERSION 3.16)
project(IoTEdgeGateway VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

# ========== Qt 6 依赖 ==========
find_package(Qt6 REQUIRED COMPONENTS
    Core
    Gui
    Widgets
    Network         # TCP Socket
    Mqtt            # MQTT Client
    SerialPort      # Modbus RTU/串口
    Sql             # SQLite
)

# ========== 源文件 ==========
set(SOURCES
    src/main.cpp
    src/gateway_app.cpp

    # 数据采集层
    src/collectors/modbus_collector.cpp
    src/collectors/can_collector.cpp

    # 网络层
    src/network/mqtt_client.cpp

    # 存储层
    src/storage/database.cpp

    # UI 层
    src/ui/main_window.cpp
    src/ui/dashboard_widget.cpp
)

# ========== 头文件 ==========
set(HEADERS
    include/gateway_app.h
    include/collectors/modbus_collector.h
    include/collectors/can_collector.h
    include/network/mqtt_client.h
    include/storage/database.h
    include/ui/main_window.h
    include/ui/dashboard_widget.h
)

# ========== 构建目标 ==========
add_executable(${PROJECT_NAME}
    ${SOURCES}
    ${HEADERS}
)

target_include_directories(${PROJECT_NAME} PRIVATE
    ${CMAKE_SOURCE_DIR}/include
)

target_link_libraries(${PROJECT_NAME} PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Network
    Qt6::Mqtt
    Qt6::SerialPort
    Qt6::Sql
)

# ========== 安装 ==========
install(TARGETS ${PROJECT_NAME}
    RUNTIME DESTINATION bin
)
