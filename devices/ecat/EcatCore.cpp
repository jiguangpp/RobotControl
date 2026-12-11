#include "EcatCore.h"

#include <cstdio>
#include <cstring>
#include <thread>

extern "C" {
#include <soem/ethercat.h>
}

namespace stf05 {

namespace {

using Clock = std::chrono::steady_clock;

/* 控制字命令 */
constexpr std::uint16_t kCwDisable = 0x0000;
constexpr std::uint16_t kCwShutdown = 0x0006;
constexpr std::uint16_t kCwSwitchOn = 0x0007;
constexpr std::uint16_t kCwEnableOp = 0x000F;

/* 控制字位 */
constexpr std::uint16_t kCwbNewSetpoint = 0x0010;
constexpr std::uint16_t kCwbChangeImm = 0x0020;
constexpr std::uint16_t kCwbAbsRel = 0x0040;
constexpr std::uint16_t kCwbFaultReset = 0x0080;
constexpr std::uint16_t kCwbHalt = 0x0100;

/* 状态字位 */
constexpr std::uint16_t kSwbFault = 0x0008;
constexpr std::uint16_t kSwbTargetReached = 0x0400;
constexpr std::uint16_t kSwbSetpointAck = 0x1000;

/* 状态字掩码：CiA402 的 Ready/Switched on/Operation enabled 必须保留 bit5(0x20)，
   漏掉会让 0x0231(Ready to switch on) 被读成 0x0001，状态机卡死 */
constexpr std::uint16_t kStateMask = 0x006F;

/* 对象（均为轴 1 的 CiA402 索引，轴 2 由 obj() 统一加 0x800） */
constexpr std::uint16_t kObjErrorCode = 0x603F;
constexpr std::uint16_t kObjControlword = 0x6040;
constexpr std::uint16_t kObjStatusWord = 0x6041;
constexpr std::uint16_t kObjMode = 0x6060;
constexpr std::uint16_t kObjModeDisplay = 0x6061;
constexpr std::uint16_t kObjPosition = 0x6064;
constexpr std::uint16_t kObjVelocity = 0x606C;
constexpr std::uint16_t kObjTargetPos = 0x607A;
constexpr std::uint16_t kObjProfileVel = 0x6081;
constexpr std::uint16_t kObjProfileAcc = 0x6083;
constexpr std::uint16_t kObjProfileDec = 0x6084;
constexpr std::uint16_t kObjDigitalIn = 0x60FD;
constexpr std::uint16_t kObjClearAlarm = 0x2006;

/* 双轴 PDO 条目。轴 2 的厂商对象是否也是 0x2006+0x800 未知，
   清报警时先试 0x2806，失败再回退 0x2006。 */
constexpr std::uint32_t kRxEntries[] = {
    0x60400010u,  // 0x6040:00 Controlword     16 bit
    0x60600008u,  // 0x6060:00 Modes of op       8 bit
    0x607A0020u,  // 0x607A:00 Target position  32 bit
    0x68400010u,  // 0x6840:00 轴2 Controlword  16 bit
    0x68600008u,  // 0x6860:00 轴2 Modes of op   8 bit
    0x687A0020u,  // 0x687A:00 轴2 Target pos   32 bit
};

constexpr std::uint32_t kTxFull[] = {
    0x603F0010u,  // 0x603F:00 Error code      16 bit
    0x60410010u,  // 0x6041:00 Statusword      16 bit
    0x60610008u,  // 0x6061:00 Modes display    8 bit
    0x60640020u,  // 0x6064:00 Actual position 32 bit
    0x683F0010u,  // 0x683F:00 轴2 Error code  16 bit
    0x68410010u,  // 0x6841:00 轴2 Statusword  16 bit
    0x68610008u,  // 0x6861:00 轴2 Modes disp   8 bit
    0x68640020u,  // 0x6864:00 轴2 Actual pos  32 bit
};

/* 个别固件不允许映射 0x6064 时的退路：不映射实际位置，回退 SDO 慢刷 */
constexpr std::uint32_t kTxBasic[] = {
    0x603F0010u, 0x60410010u, 0x60610008u,
    0x683F0010u, 0x68410010u, 0x68610008u,
};

/* CiA402 状态（只用低 7 位判断） */
std::uint16_t stateBits(std::uint16_t sw)
{
    return static_cast<std::uint16_t>(sw & kStateMask);
}

long msSince(const Clock::time_point& t)
{
    return static_cast<long>(
        std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t).count());
}

void sleepMs(int ms)
{
    if (ms > 0) {
        std::this_thread::sleep_for(std::chrono::milliseconds(ms));
    }
}

bool mapHas(const PdoMapData& map, std::uint16_t index, std::uint8_t sub = 0)
{
    for (int i = 0; i < map.count; ++i) {
        if (map.ent[i].index == index && map.ent[i].sub == sub) {
            return true;
        }
    }
    return false;
}

}  // namespace

// ---------------------------------------------------------------------------
EcatCore::Config::Config()
{
    axis[1].base = 0x800;
}

EcatCore::EcatCore() = default;

EcatCore::~EcatCore()
{
    close();
}

EcatCore::AxisRuntime& EcatCore::rt(int axis)
{
    if (axis < 0 || axis >= kAxisCount) {
        axis = 0;
    }
    return ax_[axis];
}

