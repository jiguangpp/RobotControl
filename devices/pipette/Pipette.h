#pragma once

#include <cstdint>
#include <string>

#include <modbus/modbus.h>

/**
 * 16 伺服系列单通道移液枪（RS485 / Modbus RTU）控制类。
 *
 * 依据手册《16伺服系列移液器1000μl用户指南 V1（RS485版本）》：
 *   - 通讯参数：115200 8N1，默认从站地址 1；
 *   - 状态用功能码 0x04 读输入寄存器；
 *   - 参数/命令用 0x03 / 0x06 / 0x10 读写保持寄存器；
 *   - 移液量、速度分辨率 0.1；Z 轴位置/速度分辨率 0.1 mm。
 *
 * 本类只依赖 libmodbus，不依赖 Qt；一个实例只能在同一个线程中使用。
 */

struct PipetteStatus {
    bool valid = false;
    // 0 空闲 / 1 吸液 / 2 吐液 / 3 退Tip / 4 探液 / 5 保持 / 6 复位 /
    // 7 停止 / 88 未复位 / 99 错误
    uint16_t runState = 0;
    uint16_t errorCode = 0;
    uint16_t aspirateAnomaly = 0;   // bit0 气泡 bit1 凝块 bit2 空吸
    uint16_t levelDetectState = 0;  // 0 探测失败 1 探测成功
    uint16_t tipPresent = 0;        // 0 无Tip 1 有Tip
    double maxVolumeUl = 0.0;       // 枪最大容量
    double remainingVolumeUl = 0.0; // Tip 内剩余液量
    int16_t pressurePa = 0;         // 当前气压
    uint16_t pressurePeakToPeakPa = 0;
    double pressureVolumeUl = 0.0;  // 气压换算吸液量
    int16_t motorAngleRad = 0;      // 吸液电机角度
    int16_t motorSpeedRpm = 0;      // 吸液电机转速
    double zPositionMm = 0.0;       // Z 轴位置（0 = 顶部原点）
    double zSpeedMmPerSec = 0.0;    // Z 轴速度
    int16_t capacitancePf = 0;      // 电容液面探测值
    double chamberTempC = 0.0;      // 腔体温度
};

class Pipette {
public:
    // 输入寄存器（功能码 0x04）
    enum InputRegister : uint16_t {
        RegDeviceType         = 0x0000,
        RegVersion            = 0x0001,
        RegSn                 = 0x0002,  // 0x0002~0x0006
        RegRunState           = 0x0010,
        RegErrorCode          = 0x0011,
        RegAspirateAnomaly    = 0x0012,
        RegLevelDetectState   = 0x0013,
        RegTipPresent         = 0x0014,
        RegMaxVolume          = 0x0015,
        RegRemainingVolume    = 0x0016,
        RegPressure           = 0x0017,
        RegPressurePeakToPeak = 0x0018,
        RegPressureVolume     = 0x0019,
        RegMotorAngle         = 0x001A,
        RegMotorSpeed         = 0x001B,
        RegZPosition          = 0x001C,
        RegZSpeedActual       = 0x001D,
        RegCapacitance        = 0x001E,
        RegChamberTemp        = 0x001F,
    };

    // 保持寄存器（功能码 0x03 / 0x06 / 0x10）
    enum HoldingRegister : uint16_t {
        RegSlaveId            = 0x0100,
        RegBaudRate           = 0x0101,
        RegPowerOnHome        = 0x0150,
        RegAspirateCalibration= 0x0151,
        RegEmptyDetectEnable  = 0x0152,
        RegClotDetectEnable   = 0x0153,
        RegBubbleDetectEnable = 0x0154,
        RegEmptyThreshold     = 0x0155,
        RegClotThreshold      = 0x0156,
        RegBubbleThreshold    = 0x0157,
        RegBacklash           = 0x0158,
        RegTipCapacity        = 0x0159,
        RegTargetVolume1      = 0x015A,
        RegTargetVolume2      = 0x015B,
        RegCalibratedVolume1  = 0x015C,
        RegCalibratedVolume2  = 0x015D,
        RegDripMode           = 0x015E,
        RegDripPressure       = 0x015F,
        RegDripTipParam       = 0x0160,
        RegDripManualSpeed    = 0x0161,
        RegDripManualMax      = 0x0162,
        RegFollowMode         = 0x0163,
        RegFollowAspirate     = 0x0164,
        RegFollowDispense     = 0x0165,
        RegFollowLiquidCoef   = 0x0166,
        RegFollowTipCoef      = 0x0167,
        RegFollowManualSpeed  = 0x0168,
        RegFollowManualArea   = 0x0169,
        RegSoftReset          = 0x0200,
        RegSaveParams         = 0x0201,
        RegFactoryReset       = 0x0202,
        RegCommand            = 0x0300,
        RegPreAspirateVolume  = 0x0301,
        RegAspirateVolume     = 0x0302,
        RegAspirateSpeed      = 0x0303,
        RegAspirateCutoffSpeed= 0x0304,
        RegAspirateArea       = 0x0305,
        RegDispenseVolume     = 0x0306,
        RegDispenseSpeed      = 0x0307,
        RegDispenseReturn     = 0x0308,
        RegDispenseReturnSpeed= 0x0309,
        RegEjectSpeed         = 0x030A,
        RegEjectDistance      = 0x030B,
        RegLevelDetectMode    = 0x030C,
        RegLevelDetectPressure= 0x030D,
        RegLevelDetectCap     = 0x030E,
        RegLevelDetectTimeoutEn = 0x030F,
        RegLevelDetectTimeout = 0x0310,
        RegLevelDetectZSpeed  = 0x0311,
        RegZLinkMode          = 0x0312,
        RegZControlMode       = 0x0313,
        RegZSpeed             = 0x0316,  // Z 轴速度（0.1 mm/s）
        // 以下两个寄存器手册 V1 未定义，是 V3.1.6 固件实际使用的（FinalTools 抓包确认）：
        RegZMoveParam         = 0x0317,  // 每次移动都写 0，疑似加速度/相对目标，原样照写
        RegZTargetAbsolute    = 0x0318,  // Z 轴绝对目标位置（0.1 mm）
    };

