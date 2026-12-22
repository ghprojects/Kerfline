# Kerfline - builds the open (CC0) character for Unreal from Grab3D's "Man Base Mesh" (rigged).
#
# Source: https://grab3d.com/models/characters/man-base-character/  (man-base-character-rigged.fbx, CC0 1.0)
# Run:    blender -b --factory-startup -P build_openman.py -- <man-base-character-rigged.fbx> <output folder>
#
# What it does:
#  * renames the 24 bones to the Unreal mannequin's names (pelvis, spine_01, upperarm_l, thigh_r, ...),
#    which is what the game's character code expects; the armature object becomes the "root" bone;
#  * decimates the mesh from 262k to about 24k triangles (cutting a character is done on the CPU);
#  * keeps the model's walk and run and authors the clips the game needs: an idle, a strike, a run
#    backwards, sidesteps left and right (two-bone leg IK), and gun-holding versions of the idle and the
#    four runs; for the Hollows, two more strikes (a backhand, a two-handed smash) and flinches for a blow
#    from the front, the back, the left and the right;
#  * writes a pallid, grey-green copy of the colour texture for the Hollows;
#  * exports OpenMan.fbx (mesh, skeleton, every clip, textures embedded) and T_OpenHollow_BaseColor.png.
import bpy, sys, os, math
from mathutils import Vector, Matrix, Quaternion

argv = sys.argv[sys.argv.index('--') + 1:]
SRC, OUT = argv[0], argv[1]
os.makedirs(OUT, exist_ok=True)
TARGET_TRIS = 24000
FPS = 24

bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.context.scene.render.fps = FPS
bpy.ops.import_scene.fbx(filepath=SRC)
arm = next(o for o in bpy.data.objects if o.type == 'ARMATURE')
mesh = next(o for o in bpy.data.objects if o.type == 'MESH')
scn = bpy.context.scene

def channelbag(action):
    from bpy_extras import anim_utils
    return anim_utils.action_get_channelbag_for_slot(action, action.slots[0])

# ---------------------------------------------------------------- names
MAP = {
    'Hips': 'pelvis', 'Spine02': 'spine_01', 'Spine01': 'spine_02', 'Spine': 'spine_03',
    'neck': 'neck_01', 'Head': 'head', 'head_end': 'head_end', 'headfront': 'head_front',
}
for side, s in (('Left', 'l'), ('Right', 'r')):
    MAP.update({side + 'Shoulder': 'clavicle_' + s, side + 'Arm': 'upperarm_' + s, side + 'ForeArm': 'lowerarm_' + s,
                side + 'Hand': 'hand_' + s, side + 'UpLeg': 'thigh_' + s, side + 'Leg': 'calf_' + s,
                side + 'Foot': 'foot_' + s, side + 'ToeBase': 'ball_' + s})
assert set(MAP) == set(b.name for b in arm.data.bones), sorted(b.name for b in arm.data.bones)

src_actions = {a.name.split('|')[-1].lower(): a for a in bpy.data.actions}
assert 'walk' in src_actions and 'run' in src_actions, list(src_actions)
# object-level keys (the armature's own location/scale) are dropped: only bones animate
for a in src_actions.values():
    cb = channelbag(a)
    for fc in [fc for fc in cb.fcurves if not fc.data_path.startswith('pose.bones')]:
        cb.fcurves.remove(fc)
for b in arm.data.bones:
    b.name = MAP[b.name]
for vg in mesh.vertex_groups:
    if vg.name in MAP: vg.name = MAP[vg.name]
for a in src_actions.values():
    for fc in channelbag(a).fcurves:
        for old, new in MAP.items():
            if fc.data_path.startswith('pose.bones["%s"]' % old):
                fc.data_path = fc.data_path.replace('pose.bones["%s"]' % old, 'pose.bones["%s"]' % new, 1)
                break
names = set(MAP.values())
for a in src_actions.values():
    bad = [fc.data_path for fc in channelbag(a).fcurves if fc.data_path.split('"')[1] not in names]
    assert not bad, bad[:5]
