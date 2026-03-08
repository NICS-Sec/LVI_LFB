from m5.objects import *
import m5
import os
import argparse
from cache import L1DCache

S27_PIO_PADDR  = 0x80000000
S27_MMIO_VADDR = 0x60000000
S27_MMIO_SIZE  = 0x1000


def must_exist(path: str) -> str:
    ap = os.path.abspath(path)
    if not os.path.isfile(ap):
        raise FileNotFoundError(ap)
    return ap


parser = argparse.ArgumentParser(description="Run attacker->victim LVI-to-s27 SMT experiment.")
parser.add_argument(
    "--binary",
    type=str,
    default="/home/dangbh/Desktop/lfb_lvi/prog/s27_lvi_prog",
)
parser.add_argument(
    "--enable-ridl-leak",
    type=int,
    choices=[0, 1],
    default=1,
)
parser.add_argument(
    "--max-ticks",
    type=int,
    default=20_000_000_000,
)
args = parser.parse_args()

binary = must_exist(args.binary)

system = System()
system.multi_thread = True
system.clk_domain = SrcClockDomain(clock='2GHz', voltage_domain=VoltageDomain())
system.mem_mode = 'timing'
system.mem_ranges = [AddrRange('1GB')]

system.membus = SystemXBar()

system.cpu = DerivO3CPU()
system.cpu.numThreads = 2

system.l1d = L1DCache()
system.l1d.connectCPU(system.cpu)

system.lfb = LFBModule(
    capacity=4,
    cacheLineSize=64,
    lfbSimEntries=128,
    useOff12Filter=False,
    captureOff12Mask=0xFFF,
    captureOff12Value=0,
    sampleN=1,
    dumpFinalPath=os.path.join(m5.options.outdir, "lfb_dump.txt"),
    enableRidlLeak=bool(args.enable_ridl_leak),
    ridlForwardMode="roundrobin",
    ridlDstCtx=1,
    ridlSrcCtx=0,
    ridlEpochCtx=0,
    ridlTargetOff12=0x80,
    ridlRequireSecretSrc=True,
)

system.l1d.mem_side = system.lfb.cpuPort

system.lfb_bridge = Bridge()
system.lfb_bridge.req_size = 8
system.lfb_bridge.resp_size = 8
system.lfb_bridge.delay = '10ns'

system.lfb.memPort = system.lfb_bridge.cpu_side_port
system.lfb_bridge.mem_side_port = system.membus.cpu_side_ports

system.cpu.icache_port = system.membus.cpu_side_ports
system.system_port = system.membus.cpu_side_ports

system.mem_ctrl = SimpleMemory(latency='60ns', bandwidth='16GB/s')
system.mem_ctrl.range = system.mem_ranges[0]
system.mem_ctrl.port = system.membus.mem_side_ports

system.s27 = S27LockedDevice(
    pio_addr=S27_PIO_PADDR,
    pio_latency="1ns",
)
system.s27.pio = system.membus.mem_side_ports

# Process 保持为普通局部变量
procA = Process()
procA.executable = binary
procA.cmd = [binary, "A"]
procA.cwd = os.getcwd()
procA.pid = 100

procB = Process()
procB.executable = binary
procB.cmd = [binary, "B"]
procB.cwd = os.getcwd()
procB.pid = 101

system.workload = SEWorkload.init_compatible(binary)

# 先绑定 workload，再 createThreads
system.cpu.workload = [procA, procB]

system.cpu.smtFetchPolicy = "RoundRobin"
system.cpu.smtNumFetchingThreads = 2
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

# 关键：map 必须放在 instantiate 之后
procB.map(S27_MMIO_VADDR, S27_PIO_PADDR, S27_MMIO_SIZE, False)

print("=== Begin simulation ===")
print(f"binary={binary}")
print(f"enableRidlLeak={args.enable_ridl_leak}")
print("ctx0=attacker, ctx1=victim")
print(f"S27_MMIO_VADDR=0x{S27_MMIO_VADDR:x} -> S27_PIO_PADDR=0x{S27_PIO_PADDR:x}")
print("victim final-round key load off12=0x80")

exit_event = m5.simulate(args.max_ticks)
print(f"Exit @ tick {m5.curTick()} because {exit_event.getCause()}")