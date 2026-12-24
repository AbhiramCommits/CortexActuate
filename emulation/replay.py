# Runs inside Renode (IronPython). "include" turns the mc_ functions into monitor
# commands: they put a CAN trace on the bus and record the node's frames.
import System
from Antmicro.Renode.Core import EmulationManager
from Antmicro.Renode.Core.CAN import CANMessageFrame
from Antmicro.Renode.Time import TimeInterval

sent = []


def _machine():
    return list(EmulationManager.Instance.CurrentEmulation.Machines)[0]


def _now_us(machine):
    return int(machine.ElapsedVirtualTime.TimeElapsed.TotalMicroseconds)


def mc_record_can():
    machine = _machine()

    def on_sent(frame):
        sent.append((_now_us(machine), frame.Id, "".join("%02x" % b for b in frame.Data)))

    machine["sysbus.can1"].FrameSent += on_sent


def mc_play_trace(path, start_us):
    machine = _machine()
    can = machine["sysbus.can1"]
    for line in open(path).read().splitlines()[1:]:
        time_us, can_id, _, payload = line.split(",")
        data = System.Array[System.Byte](
            [int(payload[i:i + 2], 16) for i in range(0, len(payload), 2)])
        frame = CANMessageFrame(int(can_id, 16), data)
        delay = TimeInterval.FromMicroseconds(int(time_us) + int(start_us) - _now_us(machine))
        machine.ScheduleAction(delay, lambda _, f=frame: can.OnFrameReceived(f))


def mc_save_can(path):
    with open(path, "w") as out:
        out.write("timestamp_us,id,dlc,payload_hex\n")
        for time_us, can_id, payload in sent:
            out.write("%d,0x%x,%d,%s\n" % (time_us, can_id, len(payload) // 2, payload))
