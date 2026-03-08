# gem5_ext/gem5_device/c17_6key_dev/C17_6keyDevice.py
from m5.params import *
from m5.objects.Device import BasicPioDevice

class C17_6keyDevice(BasicPioDevice):
    type = 'C17_6keyDevice'
    cxx_header = "gem5_device/c17_6key_dev/C17_6keyDevice.hh"
    cxx_class = 'gem5::C17_6keyDevice'
