# Kerfline - imports the open character built by build_openman.py into Content/Kerfline/Characters/OpenMan.
# Run (Unreal Editor closed):
#   UnrealEditor-Cmd.exe Kerfline.uproject -run=pythonscript -script="<this file>" -EnablePlugins=PythonScriptPlugin,EditorScriptingUtilities
# with the environment variable KF_OPENMAN_DIR set to build_openman.py's output folder.
# It replaces the folder's contents: the skeletal mesh SK_OpenMan (with its skeleton and a generated physics
# asset for ragdolls), the clips A_OpenMan_*, the textures, a PBR material M_OpenMan and the Hollows' skin
# MI_OpenHollow.
import os, unreal
SRC = os.environ['KF_OPENMAN_DIR']
DST = '/Game/Kerfline/Characters/OpenMan'
at = unreal.AssetToolsHelpers.get_asset_tools()
eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary

# clear the folder on disk first, before anything in it is loaded: deleting loaded assets through the editor
# can leave their files behind, and the renames below then collide with them
disk = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir()), 'Kerfline', 'Characters', 'OpenMan')
if os.path.isdir(disk):
    for f in os.listdir(disk):
        if f.endswith('.uasset') or f.endswith('.uexp') or f.endswith('.ubulk'):
            os.remove(os.path.join(disk, f))
unreal.AssetRegistryHelpers.get_asset_registry().scan_paths_synchronous([DST], True)
assert not eal.list_assets(DST), 'the old assets are still there: close the Unreal Editor and run again'

def task(f):
    t = unreal.AssetImportTask()
    t.filename = os.path.join(SRC, f); t.destination_path = DST
    t.automated = True; t.save = True; t.replace_existing = True
    return t
tasks = [task('OpenMan.fbx'), task('T_OpenHollow_BaseColor.png')]
# the newer importer (Interchange) also keeps the full source path in data that cannot be cleaned below
unreal.SystemLibrary.execute_console_command(None, 'Interchange.FeatureFlags.Import.PNG 0')
at.import_asset_tasks(tasks)
imported = [p for t in tasks for p in t.imported_object_paths]
assert imported, 'nothing imported'

def find(cls, contains=''):
    for p in imported:
        a = eal.load_asset(p)
        if a and isinstance(a, cls) and contains.lower() in a.get_name().lower():
            return a
    return None

# names
ren = []
for p in imported:
    a = eal.load_asset(p)
    n = a.get_name()
    if isinstance(a, unreal.AnimSequence):
        clip = n.split('_')[-1] if '_' in n else n
        clip = clip.replace('OpenManroot', '').replace('root', '') or n
        ren.append(unreal.AssetRenameData(a, DST, 'A_OpenMan_' + clip))
    elif isinstance(a, unreal.SkeletalMesh):
        ren.append(unreal.AssetRenameData(a, DST, 'SK_OpenMan'))
    elif isinstance(a, unreal.Texture2D) and 'hollow' not in n.lower():
        for key, new in (('basecolor', 'T_OpenMan_BaseColor'), ('normal', 'T_OpenMan_Normal'), ('roughness', 'T_OpenMan_Roughness'), ('metallic', 'T_OpenMan_Metallic')):
            if n.lower().endswith(key):
                ren.append(unreal.AssetRenameData(a, DST, new))
assert at.rename_assets(ren)

def L(n): return eal.load_asset(DST + '/' + n)
bc_t, n_t, r_t, h_t = L('T_OpenMan_BaseColor'), L('T_OpenMan_Normal'), L('T_OpenMan_Roughness'), L('T_OpenHollow_BaseColor')
assert bc_t and n_t and r_t and h_t
n_t.set_editor_property('srgb', False); n_t.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_NORMALMAP)
n_t.set_editor_property('flip_green_channel', True)   # Blender / glTF normal maps are OpenGL style (green up); Unreal's are DirectX style
r_t.set_editor_property('srgb', False); r_t.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_MASKS)
for t in (bc_t, h_t): t.set_editor_property('srgb', True)
for t in (bc_t, n_t, r_t, h_t): eal.save_loaded_asset(t)

