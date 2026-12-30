#!/usr/bin/env python3
"""Talk to a station over Bluetooth LE from a Windows PC (docs/ble.md).

    pip install bleak
    python ble_client.py --code 123456 status '{"cmd":"cfg_get"}'

Pairing through WinRT is what Windows needs for a typed code.
"""
import argparse
import asyncio
import json
import sys

from bleak import BleakClient, BleakScanner
from winrt.windows.devices.bluetooth import BluetoothLEDevice
from winrt.windows.devices.enumeration import DevicePairingKinds, DevicePairingProtectionLevel

SERVICE = "6e400001-b5a3-f393-e0a9-e50e24dcca9e"
RX = "6e400002-b5a3-f393-e0a9-e50e24dcca9e"
TX = "6e400003-b5a3-f393-e0a9-e50e24dcca9e"


async def find():
    device = await BleakScanner.find_device_by_filter(
        lambda d, a: SERVICE in a.service_uuids, timeout=20)
    if not device:
        sys.exit("no station found")
    return device


async def windows_device(address):
    return await BluetoothLEDevice.from_bluetooth_address_async(int(address.replace(":", ""), 16))


async def pair(address, code):
    device = await windows_device(address)
    pairing = device.device_information.pairing
    if pairing.is_paired:
        return print("already paired")
    custom = pairing.custom
    token = custom.add_pairing_requested(lambda _, request: (print("asked for:", request.pairing_kind.name), request.accept_with_pin(code)))
    result = await custom.pair_async(
        DevicePairingKinds.PROVIDE_PIN, DevicePairingProtectionLevel.ENCRYPTION_AND_AUTHENTICATION)
    custom.remove_pairing_requested(token)
    print("pairing:", result.status.name)


async def unpair(address):
    device = await windows_device(address)
    result = await device.device_information.pairing.unpair_async()
    print("unpair:", result.status.name)


async def talk(device, code, commands):
    replies = asyncio.Queue()
    buffer = bytearray()

    def received(_, data):
        buffer.extend(data)
        while b"\n" in buffer:
            line, _, rest = bytes(buffer).partition(b"\n")
            buffer[:] = rest
            replies.put_nowait(line.decode(errors="replace"))

    async with BleakClient(device) as client:
        if code:
            await pair(device.address, code)
        await client.start_notify(TX, received)
        for command in commands:
            if command.startswith("sleep "):  # keep the link open
                await asyncio.sleep(int(command.split()[1]))
                print("after", command, "connected:", client.is_connected)
                continue
            data = (command + "\n").encode()
            for at in range(0, len(data), 180):
                await client.write_gatt_char(RX, data[at:at + 180], response=True)
            try:
                line = await asyncio.wait_for(replies.get(), 15)
                reply = json.loads(line)
                print(command, "->", reply["leaf"], len(line), "bytes:", json.dumps(reply["data"])[:300])
                while not replies.empty():
                    replies.get_nowait()
            except asyncio.TimeoutError:
                print(command, "-> no reply")


async def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--code", help="pair first, with this code")
    parser.add_argument("--unpair", action="store_true", help="forget the station afterwards")
    parser.add_argument("commands", nargs="*", default=["status"])
    args = parser.parse_args()
    device = await find()
    print("found", device.name)
    try:
        await talk(device, args.code, args.commands)
    except Exception as error:
        print("refused:", type(error).__name__, str(error)[:200])
    if args.unpair:
        await unpair(device.address)


asyncio.run(main())