const EcatCore::AxisRuntime& EcatCore::rt(int axis) const
{
    if (axis < 0 || axis >= kAxisCount) {
        axis = 0;
    }
    return ax_[axis];
}

std::uint16_t EcatCore::obj(int axis, std::uint16_t index) const
{
    if (axis < 0 || axis >= kAxisCount) {
        axis = 0;
    }
    return static_cast<std::uint16_t>(index + cfg_.axis[axis].base);
}

bool EcatCore::axisPresent(int axis) const
{
    if (axis < 0 || axis >= kAxisCount) {
        return false;
    }
    return ax_[axis].present;
}

// ---------------------------------------------------------------------------
// PDO 映射解析
// ---------------------------------------------------------------------------
bool EcatCore::sdoRead(std::uint16_t index, std::uint8_t sub, std::uint32_t& value)
{
    std::uint8_t buf[8] = {0};
    int size = 8;
    if (ec_SDOread(static_cast<std::uint16_t>(cfg_.slave), index, sub, FALSE, &size, buf,
                   EC_TIMEOUTRXM) <= 0) {
        return false;
    }
    if (size <= 0 || size > 4) {
        return false;
    }
    std::uint32_t v = 0;
    for (int i = 0; i < size; ++i) {
        v |= static_cast<std::uint32_t>(buf[i]) << (8 * i);
    }
    value = v;
    return true;
}

bool EcatCore::sdoWrite(std::uint16_t index, std::uint8_t sub, int size,
                        std::uint32_t value)
{
    if (size < 1 || size > 4) {
        return false;
    }
    std::uint8_t buf[4] = {0, 0, 0, 0};
    for (int i = 0; i < size; ++i) {
        buf[i] = static_cast<std::uint8_t>((value >> (8 * i)) & 0xFFu);
    }
    return ec_SDOwrite(static_cast<std::uint16_t>(cfg_.slave), index, sub, FALSE, size, buf,
                       EC_TIMEOUTRXM) > 0;
}

int EcatCore::buildMap(int dir, PdoMapData& map)
{
    const std::uint16_t assign = (dir == 0) ? 0x1C12 : 0x1C13;
    std::uint32_t pdoCount = 0;
    map.count = 0;
    map.bytes = 0;
    map.valid = false;

    if (!sdoRead(assign, 0, pdoCount) || pdoCount == 0 || pdoCount > 16) {
        return -1;
    }

    int bit = 0;
    for (std::uint32_t i = 1; i <= pdoCount; ++i) {
        std::uint32_t pdo = 0;
        if (!sdoRead(assign, static_cast<std::uint8_t>(i), pdo)) {
            return -1;
        }
        const std::uint16_t p = static_cast<std::uint16_t>(pdo & 0xFFFF);
        if (p == 0) {
            continue;
        }
        std::uint32_t cnt = 0;
        if (!sdoRead(p, 0, cnt) || cnt > 60) {
            return -1;
        }
        for (std::uint32_t j = 1; j <= cnt; ++j) {
            std::uint32_t e = 0;
            if (!sdoRead(p, static_cast<std::uint8_t>(j), e)) {
                return -1;
            }
            if (map.count >= 64) {
                return -1;
            }
            PdoEntry& entry = map.ent[map.count];
            // CoE 映射项格式：bit31..16 = 索引，bit15..8 = 子索引，bit7..0 = 位长
            entry.index = static_cast<std::uint16_t>((e >> 16) & 0xFFFF);
            entry.sub = static_cast<std::uint8_t>((e >> 8) & 0xFF);
            entry.bits = static_cast<std::uint8_t>(e & 0xFF);
            entry.offset = static_cast<std::int16_t>(bit / 8);
            bit += entry.bits;
            ++map.count;
        }
    }
    map.bytes = (bit + 7) / 8;
    map.valid = true;
    return 0;
}

bool EcatCore::rewritePdo(int dir, const std::uint32_t* entries, int count)
{
    const std::uint16_t assign = (dir == 0) ? 0x1C12 : 0x1C13;
    const std::uint16_t pdo = (dir == 0) ? 0x1600 : 0x1A00;

    /* 顺序固定：先清分配与条目数，再写条目，最后写回条目数与分配，
       否则驱动器会 abort 0x06010001 */
    if (!sdoWrite(assign, 0, 1, 0)) {
        return false;
    }
    if (!sdoWrite(pdo, 0, 1, 0)) {
        return false;
    }
    for (int i = 0; i < count; ++i) {
        if (!sdoWrite(pdo, static_cast<std::uint8_t>(i + 1), 4, entries[i])) {
            return false;
        }
    }
    if (!sdoWrite(pdo, 0, 1, static_cast<std::uint32_t>(count))) {
        return false;
    }
    if (!sdoWrite(assign, 1, 2, pdo)) {
        return false;
    }
    return sdoWrite(assign, 0, 1, 1);
}

