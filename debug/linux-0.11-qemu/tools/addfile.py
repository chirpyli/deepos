#!/usr/bin/env python3
"""
往 MINIX v1 镜像（本项目的 root-0.11.img，镜像偏移 512 起为分区）里添加一个
ZMAGIC a.out 可执行文件。仅支持小于 7KB（7 个直接块）的小程序。

用法: addfile.py <raw.bin> <目标路径> <镜像>
"""
import struct, sys

BS = 1024

def main():
    raw, target, img = sys.argv[1], sys.argv[2], sys.argv[3]
    data = bytearray(open(img, 'rb').read())
    P = 512                                     # 分区起始
    assert data[510:512] == b'\x55\xaa', "没有 MBR 签名"

    def rd(off, n): return bytes(data[P+off:P+off+n])
    def wr(off, b): data[P+off:P+off+len(b)] = b

    sb = rd(BS, 24)
    ninodes, nzones, imap, zmap, firstdata, lz = struct.unpack('<HHHHHH', sb[:12])
    magic = struct.unpack('<H', sb[16:18])[0]
    assert magic == 0x137F, "不是 MINIX v1（magic=%#x）" % magic
    istart = (2 + imap + zmap) * BS

    im = bytearray(rd(2*BS, imap*BS))
    zm = bytearray(rd((2+imap)*BS, zmap*BS))

    code = open(raw, 'rb').read()
    pages = (len(code) + 4095) // 4096
    blocks = 1 + pages*4                        # 1 个头块 + 每页 4 块
    assert blocks <= 7, "程序太大（%d 块），超出直接块上限" % blocks

    # 分配 inode
    free_inode = None
    for n in range(1, ninodes):
        b, bit = n >> 3, n & 7                  # 位 0 对应 inode 0（保留）
        if not (im[b] >> bit) & 1:
            free_inode = n; break
    assert free_inode, "没有空闲 inode"
    im[free_inode >> 3] |= 1 << (free_inode & 7)

    # 分配 zone
    zones = []
    for z in range(firstdata, nzones):
        if len(zones) == blocks: break
        b, bit = z >> 3, z & 7
        if not (zm[b] >> bit) & 1:
            zones.append(z); zm[b] |= 1 << bit
    assert len(zones) == blocks, "空闲块不足（需要 %d）" % blocks

    # 组 a.out
    hdr = bytearray(1024)
    struct.pack_into('<IIIIIIII', hdr, 0, 0x010b, len(code), 0, 0x1000, 0, 0, 0, 0)
    blob = bytes(hdr) + code
    blob += b'\x00' * (blocks*BS - len(blob))

    for i, z in enumerate(zones):
        wr(z*BS, blob[i*BS:(i+1)*BS])

    # 写 inode
    ino = bytearray(32)
    struct.pack_into('<HHIIBB', ino, 0, 0x81ED, 0, len(blob), 0, 0, 1)  # 0100755
    struct.pack_into('<9H', ino, 14, *(zones + [0]*(9-len(zones))))
    wr(istart + (free_inode-1)*32, ino)

    wr(2*BS, im)
    wr((2+imap)*BS, zm)

    # 在目录里加名字
    path = target.split('/')
    name, dirpath = path[-1], '/'.join(path[:-1]) or '/'
    def find_dir(path):
        cur = 1
        for comp in [c for c in path.split('/') if c]:
            d = bytearray(rd(istart + (cur-1)*32, 32))
            size = struct.unpack('<I', d[4:8])[0]
            zs = struct.unpack('<9H', d[14:32])
            blk = rd(zs[0]*BS, BS)
            for off in range(0, min(size, BS), 16):
                ino2, = struct.unpack('<H', blk[off:off+2])
                nm = blk[off+2:off+16].split(b'\x00')[0].decode('latin1')
                if ino2 and nm == comp:
                    cur = ino2; break
            else:
                return None
        return cur
    dino = find_dir(dirpath)
    assert dino, "找不到目录 %s" % dirpath
    d = bytearray(rd(istart + (dino-1)*32, 32))
    size = struct.unpack('<I', d[4:8])[0]
    z0 = struct.unpack('<9H', d[14:32])[0]
    blk = bytearray(rd(z0*BS, BS))
    slot = None
    for off in range(0, size, 16):
        if struct.unpack('<H', blk[off:off+2])[0] == 0:
            slot = off; break
    if slot is None:
        # 目录已满：在最后一个条目之后追加（同一块内就能放得下）
        assert size % BS + 16 <= BS, "目录需要扩容，暂不支持"
        slot = size
        size += 16
        struct.pack_into('<I', d, 4, size)
        wr(istart + (dino-1)*32, d)
    struct.pack_into('<H', blk, slot, free_inode)
    blk[slot+2:slot+16] = name.encode().ljust(14, b'\x00')
    wr(z0*BS, blk)

    open(img, 'wb').write(data)
    print("已添加 %s -> inode %d, zones %s, size %d" % (target, free_inode, zones, len(blob)))

main()
