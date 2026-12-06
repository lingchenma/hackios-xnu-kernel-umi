#!/usr/bin/env python3
"""Make a metadata transaction on a disposable single-leaf mkapfs image.

The default operation advances an inode's modification time by one second.
--mkdir inserts a directory. --create-file publishes a regular file and its data.
--rename-to moves a singly linked regular file to a free name. --stop-after
simulates interruption between block writes.
The main and internal-pool free queues retain the previous checkpoint's
metadata while a new checkpoint is prepared.
"""
import argparse
import fcntl
import os
import stat
import struct
import sys
import time
import unicodedata

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import apfs                                                     # noqa: E402
import mkapfs                                                   # noqa: E402

BS = 4096
INVALID = 0xffff
WRITER = b'txn-probe.py'


def die(why):
    raise SystemExit('txn-probe.py: ' + why)


def fletcher(blk):
    return mkapfs.fletcher64(bytes(blk))


def seal(blk, oid, xid, otype, subtype=0):
    struct.pack_into('<QQII', blk, 8, oid, xid, otype, subtype)
    struct.pack_into('<Q', blk, 0, fletcher(blk))


class Txn:
    """One transaction being built: blocks held in memory until they are all ready, then
    written in the order a crash has to survive -- everything the commit refers to first, the
    container superblock last."""

    def __init__(self, path):
        self.path = path
        self.f = os.fdopen(os.open(path, os.O_RDWR | os.O_NOFOLLOW | os.O_NONBLOCK), 'r+b')
        if not stat.S_ISREG(os.fstat(self.f.fileno()).st_mode):
            self.f.close()
            die('a disposable regular image file is required')
        fcntl.flock(self.f.fileno(), fcntl.LOCK_EX)
        self.size = os.fstat(self.f.fileno()).st_size
        self.barriers = set()
        self.pending = []                       # (block number, bytes), in the order to write
        self.touched = {}                       # what kind of structure, how many: the measurement

    def note(self, what, n=1):
        self.touched[what] = self.touched.get(what, 0) + n

    def read(self, bno, n=1):
        self.f.seek(bno * BS)
        return bytearray(self.f.read(n * BS))

    def put(self, bno, data):
        if bno < 0 or len(data) % BS or bno * BS + len(data) > self.size:
            die('planned write outside the image')
        self.pending.append((bno, bytes(data)))

    def commit(self, stop_after=None):
        """Out they go.  The container superblock is last and is its own commit: until it lands
        whole, with a transaction identifier larger than the last and a checksum that holds, the
        reader goes on taking the checkpoint before it."""
        n = 0
        for bno, data in self.pending:
            if stop_after is not None and n >= stop_after:
                break
            if n in self.barriers:
                self.f.flush()
                os.fsync(self.f.fileno())
            self.f.seek(bno * BS)
            self.f.write(data)
            n += 1
        self.f.flush()
        os.fsync(self.f.fileno())
        return n


# ---------------------------------------------------------------- reading the one shape we know

class Image:
    def __init__(self, path):
        c = apfs.Container(path)
        self.nx_blk = c.sb                                      # the live container superblock
        self.nx = c.nx
        self.xid = c.xid
        self.block_count = c.nx['block_count']
        self.desc_base = struct.unpack_from('<Q', self.nx_blk, 112)[0]
        self.desc_blocks = struct.unpack_from('<I', self.nx_blk, 104)[0]
        self.data_base = struct.unpack_from('<Q', self.nx_blk, 120)[0]
        self.data_blocks = struct.unpack_from('<I', self.nx_blk, 108)[0]
        self.desc_next = struct.unpack_from('<I', self.nx_blk, 128)[0]
        self.data_next = struct.unpack_from('<I', self.nx_blk, 132)[0]
        self.sm_oid = struct.unpack_from('<Q', self.nx_blk, 152)[0]
        self.nx_omap_bno = struct.unpack_from('<Q', self.nx_blk, 160)[0]
        self.reaper_oid = struct.unpack_from('<Q', self.nx_blk, 168)[0]
        self.next_oid = struct.unpack_from('<Q', self.nx_blk, 88)[0]
        fs = [o for o in c.nx['fs_oid'] if o]
        if len(fs) != 1:
            die('this probe knows one volume; the image has %d' % len(fs))
        self.vol_oid = fs[0]
        self.vol_bno = c.omap.lookup(self.vol_oid, c.xid)
        self.vol_blk = c.blocks.get(self.vol_bno)
        self.vol_omap_bno = struct.unpack_from('<Q', self.vol_blk, 128)[0]
        self.root_tree_oid = struct.unpack_from('<Q', self.vol_blk, 136)[0]
        vol = c.volumes()[0]
        self.vol = vol
        self.container = c
        if (c.block_size != BS or vol.num_snapshots or vol.incompat != 8 or vol.ro_compat or
                vol.fs_flags != 1 or vol.role or vol.features != 2 or
                self.vol_blk[0x140:0x160].rstrip(b'\0') not in (b'', WRITER) or
                self.vol_blk[0x110:0x130].rstrip(b'\0') !=
                b'mkapfs.py (darwin-redwood)' or
                self.nx['block_count'] * BS != os.path.getsize(path)):
            c.close()
            die('requires a plain single-volume mkapfs test image')

    def close(self):
        self.container.close()


