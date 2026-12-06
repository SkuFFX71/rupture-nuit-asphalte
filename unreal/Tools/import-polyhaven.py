"""Import Poly Haven CC0 texture sets (downloaded as 4K JPG) into /Game/PolyHaven and point the map at them.

Run by Installer-Textures-PolyHaven.bat through UnrealEditor-Cmd -ExecutePythonScript.
Each set gets BaseColor / Normal / ARM textures and a material instance of M_PolyHaven.
"""
import json, os, unreal

SRC = os.environ.get('RUPTURE_PH_SRC', '')
DEST = '/Game/PolyHaven'
# name -> (role in visuals.json, UV tiling: map UVs are 1 unit = 2 m)
SETS = {
    'asphalt_02': ('road', 0.5),
    'gravel_road': ('gravel', 0.5),
    'leafy_grass': ('ground', 0.35),
    'beige_wall_001': ('wall', 1.0),
    'clay_roof_tiles': ('roof', 1.0),
}
tools = unreal.AssetToolsHelpers.get_asset_tools()
mel = unreal.MaterialEditingLibrary
eal = unreal.EditorAssetLibrary


def log(msg):
    unreal.log('PolyHaven: ' + msg)


def import_texture(path, folder, name, kind):
    task = unreal.AssetImportTask()
    task.filename = path
    task.destination_path = folder
    task.destination_name = name
    task.automated = True
    task.replace_existing = True
    task.save = False
    tools.import_asset_tasks([task])
    tex = unreal.load_asset(folder + '/' + name)
    if tex is None:
        raise RuntimeError('import failed: ' + path)
    if kind == 'nor':
        tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_NORMALMAP)
        tex.set_editor_property('srgb', False)
    elif kind == 'arm':
        tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_MASKS)
        tex.set_editor_property('srgb', False)
    return tex


def usages(m):
    # The imported map meshes are Nanite: without this flag they fall back to the grey default material.
    for prop in ('used_with_nanite', 'used_with_instanced_static_meshes', 'used_with_static_lighting'):
        try:
            m.set_editor_property(prop, True)
        except Exception as e:
            log('usage %s: %s' % (prop, e))


def master(defaults):
    path = DEST + '/M_PolyHaven'
    if eal.does_asset_exist(path):
        m = unreal.load_asset(path)
        usages(m)
        mel.recompile_material(m)
        return m
    m = tools.create_asset('M_PolyHaven', DEST, unreal.Material, unreal.MaterialFactoryNew())
    usages(m)
    tc = mel.create_material_expression(m, unreal.MaterialExpressionTextureCoordinate, -1000, 0)
    til = mel.create_material_expression(m, unreal.MaterialExpressionScalarParameter, -1000, 160)
    til.set_editor_property('parameter_name', 'Tiling')
    til.set_editor_property('default_value', 1.0)
    mul = mel.create_material_expression(m, unreal.MaterialExpressionMultiply, -780, 60)
    mel.connect_material_expressions(tc, '', mul, 'A')
    mel.connect_material_expressions(til, '', mul, 'B')

    def sample(name, y, sampler, tex):
        e = mel.create_material_expression(m, unreal.MaterialExpressionTextureSampleParameter2D, -500, y)
        e.set_editor_property('parameter_name', name)
        e.set_editor_property('texture', tex)
        e.set_editor_property('sampler_type', sampler)
        mel.connect_material_expressions(mul, '', e, 'UVs')
        return e

    st = unreal.MaterialSamplerType
    bc = sample('BaseColor', -260, st.SAMPLERTYPE_COLOR, defaults['diff'])
    nm = sample('Normal', 60, st.SAMPLERTYPE_NORMAL, defaults['nor'])
    arm = sample('ARM', 380, st.SAMPLERTYPE_MASKS, defaults['arm'])
    mp = unreal.MaterialProperty
    mel.connect_material_property(bc, 'RGB', mp.MP_BASE_COLOR)
    mel.connect_material_property(nm, 'RGB', mp.MP_NORMAL)
    mel.connect_material_property(arm, 'R', mp.MP_AMBIENT_OCCLUSION)
    mel.connect_material_property(arm, 'G', mp.MP_ROUGHNESS)
    mel.connect_material_property(arm, 'B', mp.MP_METALLIC)
    mel.recompile_material(m)
    return m


def main():
    if not SRC or not os.path.isdir(SRC):
        raise RuntimeError('RUPTURE_PH_SRC missing: ' + SRC)
    textures = {}
    for name in SETS:
        folder = DEST + '/' + name
        textures[name] = {
            'diff': import_texture(os.path.join(SRC, name + '_diff_4k.jpg'), folder, 'T_' + name + '_D', 'diff'),
            'nor': import_texture(os.path.join(SRC, name + '_nor_dx_4k.jpg'), folder, 'T_' + name + '_N', 'nor'),
            'arm': import_texture(os.path.join(SRC, name + '_arm_4k.jpg'), folder, 'T_' + name + '_ARM', 'arm'),
        }
        log('textures ' + name)
    m = master(textures['asphalt_02'])
    visuals = {}
    for name, (role, tiling) in SETS.items():
        folder = DEST + '/' + name
        mi_path = folder + '/MI_' + name
        if eal.does_asset_exist(mi_path):
            mi = unreal.load_asset(mi_path)
        else:
            mi = tools.create_asset('MI_' + name, folder, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        mel.set_material_instance_parent(mi, m)
        mel.set_material_instance_texture_parameter_value(mi, 'BaseColor', textures[name]['diff'])
        mel.set_material_instance_texture_parameter_value(mi, 'Normal', textures[name]['nor'])
        mel.set_material_instance_texture_parameter_value(mi, 'ARM', textures[name]['arm'])
        mel.set_material_instance_scalar_parameter_value(mi, 'Tiling', tiling)
        visuals[role] = mi_path + '.MI_' + name
        log('material ' + name)
    eal.save_directory(DEST, only_if_is_dirty=False, recursive=True)
    content = unreal.Paths.project_content_dir()
    with open(os.path.join(content, 'RuptureRegion', 'visuals.json'), 'w', encoding='utf-8') as f:
        json.dump(visuals, f, indent=1)
    with open(os.path.join(SRC, 'import-ok.txt'), 'w', encoding='utf-8') as f:
        f.write(json.dumps(visuals))
    log('done')


try:
    main()
except Exception as error:
    unreal.log_error('PolyHaven: ' + str(error))
finally:
    unreal.SystemLibrary.quit_editor()
