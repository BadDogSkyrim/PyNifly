"""Starfield BSGeometry / external .mesh import (and, later, export).

A Starfield BSGeometry references its geometry as one or more external .mesh files (one per
LOD slot). The geometry isn't present in the NIF, so on import we resolve each .mesh path to
a loose file and load its bytes into the shape before the normal geometry build reads them.
Loose-file resolution reuses the same search PyNifly already does for textures/materials.
"""

import logging
import os
from pathlib import Path
import bpy
from .. import __package__ as base_package
from .. import blender_defs as BD
from ..pyn.niflytools import find_referenced_file, texture_path
from ..pyn.sf_meshpath import (sanitize_mesh_component, resolve_mesh_name, mesh_name_error,
                               unique_mesh_name, file_key_mesh_name)
from ..gamefinder import find_game

log = logging.getLogger("pynifly")


def mesh_search_paths(game='SF'):
    """Loose-file search roots for resolving .mesh files, mirroring the texture search:
    the user's configured paths plus a registry-derived game Data folder."""
    paths = []
    try:
        prefs = bpy.context.preferences.addons[base_package].preferences
        for p in (prefs.sf_texture_path_1, prefs.sf_texture_path_2,
                  prefs.sf_texture_path_3, prefs.sf_texture_path_4):
            if p and (cleaned := texture_path(p)):
                paths.append(cleaned)
    except Exception:
        pass
    game_data = find_game(game)
    if game_data:
        paths.append(game_data)
    return paths


def resolve_mesh(mesh_path, nif_filepath):
    """Resolve a BSGeometry .mesh path (the verbatim meshName -- no 'geometries\\' root, no
    '.mesh' extension) to a loose file on disk. Returns the path, or None if not found."""
    if not mesh_path:
        return None
    return find_referenced_file(
        mesh_path, nifpath=nif_filepath, root='geometries',
        alt_suffix='.mesh', alt_pathlist=mesh_search_paths())


def lod_groups(the_shape):
    """The shape's LOD slots grouped by the .mesh they name, in slot order: vanilla often
    points neighbouring slots at one file (slots 1 and 2 of a crowd head), and each group
    becomes one Blender object. [[0]] for a shape with internal geometry."""
    if the_shape.is_internal_geom:
        return [[0]]
    groups = {}
    for slot, path in enumerate(the_shape.mesh_paths()):
        groups.setdefault(path, []).append(slot)
    return list(groups.values()) or [[0]]


def lod_suffix(slots):
    """The ':LOD...' suffix naming the slots a LOD object fills: ':LOD0', ':LOD1-2' for a run,
    ':LOD0,3' otherwise."""
    if len(slots) > 1 and slots == list(range(slots[0], slots[-1] + 1)):
        return f":LOD{slots[0]}-{slots[-1]}"
    return ":LOD" + ",".join(str(s) for s in slots)


def lod_slots(name):
    """The slots an object's ':LOD...' name suffix says it fills, or None if it has none.
    Inverse of lod_suffix; a name is the only place the slots are recorded."""
    if ':LOD' not in name:
        return None
    spec = name.rsplit(':LOD', 1)[1]
    slots = []
    try:
        for part in spec.split(','):
            if '-' in part:
                lo, hi = part.split('-')
                slots.extend(range(int(lo), int(hi) + 1))
            else:
                slots.append(int(part))
    except ValueError:
        return None
    return sorted(set(slots)) or None


def internal_lod_count(data):
    """How many reduced triangle lists a .mesh carries over its own vertices -- Starfield's
    second LOD mechanism, separate from slots (the vanilla hands have three). nifly reads past
    them without exposing them, so walk the header here. 0 if the layout doesn't fit."""
    import struct
    # (bytes per element of each counted array, in file order) after the u32 version:
    # triangle indices, then scale + weights-per-vertex, positions, uv1, uv2, colors,
    # normals, tangents, weights. The LOD list count follows.
    o = 4
    try:
        n = struct.unpack_from('<I', data, o)[0]
        o += 4 + n * 2 + 8
        for size in (6, 4, 4, 4, 4, 4, 4):
            n = struct.unpack_from('<I', data, o)[0]
            o += 4 + n * size
        return struct.unpack_from('<I', data, o)[0]
    except struct.error:
        return 0


