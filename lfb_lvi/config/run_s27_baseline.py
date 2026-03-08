# /home/dangbh/Desktop/lfb_lvi/config/run_s27_baseline.py
from m5.objects import *
import argparse
import os
import m5
from cache import L1DCache

S27_PIO_PADDR  = 0x80000000
S27_MMIO_VADDR = 0x60000000
S27_MMIO_SIZE  = 0x1000

def must_exist(path: str) -> str:
    ap = os.path.abspath(path)
    if not os.path.isfile(ap):
        raise FileNotFoundError(ap)
    return ap

def make_proc(path: str, pid: int) -> Process:
    p = Process()
    p.executable = path
    p.cmd = [path]
    p.pid = pid
    return p

parser = argparse.ArgumentParser(description="Run s27_locked baseline with/without SMT on LFB platform.")
parser.add_argument("--mode", choices=["single", "smt"], default="single")
parser.add_argument(
    "--victim-bin",
    type=str,
    default="/home/dangbh/gem5_ext/programs/s27_locked_test/s27_locked_test",
)
parser.add_argument(
    "--idle-bin",
    type=str,
    default="/home/dangbh/Desktop/lfb_lvi/prog/idle_thread",
)
parser.add_argument(
    "--enable-ridl-leak",
    type=int,
    choices=[0, 1],
    default=0,
)
args = parser.parse_args()

victim_bin = must_exist(args.victim_bin)
idle_bin = must_exist(args.idle_bin) if args.mode == "smt" else None

system = System()
system.multi_thread = (args.mode == "smt")
system.clk_domain = SrcClockDomain(clock="2GHz", voltage_domain=VoltageDomain())
system.mem_mode = "timing"
system.mem_ranges = [AddrRange("1GB")]

system.membus = SystemXBar()

# CPU
system.cpu = DerivO3CPU()
system.cpu.numThreads = 2 if args.mode == "smt" else 1

# L1D
system.l1d = L1DCache()
system.l1d.connectCPU(system.cpu)

# LFB
system.lfb = LFBModule(
    capacity=4,
    cacheLineSize=64,
    lfbSimEntries=64,
    useOff12Filter=False,
    captureOff12Mask=0xFFF,
    captureOff12Value=0,
    sampleN=1,
    dumpFinalPath=os.path.join(m5.options.outdir, "lfb_dump.txt"),
    enableRidlLeak=bool(args.enable_ridl_leak),
    ridlForwardMode="roundrobin",
)

system.l1d.mem_side = system.lfb.cpuPort

# Bridge
system.lfb_bridge = Bridge()
system.lfb_bridge.req_size = 8
system.lfb_bridge.resp_size = 8
system.lfb_bridge.delay = "10ns"

system.lfb.memPort = system.lfb_bridge.cpu_side_port
system.lfb_bridge.mem_side_port = system.membus.cpu_side_ports

# icache
system.cpu.icache_port = system.membus.cpu_side_ports

# system port
system.system_port = system.membus.cpu_side_ports

# Memory
system.mem_ctrl = SimpleMemory(latency="60ns", bandwidth="16GB/s")
system.mem_ctrl.range = system.mem_ranges[0]
system.mem_ctrl.port = system.membus.mem_side_ports

# S27 locked device (PIO)
system.s27 = S27LockedDevice(
    pio_addr=S27_PIO_PADDR,
    pio_latency="1ns",
)
system.s27.pio = system.membus.mem_side_ports

# workload
victim = make_proc(victim_bin, 100)

if args.mode == "single":
    processes = [victim]
    cpu_workload = victim
else:
    idle = make_proc(idle_bin, 99)
    processes = [idle, victim]
    cpu_workload = processes

system.workload = SEWorkload.init_compatible(victim_bin)
system.cpu.workload = cpu_workload

# SMT params
if args.mode == "smt":
    system.cpu.smtFetchPolicy = "RoundRobin"
    system.cpu.smtNumFetchingThreads = len(processes)
    system.cpu.smtCommitPolicy = "RoundRobin"

system.cpu.createThreads()
system.cpu.createInterruptController()

for tid in range(system.cpu.numThreads):
    ic = system.cpu.interrupts[tid]
    ic.pio = system.membus.mem_side_ports
    ic.int_requestor = system.membus.cpu_side_ports
    ic.int_responder = system.membus.mem_side_ports

root = Root(full_system=False, system=system)
m5.instantiate()

# 关键：对“原始 Process 对象”调用 map()，不要对 cpu.workload 调
if args.mode == "single":
    victim.map(S27_MMIO_VADDR, S27_PIO_PADDR, S27_MMIO_SIZE, False)
else:
    victim.map(S27_MMIO_VADDR, S27_PIO_PADDR, S27_MMIO_SIZE, False)
    
print("=== Begin simulation ===")
print(f"mode={args.mode} enableRidlLeak={args.enable_ridl_leak}")
print(f"victim_bin={victim_bin}")
if idle_bin:
    print(f"idle_bin={idle_bin}")
print(f"S27_MMIO_VADDR=0x{S27_MMIO_VADDR:x} -> S27_PIO_PADDR=0x{S27_PIO_PADDR:x}")

exit_event = m5.simulate()
print(f"Exit @ tick {m5.curTick()} because {exit_event.getCause()}")