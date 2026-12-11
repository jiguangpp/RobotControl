#pragma once

#include <cstdint>
#include <string>

#include <modbus/modbus.h>

/**
 * ERG-S08-BH485-EK1000 步进旋转夹爪的 Modbus-RTU 控制类。
 *
 * 设备内部有两个 Modbus 从站（寄存器表相同，靠 ADR=12 的板类型区分）：
 *   - 夹持板：负责“夹 / 开”
 *   - 旋转板：负责旋转到目标位置
 * 出厂默认地址一般为 1 和 2，可用命令行 scan 命令确认。
 *
 * 本类只依赖 libmodbus，不依赖 Qt，后续可以整体拷贝到 RobotControl 的
 * devices/gripper 目录，在 QThread 工作线程里创建并使用。
 *
 * 注意：一个实例只能在一个线程中使用（libmodbus 上下文不是线程安全的）。
 */
class RotaryGripper {
public:
    // 寄存器地址（手册第六章）
    enum Register : uint16_t {
        RegCommand         = 0,   // 读：夹爪状态；写：命令字
        RegAxisRunning     = 1,   // 0=停止 1=运行
        RegErrorCode       = 2,   // 0=无故障
        RegTargetHigh      = 3,   // 目标位置高 16 位
        RegTargetLow       = 4,   // 目标位置低 16 位
        RegActualHigh      = 5,   // 实际位置高 16 位
        RegActualLow       = 6,   // 实际位置低 16 位
        RegSlaveAddress    = 7,
        RegBaudRate        = 8,   // 0=9600 1=19200 2=38400 3=57600 4=115200
        RegRotationSpeed   = 9,   // 圈/秒
        RegGripSpeed       = 10,  // 毫米/秒
        RegMotorState      = 11,  // 1=使能 0=失效
        RegBoardType       = 12,  // 0=通用板 1=夹持板 2=旋转板
        RegGripPosition    = 13,
        RegGripMaxPosition = 14,  // 夹持最大位置，不超过 8000
        RegPulsesPerRev    = 15,  // 一圈脉冲数
        RegMicrostep       = 16,  // 0=200 1=400 2=800 3=1600 4=3200 5=6400
        RegDynamicTorque   = 17,  // 1~100
        RegStaticTorque    = 18,  // 1~100
        RegGripTolerance   = 19,  // 物料开口误差，单位脉冲
        RegEncoderHigh     = 20,
        RegEncoderLow      = 21,
    };

    // 命令字（写入 ADR=0）
    enum Command : uint16_t {
        CmdMove       = 1,  // 移动到目标位置
        CmdStop       = 2,  // 停止
        CmdGrip       = 3,  // 夹
        CmdOpen       = 4,  // 开
        CmdEnable     = 5,  // 电机使能
        CmdDisable    = 6,  // 电机失效
        CmdReset      = 7,  // 复位
        CmdClearFault = 8,  // 故障清除
    };

    struct Config {
        std::string port = "/dev/ttyUSB0";
        int baudRate = 115200;
        int gripSlaveId = 1;    // 夹持板从站地址
        int rotateSlaveId = 2;  // 旋转板从站地址
        int timeoutMs = 300;    // 单次 Modbus 响应超时
        int interFrameDelayMs = 30;  // 两次 Modbus 事务之间的间隔
        int retries = 1;             // 事务失败后的重试次数
    };

    struct Status {
        bool valid = false;
        int slaveId = 0;
        uint16_t gripperState = 0;  // 0=初始 1=开 2=开中 3=夹 4=夹中 5=夹料失败
        uint16_t axisRunning = 0;   // 0=停止 1=运行
        uint16_t errorCode = 0;     // 0=无故障
        uint16_t motorEnabled = 0;  // 1=使能
        uint16_t boardType = 0;     // 0=通用板 1=夹持板 2=旋转板
        int32_t targetPosition = 0; // 单位：脉冲
        int32_t actualPosition = 0; // 单位：脉冲
    };

    RotaryGripper();
    explicit RotaryGripper(Config config);
    ~RotaryGripper();

    RotaryGripper(const RotaryGripper&) = delete;
    RotaryGripper& operator=(const RotaryGripper&) = delete;

    // 打开串口（115200, 8N1）。成功返回 true，失败时通过 error 返回原因。
    bool openPort(std::string* error = nullptr);
    void closePort();
    bool isOpen() const { return ctx_ != nullptr; }

    // ---------------- 夹持控制 ----------------
    bool grip(std::string* error = nullptr);    // 夹
    bool release(std::string* error = nullptr); // 开
    bool setGripSpeed(int mmPerSecond, std::string* error = nullptr);
    bool setGripTorque(int dynamicPercent, int staticPercent, std::string* error = nullptr);

    // ---------------- 旋转控制 ----------------
    // 旋转到控制器内部坐标系的绝对角度（度）。
    bool rotateTo(double degrees, std::string* error = nullptr);
    // 相对当前位置旋转（度），正数正转、负数反转。
    bool rotateBy(double degrees, std::string* error = nullptr);
    bool setRotationSpeed(int revolutionsPerSecond, std::string* error = nullptr);

    // ---------------- 通用操作 ----------------
    bool stop(std::string* error = nullptr);
    bool clearFault(std::string* error = nullptr);

    // 读取指定从站的 0~12 号寄存器并组装成状态。
    bool readStatus(int slaveId, Status* status, std::string* error = nullptr);
    bool readRegister(int slaveId, int address, uint16_t* value, std::string* error = nullptr);

    // 读取旋转板“一圈脉冲数”，读不到时返回 0。
    int pulsesPerRev(std::string* error = nullptr);

    int gripSlaveId() const { return config_.gripSlaveId; }
    int rotateSlaveId() const { return config_.rotateSlaveId; }
    const Config& config() const { return config_; }

private:
    bool readRegisters(int slaveId, int address, int count, uint16_t* values,
                       std::string* error);
    bool writeRegister(int slaveId, int address, uint16_t value, std::string* error);
    bool writeRegisters(int slaveId, int address, const uint16_t* values, int count,
                        std::string* error);
    bool writeCommand(int slaveId, uint16_t command, std::string* error);
    bool rotateToPulses(int32_t pulses, std::string* error);
    bool readPulsesPerRev(int* pulses, std::string* error);
    bool beginTransaction(int slaveId, std::string* error);

    static void setError(std::string* error, const std::string& message);

    Config config_;
    modbus_t* ctx_ = nullptr;
};