# a PBR material in place of the importer's legacy Phong one
sk = L('SK_OpenMan')
old_mats = [m.material_interface for m in sk.get_editor_property('materials') if m.material_interface]
m = at.create_asset('M_OpenManSkin', DST, unreal.Material, unreal.MaterialFactoryNew())
m.set_editor_property('used_with_skeletal_mesh', True)
def tex(name, t, st, y):
    e = mel.create_material_expression(m, unreal.MaterialExpressionTextureSampleParameter2D, -500, y)
    e.set_editor_property('parameter_name', name); e.set_editor_property('texture', t); e.set_editor_property('sampler_type', st)
    return e
bc = tex('BaseColor', bc_t, unreal.MaterialSamplerType.SAMPLERTYPE_COLOR, -300)
nm = tex('Normal', n_t, unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL, 0)
rg = tex('Roughness', r_t, unreal.MaterialSamplerType.SAMPLERTYPE_MASKS, 300)
tint = mel.create_material_expression(m, unreal.MaterialExpressionVectorParameter, -500, -500)
tint.set_editor_property('parameter_name', 'Tint'); tint.set_editor_property('default_value', unreal.LinearColor(1, 1, 1, 1))
mul = mel.create_material_expression(m, unreal.MaterialExpressionMultiply, -200, -300)
mel.connect_material_expressions(bc, 'RGB', mul, 'A'); mel.connect_material_expressions(tint, '', mul, 'B')
mel.connect_material_property(mul, '', unreal.MaterialProperty.MP_BASE_COLOR)
mel.connect_material_property(nm, 'RGB', unreal.MaterialProperty.MP_NORMAL)
mel.connect_material_property(rg, 'R', unreal.MaterialProperty.MP_ROUGHNESS)
spec = mel.create_material_expression(m, unreal.MaterialExpressionConstant, -200, 500); spec.set_editor_property('r', 0.35)
mel.connect_material_property(spec, '', unreal.MaterialProperty.MP_SPECULAR)
mel.recompile_material(m)
eal.save_loaded_asset(m)
mats = list(sk.get_editor_property('materials'))
sm = mats[0]; sm.set_editor_property('material_interface', m); mats[0] = sm
sk.set_editor_property('materials', mats)
eal.save_loaded_asset(sk, False)
for o in old_mats:
    eal.delete_asset(o.get_path_name().split('.')[0])
if eal.does_asset_exist(DST + '/T_OpenMan_Metallic'):
    eal.delete_asset(DST + '/T_OpenMan_Metallic')       # the base material does not use it
assert eal.rename_asset(DST + '/M_OpenManSkin', DST + '/M_OpenMan')
m = L('M_OpenMan')
mi = at.create_asset('MI_OpenHollow', DST, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
mi.set_editor_property('parent', m)
mel.set_material_instance_texture_parameter_value(mi, 'BaseColor', h_t)
mel.update_material_instance(mi)
eal.save_loaded_asset(mi)
eal.save_directory(DST)

# the assets remember the full path of the file they came from, which names the user's folder: keep the file name only
def strip_source_path(a):
    try: d = a.get_editor_property('asset_import_data')
    except Exception: return False
    if not d: return False
    names = list(d.extract_filenames())
    if not names: return False
    for i, f in enumerate(names):
        d.scripted_add_filename(os.path.join(disk, os.path.basename(f)).replace('\\', '/'), i, '')
    return True
for p in eal.list_assets(DST):
    a = eal.load_asset(p)
    if strip_source_path(a):
        assert eal.save_loaded_asset(a, False), p
        unreal.log('OPENMAN source %s -> %s' % (a.get_name(), [str(f) for f in a.get_editor_property('asset_import_data').extract_filenames()]))

sk = L('SK_OpenMan')
s0 = sk.get_editor_property('materials')[0].material_interface
pa = sk.get_editor_property('physics_asset')
unreal.log('OPENMAN material %s, physics %s, bounds %s' % (s0.get_path_name() if s0 else None, pa.get_path_name() if pa else None, sk.get_bounds()))
for a in unreal.AssetRegistryHelpers.get_asset_registry().get_assets_by_path(DST, recursive=True):
    unreal.log('OPENMAN asset %s %s' % (a.package_name, a.asset_class_path.asset_name))
