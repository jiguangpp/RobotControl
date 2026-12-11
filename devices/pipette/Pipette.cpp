#include "Pipette.h"

#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <thread>
#include <utility>

namespace {

constexpr double kVolumeScale = 10.0;     // 0.1 uL
constexpr double kSpeedScale = 10.0;      // 0.1 uL/s
constexpr double kZPositionScale = 10.0;  // 0.1 mm
constexpr double kZSpeedScale = 10.0;     // 0.1 mm/s

constexpr double kMaxVolumeUl = 1000.0;
constexpr double kMaxSpeedUlPerSec = 1000.0;
constexpr double kMaxZPositionMm = 180.0;
constexpr double kMaxZSpeedMmPerSec = 400.0;

std::string modbusErrorText()
{
    return modbus_strerror(errno);
}

void sleepMs(int milliseconds)
{
    std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds));
}

std::string formatDouble(double value)
{
    char buffer[32] = {};
    std::snprintf(buffer, sizeof(buffer), "%.1f", value);
    return buffer;
}

// 把工程单位（uL、mm、mm/s 等）换算成寄存器原始值，同时做范围检查。
bool toRaw(double value, double scale, double minValue, double maxValue, const char* name,
           int* raw, std::string* error)
{
    if (!std::isfinite(value) || value < minValue || value > maxValue) {
        if (error != nullptr) {
            *error = std::string(name) + " 超出范围 [" + formatDouble(minValue) + ", " +
                     formatDouble(maxValue) + "]: " + formatDouble(value);
        }
        return false;
    }
    *raw = static_cast<int>(std::llround(value * scale));
    return true;
}

int16_t toInt16(uint16_t raw)
{
    return static_cast<int16_t>(raw);
}

}  // namespace

Pipette::Pipette() : Pipette(Config{})
{
}

Pipette::Pipette(Config config) : config_(std::move(config))
{
    if (config_.baudRate <= 0) {
        config_.baudRate = 115200;
    }
    if (config_.slaveId < 1 || config_.slaveId > 247) {
        config_.slaveId = 1;
    }
    if (config_.timeoutMs <= 0) {
        config_.timeoutMs = 500;
    }
    if (config_.interFrameDelayMs < 0) {
        config_.interFrameDelayMs = 0;
    }
    if (config_.retries < 0) {
        config_.retries = 0;
    }
}

Pipette::~Pipette()
{
    closePort();
}

bool Pipette::openPort(std::string* error)
{
    closePort();

    ctx_ = modbus_new_rtu(config_.port.c_str(), config_.baudRate, 'N', 8, 1);
    if (ctx_ == nullptr) {
        setError(error, "创建 Modbus 上下文失败: " + modbusErrorText());
        return false;
    }

    if (modbus_set_response_timeout(ctx_, 0,
                                    static_cast<uint32_t>(config_.timeoutMs) * 1000) == -1) {
        setError(error, "设置响应超时失败: " + modbusErrorText());
        modbus_free(ctx_);
        ctx_ = nullptr;
        return false;
    }

    // 不自动重连，出错时把原因直接反馈给调用者。
    modbus_set_error_recovery(ctx_, MODBUS_ERROR_RECOVERY_NONE);

    if (modbus_connect(ctx_) == -1) {
        setError(error, "打开串口 " + config_.port + " 失败: " + modbusErrorText());
        modbus_free(ctx_);
        ctx_ = nullptr;
        return false;
    }

    return true;
}

void Pipette::closePort()
{
    if (ctx_ != nullptr) {
        modbus_close(ctx_);
        modbus_free(ctx_);
        ctx_ = nullptr;
    }
}