assert all(vg.name in names for vg in mesh.vertex_groups), [vg.name for vg in mesh.vertex_groups if vg.name not in names]
arm.name = 'root'
arm.data.name = 'root'
mesh.name = 'SK_OpenMan'
mesh.data.name = 'SK_OpenMan'

# ---------------------------------------------------------------- decimate (in the rest pose)
arm.animation_data.action = None
for pb in arm.pose.bones:
    pb.location = (0, 0, 0); pb.rotation_quaternion = (1, 0, 0, 0); pb.scale = (1, 1, 1)
arm.data.pose_position = 'REST'
bpy.context.view_layer.update()
tris0 = sum(len(p.vertices) - 2 for p in mesh.data.polygons)
dec = mesh.modifiers.new('Decimate', 'DECIMATE')
dec.ratio = min(1.0, TARGET_TRIS / max(tris0, 1))
dec.use_collapse_triangulate = True
bpy.context.view_layer.objects.active = mesh
mesh.select_set(True)
bpy.ops.object.modifier_move_to_index(modifier='Decimate', index=0)
bpy.ops.object.modifier_apply(modifier='Decimate')
for p in mesh.data.polygons: p.use_smooth = True
tris1 = sum(len(p.vertices) - 2 for p in mesh.data.polygons)
print('OPENMAN triangles', tris0, '->', tris1)
arm.data.pose_position = 'POSE'

# ---------------------------------------------------------------- materials and textures
mat = mesh.data.materials[0]
mat.name = 'M_OpenMan'
img_names = {'basecolor': 'T_OpenMan_BaseColor', 'normal': 'T_OpenMan_Normal', 'roughness': 'T_OpenMan_Roughness', 'metallic': 'T_OpenMan_Metallic'}
base_img = None
for n in mat.node_tree.nodes:
    if n.type == 'TEX_IMAGE' and n.image:
        for key, new in img_names.items():
            if n.image.name.lower().endswith(key):
                n.image.name = new
                if key == 'basecolor': base_img = n.image
assert base_img is not None
# the Hollows' skin: the same texture, drained to a cold grey-green and darkened
import numpy as np
w, h = base_img.size
px = np.empty(w * h * 4, dtype=np.float32)
base_img.pixels.foreach_get(px)
px = px.reshape(-1, 4)
lum = px[:, 0] * 0.30 + px[:, 1] * 0.59 + px[:, 2] * 0.11
tint = np.array([0.80, 0.88, 0.78], dtype=np.float32)
rgb = lum[:, None] * tint[None, :] * 0.78 + px[:, :3] * 0.10
hollow = bpy.data.images.new('T_OpenHollow_BaseColor', w, h, alpha=False)
out = np.concatenate([np.clip(rgb, 0, 1), np.ones((rgb.shape[0], 1), np.float32)], axis=1).ravel()
hollow.pixels.foreach_set(out)
hollow.filepath_raw = os.path.join(OUT, 'T_OpenHollow_BaseColor.png')
hollow.file_format = 'PNG'
hollow.save()

# ---------------------------------------------------------------- posing helpers (armature space:
# the model faces -Y, its left is +X, up is +Z)
FWD, LEFT, UP = Vector((0, -1, 0)), Vector((1, 0, 0)), Vector((0, 0, 1))
P = arm.pose.bones

def upd():
    bpy.context.view_layer.update()

def rest():
    for pb in P:
        pb.location = (0, 0, 0); pb.rotation_quaternion = (1, 0, 0, 0); pb.scale = (1, 1, 1)
    upd()

def rotate(bone, axis, angle):
    upd()
    pb = P[bone]
    M = pb.matrix.copy()
    c = M.to_translation()
    R = Quaternion(Vector(axis).normalized(), angle).to_matrix().to_4x4()
    pb.matrix = Matrix.Translation(c) @ R @ Matrix.Translation(-c) @ M
    upd()

