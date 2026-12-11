#include "RotaryGripper.h"

#include <cerrno>
#include <chrono>
#include <climits>
#include <cmath>
#include <thread>
#include <utility>

namespace {

constexpr int kDefaultPulsesPerRev = 8000;  // 手册示例：一圈 8000 脉冲

std::string modbusErrorText()
{
    return modbus_strerror(errno);
}

int32_t joinPosition(uint16_t high, uint16_t low)
{
    return static_cast<int32_t>((static_cast<uint32_t>(high) << 16) | low);
}

std::string slaveText(int slaveId)
{
    return "ID " + std::to_string(slaveId);
}

void sleepMs(int milliseconds)
{
    std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds));
}

}  // namespace

RotaryGripper::RotaryGripper() : RotaryGripper(Config{})
{
}

RotaryGripper::RotaryGripper(Config config) : config_(std::move(config))
{
    if (config_.baudRate <= 0) {
        config_.baudRate = 115200;
    }
    if (config_.timeoutMs <= 0) {
        config_.timeoutMs = 300;
    }
    if (config_.interFrameDelayMs < 0) {
        config_.interFrameDelayMs = 0;
    }
    if (config_.retries < 0) {
        config_.retries = 0;
    }
}

RotaryGripper::~RotaryGripper()
{
    closePort();
}

bool RotaryGripper::openPort(std::string* error)
{
    closePort();

    ctx_ = modbus_new_rtu(config_.port.c_str(), config_.baudRate, 'N', 8, 1);
    if (ctx_ == nullptr) {
        setError(error, "创建 Modbus 上下文失败: " + modbusErrorText());
        return false;
    }

    if (modbus_set_response_timeout(ctx_, 0, static_cast<uint32_t>(config_.timeoutMs) * 1000) ==
        -1) {
        setError(error, "设置响应超时失败: " + modbusErrorText());
        modbus_free(ctx_);
        ctx_ = nullptr;
        return false;
    }

    // 不让 libmodbus 自动重连，出错时尽快把原因反馈给调用者。
    modbus_set_error_recovery(ctx_, MODBUS_ERROR_RECOVERY_NONE);

    if (modbus_connect(ctx_) == -1) {
        setError(error, "打开串口 " + config_.port + " 失败: " + modbusErrorText());
        modbus_free(ctx_);
        ctx_ = nullptr;
        return false;
    }

    return true;
}

void RotaryGripper::closePort()
{
    if (ctx_ != nullptr) {
        modbus_close(ctx_);
        modbus_free(ctx_);
        ctx_ = nullptr;
    }
}

bool RotaryGripper::grip(std::string* error)
{
    return writeCommand(config_.gripSlaveId, CmdGrip, error);
}

bool RotaryGripper::release(std::string* error)
{
    return writeCommand(config_.gripSlaveId, CmdOpen, error);
}

bool RotaryGripper::setGripSpeed(int mmPerSecond, std::string* error)
{
    if (mmPerSecond <= 0 || mmPerSecond > 65535) {
        setError(error, "夹持速度必须在 1~65535 毫米/秒 之间");
        return false;
    }
    return writeRegister(config_.gripSlaveId, RegGripSpeed,
                         static_cast<uint16_t>(mmPerSecond), error);
}

bool RotaryGripper::setGripTorque(int dynamicPercent, int staticPercent, std::string* error)
{
    if (dynamicPercent < 1 || dynamicPercent > 100 || staticPercent < 1 ||
        staticPercent > 100) {
        setError(error, "扭力必须在 1~100 之间");
        return false;
    }
    if (!writeRegister(config_.gripSlaveId, RegDynamicTorque,
                       static_cast<uint16_t>(dynamicPercent), error)) {
        return false;
    }
    return writeRegister(config_.gripSlaveId, RegStaticTorque,
                         static_cast<uint16_t>(staticPercent), error);
}

bool RotaryGripper::rotateTo(double degrees, std::string* error)
{
    int pulsesPerRev = 0;
    if (!readPulsesPerRev(&pulsesPerRev, error)) {
        return false;
    }

    const double pulses = degrees * static_cast<double>(pulsesPerRev) / 360.0;
    if (pulses > static_cast<double>(INT32_MAX) || pulses < static_cast<double>(INT32_MIN)) {
        setError(error, "旋转角度超出目标位置范围");
        return false;
    }

    return rotateToPulses(static_cast<int32_t>(std::llround(pulses)), error);
}

