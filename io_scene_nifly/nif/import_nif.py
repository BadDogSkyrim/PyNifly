"""
Import of nif files to Blender
"""

import os
from contextlib import suppress
from mathutils import Matrix, Vector, Euler, Color
from ..pyn.nifconstants import HAVOC_SCALE_FACTOR
from math import pi
import codecs
import numpy as np
import logging
import json
from pathlib import Path
import bpy
from bpy.props import CollectionProperty, StringProperty
from bpy_extras.io_utils import ImportHelper
from .. import __package__ as base_package
from .. import bl_info
from ..pyn.niflytools import fo4FaceDict, find_trip, find_tris, MatNearEqual
from ..pyn.nifdefs import (ShaderFlags1, ShaderFlags2, BSXFlagsValues, BSValueNodeFlags, 
                     NiAVFlags, VertexFlags, PynIntFlag)
# from ..pyn.pynifly import (P.NiShape, FurnAnimationType, FurnEntryPoints, P.NiNode, P.NifFile, 
#                            P.nifly_path, P.hkxSkeletonFile)
from ..pyn import pynifly as P
from .. import blender_defs as BD
from ..util.settings import (ImportSettings, 
    PYN_BLENDER_XF_PROP,
    PYN_GAME_PROP,
    PYN_RENAME_BONES_NIFTOOLS_PROP,
    PYN_RENAME_BONES_PROP,
    PYN_ROTATE_BONES_PRETTY_PROP,
    )
from ..util.reprobj import ReprObject, ReprObjectCollection
from . import shader_io 
from . import controller 
from . import collision 
from . import connectpoint 
from ..tri.trifile import TriFile
from ..tri.import_tri import open_tri, import_tri, import_trip

log = logging.getLogger('pynifly')

NO_PARTITION_GROUP = "*NO_PARTITIONS*"
MULTIPLE_PARTITION_GROUP = "*MULTIPLE_PARTITIONS*"
UNWEIGHTED_VERTEX_GROUP = "*UNWEIGHTED_VERTICES*"
ALPHA_MAP_NAME = "VERTEX_ALPHA"
COLOR_MAP_NAME = "VERTEX_COLOR"

# Structural special node types that import as "<name>:<blocktype>" Empties so
# the outliner shows the type. Excludes nodes referenced by name (e.g.
# BSValueNode, an animation action-slot target).
SPECIAL_NODE_BLOCKTYPES = {'NiSwitchNode', 'BSMultiBoundNode', 'BSTreeNode'}

ARMATURE_BONE_GROUPS = ['NPC', 'CME']

CAMERA_LENS = 80


# Properties that don't need to be remembered on imported objects.
NISHAPE_IGNORE = [
    "bufSize", 
    'bufType',
    "id", 
    "nameID", 
    "controllerID", 
    "extraDataCount", 
    "transform",
    "propertyCount",
    "collisionID",
    "hasVertices", 
    "hasNormals", 
    "hasVertexColors",
    "hasUV", 
    "boundingSphereCenter",
    "boundingSphereRadius",
    "vertexCount",
    "triangleCount", 
    "skinInstanceID",
    "shaderPropertyID", 
    "alphaPropertyID", 
    "flags",
    "vertexFlags",
    "pynValueNodeFlags",
    "lodSize0",
    "lodSize1",
    "lodSize2",
    ]


# --------- Helper functions -------------

def get_setting(obj, setting_name, default_value):
    if setting_name in obj:
        return obj[setting_name]
    else:
        return default_value


def is_in_plane(plane, vert):
    """ Test whether vert is in the plane defined by the three vectors in plane """
    #find the plane's normal. p0, p1, and p2 are simply points on the plane (in world space)
 
    # Get vector normal to plane
    v1 = plane[0] - plane[1]
    v2 = plane[2] - plane[1]
    normal = v1.cross(v2)
    normal.normalize() 

    # Get vector from vertex to a point on the plane
    t = vert - plane[0]
    t.normalize()

    # If the dot product is 0, point is on plane
    dp = normal.dot(t)

    return round(dp, 4) == 0.0


def armatures_match(a, b):
    """Returns true if all bones of the first armature have the same position in the second"""
    bpy.ops.object.mode_set(mode = 'OBJECT')
    for bone in a.data.bones:
        if bone.name in b.data.bones:
            if not MatNearEqual(bone.matrix_local, b.data.bones[bone.name].matrix_local):
                return False
            elif not MatNearEqual(a.pose.bones[bone.name].matrix, b.pose.bones[bone.name].matrix):
                return False
            else:
                pass
        else:
            pass
    return True


# ######################################################################## ###
#                                                                          ###
# -------------------------------- IMPORT -------------------------------- ###
#                                                                          ###
# ######################################################################## ###

# -----------------------------  MESH CREATION -------------------------------

def filter_duplicate_tris(tris, shape_name):
    """Drop coincident duplicate triangles, and report how many went.

    Two triangles on the same set of vertex indices can't both exist in a Blender
    mesh -- mesh.validate() deletes the second one after the fact regardless.
    Doing it here instead means the loss can be counted and reported, and gives
    us the tri_map below.

    Vertex indices are untouched, so per-vertex data (UVs, weights, normals)
    still lines up. Per-*triangle* data does not: tri_map gives the source
    triangle index for each Blender face, and anything indexed by triangle
    (partitions, LOD buckets) has to go through it. Blender was dropping these
    on its own, without a map, which silently shifted partition assignment on
    any shape that had duplicates.

    Returns (kept triangles, tri_map, dropped count). Callers aggregate the
    counts into one message per import -- vanilla assets hit this often enough
    that a warning per shape is just noise.
    """
    if not tris:
        return tris, [], 0

    kept = []
    tri_map = []
    seen = set()
    duplicate = 0
    for i, t in enumerate(tris):
        key = frozenset(t)
        if key in seen:
            duplicate += 1
            continue
        seen.add(key)
        kept.append(t)
        tri_map.append(i)

    if duplicate:
        log.debug(f"{shape_name}: dropped {duplicate} duplicate triangle(s)")
    return kept, tri_map, duplicate


def mesh_create_normals(the_mesh, normals):
    """ 
    Create custom normals in Blender to match those on the object 
        normals = [(x, y, z)... ] 1:1 with mesh verts
    """
    if normals:
        # Make sure the normals are unit length
        # Magic incantation to set custom normals
        if hasattr(the_mesh, "use_auto_smooth"):
            the_mesh.use_auto_smooth = True
        the_mesh.normals_split_custom_set([(0, 0, 0)] * len(the_mesh.loops))
        the_mesh.normals_split_custom_set_from_vertices([Vector(v).normalized() for v in normals])


def mesh_create_partition_groups(the_shape, the_object, tri_map=None):
    """ Create groups to capture partitions

    tri_map maps each Blender face back to its source triangle (see
    filter_duplicate_tris); without it, dropped triangles shift every
    partition assignment after them.
    """
    mesh = the_object.data
    vg = the_object.vertex_groups
    partn_groups = []
    for p in the_shape.partitions:
        if p.name in vg:
            new_vg = vg[p.name]
        else:
            new_vg = vg.new(name=p.name)
        partn_groups.append(new_vg)
        if hasattr(p, "subsegments"):
            # Walk through subsegments, if any. Skyrim doesn't have them.
            for sseg in p.subsegments:
                new_vg = vg.new(name=sseg.name)
                partn_groups.append(new_vg)
    part_tris = the_shape.partition_tris
    if tri_map is not None and part_tris is not None:
        part_tris = [part_tris[i] for i in tri_map if i < len(part_tris)]
    for part_idx, face in zip(part_tris, mesh.polygons):
        if part_idx < len(partn_groups):
            this_vg = vg[partn_groups[part_idx].name]
            for lp in face.loop_indices:
                this_loop = mesh.loops[lp]
                this_vg.add((this_loop.vertex_index,), 1.0, 'ADD')
    if len(the_shape.segment_file) > 0:
        the_object['FO4_SEGMENT_FILE'] = the_shape.segment_file

    # Cut offsets (the slice-plane positions that enable runtime dismemberment)
    # are a sparse per-subsegment payload not recoverable from Blender geometry,
    # so stash them on the object as a JSON dict keyed by vertex-group name.
    # Only non-empty lists are stored.
    cut_offsets = {}
    for p in the_shape.partitions:
        for sseg in getattr(p, "subsegments", ()):
            co = getattr(sseg, "cut_offsets", None) or []
            if co:
                # Round to 4 decimals — float32 storage gives us noise tails
                # like 7.1323652267456055 that aren't meaningful.
                cut_offsets[sseg.name] = [round(v, 4) for v in co]
    if cut_offsets:
        import json
        the_object['FO4_CUT_OFFSETS'] = json.dumps(cut_offsets)

    # A shape can carry a full dismemberment segment structure yet have no cut
    # offsets on any subsegment — it won't sever a limb in game. That's silent
    # otherwise (no disks, no prop), so flag it explicitly.
    from ..pyn.dismember import shape_missing_cut_offsets
    if shape_missing_cut_offsets(the_shape.partitions):
        log.warning(
            f"{the_object.name}: FO4 shape '{the_shape.name}' has dismemberment "
            "segments but no cut offsets — it will not dismember in game.")


def mesh_create_lod_groups(the_shape, the_object, tri_map=None):
    """Create cumulative vertex groups for BSMeshLODTriShape LOD levels.

    Triangles are stored sorted by LOD: first lodSize0 are LOD0 (coarsest),
    next lodSize1 are LOD1, remaining lodSize2 are LOD2 (finest).
    All three LOD groups (LOD0, LOD1, LOD2) are always created so the user
    sees a consistent set of groups regardless of which buckets are populated.
    Groups are cumulative: LOD0 contains LOD0 tris, LOD1 contains LOD0+LOD1
    tris, LOD2 contains all tris. A Mask modifier with no vertex group is
    added so the user can select LOD0 or LOD1 to view coarser levels.
    """
    props = the_shape.properties
    if not hasattr(props, 'lodSize0'):
        return

    lod_sizes = [props.lodSize0, props.lodSize1, props.lodSize2]
    if sum(lod_sizes) == 0:
        return

    mesh = the_object.data
    vg = the_object.vertex_groups

    lod_groups = []
    for name in BD.LOD_GROUP_NAMES:
        if name in vg:
            lod_groups.append(vg[name])
        else:
            lod_groups.append(vg.new(name=name))

    # Cumulative population: a tri at LOD level L is added to groups L, L+1, L+2.
    # source tri 0..lodSize0-1  → LOD0, LOD1, LOD2
    # next lodSize1 tris        → LOD1, LOD2
    # remaining tris (LOD2)     → LOD2
    # The buckets are ranges over the *source* triangle list, so faces have to be
    # placed by their source index (tri_map) -- dropped triangles would otherwise
    # slide every later face into the wrong bucket.
    lod0_end = lod_sizes[0]
    lod1_end = lod0_end + lod_sizes[1]
    for face_idx, face in enumerate(mesh.polygons):
        src = tri_map[face_idx] if tri_map else face_idx
        lod_level = 0 if src < lod0_end else (1 if src < lod1_end else 2)
        for lp in face.loop_indices:
            vi = mesh.loops[lp].vertex_index
            for g in range(lod_level, 3):
                lod_groups[g].add((vi,), 1.0, 'ADD')

    # Mask modifier with no vertex group — shows everything (LOD2).
    # User can switch to LOD0 or LOD1 to see coarser levels.
    the_object.modifiers.new(name="LOD", type='MASK')


def import_colors(mesh:bpy.types.Mesh, shape:P.NiShape):
    try:
        use_vertex_colors = False
        use_vertex_alpha = False
        if BD.game_traits(shape.file.game).skyrim:
            use_vertex_colors = shape.shader.properties.shaderflags2_test(ShaderFlags2.VERTEX_COLORS)
            use_vertex_alpha = shape.shader.properties.shaderflags1_test(ShaderFlags1.VERTEX_ALPHA)
        else:
            # FO4: shader flags are vestigial. Whenever the shape's vertex
            # format carries colors we import both the color and alpha layers,
            # so the data round-trips faithfully. Whether the shader actually
            # *uses* vertex alpha is decided later in shader_io (e.g. tree
            # materials use vertex alpha for wind-sway weights and don't wire
            # it into the diffuse output).
            if shape.properties.hasVertexColors:
                use_vertex_colors = True
                use_vertex_alpha = True
        if use_vertex_colors \
            and shape.colors and len(shape.colors) > 0:
            clayer = mesh.color_attributes.new(name=COLOR_MAP_NAME, type='FLOAT_COLOR', domain='POINT')
            alphlayer = None
            if use_vertex_alpha:
                alphlayer = mesh.color_attributes.new(
                    name=ALPHA_MAP_NAME, type='FLOAT_COLOR', domain='POINT')
                alphlayer.name = ALPHA_MAP_NAME
        
            # Both layers are created above with domain='POINT', so index by vertex. Written in
            # one call each.
            n = len(mesh.vertices)
            colors = np.asarray(shape.colors[:n], dtype=np.float32).reshape(-1, 4)
            rgb1 = colors.copy()
            rgb1[:, 3] = 1.0
            clayer.data.foreach_set('color', rgb1.ravel())
            if alphlayer:
                alpha = np.empty_like(colors)
                alpha[:, 0:3] = colors[:, 3:4]          # grey from the vertex alpha
                alpha[:, 3] = 1.0
                alphlayer.data.foreach_set('color', alpha.ravel())
    except Exception:
        log.exception(f"Could not read colors on shape {shape.name}")


# How far a bone's node can sit from where the shape binds it before the nif counts as
# posed. Vanilla bodies and armor measure at most 0.024 (BTMaleBody's RLeg_Toe1; HeadGear1
# and Skyrim's test.nif are exact); PowerArmorFurniture, authored sitting down, measures
# 25.8. Only decides whether to record export_pose, where guessing wrong is cheap.
POSED_BONE_THRESHOLD = 0.1

# How far the bones of a skeleton-owning nif may disagree about where the skin is before we
# stop deriving a global-to-skin at all -- see skin_space_is_nif_space. This one re-places
# the whole rig, so it wants a wide margin, and the data gives one. Across the 126 skinned
# test fixtures the nifs that own their skeleton either agree exactly (Baby, TorsoRoboBrain,
# WorkstationArmorB01, treeaspen03 and six more) or disagree hugely: 85 for the power armor,
# 95-114 for the animatrons, 601 for a skinned tree, 778 for VltGearDoor01. The lone
# in-between case is loincloth_1 at 4.1, which is not posed and must not be caught.
POSED_SKELETON_THRESHOLD = 20.0