bool EcatCore::ensureDualMapping()
{
    PdoMapData rx;
    PdoMapData tx;
    if (buildMap(0, rx) != 0 || buildMap(1, tx) != 0) {
        std::fprintf(stderr, "[E] 读取 PDO 映射失败\n");
        return false;
    }

    const bool rxHas2 = mapHas(rx, 0x6840) && mapHas(rx, 0x687A);
    const bool txHas2 = mapHas(tx, 0x683F) && mapHas(tx, 0x6841);
    if (rxHas2 && txHas2) {
        std::printf("[I] 轴2 对象已在 PDO 映射中，无需重映射\n");
        return true;
    }

    std::printf("[I] 轴2 对象不在 PDO 中（%s/%s），开始重映射...\n",
                rxHas2 ? "Rx 已有" : "Rx 缺失", txHas2 ? "Tx 已有" : "Tx 缺失");

    if (!rxHas2) {
        if (!rewritePdo(0, kRxEntries, static_cast<int>(sizeof(kRxEntries) /
                                                        sizeof(kRxEntries[0])))) {
            std::fprintf(stderr, "[E] RxPDO 重映射失败（0x1600）\n");
            return false;
        }
    }

    if (!txHas2) {
        const int fullCount = static_cast<int>(sizeof(kTxFull) / sizeof(kTxFull[0]));
        const int basicCount = static_cast<int>(sizeof(kTxBasic) / sizeof(kTxBasic[0]));
        if (!rewritePdo(1, kTxFull, fullCount)) {
            std::printf("[W] TxPDO 含 0x6064 映射失败，改用不含实际位置的版本\n");
            if (!rewritePdo(1, kTxBasic, basicCount)) {
                std::fprintf(stderr, "[E] TxPDO 重映射失败（0x1A00）\n");
                return false;
            }
        }
    }

    /* 读回校验，确认驱动器真的接受了 */
    PdoMapData rx2;
    PdoMapData tx2;
    if (buildMap(0, rx2) != 0 || buildMap(1, tx2) != 0) {
        return false;
    }
    if (!mapHas(rx2, 0x6840) || !mapHas(rx2, 0x687A) || !mapHas(tx2, 0x683F) ||
        !mapHas(tx2, 0x6841)) {
        std::fprintf(stderr, "[E] PDO 重映射后读回校验失败\n");
        return false;
    }
    std::printf("[I] PDO 重映射完成，读回校验通过\n");
    return true;
}

bool EcatCore::hasRx(std::uint16_t index) const
{
    for (int i = 0; i < rx_.count; ++i) {
        if (rx_.ent[i].index == index) {
            return true;
        }
    }
    return false;
}

bool EcatCore::hasTx(std::uint16_t index) const
{
    for (int i = 0; i < tx_.count; ++i) {
        if (tx_.ent[i].index == index) {
            return true;
        }
    }
    return false;
}

std::uint32_t EcatCore::rd(std::uint16_t index, std::uint8_t sub) const
{
    if (in_ == nullptr) {
        return 0;
    }
    for (int i = 0; i < tx_.count; ++i) {
        if (tx_.ent[i].index != index || tx_.ent[i].sub != sub) {
            continue;
        }
        const std::uint8_t* p = in_ + tx_.ent[i].offset;
        switch (tx_.ent[i].bits) {
        case 8:
            return p[0];
        case 16:
            return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8);
        case 32:
            return static_cast<std::uint32_t>(p[0]) |
                   (static_cast<std::uint32_t>(p[1]) << 8) |
                   (static_cast<std::uint32_t>(p[2]) << 16) |
                   (static_cast<std::uint32_t>(p[3]) << 24);
        default:
            return 0;
        }
    }
    return 0;
}

bool EcatCore::wr(std::uint16_t index, std::uint8_t sub, std::uint32_t value)
{
    if (out_ == nullptr) {
        return false;
    }
    for (int i = 0; i < rx_.count; ++i) {
        if (rx_.ent[i].index != index || rx_.ent[i].sub != sub) {
            continue;
        }
        std::uint8_t* p = out_ + rx_.ent[i].offset;
        p[0] = static_cast<std::uint8_t>(value & 0xFFu);
        if (rx_.ent[i].bits >= 16) {
            p[1] = static_cast<std::uint8_t>((value >> 8) & 0xFFu);
        }
        if (rx_.ent[i].bits >= 32) {
            p[2] = static_cast<std::uint8_t>((value >> 16) & 0xFFu);
            p[3] = static_cast<std::uint8_t>((value >> 24) & 0xFFu);
        }
        return true;
    }
    return false;
}

void EcatCore::writeCw(int axis, std::uint16_t value)
{
    AxisRuntime& a = rt(axis);
    a.cw = value;
    wr(obj(axis, kObjControlword), 0, value);
}

void EcatCore::refresh(int axis)
{
    AxisRuntime& a = rt(axis);
    a.fb.statusWord = static_cast<std::uint16_t>(rd(obj(axis, kObjStatusWord), 0));
    a.fb.velocity = static_cast<std::int32_t>(rd(obj(axis, kObjVelocity), 0));
    a.fb.errorCode = static_cast<std::uint16_t>(rd(obj(axis, kObjErrorCode), 0));
    a.fb.mode =
        static_cast<std::int16_t>(static_cast<std::int8_t>(rd(obj(axis, kObjModeDisplay), 0)));
    a.fb.digitalInputs = rd(obj(axis, kObjDigitalIn), 0);
    if (hasTx(obj(axis, kObjPosition))) {
        a.fb.position = static_cast<std::int32_t>(rd(obj(axis, kObjPosition), 0));
    }
}

