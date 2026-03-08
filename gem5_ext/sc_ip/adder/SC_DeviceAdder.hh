#ifndef __SC_IP_ADDER_SC_DEVICE_ADDER_HH__
#define __SC_IP_ADDER_SC_DEVICE_ADDER_HH__

#include "dev/io_device.hh"
#include "params/SC_DeviceAdder.hh"
#include "sc_ip/adder/SC_Adder.hh"  // SystemC模块
#include "systemc/ext/systemc"
#include "debug/ScDevice.hh"


namespace gem5 {

class SC_DeviceAdder : public PioDevice
{
private:
    // SystemC接口缓冲区
    sc_core::sc_buffer<int> buf_op1;
    sc_core::sc_buffer<int> buf_op2;
    sc_core::sc_buffer<int> buf_out;
    sc_core::sc_buffer<bool> buf_clk;

    // SystemC 模块
    sc_ip::SC_Adder* adder;
    
    // PIO 参数
    Addr dev_addr_start;
    Addr dev_addr_size;
    AddrRange dev_addr_range;
    Tick latency;
    
    // 时钟管理
    bool clk;
    void gen_clk();
    EventWrapper<SC_DeviceAdder, &SC_DeviceAdder::gen_clk> gen_clk_event;

    // 输入输出缓存
    const uint8_t* data_buf;
    std::vector<int> adder_out;    

    // 数据流事件
    void feeding();
    void fetching();
    EventWrapper<SC_DeviceAdder, &SC_DeviceAdder::feeding> feed_event;
    EventWrapper<SC_DeviceAdder, &SC_DeviceAdder::fetching> fetch_event;

public:
    SC_DeviceAdder(const SC_DeviceAdderParams &params);
    ~SC_DeviceAdder();
    Port &getPort(const std::string &if_name, PortID idx = InvalidPortID) override;
    AddrRangeList getAddrRanges() const override;

    void startup();

    Tick read(PacketPtr pkt) override;
    Tick write(PacketPtr pkt) override;
};

} // namespace gem5

#endif // __SC_IP_ADDER_SC_DEVICE_ADDER_HH__
