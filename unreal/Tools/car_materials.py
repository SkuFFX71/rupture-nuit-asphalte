"""Car materials after fix-car-models.py: glossy clear-coat paint (original colour) and see-through glass.

Called at the end of reimport-cars.py. Creates /Game/Rupture/Materials/M_CarPaint and M_CarGlass once."""
import json
from pathlib import Path

import unreal

lib = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
FOLDER = '/Game/Rupture/Materials'
_BUILT = {}


def _expr(material, cls, x, y):
    return mel.create_material_expression(material, cls, x, y)


def _scalar(material, name, value, prop, y):
    e = _expr(material, unreal.MaterialExpressionScalarParameter, -400, y)
    e.set_editor_property('parameter_name', name)
    e.set_editor_property('default_value', value)
    mel.connect_material_property(e, '', prop)


def _prop(*names):
    for name in names:
        if hasattr(unreal.MaterialProperty, name):
            return getattr(unreal.MaterialProperty, name)
    return None


def _const(material, value, prop, y):
    if prop is None:
        return
    e = _expr(material, unreal.MaterialExpressionConstant, -400, y)
    e.set_editor_property('r', value)
    mel.connect_material_property(e, '', prop)


def _usage(material):
    for flag in ('used_with_skeletal_mesh', 'used_with_nanite', 'used_with_instanced_static_meshes'):
        try:
            material.set_editor_property(flag, True)
        except Exception:
            pass


def _new(name):
    path = f'{FOLDER}/{name}'
    if lib.does_asset_exist(path):
        return lib.load_asset(path), False
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    return tools.create_asset(name, FOLDER, unreal.Material, unreal.MaterialFactoryNew()), True


def paint_material():
    m, _ = _new('M_CarPaint')
    if not _BUILT.get('paint'):
        _BUILT['paint'] = True
        mel.delete_all_material_expressions(m)
        m.set_editor_property('two_sided', True)  # the body shell is also seen from the driver's seat
        try:
            m.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_CLEAR_COAT)
        except Exception as error:
            unreal.log_warning(f'Rupture: clear coat indisponible ({error})')
        c = _expr(m, unreal.MaterialExpressionVectorParameter, -400, 0)
        c.set_editor_property('parameter_name', 'BaseColor')
        c.set_editor_property('default_value', unreal.LinearColor(.2, .2, .2, 1))
        mel.connect_material_property(c, '', unreal.MaterialProperty.MP_BASE_COLOR)
        _scalar(m, 'Metallic', .55, unreal.MaterialProperty.MP_METALLIC, 200)
        _scalar(m, 'Roughness', .28, unreal.MaterialProperty.MP_ROUGHNESS, 300)
        _const(m, 1., _prop('MP_CUSTOM_DATA0', 'MP_CLEAR_COAT', 'MP_CLEARCOAT'), 400)   # clear coat
        _const(m, .04, _prop('MP_CUSTOM_DATA1', 'MP_CLEAR_COAT_ROUGHNESS', 'MP_CLEARCOAT_ROUGHNESS'), 500)  # clear coat roughness
        _usage(m)
        mel.recompile_material(m)
        lib.save_loaded_asset(m)
    return m