// ---------------------------------------------------------------------------
// 打开 / 关闭
// ---------------------------------------------------------------------------
bool EcatCore::requestState(std::uint16_t state, int timeoutMs)
{
    const auto t0 = Clock::now();
    ec_slave[0].state = state;
    ec_writestate(0);

    while (msSince(t0) < timeoutMs) {
        ec_send_processdata();
        ec_receive_processdata(EC_TIMEOUTRET);
        ec_statecheck(0, state, 2000);
        if (ec_slave[0].state == state) {
            return true;
        }
        sleepMs(1);
    }

    ec_readstate();
    std::fprintf(stderr, "[E] 请求状态 0x%02X 超时\n", state);
    for (int i = 1; i <= static_cast<int>(ec_slavecount); ++i) {
        std::fprintf(stderr, "      从站 %d: state=0x%02X AL=0x%04X\n", i,
                     ec_slave[i].state, ec_slave[i].ALstatuscode);
    }
    return false;
}

bool EcatCore::open(const Config& cfg)
{
    if (opened_) {
        close();
    }
    cfg_ = cfg;

    if (!ec_init(cfg_.ifname.c_str())) {
        std::fprintf(stderr, "[E] ec_init(\"%s\") 失败: 网卡名/权限/网卡被占用\n",
                     cfg_.ifname.c_str());
        return false;
    }

    if (ec_config_init(FALSE) <= 0) {
        std::fprintf(stderr, "[E] 扫到 0 个从站: 查网线(EC-IN)、驱动器供电、网卡选择\n");
        ec_close();
        return false;
    }
    opened_ = true;
    std::printf("[I] 扫到 %d 个从站\n", ec_slavecount);

    if (cfg_.slave < 1 || cfg_.slave > ec_slavecount) {
        std::fprintf(stderr, "[E] 从站号 %d 超出范围\n", cfg_.slave);
        close();
        return false;
    }

    /* 探测轴 2 是否存在：对象 0x6840 能读到就说明驱动器有第二个轴 */
    for (int i = 0; i < kAxisCount; ++i) {
        ax_[i].present = false;
    }
    ax_[0].present = true;
    {
        std::uint32_t v = 0;
        const std::uint16_t probe =
            static_cast<std::uint16_t>(0x6040 + cfg_.axis[1].base);
        ax_[1].present = sdoRead(probe, 0, v);
        std::printf("[I] 轴2(0x%04X) %s\n", probe,
                    ax_[1].present ? "存在" : "不存在，按单轴运行");
    }

    /* 轴 2 存在但不在 PDO 里时，先重映射（必须在 ec_config_map 之前） */
    if (ax_[1].present && !ensureDualMapping()) {
        close();
        return false;
    }

    if (buildMap(0, rx_) != 0 || buildMap(1, tx_) != 0) {
        std::fprintf(stderr, "[E] PDO 映射读取失败\n");
        close();
        return false;
    }
    printMap();

    if (!hasRx(kObjTargetPos)) {
        std::fprintf(stderr, "[E] 0x607A 不在 RxPDO 里，PP 无法下发目标\n");
        close();
        return false;
    }
    if (ax_[1].present && !hasRx(obj(1, kObjTargetPos))) {
        std::fprintf(stderr, "[E] 0x687A 不在 RxPDO 里，轴2 无法下发目标\n");
        close();
        return false;
    }

    /* SOEM 用 SII 里的 SM 长度建 FMMU，必须和实际映射字节数一致，
       否则进 SAFEOP/OP 会报 AL 0x001D 或 iomap 错位 */
    const std::uint16_t s = static_cast<std::uint16_t>(cfg_.slave);
    ec_slave[s].SM[2].SMlength = htoes(static_cast<std::uint16_t>(rx_.bytes));
    ec_slave[s].SM[3].SMlength = htoes(static_cast<std::uint16_t>(tx_.bytes));

    if (ec_config_map(iomap_) <= 0) {
        std::fprintf(stderr, "[E] ec_config_map 失败\n");
        close();
        return false;
    }

    out_ = ec_slave[s].outputs;
    in_ = ec_slave[s].inputs;

    if (rx_.bytes != static_cast<int>(ec_slave[s].Obytes)) {
        std::fprintf(stderr, "[E] RxPDO 解析 %d 字节 != SM 配置 %d 字节\n", rx_.bytes,
                     static_cast<int>(ec_slave[s].Obytes));
        close();
        return false;
    }
    if (tx_.bytes != static_cast<int>(ec_slave[s].Ibytes)) {
        std::fprintf(stderr, "[E] TxPDO 解析 %d 字节 != SM 配置 %d 字节\n", tx_.bytes,
                     static_cast<int>(ec_slave[s].Ibytes));
        close();
        return false;
    }

    /* 显式指定 PP 模式。驱动器内部保存的模式未必是 1，
       不在进 OP 前设好，bit4 上升沿就不会触发 PP 握手，永远等不到 bit12 */
    if (!sdoWrite(obj(0, kObjMode), 0, 1, 1)) {
        std::fprintf(stderr, "[W] 写 0x6060=1 (PP) 失败\n");
    }
    if (ax_[1].present && !sdoWrite(obj(1, kObjMode), 0, 1, 1)) {
        std::fprintf(stderr, "[W] 写 0x6860=1 (PP) 失败\n");
    }

    if (!requestState(EC_STATE_SAFE_OP, 3000) ||
        !requestState(EC_STATE_OPERATIONAL, 5000)) {
        close();
        return false;
    }

    op_ = true;
    ec_readstate();  // 刷新每个从站的 state/ALstatuscode，否则打印出来是配置阶段的旧值
    for (int i = 0; i < kAxisCount; ++i) {
        if (ax_[i].present) {
            refresh(i);
        }
    }
    std::printf("[I] 已进入 OP，轴1 模式 0x%02X",
                static_cast<unsigned>(static_cast<std::uint8_t>(ax_[0].fb.mode)));
    if (ax_[1].present) {
        std::printf("，轴2 模式 0x%02X",
                    static_cast<unsigned>(static_cast<std::uint8_t>(ax_[1].fb.mode)));
    }
    std::printf("\n");
    return true;
}

