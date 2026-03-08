/*
 * gem5_ext/gem5_device/c17_6key_dev/C17_6keyDevice.cc
 */

#include "gem5_device/c17_6key_dev/C17_6keyDevice.hh"

#include <iostream>   // 新增：用于 std::cout 调试输出
#include <iomanip>

#include "sim/system.hh"
#include "sim/byteswap.hh"
#include "debug/C17debug.hh"

// 引入新的 Verilated 模块头文件
#include "hw_ip/c17_6key/obj_dir/VC17_6keyTop.h"

namespace gem5
{

// MMIO 寄存器布局：
//  offset 0x00: 输入+start 寄存器（和原来类似）
//  offset 0x04: key 寄存器 (LSB[5:0] 有效)
//  offset 0x18: done
//  offset 0x1C: out_data_0
//  offset 0x20: out_data_1

C17_6keyDevice::C17_6keyDevice(const C17_6keyDeviceParams &params)
    : BasicPioDevice(params, 0x24),   // 0x00 ~ 0x23，这里 0x24 也够用了
      dut(new VC17_6keyTop()),
      key_reg(0),
      start(false)
{
    DPRINTF(C17debug, "[C17_6keyDevice] configuration\n");

    /*
    std::cout << "[C17_6keyDevice] ctor: pioAddr=0x"
    << std::hex << pioAddr << std::dec
    << ", pioSize=0x" << std::hex << pioSize << std::dec
    << std::endl;
    */

    // 初始复位
    dut->clk = 0;
    dut->reset = 1;
    eval();     // reset active
    dut->reset = 0;
    eval();     // reset inactive

    /*
    std::cout << "[C17_6keyDevice] after reset: "
    << "done=" << int(dut->done)
    << ", out_data_0=0x" << std::hex << dut->out_data_0
    << ", out_data_1=0x" << std::hex << dut->out_data_1
    << std::dec << std::endl;
    */
}

C17_6keyDevice::~C17_6keyDevice()
{
    // std::cout << "[C17_6keyDevice] dtor" << std::endl;
    delete dut;
}

void
C17_6keyDevice::eval()
{
    DPRINTF(C17debug, "[C17_6keyDevice] eval()\n");

    // 简单的一个周期：下降沿 + 上升沿
    dut->clk = 0;
    dut->eval();

    dut->clk = 1;
    dut->eval();
}

Tick
C17_6keyDevice::read(PacketPtr pkt)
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
        std::cout << "[C17_6keyDevice] ERROR: invalid read address daddr=0x"
                  << std::hex << daddr << std::dec << std::endl;
        panic("C17_6keyDevice: invalid read address 0x%x\n", daddr);
    }

    /*
    std::cout << "[C17_6keyDevice] read: addr=0x"
    << std::hex << pkt->getAddr()
    << " (daddr=0x" << daddr << "), value=0x"
    << value << std::dec << std::endl;
    */

    pkt->setUintX(value, ByteOrder::little);
    pkt->makeResponse();
    return pioDelay;
}

Tick
C17_6keyDevice::write(PacketPtr pkt)
{
    Addr daddr = pkt->getAddr() - pioAddr;
    uint32_t data = pkt->getUintX(ByteOrder::little);

    DPRINTF(C17debug, "[C17_6keyDevice] Write data: 0x%x to address: 0x%x (daddr=0x%x)\n",
            data, pkt->getAddr(), daddr);

    if (daddr == 0x00) {
        // 写 IN0 + start
        /*
        std::cout << "[C17_6keyDevice] write IN0 (0x00): data=0x"
        << std::hex << data << std::dec << std::endl;
        */

        dut->in_data_0 = (data >> 0) & 1;
        dut->in_data_1 = (data >> 1) & 1;
        dut->in_data_2 = (data >> 2) & 1;
        dut->in_data_3 = (data >> 3) & 1;
        dut->in_data_4 = (data >> 4) & 1;

        start = (data >> 5) & 1;
        dut->start = start;

        /*
        std::cout << "  decoded inputs: "
        << "in0=" << int(dut->in_data_0)
        << ", in1=" << int(dut->in_data_1)
        << ", in2=" << int(dut->in_data_2)
        << ", in3=" << int(dut->in_data_3)
        << ", in4=" << int(dut->in_data_4)
        << ", start=" << int(start)
        << std::endl;
        */

        // 执行一次计算：start=1
        eval();
        /*
        std::cout << "  after eval(start=1): "
        << "done=" << int(dut->done)
        << ", out_data_0=0x" << std::hex << dut->out_data_0
        << ", out_data_1=0x" << std::hex << dut->out_data_1
        << std::dec << std::endl;
        */

        // 下降 start，再跑一拍（如果你的 RTL 需要）
        dut->start = 0;
        eval();
        /*
        std::cout << "  after eval(start=0): "
        << "done=" << int(dut->done)
        << ", out_data_0=0x" << std::hex << dut->out_data_0
        << ", out_data_1=0x" << std::hex << dut->out_data_1
        << std::dec << std::endl;
        */

        // 这里你原来手动置 done=1，可以保留：
        dut->done = 1;
        /*
        std::cout << "  manually set dut->done=1, final done="
        << int(dut->done) << std::endl;
        */

    } else if (daddr == 0x04) {
        // 写 key 寄存器：data LSB[5:0] -> key_data[5:0]
        key_reg = data;
        dut->key_data = key_reg;
        /*
        std::cout << "[C17_6keyDevice] write KEY (0x04): key_reg=0x"
        << std::hex << key_reg << std::dec << std::endl;
        */

        // 如有需要也可以 eval 一下：
        // eval();

    } else {
        /*
        std::cout << "[C17_6keyDevice] ERROR: invalid write address daddr=0x"
        << std::hex << daddr << " (data=0x" << data << ")"
        << std::dec << std::endl;
        */
        panic("C17_6keyDevice: invalid write address 0x%x\n", daddr);
    }

    pkt->makeResponse();
    return pioDelay;
}

} // namespace gem5