def point(bone, d, child=None):
    """Turn bone (about its head) so that it runs along d: to its child's head, else to its tail."""
    upd()
    pb = P[bone]
    tip = P[child].head if child else pb.tail
    cur = (tip - pb.head)
    d = Vector(d)
    if cur.length < 1e-6 or d.length < 1e-6: return
    q = cur.normalized().rotation_difference(d.normalized())
    M = pb.matrix.copy()
    c = M.to_translation()
    pb.matrix = Matrix.Translation(c) @ q.to_matrix().to_4x4() @ Matrix.Translation(-c) @ M
    upd()

def move(bone, offset):
    upd()
    pb = P[bone]
    pb.matrix = Matrix.Translation(Vector(offset)) @ pb.matrix
    upd()

def leg_ik(s, target):
    """Two-bone IK: thigh_s -> calf_s -> foot_s reaches target (armature space), knee bending forward."""
    upd()
    H, K, F = P['thigh_' + s].head.copy(), P['calf_' + s].head.copy(), P['foot_' + s].head.copy()
    a, b = (K - H).length, (F - K).length
    t = Vector(target)
    d = min((t - H).length, (a + b) * 0.999)
    dirv = (t - H).normalized()
    along = (a * a - b * b + d * d) / (2 * d)
    hgt = math.sqrt(max(a * a - along * along, 0.0))
    kdir = FWD - dirv * FWD.dot(dirv)
    kdir = kdir.normalized() if kdir.length > 1e-6 else FWD
    knee = H + dirv * along + kdir * hgt
    point('thigh_' + s, knee - H, 'calf_' + s)
    upd()
    point('calf_' + s, H + dirv * d - P['calf_' + s].head, 'foot_' + s)

def foot_flat(s, rest_dir):
    point('foot_' + s, rest_dir, 'ball_' + s)

def snapshot():
    upd()
    return {pb.name: (pb.location.copy(), pb.rotation_quaternion.copy()) for pb in P}

def apply_snap(snap, bones=None):
    for n, (l, q) in snap.items():
        if bones is None or n in bones:
            P[n].location = l; P[n].rotation_quaternion = q
    upd()

def sample_action(action, frame):
    arm.animation_data.action = action
    arm.animation_data.action_slot = action.slots[0]
    scn.frame_set(frame)
    s = snapshot()
    arm.animation_data.action = None
    return s

def make_action(name, frames):
    """frames: list of pose snapshots, one per frame from 1."""
    a = bpy.data.actions.new(name)
    if arm.animation_data is None: arm.animation_data_create()
    arm.animation_data.action = a
    for i, snap in enumerate(frames):
        apply_snap(snap)
        for pb in P:
            pb.keyframe_insert('rotation_quaternion', frame=i + 1)
            pb.keyframe_insert('location', frame=i + 1)
    arm.animation_data.action = None
    a.use_fake_user = True
    return a

if arm.animation_data is None: arm.animation_data_create()
ARMS = {n for n in names if any(k in n for k in ('clavicle', 'upperarm', 'lowerarm', 'hand'))}

# rest geometry used below
rest()
REST_FOOT = {s: P['foot_' + s].head.copy() for s in 'lr'}
REST_FOOTDIR = {s: (P['ball_' + s].head - P['foot_' + s].head) for s in 'lr'}

def arms_down():
    point('upperarm_l', (0.17, 0.03, -1), 'lowerarm_l'); point('lowerarm_l', (0.08, -0.2, -1), 'hand_l'); point('hand_l', (0.06, -0.12, -1))
    point('upperarm_r', (-0.17, 0.03, -1), 'lowerarm_r'); point('lowerarm_r', (-0.08, -0.2, -1), 'hand_r'); point('hand_r', (-0.06, -0.12, -1))

def gun_arms():
    # the right hand holds the gun forward at chest height, the left supports it
    point('upperarm_r', (-0.12, -0.72, -0.62), 'lowerarm_r'); point('lowerarm_r', (0.18, -1.0, 0.08), 'hand_r'); point('hand_r', (0.12, -1.0, -0.05))
    point('upperarm_l', (0.18, -0.55, -0.78), 'lowerarm_l'); point('lowerarm_l', (-0.62, -0.75, 0.18), 'hand_l'); point('hand_l', (-0.55, -0.8, 0.0))

