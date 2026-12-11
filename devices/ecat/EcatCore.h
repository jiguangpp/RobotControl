#pragma once

// ============================================================================
//  EcatCore —— STF05-4XU-ECX 双轴 PP 点位控制核心
//
//  同一个从站（4 轴驱动器），轴 1 对象基址 0x000，轴 2 基址 0x800。
//  纯 C++17，不依赖 Qt，也不在头文件里暴露 SOEM。
//  它只做两件事：
//    1) tick()  —— 每 2~5ms 调一次，推进一次收发与两轴状态机（非阻塞）
//    2) request*() —— 设置意图，下次 tick 生效（非阻塞）
//
//  想阻塞等待的场景（命令行），用 enable()/moveAndWait() 这层包装。
// ============================================================================

#include <chrono>
#include <cstdint>
#include <string>

namespace stf05 {

struct PdoEntry {
    std::uint16_t index = 0;
    std::uint8_t sub = 0;
    std::uint8_t bits = 0;
    std::int16_t offset = 0;
};

struct PdoMapData {
    PdoEntry ent[64]{};
    int count = 0;
    int bytes = 0;
    bool valid = false;
};

struct Feedback {
    std::uint16_t statusWord = 0;
    std::int32_t position = 0;   // 脉冲（0x6064 未映射时由 SDO 慢速刷新）
    std::int32_t velocity = 0;
    std::uint16_t errorCode = 0;
    std::int16_t mode = 0;
    std::uint32_t digitalInputs = 0;
    int wkc = 0;
};

enum class MotionState {
    Idle,     // 没有运动
    Moving,   // 已下发，正在握手/运行
    Done,     // 到位
    Error,    // 故障或超时
};

class EcatCore {
public:
    static constexpr int kAxisCount = 2;

    struct AxisConfig {
        int base = 0;                    // 对象偏移：轴1=0x000，轴2=0x800
        int pulsesPerRev = 20000;        // 57AM24 + 100 细分
        double mmPerRev = 0.0;           // 0 = 未标定，mm 接口不可用
        std::uint32_t velocity = 60000;  // 脉冲/s
        std::uint32_t accel = 300000;    // 脉冲/s^2
        std::uint32_t decel = 300000;
    };

    struct Config {
        Config();

        std::string ifname;
        int slave = 1;
        AxisConfig axis[kAxisCount];
    };

    EcatCore();
    ~EcatCore();

    EcatCore(const EcatCore&) = delete;
    EcatCore& operator=(const EcatCore&) = delete;

    /* 打开网卡、扫从站、按需重映射 PDO、进 OP。阻塞，启动时调一次 */
    bool open(const Config& cfg);
    void close();

    bool opened() const { return opened_; }
    bool inOp() const { return op_; }
    bool axisPresent(int axis = 0) const;

    /* 主循环：收发一次 + 依次推进两轴。非阻塞 */
    void tick();

    /* ---- 非阻塞意图接口（Qt 用），axis 从 0 开始 ---- */
    void requestEnable(int axis = 0);
    void requestDisable(int axis = 0);
    void requestFaultReset(int axis = 0);

    /* velocity > 0 时本次运动临时使用该轮廓速度（脉冲/s），0 表示用配置值 */
    bool startMove(int axis, std::int32_t pulses, bool relative = false,
                   std::uint32_t velocity = 0);
    bool startMoveMm(int axis, double mm, bool relative = false);
    void requestStop(int axis = 0);
    void clearMotion(int axis = 0);

    MotionState motionState(int axis = 0) const;

    /* ---- 阻塞辅助（命令行用） ---- */
    bool enable(int axis = 0, int timeoutMs = 3000);
    bool disable(int axis = 0, int timeoutMs = 3000);
    bool faultReset(int axis = 0, int timeoutMs = 3000);
    bool moveAndWait(int axis, std::int32_t pulses, bool relative, int timeoutMs);
    bool moveAndWaitMm(int axis, double mm, bool relative, int timeoutMs);

    /* ---- 查询 ---- */
    std::int32_t positionPulses(int axis = 0) const;
    double positionMm(int axis = 0) const;
    std::int32_t mmToPulses(int axis, double mm) const;
    double pulsesToMm(int axis, std::int32_t pulses) const;

    const Feedback& feedback(int axis = 0) const;
    const Config& config() const { return cfg_; }

    /* ---- 诊断 ---- */
    bool sdoRead(std::uint16_t index, std::uint8_t sub, std::uint32_t& value);
    bool sdoWrite(std::uint16_t index, std::uint8_t sub, int size, std::uint32_t value);
    void printSummary() const;
    void printMap() const;

private:
    enum class Cmd { None, Enable, Disable, FaultReset };
    enum class Step { Idle, Flush, WaitAck, WaitDone };

    struct AxisRuntime {
        std::uint16_t cw = 0;
        Feedback fb;
        Cmd cmd = Cmd::None;
        bool cmdOk = false;
        int resetCycles = 0;

        Step step = Step::Idle;
        MotionState motion = MotionState::Idle;
        std::int32_t target = 0;
        bool relative = false;
        int flushTicks = 0;
        bool ackCleared = false;
        std::chrono::steady_clock::time_point tStep{};

        bool present = false;
    };

    AxisRuntime& rt(int axis);
    const AxisRuntime& rt(int axis) const;

    void serviceCia402(int axis);
    void serviceMotion(int axis);
    void refresh(int axis);
    void writeCw(int axis, std::uint16_t value);
    bool writeTarget(int axis, std::int32_t pulses);
    void applyParams(int axis, std::uint32_t velocityOverride = 0);
    void clearAlarm(int axis);
    bool requestState(std::uint16_t state, int timeoutMs);

    int buildMap(int dir, PdoMapData& map);
    bool ensureDualMapping();
    bool rewritePdo(int dir, const std::uint32_t* entries, int count);

    std::uint32_t rd(std::uint16_t index, std::uint8_t sub) const;
    bool wr(std::uint16_t index, std::uint8_t sub, std::uint32_t value);
    bool hasRx(std::uint16_t index) const;
    bool hasTx(std::uint16_t index) const;
    std::uint16_t obj(int axis, std::uint16_t index) const;

    Config cfg_;
    char iomap_[4096] = {0};
    PdoMapData rx_{};
    PdoMapData tx_{};
    std::uint8_t* out_ = nullptr;
    std::uint8_t* in_ = nullptr;

    AxisRuntime ax_[kAxisCount];
    bool opened_ = false;
    bool op_ = false;
    int posCounter_ = 0;
    int posAxis_ = 0;
};

}  // namespace stf05
