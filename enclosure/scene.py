"""Rebuild the assembly with Blender 2.82 in background mode. Units are mm."""
import bpy, math, sys
from pathlib import Path
from mathutils import Vector
root = Path(__file__).resolve().parent
bpy.ops.wm.read_factory_settings(use_empty=True)
sc = bpy.context.scene
sc.unit_settings.system='METRIC'
sc.unit_settings.scale_length=.001
sc.unit_settings.length_unit='MILLIMETERS'
def collection(name):
    c=bpy.data.collections.new('COL_'+name)
    sc.collection.children.link(c)
    return c
parts=collection('01_Print')
refs=collection('02_Reference_only')
studio=collection('03_Studio')
def assign(o,name,mat,c):
    o.name='SM_'+name
    for old in list(o.users_collection): old.objects.unlink(o)
    c.objects.link(o)
    o.data.materials.append(mat)
    return o
def mat(name,color,rough=.52,metal=0):
    m=bpy.data.materials.new('MAT_'+name)
    m.diffuse_color=(*color,1)
    m.use_nodes=True
    p=m.node_tree.nodes.get('Principled BSDF')
    p.inputs['Base Color'].default_value=m.diffuse_color
    p.inputs['Roughness'].default_value=rough
    p.inputs['Metallic'].default_value=metal
    return m
bezel=mat('Ink',(.035,.058,.068))
tray=mat('Basalt',(.097,.135,.14))
wheel=mat('Tangerine',(.91,.21,.03))
dark=mat('Carbon',(.009,.014,.017))
silver=mat('Steel',(.43,.48,.5),.3,.7)
paper=mat('Paper',(.73,.73,.68))
pcb=mat('PCB',(.025,.055,.04))
ground=mat('Warm grey',(.55,.53,.49))
def block(name,xyz,size,material,bevel=0,c=refs):
    bpy.ops.mesh.primitive_cube_add(size=1,location=xyz)
    o=assign(bpy.context.object,name,material,c)
    o.dimensions=size
    bpy.ops.object.transform_apply(location=False,rotation=False,scale=True)
    if bevel:
        b=o.modifiers.new('Corner radius','BEVEL')
        b.width=bevel
        b.segments=4
        o.data.use_auto_smooth=True
        o.modifiers.new('Face normals','WEIGHTED_NORMAL')
    return o
for name,material in [('01-bezel',bezel),('02-tray-1000',tray)]:
    bpy.ops.import_mesh.stl(filepath=str(root/'prototype'/(name+'.stl')))
    o=assign(bpy.context.object,name,material,parts)
    o['Source']='model.py / prototype/'+name+'.step'
    for face in o.data.polygons:
        face.use_smooth = abs(face.normal.z) < .99999
    o.data.use_auto_smooth=True
    o.data.auto_smooth_angle=.65

block('Board envelope',(0,0,16.6),(63.12,118.12,1.2),pcb,.4)
block('Glass envelope',(0,0,18.55),(62.5,113.9,1.5),paper,.3)
block('Battery placeholder',(-4,12,6.7),(30,48,6),silver,2)
block('Battery tape',(-4,12,9.76),(29,7,.2),wheel)
block('USB C',(7.82,-56.55,14.4),(9.4,7.3,3.2),silver,.75)
block('USB socket',(7.82,-60.23,14.4),(8.2,.22,2.4),dark,.1)
block('USB tongue',(7.82,-60.37,14.4),(6,.2,.6),pcb)
block('microSD',(23.4,1.9,15.1),(15.1,14.8,1.8),silver,.35)
block('Card',(30.7,1.9,15.1),(3,11,.95),dark,.2)
for i,y in enumerate([-28.22,-18.92,-10.55]):
    block('Key%d'%i,(30.5,y,14.9),(3.8,4.7,2.1),dark,.3)
    block('Actuator%d'%i,(32.7,y,14.9),(1.2,2.8,1.65),silver,.25)
block('Wheel carrier',(28.6,22,5.09),(8,12,.98),pcb,.2)
block('Wheel body',(29,22,6.83),(8.4,11.8,2.5),dark,.35)
for i in range(-7,8):
    angle=i*.137
    o=block('Wheel tread %02d'%(i+9),(29.2+7.13*math.cos(angle),22+7.13*math.sin(angle),6.83),(1,.84,2),wheel,.14)
    o.rotation_euler.z=angle
