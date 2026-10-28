# Rebuilds only M_PierStone (as build_allopts_assets.py now makes it) and deletes the unused M_GroundMist.
#   UnrealEditor-Cmd <uproject> -run=pythonscript -script="<repo>/Tools/fix_pier_stone.py"   (editor closed)
# M_PierStone sampled T_Pier_AO (TC_MASKS) as Linear Color, so it failed to compile and the cathedral piers drew the
# default material. M_GroundMist (its custom HLSL declares Fbm twice under Lumen translucency) was replaced by
# M_GroundMist2 long ago, but /Game/Materials is always cooked, so it was cooked (and failed) in every build.
import unreal

exec(open(r"C:\Unreal Projects\PuzzleGame5x5\Tools\arcane_head.py", encoding="utf-8").read())
src = open(r"C:\Unreal Projects\PuzzleGame5x5\Tools\build_allopts_assets.py", encoding="utf-8").read()
# the helpers and the triplanar code, without the imports the full script does
start = src.index("def tex_object(")
end = src.index('if pier and "T_PillarStone" in T:')
exec(src[start:end])
T = {n: eal.load_asset("/Game/Textures/" + n) for n in ("T_PillarStone", "T_Pier_AO", "T_Pier_N")}
pier = eal.load_asset("/Game/Meshes/SM_GothicPier")
block_end = src.index('if "T_FloorSlab" in T:')
exec(src[end:block_end])
unreal.log("fix_pier_stone: M_PierStone rebuilt (pier mesh %s)" % ("found" if pier else "MISSING"))

old = "/Game/Materials/M_GroundMist"
if eal.does_asset_exist(old):
    refs = eal.find_package_referencers_for_asset(old, False)
    if refs:
        unreal.log_warning("fix_pier_stone: M_GroundMist still referenced by %s, kept" % list(refs))
    else:
        unreal.log("fix_pier_stone: M_GroundMist deleted: %s" % eal.delete_asset(old))