def load_geometry(the_shape, slot=0):
    """Resolve + load the external .mesh for a BSGeometry LOD slot so the shape's
    verts/tris/uvs/normals/weights become available. Returns True if loaded.

    A shape with internal geometry (flag 0x200) carries its mesh data in the nif itself and
    has no .mesh path -- nothing to resolve, and nothing to warn about. Vanilla never does
    this, but mod-authored heads (Felid, Pantherine) commonly do."""
    if the_shape.is_internal_geom:
        return True
    mesh_path = the_shape.mesh_path(slot)
    resolved = resolve_mesh(mesh_path, the_shape.file.filepath)
    if not resolved:
        log.warning(f"Could not find external .mesh for '{the_shape.name}': '{mesh_path}' "
                    f"(extract it from the BA2 to a loose file)")
        return False
    with open(resolved, 'rb') as f:
        data = f.read()
    if (n := internal_lod_count(data)):
        log.warning(f"'{the_shape.name}': its .mesh '{mesh_path}' holds {n} reduced triangle "
                    f"lists (LODs inside the .mesh). PyNifly doesn't import them, and export "
                    f"writes the .mesh without them.")
    return the_shape.load_mesh(data, slot)


def record_geometry_props(obj, the_shape, slot=0):
    """Record the round-trip data that isn't recoverable from the Blender mesh: the verbatim
    external .mesh path, its LOD slot, and the internal-geometry (0x200) flag. Stored on
    obj.pyn_sf_geometry so export can write geometry back to the same .mesh (in-place
    replacer) or, for a newly-created shape with no recorded path, fall back to
    prefix-autogen."""
    from . import pyn_props
    # Record the source .mesh's per-vertex influence count (max bones weighting any vertex) so a
    # re-export preserves it instead of the generic cap; editable to trim down.
    counts = {}
    for vw_list in the_shape.bone_weights.values():
        for vi, w in vw_list:
            if w > 0.00005:
                counts[vi] = counts.get(vi, 0) + 1
    src_wpv = min(max(counts.values(), default=0), SF_MAX_WEIGHTS_PER_VERTEX)
    pyn_props.set_group(obj, 'pyn_sf_geometry',
                        mesh_path=the_shape.mesh_path(slot),
                        lod_slot=slot,
                        is_internal=the_shape.is_internal_geom,
                        weights_per_vertex=src_wpv)


# ---------------------------------------------------------------------------
# Export
# ---------------------------------------------------------------------------

def sf_base_name(obj):
    """The BSGeometry block name for a LOD-child mesh object. The container Empty holds the
    real nif name in pynNodeName; fall back to stripping the ':LOD...' suffix off the
    child's own name."""
    empty = obj.parent
    if empty is not None and empty.get('pynNodeName'):
        return empty['pynNodeName']
    name = obj.name
    if ':LOD' in name:
        name = name.rsplit(':LOD', 1)[0]
    return name


def lod_group(obj):
    """The LOD objects that export with `obj` as one BSGeometry: mesh objects under the same
    parent whose names are '<shape>:LOD...' with the same <shape>. Sorted by the first slot
    each fills, so the first member is the one that writes the block. [(object, slots)], or
    None if `obj`'s name carries no LOD suffix."""
    if lod_slots(obj.name) is None:
        return None
    # Matched by the objects' own names, not sf_base_name: copies of an imported shape share its
    # container Empty, so they all carry one block name, yet each '<shape>:LOD...' set is its own.
    stem = obj.name.rsplit(':LOD', 1)[0]
    if obj.parent is not None:
        siblings = obj.parent.children
    else:
        siblings = [o for o in bpy.data.objects if o.parent is None]
    group = [(o, lod_slots(o.name)) for o in siblings
             if o.type == 'MESH' and lod_slots(o.name) is not None
             and o.name.rsplit(':LOD', 1)[0] == stem]
    return sorted(group, key=lambda g: g[1][0])


def slot_owners(group):
    """Which member of a LOD group fills each slot, slot 0 up to the highest one named: a list
    of indices into `group`. The first member always takes slot 0, and a slot nobody names
    repeats the slot before it, the way vanilla repeats a .mesh."""
    top = max(s for _, slots in group for s in slots)
    owners = []
    for s in range(top + 1):
        owner = next((i for i, (_, slots) in enumerate(group) if s in slots), None)
        if owner is None:
            owner = owners[-1] if owners else 0
        owners.append(owner)
    owners[0] = 0
    return owners


