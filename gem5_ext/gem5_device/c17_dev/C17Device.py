# /home/dangbh/gem5_ext/gem5_device/c17_dev/C17Device.py
from m5.params import *
from m5.objects.Device import BasicPioDevice

class C17Device(BasicPioDevice):
    type = 'C17Device'
    cxx_header = "gem5_device/c17_dev/C17Device.hh"
    cxx_class = 'gem5::C17Device'

