from m5.params import *
from m5.proxy import *
from m5.objects.SystemC import SystemC_ScModule


class SC_Adder(SystemC_ScModule):
    type = 'SC_Adder'
    cxx_class = 'gem5::sc_ip::SC_Adder'
    cxx_header = 'sc_ip/adder/SC_Adder.hh'

    latency = Param.Cycles(1, "latency of the adder (in cycles)")


