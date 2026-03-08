# /home/dangbh/gem5-LFBbyDBH/configs/example/run_c17_6key.py
'''
build/X86/gem5.opt configs/example/run_c17_6key.py --cmd=/home/wangjf/logging/gem5_ext/programs/c17_6key_test/c17_6k
ey_test
'''

#!/usr/bin/env python3
"""
Minimal gem5 configuration for the C17 MMIO accelerator
"""

import argparse
import os
import sys

import m5
from m5.objects import *

# ------------------------------------------------------------
#  命令行参数
# ------------------------------------------------------------
parser = argparse.ArgumentParser()
parser.add_argument(
    "--cmd",
    type=str,
    default="",  # 允许留空→用默认 c17_test
    help="Path to the C17 test binary (ELF)",
)
args = parser.parse_args()

# ------------------------------------------------------------
#  系统顶层
# ------------------------------------------------------------
system = System()
system.clk_domain = SrcClockDomain(
    clock="1GHz", voltage_domain=VoltageDomain()
)
system.mem_mode = "timing"
system.mem_ranges = [
    AddrRange(0x00000000, size="512MB"),  # 普通主存
    AddrRange(0x80010000, size="64kB"),  # MMIO for C17
]
# ------------------------------------------------------------
#  总线
# ------------------------------------------------------------
system.membus = SystemXBar()
# system.iobus = IOXBar()

# ------------------------------------------------------------
#  CPU
# ------------------------------------------------------------
system.cpu = TimingSimpleCPU()
"""
system.cpu.icache_port = system.membus.cpu_side_ports
system.cpu.dcache_port = system.membus.cpu_side_ports
"""
# ------------------------------------------------------------
#  L1 Cache
# ------------------------------------------------------------

# ✅ 打印所有 Python 模块查找路径
print("=== sys.path ===")
for i, path in enumerate(sys.path):
    print(f"{i}: {path}")
print("================")

# ---------- 把 <gem5>/configs 加入搜索路径 ----------
# 当前脚本: <gem5>/configs/example/run_c17.py
config_root = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
if config_root not in sys.path:
    sys.path.insert(0, config_root)

print("=== config_root ===")
print(config_root)


from common.Caches import (
    L1_DCache,
    L1_ICache,
)

system.cpu.icache = L1_ICache(size="32kB")
system.cpu.dcache = L1_DCache(size="32kB")

# ① CPU 端
system.cpu.icache.cpu_side = system.cpu.icache_port
system.cpu.dcache.cpu_side = system.cpu.dcache_port

# ② 总线端
system.cpu.icache.mem_side = system.membus.cpu_side_ports
system.cpu.dcache.mem_side = system.membus.cpu_side_ports
# --------------------------------


# ★ 必须创建并连接中断控制器（X86 SE‑mode） ----------
system.cpu.createInterruptController()
# 0 号线程
system.cpu.interrupts[0].pio = system.membus.mem_side_ports
system.cpu.interrupts[0].int_requestor = system.membus.cpu_side_ports
system.cpu.interrupts[0].int_responder = system.membus.mem_side_ports
# ------------------------------------------------------------

# ------------------------------------------------------------
#  自定义 C17 设备
# ------------------------------------------------------------
system.c17 = C17_6keyDevice(pio_addr=0x80010000)
system.c17.pio = system.membus.mem_side_ports


# ------------------------------------------------------------
#  内存控制器
# ------------------------------------------------------------
system.mem_ctrl = MemCtrl()
system.mem_ctrl.dram = DDR3_1600_8x8()
system.mem_ctrl.dram.range = system.mem_ranges[0]
system.mem_ctrl.port = system.membus.mem_side_ports


# ------------------------------------------------------------
#  应用进程 & Workload
# ------------------------------------------------------------
# 如果没有显式 --cmd，就用脚本相对路径下的 c17_test
thispath = os.path.dirname(os.path.realpath(__file__))
default_bin = os.path.abspath(
    os.path.join(
        thispath,
        "../../../",  # configs/ ← 回到 gem5 根
        "gem5_ext/programs/c17_6key_test/c17_6key_test",
    )
)
# test
binary = os.path.abspath(os.path.expanduser(args.cmd or default_bin))
if not os.path.isfile(binary):
    m5.fatal(f"ELF binary '{binary}' not found")

# SE workload
system.workload = SEWorkload.init_compatible(binary)

process = Process()
process.cmd = [binary]  # argv[0] = ELF
# 给 SE 进程声明一个 MMIO 区域，权限 RW

system.cpu.workload = process
system.cpu.createThreads()

# ------------------------------------------------------------
#  启动仿真
# ------------------------------------------------------------
root = Root(full_system=False, system=system)
print(f"C17_6key pio_addr seen by config = 0x{int(system.c17.pio_addr):x}")
m5.instantiate()


ok = process.map(0x80010000, 0x80010000, 0x10000, False)
if not ok:
    m5.fatal("MMIO map() failed")


print("=====  Start simulation  =====")
exit_event = m5.simulate()
print(
    f"=====  Exit @ tick {m5.curTick()} because {exit_event.getCause()} ====="
)
