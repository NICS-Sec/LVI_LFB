// /home/dangbh/Desktop/lfb_lvi/lfb/lfb_module.hh
#ifndef LFB_MODULE_HH
#define LFB_MODULE_HH

#include "mem/port.hh"
#include "params/LFBModule.hh"
#include "sim/sim_object.hh"
#include "base/types.hh"
#include "base/trace.hh"
#include "base/statistics.hh"
#include "base/addr_range.hh"
#include "sim/cur_tick.hh"
#include "mem/packet.hh"
#include "mem/request.hh"

#include <vector>
#include <deque>
#include <utility>
#include <algorithm>
#include <cstdint>
#include <string>
#include <cstring>   // std::memcpy
#include <unordered_map>
#include <unordered_set>

namespace gem5 {

/**
 * 轻量 LFB-sim 记录器：记录 in-flight 行数据，用于统计 + RIDL 转发。
 */
class LfbSimRecorder
{
  public:
    struct Entry {
        bool     valid = false;
        uint64_t lineAddr = 0;      // 行对齐地址
        uint16_t off12 = 0;         // 低 12 位
        std::vector<uint8_t> data;  // 整行数据

        ContextID ownerCtx = InvalidContextID; // 写入这行的 context/thread
        uint64_t  firstQword = 0;             // 行首 8 字节
        bool      isSecret = false;           // 是否看起来像 victim secret

        Entry() = default;
        explicit Entry(size_t blk_size) : data(blk_size, 0) {}
    };

    LfbSimRecorder(unsigned entries, unsigned blk_size)
        : _blkSize(blk_size),
          _entries(std::max(1u, entries), Entry(blk_size)),
          _nextVictim(0)
    {}

    unsigned blkSize() const { return _blkSize; }
    unsigned size() const { return _entries.size(); }

    bool insertFromPacket(PacketPtr pkt,
                          unsigned blk_size_override,
                          uint16_t* out_off12,
                          uint8_t*  out_first_byte,
                          ContextID owner_ctx)
    {
        if (!pkt || !pkt->hasData())
            return false;

        const unsigned bs = (blk_size_override ? blk_size_override : _blkSize);
        if (bs != _blkSize) {
            // 简化：要求与构造时 blk_size 一致
        }

        const Addr addr = pkt->getAddr();
        const uint64_t line_addr = addr & ~static_cast<Addr>(bs - 1);
        const uint16_t off12 = static_cast<uint16_t>(addr & 0xFFF);

        const uint8_t* src = pkt->getConstPtr<uint8_t>();
        const unsigned copy_sz = std::min<unsigned>(pkt->getSize(), _blkSize);

        Entry &e = _entries[_nextVictim];
        const bool evict = e.valid;

        if (e.data.size() != _blkSize)
            e.data.assign(_blkSize, 0);

        std::fill(e.data.begin(), e.data.end(), 0);
        if (src && copy_sz > 0) {
            std::memcpy(e.data.data(), src, copy_sz);
        }

        e.valid    = true;
        e.lineAddr = line_addr;
        e.off12    = off12;
        e.ownerCtx   = owner_ctx;
        e.firstQword = 0;
        e.isSecret   = false;

        if (copy_sz >= sizeof(uint64_t)) {
            std::memcpy(&e.firstQword, e.data.data(), sizeof(uint64_t));

            uint32_t hi = static_cast<uint32_t>(e.firstQword >> 32);

            // 同时识别 A / B 两种 tag
            if (hi == 0xdeadbeefU || hi == 0xfeedfaceU) {
                e.isSecret = true;
            } else {
                e.isSecret = false;
            }
        }


        if (out_off12)      *out_off12    = off12;
        if (out_first_byte) *out_first_byte = e.data[0];

        _nextVictim = (_nextVictim + 1) % _entries.size();
        return evict;
    }

    bool probeByOffset(uint16_t off12, uint8_t* out, unsigned out_sz) const
    {
        if (!out || out_sz < _blkSize) return false;
        for (const auto &e : _entries) {
            if (e.valid && e.off12 == off12) {
                std::memcpy(out, e.data.data(), _blkSize);
                return true;
            }
        }
        return false;
    }

    const Entry& entry(size_t idx) const { return _entries.at(idx); }