# ---- idle: 2 s of breathing, arms down
idle = []
for f in range(49):
    ph = 2 * math.pi * f / 48
    rest()
    arms_down()
    move('pelvis', (0, 0, -0.012 + 0.004 * math.sin(ph)))
    for s in 'lr':
        leg_ik(s, REST_FOOT[s] + Vector((0, 0, 0)))
        foot_flat(s, REST_FOOTDIR[s])
    rotate('spine_02', LEFT, -0.02 * math.sin(ph))
    rotate('spine_03', LEFT, -0.015 * math.sin(ph))
    rotate('head', LEFT, 0.02 * math.sin(ph + 0.6))
    rotate('upperarm_l', FWD, -0.03 * math.sin(ph)); rotate('upperarm_r', FWD, 0.03 * math.sin(ph))
    idle.append(snapshot())
make_action('Idle', idle)

# the gun arms, as local rotations, taken on the idle body
rest(); arms_down(); gun_arms()
GUN = {n: v for n, v in snapshot().items() if n in ARMS}

def with_gun(frames):
    out = []
    for s in frames:
        s2 = dict(s); s2.update(GUN); out.append(s2)
    return out

make_action('GunIdle', with_gun(idle))

# ---- the model's own walk and run (end frame dropped: it repeats the first)
def sample_all(action):
    f0, f1 = map(int, action.frame_range)
    return [sample_action(action, f) for f in range(f0, f1)]
walk = sample_all(src_actions['walk'])
run = sample_all(src_actions['run'])
make_action('Walk', walk)
make_action('Run', run)
run_back = [run[0]] + run[:0:-1]
make_action('RunBack', run_back)

# ---- sidesteps: the lead leg swings out lifted, the other slides back planted
def strafe(sign, n=12, width=0.34, lift=0.11):
    out = []
    for f in range(n):
        p = f / n
        rest()
        arms_down()
        move('pelvis', (0, 0, -0.035 - 0.015 * math.cos(4 * math.pi * p)))
        for s, off in (('l', 0.0), ('r', 0.5)):
            q = (p + off) % 1.0
            lead = (s == 'l') == (sign > 0)          # the leg on the side we move towards
            if q < 0.5:   # swing: lifted, moving towards the travel direction
                u = q / 0.5
                x = -width / 2 + width * u; z = lift * math.sin(math.pi * u)
            else:         # stance: planted, sliding back under the body
                u = (q - 0.5) / 0.5
                x = width / 2 - width * u; z = 0.0
            x = x * sign + (0.05 * sign if lead else -0.05 * sign)
            leg_ik(s, REST_FOOT[s] + Vector((x, 0, z)))
            foot_flat(s, REST_FOOTDIR[s])
        rotate('spine_01', FWD, 0.04 * sign * math.sin(2 * math.pi * p))
        out.append(snapshot())
    return out
strafe_l = strafe(+1)
strafe_r = strafe(-1)
make_action('StrafeL', strafe_l)
make_action('StrafeR', strafe_r)
make_action('GunRun', with_gun(run))
make_action('GunRunBack', with_gun(run_back))
make_action('GunStrafeL', with_gun(strafe_l))
make_action('GunStrafeR', with_gun(strafe_r))

