///home/dangbh/gem5_ext/gem5_device/c17_dev/C17Device.hh
#ifndef __DEV_C17_DEVICE_HH__
#define __DEV_C17_DEVICE_HH__

#include "params/C17Device.hh"
#include "dev/io_device.hh"

class VC17Top;  // Forward declaration of Verilated module

namespace gem5      // <‑‑‑ 加入 gem5 命名空间
{

class C17Device : public BasicPioDevice
{
  private:
    VC17Top *dut;             // Verilator wrapper
    uint32_t in_data[5];      // 保存输入
    bool start;               // 启动标志

    void eval();              // 调用 Verilator 的 eval，并管理时钟

  public:
    PARAMS(C17Device);

    C17Device(const C17DeviceParams &params);
    ~C17Device();

    Tick read(PacketPtr pkt) override;
    Tick write(PacketPtr pkt) override;
};

}

#endif