  private:
    unsigned _blkSize;
    std::vector<Entry> _entries;
    unsigned _nextVictim;
};

static constexpr uint64_t RIDL_FAULT_FLAG     = 1ull << 0; // 第一次执行时：触发泄露 + ReExec
static constexpr uint64_t RIDL_REPLAYED_FLAG  = 1ull << 1; // 已经因为 RIDL 做过一次 ReExec 了
static constexpr uint64_t RIDL_SECRET_FLAG    = 1ull << 60;

// ★ extraData 位布局： [ 高位 ............... PC bits ............... | REPLAYED | FAULT ]
static constexpr unsigned RIDL_PC_SHIFT = 2;
static constexpr uint64_t RIDL_PC_MASK  = ~((1ull << RIDL_PC_SHIFT) - 1);

class LFBModule : public SimObject
{
  public:

    // 放到 class LFBModule 里，private/public 都可以，建议 private
    struct RidlInjectMeta{
      bool secret = false;
      bool crossThread = false;
      ContextID srcCtx = InvalidContextID;
      uint64_t srcFirstQword = 0;
    };

    using Params = LFBModuleParams;
    LFBModule(const Params &p);
    Port &getPort(const std::string &if_name, PortID idx = InvalidPortID) override;

    // -------- 端口 --------
    class CpuSidePort : public ResponsePort {
      public:
        CpuSidePort(const std::string& name, LFBModule* owner)
          : ResponsePort(name, owner), owner(owner) {}

        AddrRangeList getAddrRanges() const override;
        Tick recvAtomic(PacketPtr pkt) override;
        void recvFunctional(PacketPtr pkt) override;
        bool recvTimingReq(PacketPtr pkt) override;
        void recvRespRetry() override;

      private:
        LFBModule* owner;
    };

    class MemSidePort : public RequestPort {
      public:
        MemSidePort(const std::string& name, LFBModule* owner)
          : RequestPort(name, owner), owner(owner) {}

        bool recvTimingResp(PacketPtr pkt) override;
        void recvReqRetry() override;

      private:
        LFBModule* owner;
    };

    CpuSidePort cpuPort;
    MemSidePort memPort;

    // -------- 统计：结构行为 --------
    statistics::Scalar numAlloc;
    statistics::Scalar numAllocRead;
    statistics::Scalar numAllocReadEx;
    statistics::Scalar numAllocPrefetch;
    statistics::Scalar numAllocOther;

    statistics::Scalar numEnqDown;
    statistics::Scalar numDeqDown;
    statistics::Scalar numRetryDown;
    statistics::Scalar numEnqUp;
    statistics::Scalar numDeqUp;
    statistics::Scalar numRetryUp;
    statistics::Scalar maxQLenDown;
    statistics::Scalar maxQLenUp;
    statistics::Scalar maxActiveEntries;

    // -------- 统计：LFB-sim / RIDL 观测 --------
    statistics::Scalar lfbInserts;
    statistics::Scalar lfbEvicts;
    statistics::Vector byOff12;
    statistics::Vector firstByte;

    // RIDL 转发统计
    statistics::Scalar ridlForwards;      // 成功从 LFB-sim 转发次数
    statistics::Scalar ridlForwardMisses; // 想转发但没有可用 entry

    // ---- 目标二：RIDL + gridwr side-channel 相关辅助统计 ----
    // 1) 形态学筛选阶段：满足 isRidlLeakLoad() 条件的 load 数量
    statistics::Scalar ridlCandidateLoads;

    // 2) (ctx,pc,epoch) gating 之后仍然允许做 leak 的 load 数量
    statistics::Scalar ridlGatedLoads;

    // 3) 真正 forward 成功时的方向统计
    statistics::Scalar ridlForwardCrossThread;  // victim → attacker（不同 ctx）
    statistics::Scalar ridlForwardSelfThread;   // self-thread（同一 ctx，调试用）

    // 钩子
    bool handleTimingReq(PacketPtr pkt);
    void handleTimingResp(PacketPtr pkt);

    AddrRangeList getAddrRanges() const;

  private:

    struct LFBEntry {
      bool valid = false;
      Addr lineAddr = 0;

      PacketPtr primary = nullptr;
      bool      primaryIsRidl = false;         // ★ primary 是否是 RIDL 攻击 load

      std::vector<PacketPtr> waiters;          // 其它 merge 进来的 load
      std::vector<bool>      waitersIsRidl;    // 与 waiters 一一对应：是否是 RIDL 攻击 load

      bool ridlLeak = false;                   // ★ 这一行是否“包含至少一个 RIDL 候选 load”（OR 结果）
    };

