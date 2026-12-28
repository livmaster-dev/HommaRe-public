#!/usr/bin/env python3
"""make_map.py DATA.PAK OUT.h5u [SECTION:SLEEP...] - the benchmark's map: the game's own SS2 with
this folder's scripts. Built from the player's game files; never shipped."""
import re
import sys
import zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
MAP = "Maps/SingleMissions/SS2/"
SCRIPT = """<?xml version="1.0" encoding="UTF-8"?>
<Script ObjectRecordID="1000412">
	<FileName href="bench_combat.lua"/>
	<ScriptText/>
</Script>
"""


def name_town(match):
    """The player's town gets a name, so that the script can send the hero in."""
    town = match[0]
    if "/MapObjects/Inferno.(AdvMapTownShared)" not in town:
        return town
    return re.sub(r"<Name/>|<Name></Name>", "<Name>BenchTown</Name>", town, count=1)


def longer(script, name, more):
    """The script with a section's sleep that much longer."""
    script, n = re.subn(rf'((?:view|mark)\("{name}"[^\n]*?)(\d+)(\);)', lambda m: f"{m[1]}{int(m[2]) + more}{m[3]}",
                        script, count=1)
    return script, n


def main():
    data, out = sys.argv[1:3]
    scripts = {name: (HERE / name).read_text() for name in ("map.lua", "combat.lua")}
    for name, more in (a.split(":") for a in sys.argv[3:]):
        file = "combat.lua" if name == "battle" else "map.lua"
        scripts[file], found = longer(scripts[file], name, int(more))
        if not found:
            sys.exit(f"no section {name}")
    with zipfile.ZipFile(data) as pak:
        world = pak.read(MAP + "SS2.xdb").decode("latin1")
    world = re.sub(r"<AdvMapTown\b.*?</AdvMapTown>", name_town, world, flags=re.S)
    if world.count("BenchTown") != 1:
        sys.exit("the map's Inferno town was not found")
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as mod:
        mod.writestr(MAP + "SS2.xdb", world.encode("latin1"))
        mod.writestr(MAP + "ss2_script.lua", scripts["map.lua"])
        mod.writestr(MAP + "bench_combat.lua", scripts["combat.lua"])
        mod.writestr(MAP + "bench_combat.xdb", SCRIPT)


main()