// ---------------------------------------------------------------------------
//  信息与状态
// ---------------------------------------------------------------------------
bool Pipette::readDeviceInfo(DeviceInfo* info, std::string* error)
{
    if (info == nullptr) {
        setError(error, "info 不能为空");
        return false;
    }

    // 0x0000 设备类型、0x0001 版本。部分固件不实现 SN 区（0x0002~0x0006），
    // 一次读 7 个寄存器会返回“非法数据地址”，所以这里只读前两个。
    uint16_t regs[2] = {};
    if (!readRegisters(RegDeviceType, 2, regs, error)) {
        *info = DeviceInfo{};
        return false;
    }

    DeviceInfo result;
    result.valid = true;
    result.deviceType = regs[0];
    result.version = regs[1];
    *info = result;
    return true;
}

bool Pipette::readStatus(PipetteStatus* status, std::string* error)
{
    if (status == nullptr) {
        setError(error, "status 不能为空");
        return false;
    }

    // 0x0010~0x001F 共 16 个输入寄存器，一次读完。
    uint16_t regs[16] = {};
    if (!readRegisters(RegRunState, 16, regs, error)) {
        *status = PipetteStatus{};
        return false;
    }

    PipetteStatus result;
    result.valid = true;
    result.runState = regs[0];
    result.errorCode = regs[1];
    result.aspirateAnomaly = regs[2];
    result.levelDetectState = regs[3];
    result.tipPresent = regs[4];
    result.maxVolumeUl = regs[5] / kVolumeScale;
    result.remainingVolumeUl = regs[6] / kVolumeScale;
    result.pressurePa = toInt16(regs[7]);
    result.pressurePeakToPeakPa = regs[8];
    result.pressureVolumeUl = regs[9] / kVolumeScale;
    result.motorAngleRad = toInt16(regs[10]);
    result.motorSpeedRpm = toInt16(regs[11]);
    result.zPositionMm = toInt16(regs[12]) / kZPositionScale;
    result.zSpeedMmPerSec = toInt16(regs[13]) / kZSpeedScale;
    result.capacitancePf = toInt16(regs[14]);
    result.chamberTempC = toInt16(regs[15]) / 10.0;

    *status = result;
    return true;
}

bool Pipette::readInputRegisters(int address, int count, uint16_t* values, std::string* error)
{
    if (values == nullptr || count <= 0) {
        setError(error, "寄存器参数无效");
        return false;
    }
    return readRegisters(address, count, values, error);
}

bool Pipette::readHoldingRegisters(int address, int count, uint16_t* values, std::string* error)
{
    if (values == nullptr || count <= 0) {
        setError(error, "寄存器参数无效");
        return false;
    }
    if (!beginTransaction(error)) {
        return false;
    }
    if (modbus_read_registers(ctx_, address, count, values) != count) {
        setError(error, "读保持寄存器失败(地址 " + std::to_string(address) + ", 数量 " +
                            std::to_string(count) + "): " + modbusErrorText());
        return false;
    }
    return true;
}

bool Pipette::readHoldingRegister(int address, uint16_t* value, std::string* error)
{
    if (value == nullptr) {
        setError(error, "value 不能为空");
        return false;
    }
    return readHoldingRegisters(address, 1, value, error);
}

// ---------------------------------------------------------------------------
//  移液动作
// ---------------------------------------------------------------------------
bool Pipette::home(std::string* error)
{
    return writeCommand(CmdHome, error);
}

bool Pipette::stop(std::string* error)
{
    return writeCommand(CmdAbort, error);
}

bool Pipette::aspirate(double volumeUl, double speedUlPerSec, double preVolumeUl,
                       std::string* error)
{
    int preRaw = 0;
    int volumeRaw = 0;
    int speedRaw = 0;
    if (!toRaw(preVolumeUl, kVolumeScale, 0.0, kMaxVolumeUl, "预吸量", &preRaw, error) ||
        !toRaw(volumeUl, kVolumeScale, 0.1, kMaxVolumeUl, "吸液量", &volumeRaw, error) ||
        !toRaw(speedUlPerSec, kSpeedScale, 1.0, kMaxSpeedUlPerSec, "吸液速度", &speedRaw,
               error)) {
        return false;
    }

    const uint16_t values[3] = {
        static_cast<uint16_t>(preRaw),
        static_cast<uint16_t>(volumeRaw),
        static_cast<uint16_t>(speedRaw),
    };
    if (!writeRegisters(RegPreAspirateVolume, values, 3, error)) {
        return false;
    }

    sleepMs(10);
    return writeCommand(CmdAspirate, error);
}

