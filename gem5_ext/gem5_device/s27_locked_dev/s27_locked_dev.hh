#ifndef __DEV_S27_LOCKED_DEVICE_HH__
#define __DEV_S27_LOCKED_DEVICE_HH__

#include "params/S27LockedDevice.hh"
#include "dev/io_device.hh"

class VS27LockedTop;

namespace gem5
{

class S27LockedDevice : public BasicPioDevice
{
  private:
    VS27LockedTop *dut;

    uint8_t keyIn;
    bool g0;
    bool g1;
    bool g2;
    bool g3;
    bool start;

    uint32_t acceptedWrites;
    uint8_t lastKeyIn;

    void eval();
    void hardReset();

  public:
    PARAMS(S27LockedDevice);

    S27LockedDevice(const S27LockedDeviceParams &params);
    ~S27LockedDevice();

    Tick read(PacketPtr pkt) override;
    Tick write(PacketPtr pkt) override;
};

} // namespace gem5

#endif // __DEV_S27_LOCKED_DEVICE_HH__