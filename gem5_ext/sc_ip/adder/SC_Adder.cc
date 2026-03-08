#include "SC_Adder.hh"
#include "debug/ScAdder.hh"

namespace gem5
{
sc_ip::SC_Adder* SC_AdderParams::create() const
{
    return new sc_ip::SC_Adder(name.c_str(), this->latency);
}

namespace sc_ip
{

SC_Adder::SC_Adder(const sc_core::sc_module_name name, Cycles latency)
    : sc_core::sc_module(name)
    , latency(latency)
{
    //DPRINTF(ScAdder, "SC_Adder configuration\n");
    SC_METHOD(adder_func);
    sensitive << in_op1 << in_op2;
    //sensitive << clk.pos();

    //SC_METHOD(mult_func);
    //sensitive << clk.pos();
}

void SC_Adder::adder_func() {
    //DPRINTFN("this is adder_func\n");
    int op1 = in_op1.read();
    int op2 = in_op2.read();
    out_result.write(op1 + op2);
}

void SC_Adder::mult_func() {
    //DPRINTFN("this is mult_func\n");
    int op2 = reg_op2.read();
    out_result.write(temp * op2);
}

} // namespace sc_ip
} // namespace gem5 
