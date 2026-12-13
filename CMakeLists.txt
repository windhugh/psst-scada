cmake_minimum_required(VERSION 3.21)

project(PSST VERSION 1.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Core Network Sql HttpServer WebSockets)

# 公共静态库：类型、JSON、日志、配置、点表（前置机/主站/模拟器共用）
add_library(psst_common STATIC
    src/common/Types.h
    src/common/JsonUtils.h
    src/common/Config.h
    src/common/Config.cpp
    src/common/Logger.h
    src/common/Logger.cpp
    src/common/PointTable.h
    src/common/PointTable.cpp
    src/common/iec104/Iec104Codec.h
    src/common/iec104/Iec104Codec.cpp
    src/common/iec61850/MmsCodec.h
    src/common/iec61850/MmsCodec.cpp
    src/common/PrivateFrameCodec.h
)

target_include_directories(psst_common PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(psst_common PUBLIC Qt6::Core)

if (WIN32)
    target_compile_definitions(psst_common PRIVATE NOMINMAX)
endif()

# V1.1 单进程基线程序，保留用于联调参考
set(PSST_SOURCES
    src/main.cpp

    src/core/RealtimeStore.h
    src/core/RealtimeStore.cpp
    src/core/HistoryStore.h
    src/core/HistoryStore.cpp
    src/core/AlarmEngine.h
    src/core/AlarmEngine.cpp
    src/core/AuthService.h
    src/core/AuthService.cpp

    src/driver/IProtocolDriver.h
    src/driver/ModbusTcpMaster.h
    src/driver/ModbusTcpMaster.cpp
    src/driver/Iec104Master.h
    src/driver/Iec104Master.cpp
    src/driver/Ied61850MockDriver.h
    src/driver/Ied61850MockDriver.cpp
    src/driver/DriverManager.h
    src/driver/DriverManager.cpp

    src/sim/SimulationService.h
    src/sim/SimulationService.cpp

    src/api/WsHub.h
    src/api/WsHub.cpp
    src/api/StaticFiles.h
    src/api/StaticFiles.cpp
    src/api/ApiRouter.h
    src/api/ApiRouter.cpp

    src/master/topology/TopologyService.h
    src/master/topology/TopologyService.cpp
)

add_executable(psst ${PSST_SOURCES})

target_include_directories(psst PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)

target_link_libraries(psst PRIVATE
    psst_common
    Qt6::Core
    Qt6::Network
    Qt6::Sql
    Qt6::HttpServer
    Qt6::WebSockets
)

if (WIN32)
    target_compile_definitions(psst PRIVATE NOMINMAX)
endif()

# 前置机：多规约接入 + IEC104 服务端（M2）
add_executable(psst-fep
    src/fep/main_fep.cpp
    src/fep/store/FepStore.h
    src/fep/store/FepStore.cpp
    src/fep/mapping/MappingTable.h
    src/fep/mapping/MappingTable.cpp
    src/fep/command/CommandExecutor.h
    src/fep/command/CommandExecutor.cpp
    src/fep/iec104/Iec104Server.h
    src/fep/iec104/Iec104Server.cpp
    src/driver/IProtocolDriver.h
    src/driver/ModbusTcpMaster.h
    src/driver/ModbusTcpMaster.cpp
    src/driver/MmsMockMaster.h
    src/driver/MmsMockMaster.cpp
    src/driver/Iec61850Master.h
    src/driver/Iec61850Master.cpp
    src/driver/PrivateFrameMaster.h
    src/driver/PrivateFrameMaster.cpp
)
target_link_libraries(psst-fep PRIVATE psst_common Qt6::Core Qt6::Network)

# 主站：IEC104 客户端 + 实时库/告警/历史/Web（M4）
set(MASTER_SOURCES ${PSST_SOURCES})
list(REMOVE_ITEM MASTER_SOURCES src/main.cpp)
add_executable(psst-master
    src/master/main_master.cpp
    ${MASTER_SOURCES}
)
target_link_libraries(psst-master PRIVATE
    psst_common
    Qt6::Core
    Qt6::Network
    Qt6::Sql
    Qt6::HttpServer
    Qt6::WebSockets
)

# 独立装置模拟器：Modbus TCP 从站 + HTTP 控制接口（M5）
add_executable(psst-sim
    src/simulator/main_simulator.cpp
    src/simulator/MmsMockServer.h
    src/simulator/MmsMockServer.cpp
    src/simulator/Iec61850Server.h
    src/simulator/Iec61850Server.cpp
    src/simulator/PrivateFrameServer.h
    src/simulator/PrivateFrameServer.cpp
    src/sim/SimulationService.cpp
)
target_compile_definitions(psst-sim PRIVATE PSST_SIM_STANDALONE)
target_include_directories(psst-sim PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(psst-sim PRIVATE
    psst_common
    Qt6::Core
    Qt6::Network
    Qt6::HttpServer
)

# 临时 104 解码探针（用于 M2 验收，后续由主站 104 客户端替代）
add_executable(psst-104probe src/tools/main_104probe.cpp)
target_link_libraries(psst-104probe PRIVATE psst_common Qt6::Core Qt6::Network)

# 将配置与前端产物同步到可执行文件目录，便于直接运行与打包
add_custom_command(TARGET psst POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${CMAKE_CURRENT_SOURCE_DIR}/config $<TARGET_FILE_DIR:psst>/config
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${CMAKE_CURRENT_SOURCE_DIR}/web/dist $<TARGET_FILE_DIR:psst>/web/dist
    COMMENT "同步 config 与 web/dist 到输出目录"
)

add_custom_command(TARGET psst-fep POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${CMAKE_CURRENT_SOURCE_DIR}/config/fep $<TARGET_FILE_DIR:psst-fep>/config/fep
    COMMENT "同步 config/fep 到前置机输出目录"
)

add_custom_command(TARGET psst-sim POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${CMAKE_CURRENT_SOURCE_DIR}/config/sim $<TARGET_FILE_DIR:psst-sim>/config/sim
    COMMENT "同步 config/sim 到模拟器输出目录"
)

add_custom_command(TARGET psst-master POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${CMAKE_CURRENT_SOURCE_DIR}/config/master $<TARGET_FILE_DIR:psst-master>/config/master
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${CMAKE_CURRENT_SOURCE_DIR}/web/dist $<TARGET_FILE_DIR:psst-master>/web/dist
    COMMENT "同步 config/master 与 web/dist 到主站输出目录"
)
