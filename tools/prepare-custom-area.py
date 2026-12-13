#!/usr/bin/env python3
"""Build a Spikeout collision grid for a rectangular test Area."""

import argparse
import json
import math
import struct
from pathlib import Path


WORK_RAM_SIZE = 0x800000
GRID_POINTER = 0x106168
CELLS_PER_UNIT = 2
ENTRY_FLOOR = 0x80000162
WAVE_FLOOR = 0x80000164
AREA_ENCOUNTER_BITS = 0x284


def decor_positions(area):
    decor = area.get("decor")
    if decor is None:
        return ()
    left, near, right, far = area["bounds"]
    house_z = decor["house_z"]
    last_wave = area["encounters"][1]
    spawn_z = sum(enemy["position"][2] for enemy in last_wave) / len(last_wave)
    if not near < house_z < spawn_z < far:
        raise ValueError("the house must stand between the rear wall and last wave")
    centre = (left + right) / 2
    tree_dx, tree_z = decor.get("tree_offset", (0, (spawn_z - house_z) / 2))
    return centre + tree_dx, house_z + tree_z, centre, house_z


def compile_grid(area, base, gate_index):
    left, near, right, far = area["bounds"]
    gate_left, gate_right = area["gate"]
    height = area["floor"]
    wave_line = area.get("wave_line")
    if not all(math.isfinite(value) for value in (left, near, right, far, height)):
        raise ValueError("bounds and floor height must be finite")
    if not (left < gate_left < gate_right < right and near < far):
        raise ValueError("the exit must fit within the far wall")
    if not all(value * CELLS_PER_UNIT == int(value * CELLS_PER_UNIT)
               for value in (left, near, right, far)):
        raise ValueError("bounds must align to half-unit cells")
    if wave_line is not None and not (near < wave_line < far and wave_line * CELLS_PER_UNIT % 1 == 0):
        raise ValueError("the wave line must be inside the area and align to a half-unit cell")

    # The padding gives floor and wall queries a cell beyond each wall.
    x0, z0, x1, z1 = left - 1, near - 1, right + 1, far + 1
    columns = int((x1 - x0) * CELLS_PER_UNIT)
    rows = int((z1 - z0) * CELLS_PER_UNIT)
    if columns * rows > WORK_RAM_SIZE // 4:
        raise ValueError("the collision grid is too large")

    blob = bytearray(32)

    def append(fmt, *values):
        address = base + len(blob)
        blob.extend(struct.pack(">" + fmt, *values))
        return address

    # Normals face the playable floor. The collision engine treats walls
    # as one sided and takes the material/object index from the flags word.
    gate_flags = 0x70000 | (gate_index << 8) if gate_index else 0
    edges = (
        (1, 0, left, near, left, far, 0),
        (-1, 0, right, near, right, far, 0),
        (0, 1, left, near, right, near, 0),
        (0, -1, left, far, gate_left, far, 0),
        (0, -1, gate_right, far, gate_left, far, gate_flags),
        (0, -1, gate_right, far, right, far, 0),
    )
    obstacles = [area["obstacle"]] if "obstacle" in area else []
    if positions := decor_positions(area):
        tree_x, tree_z, house_x, house_z = positions
        tree = area["decor"]["tree_half_extent"]
        hx, hz = area["decor"]["house_half_extent"]
        obstacles.extend(((tree_x - tree, tree_z - tree, tree_x + tree, tree_z + tree),
                          (house_x - hx, house_z - hz, house_x + hx, house_z + hz)))
    for ox0, oz0, ox1, oz1 in obstacles:
        if not (left < ox0 < ox1 < right and near < oz0 < oz1 < far):
            raise ValueError("the obstacle must fit inside the Area")
        # A prop's wall normals face out toward the playable floor.
        edges += (
            (-1, 0, ox0, oz1, ox0, oz0, 0),
            (1, 0, ox1, oz0, ox1, oz1, 0),
            (0, -1, ox0, oz0, ox1, oz0, 0),
            (0, 1, ox1, oz1, ox0, oz1, 0),
        )
    wall_addresses = [append("I10f", flags, nx, nz, ax, height, az,
                             bx, height, bz, 5, 5)
                      for nx, nz, ax, az, bx, bz, flags in edges]
    walls = append(f"{len(wall_addresses)}I", *wall_addresses)
    header = append("ii4fII", 0, 0, x0, z0, x1, z1, columns, rows)
    wall_list = append(f"{len(edges) + 1}H", *range(len(edges)), 0xFFFF)
    if len(blob) % 4:
        append("H", 0)
    plane = append("I4fI", ENTRY_FLOOR, height, 0, 1, 0, wall_list)
    append("I", 0xFFFFFFFF)
    wave_plane = plane
    if wave_line is not None:
        wave_plane = append("I4fI", WAVE_FLOOR, height, 0, 1, 0, wall_list)
        append("I", 0xFFFFFFFF)
    cells = base + len(blob)
    for row in range(rows):
        address = wave_plane if wave_line is not None and z0 + row / CELLS_PER_UNIT >= wave_line else plane
        blob.extend(struct.pack(">I", address) * columns)
    struct.pack_into(">8I", blob, 0, cells, plane, walls, header,
                     0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF)
    if base + len(blob) > WORK_RAM_SIZE:
        raise ValueError("the collision grid does not fit at the chosen address")
    return blob