void EcatCore::close()
{
    if (op_) {
        for (int i = 0; i < kAxisCount; ++i) {
            if (ax_[i].present) {
                writeCw(i, kCwDisable);
            }
        }
        for (int i = 0; i < 3; ++i) {
            ec_send_processdata();
            ec_receive_processdata(EC_TIMEOUTRET);
            sleepMs(1);
        }
        op_ = false;
    }
    if (opened_) {
        ec_slave[0].state = EC_STATE_INIT;
        ec_writestate(0);
        ec_close();
        opened_ = false;
    }
    out_ = nullptr;
    in_ = nullptr;
    posCounter_ = 0;
    posAxis_ = 0;
    for (int i = 0; i < kAxisCount; ++i) {
        ax_[i] = AxisRuntime{};
    }
}

// ---------------------------------------------------------------------------
// tick：一帧收发，两轴各自推进
// ---------------------------------------------------------------------------
void EcatCore::tick()
{
    if (!op_) {
        return;
    }

    ec_send_processdata();
    const int wkc = ec_receive_processdata(EC_TIMEOUTRET);

    for (int i = 0; i < kAxisCount; ++i) {
        if (!ax_[i].present) {
            continue;
        }
        ax_[i].fb.wkc = wkc;
        refresh(i);
        serviceCia402(i);
        serviceMotion(i);
    }

    /* 0x6064 未映射时用 SDO 慢刷；两轴轮流，避免两条 SDO 叠加阻塞 tick */
    if (++posCounter_ >= 50) {
        posCounter_ = 0;
        for (int n = 0; n < kAxisCount; ++n) {
            const int i = (posAxis_ + n) % kAxisCount;
            if (!ax_[i].present || hasTx(obj(i, kObjPosition))) {
                continue;
            }
            std::uint32_t v = 0;
            if (sdoRead(obj(i, kObjPosition), 0, v)) {
                ax_[i].fb.position = static_cast<std::int32_t>(v);
            }
            posAxis_ = (i + 1) % kAxisCount;
            break;
        }
    }
}

// ---------------------------------------------------------------------------
// CiA402：使能 / 断使能 / 复位
// ---------------------------------------------------------------------------
void EcatCore::clearAlarm(int axis)
{
    /* STF-ECX：0x2006 由 0x55 变更为 0xAA 清除报警（手册 4.3）。
       轴 2 的厂商对象是否也 +0x800 手册未写，先试 0x2806，失败回退 0x2006 */
    const std::uint16_t vendor = obj(axis, kObjClearAlarm);
    if (sdoWrite(vendor, 0, 1, 0x55) && sdoWrite(vendor, 0, 1, 0xAA)) {
        std::printf("[I] 轴%d 清报警成功（0x%04X）\n", axis + 1, vendor);
        return;
    }
    if (vendor == kObjClearAlarm) {
        std::fprintf(stderr, "[E] 轴%d 清报警失败（0x2006）\n", axis + 1);
        return;
    }
    std::printf("[W] 轴%d 用 0x%04X 清报警失败，回退 0x2006\n", axis + 1, vendor);
    if (sdoWrite(kObjClearAlarm, 0, 1, 0x55) && sdoWrite(kObjClearAlarm, 0, 1, 0xAA)) {
        std::printf("[I] 轴%d 清报警成功（0x2006）\n", axis + 1);
    } else {
        std::fprintf(stderr, "[E] 轴%d 清报警两条路径都失败\n", axis + 1);
    }
}

void EcatCore::serviceCia402(int axis)
{
    AxisRuntime& a = rt(axis);
    if (a.cmd == Cmd::None) {
        return;
    }
    const std::uint16_t st = stateBits(a.fb.statusWord);

    switch (a.cmd) {
    case Cmd::Enable:
        if (st == 0x0027) {          // Operation enabled
            a.cmdOk = true;
            a.cmd = Cmd::None;
        } else if (st == 0x0008 || st == 0x000F) {  // Fault / Fault reaction
            a.cmdOk = false;
            a.cmd = Cmd::None;
        } else if (st == 0x0040) {   // Switch on disabled
            writeCw(axis, kCwShutdown);
        } else if (st == 0x0021) {   // Ready to switch on
            writeCw(axis, kCwSwitchOn);
        } else if (st == 0x0023) {   // Switched on
            writeCw(axis, kCwEnableOp);
        }
        break;

    case Cmd::Disable:
        writeCw(axis, kCwDisable);
        if (st == 0x0040) {
            a.cmdOk = true;
            a.cmd = Cmd::None;
        }
        break;

    case Cmd::FaultReset:
        /* 前 5 个周期 bit7 = 1，第 6 个周期清零；之后仍故障就试厂商清报警 */
        if (a.resetCycles < 5) {
            writeCw(axis, static_cast<std::uint16_t>(a.cw | kCwbFaultReset));
            ++a.resetCycles;
        } else if (a.resetCycles == 5) {
            writeCw(axis, static_cast<std::uint16_t>(a.cw & ~kCwbFaultReset));
            ++a.resetCycles;
        } else if (a.resetCycles == 6) {
            ++a.resetCycles;
            if ((a.fb.statusWord & kSwbFault) != 0) {
                clearAlarm(axis);
            }
        } else if ((a.fb.statusWord & kSwbFault) == 0) {
            a.cmdOk = true;
            a.cmd = Cmd::None;
            writeCw(axis, kCwShutdown);
        }
        break;

    case Cmd::None:
        break;
    }
}