def one_node_tree(blk, what):
    """The root node of a tree that is its own only node: anything else and this probe stops."""
    flags = struct.unpack_from('<H', blk, 32)[0]
    level = struct.unpack_from('<H', blk, 34)[0]
    if not (flags & 0x0001) or not (flags & 0x0002) or level != 0:
        die('%s is not a single-node tree (flags 0x%x, level %d); this probe handles only the '
            'shape mkapfs.py makes' % (what, flags, level))


def node_entries(blk):
    """Every entry of a leaf node as (key bytes, where the key is, its length, where the value
    is, its length) -- enough to change one in place.  Both shapes of table of contents: the
    file-system tree's entries are of varying size, an object map's are fixed."""
    flags, _level, nkeys = struct.unpack_from('<HHI', blk, 32)
    if not apfs.checksum_ok(blk):
        die('bad leaf checksum')
    toc_off, toc_len = struct.unpack_from('<HH', blk, 40)
    toc = 56 + toc_off
    key_base = toc + toc_len
    root = bool(flags & 0x0001)
    val_end = BS - (40 if root else 0)
    fixed = bool(flags & 0x0004)
    if fixed:
        if not root:
            die('a fixed-size node that is not a root: this probe cannot find its key size')
        kl, vl = struct.unpack_from('<II', blk, BS - 40 + 8)
    if nkeys * (4 if fixed else 8) > toc_len or key_base > val_end:
        die('invalid leaf table of contents')
    out = []
    for i in range(nkeys):
        if fixed:
            koff, voff = struct.unpack_from('<HH', blk, toc + 4 * i)
            klen, vlen = kl, 0 if voff == INVALID else vl
        else:
            koff, klen, voff, vlen = struct.unpack_from('<HHHH', blk, toc + 8 * i)
        if (voff == INVALID and (not fixed or struct.unpack_from('<I', blk, 28)[0] != mkapfs.T_FREE_QUEUE) or
                key_base + koff + klen > val_end or
                (voff != INVALID and (val_end - voff < key_base or voff < vlen))):
            die('invalid leaf entry offset')
        out.append((bytes(blk[key_base + koff:key_base + koff + klen]),
                    key_base + koff, klen, val_end - voff, vlen))
    return out


# ---------------------------------------------------------------- the space manager