    // 0x0300 运行命令
    enum Command : uint16_t {
        CmdHome        = 1,  // 归位
        CmdAbort       = 2,  // 中止当前运动
        CmdLevelDetect = 3,  // 液面探测
        CmdAspirate    = 4,  // 吸液
        CmdDispense    = 5,  // 吐液
        CmdEjectTip    = 6,  // 退 Tip 头
    };

    // 0x0312 Z 轴联动模式：实测 V3.1.6 只接受 0/1，写 2 会返回 Illegal data value。
    // FinalTools 单独控制 Z 轴时用的是 ZLinkGun(1)，而不是手册 V1 写的 2。
    enum ZLinkMode : uint16_t {
        ZLinkOff      = 0,  // 关闭联动
        ZLinkGun      = 1,  // 枪转发（FinalTools 用这个值做 Z 轴单独调试）
        ZLinkExternal = 2,  // 手册 V1 的“外部控制”，V3.1.6 固件不支持
    };

    // 0x0313 Z 轴控制命令：bit15 是执行位，必须置 1；其余位是命令码。
    // 只写 1/2/3 会返回 Illegal data value，必须带 bit15 固件才会动作。
    enum ZControlCommand : uint16_t {
        ZCmdMove  = 0x8001,  // 按 0x0318 的目标位置移动（FinalTools 抓包实测）
        ZCmdReset = 0x8002,  // Z 轴复位/回零（FinalTools 抓包实测，实测从 50mm 回到 0）
    };

    struct Config {
        std::string port = "/dev/ttyUSB0";
        int baudRate = 115200;
        int slaveId = 1;
        int timeoutMs = 500;         // 单次 Modbus 响应超时
        int interFrameDelayMs = 20;  // 两次事务之间的帧间隔
        int retries = 1;             // 失败重试次数
    };

    struct DeviceInfo {
        bool valid = false;
        uint16_t deviceType = 0;
        uint16_t version = 0;  // 例如 0x1234 表示 V1.2.34
        uint16_t sn[5] = {};
    };

    Pipette();
    explicit Pipette(Config config);
    ~Pipette();

    Pipette(const Pipette&) = delete;
    Pipette& operator=(const Pipette&) = delete;

    bool openPort(std::string* error = nullptr);
    void closePort();
    bool isOpen() const { return ctx_ != nullptr; }

    // ---------------- 信息与状态 ----------------
    bool readDeviceInfo(DeviceInfo* info, std::string* error = nullptr);
    bool readStatus(PipetteStatus* status, std::string* error = nullptr);
    bool readInputRegisters(int address, int count, uint16_t* values,
                            std::string* error = nullptr);
    bool readHoldingRegisters(int address, int count, uint16_t* values,
                              std::string* error = nullptr);
    bool readHoldingRegister(int address, uint16_t* value, std::string* error = nullptr);

    // ---------------- 移液动作 ----------------
    // 归位（移液轴 + Z 轴），对应 0x0300 = 1
    bool home(std::string* error = nullptr);
    // 中止当前动作，对应 0x0300 = 2
    bool stop(std::string* error = nullptr);

    // 吸液：预吸量 preVolumeUl、吸液量 volumeUl、吸液速度 speedUlPerSec
    bool aspirate(double volumeUl, double speedUlPerSec, double preVolumeUl = 0.0,
                  std::string* error = nullptr);
    // 吐液：吐液量、速度、回吸量、回吸速度
    bool dispense(double volumeUl, double speedUlPerSec, double returnVolumeUl = 0.0,
                  double returnSpeedUlPerSec = 10.0, std::string* error = nullptr);
    // 退 Tip 头：V3.1.6 固件写 0x030A/0x030B 参数后再发命令会卡在“退Tip中”不返回，
    // 与 FinalTools 保持一致，只发命令 6，速度/距离使用设备内已保存的参数。
    bool ejectTip(std::string* error = nullptr);

    // ---------------- Z 轴单独运动 ----------------
    // 绝对位置（0 = 顶部原点，最大行程 180 mm）
    bool moveZAbsolute(double positionMm, double speedMmPerSec = 50.0,
                       std::string* error = nullptr);
    // 相对位置，负数向上、正数向下
    bool moveZRelative(double deltaMm, double speedMmPerSec = 50.0,
                       std::string* error = nullptr);
    // Z 轴复位（回顶部原点）
    bool resetZ(std::string* error = nullptr);

    bool writeHoldingRegister(int address, uint16_t value, std::string* error = nullptr);
    bool writeHoldingRegisters(int address, const uint16_t* values, int count,
                               std::string* error = nullptr);
    bool setZLinkMode(uint16_t mode, std::string* error = nullptr);

    const Config& config() const { return config_; }

    // 运行状态文本，用于界面/日志
    static std::string runStateText(uint16_t state);

private:
    bool readRegisters(int address, int count, uint16_t* values, std::string* error);
    bool writeRegisters(int address, const uint16_t* values, int count, std::string* error);
    bool writeCommand(uint16_t command, std::string* error);
    bool beginTransaction(std::string* error);

    static void setError(std::string* error, const std::string& message);

    Config config_;
    modbus_t* ctx_ = nullptr;
};