# Only the exposed arc projects out of the switch body.
arc=[(29.2+7.1*math.cos(i*.05),22+7.1*math.sin(i*.05)) for i in range(-20,21)]
verts=[(x,y,z) for z in (5.96,7.7) for x,y in arc]
n=len(arc)
faces=[tuple(reversed(range(n))),tuple(range(n,2*n))]
faces.extend((i,(i+1)%n,n+(i+1)%n,n+i) for i in range(n))
mesh=bpy.data.meshes.new("Wheel arc")
mesh.from_pydata(verts,[],faces)
assign(bpy.data.objects.new("Wheel arc",mesh),'Wheel arc',wheel,refs)
for x in [-28,28]:
    for y in [-63.4,63.4]:
        bpy.ops.mesh.primitive_cylinder_add(vertices=32,radius=1.92,depth=1.4,location=(x,y,7.65))
        assign(bpy.context.object,'M2 head %d %d'%(x,y),silver,refs)
        block('Drive %d %d'%(x,y),(x,y,6.93),(2.6,.38,.1),dark)
display=mat('Reader UI',(.8,.8,.8))
n=display.node_tree
tex=n.nodes.new('ShaderNodeTexImage')
tex.image=bpy.data.images.load(str(root.parent/'docs/library-screen.png'))
tex.image.pack()
tex.image.filepath="//../docs/library-screen.png"
mix=n.nodes.new('ShaderNodeMixRGB')
mix.blend_type='MULTIPLY'
mix.inputs[0].default_value=1
mix.inputs[1].default_value=(.73,.73,.68,1)
n.links.new(tex.outputs['Color'],mix.inputs[2])
n.links.new(mix.outputs[0],n.nodes.get('Principled BSDF').inputs['Base Color'])
bpy.ops.mesh.primitive_plane_add(size=1,location=(0,-3,19.32))
screen=assign(bpy.context.object,'Active area',display,refs)
screen.scale=(58.32,103.68,1)
block('Plinth',(0,0,-1.05),(1200,1200,4),ground,c=studio)
def aim(o,target):
    o.rotation_euler=(Vector(target)-o.location).to_track_quat('-Z','Y').to_euler()
for xyz,size,energy in [((-90,-50,210),150,440000),((145,75,120),100,240000),((-75,160,50),95,85000)]:
    bpy.ops.object.light_add(type='AREA',location=xyz)
    o=bpy.context.object
    o.data.energy=energy
    o.data.size=size
    aim(o,(0,0,10))
bpy.ops.object.camera_add(location=(128,-175,390))
cam=sc.camera=bpy.context.object
cam.data.type='ORTHO'
cam.data.ortho_scale=177
cam.data.clip_end=1600
aim(cam,(0,0,9))
sc.world=bpy.data.worlds.new("Softbox")
sc.world.use_nodes=True
sc.world.node_tree.nodes.get('Background').inputs[0].default_value=(.55,.6,.7,1)
sc.render.engine='CYCLES'
sc.cycles.samples=96
sc.cycles.max_bounces=4
sc.render.resolution_percentage=100
sc.render.resolution_x=1024
sc.render.resolution_y=1024
sc.render.image_settings.file_format='PNG'
sc.render.filepath='//preview.png'
sc.render.use_file_extension=True
sc.render.use_overwrite=True
sc.render.tile_x=sc.render.tile_y=64
sc.view_settings.view_transform='Filmic'
sc.view_settings.look='Filmic - Medium High Contrast'
for a in bpy.context.screen.areas if bpy.context.screen else []:
    if a.type=='VIEW_3D':
        a.spaces.active.region_3d.view_distance=215
        a.spaces.active.shading.color_type='MATERIAL'
bpy.ops.object.select_all(action='DESELECT')
bpy.context.view_layer.objects.active=parts.objects[0]
sc.render.use_file_extension=True
bpy.context.preferences.filepaths.save_version=0
bpy.ops.wm.save_as_mainfile(filepath=str(root/'reader.blend'),compress=True)
bpy.ops.render.render(write_still=True)

# Additional view of the thin tray with the front and board lifted away.
parts.objects[0].hide_render=True
for o in refs.objects:
    if not any(w in o.name for w in ('Wheel','Battery')):
        o.hide_render=True
sc.render.filepath='//inside.png'
sc.cycles.samples=48
cam.location=(73,-120,440)
cam.data.ortho_scale=167
aim(cam,(0,0,7))
bpy.ops.render.render(write_still=True)