class NifImporter(BD.Warns):
    """
    Does the work of importing a nif, independent of Blender's operator interface.
    """
    def __init__(self, 
                 filename_list, # Files may be combined into one Blender object
                 target_objects=None, # Object to fold imported objects into, if possible
                 target_armatures=None, # Armatures to use for imported objects
                 import_settings=None, # Dictionary of settings
                 collection=None, # Collection to link objects into, null to create new collection 
                 reference_skel=None, # Reference skeleton for bone creation (P.NifFile)
                 base_transform=Matrix.Identity(4), # Transform to apply to root
                 context=bpy.context,
                 chargen_ext="chargen", # Extension for chargen tri files
                 animation_name=None, # Base name of animation being imported, if any
                 scale=1.0,
                 anim_warn=False
                 ):
        
        self.filename_list = filename_list
        self.target_armatures = set(target_armatures) if target_armatures else set()
        self.preexisting_armatures = set(self.target_armatures)  # armatures that existed before import
        # Existing bones by lowercase name. The games match bone names regardless of case
        # (FO4's skeleton.hkx says Spine1, its nifs SPINE1), so a nif bone that differs
        # only in case is the existing bone.
        self.existing_bone_case = {b.name.lower(): b.name
                                   for a in self.preexisting_armatures for b in a.data.bones}
        self.collection = collection
        self.settings = import_settings
        # A reference skeleton the caller chose is used for every file; otherwise each file
        # gets the bundled skeleton it fits best. Starfield's own skeleton nifs are in
        # Havok metres and are converted, so the reference matches the binds.
        self.reference_given = reference_skel is not None
        self.reference_skel = P.reference_in_game_units(reference_skel)
        self.import_xf = base_transform # Transform applied to root for blender convenience.
        self.context = context
        self.chargen_ext = chargen_ext
        self.animation_name = animation_name
        self.anim_warn = anim_warn
        self.scale = scale
        # Converts this nif's node transforms into the reference skeleton's units. Set
        # per file as it is loaded; 1.0 unless the two disagree (see node_unit_scale).
        self.node_scale = 1.0

        self.armature = None # Armature used for current shape import
        if target_armatures: self.armature = next(iter(target_armatures))
        # FO4 cut-disk visualization: shapes are queued during import (when the
        # armature isn't yet bound to the mesh) and processed in a final pass
        # at the end of execute(), once self.armature is set up.
        self._pending_cut_disks = []
        # (shape name, duplicates dropped) for triangles Blender can't hold.
        # Summarized in one message at the end of execute().
        self._dropped_tris = []
        # Objects whose path animation (NiPathInterpolator) was skipped. Also one message.
        self._skipped_paths = set()
        self.context = bpy.context
        self.is_facegen = False
        self.is_skinned_tree = False
        self.is_new_armature = True # Armature is derived from current nif; set false if adding to existing arma
        self.created_child_cp = None
        self.bones = set()
        # Blender names of bones whose rest was set from NIF node transforms.
        # Pre-existing bones (e.g. from HKX skeleton import) are included so
        # set_bone_poses won't overwrite their pose.
        self.nif_rest_bones = set()
        # skin_space_is_nif_space() is a property of the whole nif, asked once per shape.
        self._skin_space_cache = {}
        # Starfield materials built in this import, shared by shapes using the same .mat.
        self._sf_material_cache = {}
        if self.armature and self.armature.data.bones:
            self.nif_rest_bones = {b.name for b in self.armature.data.bones}
        self.objects_created = ReprObjectCollection() # Dictionary of objects created, indexed by node handle
                                  # (or object name, if no handle)
        self.nodes_loaded = {} # Dictionary of nodes from the nif file loaded, indexed by Blender name
        self.loaded_meshes = [] # Holds blender objects created from shapes in a nif

        self.connect_points = connectpoint.ConnectPointCollection()
        try:
            self.connect_points.add_all(context.selected_objects)
        except AttributeError:
            self.connect_points.add_all(bpy.context.selected_objects)
        self.loaded_parent_cp = {}
        self.loaded_child_cp = {}
        
        self.nif = None # P.NifFile(filename)
        self.loc = Vector((0, 0, 0))   # location for new objects 
        self.root_object = None  # Blender representation of root object
        self.auxbones = False
        self.ref_compat = False
        self.controller_mgr = None


    def __str__(self):
        return f"""
        Importing nif: {self.filename_list} {"(FACEGEN_FILE)" if self.is_facegen else ""}
            flags: {self.settings} 
            armature: {self.armature} 
            connect points: {[x.name for x in self.connect_points.parents]}, {[x.names for x in self.connect_points.child]} 
            mesh objects: {[obj.name for obj in self.loaded_meshes]}
        """

    def incr_loc(self):
        self.loc = self.loc + (Vector((.5, .5, .5)) * self.scale) 

    def next_loc(self):
        l = self.loc
        self.incr_loc()
        return l
    
    def nif_name(self, blender_name):
        """Return the name to use in the nif for a bone."""
        if self.settings.rename_bones or self.settings.rename_bones_niftools:
            return self.nif.nif_name(blender_name)
        else:
            return blender_name
        
    def blender_name(self, nif_name):
        """Return the name to use in Blender for a bone."""
        if self.is_facegen and nif_name == "Head":
            # Facegen nifs use a "Head" bone, which appears to be the "HEAD" bone misnamed.
            return "HEAD"  
        if self.settings.rename_bones or self.settings.rename_bones_niftools:
            name = self.nif.blender_name(nif_name)
        else:
            name = nif_name
        return self.existing_bone_case.get(name.lower(), name)

    def calc_obj_transform(self, the_shape:P.NiShape, scale_factor=1.0) -> Matrix:
        """
        Returns location of the_shape ready for blender as a transform.

        If the shape isn't skinned, this is just the transform on the shape. 
        
        If the shape is skinned, return the overall shape transform to use. When there's
        no global-to-skin transform (FO4), calculate that by averaging the transform of
        all the bones. If there is a global-to-skin transform, combine the transform on
        the base shape, the global-to-skin transform, and the average of the bone
        transforms. All these elements have to be taken into account.

        scale_factor is applied to the transform but not to its scale component --
        scale_factor is used to transform vert locations so it's not needed on the
        transform.
        """
        if not hasattr(the_shape, "has_skin_instance") or not the_shape.has_skin_instance:
            # Statics get transformed according to the shape's transform
            return BD.apply_scale_xf(BD.transform_to_matrix(the_shape.transform), scale_factor)

        # Starfield stores no bone NiNodes, so calc_global_to_skin() (which averages the
        # bone NiNode transforms) comes back empty and the shape would be left in its raw
        # skin space -- rotated/offset from world (the body's skin space is rotated 90 deg
        # about Y with the head at the origin; a hand's is rotated differently again).
        # Recover skin->world from the reference skeleton instead. This positions the mesh
        # in skeleton space and, since set_parent_arma reads it back via calc_skin_transform,
        # lands the weighted bones at their skeleton positions -- consistent with the
        # connecting bones pulled from the reference skeleton.
        if self.nif.game == 'SF':
            s2w = self._sf_skin_to_world(the_shape)
            if s2w is not None:
                return BD.apply_scale_xf(s2w, scale_factor)

        # Global-to-skin transform is what offsets all the vertices together, e.g. so that
        # heads can be positioned at the origin. Put the reverse transform on the blender 
        # object so they can be worked on in their skinned position.
        # Use the one on the NiSkinData if it exists.
        #xform = the_shape.global_to_skin_data
        #if True: #xform is None:
        xf = Matrix.Identity(4)

        # If there's a global-to-skin transform, combine it with the shape's own transform
        # and use that with the transform implied in the bones. If there's no
        # global-to-skin, the only transform that applies is the one in the bones.
        xform_shape = BD.transform_to_matrix(the_shape.transform)
        xform_calc = BD.transform_to_matrix(the_shape.calc_global_to_skin()) 
        if the_shape.has_global_to_skin:
            # The global-to-skin doesn't stand alone. It has to be combined with the
            # shape's transform and the transform from the bind positions. E.g. the
            # Argonian head has a null global-to-skin and uses the bone transforms to lift
            # itself into place. 
            xform = BD.transform_to_matrix(the_shape.global_to_skin)
            xf = (xform_shape @ xform @ xform_calc).inverted()
        elif self.skin_space_is_nif_space():
            # Nothing stored, and nothing to derive one from -- xform_calc is the median of
            # transforms that disagree, not a position anything is actually at. Leave the
            # mesh in the skin space the file stores it in, which is what NifSkope draws
            # with skinning off. The rest bones come from this same transform, so mesh and
            # bones move together and the posed result is untouched.
            xf = xform_shape
        else:
            xf = xform_calc.inverted()
            
        return BD.apply_scale_xf(xf, scale_factor)


    def _sf_world_from_armature(self, shape, arma) -> Matrix:
        """Where a Starfield skinned shape belongs, in world space, according to the rest
        bones of an armature it shares bones with -- or None if it shares none.

        Each shared bone answers "the skin sits at my rest position @ my skin-to-bone".
        Vanilla human meshes share one skin space, so for a mesh joining another's armature
        every shared bone gives the same answer, exactly. That's better than
        _sf_skin_to_world's estimate from the reference skeleton, which fits vanilla's binds
        only to ~0.02 (and not at all for a female part if the male one is the reference)."""
        mats = []
        for i, bn in enumerate(shape.bone_names):
            blend_name = self.blender_name(bn)
            if blend_name not in arma.data.bones:
                continue
            s2b = shape.get_shape_skin_to_bone_by_index(i)
            if s2b is None:
                continue
            bone_xf = BD.get_bone_xform(arma, blend_name, self.nif.game, False, False)
            mats.append(arma.matrix_world @ bone_xf
                        @ BD.apply_scale_xf(BD.transform_to_matrix(s2b), self.scale))
        if not mats:
            return None
        result = mats[0].copy()
        if len(mats) > 1:
            t = Vector((0.0, 0.0, 0.0))
            for m in mats:
                t = t + m.translation
            result.translation = t / len(mats)
        return result

    def _sf_world_from_bound_meshes(self, arma, exclude) -> Matrix:
        """The placement of a Starfield mesh already bound to the armature, or None.

        For a mesh that shares no bones with the armature -- an eye, binding only its eye
        bone, joining a head's armature. Vanilla human parts of one sex share a skin space, so
        it belongs exactly where the meshes already there are. The reference skeleton is no
        guide: its eye bones sit about 0.22 units further in than the eyes' own binds."""
        for obj in self.context.scene.objects:
            if (obj is not exclude and obj.type == 'MESH'
                    and obj.get(PYN_GAME_PROP) == 'SF'
                    and any(m.type == 'ARMATURE' and m.object is arma for m in obj.modifiers)):
                return obj.matrix_world.copy()
        return None

    def _sf_skin_to_world(self, shape) -> Matrix:
        """Recover the skin->world transform for a Starfield skinned shape from the
        reference skeleton. SF carries no bone NiNodes, so the DLL's bone-averaging
        global-to-skin returns nothing. For each bind bone B present in the reference
        skeleton, skin->world = skel_world_B @ skin_to_bone_B; these agree for a rigid
        bind, so we average the translation (the rotation is common) for robustness.
        Returns None if there's no reference skeleton or no shared bones."""
        if not self.reference_skel or not hasattr(shape, 'bone_names'):
            return None
        mats = []
        for i, bn in enumerate(shape.bone_names):
            if bn in self.reference_skel.nodes:
                s2b = shape.get_shape_skin_to_bone_by_index(i)
                if s2b is None:
                    continue
                skel_world = BD.transform_to_matrix(
                    self.reference_skel.nodes[bn].global_transform)
                mats.append(skel_world @ BD.transform_to_matrix(s2b))
        if not mats:
            return None
        result = mats[0].copy()
        if len(mats) > 1:
            t = Vector((0.0, 0.0, 0.0))
            for m in mats:
                t = t + m.translation
            result.translation = t / len(mats)
        return result


    # -----------------------------  EXTRA DATA  -------------------------------

    def import_bound(self, node, parent_obj, extblock:P.BSBound):
        bpy.ops.mesh.primitive_cube_add(
            size=1, 
            enter_editmode=False, 
            calc_uvs=False,
            align='WORLD', 
            location=extblock.center, 
            scale=(extblock.half_extents[0]*2, 
                   extblock.half_extents[1]*2, 
                   extblock.half_extents[2]*2))
        bpy.context.object.display_type = 'WIRE'

        ed = bpy.context.object
        ed.name = "BSBound:" + extblock.name
        ed.show_name = True
        ed.parent = parent_obj
        self.objects_created.add(ReprObject(blender_obj=ed))
        BD.link_to_collection(self.collection, ed)


    def import_bone_lod(self, node, parent_obj, extblock:P.BSBoneLODExtraData):
        bpy.ops.object.add(radius=self.scale, type='EMPTY', location=self.next_loc())
        ed = bpy.context.object
        ed.name = "BSBoneLOD:" + extblock.name
        ed.show_name = True
        from . import pyn_props
        pyn_props.set_group(ed, 'pyn_bonelod', value=json.dumps(extblock.lod_data))
        ed.parent = parent_obj
        self.objects_created.add(ReprObject(blender_obj=ed))
        BD.link_to_collection(self.collection, ed)


    def import_bsx(self, node, parent_obj, extblock:P.BSXFlags):
        bpy.ops.object.add(radius=self.scale, type='EMPTY', location=self.next_loc())
        ed = bpy.context.object
        ed.name = "BSXFlags:" + extblock.name
        ed.show_name = True
        ed.empty_display_type = 'SPHERE'
        from . import pyn_props
        pyn_props.set_group(ed, 'pyn_bsxflags', name=extblock.name, value=extblock.flags.fullname)
        ed.parent = parent_obj
        self.objects_created.add(ReprObject(blender_obj=ed))
        BD.link_to_collection(self.collection, ed)


    def import_bone_translations(self, node, parent_obj, extblock):
        """Starfield BoneTranslations: an Empty for the block, 'BoneTranslations:<name>', and a
        marker Empty per entry, '<name>:<bone>', where that bone goes: C_Head moved by the
        entry's offset (metres, in C_Head's frame). Every vanilla crowd head carries one for its
        eyes. The markers are placed once the meshes are, in place_bone_translations."""
        bpy.ops.object.add(radius=self.scale, type='EMPTY', location=self.next_loc())
        ed = bpy.context.object
        ed.name = "BoneTranslations:" + extblock.name
        ed.show_name = True
        ed.empty_display_type = 'SPHERE'
        from . import pyn_props
        pyn_props.set_group(ed, 'pyn_bonetrans', name=extblock.name)
        ed.parent = parent_obj
        self.objects_created.add(ReprObject(blender_obj=ed))
        BD.link_to_collection(self.collection, ed)
        if not hasattr(self, '_pending_bonetrans'):
            self._pending_bonetrans = []
        self._pending_bonetrans.append((ed, extblock.name, extblock.translations))


    def place_bone_translations(self):
        """Put the BoneTranslations markers where their bones go. The offsets are relative to
        C_Head, so they need a shape skinned to C_Head to say where C_Head is."""
        if not getattr(self, '_pending_bonetrans', None):
            return
        bpy.context.view_layer.update()
        ref = next(((o, self.nodes_loaded[o.name]) for o in self.loaded_meshes
                    if o.name in self.nodes_loaded
                    and 'C_Head' in getattr(self.nodes_loaded[o.name], 'bone_names', [])), None)
        for ed, name, entries in self._pending_bonetrans:
            if ref:
                obj, shape = ref
                head = obj.matrix_world @ BD.apply_scale_xf(BD.bind_position(shape, 'C_Head'),
                                                            self.scale)
            else:
                log.warning(f"{ed.name}: no shape in this nif is skinned to C_Head, so its "
                            f"markers can't be placed relative to it; they sit at the Empty")
                head = ed.matrix_world
            for bone, v in entries:
                m = bpy.data.objects.new(f"{name}:{bone}", None)
                m.empty_display_type = 'SPHERE'
                m.empty_display_size = 0.5 * self.scale
                m.show_name = True
                BD.link_to_collection(self.collection, m)
                m.parent = ed
                m.matrix_world = Matrix.Translation(
                    head @ (Vector(v) * HAVOC_SCALE_FACTOR * self.scale))
        self._pending_bonetrans = []


    def import_integers(self, node, parent_obj, extblock):
        """NiIntegersExtraData -- PLURAL, an array of uint32. Starfield's 'AnimationFlagExtra'
        sits on the BSGeometry shape this way. Values are kept as a comma-separated string for the
        same reason the singular block's is a string (uint32 range), plus a variable length."""
        bpy.ops.object.add(radius=self.scale, type='EMPTY', location=self.next_loc())
        ed = bpy.context.object
        ed.name = "NiIntegersExtraData:" + extblock.name
        ed.show_name = True
        ed.empty_display_type = 'SPHERE'
        from . import pyn_props
        pyn_props.set_group(ed, 'pyn_niintsdata', name=extblock.name,
                            value=','.join(str(v) for v in extblock.values))
        ed.parent = parent_obj
        self.objects_created.add(ReprObject(blender_obj=ed))
        BD.link_to_collection(self.collection, ed)


    def import_integer(self, node, parent_obj, extblock:P.NiIntegerExtraData):
        bpy.ops.object.add(radius=self.scale, type='EMPTY', location=self.next_loc())
        ed = bpy.context.object
        ed.name = "NiIntegerExtraData:" + extblock.name
        ed.show_name = True
        ed.empty_display_type = 'SPHERE'
        from . import pyn_props
        pyn_props.set_group(ed, 'pyn_niintdata', name=extblock.name,
                            value=str(extblock.integer_data))
        ed.parent = parent_obj
        self.objects_created.add(ReprObject(blender_obj=ed))
        BD.link_to_collection(self.collection, ed)


    def import_inventory_marker(self, node, parent_obj, invm:P.BSInvMarker):
        bpy.ops.object.add(type='CAMERA', 
                            location=[0, 100, 0],
                            rotation=[-pi/2, pi, 0])
        ed = bpy.context.object
        ed.name = "BSInvMarker:" + invm.name
        ed.show_name = True 

        neut = BD.MatrixLocRotScale((0, 100, 0),
                                    Euler((-pi/2, pi, 0), 'XYZ'),
                                    (1,1,1))
        mx = BD.MatrixLocRotScale((0,0,0), 
                                Euler(Vector(invm.rotation)/1000, 'XYZ'),
                                (1,1,1))
        ed.matrix_world = mx @ neut
        mx, focal_len = BD.inv_to_cam(invm.rotation, invm.zoom)
        ed.data.lens = focal_len

        from . import pyn_props
        pyn_props.set_group(ed, 'pyn_invmarker', name=invm.name,
                            rotation=(invm.rotation[0], invm.rotation[1], invm.rotation[2]),
                            zoom=invm.zoom)

        ed.parent = parent_obj
        self.objects_created.add(ReprObject(blender_obj=ed))
        BD.link_to_collection(self.collection, ed)

        # Set up the render resolution to work for the inventory marker camera.
        self.context.scene.render.resolution_x = 1400
        self.context.scene.render.resolution_y = 1200


    def import_furniture_markers(self, node, parent_obj, fm:P.BSFurnitureMarkerNode):
        """
        Import furniture markers from BSFurnitureMarkerNode.
        Creates a Blender empty object for each furniture marker position.
        """
        # Import each furniture marker as a separate Blender object
        for i, marker in enumerate(fm.furniture_markers):
            bpy.ops.object.add(radius=1.0, type='EMPTY')
            obj = bpy.context.object
            obj.name = "BSFurnitureMarkerNode:" + fm.name
            obj.show_name = True
            obj.empty_display_type = 'SINGLE_ARROW'
            obj.location = Vector(marker.offset[:]) * self.scale
            obj.rotation_euler = (-pi/2, 0, marker.heading)
            obj.scale = Vector((40,10,10)) * self.scale
            from . import pyn_props
            pyn_props.set_group(obj, 'pyn_furniture',
                                animation_type=marker.animation_type_name,
                                entry_points=marker.entry_points_list)
            obj.parent = parent_obj
            self.objects_created.add(ReprObject(blender_obj=obj))
            BD.link_to_collection(self.collection, obj)


    def import_stringdata(self, node, parent_obj, stringdata:P.NiStringExtraData):
        bpy.ops.object.add(radius=self.scale, type='EMPTY', location=self.next_loc())
        ed = bpy.context.object
        ed.name = "NiStringExtraData:" + stringdata.name
        ed.show_name = True
        ed.empty_display_type = 'SPHERE'
        from . import pyn_props
        pyn_props.set_group(ed, 'pyn_nistrdata', name=stringdata.name, value=stringdata.string_data)
        ed.parent = parent_obj
        self.objects_created.add(ReprObject(blender_obj=ed))
        BD.link_to_collection(self.collection, ed)


    def import_behavior_graph_data(self, node, parent_obj, behavior:P.BSBehaviorGraphExtraData):
        bpy.ops.object.add(radius=self.scale, type='EMPTY', location=self.next_loc())
        ed = bpy.context.object
        ed.name = "BSBehaviorGraphExtraData:" + behavior.name
        ed.show_name = True
        ed.empty_display_type = 'SPHERE'
        from . import pyn_props
        pyn_props.set_group(ed, 'pyn_bsbehavior', name=behavior.name,
                            value=behavior.behavior_graph_file,
                            cbs=bool(behavior.controls_base_skeleton))
        ed.parent = parent_obj
        self.objects_created.add(ReprObject(blender_obj=ed))
        BD.link_to_collection(self.collection, ed)


    def import_cloth_data(self, node, parent_obj):
        for cd in self.nif.cloth_data:
            bpy.ops.object.add(radius=self.scale, type='EMPTY', location=self.next_loc())
            ed = bpy.context.object
            ed.name = "BSClothExtraData"
            ed.show_name = True
            ed.empty_display_type = 'SPHERE'
            ed['BSClothExtraData_Name'] = cd[0]
            ed['BSClothExtraData_Value'] = codecs.encode(cd[1], 'base64')
            ed.parent = parent_obj
            self.objects_created.add(ReprObject(blender_obj=ed))
            BD.link_to_collection(self.collection, ed)
            if self.nif.game in ('SF', 'FO4'):
                from . import cloth_viz
                cloth_viz.build(ed, cd[1], self.scale, self.collection, self.nif.game)


    def import_decal_placement(self, node, parent_obj,
                               decal:P.BSDecalPlacementVectorExtraData):
        import json
        bpy.ops.object.add(radius=self.scale, type='EMPTY', location=self.next_loc())
        ed = bpy.context.object
        ed.name = "BSDecalPlacementVectorExtraData:" + decal.name
        ed.show_name = True
        ed.empty_display_type = 'SPHERE'
        from . import pyn_props
        pyn_props.set_group(ed, 'pyn_bsdecal', name=decal.name,
                            value=json.dumps(decal.vector_blocks))
        ed.parent = parent_obj
        self.objects_created.add(ReprObject(blender_obj=ed))
        BD.link_to_collection(self.collection, ed)


    def import_skip(self, node, parent_obj, extblock):
        """Dummy import for extra data handled elsewhere."""
        pass


    extra_data_handlers = {
        'BSBound': import_bound,
        'BSBoneLODExtraData': import_bone_lod,
        'BSXFlags': import_bsx,
        'NiIntegerExtraData': import_integer,
        'NiIntegersExtraData': import_integers,
        'BoneTranslations': import_bone_translations,
        'BSInvMarker': import_inventory_marker,
        'BSFurnitureMarkerNode': import_furniture_markers,
        'NiStringExtraData': import_stringdata,
        'BSBehaviorGraphExtraData': import_behavior_graph_data,
        'BSDecalPlacementVectorExtraData': import_decal_placement,
        'BSConnectPoint::Parents': import_skip,
        'BSConnectPoint::Children': import_skip,
        }


    def import_extra(self, parent_obj:bpy.types.Object, n:P.NiNode):
        """ Import any extra data from the node, and create corresponding shapes. 
            If n is None, get the extra data from the root.
        """
        if not n: n = self.nif.rootNode
        if not parent_obj: parent_obj = self.root_object

        for extradata in n.extra_data():
            handler = self.extra_data_handlers.get(extradata.blockname)
            if handler:
                try:
                    handler(self, n, parent_obj, extradata)
                except Exception as e:
                    log.exception(f"Error importing extra data block {extradata.blockname} on node {n.name}")
            else:
                log.warning(f"Unknown extra data block {extradata.blockname} on node {n.name}") 
        
        # Cloth data is BSExtraData not NiExtraData, so find it separately.
        if n == self.nif.rootNode:
            self.import_cloth_data(n, parent_obj)


    def bone_in_armatures(self, bone_name):
        """Determine whether a bone is in one of the armatures we've imported.
        Returns the bone or None.
        """
        for arma in self.target_armatures:
            if bone_name in arma.data.bones:
                return arma.data.bones[bone_name]
        return None


    def import_ninode(self, arma, ninode:P.NiNode, parent=None):
        """Create Blender representation of an NiNode

        Don't import the node if (1) it's already been imported, (2) it's been imported as
        a bone in the skeleton, or (3) it's the root node
        
        * arma = armature to add the bone to; may be None
        * ninode = nif node
        * parent = Blender parent for new object
        * Returns the Blender representation of the node, either an object or a bone, or
          none
        """
        robj = self.objects_created.find_nifnode(ninode)
        if robj: return robj.blender_obj
        obj = None

        bl_name = self.blender_name(ninode.name)
        bn = self.bone_in_armatures(bl_name)
        if bn: return bn 

        if not parent: parent = self.root_object
        skelbone = None
        if self.reference_skel and ninode.name in self.reference_skel.nodes:
            skelbone = self.reference_skel.nodes[ninode.name]

        elif ninode.file.game == "FO4" and ninode.name in fo4FaceDict.byNif:
            skelbone = fo4FaceDict.byNif[ninode.name]

        if (skelbone and arma) or (parent and type(parent) == bpy.types.Bone):
            # IF have not created this as bone in an armature already AND it's a known
            # skeleton bone, AND we have an armature, OR if its parent is abone in the
            # armature THEN create it as an armature bone even tho it's not used in the
            # shape
            arma = self.armature
            blname = self.blender_name(ninode.name)
            BD.ObjectSelect([arma])
            bpy.ops.object.mode_set(mode = 'EDIT')
            parent_editbone = None
            if parent and type(parent) == bpy.types.Bone:
                parent_editbone = arma.data.edit_bones.get(parent.name)

            if parent_editbone is not None and blname not in arma.data.edit_bones:
                # Place it relative to the parent bone rather than at its own position in
                # the nif, so it keeps the offset the nif gives it whatever the parent's
                # rest position is. The parent's rest is the skin's bind position, which
                # is not where the bone NiNode sits: the power armor's AnimObject* nodes
                # are meant to be in the palms of the hands, and placing them absolutely
                # left them hanging a few units away.
                R = BD.game_rotations[BD.game_axes[self.nif.game]][0]
                node_local = BD.apply_scale_xf(
                    BD.transform_to_matrix(ninode.transform), self.scale)
                bn = BD.create_bone(arma.data, blname,
                                    parent_editbone.matrix @ R.inverted() @ node_local,
                                    self.nif.game, 1.0, 0)
                self.nif_rest_bones.add(blname)
            else:
                bn = self.add_bone_to_arma(arma, blname, ninode.name)

            # Parent it here. connect_armature, which does the parenting for everything
            # else, has already run by the time these bones are created, so without this
            # the bone floats free of the skeleton: it sits at a plausible rest position
            # but doesn't follow its parent when the armature is posed or animated.
            if bn is not None and parent_editbone is not None:
                bn.parent = parent_editbone
            bpy.ops.object.mode_set(mode = 'OBJECT')
            # Its collision, as connect_armature imports a bone's: a node under a skin bone
            # can carry one (the vault gear door's walkway rails, the EatOTronics' windows),
            # and returning here without it lost it on export.
            if ninode.collision_object and self.settings.import_collisions:
                try:
                    collision.CollisionHandler.import_collision_obj(
                        self, ninode.collision_object, arma, ninode)
                except Exception:
                    log.exception(f"Error importing collisions {ninode.name}")
            # Return the Bone, not the EditBone--that one goes invalid on leaving edit
            # mode, and callers pass it back as the parent of the next node down.
            return arma.data.bones.get(blname)

        # If not a known skeleton bone, just import as an EMPTY object.
        # Use the data API rather than bpy.ops.object.add — the operator triggers a
        # dependency-graph update on every call, which adds up fast on collision/
        # controller-heavy nifs (e.g. 244 calls = ~0.5s on FO4 GearDoor).
        # Structural special node types are named "<name>:<blocktype>" so the
        # outliner shows the type, matching the extra-data/root convention. Scoped
        # to a set (not all non-NiNode) so nodes referenced by name elsewhere --
        # e.g. BSValueNode addon nodes targeted by animation action slots -- keep
        # their bare name. Plain nameless NiNodes fall back to the block name. The
        # true nif name (possibly empty) is preserved in pynNodeName below; export
        # strips the ":<blocktype>" suffix back off.
        if ninode.blockname in SPECIAL_NODE_BLOCKTYPES and ninode.name:
            obj_name = ninode.name + ":" + ninode.blockname
        else:
            obj_name = ninode.name or ninode.blockname
        obj = bpy.data.objects.new(obj_name, None)
        obj.empty_display_size = 1.0
        bpy.context.collection.objects.link(obj)
        # Downstream code expects this object to be active (mirroring what
        # bpy.ops.object.add used to do).
        bpy.context.view_layer.objects.active = obj
        obj["pynBlockName"] = ninode.blockname
        obj["pynNodeName"] = ninode.name
        if hasattr(ninode.properties, 'valueNodeFlags'):
            obj["pynValueNodeFlags"] = BSValueNodeFlags(ninode.properties.valueNodeFlags).fullname
        # if ninode.blockname == 'BSValueNode':
        #     obj["pynValue"] = ninode.properties.value
        #     obj["pynValueNodeFlags"] = BSValueNodeFlags(ninode.properties.valueNodeFlags).fullname
        if hasattr(ninode, 'flags'):
            obj["pynNodeFlags"] = NiAVFlags(ninode.flags).fullname
        #     # NiControllerSequence blocks don't have flags
        #     obj["pynNodeFlags"] = NiAVFlags(ninode.flags).fullname
        # except:
        #     pass
        from . import pyn_props
        pyn_props.import_block_props(obj, ninode.properties, ignore=NISHAPE_IGNORE, game=ninode.file.game)

        # Only the root node gets the import transform. It gets applied to all children automatically.
        if ninode.id == 0: 
            bpy.ops.object.mode_set(mode = 'OBJECT')
            obj.name = ninode.name + ":ROOT"
            obj["pynRoot"] = True
            obj.pyn_export.blender_xf = MatNearEqual(self.import_xf, BD.blender_import_xf)
            obj[PYN_GAME_PROP] = self.nif.game
            obj.empty_display_type = 'CONE'

            try:
                mx = self.import_xf @ BD.transform_to_matrix(ninode.transform)
            except (TypeError, ValueError):
                mx = Matrix.Identity(4)
            obj.matrix_local = mx

            self.root_object = obj
            parent = None
        else:
            obj.matrix_local = BD.transform_to_matrix(ninode.transform)

        if parent:
            if type(parent) == bpy.types.Object:
                obj.parent = parent
            else:
                # Can't set a bone as parent, but get the node in the right position
                obj.matrix_local = BD.apply_scale_xf(
                    BD.transform_to_matrix(ninode.global_transform), self.scale) 
                obj.parent = self.root_object
        self.objects_created.add(ReprObject(blender_obj=obj, nifnode=ninode))
        BD.link_to_collection(self.collection, obj)

        try:
            if ninode.collision_object and self.settings.import_collisions:
                collision.CollisionHandler.import_collision_obj(
                    self, ninode.collision_object, obj, node=ninode)
        except Exception:
            log.exception(f"Error importing collisions {ninode.name}")

        try:
            self.import_extra(obj, ninode)
        except Exception:
            log.exception(f"Error importing extra data {ninode.name}")

        try:
            if ninode.blockname == 'BSMultiBoundNode':
                self.import_multibound_obb(ninode, obj)
        except Exception:
            log.exception(f"Error importing multibound {ninode.name}")

        try:
            if ninode.blockname == 'BSTreeNode':
                # Bones1 (armature root) + Bones2 (the rest) node-pointer arrays,
                # stored as nif-name lists; export re-resolves them to nodes.
                obj['pynBSTreeBones1'] = json.dumps(ninode.bones1)
                obj['pynBSTreeBones2'] = json.dumps(ninode.bones2)
        except Exception:
            log.exception(f"Error importing BSTreeNode bones {ninode.name}")

        try:
            if self.root_object != obj and ninode.controller and self.settings.import_animations: 
                # import animations if this isn't the root node. If it is, they may reference
                # any of the root's children and so wait until those can be imported.
                if self.anim_warn:
                    self.warn(f"io_scene_nifly does not support importing animations on Blender version {bpy.app.version} .")
                    self.anim_warn = False
                else:
                    self.controller_mgr.import_controller(ninode.controller, 
                                                          arma if arma else obj, 
                                                          obj)
        except Exception:
            log.exception(f"Error importing controllers {ninode.name}")
        
        return obj


    def import_node_parents(self, arma, node: P.NiNode):
        """Import the chain of parents of the given node all the way up to the root"""
        # Get list of parents of the given node from the list, bottom-up. 
        parents = []
        n = node.parent
        while n:
            parents.insert(0, n)
            n = n.parent

        # Create the parents top-down
        obj = None
        p = None
        for ch in parents: # [0] is the root node
            obj = self.import_ninode(arma, ch, p)
            p = obj

        return obj


    def import_loose_ninodes(self, nif, arma=None):
        """
        Import any NiNodes that don't have any special purpose--likely skeleton bones
        that aren't used in shapes.
        """
        original_bones = set()
        if arma:
            for n in arma.data.bones.keys():
                original_bones.add(n)

        for nm, n in nif.nodes.items():
            if (# Isn't collision, or we are importing collisions
                (not nm.startswith('bhk') or self.settings.import_collisions) 
                # Isn't a shader node, which are handled with their parent
                and (not n.__class__.__name__.startswith('NiShader'))
                # Isn't an editor marker, or we are importing editor markers
                and ((n.id not in self.editor_markers) 
                     or (not self.settings.smart_editor_markers))): 
                p = self.import_node_parents(arma, n)
                self.import_ninode(arma, n, p)
        
        if arma:
            # Set the pose position for the bones we just added
            new_bones = set(arma.data.bones.keys()).difference(original_bones)
            bone_names = [(self.nif_name(n), n) for n in new_bones]
            self.set_bone_poses(arma, nif, bone_names)


    def mesh_create_bone_groups(self, the_shape, the_object):
        """ Create groups to capture bone weights.

        Iterate the unique bones (deduped by node id): the raw bone list is
        partition-palette-aligned and repeats bones, which would otherwise
        produce duplicate '.001'/'.002' vertex groups. bone_weights is keyed by
        the same unique names and already aggregates across the repeats.
        """
        vg = the_object.vertex_groups
        for bone_name in the_shape.unique_bone_names:
            new_vg = vg.new(name=self.blender_name(bone_name))
            # One call per distinct weight, not one per vertex: vertices sharing a weight
            # (quantized weights repeat a lot) go in together.
            by_weight = {}
            for v, w in the_shape.bone_weights[bone_name]:
                by_weight.setdefault(w, []).append(v)
            for w, verts in by_weight.items():
                new_vg.add(verts, w, 'ADD')


    def import_multibound_obb(self, ninode, node_obj):
        """Represent a BSMultiBoundNode's OBB as a wireframe cube child.

        The cube's local transform encodes the OBB: location = center,
        rotation = the 3x3, scale = the half-extents (so dimensions = 2x size).
        Export decomposes it back. Marked so it isn't exported as a mesh shape.
        """
        mb = ninode.multibound
        if mb is None:
            return
        obb = mb.data
        if obb is None or obb.blockname != 'BSMultiBoundOBB':
            return  # AABB / Sphere variants not represented yet

        center = Vector(obb.center[:])
        size = Vector(obb.size[:])
        rot = Matrix([obb.rotation[0][:], obb.rotation[1][:], obb.rotation[2][:]])

        verts = [(-1,-1,-1), (1,-1,-1), (1,1,-1), (-1,1,-1),
                 (-1,-1, 1), (1,-1, 1), (1,1, 1), (-1,1, 1)]
        faces = [(0,1,2,3), (4,7,6,5), (0,4,5,1), (1,5,6,2), (2,6,7,3), (3,7,4,0)]
        cube_name = (ninode.name + ":BSMultiBoundOBB") if ninode.name \
                    else "BSMultiBoundOBB"
        mesh = bpy.data.meshes.new(cube_name)
        mesh.from_pydata(verts, [], faces)
        mesh.update()
        cube = bpy.data.objects.new(cube_name, mesh)
        cube['pynBlockName'] = 'BSMultiBoundOBB'
        cube['pynMultiBoundOBB'] = True
        cube.display_type = 'WIRE'
        cube.matrix_local = BD.MatrixLocRotScale(center, rot, size)
        cube.parent = node_obj
        BD.link_to_collection(self.collection, cube)


    def create_cut_offset_disks(self, the_shape, the_object):
        """Visualize FO4 dismemberment cut offsets as thin cylindrical disks
        perpendicular to the dismember bone at each cut distance.

        Bone identity comes from the shape's SSF (segment file): it maps each
        (segment, subsegment) reference to the skeleton bone that severs there.
        We resolve the SSF path the same way materials/textures are resolved and
        read it with `parse_ssf`. If the SSF can't be found, cut visualization is
        skipped entirely (the cut data is still carried on the mesh's
        FO4_CUT_OFFSETS prop, so export can still write it).

        The cut *direction* (the bone's limb axis) comes from bone orientation,
        not the bone hierarchy: a body mesh's armature only holds the bones that
        skin it, so parent/child chains are incomplete — only a full skeleton.nif
        has them. Blender bone local +Y is head->tail, which is the limb axis
        when bones were imported with rotate-bones-pretty ON; with it OFF the
        bones are default-direction stubs and the limb axis is local +X. Which
        applies is recorded per-armature in PYN_ROTATE_BONES_PRETTY.

        Each disk records its dismember material ("Bone ID") in a custom prop so
        export recovers it without re-deriving. Disks are named "<bone> <n>",
        linked into a "<obj>_Cutpoints" collection nested under the mesh's own
        collection, and bone-parented so they follow pose.
        """
        if 'FO4_CUT_OFFSETS' not in the_object.keys():
            return
        cuts_map = json.loads(the_object['FO4_CUT_OFFSETS'])
        if not cuts_map:
            return

        # Prefer the mesh's actual armature binding; fall back to the
        # importer's current armature. Either is set by end-of-execute().
        arma = the_object.find_armature() or self.armature
        if arma is None:
            log.debug(f"create_cut_offset_disks({the_object.name}): no armature, skipping")
            return
        arma_bones = arma.data.bones
        arma_bone_names = set(arma_bones.keys())

        # --- Resolve and read the SSF to map subseg -> severing bone ---------
        from ..pyn.niflytools import find_referenced_file
        from ..pyn.dismember import parse_ssf, FO4_MATERIAL_TO_BONE
        seg_file = (getattr(the_shape, "segment_file", "")
                    or the_object.get('FO4_SEGMENT_FILE', "") or "")
        if not seg_file:
            log.warning(
                f"{the_object.name}: no segment file (.ssf) referenced; cut "
                "offsets are preserved on FO4_CUT_OFFSETS but not visualized.")
            return
        # Prefer an SSF sitting next to the NIF (PyNifly's own export writes
        # `<nifbase>.ssf` as a sibling); otherwise resolve like a material file.
        sibling = os.path.join(os.path.dirname(self.nif.filepath),
                               os.path.basename(seg_file))
        if os.path.exists(sibling):
            ssf_path = sibling
        else:
            altpaths = BD.alt_texture_paths(self.nif.game)
            ssf_path = find_referenced_file(
                seg_file, nifpath=self.nif.filepath, root='meshes',
                alt_pathlist=altpaths)
        if not ssf_path:
            log.warning(
                f"{the_object.name}: could not find segment file '{seg_file}'; "
                "cut offsets are preserved on FO4_CUT_OFFSETS but not visualized. "
                "Put the .ssf alongside the NIF or in a configured game data path.")
            return
        with open(ssf_path, 'r', encoding='utf-8') as f:
            ssf = parse_ssf(f.read())
        # Pick this shape's entry; fall back to the sole entry if the shape name
        # doesn't match a top-level SSF key (custom bodies often rename shapes).
        subseg_to_bone = ssf.get(the_shape.name)
        if subseg_to_bone is None:
            if len(ssf) == 1:
                subseg_to_bone = next(iter(ssf.values()))
            else:
                log.warning(
                    f"{the_object.name}: shape '{the_shape.name}' not found in "
                    f"SSF '{ssf_path}' (keys {list(ssf.keys())}); skipping cut viz.")
                return

        # subseg vg name -> (seg_index, subseg_position) matching the SSF refs,
        # and -> dismember material hash (for the per-disk prop). seg.index is
        # the positional segment index nifly assigns (0-based) and the subseg
        # position is its order within the segment — exactly the SSF convention.
        name_to_ref = {}
        name_to_material = {}
        for seg in the_shape.partitions:
            for pos, ss in enumerate(getattr(seg, "subsegments", []) or []):
                name_to_ref[ss.name] = (seg.index, pos)
                name_to_material[ss.name] = getattr(ss, "material", None)

        # +Y is the limb axis when bones were imported "pretty", else +X.
        pretty = bool(arma.get(PYN_ROTATE_BONES_PRETTY_PROP, False))
        axis_col = 1 if pretty else 0

        m2arma = arma.matrix_world.inverted() @ the_object.matrix_world
        z_up = Vector((0, 0, 1))

        # Cutpoint collection, nested under the mesh's own collection (the
        # import collection if one was created). Created lazily; removed at the
        # end if nothing landed in it.
        parent_coll = (the_object.users_collection[0]
                       if the_object.users_collection else bpy.context.collection)
        coll_name = f"{the_object.name}_Cutpoints"
        coll = bpy.data.collections.get(coll_name)
        if coll is None:
            coll = bpy.data.collections.new(coll_name)
            parent_coll.children.link(coll)

        for vg_name, cut_list in cuts_map.items():
            if not cut_list:
                continue
            vg = the_object.vertex_groups.get(vg_name)
            if vg is None:
                continue

            ref = name_to_ref.get(vg_name)
            nif_bone = subseg_to_bone.get(ref) if ref is not None else None
            if nif_bone == 'DISABLED':
                # SSF explicitly disables cuts for this subseg.
                log.debug(
                    f"{the_object.name}: subseg '{vg_name}' (seg/sub {ref}) cuts "
                    "disabled in the SSF; skipping.")
                continue
            if not nif_bone:
                # The SSF DeltaBones list only enumerates some subsegs (overrides
                # and DISABLED markers); the rest are covered by the segment's
                # base bone (SSF BaseBoneName) and aren't listed individually.
                # The subseg's own dismember material hash is the canonical link
                # to its severing bone, so fall back to that.
                nif_bone = FO4_MATERIAL_TO_BONE.get(name_to_material.get(vg_name))
            if not nif_bone:
                log.warning(
                    f"{the_object.name}: subseg '{vg_name}' (seg/sub {ref}) has no "
                    "bone in the SSF or dismember material map; skipping its cuts.")
                continue
            bl_bone = self.blender_name(nif_bone)
            if bl_bone not in arma_bone_names:
                log.warning(
                    f"{the_object.name}: SSF bone '{nif_bone}' -> '{bl_bone}' is "
                    f"not in the armature; skipping cuts for subseg '{vg_name}'.")
                continue
            bone = arma_bones[bl_bone]

            # Bone head is the joint (cut origin); limb axis from orientation.
            origin = bone.head_local.copy()
            axis = bone.matrix_local.to_3x3().col[axis_col].normalized()

            # Collect this subseg's verts in armature-local space for the disk
            # radius (85th-percentile perpendicular distance from the axis).
            vg_idx = vg.index
            perp = []
            for v in the_object.data.vertices:
                if not any(g.group == vg_idx and g.weight > 0 for g in v.groups):
                    continue
                ap = (m2arma @ v.co) - origin
                perp.append((ap - axis * ap.dot(axis)).length)
            perp.sort()
            fallback_r = bone.length * 0.15
            radius = perp[int(len(perp) * 0.85)] if perp else fallback_r
            if radius <= 0:
                radius = fallback_r

            material = name_to_material.get(vg_name)
            for i, cut in enumerate(cut_list):
                bpy.ops.mesh.primitive_cylinder_add(
                    radius=radius * 1.05, depth=0.1,
                    location=(0, 0, 0), vertices=24)
                disk = bpy.context.active_object
                disk.name = f"Cutpoint {bl_bone} {i}"
                # Mark as a cutpoint helper so export never treats it as a shape
                # (Phase 6 export also keys off this to recover cuts).
                disk['FO4_CUTPOINT'] = True
                # Stash the material (uint32 hash) as a hex string — too big for
                # Blender's 32-bit int custom props. Export reads it back.
                if material is not None and material not in (-1, 0xffffffff):
                    disk['FO4_CUT_MATERIAL'] = f"0x{material:08x}"

                # Target matrix in armature-local space: cylinder Z aligned to
                # the bone axis, positioned at origin + axis*cut (distal).
                arm_local = (
                    Matrix.Translation(origin + axis * cut)
                    @ z_up.rotation_difference(axis).to_matrix().to_4x4())

                for c in list(disk.users_collection):
                    c.objects.unlink(disk)
                coll.objects.link(disk)

                disk.parent = arma
                disk.parent_type = 'BONE'
                disk.parent_bone = bl_bone
                # Refresh the parent's pose matrix before computing matrix_basis
                # from matrix_world.
                bpy.context.view_layer.update()
                disk.matrix_world = arma.matrix_world @ arm_local

        if not coll.objects:
            bpy.data.collections.remove(coll)


    def set_object_xf(self, the_shape, new_object):
        # Set the object transform to reflect the skin transform in the nif. This
        # positions the object conveniently for editing.
        # Starfield, importing onto an armature the user selected: its bones say exactly where
        # the skin goes.
        if (self.nif.game == 'SF' and getattr(the_shape, 'has_skin_instance', False)
                and self.armature in self.preexisting_armatures):
            world = self._sf_world_from_armature(the_shape, self.armature)
            if world is None:
                world = self._sf_world_from_bound_meshes(self.armature, new_object)
            if world is not None:
                new_object.matrix_world = world
                return

        mx = self.calc_obj_transform(the_shape, scale_factor=self.scale)
        if new_object.parent:
            # Have to set matrix_world because setting matrix_local doesn't seem to work.
            new_object.matrix_world = new_object.parent.matrix_world @ mx
        else:
            new_object.matrix_world = mx
            

    def import_shape(self, the_shape: P.NiShape):
        """ Import the shape to a Blender object, translating bone names if requested

        * self.objects_created = List of objects created, extended with objects associated
          with this shape. Might be more than one because of extra data nodes.
        * self.loaded_meshes = List of Blender objects created that represent meshes,
          extended with this shape.
        * self.nodes_loaded = Dictionary mapping blender name : P.NiShape from nif

        A Starfield BSGeometry becomes one mesh object per distinct .mesh among its LOD
        slots, all under the shape's container Empty. LOD0 carries the material, extra data,
        collision and animation; the other LODs share its material and are hidden.
        """
        if not isinstance(the_shape, P.BSGeometry):
            self._import_shape_lod(the_shape)
            return
        from . import sf_geometry
        lod0 = container = None
        for slots in sf_geometry.lod_groups(the_shape):
            obj, empty = self._import_shape_lod(the_shape, slots, lod0, container)
            if lod0 is None:
                lod0, container = obj, empty
            if obj is None or container is None:
                break
        # Later passes read the shape's geometry; they mean LOD0.
        if not the_shape.is_internal_geom:
            the_shape.select_mesh(0)


    def _import_shape_lod(self, the_shape: P.NiShape, slots=(0,), lod0=None, container=None):
        """Import one Blender object for the_shape: the whole shape, or for a Starfield
        BSGeometry the LOD `slots` that share one .mesh. `lod0` and `container` are the
        BSGeometry's LOD0 object and container Empty, None while importing LOD0 itself.
        Returns (object, container Empty), or (None, None) if the import failed."""
        new_object = None
        try:
            # Starfield: geometry lives in an external .mesh; resolve + load it so verts/
            # tris/uvs/normals/weights are available before the normal build reads them.
            if isinstance(the_shape, P.BSGeometry):
                from . import sf_geometry
                sf_geometry.load_geometry(the_shape, slots[0])

            v = the_shape.verts
            t = the_shape.tris
            if self.scale == 1.0:
                v = the_shape.verts
            else:
                v = [(n[0]*self.scale, n[1]*self.scale, n[2]*self.scale) for n in the_shape.verts]

            # Nameless shapes (e.g. vanilla skinned-tree BSTriShapes) would default
            # to "Object.NNN"; fall back to the block name. The true nif name
            # (possibly empty) is kept in pynNodeName for round-trip.
            shape_name = the_shape.name or the_shape.blockname
            t, tri_map, dup = filter_duplicate_tris(t, shape_name)
            if dup:
                self._dropped_tris.append((shape_name, dup))
            new_mesh = bpy.data.meshes.new(shape_name)
            new_mesh.from_pydata(v, [], t)
            new_mesh.update(calc_edges=True, calc_edges_loose=True)
            new_object = bpy.data.objects.new(shape_name, new_mesh)
            new_object['pynBlockName'] = the_shape.blockname
            new_object['pynNodeName'] = the_shape.name
            from . import pyn_props
            pyn_props.import_block_props(new_object, the_shape.properties, ignore=NISHAPE_IGNORE)
            # Starfield: stash the external .mesh path / LOD slot / internal flag so export
            # can round-trip the geometry back to its source .mesh (not recoverable from mesh).
            if isinstance(the_shape, P.BSGeometry):
                from . import sf_geometry
                sf_geometry.record_geometry_props(new_object, the_shape, slots[0])
            try:
                new_object["pynNodeFlags"] = NiAVFlags(the_shape.flags).fullname
                if the_shape.properties.vertexDesc:
                    new_object["pynVertexDesc"] = VertexFlags(the_shape.properties.vertexDesc).fullname
                skin_name = the_shape.skin_instance_name
                if skin_name and skin_name != 'BSDismemberSkinInstance':
                    new_object["pynSkinInstanceType"] = skin_name
            except Exception as e:
                log.warning(f"Error setting pynVertexDesc for {new_object.name}: {e}")
            self.loaded_meshes.append(new_object)
            self.nodes_loaded[new_object.name] = the_shape
        
            # The mesh's own data comes in even with "Import mesh only": that option leaves
            # out the armature, parenting, groups and material, not the mesh itself.
            import_colors(new_mesh, the_shape)
            BD.mesh_create_uv(new_object.data, the_shape.uvs)

            if not self.settings.mesh_only:
                # objects_created maps each nif block to ONE object -- animation targets and
                # node lookups go through it -- so a shape's further LODs stay out of it.
                if lod0 is None:
                    self.objects_created.add(ReprObject(new_object, the_shape))

                parent = self.import_node_parents(None, the_shape)

                # Parent the shape. Skinned meshes will be parented to the parent found in 
                # the nif, not to the armature. 
                if parent: # and parent != self.root_object: # and not the_shape.bone_names:
                    new_object.parent = parent

                self.mesh_create_bone_groups(the_shape, new_object)
                mesh_create_partition_groups(the_shape, new_object, tri_map)
                # Queue for end-of-import cut-disk creation (needs the armature).
                if 'FO4_CUT_OFFSETS' in new_object.keys():
                    self._pending_cut_disks.append((the_shape, new_object))
                mesh_create_lod_groups(the_shape, new_object, tri_map)

            for f in new_mesh.polygons:
                f.use_smooth = True

            new_mesh.validate(verbose=True)

            if the_shape.normals:
                mesh_create_normals(new_object.data, the_shape.normals)

            if not self.settings.mesh_only and lod0 is not None:
                # A further LOD of a Starfield shape: the block's material, extra data,
                # collision and animation came in with LOD0.
                if lod0.active_material:
                    new_object.data.materials.append(lod0.active_material)
                new_object.display_type = lod0.display_type
                for k in (PYN_GAME_PROP, PYN_BLENDER_XF_PROP, PYN_RENAME_BONES_PROP,
                          PYN_RENAME_BONES_NIFTOOLS_PROP):
                    if k in lod0:
                        new_object[k] = lod0[k]

            elif not self.settings.mesh_only:
                shader_io.ShaderImporter(sf_cache=self._sf_material_cache).import_material(
                    new_object, the_shape, BD.asset_path)
                if not new_object.active_material:
                    new_object.display_type = 'WIRE'

                if the_shape.collision_object and self.settings.import_collisions:
                    collision.CollisionHandler.import_collision_obj(
                        self, the_shape.collision_object, new_object, node=the_shape)

                if self.controller_mgr:
                    # Importing animations.
                    if the_shape.controller:
                        self.controller_mgr.import_controller(
                            the_shape.controller,
                            target_object=new_object,
                            target_element=new_object)
                        
                    elif the_shape.shader.controller:
                        self.controller_mgr.import_controller(
                            the_shape.shader.controller,
                            target_object=new_object, 
                            target_element=new_object.active_material.node_tree)
                    
                self.import_extra(new_object, the_shape)

                new_object[PYN_GAME_PROP] = self.nif.game
                new_object[PYN_BLENDER_XF_PROP] = MatNearEqual(self.import_xf, BD.blender_import_xf)
                new_object[PYN_RENAME_BONES_PROP] = self.settings.rename_bones
                new_object[PYN_RENAME_BONES_NIFTOOLS_PROP] = self.settings.rename_bones_niftools

            BD.link_to_collection(self.collection, new_object)

            # Starfield: wrap the imported geometry in a BSGeometry Empty so the
            # representation is (block container Empty) -> (one mesh child per LOD),
            # uniform for single- and multi-LOD shapes.
            if isinstance(the_shape, P.BSGeometry):
                if container is None:
                    container = self._wrap_bsgeometry(new_object, the_shape, slots)
                else:
                    self._name_lod_child(new_object, the_shape, slots)
                    for k in ('pynNodeName', 'pynNodeFlags', 'pynVertexDesc',
                              'pynSkinInstanceType', 'pynBlockName'):
                        if k in new_object:
                            del new_object[k]
                    new_object.parent = container
                    new_object.hide_set(True)

        except Exception as e:
            log.exception(f"Error importing shape {the_shape.name}: {e}")
            return None, None
        return new_object, container


    def _name_lod_child(self, mesh_obj, the_shape, slots):
        """Name a Starfield mesh object for the LOD slots it fills ('<shape>:LOD1-2'), keeping
        nodes_loaded (keyed by object name) in sync. Export reads the slots back off the name."""
        from . import sf_geometry
        base_name = the_shape.name or the_shape.blockname
        old_name = mesh_obj.name
        mesh_obj.name = base_name + sf_geometry.lod_suffix(list(slots))
        if old_name in self.nodes_loaded:
            del self.nodes_loaded[old_name]
        self.nodes_loaded[mesh_obj.name] = the_shape


    def _wrap_bsgeometry(self, mesh_obj, the_shape, slots=(0,)):
        """Insert a BSGeometry Empty as the block container above an imported SF mesh.

        The Empty owns the block-level metadata (name, flags, skin-instance type); the mesh
        child keeps its geometry, weights, material, and per-LOD pyn_sf_geometry group. Further
        LODs are parented to it as they import. The Empty is created even for a single LOD so
        the structure (and export) is uniform. Transform-transparent: the Empty sits at identity
        relative to the mesh's parent (matrix_parent_inverse stays identity on direct parent
        assignment), so the child's world transform -- set later by set_object_xf /
        set_parent_arma -- is unchanged.
        """
        base_name = the_shape.name or the_shape.blockname
        self._name_lod_child(mesh_obj, the_shape, slots)

        # Flag the container Empty with the block type, matching the extra-data/marker naming
        # convention ("<BlockType>:<name>"), so the outliner shows what it is. The prefix is
        # the real block name ('BSGeometry'), same as pynBlockName.
        empty = bpy.data.objects.new(f"{the_shape.blockname}:{base_name}", None)
        empty.empty_display_type = 'PLAIN_AXES'
        empty['pynBlockName'] = the_shape.blockname   # 'BSGeometry'
        # Move the block-identity metadata off the child onto the container Empty.
        for k in ('pynNodeName', 'pynNodeFlags', 'pynVertexDesc', 'pynSkinInstanceType'):
            if k in mesh_obj:
                empty[k] = mesh_obj[k]
                del mesh_obj[k]
        if 'pynBlockName' in mesh_obj:
            del mesh_obj['pynBlockName']

        # Insert the Empty between the mesh and its parent.
        empty.parent = mesh_obj.parent
        mesh_obj.parent = empty

        if not self.settings.mesh_only:
            self.objects_created.add(ReprObject(empty, the_shape))
        BD.link_to_collection(self.collection, empty)
        return empty


    # ------ ARMATURE IMPORT ------

    def calc_skin_transform(self, arma, obj=None) -> Matrix:
        """
        Determine the skin transform to use for this shape.
        Skin transform will be:
        - the transform on the armature if there is one, combined with the shape's own
        skin transform
        - the skin transform on the shape if there is one
        - the identity matrix
        """
        skin_xf = Matrix.Identity(4)
        # Check for a transform on the armature. If it's present, this overrules
        # everything else. 
        if not obj:
            if 'PYN_TRANSFORM' in arma:
                stored = BD.matrix_from_repr(arma['PYN_TRANSFORM'])
                if stored is not None:
                    skin_xf = stored
            return skin_xf

        if 'PYN_TRANSFORM' in arma:
            try:
                # If the object is being parented to an existing armature, use the skin
                # transform the armature used.
                arma_xf = BD.matrix_from_repr(arma['PYN_TRANSFORM'])
                if arma_xf is None:
                    raise ValueError(f"unreadable PYN_TRANSFORM on {arma.name}")
                skin_xf = obj.matrix_local.copy()
                if not MatNearEqual(arma_xf, skin_xf): 
                    log.debug(f"Transforms don't match between {arma.name} and {obj.name}" + f"\n{arma_xf.translation} != {skin_xf.translation}")
                    self.warn(f"Skin transform on {obj.name} do not match existing armature. Shapes may be offset.")
                    return skin_xf @ arma_xf.inverted()
                return arma_xf
            except Exception as e:
                self.warn(repr(e))
                skin_xf = obj.matrix_local.copy()
        else:
            skin_xf = obj.matrix_local.copy()

        return skin_xf


    def check_armature(self, obj, shape, arma):
        """Check whether an armature is consistent with the shape's bone bind positioins. 
        If a single transform will make the armature consistent, return that transform. 

        Returns
        * is_ok - armature is consistent
        * offset_xf - necessary offset from armature to shape
        """
        is_ok = True
        offset_xf = None
        offset_consistent = True

        # Every shared bone's correction -- what moves the shape's bind onto the armature's
        # rest -- including the bones that already match (identity), so a shape that matches
        # on some bones and not others isn't mistaken for one moved as a whole.
        shared = 0
        for b in shape.unique_bone_names:
            blend_name = self.blender_name(b)
            if blend_name in arma.data.bones:
                shared += 1
                shape_bone_xf = (
                    obj.matrix_local @ BD.apply_scale_xf(BD.bind_position(shape, b), self.scale) )
                arma_xf = BD.get_bone_xform(arma, blend_name, shape.file.game, False, False)
                if not MatNearEqual(shape_bone_xf, arma_xf, epsilon=0.02):
                    is_ok = False
                    log.debug(f"check_armature mismatch: bone '{blend_name}' "
                              f"shape_xf translation={shape_bone_xf.translation[:]} "
                              f"arma_xf translation={arma_xf.translation[:]}")
                this_offset = arma_xf @ shape_bone_xf.inverted()
                if offset_xf is None:
                    offset_xf = this_offset
                elif not MatNearEqual(this_offset, offset_xf, epsilon=0.05):
                    offset_consistent = False
                    break

        if is_ok:
            offset_xf = None
        elif shared < 3:
            # One or two bones agreeing on an offset is no evidence the shape was moved as a
            # whole (the draugr hood and helm share only the head).
            offset_consistent = False
        return is_ok, offset_xf, offset_consistent


    def find_compatible_arma(self, obj, armatures:list):
        """
        Look through the list of armatures and find one that can be used by the shape: One
        that has a global-to-skin transform that is close to that of this shape.

        If do_estimate_offset is clear, return self.armature. If we aren't estimating the
        global-to-skin transform any armature will do.

        if import_pose is set, we return self.armature. That's either the one selected
        before import, or reflects bone NiNodes in the nif, so it's the one to use either
        way.

        Otherwise, for an armature to be compatible with a shape's skin, the bind
        positions of the bones in the skin have to be the same as the edit positions of
        the bones in the armature. 

        If there's not a match, it may be that the bind positions were all offset by the
        same amount--just a transpose. If so, we could add this transpose to the skin
        transform and then we can use the same armature.

        If there's no armature, the shape might be compatible with the reference skeleton.
        if so, we return no armature but do return a transform for the reference skeleton
        (if needed).

        Returns (armature, transform-matrix), or None.
        """
        shape = self.nodes_loaded[obj.name]

        if self.settings.import_pose:
            return self.armature, None
        else:
            # Pre-existing armatures (user-selected before import) are always
            # compatible — the user chose them deliberately.
            for arma in armatures:
                if arma in self.preexisting_armatures:
                    return arma, None
                is_ok, offset, offset_consistent = self.check_armature(obj, shape, arma)
                if is_ok:
                    return arma, None
                if offset_consistent and offset is not None:
                    # The shape's binds are this armature's rest moved as a whole (the
                    # animatron's outfit: the body's, 119 units down): share the armature
                    # and move the shape by the offset, so its animation reaches the shape.
                    return arma, offset
        return None, None

    def add_bone_to_arma(self, arma, bone_name:str, nifname:str, relative_to=None):
        """Add bone to armature. Bone may come from nif or reference skeleton.
        Bind position is set to vanilla bind position if we're extending the skeleton.
        Otherwise set to the position in the nif. Pose position is not set--do that with
        set_bone_poses afterwards. Blender gets crashy if this isn't done in a separate
        step.

        *   bone_name = name to use for the bone in blender 
        *   nifname = name the bone has in the nif returns new bone
        *   relative_to = (edit bone, its nif name) of a CHILD already in the armature. If
            given, the new bone is placed so that child keeps the offset the nif gives it,
            rather than at its own position in the nif. Those differ whenever the child
            rests at the skin's bind position.
        """
        armdata = arma.data

        if bone_name in armdata.edit_bones:
            return None
    
        # Use the transform from the reference skeleton if we're extending bones;
        # otherwise use the one in the file. A skeleton nif (no shapes) always uses its own:
        # its nodes are its rest pose, where a mesh nif's can sit at a bind offset.
        # Create bones still fills in the bones it lacks from the reference.
        skeleton_bone = not self.nif.shapes and nifname in self.nif.nodes
        if (self.settings.create_bones and self.reference_skel and not skeleton_bone
                and nifname in self.reference_skel.nodes):
            bone_xform = BD.transform_to_matrix(self.reference_skel.nodes[nifname].global_transform)
            bone = BD.create_bone(armdata, bone_name, bone_xform, 
                               self.nif.game, self.scale, 0)
        else:
            bone_xform = None
            # The relative transform is built from the child's bone matrix, which is
            # already in Blender space and scaled, so it needs no further scaling.
            scale_factor = 1.0
            # A top-level node anchors the skeleton to the file's origin, so it keeps its
            # own position. Deriving it from a child that rests at the bind position drags
            # it away from the origin -- and the child's rotation amplifies the offset, so
            # the power armor's Root ended up 19 units out.
            thisnode = self.nif.nodes.get(nifname)
            at_top = (thisnode is None or thisnode.parent is None
                      or thisnode.parent.name == self.nif.rootName)
            if relative_to and not at_top:
                child_bone, child_nifname = relative_to
                child_node = self.nif.nodes.get(child_nifname)
                if child_node is not None and child_bone is not None:
                    R = BD.game_rotations[BD.game_axes[self.nif.game]][0]
                    child_local = BD.apply_scale_xf(
                        BD.transform_to_matrix(child_node.transform),
                        self.scale * self.node_scale)
                    # child_rest = parent_rest @ child_local, so run that backwards.
                    bone_xform = (child_bone.matrix @ R.inverted()) @ child_local.inverted()
            if bone_xform is None:
                # Straight from the file, so it carries the file's units. Convert only its
                # position: a unit conversion moves the bone, it mustn't stretch it (a
                # Starfield skeleton's added tail bones came out 70x long).
                bone_xform = BD.apply_scale_transl(
                    BD.transform_to_matrix(self.nif.get_node_xform_to_global(nifname)),
                    self.node_scale)
                scale_factor = self.scale
            # We have the world position of the bone, so we don't need the armature's
            # skin transform. (We might need the armature object's Blender transform.
            # But that's always the identity.)
            bone = BD.create_bone(armdata, bone_name, bone_xform,
                               self.nif.game, scale_factor, 0)
            self.nif_rest_bones.add(bone_name)

        return bone
    

    def set_bone_poses(self, arma, nif:P.NifFile, bonelist:list):
        """
        Set the pose transform of all the given bones. Pose transform is the transform on
        the P.NiNode in the nif being imported.
        *   bonelist = [(nif-name, blender-name), ...]
        """
        # Sort so parents are processed before children. Blender's pose_bone.matrix
        # setter computes matrix_basis relative to the current parent pose, so parents
        # must be posed first.
        def bone_depth(item):
            blname = item[1]
            depth = 0
            b = arma.data.bones.get(blname)
            while b and b.parent:
                depth += 1
                b = b.parent
            return depth
        bonelist = sorted(bonelist, key=bone_depth)
        sf_skin_bones = {b for s in nif.shapes for b in getattr(s, 'bone_names', []) or []} \
            if nif.game == 'SF' else set()

        for bn, blname in bonelist:
            if bn in nif.nodes and blname in arma.pose.bones:
                nif_bone = nif.nodes[bn]
                if isinstance(nif_bone, P.NiNode) and nif_bone.name != nif.rootName:
                    if blname in self.nif_rest_bones:
                        # Rest position matches the NIF, but edit bones can't store scale.
                        # Apply non-unit scale to the pose.
                        nif_scale = nif_bone.transform.scale
                        if abs(nif_scale - 1.0) > 0.0001:
                            arma.pose.bones[blname].scale = Vector((nif_scale,)*3)
                        # Fall through and pose it anyway. A bone whose rest matches the
                        # nif still doesn't END UP at the nif position if an ancestor is
                        # posed away from ITS rest -- which is the case for anything
                        # hanging off a skinned bone, since those rest at the bind
                        # position. The power armor's collarbones sat 7 units out and
                        # carried the whole arm with them.

                    if self.nif.game == 'SF' and bn in sf_skin_bones:
                        # A Starfield nif poses nothing: a skin bone's NiNode (cloth bones
                        # have them) sits flattened under the root holding its transform
                        # relative to a parent that isn't there, in metres. The bind is
                        # where the bone is.
                        arma.pose.bones[blname].matrix_basis = Matrix()
                        continue

                    if self.is_skinned_tree and not self.settings.import_pose:
                        # Tree bone: rest is the skin bind position. Keep pose == rest
                        # so the tree imports undeformed, even when the bone NiNode is
                        # out of sync with the bind (treepineforest02's TrunkBone is
                        # authored at the origin but binds ~601 units away).
                        arma.pose.bones[blname].matrix_basis = Matrix()
                        continue

                    bone_xf = BD.transform_to_matrix(nif_bone.global_transform)

                    if self.is_facegen:
                        try:
                            # Facegen bone rotations are missing--get them from the skeleton
                            skel_bone = self.reference_skel.nodes['HEAD' if bn=='Head' else bn]
                            skb_xf = BD.transform_to_matrix(skel_bone.global_transform)
                            skbloc, skbrot, skbscale = skb_xf.decompose()
                            bloc, brot, bscale = bone_xf.decompose()
                            bone_xf = BD.MatrixLocRotScale(bloc, skbrot, bscale)
                        except Exception:
                            log.exception(f"Error handling facegen bone rotations {bn}")

                    pose_bone = arma.pose.bones[blname]
                    # bone_xf came out of the nif, so it needs the same unit conversion
                    # the rest position got when it was built -- position only, or every
                    # posed bone is drawn 70x too big.
                    pbmx = BD.get_pose_blender_xf(
                        BD.apply_scale_transl(bone_xf, self.node_scale),
                        self.nif.game, self.scale)
                    pose_bone.matrix = pbmx
                    bpy.context.view_layer.update()


    def _global_to_skin_candidates(self, shape):
        """Each bone's answer to "where is the skin, in the nif's global space?"

        A bone answers with (its node's global transform @ its skin-to-bone) inverted.
        Every bone should give the same answer, because the skin is in one place.
        """
        out = []
        for b in getattr(shape, 'bone_names', []):
            node = self.nif.nodes.get(b)
            if node is None:
                continue
            out.append((BD.transform_to_matrix(node.global_transform)
                        @ BD.transform_to_matrix(shape.get_shape_skin_to_bone(b))).inverted())
        return out

    def bone_disagreement(self, shape):
        """How far apart the bones' answers are. Zero when the shape is at its bind position."""
        cands = self._global_to_skin_candidates(shape)
        if len(cands) < 2:
            return 0.0
        first = cands[0].translation
        return max((c.translation - first).length for c in cands[1:])

    def skin_space_is_nif_space(self):
        """True if this nif's skin space is the only space it has, so nothing relates them.

        FO4 stores no global-to-skin transform. PyNifly derives one by asking every bone
        where the skin is and taking the median (calcShapeGlobalToSkin, whose own comment
        notes it "assumes the bone nodes are in vanilla position"). For a shape fitted to an
        external skeleton that is exactly right, and it is the only thing tying the mesh to
        that skeleton's space -- a bathrobe or a facegen head needs it and must keep it.

        A nif that carries its own skeleton AND holds it in a pose has no such external
        space, and its bones no longer agree: PowerArmorFurniture's 63 bones differ by 126
        units and 92 degrees. The median of that is a transform belonging to no bone --
        here a 12 degree yaw, which came out as the whole mesh sitting crooked and the boot
        soles tilting off the floor they are flat on in the file. For those, skin space is
        simply where the nif keeps its geometry, and there is nothing to convert it to.

        Decided per nif, not per shape: bathrobe's body and robe disagree by different
        amounts, and answering this separately for each put them in different frames.
        """
        cached = self._skin_space_cache.get(id(self.nif))
        if cached is not None:
            return cached

        shapes = list(getattr(self.nif, 'shapes', []))
        skinned = set()
        for sh in shapes:
            skinned.update(getattr(sh, 'bone_names', []))
        owns_skeleton = any(n.name in skinned and n.parent is not None
                            and n.parent.name in skinned
                            for n in self.nif.nodes.values())
        result = bool(owns_skeleton and shapes
                      and max(self.bone_disagreement(sh) for sh in shapes)
                      > POSED_SKELETON_THRESHOLD)
        self._skin_space_cache[id(self.nif)] = result
        return result

    def shape_is_posed(self, shape):
        """True if the shape's bone nodes sit away from where the shape binds them.

        Both are legitimate: the node transform says where the bone is, the skin-to-bone
        transform says where it was when the mesh was weighted. Armor authored against a
        skeleton keeps the two together. A nif holding its own pose -- furniture, a
        creature caught mid-animation -- separates them, and then only one of the two can
        be the armature's rest position.
        """
        bones = list(getattr(shape, 'bone_names', []))
        if not bones:
            return False
        skin_to_global = BD.transform_to_matrix(shape.global_to_skin).inverted()
        for b in bones:
            node = self.nif.nodes.get(b)
            if node is None:
                continue
            node_loc = BD.transform_to_matrix(node.global_transform).translation
            bind_loc = (skin_to_global @ BD.bind_position(shape, b)).translation
            if (node_loc - bind_loc).length > POSED_BONE_THRESHOLD:
                return True
        return False


    def record_export_settings(self, arma):
        """Record on the armature the export settings this mesh needs to export identically.

        The export defaults suit a nif that leans on an external skeleton: bones written
        flat, at the bind position, and only the ones a shape is skinned to. A nif that
        carries its own skeleton breaks all three assumptions, and exported with the
        defaults it comes back flattened, in the bind pose, missing every node nothing is
        weighted to. Recording what the file needs means re-exporting it reproduces it.

        These are sticky settings like rename_bones, so they show up in the export dialog
        and on the armature's panel, and the user can turn any of them off.
        """
        bone_nodes = {}
        for b in arma.data.bones:
            node = self.nif.nodes.get(self.nif_name(b.name))
            if node is not None:
                bone_nodes[b.name] = node
        if not bone_nodes:
            return

        shapes = list(getattr(self.nif, 'shapes', []))
        skinned = set()
        for s in shapes:
            skinned.update(getattr(s, 'bone_names', []))

        needed = {}

        # The nif carries its own skeleton when its skin bones nest inside one another
        # instead of lying flat under the root. A file leaning on an external skeleton can
        # still hold a stray nested node -- BaseFemaleHead_faceBones has exactly one,
        # skin_bone_C_MasterEyebrow under HEAD -- and one node is not a skeleton, so
        # asking about the skin's own bones is what separates the two.
        owns_skeleton = any(n.name in skinned and n.parent is not None
                            and n.parent.name in skinned
                            for n in bone_nodes.values())
        if owns_skeleton:
            # Exported flat the hierarchy would be lost, and the animation keys are written
            # parent-relative whatever the setting says.
            needed['preserve_hierarchy'] = True

            # A whole skeleton isn't a face rig, however many face bones it carries: the
            # FO4 animatron's has 63 skin_bone_ among 209, and taken for a facebones
            # armature its unskinned bones and their animation were never written.
            if not arma.is_property_set('pyn_facebones'):
                arma.pyn_facebones = False

            # Bones the nif placed itself that no shape is skinned to: attachment points,
            # animation markers, the head of a chain nothing is weighted to. Bones added
            # from a reference skeleton don't count -- they belong to the skeleton, not to
            # this file.
            if any(nm in self.nif_rest_bones and n.name not in skinned
                   for nm, n in bone_nodes.items()):
                needed['export_all_bones'] = True

        if any(self.shape_is_posed(s) for s in shapes):
            needed['export_pose'] = True

        for field, value in needed.items():
            setattr(arma.pyn_export_skel, field, value)


    def set_all_bone_poses(self, arma, nif:P.NifFile):
        """Set all bone pose transforms based on the nif. No reason not to do it once at
        the end.
        """
        bonelist = [(self.nif_name(b.name), b.name) for b in arma.data.bones]
        self.set_bone_poses(arma, nif, bonelist)


    def connect_armature(self, arma):
        """ Connect up the bones in an armature to make a full skeleton.
            Use parent/child relationships in the nif if present, from the skel otherwise.
            Uses flags
                CREATE_BONES - add bones from skeleton as needed
                RENAME_BONES - rename bones to conform with blender conventions
                RENAME_BONES_NIFTOOLS - rename bones to conform with blender conventions
            Returns list of bone nodes with collisions found along the way
            """
        BD.ObjectSelect([arma])
        
        bpy.ops.object.mode_set(mode='OBJECT')
        bpy.ops.object.mode_set(mode='EDIT')

        arm_data = arma.data
        arm_data.edit_bones.update()
        bones_to_parent = [b.name for b in arm_data.edit_bones]
        new_bones = []
        collisions = set()

        i = 0
        while i < len(bones_to_parent): # list will grow while iterating
            bonename = bones_to_parent[i]
            arma_bone = arm_data.edit_bones[bonename]

            if arma_bone.parent is None:
                parentname = None
                parentnifname = None

                # look for a parent in the nif
                nifname = self.nif_name(bonename)
                if nifname in self.nif.nodes:
                    thisnode = self.nif.nodes[nifname]
                    if thisnode.collision_object:
                        collisions.add(thisnode)

                    niparent = thisnode.parent
                    if niparent and niparent.name != self.nif.rootName:
                        try:
                            parentnifname = niparent.nif_name
                        except AttributeError:
                            parentnifname = niparent.name
                        parentname = self.blender_name(niparent.name)

                if (parentname is None and self.settings.create_bones
                        and not BD.is_facebone(bonename)):
                    if self.reference_skel and \
                        nifname in self.reference_skel.nodes and \
                            nifname != self.reference_skel.rootName:
                        p = self.reference_skel.nodes[nifname].parent
                        if p and p.name != self.reference_skel.rootName:
                            parentname = self.blender_name(p.name)
                            parentnifname = p.name

                # if we got a parent from the nif or reference skeleton, hook it up
                # (creating the parent bone if needed)
                if parentname:
                    if parentname not in arm_data.edit_bones:
                        new_parent = self.add_bone_to_arma(
                            arma, parentname, parentnifname,
                            # Place it so the child keeps the offset the nif gives it.
                            # The child may rest at the skin's bind position, which is not
                            # where its NiNode sits, and putting the parent at its own
                            # NiNode position then tears the two apart -- the power armor's
                            # COM and Pelvis are the same point in the nif and ended up
                            # 9.8 units apart. Falls back to the absolute position when
                            # there's nothing to measure from.
                            relative_to=(arma_bone, nifname))
                        bones_to_parent.append(parentname)
                        arm_data.edit_bones[bonename].parent = new_parent
                        new_bones.append((parentnifname, parentname))
                    else:
                        arm_data.edit_bones[bonename].parent = arm_data.edit_bones[parentname]

                # Fallback: look up parent from the game's bone dictionary
                # (covers skin bones and other bones not in the NIF node tree).
                # Only parent to existing bones — don't create new ones.
                if arma_bone.parent is None and nifname in self.nif.dict.byNif:
                    sb = self.nif.dict.byNif[nifname]
                    if sb.parent:
                        dict_parent = self.blender_name(sb.parent.nif)
                        if dict_parent in arm_data.edit_bones:
                            arm_data.edit_bones[bonename].parent = arm_data.edit_bones[dict_parent]

            i += 1

        bpy.ops.object.mode_set(mode='OBJECT')
        arma.update_from_editmode()
        self.set_all_bone_poses(arma, self.nif)
        bpy.ops.object.mode_set(mode='OBJECT')

        if self.settings.import_collisions:
            for bonenode in collisions:
                collision.CollisionHandler.import_collision_obj(
                    self, bonenode.collision_object, arma, bonenode)
            return collisions
    

    def fit_bone_lengths(self):
        """With pretty bone rotations, stretch the bones of every armature this import built or
        added to so each touches the child on its axis (BD.fit_bone_lengths). Bones an
        armature already had are left alone."""
        if not self.settings.rotate_bones_pretty:
            return
        armas = set(self.target_armatures)
        if self.armature:
            armas.add(self.armature)
        existing = set(self.existing_bone_case.values())
        for arma in armas:
            if arma is None or arma.name not in bpy.data.objects:
                continue
            BD.ObjectSelect([arma], active=True)
            bpy.ops.object.mode_set(mode='EDIT')
            try:
                BD.fit_bone_lengths(arma.data.edit_bones, True, self.scale,
                                    skip=existing if arma in self.preexisting_armatures else ())
            finally:
                bpy.ops.object.mode_set(mode='OBJECT')


    def group_bones(self, armature):
        """For convenience, create armature bone groups."""
        try:
            for b in armature.data.bones:
                bg_name = b.name.split()[0]
                if bg_name not in ARMATURE_BONE_GROUPS:
                    if b.name.endswith("_skin"):
                        bg_name = "Skin"
                    elif '_CBP_' in b.name:
                        bg_name = 'CBP'
                    else:
                        bg_name = None
                if bg_name:
                    if bg_name not in armature.data.collections:
                        c = armature.data.collections.new(name=bg_name)
                    else:
                        c = armature.data.collections[bg_name].assign(b)
        except (RuntimeError, AttributeError, IndexError):
            log.info("Cannot create convenience bone groups")


    def roll_bones(self, arma):
        BD.ObjectSelect([arma])
        bpy.ops.object.mode_set(mode='EDIT')
        for b in arma.data.edit_bones:
            b.roll += -90 * pi / 180
        bpy.ops.object.mode_set(mode='OBJECT')
        arma.update_from_editmode()

    
    def add_bones_to_arma(self, arma, nif, bone_names):
        """Add all the bones in the list to the armature.
        * bone_names = nif bone names to import
        """
        BD.ObjectSelect([arma], active=True)
        bpy.ops.object.mode_set(mode='OBJECT')
        bpy.ops.object.mode_set(mode='EDIT')
        new_bones = []
        for bone_nif_name in bone_names:
            if bone_nif_name != nif.rootName:
                name = self.blender_name(bone_nif_name)
                self.add_bone_to_arma(arma, name, bone_nif_name)
                new_bones.append((bone_nif_name, name))
        self.set_bone_poses(arma, nif, new_bones)
        bpy.ops.object.mode_set(mode='OBJECT')
        arma.update_from_editmode()


    def make_armature(self, the_coll: bpy.types.Collection, name_prefix=""):
        """Make a Blender armature from the given info. 
            
            Inputs:
            *   the_coll = Collection to put the armature in. 
            *   bone_names = bones to include in the armature.
            *   self.armature = existing armature to add the new bones to. May be None.
            
            Returns: 
            * new armature, set as active object
            """
        arm_data = bpy.data.armatures.new(BD.arma_name(name_prefix + self.nif.rootName))
        arma = bpy.data.objects.new(BD.arma_name(name_prefix + self.nif.rootName), arm_data)
        arma.parent = self.root_object
        BD.link_to_collection(the_coll, arma)

        if self.nif.dict.use_niftools:
            with suppress(AttributeError):
                # Support NifTools axis settings
                arm_data.niftools.axis_forward = "Z"
                arm_data.niftools.axis_up = "-X"

        # An armature made for a _facebones nif is that nif's facebones armature, whatever its
        # bones are called -- a crowd head's companion has no faceBone_* bones at all. Only an
        # armature made here: one the user selected keeps whatever it was.
        nif_stem = os.path.splitext(os.path.basename(self.nif.filepath or ''))[0]
        if nif_stem.lower().endswith('_facebones'):
            arma.pyn_facebones = True

        arma[PYN_BLENDER_XF_PROP] = MatNearEqual(self.import_xf, BD.blender_import_xf)
        arma[PYN_RENAME_BONES_PROP] = self.settings.rename_bones
        arma[PYN_ROTATE_BONES_PRETTY_PROP] = self.settings.rotate_bones_pretty
        arma[PYN_RENAME_BONES_NIFTOOLS_PROP] = self.settings.rename_bones_niftools

        # Those are the legacy form. Several code paths read them straight off the object,
        # but they only reach the export dialog and the armature's panel through a one-time
        # migration that nothing triggers until an export runs -- so until then the panel
        # draws the property's default, and rename_bones reads "on" after an import that
        # turned it off. Record the same decisions on the typed group, which is what the UI
        # actually shows.
        arma.pyn_export_skel.rename_bones = self.settings.rename_bones
        arma.pyn_export_skel.rename_bones_niftools = self.settings.rename_bones_niftools
        arma.pyn_export_skel.rotate_bones_pretty = self.settings.rotate_bones_pretty

        return arma


    def is_compatible_skeleton(self, skin_xf:Matrix, shape:P.NiShape, skel:P.NifFile) -> bool:
        """Determine whether the given skeleton file is compatible with the shape. 

        It's compatible if the shape's bones' bind positions are the same as the
        skeleton's bones. 
        """
        if not skel: return False

        # FO4 skin-to-bone is freaking all over the place, so give them a more generous
        # allowance.
        variance = 0.03 if "SKYRIM" in self.nif.game else 0.1

        # Starfield keys bind transforms by index (no NiNode boneRefs), so the name-based
        # skin-to-bone lookup returns None; fall back to the index-based accessor.
        bone_index = {bn: i for i, bn in enumerate(shape.bone_names)}

        for b in shape.bone_names:
            if b in skel.nodes:
                s2b = shape.get_shape_skin_to_bone(b)
                if s2b is None and b in bone_index:
                    s2b = shape.get_shape_skin_to_bone_by_index(bone_index[b])
                if s2b is None:
                    continue
                m1 = skin_xf @ BD.transform_to_matrix(s2b).inverted()
                m2 = BD.transform_to_matrix(skel.nodes[b].global_transform)
                # We give a fairly generous allowance for how close is close enough. 0.03
                # allows the FO4 meshes to be parented to their skeletons.
                if not MatNearEqual(m1, m2, epsilon=variance):
                    return False
        return True


    def set_parent_arma(self, arma, obj, nif_shape:P.NiShape, s2a_xf:Matrix):
        """Set the given armature as controller for the given object. Ensures all the
        bones referenced by the shape are in the armature.
        
        * arma - armature to use. May be None, in which case it's created if necessary.
        * obj - skinned shape. Bones it uses are added to the arma at bind position, with
          the nif location as pose position
        * nif_shape - corresponding shape from the nif
        * s2a_xf - additional transform which must be applied to import this shape under
          this armature (may be None)
        
        Returns armature with bones from this shape added
        """
        if arma is None:
            arma = self.make_armature(self.collection)

        # All shapes parented to the same armature need to have the same transform applied
        # for editing. (Puts body parts in a convenient place for editing.) That transform
        # is stored on the shape.
        unscaled_skin_xf = self.calc_skin_transform(arma, obj)
        if s2a_xf is not None:
            # The correction that puts this shape's bind positions on the armature's rest
            # (check_armature): applied on top of the shape's own skin transform.
            unscaled_skin_xf = s2a_xf @ unscaled_skin_xf

        # FO4 facegen nifs can have wonky transforms. They can be ignored. ### Is this true?
        # The skin transform is relative to the nif root, so set it as the world
        # transform. A skinned shape stays parented to its nif parent node, but its
        # verts are placed entirely by the armature (whose bones carry the nif's
        # bind and pose positions). Setting this as the LOCAL transform would let a
        # non-identity parent node's offset leak in on top of the armature's
        # placement, applying that offset twice -- as in the FO4 workbenches, where
        # the bench is skinned under a node offset from the origin.
        # Setting matrix_world reads the parent's matrix_world, which Blender only brings up
        # to date on a scene update. A parent node placed just now still reads as identity,
        # and its offset would end up on the shape after all (the animatron's outfit, under
        # ClothesHider). Update first.
        bpy.context.view_layer.update()
        obj.matrix_world = ((self.root_object.matrix_world if self.root_object
                             else Matrix.Identity(4))
                            @ unscaled_skin_xf)
        skin_xf = unscaled_skin_xf.copy()

        # Create bones. If import_pose, positions are the P.NiNode positions of the
        # bone. Otherwise, they are the skin-to-bone transforms (bind position).
        # Check which bones need creating before entering edit mode — the edit mode
        # round-trip can alter bone rest transforms (lossy Bone↔EditBone conversion),
        # so we avoid it when no new bones are needed.
        existing_bones = {b.name for b in arma.data.bones}
        missing_bones = []
        for bn in nif_shape.bone_names:
            blname = self.blender_name(bn)
            if blname not in existing_bones:
                missing_bones.append(bn)

        # Starfield keys bind transforms by bone INDEX in BSSkinBoneData (no NiNode boneRefs,
        # so the name-based skin-to-bone lookup fails). Map each bone name to its index in the
        # shape's bone list for the index-based fallback below.
        bone_index = {bn: i for i, bn in enumerate(nif_shape.bone_names)}

        new_bones = []
        if missing_bones:
            BD.ObjectSelect([arma])
            bpy.ops.object.mode_set(mode = 'EDIT')

            for bn in missing_bones:
                blname = self.blender_name(bn)
                if blname not in arma.data.edit_bones:
                    if self.settings.import_pose and bn in nif_shape.file.nodes:
                        # Using nif locations of bones. (Starfield body nifs carry no NiNode
                        # for the skeleton bones — those live in skeleton.nif — so this branch
                        # is skipped for SF and we fall through to the bind position.)
                        bone_node = nif_shape.file.nodes[bn]
                        xf = BD.transform_to_matrix(bone_node.global_transform)
                    else:
                        # Have to trust the bind position in the nif.
                        # Facegen nifs always use the bind position.
                        skin_to_bone = nif_shape.get_shape_skin_to_bone(bn)
                        if skin_to_bone is None and bn in bone_index:
                            # Starfield: bind transform lives in BSSkinBoneData, keyed by
                            # index. The DLL scales its translation by havokScale so it lands
                            # in the same game-unit space as the (already-scaled) verts.
                            skin_to_bone = nif_shape.get_shape_skin_to_bone_by_index(bone_index[bn])
                        if skin_to_bone is None:
                            # No bind data at all — keep the per-vertex weights (vertex group)
                            # but skip creating this bone.
                            continue
                        bone_shape_xf = BD.transform_to_matrix(skin_to_bone).inverted()
                        xf = skin_xf @ bone_shape_xf
                    BD.create_bone(arma.data, blname, xf, self.nif.game, 1.0, 0)
                    new_bones.append((bn, blname))

            # Do the pose in a separate pass so we don't have to flip between modes.
            if not self.settings.import_pose:
                bpy.ops.object.mode_set(mode = 'OBJECT')
                self.set_bone_poses(arma, self.nif, new_bones)
            bpy.ops.object.mode_set(mode = 'OBJECT')

        if obj.visible_get():           # a Starfield LOD slot is already hidden; can't select it
            BD.ObjectSelect([obj])
        mod = obj.modifiers.new("Armature", "ARMATURE")
        mod.object = arma

        return arma
    

    def fill_facegen_placeholder_bones(self):
        """
        Give facegen bone NiNodes parked at the origin their reference skeleton position.

        RaceMenu's CharGen export (SKSE/Plugins/CharGen/*.nif) writes the bone NiNodes as
        identity placeholders; the game skins the head to the actor's skeleton and never
        reads them. Taken at face value they pull every bone to the origin: the shapes'
        skin transform (calc_global_to_skin averages the bones) and the bone poses both go
        wrong, and facegen_cleanup bakes that in, tearing any shape weighted to more than
        one bone (neck seam, hair). Creation Kit facegen has its bones at their skeleton
        positions, so put them there, in memory only. It's the same source set_bone_poses
        already uses for facegen bone rotations.
        """
        skel = self.reference_skel
        if not skel:
            return
        identity = Matrix.Identity(4)
        bones = {b for s in self.nif.shapes for b in s.bone_names}
        # Decide which bones are placeholders before moving any: once a parent moves, a
        # child placeholder under it no longer reads as identity.
        placeholders = [
            b for b in bones
            if b in self.nif.nodes and b != self.nif.rootName and b in skel.nodes
            and MatNearEqual(BD.transform_to_matrix(self.nif.nodes[b].global_transform), identity)]

        def depth(name):
            d, n = 0, self.nif.nodes[name]
            while n.parent is not None:
                d, n = d + 1, n.parent
            return d

        for b in sorted(placeholders, key=depth):  # parents first
            node = self.nif.nodes[b]
            parent_xf = (BD.transform_to_matrix(node.parent.global_transform)
                         if node.parent is not None else identity)
            target = BD.transform_to_matrix(skel.nodes[b].global_transform)
            node.properties.transform = BD.make_transformbuf(parent_xf.inverted() @ target)
            node.write_properties()
            log.debug(f"Facegen bone {b} is a placeholder at the origin; "
                      f"using its reference skeleton position")


    def facegen_cleanup(self, obj):
        """
        Correct FO4 facegen shape locations.
        
        This is a hack but it does work. 
        """
        armatures = [m for m in obj.modifiers if m.type == 'ARMATURE']
        for m in armatures:
            arma = m.object
            bpy.ops.object.modifier_apply(modifier=m.name)

            BD.ObjectSelect([arma], active=True)
            bpy.ops.object.mode_set(mode='POSE')
            bpy.ops.pose.armature_apply()
            bpy.ops.object.mode_set(mode='OBJECT')

            mnew = obj.modifiers.new("Armature", 'ARMATURE')
            mnew.object = arma
    

    def import_nif(self, priors=None):
        """
        Import a single file.

        If the vert count of a new shape matches that of a shape in the "priors" list,
        only import the mesh. It will be merged as a shape key later.
        """
        log.info(f"Importing {self.nif.game} file {self.nif.filepath}")

        if self.settings.create_collection:
            self.collection = bpy.data.collections.new(os.path.basename(self.nif.filepath))
            self.context.scene.collection.children.link(self.collection)
        
        if self.settings.import_animations:
            self.controller_mgr = controller.ControllerHandler(self)

        self.editor_markers = connectpoint.connectpoints_with_markers(self.nif)

        # Each file gets its own root object in Blender.
        self.root_object = None

        if self.nif.rootNode.blockname == "NiControllerSequence" and self.controller_mgr:
            # Top-level node of a KF animation file is a Controller Sequence. 
            # Import it and done.
            self.controller_mgr.import_controller(
                self.nif.rootNode, target_object=self.armature, target_element=self.armature,
                animation_name=self.animation_name)
            return

        self.is_facegen = ("BSFaceGenNiNodeSkinned" in self.nif.nodes)
        if self.is_facegen:
            self.settings.import_pose = False
            self.fill_facegen_placeholder_bones()

        # A skinned tree (BSTreeNode root and/or a NiSwitchNode) is authored at rest,
        # not posed: its bone NiNodes describe the standing tree. Some vanilla trees
        # (treepineforest02) leave a bone NiNode out of sync with its skin bind, which
        # would otherwise drag the pose off rest and deform the mesh. Flag the nif so
        # set_bone_poses keeps pose == rest for these bones.
        self.is_skinned_tree = (
            self.nif.rootNode.blockname == 'BSTreeNode'
            or any(n.blockname == 'NiSwitchNode' for n in self.nif.nodes.values()))

        # Import the root node
        self.import_ninode(None, self.nif.rootNode)

        imp_mesh_only = self.settings.mesh_only

        # Import shapes
        for s in self.nif.shapes:
            if BD.game_traits(self.nif.game).face_bone_dict and BD.is_facebones(s.bone_names):
                self.nif.dict = fo4FaceDict
            self.nif.dict.use_niftools = self.settings.rename_bones_niftools
            self.import_shape(s)
            imp_mesh_only = (imp_mesh_only 
                or (any(len(s.verts) == len(pc.data.vertices) for pc in priors) 
                    if priors else False))

        orphan_shapes = set([o for o in self.objects_created.blender_objects()
                             if o.parent==None and 'pynRoot' not in o])
            
        if imp_mesh_only:
            for obj in self.loaded_meshes:
                sh = self.nodes_loaded[obj.name]
                self.set_object_xf(sh, obj)
        else:
            # Make armature
            if len(self.nif.shapes) == 0:
                log.info("No shapes in nif, importing bones as skeleton")
                if not self.armature:
                    self.armature = self.make_armature(self.collection)
                self.add_bones_to_arma(self.armature, self.nif, self.nif.nodes.keys())
                self.target_armatures.add(self.armature)
                self.connect_armature(self.armature)
                self.group_bones(self.armature)
            else:
                # List of armatures available for shapes
                if self.armature:
                    self.target_armatures.add(self.armature) 

                if self.settings.apply_skinning:
                    for obj in self.loaded_meshes:
                        sh = self.nodes_loaded[obj.name]
                        self.ref_compat = self.is_compatible_skeleton(obj.matrix_local, sh, self.reference_skel)
                        self.set_object_xf(sh, obj)
                        if sh.has_skin_instance:
                            target_arma, target_xf = self.find_compatible_arma(obj, self.target_armatures)
                            self.armature = target_arma
                            new_arma = self.set_parent_arma(target_arma, obj, sh, target_xf) #target_xf)
                            if self.is_facegen: self.facegen_cleanup(obj)
                            if not target_arma:
                                self.target_armatures.add(new_arma)
                                self.armature = new_arma
                            orphan_shapes.discard(obj)

                for arma in self.target_armatures:
                    if arma in self.preexisting_armatures:
                        # Pre-existing armature (e.g. from HKX skeleton import) — connect
                        # new bones (e.g. skin bones from body NIF) to existing parents,
                        # but don't create additional ancestor bones that weren't in the
                        # HKX skeleton.
                        saved_create_bones = self.settings.create_bones
                        self.settings.create_bones = False
                        self.connect_armature(arma)
                        self.settings.create_bones = saved_create_bones
                        self.group_bones(arma)
                    else:
                        # No bulk add of the nif's NiNodes here. create_bones means "fill
                        # in missing vanilla bones from the reference skeleton", which
                        # connect_armature does; adding every NiNode in the file is a
                        # different thing, and it lands every node in every armature.
                        self.connect_armature(arma)
                        self.group_bones(arma)
                        if self.controller_mgr:
                            self.controller_mgr.import_bone_animations(self.armature)
    
            self.fit_bone_lengths()

            # Gather up any NiNodes that weren't captured any other way
            self.import_loose_ninodes(self.nif)

            # Import nif-level elements
            self.connect_points.import_points(
                nif=self.nif, 
                root_object=self.root_object, 
                armature=self.armature, 
                objects_created=self.objects_created, 
                scale=self.scale, 
                next_loc=self.next_loc(), 
                editor_markers=self.editor_markers,
                smart_markers=self.settings.smart_editor_markers,)
        
            # Import top-level animations
            if self.controller_mgr and self.nif.rootNode.controller:
                self.controller_mgr.import_controller(
                    self.nif.rootNode.controller, self.root_object, self.root_object)

        if not imp_mesh_only:
            cp = self.connect_points.child_in_nif(self.nif)
            if cp:
                self.root_object.parent = cp.blender_obj

                # Parent collision objects under the child connect point.
                # The collision already has the NIF node's world transform
                # as its matrix_world (set via body_xf = node_xf).
                for o in getattr(self, '_collision_objects', []):
                    if o.parent is None:
                        o.parent = cp.blender_obj

        # Anything not yet parented gets put under the root.
        for o in orphan_shapes:
            o.parent = self.root_object

        # FO4 hinges join bodies by index, so they go in once every body is in.
        if self.settings.import_collisions:
            collision.CollisionHandler.import_constraints(self)


    def import_tris(self):
        """Import any tri/osd files associated with the nif."""
        imported_meshes = [x for x in self.objects_created.blender_objects() if x.type == 'MESH']
        tpf = find_trip(self.nif)
        if tpf:
            # find_trip returns the file path; import_trip needs a loaded TripFile.
            import_trip(open_tri(tpf), imported_meshes)
        elif len(imported_meshes) == 1:
            # No tri files if there's a trip file;
            # must be only a single mesh to have a tri file.
            trifiles = find_tris(self.nif)
            for tf in trifiles:
                tf = open_tri(tf)
                if tf and isinstance(tf, TriFile):
                    import_tri(tf, imported_meshes[0])

        # Also import OSD if present (debug mode only)
        if 'PYNIFLY_DEV_ROOT' in os.environ:
            osd_path = Path(self.nif.filepath).with_suffix('.osd')
            if osd_path.exists():
                from ..osd.osdfile import OSDFile
                from ..osd.import_osd import import_osd
                osd = OSDFile.from_file(osd_path)
                if osd.is_valid:
                    import_osd(osd, imported_meshes)
                    log.info(f"Imported OSD file: {osd_path.name}")


    def merge_shapes(self, filename, obj_list, new_filename, new_obj_list):
        """
        Merge new_obj_list into obj_list as shape keys. 
        If filenames follow io_scene_nifly's naming conventions, create a shape key for the
        base shape and rename the shape keys appropriately.
        """
        # Can name shape keys to our convention if they end with underscore-something and
        # everything before the underscore is the same
        fn_parts = filename.split('_')
        new_fn_parts = new_filename.split('_')
        rename_keys = len(fn_parts) > 1 and len(new_fn_parts) > 1 and fn_parts[0:-1] == new_fn_parts[0:-1]
        obj_shape_name = '_' + fn_parts[-1]

        for newobj in new_obj_list:
            if newobj.type == 'MESH':
                matching_objs = [obj for obj in obj_list 
                    if BD.nonunique_name(obj.name) == BD.nonunique_name(newobj.name)]
                if len(matching_objs) > 0:
                    obj = matching_objs[0]
                    if len(obj.data.vertices) == len(newobj.data.vertices):
                        BD.ObjectSelect([obj, newobj])

                        if rename_keys:
                            if (not obj.data.shape_keys) or (not obj.data.shape_keys.key_blocks) \
                                    or (obj_shape_name not in [s.name for s in obj.data.shape_keys.key_blocks]):
                                if not obj.data.shape_keys:
                                    obj.shape_key_add(name='Basis')
                                obj.shape_key_add(name=obj_shape_name)

                        bpy.ops.object.join_shapes()
                        self.objects_created.remove(newobj)
                        bpy.data.objects.remove(newobj)

                        obj.data.shape_keys.key_blocks[-1].name = '_' + new_fn_parts[-1]


    def execute(self):
        """Perform the import operation as previously defined"""
        P.NifFile.clear_log()

        prior_vertcounts = dict()
        prior_fn = ''
        prior_shapes = None
        if self.settings.import_shapekeys:
            prior_shapes = set()
            for obj in bpy.context.scene.objects:
                if obj.select_get() and obj.type == 'MESH':
                    prior_vertcounts[obj.name] = len(obj.data.vertices)

        log.info(str(self))

        if self.settings.rotate_bones_pretty:
            BD.game_rotations = BD.game_rotations_pretty
        else:
            BD.game_rotations = BD.game_rotations_none

        for this_file in self.filename_list:
            fn, fext = os.path.splitext(os.path.basename(this_file))

            if fext.lower() == ".nif":
                self.nif = P.NifFile(this_file)
            elif fext in [".hkx", ".xml"]:
                self.nif = P.hkxSkeletonFile(this_file)
            else:
                ValueError("Import file of unknown type.")
            if not self.reference_given:
                if isinstance(self.nif, P.hkxSkeletonFile):
                    self.reference_skel = self.reference_skel or self.nif.reference_skel
                else:
                    self.reference_skel = P.best_reference_skeleton(self.nif)
            if self.reference_skel and isinstance(self.nif, P.NifFile) \
                    and not isinstance(self.nif, P.hkxSkeletonFile):
                # The nif's own lookups fall back on its reference: make it the same one.
                self.nif._ref_skel = self.reference_skel

            # Bone REST comes from the reference skeleton but bone POSE comes from this
            # file, so the two have to be in the same units. Starfield's skeleton nifs are
            # the one vanilla case where they aren't -- they hold Havok metres where the
            # reference (and every .mesh and skin bind) is in game units. Measured once
            # here; 1.0 for everything that needs no conversion, including a posed rig.
            self.node_scale = P.node_unit_scale(self.nif, self.reference_skel)
            if self.node_scale != 1.0:
                log.info(f"Node transforms are in other units than the reference "
                         f"skeleton; scaling them by {self.node_scale:.5f}")
            # Push texture/material search paths from Blender prefs onto every shader
            # *before* anything touches shape.shader.properties (which triggers the
            # one-shot BGSM lookup). Otherwise the lookup runs with no alt paths and
            # the failure gets cached.
            if hasattr(self.nif, 'shapes'):
                alt_paths = BD.alt_texture_paths(
                    self.nif.game)
                for shp in self.nif.shapes:
                    if shp.shader is not None:
                        shp.shader.alternate_paths = alt_paths

            # Determine whether the new shapes should be merged into existing shapes
            this_vertcounts = None
            if self.settings.import_shapekeys:
                this_vertcounts = dict()
                for nifobj in self.nif.shapes:
                    this_vertcounts[nifobj.name] = len(nifobj.verts)

                for name, vc in this_vertcounts.items():
                    if name in prior_vertcounts:
                        if vc == prior_vertcounts[name]:
                            prior_shapes.add(bpy.context.scene.objects[name]) 

            have_priors = (prior_shapes is not None and len(prior_shapes) > 0)
            self.loaded_meshes = []
            self._pending_bonetrans = []
            self.import_nif(prior_shapes)
            self.place_bone_translations()
            if self.settings.import_tris:
                self.import_tris()

            if have_priors:
                self.merge_shapes(prior_fn, prior_shapes, fn, self.loaded_meshes)
            elif prior_shapes is not None:
                prior_fn = fn
                for m in self.loaded_meshes:
                    prior_shapes.add(m)
                prior_vertcounts = this_vertcounts

        # Connect up all the children loaded in this batch with all the parents loaded in this batch
        self.connect_points.connect_all()

        # Re-apply bone poses at the very end. Earlier calls to set_bone_poses
        # get wiped whenever subsequent import steps enter edit mode.

        for arma in self.target_armatures:
            self.set_all_bone_poses(arma, self.nif)
            self.record_export_settings(arma)

        # Enable influence on standard bone collision constraints so the collision
        # drives the bone. Only bhkCollisionObject drives the bone; blend, SP, and
        # other collision types stay at influence=0.
        # Skip this when bones are pretty-rotated: the collision sits at the bone's
        # real (un-pretty) position, so driving the bone to it would pull the
        # cosmetically-rotated bone off its rest pose and deform the skinned mesh.
        if not self.settings.rotate_bones_pretty:
            for arma in self.target_armatures:
                for pb in arma.pose.bones:
                    for c in pb.constraints:
                        if (c.name == 'bhkCollisionConstraint'
                                and c.target
                                and c.target.get('pynCollisionBlockname') == 'bhkCollisionObject'):
                            c.influence = 1.0

        # FO4 cut-disk visualization runs last so the armature is bound to the
        # mesh by the time we look it up. The cut data is stored on the mesh
        # regardless; this only controls the disks.
        if getattr(self.settings, 'import_cutpoints', True):
            for the_shape, the_object in self._pending_cut_disks:
                self.create_cut_offset_disks(the_shape, the_object)
        self._pending_cut_disks = []

        self.report_dropped_tris()
        self.report_skipped_paths()


    def report_skipped_paths(self):
        """Report, once for the whole import, the path animations that weren't imported.

        A NiPathInterpolator moves its target along a spline. Blender could carry it (a
        curve plus a Follow Path constraint) but PyNifly doesn't yet, so these objects
        don't move and an export drops the animation.
        """
        if not self._skipped_paths:
            return
        names = sorted(self._skipped_paths)
        shown = ", ".join(names[:5]) + (f", +{len(names) - 5} more" if len(names) > 5 else "")
        log.warning(
            f"Path animation (NiPathInterpolator) is not supported: skipped on "
            f"{len(names)} object(s) [{shown}]. They won't move along their paths, and "
            "export will not write the path animation.")
        self._skipped_paths = set()


    def report_dropped_tris(self):
        """Report, once for the whole import, the triangles Blender couldn't hold.

        See filter_duplicate_tris. These triangles are gone for good -- an export
        of this scene will not contain them -- so the user needs to know, but
        per-shape messages would bury the import log on assets like
        VltGearDoor01 where thirty-odd shapes each carry duplicates.
        """
        if not self._dropped_tris:
            return
        dup = sum(d for _, d in self._dropped_tris)
        shapes = ", ".join(n for n, _ in self._dropped_tris[:5])
        if len(self._dropped_tris) > 5:
            shapes += f", +{len(self._dropped_tris) - 5} more"
        log.warning(
            f"Dropped {dup} duplicate triangle(s) across "
            f"{len(self._dropped_tris)} shape(s) [{shapes}]: a Blender mesh holds "
            "only one face per set of vertices. These will not be written back "
            "out on export.")
        self._dropped_tris = []


    @classmethod
    def do_import(cls, filename, settings=None, collection=None, reference_skel=None,
                  context=bpy.context, chargen="chargen", scale=1.0):
        """
        Perform a nif import operation.
        """

        armatures = set()
        targ_objs = []

        # Only use the active object if it's selected and visible. Too confusing otherwise.
        obj = bpy.context.object
        if obj and obj.select_get() and (not obj.hide_get()):
            if obj.type == "ARMATURE":
                armatures.add(obj)
                log.info(f"Active object is an armature, parenting shapes to {obj.name}")
            elif obj.type == 'MESH':
                prior_vertcounts = [len(obj.data.vertices)]
                targ_objs = [obj]
                log.info(f"Active object is a mesh, will import as shape key if possible: {obj.name}")

        imp = NifImporter(filename, targ_objs, armatures, import_settings=settings, 
                          collection=collection, reference_skel=reference_skel, 
                          context=context, chargen_ext=chargen, scale=scale)
        imp.execute()
        return imp


