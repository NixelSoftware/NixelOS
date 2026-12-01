import struct
import sys
from pathlib import Path

MAGIC = b"ANDROID!"


def main() -> int:
    if len(sys.argv) != 4:
        print("usage: goyave_boot.py <stock-boot.img> <kernel.bin> <out.img>")
        return 2

    template = Path(sys.argv[1])
    kernel_path = Path(sys.argv[2])
    output = Path(sys.argv[3])

    image = bytearray(template.read_bytes())
    kernel = kernel_path.read_bytes()

    if image[:8] != MAGIC:
        print(f"{template}: not an Android boot image")
        return 1

    (kernel_size, kernel_addr, ramdisk_size, ramdisk_addr,
     second_size, second_addr, tags_addr, page_size,
     dt_size) = struct.unpack_from("<9I", image, 8)

    if page_size < 0x200 or page_size > 0x10000:
        print(f"unexpected page size 0x{page_size:x}")
        return 1

    if len(kernel) > kernel_size:
        print(f"kernel is {len(kernel)} bytes, slot is {kernel_size}")
        return 1

    ramdisk_off = page_size + ((kernel_size + page_size - 1) // page_size) * page_size
    dt_off = ramdisk_off + ((ramdisk_size + page_size - 1) // page_size) * page_size

    print(f"template : {template} ({len(image)} bytes)")
    print(f"kernel   : {kernel_path} ({len(kernel)} bytes -> {kernel_size})")
    print(f"load     : kernel=0x{kernel_addr:x} ramdisk=0x{ramdisk_addr:x} "
          f"tags=0x{tags_addr:x} page=0x{page_size:x}")
    print(f"layout   : ramdisk=0x{ramdisk_off:x} dt=0x{dt_off:x} "
          f"dt_size=0x{dt_size:x}")

    if dt_off + dt_size > len(image):
        print("template is shorter than its declared layout")
        return 1

    padded = kernel + b"\0" * (kernel_size - len(kernel))
    image[page_size:page_size + kernel_size] = padded
    output.write_bytes(image)

    print(f"output   : {output} ({len(image)} bytes)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
