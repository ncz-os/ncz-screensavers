#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Minimal layer-shell peer for testing the renderer over a socketpair."""
import array
import mmap
import os
import socket
import struct
import sys

peer = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM, 0, fileno=int(sys.argv[1]))
objects = {1: "display"}
globals_ = ["wl_compositor", "wl_shm", "zwlr_layer_shell_v1"]
input_bytes = bytearray()
fds = []
pools = {}
buffers = {}
attached = current = None
damage = 0
width, height = 1920, 1080


def reply(obj, opcode, *args):
    data = bytearray()
    for arg in args:
        if isinstance(arg, str):
            value = arg.encode() + b"\0"
            data.extend(struct.pack("=I", len(value)) + value + b"\0" * (-len(value) % 4))
        else:
            data.extend(struct.pack("=I", arg))
    peer.sendmsg([struct.pack("=II", obj, ((len(data) + 8) << 16) | opcode), data])


def delete(obj):
    del objects[obj]
    reply(1, 1, obj)


def handle(obj, op, a):
    global attached, current, damage
    role = objects[obj]
    values = struct.unpack(f"={len(a) // 4}I", a)
    if role == "display":
        (new_id,) = values
        if op == 0:
            reply(new_id, 0, 1)
            reply(1, 1, new_id)
        else:
            objects[new_id] = "registry"
            for index, name in enumerate(globals_, 1):
                reply(new_id, 0, index, name, 1)
    elif role == "registry":
        name, length = values[:2]
        ver, new_id = values[-2:]
        objects[new_id] = globals_[name - 1]
        if objects[new_id] == "wl_shm":
            reply(new_id, 0, 1)
    elif role == "wl_compositor":
        assert op == 0
        objects[values[0]] = "surface"
    elif role == "zwlr_layer_shell_v1":
        objects[values[0]] = "layer"
        objects["layer_id"] = values[0]
    elif role == "wl_shm":
        cid, size = values
        objects[cid] = "pool"
        pools[cid] = fds.pop(0), size
    elif role == "pool" and op == 0:
        cid, offset, w, h, stride, fmt = values
        assert (offset, w, h, stride, fmt) == (0, width, height, width * 4, 1)
        fd, size = pools[obj]
        buffers[cid] = mmap.mmap(fd, size, access=mmap.ACCESS_READ)
        objects[cid] = "buffer"
    elif role == "pool" and op == 1:
        os.close(pools.pop(obj)[0])
        delete(obj)
    elif role == "buffer":
        buffers.pop(obj).close()
        delete(obj)
    elif role == "surface":
        if op == 1:
            attached = values[0]
        elif op == 2:
            damage += values[2] * values[3]
        elif op == 6:
            if attached is None:
                reply(objects["layer_id"], 0, 1, width, height)
                return
            assert attached != current
            mp = buffers[attached]
            bg = mp[:4]
            has_text = any(mp[i:i+4] != bg for i in range(0, len(mp), 4))
            print(attached, damage, int(has_text), flush=True)
            if current is not None:
                reply(current, 0)
            current, attached, damage = attached, None, 0


while True:
    data, anc, _, _ = peer.recvmsg(16384, socket.CMSG_SPACE(40))
    if not data:
        break
    input_bytes.extend(data)
    for level, kind, fds_ in anc:
        assert (level, kind) == (socket.SOL_SOCKET, socket.SCM_RIGHTS)
        fds.extend(array.array("i", fds_))
    while len(input_bytes) >= 8:
        obj, op = struct.unpack_from("=II", input_bytes)
        size, op = op >> 16, op & 0xffff
        if size > len(input_bytes):
            break
        handle(obj, op, input_bytes[8:size])
        del input_bytes[:size]