def mesh_name_seed(exporter):
    """What seeds a generated meshName: the .blend file's path, so the same shape keeps its
    .mesh whether it's exported to a test folder or the real mod, and two mods that each contain
    a 'Head' don't collide in the shared geometries\\ tree. An unsaved .blend has no path, so
    fall back to the nif being written."""
    return bpy.data.filepath or getattr(exporter.nif, 'filepath', '') or ''


def sf_shape_members(objects):
    """The mesh objects a Starfield export of `objects` writes a .mesh for: each mesh, and the
    rest of its LOD set (hidden ones too: a LOD set exports whole)."""
    out = []
    for obj in objects:
        if obj.type != 'MESH':
            continue
        group = lod_group(obj)
        for o in ([o for o, _ in group] if group else [obj]):
            if o not in out:
                out.append(o)
    return out


def ensure_sf_geometry_props(objects, seed_path=None):
    """Give every Starfield shape among `objects` (and the rest of their LOD sets) the
    Starfield Geometry properties export needs: a `mesh_path` (a generated vanilla-style
    <20hex>\\<20hex>) and its `lod_slot`. A shape that already has a `mesh_path` is left alone.
    Returns the objects it changed.

    Export won't write a shape without them: it calls this and stops, so the made-up paths
    can be checked first. Scripts and tests call it themselves, then export in one go.
    `seed_path` seeds the generated names; default the .blend's path (see mesh_name_seed)."""
    from . import pyn_props
    seed = seed_path if seed_path is not None else (bpy.data.filepath or '')
    changed = []
    for obj in sf_shape_members(objects):
        grp = pyn_props.get_group(obj, 'pyn_sf_geometry')
        if grp.mesh_path:
            continue
        slots = lod_slots(obj.name)
        pyn_props.set_group(obj, 'pyn_sf_geometry',
                            mesh_path=resolve_mesh_name('', obj.name, seed),
                            lod_slot=slots[0] if slots else 0)
        changed.append(obj)
    return changed


def resolve_mesh_output_path(nif_filepath, mesh_name):
    """Where to write an external .mesh on export. `mesh_name` is the verbatim BSGeometry
    meshName (no 'geometries\\' root, no '.mesh' extension). The .mesh lives at
    <data_root>/geometries/<mesh_name>.mesh, where <data_root> is the folder that holds the
    'meshes' tree the nif is being written into (geometries is a sibling of meshes). If the
    nif isn't under a 'meshes' folder, fall back to a 'geometries' folder beside the nif."""
    p = Path(nif_filepath)
    parts = p.parts
    root = None
    for i, part in enumerate(parts):
        if part.lower() == 'meshes':
            root = Path(*parts[:i]) if i > 0 else Path(p.anchor)
            break
    if root is None:
        root = p.parent
    rel = mesh_name.replace('\\', os.sep).replace('/', os.sep)
    return str(root / 'geometries' / (rel + '.mesh'))


