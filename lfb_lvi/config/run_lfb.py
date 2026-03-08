from m5.objects import *
import m5, os, argparse
from cache import L1DCache

parser = argparse.ArgumentParser(description="Run attacker->victim LVI-on-LFB SMT experiment.")
parser.add_argument(
    "--binary",
    type=str,
    default="/home/dangbh/Desktop/lfb_lvi/prog/lfb_prog",
    help="Path to the attacker/victim shared binary."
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
    help="Stop simulation after this many ticks even if workloads do not exit."
)
args = parser.parse_args()

binary = os.path.abspath(args.binary)
if not os.path.isfile(binary):
    raise FileNotFoundError(f"Binary not found: {binary}")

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

    # LVI experiment knobs
    ridlDstCtx=1,          # victim
    ridlSrcCtx=0,          # attacker
    ridlEpochCtx=0,        # attack rounds controlled by attacker epoch_store
    ridlTargetOff12=0x80,  # target load page offset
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

processA = Process()
processA.cmd = [binary, "A"]
processA.pid = 100

processB = Process()
processB.cmd = [binary, "B"]
processB.pid = 101

processes = [processA, processB]

system.workload = SEWorkload.init_compatible(binary)
system.cpu.workload = processes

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

print("=== Begin simulation ===")
print(f"binary={binary}")
print(f"enableRidlLeak={args.enable_ridl_leak}")
print("ctx0=attacker, ctx1=victim, target_off12=0x80")

exit_event = m5.simulate(args.max_ticks)
print(f"Exit @ tick {m5.curTick()} because {exit_event.getCause()}")