void EcatCore::requestEnable(int axis)
{
    AxisRuntime& a = rt(axis);
    a.cmd = Cmd::Enable;
    a.cmdOk = false;
}

void EcatCore::requestDisable(int axis)
{
    AxisRuntime& a = rt(axis);
    a.cmd = Cmd::Disable;
    a.cmdOk = false;
}

void EcatCore::requestFaultReset(int axis)
{
    AxisRuntime& a = rt(axis);
    a.cmd = Cmd::FaultReset;
    a.cmdOk = false;
    a.resetCycles = 0;
}

bool EcatCore::enable(int axis, int timeoutMs)
{
    AxisRuntime& a = rt(axis);
    requestEnable(axis);
    const auto t0 = Clock::now();
    while (msSince(t0) < timeoutMs) {
        tick();
        if (a.cmd == Cmd::None) {
            /* 0x6064 不在 PDO 里时，fb.position 可能是慢刷旧值；使能后读一次真实位置 */
            std::uint32_t v = 0;
            if (a.cmdOk && sdoRead(obj(axis, kObjPosition), 0, v)) {
                a.fb.position = static_cast<std::int32_t>(v);
            }
            return a.cmdOk;
        }
        sleepMs(1);
    }
    a.cmd = Cmd::None;
    std::fprintf(stderr, "[E] 轴%d 使能超时, 状态字 0x%04X\n", axis + 1, a.fb.statusWord);
    return false;
}

bool EcatCore::disable(int axis, int timeoutMs)
{
    AxisRuntime& a = rt(axis);
    requestDisable(axis);
    const auto t0 = Clock::now();
    while (msSince(t0) < timeoutMs) {
        tick();
        if (a.cmd == Cmd::None) {
            return a.cmdOk;
        }
        sleepMs(1);
    }
    a.cmd = Cmd::None;
    return false;
}

bool EcatCore::faultReset(int axis, int timeoutMs)
{
    AxisRuntime& a = rt(axis);
    requestFaultReset(axis);
    const auto t0 = Clock::now();
    while (msSince(t0) < timeoutMs) {
        tick();
        if (a.cmd == Cmd::None) {
            return a.cmdOk;
        }
        sleepMs(1);
    }
    a.cmd = Cmd::None;
    std::fprintf(stderr, "[E] 轴%d 故障复位超时, 状态字 0x%04X\n", axis + 1, a.fb.statusWord);
    return false;
}

// ---------------------------------------------------------------------------
// PP 运动
// ---------------------------------------------------------------------------
void EcatCore::applyParams(int axis, std::uint32_t velocityOverride)
{
    /* 0x6081/83/84 默认不在 PDO 里，回退 SDO */
    const AxisConfig& c = cfg_.axis[axis];
    const std::uint32_t velocity = velocityOverride > 0 ? velocityOverride : c.velocity;
    const std::uint32_t vals[3][2] = {{kObjProfileVel, velocity},
                                      {kObjProfileAcc, c.accel},
                                      {kObjProfileDec, c.decel}};
    for (int i = 0; i < 3; ++i) {
        if (vals[i][1] == 0) {
            continue;
        }
        const std::uint16_t index = obj(axis, static_cast<std::uint16_t>(vals[i][0]));
        if (!wr(index, 0, vals[i][1])) {
            sdoWrite(index, 0, 4, vals[i][1]);
        }
    }
}

bool EcatCore::writeTarget(int axis, std::int32_t pulses)
{
    const std::uint16_t index = obj(axis, kObjTargetPos);
    if (wr(index, 0, static_cast<std::uint32_t>(pulses))) {
        return true;
    }
    return sdoWrite(index, 0, 4, static_cast<std::uint32_t>(pulses));
}

bool EcatCore::startMove(int axis, std::int32_t pulses, bool relative, std::uint32_t velocity)
{
    AxisRuntime& a = rt(axis);
    if (!op_ || !a.present || a.step != Step::Idle) {
        return false;
    }
    if (stateBits(a.fb.statusWord) != 0x0027) {
        return false;
    }

    applyParams(axis, velocity);
    if (!writeTarget(axis, pulses)) {
        return false;
    }

    /* 先写目标、再清 Halt 和 bit4：手册 3.3.3 里 Halt=0 是"继续"，顺序不能反 */
    writeCw(axis, static_cast<std::uint16_t>(
                      a.cw & ~(kCwbNewSetpoint | kCwbChangeImm | kCwbAbsRel | kCwbHalt)));

    a.target = pulses;
    a.relative = relative;
    a.flushTicks = 0;
    a.ackCleared = false;
    a.step = Step::Flush;
    a.motion = MotionState::Moving;
    a.tStep = Clock::now();
    return true;
}

