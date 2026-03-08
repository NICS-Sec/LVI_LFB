///home/dangbh/gem5_ext/gem5_device/c17_dev/C17Device.cc
#include "gem5_device/c17_dev/C17Device.hh"
#include "sim/system.hh"
#include "sim/byteswap.hh"
#include "debug/C17debug.hh"

#include "hw_ip/c17/obj_dir/VC17Top.h"             // Verilator 生成的主头文件

namespace gem5 // <‑‑‑‑ gem5 命名空间
{

C17Device::C17Device(const C17DeviceParams &params)
    : BasicPioDevice(params, 0x24),
      dut(new VC17Top()),
      start(false)
{
    //std::cout << "[C17Device] configuration" << std::endl;
    DPRINTF(C17debug, "[C17debug]Configuration\n");
    dut->clk = 0;
    dut->reset = 1;
    eval();     // reset active
    dut->reset = 0;
    eval();     // reset inactive

}

C17Device::~C17Device()
{
    delete dut;
}

// 评估一次 Verilator 模块，并模拟时钟翻转
void C17Device::eval()
{
    // clk 下降沿
    dut->clk = 0;
    dut->eval();
    // clk 上升沿（驱动状态更新）
    dut->clk = 1;
    dut->eval();
}

Tick C17Device::read(PacketPtr pkt)
{
    Addr daddr = pkt->getAddr() - pioAddr;

    uint32_t value = 0;

    if (daddr == 0x18) {           // done
        value = dut->done;
    } else if (daddr == 0x1C) {    // out_data_0
        value = dut->out_data_0;
    } else if (daddr == 0x20) {    // out_data_1
        value = dut->out_data_1;
    } else {
        panic("C17Device: invalid read address 0x%x\n", daddr);
    }

    pkt->setUintX(value, ByteOrder::little);
    pkt->makeResponse();
    return pioDelay;
}

Tick C17Device::write(PacketPtr pkt)
{
    Addr daddr = pkt->getAddr() - pioAddr;
    uint32_t data = pkt->getUintX(ByteOrder::little);
    //std::cout << "[C17Device] write() called: addr = 0x" << std::hex << pkt->getAddr()
    //      << ", data = 0x" << data << std::endl;
    DPRINTF(C17debug, "Write data: 0x%x to address: 0x%x\n", data, pkt->getAddr());

    if (daddr == 0) { // in_data_0 ~ in_data_4
        // unsigned idx = daddr >> 2;
        // in_data[idx] = data;
        dut->in_data_0 = (data >> 0) & 1; 
        dut->in_data_1 = (data >> 1) & 1; 
        dut->in_data_2 = (data >> 2) & 1; 
        dut->in_data_3 = (data >> 3) & 1; 
        dut->in_data_4 = (data >> 4) & 1; 

        start = (data >> 5) & 1;
        dut->start = start;
        
        eval();                 // 执行计算
        dut->start = 0;
        eval();                 // 清理 start & 写入 done/output
        dut->done = 1;
    }
    else {
        panic("C17Device: invalid write address 0x%x\n", daddr);
    }

    pkt->makeResponse();
    return pioDelay;
}

}