def glass_material():
    m, _ = _new('M_CarGlass')
    if not _BUILT.get('glass'):
        _BUILT['glass'] = True
        mel.delete_all_material_expressions(m)
        # See-through tinted glass (asked for, and needed for the driver's view). The cabin is
        # built in game (dashboard, seats, wheel), so the windows do not show an empty shell.
        m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
        m.set_editor_property('two_sided', True)
        try:
            m.set_editor_property('translucency_lighting_mode',
                                  unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
        except Exception:
            pass
        c = _expr(m, unreal.MaterialExpressionVectorParameter, -400, 0)
        c.set_editor_property('parameter_name', 'GlassTint')
        c.set_editor_property('default_value', unreal.LinearColor(.015, .02, .025, 1))
        mel.connect_material_property(c, '', unreal.MaterialProperty.MP_BASE_COLOR)
        _scalar(m, 'GlassOpacity', .5, unreal.MaterialProperty.MP_OPACITY, 200)
        _const(m, .85, unreal.MaterialProperty.MP_METALLIC, 300)
        _const(m, .03, unreal.MaterialProperty.MP_ROUGHNESS, 400)
        _usage(m)
        mel.recompile_material(m)
        lib.save_loaded_asset(m)
    return m


def light_material():
    m, _ = _new('M_CarLight')
    if not _BUILT.get('light'):
        _BUILT['light'] = True
        mel.delete_all_material_expressions(m)
        c = _expr(m, unreal.MaterialExpressionVectorParameter, -600, 0)
        c.set_editor_property('parameter_name', 'LightColor')
        c.set_editor_property('default_value', unreal.LinearColor(1, 1, 1, 1))
        mel.connect_material_property(c, '', unreal.MaterialProperty.MP_BASE_COLOR)
        g = _expr(m, unreal.MaterialExpressionScalarParameter, -600, 200)
        g.set_editor_property('parameter_name', 'Glow')
        g.set_editor_property('default_value', 2.)
        mul = _expr(m, unreal.MaterialExpressionMultiply, -300, 100)
        mel.connect_material_expressions(c, '', mul, 'A')
        mel.connect_material_expressions(g, '', mul, 'B')
        mel.connect_material_property(mul, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
        _const(m, .1, unreal.MaterialProperty.MP_ROUGHNESS, 300)
        _usage(m)
        mel.recompile_material(m)
        lib.save_loaded_asset(m)
    return m


def _light_instance(name, colour, glow):
    path = f'{FOLDER}/{name}'
    inst = lib.load_asset(path) if lib.does_asset_exist(path) else unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        name, FOLDER, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    inst.set_editor_property('parent', light_material())
    mel.set_material_instance_vector_parameter_value(inst, 'LightColor', unreal.LinearColor(*colour, 1))
    mel.set_material_instance_scalar_parameter_value(inst, 'Glow', glow)
    mel.update_material_instance(inst)
    lib.save_loaded_asset(inst)
    return inst


def _linear(rgb):
    return [c / 12.92 if c <= .04045 else ((c + .055) / 1.055) ** 2.4 for c in (v / 255. for v in rgb)]


def _no_nanite(mesh):
    try:
        settings = mesh.get_editor_property('nanite_settings')
        if settings.get_editor_property('enabled'):
            settings.set_editor_property('enabled', False)
            mesh.set_editor_property('nanite_settings', settings)
            return True
    except Exception:
        pass
    return False


def apply(car, rig, static, colours):
    paint, glass = paint_material(), glass_material()
    name = car.replace('-', '_')
    inst_path = f'{FOLDER}/Cars/MI_Paint_{name}'
    if lib.does_asset_exist(inst_path):
        inst = lib.load_asset(inst_path)
    else:
        inst = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            f'MI_Paint_{name}', f'{FOLDER}/Cars', unreal.MaterialInstanceConstant,
            unreal.MaterialInstanceConstantFactoryNew())
    inst.set_editor_property('parent', paint)
    r, g, b = _linear(colours.get(car, [60, 60, 60]))
    mel.set_material_instance_vector_parameter_value(inst, 'BaseColor', unreal.LinearColor(r, g, b, 1))
    mel.update_material_instance(inst)
    lib.save_loaded_asset(inst)
    pick = {'Paint': inst, 'Glass': glass,
            'TailLight': _light_instance('MI_TailLight', (.8, .01, .01), 3.),
            'HeadLight': _light_instance('MI_HeadLight', (.9, .92, 1.), 1.5)}
    _two_sided(rig)
    slots = []
    for slot in rig.get_editor_property('materials'):
        material = pick.get(str(slot.get_editor_property('material_slot_name')))
        if material:
            slot.set_editor_property('material_interface', material)
        slots.append(slot)
    rig.set_editor_property('materials', slots)
    nanite = _no_nanite(rig)
    lib.save_loaded_asset(rig, only_if_is_dirty=False)
    for index, slot in enumerate(static.get_editor_property('static_materials')):
        material = pick.get(str(slot.get_editor_property('material_slot_name')))
        if material:
            static.set_material(index, material)
    nanite = _no_nanite(static) or nanite
    lib.save_loaded_asset(static, only_if_is_dirty=False)
    names = [str(s.get_editor_property('material_slot_name')) for s in slots]
    unreal.log(f'Rupture: peinture+vitres {car}: {names}' + (' (Nanite coupe)' if nanite else ''))


def _two_sided(rig):
    """Details/trim material seen from inside the cabin too."""
    for slot in rig.get_editor_property('materials'):
        if str(slot.get_editor_property('material_slot_name')) != 'Details':
            continue
        mic = slot.get_editor_property('material_interface')
        if not isinstance(mic, unreal.MaterialInstanceConstant):
            continue
        try:
            o = mic.get_editor_property('base_property_overrides')
            o.set_editor_property('override_two_sided', True)
            o.set_editor_property('two_sided', True)
            mic.set_editor_property('base_property_overrides', o)
            mel.update_material_instance(mic)
            lib.save_loaded_asset(mic)
        except Exception as error:
            unreal.log_warning(f'Rupture: double face impossible ({error})')


def load_colours(folder):
    path = Path(folder) / 'car-paint.json'
    return json.loads(path.read_text(encoding='utf-8')) if path.exists() else {}