def export_sf_shape(exporter, obj, new_shape, verts, uvs, norms, tris,
                    colors, weights_by_vert, arma, new_xform, lods=None, owners=None):
    """Finish exporting a Starfield BSGeometry: set the external .mesh path, vertex colors,
    and skin (bone list -> SkinAttach, per-bone binds -> BSSkin::BoneData, per-vertex weights
    -> the .mesh), then queue the .mesh bytes to be written to disk after the nif is saved.

    Geometry (verts/tris/uvs/normals) is already on `new_shape` from createShapeFromData; that
    is slot 0. `lods` are the other members of obj's LOD group, each a dict of obj, verts, uvs,
    norms, tris, colors, weights; `owners` (from slot_owners) says which member fills each slot,
    0 being obj. Each member writes one .mesh, however many slots point at it.
    Returns the resolved output .mesh path of slot 0 (all are queued on exporter._sf_meshes)."""
    members = [dict(obj=obj, verts=verts, uvs=uvs, norms=norms, tris=tris, colors=colors,
                    weights=weights_by_vert)] + list(lods or [])
    owners = owners or [0]
    for s in range(1, len(owners)):
        m = members[owners[s]]
        new_shape.add_mesh(m['verts'], m['tris'], m['uvs'], m['norms'])

    for i in sorted(set(owners)):
        members[i]['mesh_name'] = _member_mesh_name(exporter, members[i]['obj'])
    for s, i in enumerate(owners):
        m = members[i]
        new_shape.set_mesh_name(m['mesh_name'], s)
        # Vertex colors: SF meshes always carry them; default to white where Blender has none.
        if m['colors']:
            new_shape.set_mesh_colors([tuple(c) for c in m['colors']], s)
        else:
            new_shape.set_mesh_colors([(1.0, 1.0, 1.0, 1.0)] * len(m['verts']), s)

    # Skin: SF has no NiNode bone refs; build the bone name list + binds + per-vertex weights.
    if arma is not None:
        _export_sf_skin(exporter, members, owners, new_shape, arma, new_xform)

    if not hasattr(exporter, '_sf_meshes'):
        exporter._sf_meshes = []
    # A companion that copies the plain nif points at the .mesh the plain nif already wrote.
    for i in ([] if getattr(exporter, 'sf_companion_copy', False) else sorted(set(owners))):
        out_path = resolve_mesh_output_path(exporter.nif.filepath, members[i]['mesh_name'])
        exporter._sf_meshes.append((out_path, new_shape, owners.index(i)))

    # Queue the material for a loose .mat write (recovered from its shader graph on nif.save()).
    mat = obj.active_material
    if mat is not None and mat.get('BSLSP_Shader_Name'):
        if not hasattr(exporter, '_sf_materials'):
            exporter._sf_materials = []
        exporter._sf_materials.append(mat)
    return resolve_mesh_output_path(exporter.nif.filepath, members[0]['mesh_name'])


def _member_mesh_name(exporter, obj):
    """The .mesh path `obj` writes its geometry to, from its Starfield Geometry properties."""
    grp = getattr(obj, 'pyn_sf_geometry', None)

    # External .mesh path. The stored mesh_path names a directory (filename comes from the object)
    # or a directory plus a filename (used verbatim, which is how an imported shape writes back to
    # the .mesh it came from). See pyn/sf_meshpath.py for the rule and why it's one directory
    # deep. It can't be empty: export stops first and creates it (ensure_sf_geometry_props).
    stored = grp.mesh_path if (grp and grp.mesh_path) else ''
    if not stored:
        raise RuntimeError(f"{obj.name}: no Starfield .mesh path; export should have stopped "
                           f"and created one (ensure_sf_geometry_props)")
    try:
        mesh_name = resolve_mesh_name(stored, obj.name, mesh_name_seed(exporter))
    except ValueError as e:
        log.error(f"{obj.name}: {e}")
        raise
    # Each '_'-prefixed shape key writes a nif of its own geometry, so it gets a .mesh of its own.
    # The stored path stays the keyless base every key derives from.
    mesh_name = file_key_mesh_name(mesh_name, getattr(exporter, 'file_key', ''))
    # The facebones companion nif needs its OWN .mesh: same positions, different skin (vanilla
    # ships the pair as two distinct geometry files). Suffix the name we write with rather than
    # the stored property, so the base path stays authoritative and round-trips unchanged.
    # '_fb' not '_facebones': a generated name is 41 chars and the cap is 46, so '_fb' fits and
    # '_facebones' would not. A companion that is just a copy (a crowd head's) shares the .mesh.
    if getattr(exporter, 'file_suffix', '') == '_faceBones':
        if getattr(exporter, 'sf_companion_copy', False):
            return mesh_name
        mesh_name = mesh_name + '_fb'

    # Two shapes writing one .mesh would give a nif that loads and renders the wrong geometry.
    # Generated names can't collide, but explicit ones can -- the same path typed twice, or two
    # objects that sanitize alike (Head / Head.001 both give 'Head').
    if not hasattr(exporter, '_sf_mesh_names'):
        exporter._sf_mesh_names = {}
    used = exporter._sf_mesh_names
    unique = unique_mesh_name(mesh_name, used)
    if unique != mesh_name:
        log.warning(f"'{obj.name}' and '{used[mesh_name]}' both export to .mesh path "
                    f"'{mesh_name}'; writing '{obj.name}' to '{unique}' instead. Rename one of "
                    f"them, or set distinct paths in the Starfield Geometry panel.")
        mesh_name = unique
    used[mesh_name] = obj.name

    # Over the cap the shape is invisible in game, with nothing else to show for it.
    if (err := mesh_name_error(mesh_name)):
        log.warning(f"{obj.name}: {err}")
    return mesh_name