class Spaceman:
    """The one chunk of space an image this small has, and the internal pool that keeps its
    bitmap.  Every field here is one the reader in bsd/miscfs/apfs does not model at all."""

    def __init__(self, txn, img):
        self.txn = txn
        self.img = img
        # where the ephemeral objects are in the data ring, from the checkpoint map
        self.cpm_bno = None
        self.maps = None
        for i in range(img.desc_blocks):
            blk = txn.read(img.desc_base + i)
            if not apfs.checksum_ok(bytes(blk)):
                continue
            otype = struct.unpack_from('<I', blk, 24)[0]
            if (otype & 0xffff) != mkapfs.T_CPMAP:
                continue
            if struct.unpack_from('<Q', blk, 16)[0] != img.xid:
                continue
            count = struct.unpack_from('<I', blk, 36)[0]
            self.cpm_bno = img.desc_base + i
            self.maps = []
            for m in range(count):
                t, st, size, _pad, _fs, oid, paddr = struct.unpack_from('<IIIIQQQ', blk, 40 + 40 * m)
                self.maps.append([t, st, size, oid, paddr])
        if self.maps is None:
            die('no checkpoint map for the live transaction')
        self.sm = None
        for t, st, size, oid, paddr in self.maps:
            if (t & 0xffff) == mkapfs.T_SPACEMAN:
                self.sm_size = size
                self.sm_bno = paddr
                self.sm = txn.read(paddr, size // BS)
        if self.sm is None:
            die('the checkpoint map names no space manager')

        self.bs, self.bpc, self.chunks_per_cib, self.cibs_per_cab = \
            struct.unpack_from('<IIII', self.sm, 32)
        (self.bc, self.chunks, self.cibs, self.cabs, self.free,
         self.cib_addr_off, _x, _y) = struct.unpack_from('<QQIIQIIQ', self.sm, 48)
        (_z, self.tx_mult, self.ip_blocks, self.ip_bm_size, self.ip_bmap_blocks,
         self.ip_bm_base, self.ip_base, _a, _b) = struct.unpack_from('<IIQIIQQQQ', self.sm, 144)
        (self.free_head, self.free_tail, self.xid_off, self.bitmap_off,
         self.free_next_off) = struct.unpack_from('<HHIII', self.sm, 320)
        if self.cibs != 1 or self.cabs != 0 or self.ip_bm_size != 1:
            die('this probe handles one chunk-info block, no chunk-info address blocks and a '
                'one-block internal-pool bitmap; this image has %d/%d/%d'
                % (self.cibs, self.cabs, self.ip_bm_size))
        self.cib_bno = struct.unpack_from('<Q', self.sm, self.cib_addr_off)[0]
        self.cib = txn.read(self.cib_bno)
        self.chunk_count = struct.unpack_from('<I', self.cib, 36)[0]
        if self.chunk_count != 1:
            die('this probe handles one chunk of space; this image has %d' % self.chunk_count)
        _xid, self.chunk_start, self.chunk_blocks, self.chunk_free, self.bmap_bno = \
            struct.unpack_from('<QQIIQ', self.cib, 40)
        self.bmap = txn.read(self.bmap_bno)
        # the internal pool's own bitmap: which of its blocks are in use
        self.ip_slot = struct.unpack_from('<H', self.sm, self.bitmap_off)[0]
        self.ip_bm = txn.read(self.ip_bm_base + self.ip_slot)
        self.freed = []
        self.allocated = []
        self.ip_allocated = []
        self.ip_freed = []
        self.queues = {}
        for offset in (200, 240):  # sm_fq[SFQ_IP], sm_fq[SFQ_MAIN]
            count, oid, oldest = struct.unpack_from('<QQQ', self.sm, offset)
            matches = [paddr for t, st, size, obj, paddr in self.maps
                       if obj == oid and st == mkapfs.T_FREE_QUEUE and size == BS]
            if len(matches) != 1:
                die('missing space manager free queue')
            node = txn.read(matches[0])
            one_node_tree(node, 'the free queue')
            if not apfs.checksum_ok(node) or not (struct.unpack_from('<H', node, 32)[0] & mkapfs.BTNODE_FIXED):
                die('invalid free queue root')
            ranges = []
            for key, _, _, value, vlen in node_entries(node):
                generation, start = struct.unpack('<QQ', key)
                length = struct.unpack_from('<Q', node, value)[0] if vlen else 1
                if generation != img.xid or not length:
                    die('unsupported free queue generation or empty extent')
                ranges.append((start, length))
            if (sum(n for _, n in ranges) != count or oldest != (img.xid if count else 0) or
                    (img.xid > 1 and not count)):
                die('inconsistent free queue size or generation')
            self.queues[offset] = (oid, ranges)
        self.queue_nodes = {}

    # -- the container's blocks

    def _bit(self, bmap, i):
        return (bmap[i >> 3] >> (i & 7)) & 1

    def _set(self, bmap, i, v):
        if v:
            bmap[i >> 3] |= 1 << (i & 7)
        else:
            bmap[i >> 3] &= ~(1 << (i & 7)) & 0xff

    def alloc(self, n=1):
        out = []
        for b in range(self.chunk_start, self.chunk_start + self.chunk_blocks):
            if len(out) == n:
                break
            if not self._bit(self.bmap, b - self.chunk_start):
                self._set(self.bmap, b - self.chunk_start, 1)
                out.append(b)
        if len(out) != n:
            die('no room: %d free blocks wanted, %d found' % (n, len(out)))
        self.allocated += out
        return out

    # -- the internal pool's blocks (chunk bitmaps, chunk-info blocks)

    def ip_alloc(self, n=1):
        out = []
        for i in range(self.ip_blocks):
            if len(out) == n:
                break
            if not self._bit(self.ip_bm, i):
                self._set(self.ip_bm, i, 1)
                out.append(self.ip_base + i)
        if len(out) != n:
            die('the internal pool is full: %d blocks wanted, %d found' % (n, len(out)))
        self.ip_allocated += out
        return out

    def replace_queue(self, offset, retired, xid, bitmap, base, limit):
        """Keep blocks retired by this transaction allocated through the next one.

        Blocks retired previously become available only after this transaction's
        replacements have been allocated. The old checkpoint can be read throughout.
        """
        oid, previous = self.queues[offset]
        for start, length in previous:
            if start < base or length > base + limit - start:
                die('free queue extent outside the allocation bitmap')
            for block in range(start, start + length):
                if not self._bit(bitmap, block - base):
                    die('queued block already free')
                self._set(bitmap, block - base, 0)
        blocks = sorted(retired)
        if len(set(blocks)) != len(blocks):
            die('block retired twice')
        runs = []
        for block in blocks:
            if not base <= block < base + limit or not self._bit(bitmap, block - base):
                die('retired block is not allocated')
            if runs and runs[-1][0] + runs[-1][1] == block:
                runs[-1][1] += 1
            else:
                runs.append([block, 1])
        tree = mkapfs.Tree(mkapfs.T_FREE_QUEUE, mkapfs.EPHEMERAL, fixed=(16, 8),
                           tree_flags=mkapfs.BTREE_EPHEMERAL | mkapfs.BTREE_ALLOW_GHOSTS)
        # A single block has a ghost value (an invalid TOC value offset).
        records = [(struct.pack('<QQ', xid, start), struct.pack('<Q', length) if length > 1 else b'')
                   for start, length in runs]
        if tree.plan(records) != 1:
            die('free queue needs more than one leaf')
        node = bytearray(tree.build([0], [oid])[0])
        for i, (_, value) in enumerate(records):
            if not value:
                struct.pack_into('<H', node, 56 + 4 * i + 2, INVALID)
        self.queue_nodes[oid] = node
        struct.pack_into('<Q', self.sm, offset, len(blocks))
        struct.pack_into('<Q', self.sm, offset + 16, xid if blocks else 0)

    def finish(self, xid, data_at):
        """Write out everything the space manager is made of, into fresh blocks, and return
        where its own object landed in the checkpoint data ring."""
        txn = self.txn
        # the chunk bitmap and the chunk-info block, both copied inside the internal pool
        new_bmap, new_cib = self.ip_alloc(2)
        self.ip_freed = [self.bmap_bno, self.cib_bno]
        self.replace_queue(200, self.ip_freed, xid, self.ip_bm, self.ip_base, self.ip_blocks)
        self.replace_queue(240, self.freed, xid, self.bmap, self.chunk_start, self.chunk_blocks)
        in_use = sum(bin(x).count('1') for x in self.bmap[:(self.chunk_blocks + 7) // 8])
        struct.pack_into('<QQIIQ', self.cib, 40, xid, self.chunk_start, self.chunk_blocks,
                         self.chunk_blocks - in_use, new_bmap)
        seal(self.cib, new_cib, xid, mkapfs.PHYSICAL | mkapfs.T_CIB)
        txn.put(new_bmap, bytes(self.bmap))
        txn.put(new_cib, bytes(self.cib))
        txn.note('chunk bitmaps (internal pool)')
        txn.note('chunk-info blocks (internal pool)')

        # the internal pool's own bitmap, into the next slot of its ring of 16
        slot = self.free_head
        if slot == INVALID:
            die('the internal pool bitmap ring has no free slot')
        nxt = struct.unpack_from('<H', self.sm, self.free_next_off + 2 * slot)[0]
        # the slot taken leaves the free list (invalid, as every used slot is), and the slot
        # given up goes on its end, which is where the next transaction but fifteen will find it
        struct.pack_into('<H', self.sm, self.free_next_off + 2 * slot, INVALID)
        struct.pack_into('<H', self.sm, self.free_next_off + 2 * self.free_tail, self.ip_slot)
        struct.pack_into('<H', self.sm, self.free_next_off + 2 * self.ip_slot, INVALID)
        self.free_head, self.free_tail = nxt, self.ip_slot
        struct.pack_into('<HH', self.sm, 320, self.free_head, self.free_tail)
        struct.pack_into('<H', self.sm, self.bitmap_off, slot)
        struct.pack_into('<Q', self.sm, self.xid_off, xid)
        txn.put(self.ip_bm_base + slot, bytes(self.ip_bm))
        txn.note('internal-pool bitmap copies (a ring of %d)' % self.ip_bmap_blocks)

        # the space manager itself: new totals, the new chunk-info block, into the data ring
        struct.pack_into('<Q', self.sm, 48 + 24, self.chunk_blocks - in_use)      # sm_free_count
        struct.pack_into('<Q', self.sm, self.cib_addr_off, new_cib)
        seal(self.sm, self.img.sm_oid, xid, mkapfs.EPHEMERAL | mkapfs.T_SPACEMAN)
        at = self.img.data_base + data_at
        txn.put(at, bytes(self.sm))
        txn.note('the space manager object (checkpoint data ring)')
        return at, self.sm_size // BS


# ---------------------------------------------------------------- the transaction

def resolve_parent(vol, path):
    parts = path.split('/')
    if (parts.pop(0) != '' or not parts or any(p in ('', '.', '..') or '\0' in p or
            len(p.encode('utf-8')) > 255 for p in parts)):
        die('expected an absolute path with ordinary filename components')
    parent = mkapfs.ROOT_DIR_INO
    for i, name in enumerate(parts):
        canonical = unicodedata.normalize('NFD', name)
        hits = [entry for entry in vol.dir_entries(parent)
                if unicodedata.normalize('NFD', entry[0]) == canonical]
        if len(hits) > 1:
            die('ambiguous directory record')
        if i == len(parts) - 1:
            return parent, name, hits[0] if hits else None
        if not hits or hits[0][2] != mkapfs.DT_DIR:
            die('parent directory does not exist')
        parent = hits[0][1]


def change_inode_name(value, parent, name, now):
    fixed = bytearray(value[:92])
    struct.pack_into('<Q', fixed, 0, parent)
    struct.pack_into('<Q', fixed, 32, now)
    count, used = struct.unpack_from('<HH', value, 92)
    at = 96 + 4 * count
    if at + used != len(value):
        die('unexpected inode extended-field size')
    fields = []
    replaced = 0
    for i in range(count):
        kind, flags, length = struct.unpack_from('<BBH', value, 96 + 4 * i)
        data = value[at:at + length]
        at += mkapfs.div_up(length, 8) * 8
        if kind == mkapfs.INO_EXT_TYPE_NAME:
            data = name.encode('utf-8') + b'\0'
            replaced += 1
        fields.append((kind, flags, data))
    if replaced != 1 or at != len(value):
        die('invalid inode extended fields')
    return bytes(fixed) + mkapfs.xfields(fields)


def edit_namespace(img, node, volume_sb, path, destination, new_file=None):
    """Insert the directory records and inodes together in the replacement leaf."""
    records = {k: node[va:va + vl] for k, _, _, va, vl in node_entries(node)}
    parent, name, found = resolve_parent(img.vol, path)
    now = time.time_ns()

    def update_parent(oid, delta):
        value = bytearray(records[mkapfs.jkey(oid, mkapfs.J_INODE)])
        nchildren = struct.unpack_from('<i', value, 56)[0] + delta
        if nchildren < 0:
            die('inconsistent child count')
        struct.pack_into('<i', value, 56, nchildren)
        struct.pack_into('<QQ', value, 24, now, now)
        records[mkapfs.jkey(oid, mkapfs.J_INODE)] = value

    if destination is None:
        if found:
            die('destination name already exists')
        oid = img.vol.next_obj_id
        parent_inode = img.vol.inode(parent)
        if oid < mkapfs.MIN_USER_INO or oid >= apfs.OBJ_ID_MASK or mkapfs.jkey(oid, mkapfs.J_INODE) in records:
            die('invalid next inode number')
        if new_file is None:
            mode, links, dtype, stream = stat.S_IFDIR | 0o755, 0, mkapfs.DT_DIR, None
            struct.pack_into('<Q', volume_sb, 0xc0, img.vol.num_directories + 1)
        else:
            mode, links, dtype = stat.S_IFREG | 0o644, 1, mkapfs.DT_REG
            size, runs = new_file
            stream = None
            if size:
                allocated = sum(count for _, count in runs) * BS
                stream = struct.pack('<QQQQQ', size, allocated, 0, 0, 0)
                records[mkapfs.jkey(oid, mkapfs.J_DSTREAM_ID)] = struct.pack('<I', 1)
                offset = 0
                for start, count in runs:
                    key = mkapfs.jkey(oid, mkapfs.J_FILE_EXTENT) + struct.pack('<Q', offset)
                    records[key] = struct.pack('<QQQ', count * BS, start, 0)
                    offset += count * BS
            struct.pack_into('<Q', volume_sb, 0xb8, img.vol.num_files + 1)
        key, value = mkapfs.inode_record(oid, parent, mode, parent_inode.owner,
                                         parent_inode.group, name, links, mkapfs.INODE_NO_RSRC_FORK,
                                         now, dstream=stream)
        records[key] = value
        key, value = mkapfs.directory_record(parent, name, oid, dtype, now)
        records[key] = value
        update_parent(parent, 1)
        struct.pack_into('<Q', volume_sb, 0xb0, oid + 1)
    else:
        if not found or found[2] != mkapfs.DT_REG:
            die('rename requires an existing regular file')
        oldname, oid, dtype = found
        if img.vol.inode(oid).nlink != 1:
            die('rename requires a singly linked file')
        target, newname, existing = resolve_parent(img.vol, destination)
        if existing:
            die('destination already exists')
        oldkey, _ = mkapfs.directory_record(parent, oldname, oid, dtype, now)
        newkey, _ = mkapfs.directory_record(target, newname, oid, dtype, now)
        value = records.pop(oldkey)
        if target != parent:
            struct.pack_into('<Q', value, 8, now)
        records[newkey] = value
        inode_key = mkapfs.jkey(oid, mkapfs.J_INODE)
        records[inode_key] = change_inode_name(records[inode_key], target, newname, now)
        if target != parent:
            update_parent(parent, -1)
            update_parent(target, 1)
        else:
            update_parent(parent, 0)

    def record_order(record):
        oid = struct.unpack_from('<Q', record[0])[0] & apfs.OBJ_ID_MASK
        return oid, mkapfs.Volume.sort_key(record)

    tree = mkapfs.Tree(mkapfs.T_FSTREE, mkapfs.VIRTUAL, tree_flags=mkapfs.BTREE_KV_NONALIGNED)
    if tree.plan(sorted(records.items(), key=record_order)) != 1:
        die('directory change needs a tree split')
    return bytearray(tree.build([0], [img.root_tree_oid])[0])


def plan_file_data(img, txn, sm, volume_sb, data):
    """Allocate data and a new extent-reference root before publishing the inode."""
    if not data:
        return [], None
    blocks = sm.alloc(mkapfs.div_up(len(data), BS))
    runs = []
    for block in blocks:
        if runs and block == runs[-1][0] + runs[-1][1]:
            runs[-1][1] += 1
        else:
            runs.append([block, 1])
    offset = 0
    for start, count in runs:
        size = count * BS
        txn.put(start, data[offset:offset + size].ljust(size, b'\0'))
        offset += size
    txn.note('new file data blocks', len(blocks))
    old = img.vol.extentref_tree_oid
    node = txn.read(old)
    one_node_tree(node, 'extent-reference tree')
    if not apfs.checksum_ok(node) or apfs.obj_hdr(node)[0] != old:
        die('invalid extent-reference root')
    records = [(key, bytes(node[va:va + vl])) for key, _, _, va, vl in node_entries(node)]
    oid = img.vol.next_obj_id
    for start, count in runs:
        records.append((mkapfs.jkey(start, mkapfs.J_EXTENT),
                        struct.pack('<QQI', count | (mkapfs.KIND_NEW << 60), oid, 1)))
    records.sort(key=lambda item: struct.unpack('<Q', item[0])[0])
    tree = mkapfs.Tree(mkapfs.T_BLOCKREF, mkapfs.PHYSICAL,
                       tree_flags=mkapfs.BTREE_PHYSICAL | mkapfs.BTREE_KV_NONALIGNED)
    if tree.plan(records) != 1:
        die('file creation needs an extent-reference tree split')
    new, = sm.alloc(1)
    root = bytearray(tree.build([new], [new])[new])
    seal(root, new, img.xid + 1, mkapfs.PHYSICAL | mkapfs.T_BTREE, mkapfs.T_BLOCKREF)
    txn.put(new, root)
    struct.pack_into('<Q', volume_sb, 144, new)
    struct.pack_into('<Q', volume_sb, 0x58, img.vol.alloc_count + len(blocks))
    txn.note('extent-reference tree roots')
    return runs, old


def transact(path, file_path, field, stop_after=None, destination=None, file_data=None):
    txn = Txn(path)
    try:
        img = Image(path)
        try:
            return plan_and_commit(img, txn, file_path, field, stop_after, destination, file_data)
        finally:
            img.close()
    finally:
        txn.f.close()


def plan_and_commit(img, txn, file_path, field, stop_after, destination, file_data):
    xid = img.xid + 1

    # -- the record to change
    fs_root = img.vol.omap.lookup(img.root_tree_oid, img.xid)
    fs_node = txn.read(fs_root)
    one_node_tree(fs_node, 'the file-system tree')
    vol_sb = bytearray(img.vol_blk)
    sm = Spaceman(txn, img)
    # Older descriptor slots must cease advertising a checkpoint before its
    # released blocks may be reused. Preserve the latest and its predecessor.
    for i in range(img.desc_blocks):
        bno = img.desc_base + i
        desc = txn.read(bno)
        if desc[32:36] == b'NXSB' and apfs.checksum_ok(desc) and apfs.obj_hdr(desc)[1] < img.xid - 1:
            txn.put(bno, bytes(BS))
    txn.barriers.add(len(txn.pending))

    old_extent_root = None
    data_blocks = 0
    if field == 'mod_time':
        oid, _dtype = img.vol.lookup(file_path) or die('%s: no such path' % file_path)
        key = mkapfs.jkey(oid, mkapfs.J_INODE)
        hit = [e for e in node_entries(fs_node) if e[0] == key]
        if len(hit) != 1:
            die('expected one inode record')
        v_at = hit[0][3]
        was = struct.unpack_from('<Q', fs_node, v_at + 24)[0]
        struct.pack_into('<Q', fs_node, v_at + 24, was + 1000000000)
    elif field == 'create':
        runs, old_extent_root = plan_file_data(img, txn, sm, vol_sb, file_data)
        data_blocks = sum(count for _, count in runs)
        fs_node = edit_namespace(img, fs_node, vol_sb, file_path, None, (len(file_data), runs))
    elif field in ('mkdir', 'rename'):
        fs_node = edit_namespace(img, fs_node, vol_sb, file_path, destination)
    else:
        die('unknown transaction operation')

    # -- fresh blocks for everything from the record up to the container superblock
    new_fs, new_vol_omap_tree, new_vol_omap, new_vol_sb, new_nx_omap_tree, new_nx_omap = sm.alloc(6)

    # the file-system tree's node: a virtual object, so the same identifier at a new address
    seal(fs_node, img.root_tree_oid, xid, mkapfs.VIRTUAL | mkapfs.T_BTREE, mkapfs.T_FSTREE)
    txn.put(new_fs, bytes(fs_node))
    txn.note('file-system tree nodes')

    # the volume's object map: the entry for that node now points at the new address.  The entry
    # is replaced rather than added -- with no snapshot, nothing needs the version before.
    vol_omap = txn.read(img.vol_omap_bno)
    vo_tree_bno = struct.unpack_from('<Q', vol_omap, 48)[0]
    vo_tree = txn.read(vo_tree_bno)
    one_node_tree(vo_tree, "the volume's object map")
    patched = 0
    for k, ko, kl, va, vl in node_entries(vo_tree):
        if struct.unpack_from('<Q', k, 0)[0] == img.root_tree_oid:
            struct.pack_into('<Q', vo_tree, ko + 8, xid)                # the key's transaction
            struct.pack_into('<Q', vo_tree, va + 8, new_fs)             # ov_paddr
            patched += 1
    if patched != 1:
        die("the volume's object map has %d entries for the tree root, not one" % patched)
    seal(vo_tree, new_vol_omap_tree, xid, mkapfs.PHYSICAL | mkapfs.T_BTREE, mkapfs.T_OMAP)
    txn.put(new_vol_omap_tree, bytes(vo_tree))
    txn.note("object-map tree nodes (volume)")
    struct.pack_into('<Q', vol_omap, 48, new_vol_omap_tree)
    seal(vol_omap, new_vol_omap, xid, mkapfs.PHYSICAL | mkapfs.T_OMAP)
    txn.put(new_vol_omap, bytes(vol_omap))
    txn.note("object-map objects (volume)")

    # the volume superblock: a virtual object too
    struct.pack_into('<Q', vol_sb, 128, new_vol_omap)
    metadata_blocks = 4 + int(old_extent_root is not None)
    struct.pack_into('<QQ', vol_sb, 0xe0, img.vol.blocks_alloced + metadata_blocks + data_blocks,
                     img.vol.blocks_freed + metadata_blocks)
    stamp = time.time_ns()
    struct.pack_into('<Q', vol_sb, 0x100, stamp)
    struct.pack_into('<32sQQ', vol_sb, 0x140, WRITER, stamp, xid)
    seal(vol_sb, img.vol_oid, xid, mkapfs.VIRTUAL | mkapfs.T_FS)
    txn.put(new_vol_sb, bytes(vol_sb))
    txn.note('volume superblocks')

    # the container's object map: the same for the volume superblock
    nx_omap = txn.read(img.nx_omap_bno)
    nxo_tree_bno = struct.unpack_from('<Q', nx_omap, 48)[0]
    nxo_tree = txn.read(nxo_tree_bno)
    one_node_tree(nxo_tree, "the container's object map")
    patched = 0
    for k, ko, kl, va, vl in node_entries(nxo_tree):
        if struct.unpack_from('<Q', k, 0)[0] == img.vol_oid:
            struct.pack_into('<Q', nxo_tree, ko + 8, xid)
            struct.pack_into('<Q', nxo_tree, va + 8, new_vol_sb)
            patched += 1
    if patched != 1:
        die("the container's object map has %d entries for the volume, not one" % patched)
    seal(nxo_tree, new_nx_omap_tree, xid, mkapfs.PHYSICAL | mkapfs.T_BTREE, mkapfs.T_OMAP)
    txn.put(new_nx_omap_tree, bytes(nxo_tree))
    txn.note('object-map tree nodes (container)')
    struct.pack_into('<Q', nx_omap, 48, new_nx_omap_tree)
    seal(nx_omap, new_nx_omap, xid, mkapfs.PHYSICAL | mkapfs.T_OMAP)
    txn.put(new_nx_omap, bytes(nx_omap))
    txn.note('object-map objects (container)')

    sm.freed = [fs_root, vo_tree_bno, img.vol_omap_bno, img.vol_bno, nxo_tree_bno, img.nx_omap_bno]

    if old_extent_root is not None:
        sm.freed.append(old_extent_root)

    # -- the ephemeral objects, copied into the data ring.  They have to lie there in the order
    # the checkpoint map names them and with no gap, starting at the index the superblock gives:
    # that is what makes a checkpoint's data a single extent of the ring.
    eph = []
    data_index = img.data_next % img.data_blocks
    data_at = data_index
    if data_index + sum(size // BS for _, _, size, _, _ in sm.maps) > img.data_blocks:
        die('ephemeral objects would straddle the data ring')
    for t, st, size, o, paddr in sm.maps:
        if (t & 0xffff) == mkapfs.T_SPACEMAN:
            at, blocks = sm.finish(xid, data_at)
            eph.append((at, t, st, size, o))
            data_at += blocks
            continue
        blk = sm.queue_nodes[o] if st == mkapfs.T_FREE_QUEUE else txn.read(paddr, size // BS)
        at = img.data_base + data_at
        seal(blk, o, xid, t, st)
        txn.put(at, bytes(blk))
        eph.append((at, t, st, size, o))
        data_at += size // BS
        txn.note('ephemeral objects copied into the data ring')

    # -- the checkpoint map, then the container superblock: the commit
    desc_at = img.desc_next % img.desc_blocks
    cpm = bytearray(BS)
    struct.pack_into('<II', cpm, 32, 1, len(eph))               # the last map of the checkpoint
    for i, (at, t, st, size, o) in enumerate(eph):
        struct.pack_into('<IIIIQQQ', cpm, 40 + 40 * i, t, st, size, 0, 0, o, at)
    seal(cpm, img.desc_base + desc_at, xid, mkapfs.PHYSICAL | mkapfs.T_CPMAP)
    txn.put(img.desc_base + desc_at, bytes(cpm))
    txn.note('checkpoint maps (descriptor ring)')

    nx = bytearray(img.nx_blk)
    struct.pack_into('<Q', nx, 96, xid + 1)                     # nx_next_xid
    struct.pack_into('<Q', nx, 160, new_nx_omap)
    struct.pack_into('<IIII', nx, 128, (desc_at + 2) % img.desc_blocks,
                     data_at % img.data_blocks, desc_at, 2)
    struct.pack_into('<II', nx, 144, data_index, data_at - data_index)
    seal(nx, 1, xid, mkapfs.EPHEMERAL | mkapfs.T_NX)
    txn.barriers.add(len(txn.pending))
    txn.put(img.desc_base + (desc_at + 1) % img.desc_blocks, bytes(nx))
    txn.note('container superblocks (the commit)')

    # Block zero holds a copy of the container superblock, which a filesystem puts back only
    # when it is unmounted cleanly: with an older copy there apfsck -c says, rightly, that the
    # volume was not unmounted cleanly, while apfsck -w still finds it sound.  It is written
    # last and is not part of the commit -- and it is the one block in all of this whose tearing
    # is not harmless, because apfs_nx_open() takes the block size and where the descriptor ring
    # is from it without checking its checksum first.
    txn.barriers.add(len(txn.pending))
    txn.put(0, bytes(nx))
    txn.note('block zero, the copy a clean unmount leaves (not part of the commit)')

    written = txn.commit(stop_after)
    return xid, txn.touched, written, len(txn.pending), sm


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('image')
    parser.add_argument('path')
    ops = parser.add_mutually_exclusive_group()
    ops.add_argument('--field', choices=['mod_time'], default='mod_time')
    ops.add_argument('--mkdir', action='store_true')
    ops.add_argument('--create-file', metavar='SOURCE', help='create a new regular file from SOURCE')
    ops.add_argument('--rename-to', metavar='DESTINATION')
    parser.add_argument('--stop-after', type=int)
    args = parser.parse_args(argv)
    field = args.field
    file_data = None
    if args.create_file is not None:
        field = 'create'
        fd = os.open(args.create_file, os.O_RDONLY | os.O_NONBLOCK)
        with os.fdopen(fd, 'rb') as source:
            if not stat.S_ISREG(os.fstat(source.fileno()).st_mode):
                parser.error('--create-file requires a regular source file')
            # The test allocator handles one APFS chunk, at most BS * 8 blocks.
            limit = min(os.stat(args.image).st_size, BS * 8 * BS)
            file_data = source.read(limit + 1)
            if len(file_data) > limit:
                parser.error('source exceeds the test image capacity')
    elif args.mkdir:
        field = 'mkdir'
    elif args.rename_to is not None:
        field = 'rename'
    if args.stop_after is not None and args.stop_after < 0:
        parser.error('--stop-after requires a non-negative number of writes')
    path = args.image
    xid, touched, written, total, sm = transact(path, args.path, field, args.stop_after, args.rename_to, file_data)
    print('%s: transaction %d: %d of %d blocks written%s'
          % (path, xid, written, total, ' (stopped on purpose)' if written < total else ''))
    print('  what one changed record came to:')
    for what in sorted(touched):
        print('    %-50s %d' % (what, touched[what]))
    print('    %-50s %d' % ('blocks allocated', len(sm.allocated) + len(sm.ip_allocated)))
    print('    %-50s %d' % ('blocks queued for later release', len(sm.freed) + len(sm.ip_freed)))
    print('    %-50s %s' % ('free queues kept', 'main and internal pool'))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
