#!/usr/bin/env python3
"""
Minimal gem5 configuration for the SC adder
"""

import argparse
import os
import sys
import sys
sys.path.insert(0, '/home/dangbh/gem5/configs')
sys.path.insert(0, '/home/dangbh/gem5_ext/sc_ip/adder')  # 替换为 SC_Adder.py 所在的路径
from SC_Adder import SC_Adder
from SC_DeviceAdder import SC_DeviceAdder, SC_eDriver


import m5
from m5.objects import *

# ------------------------------------------------------------
#  命令行参数
# ------------------------------------------------------------
parser = argparse.ArgumentParser()
parser.add_argument(
    "--cmd",
    type=str,
    default="",  # 允许留空→用默认
    help="Path to the test binary (ELF)",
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
    AddrRange("256MB"),  # 普通主存
    AddrRange("256MB", "257MB"),  #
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

# ---------- 把 <gem5>/configs 加入搜索路径 ----------
config_root = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
if config_root not in sys.path:
    sys.path.insert(0, config_root)


from common.Caches import (
    L1_DCache,
    L1_ICache,
)

"""
"""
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
#  自定义 SC_adder 设备
# ------------------------------------------------------------
print("before adder")
"""
"""
uut_adder = SC_Adder(latency=1)
system.adder_device = SC_DeviceAdder(
    adder=uut_adder,
    latency="1ns",
    dev_addr_range=system.mem_ranges[1],
)
system.adder_device.pio = system.membus.mem_side_ports

sc_vaddr = AddrRange("32MB", "33MB")
sc_driver = SC_eDriver(
    filename="adder_device",
    dev_paddr=system.mem_ranges[1].start,
    dev_size=sc_vaddr.size(),
)
# system.system_port = system.membus.cpu_side_ports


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
thispath = os.path.dirname(os.path.realpath(__file__))
default_bin = os.path.abspath(
    os.path.join(
        thispath,
        "../../../../",  # configs/ ← 回到 gem5 根
        "gem5_ext/programs/sc_adder_test/hello",
    )
)
# test
binary = os.path.abspath(os.path.expanduser(args.cmd or default_bin))
if not os.path.isfile(binary):
    m5.fatal(f"ELF binary '{binary}' not found")

# SE workload
system.workload = SEWorkload.init_compatible(binary)

process = Process()
process.executable = binary
process.drivers = [sc_driver]
process.cmd = [binary]  # argv[0] = ELF
# 给 SE 进程声明一个 MMIO 区域，权限 RW

system.cpu.workload = process
system.cpu.createThreads()

# ------------------------------------------------------------
#  启动仿真
# ------------------------------------------------------------
sc_kernel = SystemC_Kernel()
root = Root(full_system=False, system=system, sc_kernel=sc_kernel)
m5.instantiate()


print("=====  Start simulation  =====")
exit_event = m5.simulate()
print(
    f"=====  Exit @ tick {m5.curTick()} because {exit_event.getCause()} ====="
)
