import m5
from m5.objects import *


root = Root(full_system = False)
root.hi_oabt = HelloOabt(
    time_to_wait='1us',
    number_of_fires=2,
)
root.hi_oabt.bye_oabt_object = ByeOabt(buffer_size='100B', write_bandwidth='100MB/s')
# root.hi_oabt.bye_oabt_object = ByeOabt(buffer_size='10B', write_bandwidth='1TB/s')

m5.instantiate()

print("Beginning simulaiton!")
exit_event = m5.simulate()
print('Exiting @ tick {} because {}'.format(m5.curTick(), exit_event.getCause()))