bool Pipette::dispense(double volumeUl, double speedUlPerSec, double returnVolumeUl,
                       double returnSpeedUlPerSec, std::string* error)
{
    int volumeRaw = 0;
    int speedRaw = 0;
    int returnRaw = 0;
    int returnSpeedRaw = 0;
    if (!toRaw(volumeUl, kVolumeScale, 0.1, kMaxVolumeUl, "吐液量", &volumeRaw, error) ||
        !toRaw(speedUlPerSec, kSpeedScale, 1.0, kMaxSpeedUlPerSec, "吐液速度", &speedRaw,
               error) ||
        !toRaw(returnVolumeUl, kVolumeScale, 0.0, kMaxVolumeUl, "回吸量", &returnRaw, error) ||
        !toRaw(returnSpeedUlPerSec, kSpeedScale, 0.0, kMaxSpeedUlPerSec, "回吸速度",
               &returnSpeedRaw, error)) {
        return false;
    }
    if (returnRaw > 0 && returnSpeedRaw <= 0) {
        setError(error, "设置了回吸量时，回吸速度必须大于 0");
        return false;
    }

    const uint16_t values[4] = {
        static_cast<uint16_t>(volumeRaw),
        static_cast<uint16_t>(speedRaw),
        static_cast<uint16_t>(returnRaw),
        static_cast<uint16_t>(returnSpeedRaw),
    };
    if (!writeRegisters(RegDispenseVolume, values, 4, error)) {
        return false;
    }

    sleepMs(10);
    return writeCommand(CmdDispense, error);
}

bool Pipette::ejectTip(std::string* error)
{
    // 只发命令，不写 0x030A/0x030B：实测先写参数再发命令会让固件卡在状态 3 不返回。
    // 速度/距离使用设备内已保存的参数（出厂 20 mm/s、5 mm）。
    return writeCommand(CmdEjectTip, error);
}

// ---------------------------------------------------------------------------
//  Z 轴单独运动
// ---------------------------------------------------------------------------
bool Pipette::moveZAbsolute(double positionMm, double speedMmPerSec, std::string* error)
{
    int positionRaw = 0;
    int speedRaw = 0;
    if (!toRaw(positionMm, kZPositionScale, 0.0, kMaxZPositionMm, "Z 轴目标位置", &positionRaw,
               error) ||
        !toRaw(speedMmPerSec, kZSpeedScale, 1.0, kMaxZSpeedMmPerSec, "Z 轴速度", &speedRaw,
               error)) {
        return false;
    }

    // V3.1.6 固件实测（FinalTools 抓包）：
    //   0x0316 = 速度，0x0317 = 0，0x0318 = 绝对目标，最后写 0x0313 = 0x8001 触发；
    //   联动模式用 1（枪转发）。手册 V1 写的 0x0314/0x0315 目标寄存器在该固件上无效。
    if (!setZLinkMode(ZLinkGun, error)) {
        return false;
    }
    const uint16_t params[3] = {
        static_cast<uint16_t>(speedRaw),
        0,
        static_cast<uint16_t>(positionRaw),
    };
    if (!writeHoldingRegisters(RegZSpeed, params, 3, error)) {
        return false;
    }

    sleepMs(10);
    return writeHoldingRegister(RegZControlMode, ZCmdMove, error);
}

bool Pipette::moveZRelative(double deltaMm, double speedMmPerSec, std::string* error)
{
    // 该固件的相对移动触发方式未确认，读回当前位置后按绝对位置移动，效果一致。
    uint16_t rawPosition = 0;
    if (!readRegisters(RegZPosition, 1, &rawPosition, error)) {
        return false;
    }

    const double targetMm = toInt16(rawPosition) / kZPositionScale + deltaMm;
    return moveZAbsolute(targetMm, speedMmPerSec, error);
}

