//gem5_device/s27_locked_dev/s27_locked_dev.cc
#include "gem5_device/s27_locked_dev/s27_locked_dev.hh"

#include "sim/byteswap.hh"
#include "hw_ip/s27_locked/obj_dir/VS27LockedTop.h"   // Verilator generated top

namespace gem5
{

S27LockedDevice::S27LockedDevice(const S27LockedDeviceParams &params)
    : BasicPioDevice(params, 0x20),
      dut(new VS27LockedTop()),
      keyIn(0),
      g0(false),
      g1(false),
      g2(false),
      g3(false),
      start(false)
{
    hardReset();
}

S27LockedDevice::~S27LockedDevice()
{
    delete dut;
}

void
S27LockedDevice::hardReset()
{
    keyIn = 0;
    g0 = g1 = g2 = g3 = false;
    start = false;

    dut->clk       = 0;
    dut->reset     = 1;
    dut->start     = 0;
    dut->in_data_0 = 0;
    dut->in_data_1 = 0;
    dut->in_data_2 = 0;
    dut->in_data_3 = 0;
    dut->in_data_4 = 0;
    dut->eval();

    // 给一个完整时钟周期，让 reset 真正进入顺序逻辑
    eval();

    dut->reset = 0;
    dut->eval();
}

void
S27LockedDevice::eval()
{
    // falling edge
    dut->clk = 0;
    dut->eval();

    // rising edge
    dut->clk = 1;
    dut->eval();
}

Tick
S27LockedDevice::read(PacketPtr pkt)
{
    Addr daddr = pkt->getAddr() - pioAddr;
    uint32_t value = 0;

    if (daddr == 0x18) {
        // done
        value = dut->done;
    } else if (daddr == 0x1C) {
        // out_data_0
        value = dut->out_data_0;
    } else {
        panic("S27LockedDevice: invalid read address 0x%x\n", daddr);
    }

    pkt->setUintX(value, ByteOrder::little);
    pkt->makeResponse();
    return pioDelay;
}

Tick
S27LockedDevice::write(PacketPtr pkt)
{
    Addr daddr = pkt->getAddr() - pioAddr;
    uint32_t data = pkt->getUintX(ByteOrder::little);

    if (daddr == 0x00) {
        // Bit layout of write payload:
        // [ 7:0]  key_in
        // [   8]  G0
        // [   9]  G1
        // [  10]  G2
        // [  11]  G3
        // [  12]  start
        keyIn = static_cast<uint8_t>(data & 0xFF);
        g0 = ((data >> 8)  & 0x1) != 0;
        g1 = ((data >> 9)  & 0x1) != 0;
        g2 = ((data >> 10) & 0x1) != 0;
        g3 = ((data >> 11) & 0x1) != 0;
        start = ((data >> 12) & 0x1) != 0;

        // Drive DUT inputs for this cycle
        dut->in_data_0 = keyIn;          // key_in uses low 8 bits
        dut->in_data_1 = g0 ? 1 : 0;     // G0 uses bit 0
        dut->in_data_2 = g1 ? 1 : 0;     // G1 uses bit 0
        dut->in_data_3 = g2 ? 1 : 0;     // G2 uses bit 0
        dut->in_data_4 = g3 ? 1 : 0;     // G3 uses bit 0
        dut->start     = start ? 1 : 0;

        // Advance exactly one cycle.
        // For S27LockedTop, software should perform 4 writes (4 cycles)
        // to complete one unlock/sample transaction.
        eval();

        // Force start back low after the cycle, so it behaves like a pulse.
        dut->start = 0;
        dut->eval();
    } else if (daddr == 0x04) {
        // bit0=1 -> software reset
        if (data & 0x1) {
            hardReset();
        }
    } else {
        panic("S27LockedDevice: invalid write address 0x%x\n", daddr);
    }

    pkt->makeResponse();
    return pioDelay;
}

} // namespace gem5