def compile_encounters(area, base, exit_gate=None, *, host_exit=False):
    """Produce Area interpreter records and their two spawn lists."""
    first, second = area["encounters"]
    ids = [enemy["id"] for enemy in first + second]
    if len(ids) != len(set(ids)) or not (1 <= len(first) <= 8 and 1 <= len(second) <= 8):
        raise ValueError("each encounter needs 1–8 enemies with distinct IDs")
    data = bytearray()
    addresses = []
    for group in (first, second):
        addresses.append(base + len(data))
        for enemy in group:
            x, y, z = enemy["position"]
            left, near, right, far = area["bounds"]
            if not (left < x < right and near < z < far and math.isfinite(y)):
                raise ValueError("enemy spawn is outside the area")
            enemy_id, archetype, health = enemy["id"], enemy["type"], enemy["health"]
            boss = enemy.get("boss", False)
            spawn_kind = enemy.get("spawn_kind", 4 if boss else 1)
            if not (0 < enemy_id <= 0xFFFF and 0 <= archetype <= 0xFF and 0 < health <= 0xFFFF
                    and 0 <= spawn_kind <= 0xFF):
                raise ValueError("enemy ID, type or health is outside its native field")
            archetype = (archetype << 24) | (spawn_kind << 16)
            if boss:
                health_flags, activation = 0x40000000, 0x002D0000
            else:
                health_flags, activation = 0x80000000, 0x00030000
            data.extend(struct.pack(">I3f6I", 0, x, y, z, health_flags | health,
                                    archetype | enemy_id, activation, 0, 0, 0x0F000000))
        data.extend(struct.pack(">I", 0xFFFFFFFF))

    target_address = base + len(data)
    if exit_gate:
        gate_left, gate_right = area["gate"]
        far = area["bounds"][3]
        data.extend(struct.pack(">3f", (gate_left + gate_right) / 2, area["floor"] + 1.6, far - 0.5))
    script_address = base + len(data)

    def remember_defeats(enemies, bit_offset):
        mask = 0
        for index, enemy in enumerate(enemies):
            bit = 1 << (bit_offset + index)
            mask |= bit
            data.extend(struct.pack(">4BHH", 1, 0, 8, 0, enemy["id"], 0))
            data.extend(struct.pack(">4BHHI", 2, 0x16, 12, 0, AREA_ENCOUNTER_BITS, 0, bit))
        data.extend(struct.pack(">4BHHI", 1, 0x0E, 12, 0, AREA_ENCOUNTER_BITS, 0, mask))

    # Record each defeat individually. The native enemy lookup stops seeing
    # an enemy when its slot is freed, which may happen long before its peers
    # are defeated.
    data.extend(bytes.fromhex("01 09 04 00"))
    data.extend(struct.pack(">4BHHI", 2, 0x17, 12, 0, AREA_ENCOUNTER_BITS, 0, 0x00FFFF00))
    data.extend(struct.pack(">4BI", 2, 2, 8, 0, addresses[0]))
    remember_defeats(first, 8)
    if "wave_line" in area:
        zone = WAVE_FLOOR & 0x0F0F
        data.extend(struct.pack(">4B4H", 1, 2, 12, 0, zone, 0xFFFF, 0xFFFF, 0))
    data.extend(struct.pack(">4BI", 2, 2, 8, 0, addresses[1]))
    if exit_gate:
        gate_object, next_area = exit_gate
        remember_defeats(second, 16)
        # Enter the native gate phase and give its arrow the authored target.
        data.extend(struct.pack(">4BI", 2, 0x2D, 8, 0, target_address))
        data.extend(bytes.fromhex("02 2c 0c 06 00 00 00 02 ff 00 00 00 "
                                  "02 06 08 10 07 bf 00 00 02 2e 08 ff 80 00 00 00"))
        data.extend(struct.pack(">4BI", 2, 3, 8, 0x0A, gate_object))
        # A native object reports the destruction. Action 0x35 hands off
        # through the original results Area.
        if not host_exit:
            data.extend(struct.pack(">4BI", 1, 0x0C, 8, gate_object, 0x04000000))
            data.extend(bytes.fromhex("02 33 04 02 02 34 04 30"))
            data.extend(bytes((2, 0x35, 4, next_area)))
    data.extend(bytes(4))
    if base + len(data) > WORK_RAM_SIZE:
        raise ValueError("the encounters do not fit at the chosen address")
    return data, script_address


