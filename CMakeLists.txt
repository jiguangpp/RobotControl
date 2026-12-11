cmake_minimum_required(VERSION 3.16)

project(RobotControl VERSION 0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_INCLUDE_CURRENT_DIR ON)

if (NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# ---------------------------------------------------------------------------
# Qt
# ---------------------------------------------------------------------------
find_package(QT NAMES Qt6 Qt5 REQUIRED COMPONENTS Widgets)
find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Widgets)

# ---------------------------------------------------------------------------
# libmodbus（旋转夹爪走 RS485 / Modbus RTU）
# ---------------------------------------------------------------------------
find_package(PkgConfig REQUIRED)
pkg_check_modules(MODBUS REQUIRED IMPORTED_TARGET libmodbus)

# ---------------------------------------------------------------------------
# SOEM
# ---------------------------------------------------------------------------
find_path(SOEM_INCLUDE_DIR soem/ethercat.h
  HINTS $ENV{HOME}/.local/include /usr/local/include /usr/include)
find_library(SOEM_LIBRARY NAMES soem
  HINTS $ENV{HOME}/.local/lib /usr/local/lib /usr/lib)

if (NOT SOEM_INCLUDE_DIR OR NOT SOEM_LIBRARY)
  message(FATAL_ERROR
    "找不到 SOEM。\n"
    "  安装到用户目录后用 -DSOEM_ROOT=... 指定，或安装到 /usr/local。")
endif()

message(STATUS "SOEM 头文件: ${SOEM_INCLUDE_DIR}")
message(STATUS "SOEM 库    : ${SOEM_LIBRARY}")

find_package(Threads REQUIRED)

# ---------------------------------------------------------------------------
# 主程序
# ---------------------------------------------------------------------------
add_executable(RobotControl
  src/main.cpp
  src/MainWindow.cpp
  src/MainWindow.h
  src/MotorPage.cpp
  src/MotorPage.h
  src/MotorService.cpp
  src/MotorService.h
  src/AxisPanel.cpp
  src/AxisPanel.h
  src/FlowEngine.cpp
  src/FlowEngine.h
  src/FlowPage.cpp
  src/FlowPage.h
  src/FlowProgram.cpp
  src/FlowProgram.h
  src/GripperPage.cpp
  src/GripperPage.h
  src/GripperService.cpp
  src/GripperService.h
  src/PipettePage.cpp
  src/PipettePage.h
  src/PipetteService.cpp
  src/PipetteService.h
  src/ZEfg20pPage.cpp
  src/ZEfg20pPage.h
  src/ZEfg20pService.cpp
  src/ZEfg20pService.h
  devices/ecat/EcatCore.cpp
  devices/ecat/EcatCore.h
  devices/ecat/EcatWorker.cpp
  devices/ecat/EcatWorker.h
  devices/gripper/GripperWorker.cpp
  devices/gripper/GripperWorker.h
  devices/gripper/RotaryGripper.cpp
  devices/gripper/RotaryGripper.h
  devices/pipette/Pipette.cpp
  devices/pipette/Pipette.h
  devices/pipette/PipetteWorker.cpp
  devices/pipette/PipetteWorker.h
  devices/zefg/ZEfg20p.cpp
  devices/zefg/ZEfg20p.h
  devices/zefg/ZEfg20pWorker.cpp
  devices/zefg/ZEfg20pWorker.h
)

target_include_directories(RobotControl PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/src
  ${CMAKE_CURRENT_SOURCE_DIR}/devices/ecat
  ${CMAKE_CURRENT_SOURCE_DIR}/devices/gripper
  ${CMAKE_CURRENT_SOURCE_DIR}/devices/pipette
  ${CMAKE_CURRENT_SOURCE_DIR}/devices/zefg
  ${SOEM_INCLUDE_DIR}
  ${SOEM_INCLUDE_DIR}/soem
)

target_link_libraries(RobotControl PRIVATE
  Qt${QT_VERSION_MAJOR}::Widgets
  ${SOEM_LIBRARY}
  PkgConfig::MODBUS
  Threads::Threads
)

target_compile_options(RobotControl PRIVATE -Wall -Wextra)

# ---------------------------------------------------------------------------
# EtherCAT 需要 CAP_NET_RAW / CAP_NET_ADMIN。可以在构建后尝试免密设置，
# 失败也不影响编译；首次使用请手动执行一次：
#   sudo setcap cap_net_raw,cap_net_admin+eip ./RobotControl
# 或： cmake --build build --target ecat_cap
# ---------------------------------------------------------------------------
find_program(SETCAP_EXECUTABLE setcap)
if (SETCAP_EXECUTABLE)
  add_custom_command(TARGET RobotControl POST_BUILD
    COMMAND sh -c "sudo -n ${SETCAP_EXECUTABLE} cap_net_raw,cap_net_admin+eip '$<TARGET_FILE:RobotControl>' >/dev/null 2>&1 || true"
    COMMENT "尝试设置 EtherCAT 原始套接字权限（失败时请手动 setcap）"
    VERBATIM)

  add_custom_target(ecat_cap
    COMMAND sudo ${SETCAP_EXECUTABLE} cap_net_raw,cap_net_admin+eip $<TARGET_FILE:RobotControl>
    DEPENDS RobotControl
    COMMENT "为 RobotControl 授予 EtherCAT 原始套接字权限（需要 sudo 密码）"
  )
endif()