# Max bone influences kept per vertex. Starfield has no hard limit (vanilla body = 6,
# hair = 7); the .mesh stores one weightsPerVertex for the whole shape and pads verts with
# fewer. Capping generously at 8 covers observed vanilla assets while keeping the file bounded.
SF_MAX_WEIGHTS_PER_VERTEX = 8


def _export_sf_skin(exporter, members, owners, new_shape, arma, new_xform):
    """Assemble SF skinning on a BSGeometry: an ordered bone list (SkinAttach), a bind
    (skin-to-bone) transform per bone (BSSkin::BoneData), and per-vertex weights (the heaviest
    influences, normalized). Bone ordering fixes the index that both SkinAttach and the weights
    use. Every LOD slot shares the bone list and binds, so the list covers the bones any LOD
    uses; each slot's .mesh holds its own weights. A .mesh's weightsPerVertex is the max
    influence count across its verts (<= the cap), matching how vanilla sizes it."""
    arma_bones = arma.data.bones

    # Ordered list of bones that actually weight this shape, in armature order for stability.
    used = set()
    for m in members:
        for vw in m['weights']:
            for nm, w in vw.items():
                if w > 0.00005 and nm in arma_bones:
                    used.add(nm)
    bone_list = [b.name for b in arma_bones if b.name in used]
    if not bone_list:
        log.warning(f"{members[0]['obj'].name}: Starfield shape has no armature-bone weights; "
                    "exporting without skin.")
        return
    bone_index = {nm: i for i, nm in enumerate(bone_list)}

    # Each vertex's heaviest influences, so a .mesh's weightsPerVertex can be set from the true
    # max before its weights go in (nifly sizes/caps the weight slots to it).
    for m in members:
        vert_pairs = []
        for vw in m['weights']:
            pairs = [(w, bone_index[nm]) for nm, w in vw.items()
                     if w > 0.00005 and nm in bone_index]
            pairs.sort(reverse=True)
            vert_pairs.append(pairs[:SF_MAX_WEIGHTS_PER_VERTEX])
        m['vert_pairs'] = vert_pairs
        m['weights_per_vertex'] = max((len(p) for p in vert_pairs), default=1) or 1

    # SkinAttach: nif-name each bone (SF names generally pass through unchanged).
    nif_names = [exporter.nif_name(nm) for nm in bone_list]
    new_shape.skin_bones(nif_names, members[0]['weights_per_vertex'])

    # Per-bone bind = inverse of (vert-frame -> bone), same formula as the generic export_skin.
    for i, nm in enumerate(bone_list):
        xf = BD.get_bone_xform(arma, nm, exporter.game, False, exporter.settings.export_pose)
        xfinv = (new_xform.inverted() @ xf).inverted()
        new_shape.set_bone_bind(i, BD.pack_xf_to_buf(xfinv, exporter.scale))

    # Per-vertex weights, normalized over the kept influences, into each slot's .mesh.
    for s, mi in enumerate(owners):
        m = members[mi]
        new_shape.set_weights_per_vertex(m['weights_per_vertex'], s)
        for v, pairs in enumerate(m['vert_pairs']):
            total = sum(w for w, _ in pairs)
            if total <= 0:
                continue
            idxs = [bi for _, bi in pairs]
            wts = [w / total for w, _ in pairs]
            new_shape.set_vert_weights(v, idxs, wts, s)

    # Finalize per-bone bounding spheres now that binds + weights are set. Skipping this leaves
    # the default zero-radius spheres, which crash the Creation Kit on actor load. LOD0 holds
    # the most geometry, so it bounds the bones.
    new_shape.select_mesh(0)
    new_shape.update_skin_bounds()


def write_sf_meshes(exporter):
    """Write every queued external .mesh to disk (called after nif.save()). Each entry is
    (output_path, BSGeometry_shape, slot)."""
    for out_path, shape, slot in getattr(exporter, '_sf_meshes', []):
        data = shape.save_mesh(slot)
        if not data:
            log.warning(f"No .mesh data to write for {out_path}")
            continue
        os.makedirs(os.path.dirname(out_path), exist_ok=True)
        with open(out_path, 'wb') as f:
            f.write(data)
        log.info(f"Wrote external .mesh: {out_path}")