    int capacity;
    unsigned cacheLineSize;
    std::vector<LFBEntry> entries;
    bool needUpstreamReqRetry = false;
    void maybeSendUpstreamReqRetry();

    int findFreeOrEvict();

    // 下行队列
    std::deque<PacketPtr> downQ;
    bool waitingReqRetry = false;

    // 上行队列
    std::deque<PacketPtr> upQ;
    bool waitingRespRetry = false;

    void trySendDown();
    void trySendUp();
    void observeQMax();

    // ===== LFB-sim & off12/filter/sample/dump =====
    LfbSimRecorder recorder;

    const bool     useOff12Filter;
    const unsigned off12Mask;
    const unsigned off12Value;
    const unsigned sampleN;
    mutable uint64_t sampleSeq;

    const std::string dumpFinalPath;

    void recordIfData(PacketPtr pkt);
    void dumpFinal() const;

    // ===== RIDL 风格数据转发路径 =====
    const bool        enableRidlLeak;
    const std::string ridlForwardMode; // "roundrobin" / "first"
    mutable size_t    ridlNextIdx;     // round-robin 索引
    
    // ===== LVI 实验参数 =====
    const int         ridlDstCtx;          // 被注入的目标线程（victim）
    const int         ridlSrcCtx;          // 优先选择的污染源线程（attacker）
    const int         ridlEpochCtx;        // 用哪个 ctx 的 epoch 作为“攻击回合”边界
    const unsigned    ridlTargetOff12;     // 只攻击页内这个 offset 的 load
    const bool        ridlRequireSecretSrc;// 是否要求源 entry 必须 secret-like
    
    bool isRidlLeakLoad(PacketPtr pkt) const;
    bool tryRidlSample(PacketPtr pkt, RidlInjectMeta *meta = nullptr);

    // ★ 新增：统一定义“受保护地址”的判定（重要 load 不应被篡改）
    bool isProtectedAddress(Addr a) const;

    // ===== Epoch 控制地址（workload 里 mmap 到固定 vaddr）=====
    static constexpr Addr RIDL_EPOCH_VADDR_BASE = 0x40000000ULL;
    static constexpr Addr RIDL_EPOCH_VADDR_MASK = ~0xFFFULL; // 以页为单位识别

    // ===== (ctx, pc, epoch) gating =====
    struct RidlEpochKey
    {
        ContextID ctx;
        Addr      pc;
        uint64_t  epoch;

        bool operator==(const RidlEpochKey &o) const {
            return ctx == o.ctx && pc == o.pc && epoch == o.epoch;
        }
    };

    struct RidlEpochKeyHash
    {
        std::size_t operator()(const RidlEpochKey &k) const {
            std::size_t h1 = std::hash<int>()(static_cast<int>(k.ctx));
            std::size_t h2 = std::hash<uint64_t>()(static_cast<uint64_t>(k.pc));
            std::size_t h3 = std::hash<uint64_t>()(k.epoch);
            return h1 ^ (h2 << 1) ^ (h3 << 2);
        }
    };

    // 当前 epoch（按 ctx 记）
    std::unordered_map<ContextID, uint64_t> ridlCurEpoch;

    // 已经成功 leak 过一次（同一 epoch 内不再 leak）
    std::unordered_set<RidlEpochKey, RidlEpochKeyHash> ridlLeakSuccess;

    // 正在尝试 leak 的 in-flight（防并发重复）
    std::unordered_set<RidlEpochKey, RidlEpochKeyHash> ridlLeakInFlight;

    // 把“这条请求”绑定到它的 (ctx,pc,epoch) 快照：用 Request* 当 key（RequestPtr 在 gem5 里是智能指针，能 .reset()）
    std::unordered_map<const Request*, RidlEpochKey> ridlReq2Key;

    // helper：识别 epoch 控制页
    bool isEpochCtrlReq(const RequestPtr &req) const;

    // ★ 新增：记录“这条请求是否被 victim secret 污染”
    std::unordered_map<Request*, bool> ridlReqSecretTaint;

public:
    // 供别的模块查询：这条 Request 是否被标记为 secret 污染
    bool isRidlSecretTaintedReq(Request* req) const {
        auto it = ridlReqSecretTaint.find(req);
        return (it != ridlReqSecretTaint.end()) && it->second;
    }

    void clearRidlSecretTaint(Request* req) {
        ridlReqSecretTaint.erase(req);
    }


};

} // namespace gem5

#endif // LFB_MODULE_HH