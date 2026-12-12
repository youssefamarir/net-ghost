Import('env')
import os


def verify_target(source, target, env):
    from serial.tools import list_ports
    port = env.subst('$UPLOAD_PORT')
    expected = os.environ.get('NETGHOST_USB_SERIAL', '')
    device = next((p for p in list_ports.comports() if p.device == port), None)
    if not expected or device is None or device.serial_number != expected:
        raise RuntimeError('Upload stopped: set NETGHOST_USB_SERIAL and an explicit matching --upload-port.')


env.AddPreAction('upload', verify_target)