class ImportNIF(bpy.types.Operator, ImportHelper):
    """Load a NIF File"""
    bl_idname = "import_scene.pynifly"
    bl_label = "Import NIF (Nifly)"
    bl_options = {'PRESET', 'UNDO'}

    filename_ext = ".nif"
    filter_glob: StringProperty(
        default="*.nif",
        options={'HIDDEN'},
    ) # type: ignore

    # At this point the io_scene_nifly preferences have not been initialized. So we have to
    # use the defaults here.
    files: CollectionProperty(
        type=bpy.types.OperatorFileListElement,
        options={'HIDDEN', 'SKIP_SAVE'},) # type: ignore

    # Set by the file browser and by drag-and-drop (FileHandler) to the folder
    # holding the dropped/selected files. Drag-and-drop does not set filepath.
    directory: StringProperty(
        subtype='FILE_PATH',
        options={'HIDDEN', 'SKIP_SAVE'},) # type: ignore

    create_bones: bpy.props.BoolProperty(
        name="Create bones",
        description="Create vanilla bones as needed to make skeleton complete.",
        default=ImportSettings.__dataclass_fields__["create_bones"].default) # type: ignore

    rename_bones: bpy.props.BoolProperty(
        name="Rename bones",
        description="Rename bones to conform to Blender's left/right conventions.",
        default=ImportSettings.__dataclass_fields__["rename_bones"].default) # type: ignore

    rotate_bones_pretty: bpy.props.BoolProperty(
        name="Orient bones along limb",
        description="Align bones along limb (head to tail), for a natural-looking, "
                    "easy-to-pose skeleton. Display only; no effect on the imported "
                    "mesh or animation.",
        default=ImportSettings.__dataclass_fields__["rotate_bones_pretty"].default) # type: ignore

    blender_xf: bpy.props.BoolProperty(
        name="Use Blender orientation",
        description="Use Blender's orientation and scale",
        default=ImportSettings.__dataclass_fields__["blender_xf"].default) # type: ignore

    import_animations: bpy.props.BoolProperty(
        name="Import animations",
        description="Import any animations embedded in the nif.",
        default=ImportSettings.__dataclass_fields__["import_animations"].default) # type: ignore

    import_collisions: bpy.props.BoolProperty(
        name="Import collisions",
        description="Import any collisions embedded in the nif.",
        default=ImportSettings.__dataclass_fields__["import_collisions"].default) # type: ignore

    import_tris: bpy.props.BoolProperty(
        name="Import tri files",
        description="Import any tri files that appear to be associated with the nif.",
        default=ImportSettings.__dataclass_fields__["import_tris"].default) # type: ignore

    import_cutpoints: bpy.props.BoolProperty(
        name="Import FO4 cutpoints",
        description=("Visualize FO4 dismemberment cut offsets as editable disks. "
                     "Cut data is preserved on the mesh either way."),
        default=ImportSettings.__dataclass_fields__["import_cutpoints"].default) # type: ignore

    rename_bones_niftools: bpy.props.BoolProperty(
        name="Rename bones as per NifTools",
        description="Rename bones using NifTools' naming scheme to conform to Blender's left/right conventions.",
        default=ImportSettings.__dataclass_fields__["rename_bones_niftools"].default) # type: ignore

    import_shapekeys: bpy.props.BoolProperty(
        name="Import as shape keys",
        description="Import similar objects as shape keys where possible on multi-file imports.",
        default=ImportSettings.__dataclass_fields__["import_shapekeys"].default) # type: ignore

    apply_skinning: bpy.props.BoolProperty(
        name="Apply skin to mesh",
        description="Applies any transforms defined in shapes' partitions to the final mesh.",
        default=ImportSettings.__dataclass_fields__["apply_skinning"].default) # type: ignore

    import_pose: bpy.props.BoolProperty(
        name="Create armature from pose position",
        description="Creates any armature from the bone NiNode (pose) position.",
        default=ImportSettings.__dataclass_fields__["import_pose"].default) # type: ignore
    
    mesh_only: bpy.props.BoolProperty(
        name="Import mesh only",
        description="Import only the mesh, not armature or other elements.",
        default=ImportSettings.__dataclass_fields__["mesh_only"].default) # type: ignore

    smart_editor_markers: bpy.props.BoolProperty(
        name="Smart editor marker handling",
        description="Do not create editor marker objects on import; recreate on export.",
        default=ImportSettings.__dataclass_fields__["smart_editor_markers"].default) # type: ignore

    create_collection: bpy.props.BoolProperty(
        name="Import to collections",
        description="Import each nif to its own new collection.",
        default=ImportSettings.__dataclass_fields__["create_collection"].default) # type: ignore

    reference_skel: bpy.props.StringProperty(
        name="Reference skeleton",
        description="Reference skeleton to use for the bone hierarchy",
        default=ImportSettings.__dataclass_fields__["reference_skeleton"].default) # type: ignore
    

    def __init__(self, *args, **kwargs):
        super().__init__(*args, **kwargs)
        self.settings = ImportSettings()


    @classmethod
    def poll(cls, context):
        if not P.nifly_path:
            log.error("pyNifly DLL not found--pyNifly disabled")
            return False
        return True


    def invoke(self, context, event):
        """
        Get per-import settings for this import. Offer the io_scene_nifly preferences as defaults.
        """
        # Load defaults. Use the addon's defaults unless something about the current
        # objects override them. These apply to both the file browser and to
        # drag-and-drop imports.
        pyniflyPrefs = bpy.context.preferences.addons[base_package].preferences
        self.blender_xf = pyniflyPrefs.blender_xf
        self.rename_bones = pyniflyPrefs.rename_bones
        self.rename_bones_niftools = pyniflyPrefs.rename_bones_niftools
        self.rotate_bones_pretty = pyniflyPrefs.rotate_bones_pretty
        self.import_tris = pyniflyPrefs.import_tris
        self.import_shapekeys = pyniflyPrefs.import_shapekeys
        self.import_cutpoints = pyniflyPrefs.import_cutpoints
        self.create_collection = pyniflyPrefs.create_collection

        if bpy.context.object and bpy.context.object.select_get() and bpy.context.object.type == 'ARMATURE':
            # We are loading into an existing armature. The various settings should match.
            arma = bpy.context.object
            self.blender_xf = arma.get(PYN_BLENDER_XF_PROP, pyniflyPrefs.blender_xf)
            self.rename_bones = arma.get(PYN_RENAME_BONES_PROP, pyniflyPrefs.rename_bones)
            self.rename_bones_niftools = arma.get(PYN_RENAME_BONES_NIFTOOLS_PROP, pyniflyPrefs.rename_bones_niftools)
            self.rotate_bones_pretty = arma.get(PYN_ROTATE_BONES_PRETTY_PROP, pyniflyPrefs.rotate_bones_pretty)
            # When loading into an armature, ignore the nif's bind position--use the
            # armature's.
            self.import_pose = True

        # Drag-and-drop (FileHandler): Blender has already populated files/directory.
        # Import immediately with the resolved defaults rather than opening the
        # file browser. Multi-file drops flow through execute()'s normal combine
        # rules (shape keys where possible).
        if self.files or self.directory:
            return self.execute(context)

        # File-browser path: seed the dialog with the last-used import directory.
        if context.window_manager.pynifly_last_import_path_nif:
            self.filepath = str(Path(context.window_manager.pynifly_last_import_path_nif)
                                / Path(self.filepath))
        return super().invoke(context, event)


    def execute(self, context):
        self.log_handler = BD.LogHandler.New(bl_info, "IMPORT", "NIF")

        self.status = {'FINISHED'}
        fullfiles = ''
        self.context = context
        self.initial_frame = context.scene.frame_current
        try:
            context.scene.frame_set(1)

            # Library is automatically loaded when pynifly is imported

            # Drag-and-drop sets self.directory (not filepath); the file browser
            # sets both. Fall back to the filepath's folder for plain filepath calls.
            folderpath = self.directory if self.directory else os.path.dirname(self.filepath)
            filenames = [f.name for f in self.files]
            if len(filenames) > 0:
                fullfiles = [os.path.join(folderpath, f.name) for f in self.files]
            else:
                fullfiles = [self.filepath]

            armatures = set()
            targ_objs = []

            # Only use the active object if it's selected and visible. Too confusing otherwise.
            obj = bpy.context.object
            if obj and obj.select_get() and (not obj.hide_get()):
                if obj.type == "ARMATURE":
                    armatures.add(obj)
                    log.info(f"Active object is an armature, parenting shapes to {obj.name}")
                elif obj.type == 'MESH':
                    prior_vertcounts = [len(obj.data.vertices)]
                    targ_objs = [obj]
                    log.info(f"Active object is a mesh, will import as shape key if possible: {obj.name}")

            give_anim_warning = False
            if self.import_animations and not hasattr(bpy.types, 'ActionSlot'):
                self.import_animations = False
                give_anim_warning = True

            # import_settings = ImportSettings()
            # import_settings.create_bones = self.create_bones
            # import_settings.rename_bones = self.rename_bones
            # import_settings.rotate_bones_pretty = self.rotate_bones_pretty
            # import_settings.rename_bones_niftools = self.rename_bones_niftools
            # import_settings.import_shapekeys = self.import_shapekeys
            # import_settings.import_animations = self.import_animations
            # import_settings.import_collisions = self.import_collisions
            # import_settings.import_tris = self.import_tris
            # import_settings.apply_skinning = self.apply_skinning
            # import_settings.smart_editor_markers = self.smart_editor_markers
            # import_settings.import_pose = self.import_pose
            # import_settings.create_collection = self.create_collection

            skel = None
            if self.reference_skel:
                skel = P.NifFile(self.reference_skel)
            
            xf = Matrix.Identity(4)
            if self.blender_xf:
                xf = BD.blender_import_xf

            coll = None
            if context.view_layer.active_layer_collection:
                coll = context.view_layer.active_layer_collection.collection
            
            imp = NifImporter(
                fullfiles, 
                targ_objs, 
                armatures, 
                import_settings=self, 
                collection=coll, 
                reference_skel=skel,
                base_transform=xf,
                context=context, 
                anim_warn = give_anim_warning
                )
            imp.execute()

            # Cleanup. Select all shapes imported, except the root node and the ones import hid
            # (Starfield LOD slots).
            objlist = [x for x in imp.objects_created.blender_objects()
                        if x.type=='MESH' and not x.name.endswith(':BBX') and x.visible_get()]
            if (not objlist) and imp.armature:
                objlist = [imp.armature]
            BD.highlight_objects(objlist, context)
            BD.ObjectSelect(objlist)

        except Exception:
            log.exception("Import of nif failed")
            self.report({"ERROR"}, "Import of nif failed, see console window for details")
            self.status = {'CANCELLED'}

        finally:
            self.log_handler.finish("IMPORT", fullfiles)
            self.context.scene.frame_set(self.initial_frame)

        # Save the directory path for next time. On a drag-and-drop import
        # filepath is empty, so fall back to the directory we imported from.
        wm = context.window_manager
        wm.pynifly_last_import_path_nif = self.filepath or self.directory

        return self.status

    def __str__(self):
        return f"ImportNif: create_bones={self.create_bones}, rename_bones={self.rename_bones}, rotate_bones_pretty={self.rotate_bones_pretty}, rename_bones_niftools={self.rename_bones_niftools}, import_shapekeys={self.import_shapekeys}, import_animations={self.import_animations}, import_collisions={self.import_collisions}, import_tris={self.import_tris}, import_cutpoints={self.import_cutpoints}, apply_skinning={self.apply_skinning}, smart_editor_markers={self.smart_editor_markers}, import_pose={self.import_pose}, create_collection={self.create_collection}, reference_skel='{self.reference_skel}'"


# Drag-and-drop support: drop a .nif into the 3D viewport to import it.
# bpy.types.FileHandler was added in Blender 4.1; PyNifly supports 4.0, so the
# class only exists on new enough Blender. nif/__init__.py registers it only
# when it's not None.
if hasattr(bpy.types, "FileHandler"):
    class NIF_FH_import(bpy.types.FileHandler):
        bl_idname = "NIF_FH_import"
        bl_label = "PyNifly NIF import"
        bl_import_operator = ImportNIF.bl_idname
        bl_file_extensions = ".nif"

        @classmethod
        def poll_drop(cls, context):
            return context.area is not None and context.area.type == 'VIEW_3D'
else:
    NIF_FH_import = None
    