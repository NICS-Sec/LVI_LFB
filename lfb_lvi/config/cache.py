# /home/dangbh/Desktop/lfb_lvi/config/cache.py
from m5.objects import Cache

class L1Cache(Cache):
    mshrs = 16          # 从 16 降到 12（仍 > LFB_CAP=8，能触发 No free entry）
    tgts_per_mshr = 16  

    def connectCPU(self, cpu):
        raise NotImplementedError

    def connectBus(self, bus):
        # connect this cache's mem-side to a bus's cpu-side ports
        self.mem_side = bus.cpu_side_ports

class L1DCache(L1Cache):
    size = '32kB'
    assoc = 8
    tag_latency = 2
    data_latency = 2
    response_latency = 2

    def __init__(self, opts=None):
        super().__init__()
        # 可以根据 opts 做进一步配置

    def connectCPU(self, cpu):
        # connect this cache's cpu-side to cpu.dcache_port
        self.cpu_side = cpu.dcache_port
