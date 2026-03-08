from m5.params import *
from m5.objects.Device import PioDevice
from m5.objects.Process import EmulatedDriver


class SC_DeviceAdder(PioDevice):
    type = 'SC_DeviceAdder'
    cxx_header = "sc_ip/adder/SC_DeviceAdder.hh"
    cxx_class = 'gem5::SC_DeviceAdder'

    # 模拟延迟
    latency = Param.Latency("1ns", "The latency of the adder device")

    # SystemC 模块实例注入
    adder = Param.SC_Adder("the sc adder within this device")
    
    # 设备地址范围
    dev_addr_range = Param.AddrRange("Address range this device responds to")

class SC_eDriver(EmulatedDriver):
    type = 'SC_eDriver'
    cxx_class = 'gem5::SC_eDriver'
    cxx_header = 'sc_ip/adder/sc_edriver.hh'

    dev_paddr = Param.Addr("the physical address of the device")
    dev_size = Param.Addr("the addr size of the device")