def add_platform(area, base, blob):
    platform = area.get("platform")
    if platform is None:
        return
    platform_left, platform_far, stair_run, rise = platform
    left, near, right, far = area["bounds"]
    height = area["floor"]
    if not (stair_run > 0 and left < platform_left - stair_run < platform_left < right and
            near < platform_far < platform_far + stair_run < far and
            math.isfinite(rise) and rise > 0 and
            all(value * CELLS_PER_UNIT % 1 == 0 for value in (platform_left, platform_far, stair_run))):
        raise ValueError("platform and stairs must fit the Area and align to half-unit cells")

    cells, first_plane, _, header = struct.unpack_from(">4I", blob)
    wall_list = struct.unpack_from(">I", blob, first_plane - base + 20)[0]
    x0, z0, _, _, columns, _ = struct.unpack_from(">4fII", blob, header - base + 8)
    first_column = int((platform_left - x0) * CELLS_PER_UNIT)
    left_column = int((left - x0) * CELLS_PER_UNIT)
    end_column = int((right - x0) * CELLS_PER_UNIT)
    first_row = int((near - z0) * CELLS_PER_UNIT)
    platform_end_row = int((platform_far - z0) * CELLS_PER_UNIT)
    steps = int(stair_run * CELLS_PER_UNIT)
    mirror = area.get("mirror_platform", False)
    if mirror and 2 * (end_column - first_column + steps) > end_column - left_column:
        raise ValueError("mirrored terraces overlap")
    wave = area.get("wave_line")
    planes = {}
    # Put the new planes after the encounter records. The addresses already
    # held by save states (including the Area script) stay valid.
    for row in range(first_row, platform_end_row + steps):
        z = z0 + row / CELLS_PER_UNIT
        flags = WAVE_FLOOR if wave is not None and z >= wave else ENTRY_FLOOR
        for column in range(first_column - steps, end_column):
            # Each tread wraps the two exposed sides and their shared corner.
            depth = max(0, first_column - column, row - platform_end_row + 1)
            key = (flags, depth)
            if key not in planes:
                floor = height + rise - rise * depth / (steps + 1)
                planes[key] = base + len(blob)
                blob.extend(struct.pack(">I4fII", flags, floor, 0, 1, 0, wall_list, 0xFFFFFFFF))
            struct.pack_into(">I", blob, cells - base + (row * columns + column) * 4, planes[key])
            if mirror:
                reflected = left_column + end_column - 1 - column
                struct.pack_into(">I", blob, cells - base + (row * columns + reflected) * 4, planes[key])


