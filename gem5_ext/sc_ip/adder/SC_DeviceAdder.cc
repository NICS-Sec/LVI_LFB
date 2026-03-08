#include "SC_DeviceAdder.hh"

namespace gem5 {

SC_DeviceAdder::SC_DeviceAdder(const SC_DeviceAdderParams &params)
    : PioDevice(params),
      latency(params.latency),
      adder(params.adder),
      dev_addr_range(params.dev_addr_range),
      clk(false),
      gen_clk_event(this),
      feed_event(this),
      fetch_event(this)
{
    DPRINTF(ScDevice, "SC_DeviceAdder configuration\n");

    dev_addr_size = dev_addr_range.size();
    dev_addr_start = dev_addr_range.start();
    data_buf = new uint8_t[dev_addr_size];

    // 连接 SystemC 模块接口
    adder->in_op1(buf_op1);
    adder->in_op2(buf_op2);
    adder->out_result(buf_out);
    adder->clk(buf_clk);
}

SC_DeviceAdder::~SC_DeviceAdder()
{
    delete[] data_buf;
}

AddrRangeList SC_DeviceAdder::getAddrRanges() const
{
    AddrRangeList list;
    list.push_back(dev_addr_range);
    return list;
}

Port &SC_DeviceAdder::getPort(const std::string &if_name, PortID idx)
{
    return PioDevice::getPort(if_name, idx);
}

Tick SC_DeviceAdder::read(PacketPtr pkt)
{
    // 从输出缓冲读取
    uint8_t *temp = (uint8_t *)data_buf; // 去除const限定
    pkt->setDataFromBlock(temp, dev_addr_size);
    pkt->makeResponse();
    return latency;
}

Tick SC_DeviceAdder::write(PacketPtr pkt)
{
    DPRINTF(ScDevice, "write():data_buf = %d\n", *data_buf); // 还没写入buf，应为乱码
    uint8_t *temp = (uint8_t *)data_buf;
    pkt->writeDataToBlock(temp, dev_addr_size);
    pkt->makeResponse();

    schedule(&feed_event, curTick());
    return latency;
}

void SC_DeviceAdder::feeding()
{
    DPRINTF(ScDevice, "feeding():data_buf = %d\n", *data_buf); //已经写入buf
    int *temp = (int *)data_buf;
    buf_op1.write(temp[0]);
    buf_op2.write(temp[1]);

    schedule(&fetch_event, clockEdge(Cycles(2)));  // n cycle later
}

void SC_DeviceAdder::fetching()
{
    DPRINTF(ScDevice, "fetching():data_buf = %d\n", data_buf);
    int *temp = (int *)data_buf;
    temp[2] = buf_out.read();
    DPRINTF(ScDevice, "fetching():data_buf = %d\n", temp[2]); // 读取到的结果
    adder_out.push_back(temp[2]);
}

void SC_DeviceAdder::gen_clk()
{
    //DPRINTF(ScDevice, "SC_DeviceAdder generate clock\n");
    clk = !clk;
    buf_clk.write(clk);
    schedule(&gen_clk_event, curTick() + clockPeriod() / 2);
}

void SC_DeviceAdder::startup()
{
    //DPRINTF(ScDevice, "SC_DeviceAdder startup\n");
    schedule(&gen_clk_event, curTick() + clockPeriod() / 2);
}

} // namespace gem5
