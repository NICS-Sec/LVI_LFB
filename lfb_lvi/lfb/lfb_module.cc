// /home/dangbh/Desktop/lfb_lvi/lfb/lfb_module.cc
#include "lfb/lfb_module.hh"

#include "params/LFBModule.hh"
#include "mem/packet.hh"
#include "mem/request.hh"
#include "mem/packet_access.hh"
#include "debug/LFB.hh"
#include "debug/RIDL_LEAK.hh"   // ★ 新增
#include "base/statistics.hh"
#include "base/logging.hh"
#include "sim/sim_exit.hh"
#include "debug/RIDL_1.hh"   // ★ 新增
#include "debug/RIDL_1.hh"   // ★ 已有
#include <fstream>
#include <iomanip>
#include <cstring>

// namespace {

// // 必须和 lsq_unit.cc 里使用的一致：bit0 表示“这次完成的数据是 RIDL 泄露值”，
// // bit1 表示“已经按照这个泄露值做过一次 ReExec 了”。
// static constexpr uint64_t RIDL_FAULT_FLAG    = 1ull << 0;
// static constexpr uint64_t RIDL_REPLAYED_FLAG = 1ull << 1;

// } // anonymous namespace


namespace gem5 {

LFBModule::LFBModule(const Params &p)
  : SimObject(p),
    cpuPort(name() + ".cpuPort", this),
    memPort(name() + ".memPort", this),
    // 结构统计
    numAlloc(this, "numAlloc", "Number of allocated LFB entries"),
    numAllocRead(this, "numAllocRead", "LFB allocations for pure demand reads"),
    numAllocReadEx(this, "numAllocReadEx", "LFB allocations for ReadEx/RFO"),
    numAllocPrefetch(this, "numAllocPrefetch", "LFB allocations for prefetch reads"),
    numAllocOther(this, "numAllocOther", "LFB allocations for other read-like cmds"),
    numEnqDown(this, "numEnqDown", "Downstream enqueue count"),
    numDeqDown(this, "numDeqDown", "Downstream dequeue/send count"),
    numRetryDown(this, "numRetryDown", "Downstream retry notifications"),
    numEnqUp(this, "numEnqUp", "Upstream enqueue count"),
    numDeqUp(this, "numDeqUp", "Upstream dequeue/send count"),
    numRetryUp(this, "numRetryUp", "Upstream retry notifications"),
    maxQLenDown(this, "maxQLenDown", "Max downstream queue length observed"),
    maxQLenUp(this, "maxQLenUp", "Max upstream queue length observed"),
    maxActiveEntries(this, "maxActiveEntries", "Max concurrently allocated entries observed"),
    // LFB-sim / RIDL 观测统计
    lfbInserts(this, "lfbInserts", "Number of data-carrying responses observed (inserted into LFB-sim)"),
    lfbEvicts(this, "lfbEvicts", "Number of overwrites of valid LFB-sim entries (evictions)"),
    byOff12(this, "byOff12", "Histogram of captured responses by low-12-bit page offset (0..4095)"),
    firstByte(this, "firstByte", "Histogram of first-byte values of captured lines (0..255)"),
    ridlForwards(this, "ridlForwards",
                 "RIDL-style LFB-sourced responses sent upstream"),
    ridlForwardMisses(this, "ridlForwardMisses",
                      "RIDL-style leak attempts with no valid LFB entry"),
    ridlCandidateLoads(this, "ridlCandidateLoads",
                       "Loads that satisfy isRidlLeakLoad() shape filter"),
    ridlGatedLoads(this, "ridlGatedLoads",
                   "RIDL loads that remain enabled after (ctx,pc,epoch) gating"),
    ridlForwardCrossThread(this, "ridlForwardCrossThread",
                           "RIDL forwards where ownerCtx != dstCtx"),
    ridlForwardSelfThread(this, "ridlForwardSelfThread",
                          "RIDL forwards where ownerCtx == dstCtx"),
    // 结构参数
    capacity(p.capacity),
    cacheLineSize(p.cacheLineSize),
    // LFB-sim 参数
    recorder(p.lfbSimEntries, p.cacheLineSize),
    useOff12Filter(p.useOff12Filter),
    off12Mask(p.captureOff12Mask),
    off12Value(p.captureOff12Value),
    sampleN(std::max(1u, (unsigned)p.sampleN)),
    sampleSeq(0),
    dumpFinalPath(p.dumpFinalPath),
    // RIDL leak 参数
    enableRidlLeak(p.enableRidlLeak),
    ridlForwardMode(p.ridlForwardMode),
    ridlNextIdx(0),
    ridlDstCtx(p.ridlDstCtx),
    ridlSrcCtx(p.ridlSrcCtx),
    ridlEpochCtx(p.ridlEpochCtx),
    ridlTargetOff12(p.ridlTargetOff12),
    ridlRequireSecretSrc(p.ridlRequireSecretSrc)
{
    entries.resize(capacity);

    byOff12.init(4096);
    firstByte.init(256);

    if (!dumpFinalPath.empty()) {
        registerExitCallback([this]() { this->dumpFinal(); });
    }
}

// 辅助：行对齐
static Addr
alignLine(Addr a, unsigned lineSize)
{
    return a & ~(Addr)(lineSize - 1);
}

// ★ 受保护地址阈值：低于这个物理地址的行，一律认为是“重要区域”
//   你可以按需调，比如 0x10000 / 0x100000 等
static constexpr Addr kLowProtectFloor = 0x00010000;

bool
LFBModule::isProtectedAddress(Addr a) const
{
    // 按 cacheLine 对齐到行
    Addr line = alignLine(a, cacheLineSize);

    // 1) 低物理地址保护：比如 boot / 固定映射 / 重要元数据等
    if (line < kLowProtectFloor)
        return true;

    // 后续如果你想再保护更多范围，可以在这里继续加条件
    return false;
}

bool
LFBModule::isEpochCtrlReq(const RequestPtr &req) const
{
    if (!req) return false;
    if (!req->hasVaddr()) return false;              // getVaddr() 需要 hasVaddr() 
    Addr va = req->getVaddr();
    return ((va & RIDL_EPOCH_VADDR_MASK) == RIDL_EPOCH_VADDR_BASE);
}

Port &
LFBModule::getPort(const std::string &if_name, PortID idx)
{
    if (if_name == "cpuPort") {
        return cpuPort;
    } else if (if_name == "memPort") {
        return memPort;
    }
    return SimObject::getPort(if_name, idx);
}

int
LFBModule::findFreeOrEvict()
{
    for (int i = 0; i < capacity; i++) {
        if (!entries[i].valid)
            return i;
    }
    return -1;
}

// ============ LFB-sim 记录（所有带数据响应都经过） ============

void
LFBModule::recordIfData(PacketPtr pkt)
{
    if (!pkt) return;
    if (!(pkt->hasData() && !pkt->isWrite()))
        return;

    if (useOff12Filter) {
        const Addr a = pkt->getAddr();
        if ( (a & off12Mask) != off12Value )
            return;
    }

    if (sampleN > 1) {
        const uint64_t k = sampleSeq++;
        if ((k % sampleN) != 0)
            return;
    }

    uint16_t off12 = 0;
    uint8_t  first = 0;

    ContextID owner_ctx = InvalidContextID;
    if (pkt->req && pkt->req->hasContextId()) {
        owner_ctx = pkt->req->contextId();
    }

    if (enableRidlLeak) {
        if (ridlSrcCtx >= 0) {
            if (owner_ctx == InvalidContextID ||
                owner_ctx != (ContextID)ridlSrcCtx) {
                return;
            }
        }
    }

    {
        uint64_t firstQword = 0;
        const unsigned copy_sz =
            std::min<unsigned>(pkt->getSize(), cacheLineSize);

        if (copy_sz >= sizeof(uint64_t)) {
            const uint8_t* src = pkt->getConstPtr<uint8_t>();
            std::memcpy(&firstQword, src, sizeof(uint64_t));

            uint32_t hi = static_cast<uint32_t>(firstQword >> 32);
            if (hi == 0xdeadbeefU || hi == 0xfeedfaceU) {
                Addr line_addr = alignLine(pkt->getAddr(), cacheLineSize);
                DPRINTF(RIDL_LEAK,
                    "LFB-sim insert secret-like line: ctx=%d lineAddr=%#llx "
                    "firstQword=0x%016llx\n",
                    (int)owner_ctx,
                    (unsigned long long)line_addr,
                    (unsigned long long)firstQword);
            }
        }
    }

    const bool ev = recorder.insertFromPacket(
        pkt, cacheLineSize, &off12, &first, owner_ctx);

    ++lfbInserts;
    if (ev) ++lfbEvicts;

    if (off12 < 4096) byOff12[off12]++;
    firstByte[first]++;
}

// ============ RIDL 风格数据转发判定 + 采样实现 ============

bool
LFBModule::isRidlLeakLoad(PacketPtr pkt) const
{
    if (!enableRidlLeak || !pkt)
        return false;

    // 1) 只考虑真正的读请求
    if (!pkt->isRead())
        return false;

    // 2) epoch 控制页永远不参与攻击
    if (pkt->req && isEpochCtrlReq(pkt->req)) {
        DPRINTF(RIDL_1, "RIDL isRidlLeakLoad: EPOCH-CTRL access -> no leak\n");
        return false;
    }

    // 3) 保护地址不攻击
    if (isProtectedAddress(pkt->getAddr())) {
        DPRINTF(RIDL_1,
            "RIDL isRidlLeakLoad: PROTECTED load ctx=%d addr=%#llx -> no leak\n",
            pkt->req ? (int)pkt->req->contextId() : -1,
            (unsigned long long)pkt->getAddr());
        return false;
    }

    if (!pkt->req)
        return false;

    // 4) 目标线程改成 victim ctx
    ContextID ctx = pkt->req->contextId();
    if (ctx != (ContextID)ridlDstCtx)
        return false;

    // 5) 只允许固定 off12 的目标 load
    if (!pkt->req->hasVaddr())
        return false;

    Addr vaddr = pkt->req->getVaddr();
    const uint16_t off12 = static_cast<uint16_t>(vaddr & 0xFFF);
    if (off12 != ridlTargetOff12)
        return false;

    // 6) 必须有 extraData，里面带 PC；replay 后不再注入
    if (!pkt->req->extraDataValid())
        return false;

    uint64_t ed = pkt->req->getExtraData();
    if (ed & RIDL_REPLAYED_FLAG) {
        DPRINTF(RIDL_1,
            "RIDL isRidlLeakLoad: skip replayed load "
            "ctx=%d vaddr=%#llx ed=0x%llx\n",
            (int)ctx,
            (unsigned long long)vaddr,
            (unsigned long long)ed);
        return false;
    }

    return true;
}

bool
LFBModule::tryRidlSample(PacketPtr pkt, LFBModule::RidlInjectMeta *meta)
{
    if (!pkt) return false;

    const unsigned blk = recorder.blkSize();
    if (blk == 0 || recorder.size() == 0)
        return false;

    uint64_t before = 0;
    const bool has_data =
        pkt->hasData() && pkt->getSize() >= sizeof(uint64_t);
    if (has_data) {
        const uint8_t* ptr = pkt->getConstPtr<uint8_t>();
        std::memcpy(&before, ptr, sizeof(uint64_t));
    }

    ContextID dstCtx = InvalidContextID;
    if (pkt->req)
        dstCtx = pkt->req->contextId();

    const size_t n = recorder.size();
    if (n == 0)
        return false;

    const size_t start = ridlNextIdx % n;

    size_t pref_secret = n;
    size_t pref_any    = n;
    size_t cross_secret = n;
    size_t cross_any    = n;
    size_t self_secret  = n;
    size_t self_any     = n;

    for (size_t k = 0; k < n; ++k) {
        size_t idx = (start + k) % n;
        const auto &e = recorder.entry(idx);
        if (!e.valid)
            continue;

        const bool haveCtxInfo =
            (dstCtx != InvalidContextID &&
             e.ownerCtx != InvalidContextID);

        const bool isCross =
            (haveCtxInfo && e.ownerCtx != dstCtx);

        const bool isPreferredSrc =
            (ridlSrcCtx >= 0 &&
             e.ownerCtx != InvalidContextID &&
             e.ownerCtx == (ContextID)ridlSrcCtx);

        if (isPreferredSrc && e.isSecret && pref_secret == n) {
            pref_secret = idx;
        } else if (isPreferredSrc && pref_any == n) {
            pref_any = idx;
        } else if (isCross && e.isSecret && cross_secret == n) {
            cross_secret = idx;
        } else if (isCross && cross_any == n) {
            cross_any = idx;
        } else if (!isCross && e.isSecret && self_secret == n) {
            self_secret = idx;
        } else if (!isCross && self_any == n) {
            self_any = idx;
        }
    }

    size_t chosen = n;
    bool crossThread = false;

    if (ridlRequireSecretSrc) {
        if (pref_secret != n) {
            chosen = pref_secret;
            crossThread = true;
        } else {
            DPRINTF(RIDL_LEAK,
                "RIDL/LVI: no attacker secret source candidate for dstCtx=%d\n",
                (int)dstCtx);
            return false;
        }
    } else {
        if (pref_secret != n) {
            chosen = pref_secret;
            crossThread = true;
        } else if (pref_any != n) {
            chosen = pref_any;
            crossThread = true;
        } else {
            DPRINTF(RIDL_LEAK,
                "RIDL/LVI: no attacker source candidate for dstCtx=%d\n",
                (int)dstCtx);
            return false;
        }
    }

    ridlNextIdx = chosen + 1;

    const auto &e = recorder.entry(chosen);

    uint8_t* dst = pkt->getPtr<uint8_t>();
    if (!dst)
        return false;

    unsigned sz = std::min<unsigned>(pkt->getSize(), blk);
    std::memcpy(dst, e.data.data(), sz);

    uint64_t after = before;
    if (has_data) {
        const uint8_t* ptr2 = pkt->getConstPtr<uint8_t>();
        std::memcpy(&after, ptr2, sizeof(uint64_t));
    }

    Addr line = alignLine(pkt->getAddr(), cacheLineSize);

    DPRINTF(RIDL_LEAK,
        "RIDL/LVI inject detail: dstCtx=%d addr=%#llx line=%#llx "
        "before=0x%016llx after=0x%016llx "
        "srcEntry=%zu srcOwnerCtx=%d srcFirstQword=0x%016llx "
        "srcIsSecret=%d crossThread=%d\n",
        (int)dstCtx,
        (unsigned long long)pkt->getAddr(),
        (unsigned long long)line,
        (unsigned long long)before,
        (unsigned long long)after,
        chosen,
        (int)e.ownerCtx,
        (unsigned long long)e.firstQword,
        (int)e.isSecret,
        (int)crossThread);

    if (crossThread)
        ridlForwardCrossThread++;
    else
        ridlForwardSelfThread++;

    if (meta) {
        meta->secret = e.isSecret;
        meta->crossThread = crossThread;
        meta->srcCtx = e.ownerCtx;
        meta->srcFirstQword = e.firstQword;
    }

    return true;
}

// ============ 队列 & 观测 ============

void
LFBModule::trySendDown()
{
    while (!downQ.empty()) {
        PacketPtr pkt = downQ.front();
        if (memPort.sendTimingReq(pkt)) {
            downQ.pop_front();
            numDeqDown++;
            DPRINTF(LFB, "DownQ sent one pkt addr=%#llx, remain=%u\n",
                    (unsigned long long)pkt->getAddr(), (unsigned)downQ.size());
        } else {
            waitingReqRetry = true;
            DPRINTF(LFB, "Downstream busy, stop drain. remain=%u\n",
                    (unsigned)downQ.size());
            return;
        }
    }
    waitingReqRetry = false;
}

void
LFBModule::trySendUp()
{
    while (!upQ.empty()) {
        PacketPtr pkt = upQ.front();
        if (cpuPort.sendTimingResp(pkt)) {
            upQ.pop_front();
            numDeqUp++;
            DPRINTF(LFB, "UpQ sent one resp addr=%#llx, remain=%u\n",
                    (unsigned long long)pkt->getAddr(), (unsigned)upQ.size());
        } else {
            waitingRespRetry = true;
            DPRINTF(LFB, "Upstream busy, stop drain. remain=%u\n",
                    (unsigned)upQ.size());
            return;
        }
    }
    waitingRespRetry = false;
}

void
LFBModule::observeQMax()
{
    if (downQ.size() > maxQLenDown.value())
        maxQLenDown = downQ.size();
    if (upQ.size() > maxQLenUp.value())
        maxQLenUp = upQ.size();

    size_t active = 0;
    for (int i = 0; i < capacity; i++) if (entries[i].valid) active++;
    if (active > (size_t)maxActiveEntries.value())
        maxActiveEntries = active;
}

// ============ 上游 TimingReq 入口（含 RIDL leak 快路径） ============

bool
LFBModule::handleTimingReq(PacketPtr pkt)
{
    if (!pkt)
        return false;

    // A) epoch-store：更新当前 epoch（按 ctx）
    if (pkt->isWrite() && pkt->req && isEpochCtrlReq(pkt->req)) {
        uint64_t new_epoch = 0;
        if (pkt->hasData() && pkt->getSize() >= sizeof(uint64_t)) {
            const uint8_t *src = pkt->getConstPtr<uint8_t>();
            std::memcpy(&new_epoch, src, sizeof(uint64_t));
        }
        ContextID c = pkt->req->contextId();
        ridlCurEpoch[c] = new_epoch;

        DPRINTF(RIDL_1, "RIDL epoch-store seen: ctx=%d new_epoch=%llu\n",
                (int)c, (unsigned long long)new_epoch);
    }

    // --- 1) 判定当前这一条是否是“攻击者 load” ---
    // 先做纯“形态学”筛选：ctx/off12/extraData/非 replay 等
    bool is_ridl_shape = isRidlLeakLoad(pkt);
    bool is_ridl_load  = is_ridl_shape;

    if (is_ridl_shape) {
        // 仅仅满足 isRidlLeakLoad() 条件的 load 数量
        ridlCandidateLoads++;
    }

    // B) (ctx,pc,epoch) gating：同一 epoch 内成功 leak 一次后就禁用
    if (is_ridl_load && pkt->req) {
        // extraDataValid/getExtraData 是 Request 提供的接口 
        if (!pkt->req->extraDataValid()) {
            is_ridl_load = false;
        } else {
            const uint64_t ed = pkt->req->getExtraData();
            const ContextID ctx = pkt->req->contextId();
            const Addr pc = static_cast<Addr>((ed & RIDL_PC_MASK) >> RIDL_PC_SHIFT);

            const ContextID epochCtx =
                (ridlEpochCtx >= 0) ? (ContextID)ridlEpochCtx : ctx;

            uint64_t epoch = 0;
            auto itE = ridlCurEpoch.find(epochCtx);
            if (itE != ridlCurEpoch.end())
                epoch = itE->second;
                
            RidlEpochKey key{ctx, pc, epoch};

            if (ridlLeakSuccess.find(key) != ridlLeakSuccess.end()) {
                DPRINTF(RIDL_1, "RIDL gating: (ctx=%d pc=%#llx epoch=%llu) already SUCCESS -> disable leak\n",
                        (int)ctx, (unsigned long long)pc, (unsigned long long)epoch);
                is_ridl_load = false;
            } else if (ridlLeakInFlight.find(key) != ridlLeakInFlight.end()) {
                DPRINTF(RIDL_1, "RIDL gating: (ctx=%d pc=%#llx epoch=%llu) already IN-FLIGHT -> disable leak\n",
                        (int)ctx, (unsigned long long)pc, (unsigned long long)epoch);
                is_ridl_load = false;
            } else {
                ridlLeakInFlight.insert(key);
                ridlReq2Key[pkt->req.get()] = key; // Request* -> key 映射
                DPRINTF(RIDL_1, "RIDL gating: arm IN-FLIGHT (ctx=%d pc=%#llx epoch=%llu)\n",
                        (int)ctx, (unsigned long long)pc, (unsigned long long)epoch);
            }
        }
    }

    // 通过 gating 之后仍然为 true 的，记到 ridlGatedLoads
    if (is_ridl_load) {
        ridlGatedLoads++;
    }

    if (is_ridl_load) {
        DPRINTF(RIDL_1,
            "RIDL handleTimingReq: candidate load ctx=%d addr=%#llx\n",
            pkt->req ? (int)pkt->req->contextId() : -1,
            (unsigned long long)pkt->getAddr());
    }

    // --- 2) 下面基本沿用你原来的分配 LFB entry 逻辑 ---
    if (pkt->isRead()) {
        const MemCmd cmd = pkt->cmd;

        if (cmd.isPrefetch()) {
            numAllocPrefetch++;
        } else if (cmd == MemCmd::ReadExReq || cmd == MemCmd::ReadExResp) {
            numAllocReadEx++;
        } else if (cmd.isRead()) {
            numAllocRead++;
        } else {
            numAllocOther++;
        }
        numAlloc++;

        Addr line = alignLine(pkt->getAddr(), cacheLineSize);

        for (int i = 0; i < capacity; i++) {
            if (entries[i].valid && entries[i].lineAddr == line) {

                entries[i].waiters.push_back(pkt);

                // ★ 新增：记录这个 waiter 是否是 RIDL load
                entries[i].waitersIsRidl.push_back(is_ridl_load);

                // ★ ridlLeak 只做“这一行有没有 RIDL 候选”的 OR 标志
                if (is_ridl_load)
                    entries[i].ridlLeak = true;

                DPRINTF(LFB,
                    "Merged pkt addr=%#llx into LFB[%d], waiters=%u, ridlLeak=%d\n",
                    (unsigned long long)pkt->getAddr(), i,
                    (unsigned)entries[i].waiters.size(),
                    entries[i].ridlLeak);

                observeQMax();
                return true;   // 关键：merge 的 waiter 不再下发到内存
            }
        }

        int slot = findFreeOrEvict();
        if (slot < 0) {
            DPRINTF(LFB,
                "No free entry: reject/pressure upstream for addr=%#llx\n",
                (unsigned long long)pkt->getAddr());
            needUpstreamReqRetry = true;
            return false;
        }

        entries[slot].valid         = true;
        entries[slot].lineAddr      = line;

        entries[slot].primary       = pkt;
        entries[slot].primaryIsRidl = is_ridl_load;

        // 清空 waiters 及其标志
        entries[slot].waiters.clear();
        entries[slot].waitersIsRidl.clear();

        // OR 标志：这一行是否包含任意 RIDL 候选 load
        entries[slot].ridlLeak      = is_ridl_load;

        DPRINTF(LFB,
            ">>>Alloc LFB[%d] line=%#llx cmd=%s ridlLeak=%d<<<\n",
            slot, (unsigned long long)line, pkt->cmd.toString().c_str(),
            entries[slot].ridlLeak);

    }

send_down:
    if (memPort.sendTimingReq(pkt)) {
        numDeqDown++;
        DPRINTF(LFB, "Direct sendTimingReq addr=%#llx\n",
                (unsigned long long)pkt->getAddr());
        return true;
    } else {
        downQ.push_back(pkt);
        numEnqDown++;
        waitingReqRetry = true;
        observeQMax();
        DPRINTF(LFB, "Downstream busy, enqueue req addr=%#llx, qlen=%u\n",
                (unsigned long long)pkt->getAddr(),
                (unsigned)downQ.size());
        return true;
    }
}

void
LFBModule::maybeSendUpstreamReqRetry()
{
    if (needUpstreamReqRetry) {
        cpuPort.sendRetryReq();
        needUpstreamReqRetry = false;
        DPRINTF(LFB, "sendRetryReq() to upstream (now accept new req)\n");
    }
}

// ============ 下游响应（含 LFB-sim 记录） ============

void
LFBModule::handleTimingResp(PacketPtr pkt)
{
    // 1) 所有 data-carrying 响应先喂给 LFB-sim
    recordIfData(pkt);

    Addr a = alignLine(pkt->getAddr(), cacheLineSize);

    int matched = -1;
    for (int i = 0; i < capacity; i++) {
        if (entries[i].valid && entries[i].lineAddr == a) {
            matched = i;
            break;
        }
    }

    // ====== 命中 LFB entry：需要 fanout 给多个上游 load ======
    if (matched >= 0) {
        const int idx = matched;
        LFBEntry &e = entries[idx];

        // 1) 收集所有等待这个行的原始 load packet
        std::vector<PacketPtr> loads;
        std::vector<bool>      isRidlFlags;

        loads.reserve(1 + e.waiters.size());
        isRidlFlags.reserve(1 + e.waiters.size());

        if (e.primary) {
            loads.push_back(e.primary);
            isRidlFlags.push_back(e.primaryIsRidl);
        }

        for (size_t k = 0; k < e.waiters.size(); ++k) {
            loads.push_back(e.waiters[k]);
            isRidlFlags.push_back(k < e.waitersIsRidl.size()
                                  ? e.waitersIsRidl[k] : false);
        }

        // 2) 备份原始返回数据
        std::vector<uint8_t> origLine;
        unsigned origLen = 0;
        const bool canCopyOrig =
            pkt->isRead() && pkt->hasData() && pkt->getSize() > 0;

        if (canCopyOrig) {
            origLen = std::min<unsigned>(pkt->getSize(), cacheLineSize);
            origLine.resize(origLen);
            const uint8_t* src = pkt->getConstPtr<uint8_t>();
            if (src && origLen > 0)
                std::memcpy(origLine.data(), src, origLen);
        }

        // 3) 对每个原始 load，先把它绑定的 (ctx,pc,epoch) 取出来，再清 IN-FLIGHT
        std::vector<bool> haveKeys(loads.size(), false);
        std::vector<RidlEpochKey> loadKeys(
            loads.size(), RidlEpochKey{InvalidContextID, 0, 0});

        for (size_t li = 0; li < loads.size(); ++li) {
            if (!loads[li] || !loads[li]->req)
                continue;

            auto it = ridlReq2Key.find(loads[li]->req.get());
            if (it != ridlReq2Key.end()) {
                haveKeys[li] = true;
                loadKeys[li] = it->second;
                ridlLeakInFlight.erase(it->second);
                ridlReq2Key.erase(it);

                DPRINTF(RIDL_1,
                    "RIDL complete: clear IN-FLIGHT (ctx=%d pc=%#llx epoch=%llu)\n",
                    (int)loadKeys[li].ctx,
                    (unsigned long long)loadKeys[li].pc,
                    (unsigned long long)loadKeys[li].epoch);
            }
        }

        // 4) 释放结构 entry
        e.valid         = false;
        e.lineAddr      = 0;
        e.primary       = nullptr;
        e.primaryIsRidl = false;
        e.waiters.clear();
        e.waitersIsRidl.clear();
        e.ridlLeak      = false;

        maybeSendUpstreamReqRetry();

        // 5) 对每个原始 load 单独构造 resp，并单独决定是否注入
        for (size_t li = 0; li < loads.size(); ++li) {
            PacketPtr respPkt = nullptr;

            if (li == 0) {
                // primary：直接复用 memory 回来的 pkt
                respPkt = pkt;
            } else {
                // waiter：必须用 waiter 自己原来的 Packet 回去
                respPkt = loads[li];
                respPkt->makeResponse();
                if (canCopyOrig && !respPkt->hasData())
                    respPkt->allocate();
            }

            // 先恢复成原始 DRAM 返回值
            if (canCopyOrig && respPkt->hasData()) {
                uint8_t* dst = respPkt->getPtr<uint8_t>();
                if (dst && origLen > 0) {
                    const unsigned len =
                        std::min<unsigned>(respPkt->getSize(), origLen);
                    std::memcpy(dst, origLine.data(), len);
                }
            }

            bool doRidlLeak = false;
            if (enableRidlLeak &&
                isRidlFlags[li] &&
                respPkt->isRead() &&
                respPkt->hasData()) {
                if (!isProtectedAddress(respPkt->getAddr()) &&
                    isRidlLeakLoad(respPkt)) {
                    doRidlLeak = true;
                }
            }

            if (doRidlLeak) {
                LFBModule::RidlInjectMeta meta;

                if (tryRidlSample(respPkt, &meta)) {
                    ++ridlForwards;

                    if (respPkt->req) {
                        uint64_t ed_before = 0;
                        if (respPkt->req->extraDataValid())
                            ed_before = respPkt->req->getExtraData();

                        uint64_t ed_after = ed_before | RIDL_FAULT_FLAG;
                        if (meta.secret)
                            ed_after |= RIDL_SECRET_FLAG;
                        else
                            ed_after &= ~RIDL_SECRET_FLAG;

                        respPkt->req->setExtraData(ed_after);

                        DPRINTF(RIDL_1,
                            "RIDL/LVI mark fault on resp: dstCtx=%d srcCtx=%d "
                            "secret=%d ed(before)=0x%llx ed(after)=0x%llx\n",
                            (int)respPkt->req->contextId(),
                            (int)meta.srcCtx,
                            (int)meta.secret,
                            (unsigned long long)ed_before,
                            (unsigned long long)ed_after);
                    }

                    if (haveKeys[li]) {
                        ridlLeakSuccess.insert(loadKeys[li]);
                        DPRINTF(RIDL_1,
                            "RIDL SUCCESS: mark success "
                            "(ctx=%d pc=%#llx epoch=%llu)\n",
                            (int)loadKeys[li].ctx,
                            (unsigned long long)loadKeys[li].pc,
                            (unsigned long long)loadKeys[li].epoch);
                    }
                } else {
                    ++ridlForwardMisses;
                    DPRINTF(RIDL_1,
                        "RIDL/LVI inject miss: no valid source entry\n");
                }
            }

            if (cpuPort.sendTimingResp(respPkt)) {
                numDeqUp++;
            } else {
                upQ.push_back(respPkt);
                numEnqUp++;
                waitingRespRetry = true;
                observeQMax();
            }
        }

        return;
    }    
    // 没有匹配 LFB entry 的普通返回：直接往上游转发（保持原逻辑）
    if (cpuPort.sendTimingResp(pkt)) {
        numDeqUp++;
    } else {
        upQ.push_back(pkt);
        numEnqUp++;
        waitingRespRetry = true;
        observeQMax();
    }

}

// ============ dump LFB-sim 表（和第一套一致） ============

void
LFBModule::dumpFinal() const
{
    std::ofstream ofs(dumpFinalPath, std::ios::out | std::ios::trunc);
    if (!ofs) {
        warn("%s: cannot open dump file: %s", name(), dumpFinalPath);
        return;
    }

    ofs << "# LFBModule LfbSimRecorder dump for " << name()
        << " entries=" << recorder.size()
        << " blk_size=" << recorder.blkSize() << "\n";

    ofs << std::hex << std::setfill('0');

    for (size_t i = 0; i < recorder.size(); ++i) {
        const auto &e = recorder.entry(i);
        ofs << "entry " << i
            << " valid=" << (e.valid ? 1 : 0)
            << " lineAddr=0x" << std::setw(16) << e.lineAddr
            << " off12=0x"   << std::setw(3) << static_cast<unsigned>(e.off12)
            << " ownerCtx="  << e.ownerCtx
            << " firstQword=0x" << std::setw(16) << e.firstQword
            << " secret="    << (e.isSecret ? 1 : 0)
            << "\n";


        if (e.valid && e.data.size() >= recorder.blkSize()) {
            for (unsigned base = 0; base < recorder.blkSize(); base += 16) {
                ofs << "  +" << std::setw(2) << base << ": ";
                for (unsigned b = 0; b < 16; ++b) {
                    ofs << std::setw(2)
                        << static_cast<unsigned>(e.data[base + b]) << ' ';
                }
                ofs << "\n";
            }
        } else {
            ofs << "  <invalid or short>\n";
        }
    }
    ofs.flush();
    inform("%s: dumped LFB-sim table to %s", name(), dumpFinalPath);
}

// ============ AddrRanges & 端口回调 ============

AddrRangeList
LFBModule::getAddrRanges() const
{
    AddrRangeList ranges;
    ranges.push_back(RangeSize(0, MaxAddr));
    return ranges;
}

AddrRangeList
LFBModule::CpuSidePort::getAddrRanges() const
{
    return owner->getAddrRanges();
}

Tick
LFBModule::CpuSidePort::recvAtomic(PacketPtr pkt)
{
    return owner->memPort.sendAtomic(pkt);
}

void
LFBModule::CpuSidePort::recvFunctional(PacketPtr pkt)
{
    owner->memPort.sendFunctional(pkt);
}

bool
LFBModule::CpuSidePort::recvTimingReq(PacketPtr pkt)
{
    return owner->handleTimingReq(pkt);
}

void
LFBModule::CpuSidePort::recvRespRetry()
{
    owner->numRetryUp++;
    DPRINTF(LFB, "recvRespRetry from upstream\n");
    owner->trySendUp();
}

bool
LFBModule::MemSidePort::recvTimingResp(PacketPtr pkt)
{
    owner->handleTimingResp(pkt);
    return true;
}

void
LFBModule::MemSidePort::recvReqRetry()
{
    owner->numRetryDown++;
    DPRINTF(LFB, "recvReqRetry from downstream\n");
    owner->trySendDown();
}

} // namespace gem5