bool RotaryGripper::rotateBy(double degrees, std::string* error)
{
    Status status;
    if (!readStatus(config_.rotateSlaveId, &status, error)) {
        return false;
    }

    int pulsesPerRev = 0;
    if (!readPulsesPerRev(&pulsesPerRev, error)) {
        return false;
    }

    const int64_t delta = std::llround(degrees * static_cast<double>(pulsesPerRev) / 360.0);
    const int64_t target = static_cast<int64_t>(status.actualPosition) + delta;
    if (target > INT32_MAX || target < INT32_MIN) {
        setError(error, "相对旋转后的目标位置超出范围");
        return false;
    }

    return rotateToPulses(static_cast<int32_t>(target), error);
}

bool RotaryGripper::setRotationSpeed(int revolutionsPerSecond, std::string* error)
{
    if (revolutionsPerSecond < 1 || revolutionsPerSecond > 100) {
        setError(error, "旋转速度必须在 1~100 圈/秒 之间");
        return false;
    }
    return writeRegister(config_.rotateSlaveId, RegRotationSpeed,
                         static_cast<uint16_t>(revolutionsPerSecond), error);
}

bool RotaryGripper::stop(std::string* error)
{
    std::string message;
    bool ok = true;

    std::string currentError;
    if (!writeCommand(config_.gripSlaveId, CmdStop, &currentError)) {
        ok = false;
        message = currentError;
    }
    currentError.clear();
    if (!writeCommand(config_.rotateSlaveId, CmdStop, &currentError)) {
        ok = false;
        if (message.empty()) {
            message = currentError;
        }
    }

    if (!ok) {
        setError(error, message);
    }
    return ok;
}

bool RotaryGripper::clearFault(std::string* error)
{
    std::string message;
    bool ok = true;

    std::string currentError;
    if (!writeCommand(config_.gripSlaveId, CmdClearFault, &currentError)) {
        ok = false;
        message = currentError;
    }
    currentError.clear();
    if (!writeCommand(config_.rotateSlaveId, CmdClearFault, &currentError)) {
        ok = false;
        if (message.empty()) {
            message = currentError;
        }
    }

    if (!ok) {
        setError(error, message);
    }
    return ok;
}

bool RotaryGripper::readStatus(int slaveId, Status* status, std::string* error)
{
    if (status == nullptr) {
        setError(error, "status 不能为空");
        return false;
    }

    // 一次读 0~12 号寄存器，状态和板类型都能拿到。
    uint16_t regs[13] = {};
    if (!readRegisters(slaveId, RegCommand, 13, regs, error)) {
        *status = Status{};
        return false;
    }

    Status result;
    result.valid = true;
    result.slaveId = slaveId;
    result.gripperState = regs[RegCommand];
    result.axisRunning = regs[RegAxisRunning];
    result.errorCode = regs[RegErrorCode];
    result.targetPosition = joinPosition(regs[RegTargetHigh], regs[RegTargetLow]);
    result.actualPosition = joinPosition(regs[RegActualHigh], regs[RegActualLow]);
    result.motorEnabled = regs[RegMotorState];
    result.boardType = regs[RegBoardType];

    *status = result;
    return true;
}

bool RotaryGripper::readRegister(int slaveId, int address, uint16_t* value, std::string* error)
{
    if (value == nullptr) {
        setError(error, "value 不能为空");
        return false;
    }
    return readRegisters(slaveId, address, 1, value, error);
}

int RotaryGripper::pulsesPerRev(std::string* error)
{
    int pulses = 0;
    if (!readPulsesPerRev(&pulses, error)) {
        return 0;
    }
    return pulses;
}

bool RotaryGripper::beginTransaction(int slaveId, std::string* error)
{
    if (ctx_ == nullptr) {
        setError(error, "串口未打开");
        return false;
    }

    // 部分 USB-RS485 转换器连续收发时切换较慢，先留一点帧间隔。
    if (config_.interFrameDelayMs > 0) {
        sleepMs(config_.interFrameDelayMs);
    }
    // 丢掉上一帧可能残留的数据，避免干扰本次应答。
    modbus_flush(ctx_);

    if (modbus_set_slave(ctx_, slaveId) == -1) {
        setError(error, "设置从站地址失败(" + slaveText(slaveId) + "): " + modbusErrorText());
        return false;
    }
    return true;
}

