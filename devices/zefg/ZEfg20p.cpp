#include "ZEfg20p.h"

#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <thread>
#include <utility>

namespace {

constexpr double kMinPositionMm = 0.0;
constexpr double kMaxPositionMm = 20.0;
constexpr double kMinSpeedMmPerSec = 1.0;
constexpr double kMaxSpeedMmPerSec = 200.0;
constexpr double kMinCurrentA = 0.1;
constexpr double kMaxCurrentA = 0.5;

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
    std::snprintf(buffer, sizeof(buffer), "%.2f", value);
    return buffer;
}

// float 在 Modbus 里占两个寄存器，字节序为大端（ABCD）。
void floatToRegisters(float value, uint16_t* registers)
{
    uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    registers[0] = static_cast<uint16_t>(bits >> 16);
    registers[1] = static_cast<uint16_t>(bits & 0xFFFF);
}

float registersToFloat(uint16_t high, uint16_t low)
{
    const uint32_t bits = (static_cast<uint32_t>(high) << 16) | low;
    float value = 0.0f;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

bool checkRange(double value, double minValue, double maxValue, const char* name,
                std::string* error)
{
    if (!std::isfinite(value) || value < minValue || value > maxValue) {
        if (error != nullptr) {
            *error = std::string(name) + " 超出范围 [" + formatDouble(minValue) + ", " +
                     formatDouble(maxValue) + "]: " + formatDouble(value);
        }
        return false;
    }
    return true;
}

}  // namespace

ZEfg20p::ZEfg20p() : ZEfg20p(Config{})
{
}

ZEfg20p::ZEfg20p(Config config) : config_(std::move(config))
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
    if (config_.openPositionMm <= kMinPositionMm ||
        config_.openPositionMm > kMaxPositionMm) {
        config_.openPositionMm = kMaxPositionMm;
    }
}

ZEfg20p::~ZEfg20p()
{
    closePort();
}

bool ZEfg20p::openPort(std::string* error)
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

void ZEfg20p::closePort()
{
    if (ctx_ != nullptr) {
        modbus_close(ctx_);
        modbus_free(ctx_);
        ctx_ = nullptr;
    }
}

// ---------------------------------------------------------------------------
//  状态
// ---------------------------------------------------------------------------
bool ZEfg20p::readStatus(ZEfg20pStatus* status, std::string* error)
{
    if (status == nullptr) {
        setError(error, "status 不能为空");
        return false;
    }

    // 0x0040 初始化状态、0x0041 夹持状态、0x0042~0x0043 位置反馈（float）。
    uint16_t registers[4] = {};
    if (!readRegisters(RegInitState, 4, registers, error)) {
        *status = ZEfg20pStatus{};
        return false;
    }

    ZEfg20pStatus result;
    result.initState = registers[0];
    result.gripState = registers[1];
    result.positionMm = registersToFloat(registers[2], registers[3]);

    // 错误码是保留寄存器，读失败不影响状态可用性。
    uint16_t errorRegisters[2] = {};
    if (readRegisters(RegErrorCode, 2, errorRegisters, nullptr)) {
        result.errorCode = static_cast<int32_t>(
            (static_cast<uint32_t>(errorRegisters[0]) << 16) | errorRegisters[1]);
    }

    result.valid = true;
    *status = result;
    return true;
}

// ---------------------------------------------------------------------------
//  控制
// ---------------------------------------------------------------------------
bool ZEfg20p::initialize(std::string* error)
{
    uint16_t value = 1;
    return writeRegisters(RegInitialize, &value, 1, error);
}

bool ZEfg20p::setMotorEnabled(bool enable, std::string* error)
{
    uint16_t value = enable ? 1 : 0;
    return writeRegisters(RegMotorEnable, &value, 1, error);
}

bool ZEfg20p::setSpeed(double mmPerSec, std::string* error)
{
    if (!checkRange(mmPerSec, kMinSpeedMmPerSec, kMaxSpeedMmPerSec, "夹持速度", error)) {
        return false;
    }
    return writeFloat(RegSpeed, mmPerSec, error);
}

bool ZEfg20p::setCurrent(double ampere, std::string* error)
{
    if (!checkRange(ampere, kMinCurrentA, kMaxCurrentA, "夹持电流", error)) {
        return false;
    }
    return writeFloat(RegCurrent, ampere, error);
}

bool ZEfg20p::setPosition(double mm, std::string* error)
{
    if (!checkRange(mm, kMinPositionMm, kMaxPositionMm, "夹持位置", error)) {
        return false;
    }
    return writeFloat(RegPosition, mm, error);
}

bool ZEfg20p::grasp(double positionMm, std::string* error)
{
    return setPosition(positionMm, error);
}

bool ZEfg20p::release(std::string* error)
{
    return setPosition(config_.openPositionMm, error);
}

// ---------------------------------------------------------------------------
//  底层读写
// ---------------------------------------------------------------------------
bool ZEfg20p::beginTransaction(std::string* error)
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

bool ZEfg20p::readRegisters(int address, int count, uint16_t* values, std::string* error)
{
    std::string lastError;
    const int attempts = config_.retries + 1;

    for (int attempt = 0; attempt < attempts; ++attempt) {
        if (!beginTransaction(&lastError)) {
            setError(error, lastError);
            return false;
        }

        // Z-EFG-20P 的反馈区是保持寄存器，用功能码 0x03。
        if (modbus_read_registers(ctx_, address, count, values) == count) {
            return true;
        }

        lastError = "读保持寄存器失败(地址 " + std::to_string(address) + ", 数量 " +
                    std::to_string(count) + "): " + modbusErrorText();
        if (attempt + 1 < attempts) {
            sleepMs(50);
        }
    }

    setError(error, lastError);
    return false;
}

bool ZEfg20p::writeRegisters(int address, const uint16_t* values, int count,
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

bool ZEfg20p::writeFloat(int address, double value, std::string* error)
{
    uint16_t registers[2] = {};
    floatToRegisters(static_cast<float>(value), registers);
    return writeRegisters(address, registers, 2, error);
}

std::string ZEfg20p::gripStateText(uint16_t state)
{
    switch (state) {
    case StateInPlace: return "到位";
    case StateMoving: return "运动中";
    case StateGrasped: return "夹持";
    case StateDropped: return "掉落";
    default: return "未知状态";
    }
}

void ZEfg20p::setError(std::string* error, const std::string& message)
{
    if (error != nullptr) {
        *error = message;
    }
}