bool Pipette::resetZ(std::string* error)
{
    if (!setZLinkMode(ZLinkGun, error)) {
        return false;
    }
    return writeHoldingRegister(RegZControlMode, ZCmdReset, error);
}

bool Pipette::setZLinkMode(uint16_t mode, std::string* error)
{
    if (mode > ZLinkExternal) {
        setError(error, "Z 轴联动模式无效: " + std::to_string(mode));
        return false;
    }
    return writeHoldingRegister(RegZLinkMode, mode, error);
}

// ---------------------------------------------------------------------------
//  寄存器读写
// ---------------------------------------------------------------------------
bool Pipette::writeHoldingRegister(int address, uint16_t value, std::string* error)
{
    const uint16_t values[1] = {value};
    return writeRegisters(address, values, 1, error);
}

bool Pipette::writeHoldingRegisters(int address, const uint16_t* values, int count,
                                    std::string* error)
{
    if (values == nullptr || count <= 0) {
        setError(error, "寄存器参数无效");
        return false;
    }
    return writeRegisters(address, values, count, error);
}

bool Pipette::beginTransaction(std::string* error)
{
    if (ctx_ == nullptr) {
        setError(error, "串口未打开");
        return false;
    }

    // USB-RS485 转换器收发切换需要一点间隔，同时清掉上一帧残留。
    if (config_.interFrameDelayMs > 0) {
        sleepMs(config_.interFrameDelayMs);
    }
    modbus_flush(ctx_);

    if (modbus_set_slave(ctx_, config_.slaveId) == -1) {
        setError(error, "设置从站地址失败(ID " + std::to_string(config_.slaveId) +
                            "): " + modbusErrorText());
        return false;
    }
    return true;
}

bool Pipette::readRegisters(int address, int count, uint16_t* values, std::string* error)
{
    std::string lastError;
    const int attempts = config_.retries + 1;

    for (int attempt = 0; attempt < attempts; ++attempt) {
        if (!beginTransaction(&lastError)) {
            setError(error, lastError);
            return false;
        }

        // 手册：输入寄存器用功能码 0x04。
        const int rc = modbus_read_input_registers(ctx_, address, count, values);
        if (rc == count) {
            return true;
        }

        lastError = "读输入寄存器失败(地址 " + std::to_string(address) + ", 数量 " +
                    std::to_string(count) + "): " + modbusErrorText();
        if (attempt + 1 < attempts) {
            sleepMs(50);
        }
    }

    setError(error, lastError);
    return false;
}

bool Pipette::writeRegisters(int address, const uint16_t* values, int count,
                             std::string* error)
{
    std::string lastError;
    const int attempts = config_.retries + 1;

    for (int attempt = 0; attempt < attempts; ++attempt) {
        if (!beginTransaction(&lastError)) {
            setError(error, lastError);
            return false;
        }

        if (modbus_write_registers(ctx_, address, count, values) != -1) {
            return true;
        }

        lastError = "写保持寄存器失败(地址 " + std::to_string(address) + ", 数量 " +
                    std::to_string(count) + "): " + modbusErrorText();
        if (attempt + 1 < attempts) {
            sleepMs(50);
        }
    }

    setError(error, lastError);
    return false;
}

bool Pipette::writeCommand(uint16_t command, std::string* error)
{
    return writeHoldingRegister(RegCommand, command, error);
}

std::string Pipette::runStateText(uint16_t state)
{
    switch (state) {
    case 0: return "空闲";
    case 1: return "吸液中";
    case 2: return "吐液中";
    case 3: return "退Tip头中";
    case 4: return "探液中";
    case 5: return "保持中";
    case 6: return "复位中";
    case 7: return "已停止";
    case 88: return "未复位";
    case 99: return "错误";
    default: return "未知状态";
    }
}

void Pipette::setError(std::string* error, const std::string& message)
{
    if (error != nullptr) {
        *error = message;
    }
}
