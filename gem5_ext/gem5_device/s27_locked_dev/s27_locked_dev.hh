//gem5_device/s27_locked_dev/s27_locked_dev.hh
#ifndef __DEV_S27_LOCKED_DEVICE_HH__
#define __DEV_S27_LOCKED_DEVICE_HH__

#include "params/S27LockedDevice.hh"
#include "dev/io_device.hh"

class VS27LockedTop;  // Forward declaration of Verilated module

namespace gem5
{

class S27LockedDevice : public BasicPioDevice
{
  private:
    VS27LockedTop *dut;   // Verilator wrapper

    uint8_t keyIn;        // latched software-visible inputs
    bool g0;
    bool g1;
    bool g2;
    bool g3;
    bool start;

    void eval();          // advance one full clock cycle
    void hardReset();     // reset DUT to a deterministic state

  public:
    PARAMS(S27LockedDevice);

    S27LockedDevice(const S27LockedDeviceParams &params);
    ~S27LockedDevice();

    Tick read(PacketPtr pkt) override;
    Tick write(PacketPtr pkt) override;
};

} // namespace gem5

#endif // __DEV_S27_LOCKED_DEVICE_HH__