# ---- the strike: wind up with the right arm, swing it down across the body, recover
def key_attack(t):
    rest()
    arms_down()
    for s in 'lr':
        leg_ik(s, REST_FOOT[s] + Vector((0, (-0.12 if s == 'l' else 0.10), 0)))
        foot_flat(s, REST_FOOTDIR[s])
    if t <= 0: return snapshot()
    keys = [  # (time 0..1, twist about up, lean forward, right upper arm, right forearm, left upper arm, left forearm)
        (0.00, 0.00, 0.00, (-0.17, 0.03, -1), (-0.08, -0.2, -1), (0.17, 0.03, -1), (0.08, -0.2, -1)),
        (0.30, -0.45, -0.06, (-0.35, 0.35, 0.86), (-0.15, 0.55, 0.82), (0.30, -0.80, -0.30), (0.10, -1.0, 0.05)),
        (0.45, 0.40, 0.22, (0.20, -0.90, -0.25), (0.45, -0.75, -0.50), (0.35, -0.40, -0.80), (0.20, -0.30, -0.95)),
        (0.60, 0.48, 0.26, (0.35, -0.45, -0.80), (0.35, -0.25, -0.92), (0.25, -0.10, -0.95), (0.12, -0.20, -1)),
        (1.00, 0.00, 0.00, (-0.17, 0.03, -1), (-0.08, -0.2, -1), (0.17, 0.03, -1), (0.08, -0.2, -1)),
    ]
    for (t0, *k0), (t1, *k1) in zip(keys, keys[1:]):
        if t0 <= t <= t1:
            u = (t - t0) / (t1 - t0)
            u = u * u * (3 - 2 * u)
            k = []
            for a, b in zip(k0, k1):
                if isinstance(a, tuple): k.append(Vector(a).normalized().lerp(Vector(b).normalized(), u))
                else: k.append(a + (b - a) * u)
            break
    tw, lean, ua_r, la_r, ua_l, la_l = k
    for b in ('spine_01', 'spine_02', 'spine_03'):
        rotate(b, UP, tw / 3); rotate(b, LEFT, lean / 3)
    upd()
    # arm directions are given in the body's frame; turn them with the torso's twist and lean
    torso = Quaternion(UP, tw) @ Quaternion(LEFT, lean)
    point('upperarm_r', torso @ ua_r, 'lowerarm_r'); point('lowerarm_r', torso @ la_r, 'hand_r'); point('hand_r', torso @ la_r)
    point('upperarm_l', torso @ ua_l, 'lowerarm_l'); point('lowerarm_l', torso @ la_l, 'hand_l'); point('hand_l', torso @ la_l)
    return snapshot()
attack = [key_attack(f / 30) for f in range(31)]
make_action('Attack', attack)

# ---- more actions for the Hollows, so the character is complete on its own (no borrowed clips needed)
def interp(keys, t):
    """keys: (time 0..1, value, ...); vectors are tuples. Smoothstep between neighbouring keys."""
    t = min(max(t, keys[0][0]), keys[-1][0])
    for (t0, *k0), (t1, *k1) in zip(keys, keys[1:]):
        if t0 <= t <= t1:
            u = (t - t0) / (t1 - t0) if t1 > t0 else 1.0
            u = u * u * (3 - 2 * u)
            return [Vector(a).normalized().lerp(Vector(b).normalized(), u) if isinstance(a, tuple) else a + (b - a) * u
                    for a, b in zip(k0, k1)]

def body_pose(tw, lean, roll, drop, shift, ua_r, la_r, ua_l, la_l, feet=((0, 0), (0, 0)), head=0.0):
    """tw: chest turn to its left; lean: forward; roll: tip to its right; drop: pelvis down (knees bend);
    shift: pelvis (x to its left, y backwards); arm directions in the chest's frame; feet: (x, y) offsets."""
    rest()
    arms_down()
    move('pelvis', (shift[0], shift[1], -drop))
    for s, (fx, fy) in zip('lr', feet):
        leg_ik(s, REST_FOOT[s] + Vector((fx, fy, 0)))
        foot_flat(s, REST_FOOTDIR[s])
    for b in ('spine_01', 'spine_02', 'spine_03'):
        rotate(b, UP, tw / 3); rotate(b, LEFT, lean / 3); rotate(b, FWD, roll / 3)
    if head: rotate('head', LEFT, head)
    upd()
    torso = Quaternion(UP, tw) @ Quaternion(LEFT, lean) @ Quaternion(FWD, roll)
    point('upperarm_r', torso @ ua_r, 'lowerarm_r'); point('lowerarm_r', torso @ la_r, 'hand_r'); point('hand_r', torso @ la_r)
    point('upperarm_l', torso @ ua_l, 'lowerarm_l'); point('lowerarm_l', torso @ la_l, 'hand_l'); point('hand_l', torso @ la_l)
    return snapshot()