def write_header(course, file):
    lines = ["// Generated from assets/custom-stage/test-course.json.", "#pragma once",
             "namespace m3::games::test_course_data {"]
    # The longer corridor's half-unit grid lives above the legacy Area data
    # and the setup/route scripts. The boss room keeps its original addresses.
    for name, base, limit, next_area in (("corridor", 0x5A8000, 0x5B1000, 17),
                                         ("boss", 0x5A4800, 0x5A7D00, 86)):
        area = course[name]
        grid = compile_grid(area, base, 1)
        encounter, script = compile_encounters(area, base + len(grid), (13, next_area), host_exit=True)
        grid.extend(encounter)
        add_platform(area, base, grid)
        if base + len(grid) > limit:
            raise ValueError(f"{name} exceeds its reserved memory range")
        lines.append(f"inline constexpr unsigned {name}_base = 0x{base:x};")
        lines.append(f"inline constexpr unsigned {name}_script = 0x{script:x};")
        decor = ()
        if positions := decor_positions(area):
            tree_x, tree_z, house_x, house_z = positions
            decor = (tree_z, house_z, tree_x - house_x)
        mirror = "true" if area.get("mirror_platform", False) else "false"
        lines.append(f"inline constexpr TestCourseLayout {name}_layout{{" +
                     ", ".join(f"{float(value)}f" for value in (*area["bounds"], area["floor"], *area["gate"])) +
                     ", {" + ", ".join(f"{float(value)}f" for value in
                                       area.get("platform", [])) + "}, {" +
                     ", ".join(f"{float(value)}f" for value in decor) + "}, " + mirror + "};")
        lines.append(f"inline constexpr unsigned char {name}_data[] = {{")
        for offset in range(0, len(grid), 20):
            lines.append("    " + ", ".join(f"0x{byte:02x}" for byte in grid[offset:offset + 20]) + ",")
        lines.append("};")
    lines.append("} // namespace m3::games::test_course_data")
    file.write_text("\n".join(lines) + "\n", encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("course", type=Path)
    parser.add_argument("area")
    parser.add_argument("output", type=Path)
    parser.add_argument("--address", type=lambda value: int(value, 0))
    parser.add_argument("--header", action="store_true", help="write the built-in course data header")
    parser.add_argument("--gate-index", type=int, choices=range(256), default=0, metavar="0-255")
    parser.add_argument("--encounters", action="store_true", help="append the native encounter script")
    parser.add_argument("--gate-object", type=int, help="existing native gate object slot for offline testing")
    parser.add_argument("--next-area", type=int, help="experimental Area target for the exit script")
    args = parser.parse_args()
    if args.header:
        if args.area != "all":
            parser.error("--header requires the 'all' Area selector")
        write_header(json.loads(args.course.read_text(encoding="utf-8")), args.output)
        return
    if args.address is None or not 0 <= args.address < WORK_RAM_SIZE or args.address % 4:
        parser.error("--address must be a four-byte-aligned main RAM address")
    exit_gate = None
    if args.gate_object is not None or args.next_area is not None:
        if (not args.encounters or not args.gate_index or args.gate_object is None or args.next_area is None
                or not 1 <= args.gate_object <= 255 or not 0 <= args.next_area <= 96):
            parser.error("an exit requires --encounters, a nonzero --gate-index, --gate-object (1–255) and --next-area (0–96)")
        exit_gate = args.gate_object, args.next_area

    try:
        course = json.loads(args.course.read_text(encoding="utf-8"))
        area = course[args.area]
        grid = compile_grid(area, args.address, args.gate_index)
        script = None
        if args.encounters:
            data, script = compile_encounters(area, args.address + len(grid), exit_gate)
            grid.extend(data)
        add_platform(area, args.address, grid)
        if args.address + len(grid) > WORK_RAM_SIZE:
            raise ValueError("the Area does not fit at the chosen address")
    except (KeyError, TypeError, ValueError, struct.error) as exc:
        parser.error(str(exc))

    args.output.write_bytes(grid)
    pointer = args.output.with_suffix(args.output.suffix + ".pointer")
    pointer.write_bytes(struct.pack(">I", args.address))
    print(f"{args.area}: {len(grid)} bytes at {args.address:06x}, pointer at {GRID_POINTER:06x}")
    if script is not None:
        print(f"encounter script at {script:06x}")


if __name__ == "__main__":
    main()
