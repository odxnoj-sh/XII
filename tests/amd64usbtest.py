#!/usr/bin/env python3
import tempfile
import time
from amd64wmtest import AMD64Guest
from wmtest import graphical

KEYS = {' ': 'spc', '\n': 'ret'}


class Usb(AMD64Guest):
    machine = ['-machine', 'q35,i8042=off', '-device', 'qemu-xhci,id=x', '-device', 'usb-kbd,bus=x.0', '-device', 'usb-mouse,bus=x.0']


class Hub(AMD64Guest):
    machine = ['-machine', 'q35,i8042=off', '-device', 'nec-usb-xhci', '-device', 'qemu-xhci,id=x', '-device', 'usb-hub,bus=x.0,port=1',
               '-device', 'usb-hub,bus=x.0,port=1.3', '-device', 'usb-kbd,bus=x.0,port=1.3.2', '-device', 'usb-mouse,bus=x.0,port=1.1']


def monitor(vm, line):
    out = vm.qmp('human-monitor-command', {'command-line': line})
    assert not out, out


def typed(vm, line):
    for c in line + '\n':
        monitor(vm, 'sendkey ' + KEYS.get(c, c))
        time.sleep(.12)
    return vm.prompt()


def devices(vm):
    return [line for line in vm.cmd('cat /kern/devices').split('\n') if line.endswith(' usb')]


def main():
    with tempfile.TemporaryDirectory() as t, Hub(t) as vm:
        vm.prompt()
        assert devices(vm) == ['kbd usb', 'mouse usb']
        assert typed(vm, 'echo behind hubs') == 'echo behind hubs\nbehind hubs\n'
    with tempfile.TemporaryDirectory() as t, Usb(t) as vm:
        vm.prompt()
        assert typed(vm, 'echo root port') == 'echo root port\nroot port\n'
        monitor(vm, 'device_add usb-hub,bus=x.0,port=4,id=hub')
        monitor(vm, 'device_add usb-kbd,bus=x.0,port=4.1,id=second')
        time.sleep(1)
        assert typed(vm, 'echo plugged') == 'echo plugged\nplugged\n'
        monitor(vm, 'device_del hub')
        time.sleep(.5)
        assert typed(vm, 'echo unplugged') == 'echo unplugged\nunplugged\n'
        assert devices(vm) == ['kbd usb', 'mouse usb']
    print('USB keyboard behind hubs, on a root port, hotplug and removal: PASS')
    with tempfile.TemporaryDirectory() as t:
        graphical(Usb, t, 32)
    print('WM with USB keyboard and mouse only: PASS')


if __name__ == '__main__':
    main()
