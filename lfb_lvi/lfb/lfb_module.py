# /home/dangbh/Desktop/lfb_lvi/lfb/lfb_module.py
from m5.params import *
from m5.proxy import *
from m5.SimObject import SimObject

class LFBModule(SimObject):
    type = 'LFBModule'
    cxx_header = "/home/dangbh/Desktop/lfb_lvi/lfb/lfb_module.hh"
    cxx_class  = "gem5::LFBModule"

    cpuPort = SlavePort("CPU side port, accepts requests")
    memPort = MasterPort("Memory side port, forwards to memory")

    # 真实 LFB 容量 + 行大小
    capacity      = Param.Int(8,    "Number of entries in LFB (structural capacity)")
    cacheLineSize = Param.Unsigned(64, "Cache line size (bytes) used for line alignment")

    # shadow LFB-sim 记录器（第一套测量功能）
    lfbSimEntries    = Param.Unsigned(256, "Number of entries in LFB-sim recorder table")
    useOff12Filter   = Param.Bool(False,  "Enable off12 capture filter in LFB-sim recorder")
    captureOff12Mask = Param.Unsigned(0xFFF, "Mask for off12 capture filter")
    captureOff12Value= Param.Unsigned(0, "Value to match after mask, valid if filter enabled")
    sampleN          = Param.Unsigned(1, "Capture 1 of every N matching responses")
    dumpFinalPath    = Param.String("", "If non-empty, dump LFB-sim table to this file at simulation exit")

    # RIDL 风格数据转发路径控制：
    #   - enableRidlLeak  : 总开关
    #   - ridlForwardMode : 目前支持 "roundrobin" / "first"，控制从 LFB-sim 选哪个 entry（目前实现等价于 roundrobin）
    enableRidlLeak   = Param.Bool(False, "Enable RIDL-style LFB data forwarding path")
    ridlForwardMode  = Param.String("roundrobin", "RIDL forward selection mode: 'roundrobin' or 'first'")

    # LVI experiment knobs
    ridlDstCtx       = Param.Int(1, "Victim context ID whose load will be injected")
    ridlSrcCtx       = Param.Int(0, "Preferred attacker context ID as injection source")
    ridlEpochCtx     = Param.Int(0, "Context ID whose epoch_store defines attack rounds")
    ridlTargetOff12  = Param.Unsigned(0x80, "Only loads with this page offset are LVI targets")
    ridlRequireSecretSrc = Param.Bool(True, "Require chosen source line to be secret-like")