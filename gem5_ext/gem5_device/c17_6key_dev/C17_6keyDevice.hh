// gem5_ext/gem5_device/c17_6key_dev/C17_6keyDevice.hh
#ifndef __DEV_C17_6KEY_DEVICE_HH__
#define __DEV_C17_6KEY_DEVICE_HH__

#include "params/C17_6keyDevice.hh"
#include "dev/io_device.hh"

class VC17_6keyTop;  // Verilated top 模块

namespace gem5
{

class C17_6keyDevice : public BasicPioDevice
{
  private:
    VC17_6keyTop *dut;       // Verilator 实例

    uint32_t in_data[5];     // 保存 5 个输入寄存器（其实你现在直接 bit 提取也行）
    uint32_t key_reg;        // 保存 key 寄存器
    bool start;              // 启动标志

    void eval();             // 调用 Verilator eval + 翻转时钟

  public:
    PARAMS(C17_6keyDevice);
    C17_6keyDevice(const C17_6keyDeviceParams &params);
    ~C17_6keyDevice();

    Tick read(PacketPtr pkt) override;
    Tick write(PacketPtr pkt) override;
};

}

#endif
