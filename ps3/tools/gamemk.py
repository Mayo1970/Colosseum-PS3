#!/usr/bin/env python3
"""Make rules for the "object<TAB>source<TAB>flags" lines of sources.txt; cc.py writes <object>.status: gamemk.py <sources.txt> <build>
After a change of tools/cc.py or include/ps3_game.h, rebuild with "make -B objs"."""
import re
import sys

sources, build = sys.argv[1:]
objs = []
for line in open(sources):
    name, src, flags = line.rstrip("\n").split("\t")
    obj = "%s/game/%s.o" % (build, name)
    objs.append(obj)
    if src.endswith(".battle.json"):
        print("%s: ../src/%s tools/battle.py tools/compile_battle_scripts.py tools/battle_script_format.py tools/layout.py" % (obj, src))
        print("\tpython3 tools/battle.py $(PREFIX)as $< $@")
        continue
    flags = re.sub(r"-I(\S+)", r"-I../\1", flags)
    if name == "game/main":
        flags += " -Dmain=ps3_game_main"
    print("%s: ../src/%s $(PLUGIN)" % (obj, src))
    print("\t@python3 tools/cc.py $(CC) $@ $< $(GAME_FLAGS) %s" % flags)
# The SDK's movie player: only its decoders come from sdk/thp.c.
for name in ("THPPlayer", "THPRead", "THPDraw", "THPAudioDecode", "THPVideoDecode"):
    obj = "%s/game/dolphin/thp/%s.o" % (build, name)
    objs.append(obj)
    print("%s: ../src/dolphin/thp/%s.c $(PLUGIN)" % (obj, name))
    print("\t@python3 tools/cc.py $(CC) $@ $< $(GAME_FLAGS) -I../src/dolphin/thp")
print("GAME_OBJS := " + " ".join(objs))
