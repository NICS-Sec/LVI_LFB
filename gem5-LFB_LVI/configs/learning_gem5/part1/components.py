from gem5.components.boards.simple_board import SimpleBoard
from gem5.components.cachehierarchies.classic.no_cache import NoCache
from gem5.components.memory.single_channel import SingleChannelDDR3_1600
from gem5.components.processors.simple_processor import SimpleProcessor
from gem5.components.processors.cpu_types import CPUTypes
from gem5.isas import ISA
from gem5.resources.resource import obtain_resource
from gem5.simulate.simulator import Simulator

# 1. 处理器配置（X86 架构 + ATOMIC CPU）
processor = SimpleProcessor(
    cpu_type=CPUTypes.ATOMIC,
    num_cores=1,
    isa=ISA.X86
)

# 2. 内存配置
memory = SingleChannelDDR3_1600(size="2GB")

# 3. 缓存层配置（此处使用无缓存设计）
cache_hierarchy = NoCache()

# 4. 创建板子实例
board = SimpleBoard(
    clk_freq="3GHz",
    processor=processor,
    memory=memory,
    cache_hierarchy=cache_hierarchy
)

# 5. 设置 SE 模式 workload（使用官方 Hello World 例程）
binary = obtain_resource("x86-bubblesort")  # or "x86-hello64" depending on availability
board.set_se_binary_workload(binary)  # 正确调用方式

# 6. 启动模拟器
simulator = Simulator(board=board)
simulator.run()