bool EcatCore::startMoveMm(int axis, double mm, bool relative)
{
    if (cfg_.axis[axis].mmPerRev <= 0.0) {
        return false;
    }
    return startMove(axis, mmToPulses(axis, mm), relative);
}

void EcatCore::serviceMotion(int axis)
{
    AxisRuntime& a = rt(axis);
    if (a.step == Step::Idle) {
        return;
    }

    const std::uint16_t sw = a.fb.statusWord;

    if ((sw & kSwbFault) != 0) {
        a.step = Step::Idle;
        a.motion = MotionState::Error;
        return;
    }

    switch (a.step) {
    case Step::Flush:
        /* 让"bit4=0"这一帧真正发出去，才有上升沿 */
        if (++a.flushTicks < 2) {
            return;
        }
        writeCw(axis, static_cast<std::uint16_t>(a.cw | kCwbNewSetpoint |
                                                 (a.relative ? kCwbAbsRel : 0)));
        a.step = Step::WaitAck;
        a.tStep = Clock::now();
        break;

    case Step::WaitAck:
        if ((sw & kSwbSetpointAck) != 0) {
            writeCw(axis, static_cast<std::uint16_t>(a.cw & ~kCwbNewSetpoint));
            a.step = Step::WaitDone;
            a.tStep = Clock::now();
        } else if (msSince(a.tStep) > 2000) {
            a.step = Step::Idle;
            a.motion = MotionState::Error;
        }
        break;

    case Step::WaitDone:
        if ((sw & kSwbSetpointAck) == 0) {
            a.ackCleared = true;
        }
        /* bit10 可能是上一段遗留的，所以清掉 ack 之后等 30ms 再判 */
        if (a.ackCleared && (sw & kSwbTargetReached) != 0 && msSince(a.tStep) > 30) {
            a.step = Step::Idle;
            a.motion = MotionState::Done;
        }
        break;

    case Step::Idle:
        break;
    }
}

void EcatCore::requestStop(int axis)
{
    /* Halt=1 停住并保持。刻意不清 Halt：清掉会"继续"原目标（手册 3.3.3） */
    AxisRuntime& a = rt(axis);
    writeCw(axis, static_cast<std::uint16_t>(a.cw | kCwbHalt));
    a.step = Step::Idle;
    a.motion = MotionState::Idle;
    a.ackCleared = false;
}

void EcatCore::clearMotion(int axis)
{
    AxisRuntime& a = rt(axis);
    if (a.step == Step::Idle) {
        a.motion = MotionState::Idle;
    }
}

bool EcatCore::moveAndWait(int axis, std::int32_t pulses, bool relative, int timeoutMs)
{
    AxisRuntime& a = rt(axis);
    if (!startMove(axis, pulses, relative)) {
        std::fprintf(stderr, "[E] 轴%d 无法开始运动（未使能或上一次未结束）\n", axis + 1);
        return false;
    }

    const auto t0 = Clock::now();
    bool ackSeen = false;
    int sdoTick = 0;
    std::int32_t velPeak = 0;
    std::int32_t posMid = 0;
    bool posMidOk = false;
    while (msSince(t0) < timeoutMs) {
        tick();
        if ((a.fb.statusWord & kSwbSetpointAck) != 0) {
            ackSeen = true;
        }
        /* 运动中每 200ms 采一次实测速度，并在中途采一次实测位置 */
        if (++sdoTick >= 200) {
            sdoTick = 0;
            std::uint32_t vv = 0;
            if (sdoRead(obj(axis, kObjVelocity), 0, vv)) {
                const std::int32_t iv = static_cast<std::int32_t>(vv);
                const std::int32_t av = (iv < 0) ? -iv : iv;
                if (av > velPeak) {
                    velPeak = av;
                }
            }
            if (!posMidOk && ackSeen && a.step == Step::WaitDone) {
                std::uint32_t pp = 0;
                if (sdoRead(obj(axis, kObjPosition), 0, pp)) {
                    posMid = static_cast<std::int32_t>(pp);
                    posMidOk = true;
                }
            }
        }
        if (a.motion == MotionState::Done) {
            /* 结束时强制读一次真实位置（0x6064 未映射时 fb.position 是慢刷旧值） */
            std::uint32_t v = 0;
            if (sdoRead(obj(axis, kObjPosition), 0, v)) {
                a.fb.position = static_cast<std::int32_t>(v);
            }
            /* 诊断：确认参数真的写进去了，以及 PP 握手的 ack 位是否出现过 */
            std::uint32_t pos = 0, vel = 0, acc = 0, dec = 0;
            const bool okPos = sdoRead(obj(axis, kObjTargetPos), 0, pos);
            const bool okVel = sdoRead(obj(axis, kObjProfileVel), 0, vel);
            const bool okAcc = sdoRead(obj(axis, kObjProfileAcc), 0, acc);
            const bool okDec = sdoRead(obj(axis, kObjProfileDec), 0, dec);
            std::printf("[I] 轴%d 握手 ack(bit12): %s, 耗时 %lld ms\n", axis + 1,
                        ackSeen ? "出现过" : "未出现",
                        static_cast<long long>(msSince(t0)));
            std::printf("[I] 回读 0x%04X=%s%u 0x%04X=%s%u 0x%04X=%s%u 0x%04X=%s%u\n",
                        obj(axis, kObjTargetPos), okPos ? "" : "FAIL ", pos,
                        obj(axis, kObjProfileVel), okVel ? "" : "FAIL ", vel,
                        obj(axis, kObjProfileAcc), okAcc ? "" : "FAIL ", acc,
                        obj(axis, kObjProfileDec), okDec ? "" : "FAIL ", dec);
            std::printf("[I] 轴%d 实测速度峰值 %d 脉冲/s, 中途位置 %s%d, 终点 %d\n", axis + 1,
                        velPeak, posMidOk ? "" : "未采到 ", posMid, positionPulses(axis));
            return true;
        }
        if (a.motion == MotionState::Error) {
            std::fprintf(stderr, "[E] 轴%d 运动中出错, 状态字 0x%04X, 错误码 0x%04X\n",
                         axis + 1, a.fb.statusWord, a.fb.errorCode);
            return false;
        }
        sleepMs(1);
    }

    std::fprintf(stderr, "[E] 轴%d 到位超时, 位置 %d 目标 %d\n", axis + 1,
                 positionPulses(axis), a.target);
    return false;
}

