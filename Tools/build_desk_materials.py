# DESK THEME: builds M_DeskWood (the desk top: a dark wood picture laid out from the world position, so any plane size works) and
# M_DeskProp (a plain lit material with Color, Rough and Metal parameters, for the mug, notebook, pencil and the wall).
# C++ (ADeskEnvironment) loads them when the map starts, so they can be rebuilt in place.
# Run: UnrealEditor-Cmd.exe <uproject> -run=pythonscript -script=<this file>   (the editor must be closed)
import unreal

SCR = unreal.SystemLibrary.get_project_directory() + "Tools"
exec(open(SCR + "/arcane_head.py", encoding="utf-8").read())

# The desk top is a picture of dark wood (Tools/DeskArt/T_DeskWood.png, Poly Haven "Dark Wood", CC0: Photography Dimitrios Savva, tiling Rico Cilliers, baking Dario Barresi, https://polyhaven.com/a/dark_wood). It is laid out from
# the world position, mirrored on every second repeat so no seam shows, so any plane size works. Param Tile = world units per repeat.
import os

TEX_FOLDER = "/Game/Desk"
wood_path = SCR + "/DeskArt/T_DeskWood.png"
if os.path.exists(wood_path):
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", wood_path)
    task.set_editor_property("destination_path", TEX_FOLDER)
    task.set_editor_property("destination_name", "T_DeskWood")
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("automated", True)
    task.set_editor_property("save", True)
    asset_tools.import_asset_tasks([task])
wood_tex = eal.load_asset(TEX_FOLDER + "/T_DeskWood")
if wood_tex:
    wood_tex.set_editor_property("srgb", True)
    wood_tex.set_editor_property("never_stream", True)
    eal.save_loaded_asset(wood_tex)

MIRROR_UV = """float2 u = InPos.xy / max(InTile, 1.0);
return 1.0 - abs(frac(u * 0.5) * 2.0 - 1.0);"""
F2 = unreal.CustomMaterialOutputType.CMOT_FLOAT2

wood = new_material("M_DeskWood")
uv_node = custom_node(wood, MIRROR_UV, ["InPos", "InTile"], F2, [], x=-700)
wire([(expr(wood, unreal.MaterialExpressionWorldPosition, x=-1000, y=-100), "InPos"),
      (scalar_param(wood, "Tile", 1800.0, x=-1000, y=100), "InTile")], uv_node)
tex = expr(wood, unreal.MaterialExpressionTextureSampleParameter2D, -400, 0)
tex.set_editor_property("parameter_name", "Tex")
if wood_tex:
    tex.set_editor_property("texture", wood_tex)
wire([(uv_node, "UVs")], tex)
mel.connect_material_property(tex, "RGB", MP.MP_BASE_COLOR)
mel.connect_material_property(const(wood, 0.52, y=500), "", MP.MP_ROUGHNESS)
finish(wood)

prop = new_material("M_DeskProp")
mel.connect_material_property(vec_param(prop, "Color", unreal.LinearColor(0.5, 0.5, 0.5, 1.0), y=-200), "", MP.MP_BASE_COLOR)
mel.connect_material_property(scalar_param(prop, "Rough", 0.6, y=0), "", MP.MP_ROUGHNESS)
mel.connect_material_property(scalar_param(prop, "Metal", 0.0, y=200), "", MP.MP_METALLIC)
finish(prop)
unreal.log("build_desk_materials.py: done")
