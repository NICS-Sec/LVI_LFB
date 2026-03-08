# gem5_device/s27_locked_dev/s27_locked_dev.py
from m5.params import *
from m5.objects.Device import BasicPioDevice


class S27LockedDevice(BasicPioDevice):
    type = 'S27LockedDevice'
    cxx_header = "gem5_device/s27_locked_dev/s27_locked_dev.hh"
    cxx_class = 'gem5::S27LockedDevice'