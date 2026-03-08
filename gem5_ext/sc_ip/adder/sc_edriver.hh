#ifndef __SC_EDRIVER__
#define __SC_EDRIVER__

#include "sim/emul_driver.hh"
#include "sim/process.hh"
#include "cpu/thread_context.hh"

#include "base/trace.hh"
#include "debug/ScDevice.hh"
#include "params/SC_eDriver.hh"

namespace gem5 {

class SC_eDriver: public EmulatedDriver {

    public:
        SC_eDriver(const SC_eDriverParams& params);
        Addr dev_paddr;
        Addr dev_size;
        int open(ThreadContext *tc, int mode, int flags);
        int ioctl(ThreadContext *tc, unsigned req, Addr buf) {return 0;}
        Addr mmap(ThreadContext *tc, Addr start, uint64_t length,
                      int prot, int tgtFlags, int tgtFd, off_t offset);
};

} // namespace gem5

#endif