def mirror(v):
    return (-v[0], v[1], v[2])

ARM_R, FORE_R = (-0.17, 0.03, -1), (-0.08, -0.2, -1)
ARM_L, FORE_L = mirror(ARM_R), mirror(FORE_R)

# the backhand: the same strike, mirrored onto the left arm (stance mirrored too)
STRIKE = [  # (time, twist, lean, right upper arm, right forearm, left upper arm, left forearm), as in key_attack
    (0.00, 0.00, 0.00, ARM_R, FORE_R, ARM_L, FORE_L),
    (0.30, -0.45, -0.06, (-0.35, 0.35, 0.86), (-0.15, 0.55, 0.82), (0.30, -0.80, -0.30), (0.10, -1.0, 0.05)),
    (0.45, 0.40, 0.22, (0.20, -0.90, -0.25), (0.45, -0.75, -0.50), (0.35, -0.40, -0.80), (0.20, -0.30, -0.95)),
    (0.60, 0.48, 0.26, (0.35, -0.45, -0.80), (0.35, -0.25, -0.92), (0.25, -0.10, -0.95), (0.12, -0.20, -1)),
    (1.00, 0.00, 0.00, ARM_R, FORE_R, ARM_L, FORE_L),
]
BACKHAND = [(t, -tw, ln, mirror(ual), mirror(lal), mirror(uar), mirror(lar)) for t, tw, ln, uar, lar, ual, lal in STRIKE]
def key_backhand(t):
    tw, lean, uar, lar, ual, lal = interp(BACKHAND, t)
    return body_pose(tw, lean, 0, 0, (0, 0), uar, lar, ual, lal, feet=((0, 0.10), (0, -0.12)))
make_action('Attack2', [key_backhand(f / 30) for f in range(31)])

# the smash: both arms up over the head, then brought down together in front, knees giving
SMASH = [  # (time, lean, drop, right upper arm, right forearm, left upper arm, left forearm)
    (0.00, 0.00, 0.00, ARM_R, FORE_R, ARM_L, FORE_L),
    (0.38, -0.18, 0.00, (-0.25, 0.15, 1.0), (0.20, 0.25, 1.0), (0.25, 0.15, 1.0), (-0.20, 0.25, 1.0)),
    (0.54, 0.45, 0.10, (-0.12, -0.95, -0.30), (0.10, -0.80, -0.60), (0.12, -0.95, -0.30), (-0.10, -0.80, -0.60)),
    (0.70, 0.45, 0.10, (-0.15, -0.70, -0.70), (0.05, -0.40, -0.90), (0.15, -0.70, -0.70), (-0.05, -0.40, -0.90)),
    (1.00, 0.00, 0.00, ARM_R, FORE_R, ARM_L, FORE_L),
]
def key_smash(t):
    lean, drop, uar, lar, ual, lal = interp(SMASH, t)
    return body_pose(0, lean, 0, drop, (0, 0), uar, lar, ual, lal, feet=((0, -0.08), (0, 0.06)))
make_action('Attack3', [key_smash(f / 36) for f in range(37)])

# flinches: knocked away from the side the blow came from, then back to the idle; 0.6 s
def flinch(f, tw, lean, roll, shift, uar, lar, ual, lal, head):
    t = f / 14
    w = (t / 0.22) if t < 0.22 else 1 - (t - 0.22) / 0.78
    w = w * w * (3 - 2 * w)
    k = lambda a, b: Vector(a).normalized().lerp(Vector(b).normalized(), w)
    return body_pose(tw * w, lean * w, roll * w, 0.03 * w, (shift[0] * w, shift[1] * w),
                     k(ARM_R, uar), k(FORE_R, lar), k(ARM_L, ual), k(FORE_L, lal), head=head * w)
