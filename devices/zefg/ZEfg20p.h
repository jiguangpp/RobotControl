#pragma once

#include <cstdint>
#include <string>

#include <modbus/modbus.h>

/**
 * 慧灵 Z-EFG-20P 电动夹爪（RS485 / Modbus RTU）控制类。
 *
 * 依据《Z-EFG-20P 产品手册》通讯协议：
 *   - 通讯参数：115200 8N1，默认从站地址 1；
 *   - 支持功能码 0x03 / 0x06 / 0x10；
 *   - 夹持位置/速度/电流都是 float，占两个寄存器，大端（ABCD）；
 *   - 向 0x0002 写入目标位置即触发动作，0x0041 反馈夹持状态。
 *
 * 本类只依赖 libmodbus，不依赖 Qt；一个实例只能在同一个线程中使用。
 */

struct ZEfg20pStatus {
    bool valid = false;
    uint16_t initState = 0;   // 0 未初始化 / 5 初始化完成 / 其它 初始化中
    uint16_t gripState = 0;   // 0 到位 / 1 运动中 / 2 夹持 / 3 掉落
    double positionMm = 0.0;  // 0x0042 位置反馈
    int32_t errorCode = 0;    // 0x0050 错误警告信息
};

class ZEfg20p {
public:
    // 保持寄存器
    enum Register : uint16_t {
        RegInitialize      = 0x0000,  // 写 1：单方向校准
        RegPosition        = 0x0002,  // float mm，0~20
        RegSpeed           = 0x0004,  // float mm/s，1~200
        RegCurrent         = 0x0006,  // float A，0.1~0.5
        RegMotorEnable     = 0x0016,  // 0 关闭电机输出 / 1 使能
        RegInitState       = 0x0040,  // 0 未初始化 / 5 完成 / 其它 初始化中
        RegGripState       = 0x0041,  // 0 到位 / 1 运动中 / 2 夹持 / 3 掉落
        RegPositionActual  = 0x0042,  // float mm
        RegErrorCode       = 0x0050,  // int32
    };

    // 0x0041 夹持状态
    enum GripState : uint16_t {
        StateInPlace = 0,
        StateMoving  = 1,
        StateGrasped = 2,
        StateDropped = 3,
    };

    struct Config {
        std::string port = "/dev/ttyUSB0";
        int baudRate = 115200;
        int slaveId = 1;
        int timeoutMs = 500;         // 单次 Modbus 响应超时
        int interFrameDelayMs = 20;  // 两次事务之间的帧间隔
        int retries = 1;             // 失败重试次数
        double openPositionMm = 20.0;  // 释放位置，20mm 为全开行程
    };

    ZEfg20p();
    explicit ZEfg20p(Config config);
    ~ZEfg20p();

    ZEfg20p(const ZEfg20p&) = delete;
    ZEfg20p& operator=(const ZEfg20p&) = delete;

    bool openPort(std::string* error = nullptr);
    void closePort();
    bool isOpen() const { return ctx_ != nullptr; }

    // 一次读回初始化状态、夹持状态、位置反馈与错误码
    bool readStatus(ZEfg20pStatus* status, std::string* error = nullptr);

    // 初始化（校准），对应 0x0000 = 1
    bool initialize(std::string* error = nullptr);
    bool setMotorEnabled(bool enable, std::string* error = nullptr);
    bool setSpeed(double mmPerSec, std::string* error = nullptr);
    bool setCurrent(double ampere, std::string* error = nullptr);
    bool setPosition(double mm, std::string* error = nullptr);

    // 夹取：运动到指定位置（默认 0mm，完全闭合）
    bool grasp(double positionMm = 0.0, std::string* error = nullptr);
    // 释放：运动到全开位置（默认 20mm）
    bool release(std::string* error = nullptr);

    void setOpenPosition(double mm) { config_.openPositionMm = mm; }
    double openPosition() const { return config_.openPositionMm; }

    const Config& config() const { return config_; }

    // 夹持状态文本，用于界面/日志
    static std::string gripStateText(uint16_t state);

private:
    bool readRegisters(int address, int count, uint16_t* values, std::string* error);
    bool writeRegisters(int address, const uint16_t* values, int count, std::string* error);
    bool writeFloat(int address, double value, std::string* error);
    bool beginTransaction(std::string* error);

    static void setError(std::string* error, const std::string& message);

    Config config_;
    modbus_t* ctx_ = nullptr;
};