def resolve_material_output_path(nif_filepath, mat_ref):
    """Where to write a loose .mat on export. `mat_ref` is the material's path ('Materials\\...\\
    x.mat', relative to Data\\). Written to <data_root>/<mat_ref>, where <data_root> holds the
    'meshes' tree the nif is written into (materials is a sibling of meshes) -- so a round-trip to
    an Out/ tree lands beside the exported nif and never touches the source material."""
    p = Path(nif_filepath)
    parts = p.parts
    root = None
    for i, part in enumerate(parts):
        if part.lower() == 'meshes':
            root = Path(*parts[:i]) if i > 0 else Path(p.anchor)
            break
    if root is None:
        root = p.parent
    rel = mat_ref.replace('\\', os.sep).replace('/', os.sep)
    return str(root / rel)


def write_sf_materials(exporter):
    """Write a loose .mat for each exported SF material, recovered from its shader graph (called
    after nif.save()). Only materials with a recoverable SF graph (shader model or layers) are
    written; the file lands in the output tree, not over the source material. Each output file is
    written once per export: the other nifs of a file set use the same materials."""
    from .sf_shader_export import recover_sf_material
    from ..pyn import sf_materials
    written = exporter.sf_mats_written
    for mat in getattr(exporter, '_sf_materials', []):
        mat_ref = mat.get('BSLSP_Shader_Name', '')
        if not mat_ref:
            continue
        out_path = resolve_material_output_path(exporter.nif.filepath, mat_ref)
        if os.path.normcase(out_path) in written:
            continue
        written.add(os.path.normcase(out_path))
        data = recover_sf_material(mat)
        if not data or (not data.get('layers') and not data['settings'].get('shader_model')):
            continue
        # A material imported from a .mat PyNifly couldn't find has no layers and nothing carried,
        # so writing it would replace a good file with a stub. Refuse rather than clobber.
        if os.path.exists(out_path) and not data.get('layers'):
            exporter.warn(f"Not writing '{mat_ref}': the material in Blender has no layers, and "
                          f"overwriting the existing file would destroy it. Import the material "
                          f"first, or delete the file if you meant to replace it.")
            continue
        os.makedirs(os.path.dirname(out_path), exist_ok=True)
        # The material is built from the shader graph. Each node carries the identity, parenting
        # and components it was imported with, so nothing needs reading off disk -- and a layer
        # added in Blender is written like any other, which patching the old file could not do.
        # Whatever is already at the path is replaced outright.
        parents = _parent_chain(data, out_path, mat_ref, exporter)
        with open(out_path, 'w', encoding='utf-8') as f:
            f.write(sf_materials.write_mat(data, filename=mat_ref, parents=parents))
        log.info(f"Wrote loose .mat: {out_path}")


def _parent_chain(data, out_path, mat_ref, exporter):
    """What this material inherits, resolved -- or None when it inherits nothing.

    Export has to resolve the chain for the same reason import does, and then some: it is the
    only way to know which of the values on the node tree this material owns. Without it every
    inherited value is written out as if it were local, which is the flat form that parses,
    passes the Creation Kit and renders nothing in game.

    A material that declares no `Import` gets None and is written complete. That is either a
    material authored from scratch in Blender or one imported before PyNifly recorded the
    chain; both are the caller's problem to know about, and writing a partial file for them
    would be worse.
    """
    from .sf_shader_groups import sf_cdb_path, sf_material_search
    imports = data.get('imports')
    if not imports:
        return None
    src = find_referenced_file(mat_ref, nifpath=exporter.nif.filepath, root='materials',
                               alt_pathlist=mesh_search_paths())
    search = sf_material_search(out_path, mesh_search_paths(), extra=[src])
    try:
        from ..pyn import sf_matchain
        chain = sf_matchain.resolve_parents(imports, out_path, search=search,
                                            cdb=sf_cdb_path())
    except Exception as e:
        exporter.warn(f"Could not resolve what '{mat_ref}' derives from ({e}); writing it "
                      f"complete rather than as a derivation.")
        return None
    missing = [r for r in chain.unresolved
               if not r.startswith('res:') and 'layered' not in r.lower()]
    if missing:
        exporter.warn(f"'{mat_ref}' derives from {', '.join(missing)}, which could not be "
                      f"found; values they supply will be written into this material.")
    return chain