REACTS = {   # struck from: twist, lean, roll, pelvis shift, right arm, right forearm, left arm, left forearm, head
    'ReactFront': (0.0, -0.32, 0.0, (0, 0.06), (-0.45, -0.35, -0.80), (-0.30, -0.70, -0.60), (0.45, -0.35, -0.80), (0.30, -0.70, -0.60), -0.25),
    'ReactBack': (0.0, 0.36, 0.0, (0, -0.06), (-0.30, 0.45, -0.85), (-0.20, 0.30, -0.93), (0.30, 0.45, -0.85), (0.20, 0.30, -0.93), 0.20),
    'ReactLeft': (-0.25, 0.08, 0.30, (-0.05, 0), (-0.35, 0.05, -0.90), (-0.20, -0.30, -0.90), (0.65, -0.15, -0.75), (0.45, -0.45, -0.75), 0.05),
}
L = REACTS['ReactLeft']
REACTS['ReactRight'] = (-L[0], L[1], -L[2], (-L[3][0], L[3][1]), mirror(L[6]), mirror(L[7]), mirror(L[4]), mirror(L[5]), L[8])
for name in ('ReactFront', 'ReactBack', 'ReactLeft', 'ReactRight'):
    make_action(name, [flinch(f, *REACTS[name]) for f in range(15)])

# ---------------------------------------------------------------- centimetres
# Unreal works in centimetres. Exported in metres, the root bone gets a x100 scale and every bone length
# is 1/100 of the truth, which breaks anything that reads the skeleton. So the scene is made to be in
# centimetres here: 1 unit = 1 cm, the armature, the mesh and the animation's translations all x100.
for a in list(bpy.data.actions):
    if a in src_actions.values(): bpy.data.actions.remove(a)
rest()
arm.animation_data.action = None
scn.frame_set(1)
scn.unit_settings.system = 'METRIC'
scn.unit_settings.scale_length = 0.01
bpy.ops.object.select_all(action='DESELECT')
mesh.select_set(True)
bpy.context.view_layer.objects.active = mesh
bpy.ops.object.parent_clear(type='CLEAR_KEEP_TRANSFORM')
arm.location = (0, 0, 0)
for o in (arm, mesh):
    o.scale = (100, 100, 100)
    o.location = (0, 0, 0)
bpy.context.view_layer.update()
bpy.ops.object.select_all(action='DESELECT')
for o in (arm, mesh): o.select_set(True)
bpy.context.view_layer.objects.active = arm
bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
mesh.parent = arm
mesh.matrix_parent_inverse.identity()
for a in bpy.data.actions:
    for fc in channelbag(a).fcurves:
        if fc.data_path.endswith('.location'):
            for k in fc.keyframe_points:
                k.co.y *= 100; k.handle_left.y *= 100; k.handle_right.y *= 100
            fc.update()
bpy.context.view_layer.update()
print('OPENMAN height (cm)', round(max((mesh.matrix_world @ Vector(c)).z for c in mesh.bound_box), 1),
      'head bone at', round((arm.matrix_world @ arm.data.bones['head'].head_local).z, 1))

# ---------------------------------------------------------------- export
fbx = os.path.join(OUT, 'OpenMan.fbx')
bpy.ops.object.select_all(action='SELECT')
bpy.ops.export_scene.fbx(
    filepath=fbx, use_selection=False, object_types={'ARMATURE', 'MESH'},
    apply_unit_scale=True, apply_scale_options='FBX_SCALE_NONE', global_scale=1.0,
    add_leaf_bones=False, use_armature_deform_only=False, mesh_smooth_type='FACE', use_tspace=True,
    bake_anim=True, bake_anim_use_all_actions=True, bake_anim_use_nla_strips=False,
    bake_anim_force_startend_keying=True, bake_anim_step=1.0, bake_anim_simplify_factor=0.0,
    path_mode='COPY', embed_textures=True)
print('OPENMAN actions', sorted(a.name for a in bpy.data.actions))
print('OPENMAN wrote', fbx, os.path.getsize(fbx))
