#ifndef __SC_ADDER__
#define __SC_ADDER__

#include "systemc/ext/systemc"
#include "base/trace.hh"
#include "base/statistics.hh"
//#include "sim/sim_object.hh"
#include "sim/clocked_object.hh"
#include "sim/sim_exit.hh"
#include "sim/system.hh"
#include "params/SC_Adder.hh"
#include "debug/ScAdder.hh"

namespace gem5 {
namespace sc_ip {

class SC_Adder: public sc_core::sc_module {
    public:
        sc_core::sc_in<int> in_op1;
        sc_core::sc_in<int> in_op2;
        sc_core::sc_out<int> out_result;

        sc_core::sc_in<bool> clk;

        SC_Adder(const sc_core::sc_module_name name, Cycles latency);
        SC_HAS_PROCESS(SC_Adder);
    private:
        sc_core::sc_signal<int> temp;
        sc_core::sc_signal<int> reg_op1;
        sc_core::sc_signal<int> reg_op2;
        void adder_func();
        void mult_func();
        Cycles latency;
    protected:

};

}   // namespace sc_ip
}   // namespace gem5

#endif  // __SC_ADDER__

