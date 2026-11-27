#!/usr/bin/env python3
import sys
import time
import queue
import threading
import _thread
import serial
import serial.tools.list_ports

BAUDRATE = 115200
PACKET_SIZE = 7


def detect_port():
    ports = list(serial.tools.list_ports.comports())
    if ports:
        return ports[0].device
    return "COM3" if sys.platform.startswith("win") else "/dev/ttyUSB0"


def checksum(data):
    return sum(data) & 0xFF


def queue_led_cmd(cmd_queue, ch):
    ch = ch.upper()
    if ch in ("U", "I", "O", "P"):
        payload = [0x55, ord(ch), 0, 0, 0, 0]
        pkt = bytes(payload + [checksum(payload)])
        cmd_queue.put((ch, pkt))


def parse_packet(pkt, state):
    if pkt[0] == 0xAA:
        cnt = int.from_bytes(pkt[2:6], "big")
        print(f"\n[BTN] Status: PRESSED | Counter: {cnt}")
    elif pkt[0] == 0x55:
        cmd = chr(pkt[1])
        led = "ON" if pkt[2] else "OFF"
        print(f"\n[ACK] LED '{cmd}' -> {led}")
    else:
        state["adc_count"] += 1
        now = time.time()
        if now - state["last_print"] >= 0.2:
            state["last_print"] = now
            ch = [(pkt[i * 2] << 8) | pkt[i * 2 + 1] for i in range(3)]
            v = [(c / 4095.0) * 3.0 for c in ch]
            print(
                f"[ADC #{state['adc_count']:4d}] "
                f"P1:{ch[0]:4d} ({v[0]:.2f}V) | "
                f"P2:{ch[1]:4d} ({v[1]:.2f}V) | "
                f"P3:{ch[2]:4d} ({v[2]:.2f}V)"
            )


def input_worker(cmd_queue, stop_event):
    if sys.platform.startswith("win") and sys.stdin.isatty():
        import msvcrt
        while not stop_event.is_set():
            if msvcrt.kbhit():
                ch = msvcrt.getwch()
                if ch in ("\x00", "\xe0"):
                    msvcrt.getwch()
                elif ch == "\x03":
                    _thread.interrupt_main()
                    break
                else:
                    queue_led_cmd(cmd_queue, ch)
            else:
                time.sleep(0.02)
        return

    while not stop_event.is_set():
        try:
            line = sys.stdin.readline()
            if not line:
                break
            for ch in line.strip():
                queue_led_cmd(cmd_queue, ch)
        except Exception:
            break


def main():
    port = sys.argv[1] if len(sys.argv) > 1 else detect_port()
    try:
        ser = serial.Serial(port, BAUDRATE, timeout=0.05)
    except Exception as e:
        print(f"Gagal membuka {port}: {e}")
        print("Pastikan Serial Monitor di VS Code sudah di-Stop, lalu jalankan: python comm.py")
        return

    print(f"Terhubung ke {port} ({BAUDRATE} bps). Tekan U/I/O/P untuk toggle LED.")
    stop_event = threading.Event()
    cmd_queue = queue.Queue()
    threading.Thread(target=input_worker, args=(cmd_queue, stop_event), daemon=True).start()

    buf = bytearray()
    state = {"adc_count": 0, "last_print": 0.0}

    try:
        while True:
            while not cmd_queue.empty():
                ch, pkt = cmd_queue.get_nowait()
                ser.write(pkt)
                ser.flush()
                print(f"\n[PC -> STM32] Kirim 7-byte '{ch}': {pkt.hex(' ').upper()}")

            chunk = ser.read(ser.in_waiting or 1)
            if not chunk:
                continue
            buf.extend(chunk)
            while len(buf) >= PACKET_SIZE:
                pkt = bytes(buf[:PACKET_SIZE])
                if checksum(pkt[:6]) == pkt[6]:
                    parse_packet(pkt, state)
                    del buf[:PACKET_SIZE]
                else:
                    # Geser 1 byte jika belum sinkron dengan batas paket 7 byte
                    del buf[0]
    except KeyboardInterrupt:
        print("\nSelesai.")
    finally:
        stop_event.set()
        ser.close()


if __name__ == "__main__":
    main()
