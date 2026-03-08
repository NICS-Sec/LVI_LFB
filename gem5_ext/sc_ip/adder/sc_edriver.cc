#include "sc_edriver.hh"

namespace gem5 {

SC_eDriver::SC_eDriver(const SC_eDriverParams& params)
    : EmulatedDriver(params)
    //, dev_vaddr(params.dev_vaddr)
    , dev_paddr(params.dev_paddr)
    , dev_size(params.dev_size)
{
    DPRINTF(ScDevice, "SC_eDriver configuration\n");    
}

int SC_eDriver::open(ThreadContext *tc, int mode, int flags) {
    DPRINTF(ScDevice, "implement open in emulated driver\n");
    auto process_ptr = tc->getProcessPtr();
    auto device_fd_entry = std::make_shared<DeviceFDEntry>(this, filename);
    int tgt_fd = process_ptr->fds->allocFD(device_fd_entry);
    return tgt_fd;

}

Addr SC_eDriver::mmap(ThreadContext *tc, Addr start, uint64_t length,
        int prot, int tgtFlags, int tgtFd, off_t offset) 
{
    DPRINTF(ScDevice, "implement mmap in emulated driver.\
            vaddr=%dMB, paddr=%dMB, length=%d\n", start>>20, dev_paddr>>20, length);
    auto process_ptr = tc->getProcessPtr();

    Addr buf_addr;
    auto mem_state = process_ptr->memState;
    buf_addr = mem_state->extendMmap(length);

    //memory mapping
    //@params: Process::map(Addr vaddr, Addr paddr, int64_t size, uint64_t flags)
    process_ptr->map(start, dev_paddr, length, false);

    //return the virtual address: start
    return start;
}

} // namespace gem5