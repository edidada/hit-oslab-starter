"""Edit the supplied MINIX v1 image offline, without mounting or running it.

Only regular files and existing directories are supported. New payloads are
limited to seven direct zones; directory reads also support single/double
indirection. Allocation updates the original inode and zone bitmaps.
"""
import struct
from pathlib import Path


class MinixImage:
    def __init__(self, path):
        self.path = Path(path)
        self.data = bytearray(self.path.read_bytes())
        partition = struct.unpack_from('<II', self.data, 446 + 8)
        self.base, self.partition_size = (x * 512 for x in partition)
        if not (self.base > 0 and self.base + self.partition_size <= len(self.data)):
            raise ValueError('Invalid first partition')
        (self.ninodes, self.nzones, self.imaps, self.zmaps, self.first,
         log_zone, _, magic) = struct.unpack_from('<6HIH', self.data, self.base + 1024)
        if magic != 0x137f or log_zone != 0:
            raise ValueError('Expected MINIX v1, 14-byte names, 1 KiB zones')
        self.inode_base = self.base + (2 + self.imaps + self.zmaps) * 1024

    def inode(self, number):
        if not 1 <= number <= self.ninodes:
            raise ValueError('Invalid inode')
        return list(struct.unpack_from('<HHIIBB9H', self.data,
                                       self.inode_base + (number - 1) * 32))

    def save_inode(self, number, inode):
        struct.pack_into('<HHIIBB9H', self.data,
                         self.inode_base + (number - 1) * 32, *inode)

    def zone_offset(self, zone):
        if not self.first <= zone < self.nzones:
            raise ValueError('Invalid data zone')
        return self.base + zone * 1024

    def pointer(self, zone, index):
        if not zone:
            return 0
        return struct.unpack_from('<H', self.data, self.zone_offset(zone) + 2 * index)[0]

    def zone(self, inode, index):
        if index < 7:
            return inode[6 + index]
        index -= 7
        if index < 512:
            return self.pointer(inode[13], index)
        index -= 512
        return self.pointer(self.pointer(inode[14], index // 512), index % 512)

    def read(self, number):
        inode = self.inode(number)
        result = bytearray()
        for index in range((inode[2] + 1023) // 1024):
            zone = self.zone(inode, index)
            if zone:
                offset = self.zone_offset(zone)
                result.extend(self.data[offset:offset + 1024])
            else:
                result.extend(bytes(1024))
        return bytes(result[:inode[2]])

    def entries(self, directory):
        if self.inode(directory)[0] & 0xf000 != 0x4000:
            raise ValueError('Not a directory')
        content = self.read(directory)
        return {content[i + 2:i + 16].split(b'\0')[0].decode('ascii'):
                struct.unpack_from('<H', content, i)[0]
                for i in range(0, len(content), 16)
                if struct.unpack_from('<H', content, i)[0]}

    def lookup(self, path):
        number = 1
        for name in Path(path).as_posix().strip('/').split('/'):
            if name:
                number = self.entries(number)[name]
        return number

    def allocate_bit(self, start, count, begin, end):
        for bit in range(begin, end):
            position = self.base + start * 1024 + bit // 8
            if bit // 8 >= count * 1024:
                break
            mask = 1 << (bit % 8)
            if not self.data[position] & mask:
                self.data[position] |= mask
                return bit
        raise ValueError('Bitmap is full')

    def allocate_zone(self):
        bit = self.allocate_bit(2 + self.imaps, self.zmaps, 1,
                                self.nzones - self.first + 1)
        zone = bit + self.first - 1
        offset = self.zone_offset(zone)
        self.data[offset:offset + 1024] = bytes(1024)
        return zone

    def write(self, number, content):
        if len(content) > 7 * 1024:
            raise ValueError('New payload exceeds seven direct zones')
        inode = self.inode(number)
        if inode[2] > 7 * 1024:
            raise ValueError('Refuse to overwrite indirect files')
        for index in range((len(content) + 1023) // 1024):
            if not inode[6 + index]:
                inode[6 + index] = self.allocate_zone()
            offset = self.zone_offset(inode[6 + index])
            block = content[index * 1024:(index + 1) * 1024]
            self.data[offset:offset + 1024] = block.ljust(1024, b'\0')
        inode[2] = len(content)
        self.save_inode(number, inode)

    def put(self, path, content, mode=0o100644):
        parent, name = path.rsplit('/', 1)
        encoded = name.encode('ascii')
        if not 1 <= len(encoded) <= 14:
            raise ValueError('Invalid directory name')
        directory = self.lookup(parent)
        existing = self.entries(directory)
        if name in existing:
            number = existing[name]
            if self.inode(number)[0] & 0xf000 != 0x8000:
                raise ValueError('Refuse to overwrite non-regular file')
        else:
            number = self.allocate_bit(2, self.imaps, 1, self.ninodes + 1)
            self.save_inode(number, [mode, 0, 0, 0, 0, 1] + [0] * 9)
            content_dir = self.read(directory) + struct.pack('<H14s', number, encoded)
            self.write(directory, content_dir)
        self.write(number, content)
        if self.read(number) != content:
            raise ValueError('Injected file failed byte-for-byte readback')

    def save(self):
        self.path.write_bytes(self.data)