bool RotaryGripper::readRegisters(int slaveId, int address, int count, uint16_t* values,
                                  std::string* error)
{
    std::string lastError;
    const int attempts = config_.retries + 1;

    for (int attempt = 0; attempt < attempts; ++attempt) {
        if (!beginTransaction(slaveId, &lastError)) {
            setError(error, lastError);
            return false;
        }

        // 手册规定读寄存器使用功能码 0x04（输入寄存器）。
        const int rc = modbus_read_input_registers(ctx_, address, count, values);
        if (rc == count) {
            return true;
        }

        lastError = "读取寄存器失败(" + slaveText(slaveId) + ", 地址 " +
                    std::to_string(address) + ", 数量 " + std::to_string(count) +
                    "): " + modbusErrorText();
        if (attempt + 1 < attempts) {
            sleepMs(50);
        }
    }

    setError(error, lastError);
    return false;
}

bool RotaryGripper::writeRegister(int slaveId, int address, uint16_t value, std::string* error)
{
    std::string lastError;
    const int attempts = config_.retries + 1;

    for (int attempt = 0; attempt < attempts; ++attempt) {
        if (!beginTransaction(slaveId, &lastError)) {
            setError(error, lastError);
            return false;
        }

        if (modbus_write_register(ctx_, address, value) != -1) {
            return true;
        }

        lastError = "写寄存器失败(" + slaveText(slaveId) + ", 地址 " +
                    std::to_string(address) + "): " + modbusErrorText();
        if (attempt + 1 < attempts) {
            sleepMs(50);
        }
    }

    setError(error, lastError);
    return false;
}

bool RotaryGripper::writeRegisters(int slaveId, int address, const uint16_t* values, int count,
                                   std::string* error)
{
    std::string lastError;
    const int attempts = config_.retries + 1;

    for (int attempt = 0; attempt < attempts; ++attempt) {
        if (!beginTransaction(slaveId, &lastError)) {
            setError(error, lastError);
            return false;
        }

        if (modbus_write_registers(ctx_, address, count, values) != -1) {
            return true;
        }

        lastError = "写多个寄存器失败(" + slaveText(slaveId) + ", 地址 " +
                    std::to_string(address) + "): " + modbusErrorText();
        if (attempt + 1 < attempts) {
            sleepMs(50);
        }
    }

    setError(error, lastError);
    return false;
}

bool RotaryGripper::writeCommand(int slaveId, uint16_t command, std::string* error)
{
    return writeRegister(slaveId, RegCommand, command, error);
}

bool RotaryGripper::rotateToPulses(int32_t pulses, std::string* error)
{
    // 目标位置是 32 位，高 16 位在 ADR=3，低 16 位在 ADR=4，用 0x10 一次写入。
    const uint16_t values[2] = {
        static_cast<uint16_t>((static_cast<uint32_t>(pulses) >> 16) & 0xFFFF),
        static_cast<uint16_t>(static_cast<uint32_t>(pulses) & 0xFFFF),
    };
    if (!writeRegisters(config_.rotateSlaveId, RegTargetHigh, values, 2, error)) {
        return false;
    }

    // 给控制器留一点处理时间，再触发“移动到目标位置”。
    std::this_thread::sleep_for(std::chrono::milliseconds(10));

    return writeCommand(config_.rotateSlaveId, CmdMove, error);
}

bool RotaryGripper::readPulsesPerRev(int* pulses, std::string* error)
{
    if (pulses == nullptr) {
        setError(error, "pulses 不能为空");
        return false;
    }

    uint16_t value = 0;
    if (!readRegister(config_.rotateSlaveId, RegPulsesPerRev, &value, error)) {
        return false;
    }

    *pulses = value > 0 ? static_cast<int>(value) : kDefaultPulsesPerRev;
    return true;
}

void RotaryGripper::setError(std::string* error, const std::string& message)
{
    if (error != nullptr) {
        *error = message;
    }
}