bool EcatCore::moveAndWaitMm(int axis, double mm, bool relative, int timeoutMs)
{
    if (cfg_.axis[axis].mmPerRev <= 0.0) {
        std::fprintf(stderr, "[E] 轴%d 未设置 mmPerRev，mm 接口不可用\n", axis + 1);
        return false;
    }
    return moveAndWait(axis, mmToPulses(axis, mm), relative, timeoutMs);
}

// ---------------------------------------------------------------------------
// 查询与单位
// ---------------------------------------------------------------------------
std::int32_t EcatCore::positionPulses(int axis) const
{
    return rt(axis).fb.position;
}

double EcatCore::positionMm(int axis) const
{
    return pulsesToMm(axis, positionPulses(axis));
}

double EcatCore::pulsesToMm(int axis, std::int32_t pulses) const
{
    const AxisConfig& c = cfg_.axis[axis];
    if (c.mmPerRev <= 0.0 || c.pulsesPerRev <= 0) {
        return 0.0;
    }
    return static_cast<double>(pulses) * c.mmPerRev / static_cast<double>(c.pulsesPerRev);
}

std::int32_t EcatCore::mmToPulses(int axis, double mm) const
{
    const AxisConfig& c = cfg_.axis[axis];
    if (c.mmPerRev <= 0.0 || c.pulsesPerRev <= 0) {
        return 0;
    }
    const double p = mm * static_cast<double>(c.pulsesPerRev) / c.mmPerRev;
    return static_cast<std::int32_t>(p < 0 ? p - 0.5 : p + 0.5);
}

const Feedback& EcatCore::feedback(int axis) const
{
    return rt(axis).fb;
}

MotionState EcatCore::motionState(int axis) const
{
    return rt(axis).motion;
}

// ---------------------------------------------------------------------------
// 诊断
// ---------------------------------------------------------------------------
void EcatCore::printMap() const
{
    std::printf("[I] RxPDO 主站->从站: %d 个对象, %d 字节\n", rx_.count, rx_.bytes);
    for (int i = 0; i < rx_.count; ++i) {
        std::printf("      +%3d  0x%04X:%02X  %2u bit%s\n", rx_.ent[i].offset,
                    rx_.ent[i].index, rx_.ent[i].sub,
                    static_cast<unsigned>(rx_.ent[i].bits),
                    rx_.ent[i].index >= 0x6800 && rx_.ent[i].index < 0x7000 ? "  (轴2)" : "");
    }
    std::printf("[I] TxPDO 从站->主站: %d 个对象, %d 字节\n", tx_.count, tx_.bytes);
    for (int i = 0; i < tx_.count; ++i) {
        std::printf("      +%3d  0x%04X:%02X  %2u bit%s\n", tx_.ent[i].offset,
                    tx_.ent[i].index, tx_.ent[i].sub,
                    static_cast<unsigned>(tx_.ent[i].bits),
                    tx_.ent[i].index >= 0x6800 && tx_.ent[i].index < 0x7000 ? "  (轴2)" : "");
    }
}

void EcatCore::printSummary() const
{
    const int s = cfg_.slave;
    if (s < 1 || s > static_cast<int>(ec_slavecount)) {
        return;
    }
    std::printf("[I] 从站 %d: %s\n", s, ec_slave[s].name);
    std::printf("      Vendor=0x%08X Product=0x%08X Rev=0x%08X\n",
                static_cast<unsigned>(ec_slave[s].eep_man),
                static_cast<unsigned>(ec_slave[s].eep_id),
                static_cast<unsigned>(ec_slave[s].eep_rev));
    std::printf("      AL state=0x%02X AL status=0x%04X\n",
                static_cast<unsigned>(ec_slave[s].state),
                static_cast<unsigned>(ec_slave[s].ALstatuscode));
    for (int i = 0; i < kAxisCount; ++i) {
        std::printf("      轴%d: %s, 对象基址 0x%03X\n", i + 1,
                    ax_[i].present ? "在线" : "不存在", cfg_.axis[i].base);
    }
}

}  // namespace stf05
