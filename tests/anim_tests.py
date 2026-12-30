"""
######################################## TESTS ########################################

Regression tests for animation readers (hkx/anim_fo4.py, hkx/anim_skyrim.py).

No Blender required. Run with:
  cd tests
  python -m tests.anim_tests

Or via the test runner pattern used by pynifly_tests.

######################################## TESTS ########################################
"""
import sys
import logging
from pathlib import Path

# ── path setup ──────────────────────────────────────────────────────────────
# Add io_scene_nifly/hkx to path so anim_fo4 can be imported directly
# (We can't import through hkx/__init__.py because it imports bpy.)
_test_dir = Path(__file__).resolve().parent
_project_root = _test_dir.parent
sys.path.insert(0, str(_project_root / "io_scene_nifly" / "hkx"))
sys.path.insert(0, str(_project_root / "io_scene_nifly"))
sys.path.insert(0, str(_test_dir))

import anim_fo4
import anim_skyrim
import test_tools as TT

log = logging.getLogger("pynifly")

# ── test data paths ─────────────────────────────────────────────────────────
_FO4_ANIM_DIR = _test_dir / "tests" / "FO4" / "Animations"
_SKYRIM_DIR = _test_dir / "tests" / "Skyrim"
_SKYRIMSE_DIR = _test_dir / "tests" / "SkyrimSE"
_OUT_DIR = _test_dir / "tests" / "Out"

_ROUNDTRIP_OUT = str(_OUT_DIR / "TEST_FO4_ANIM_ROUNDTRIP.hkx")
_ROUNDTRIP_DEATH_OUT = str(_OUT_DIR / "TEST_FO4_ANIM_ROUNDTRIP_DEATH.hkx")
_SKYRIM_ROUNDTRIP_OUT = str(_OUT_DIR / "TEST_SKYRIM_ANIM_ROUNDTRIP.hkx")
_SKYRIMSE_ROUNDTRIP_OUT = str(_OUT_DIR / "TEST_SKYRIMSE_ANIM_ROUNDTRIP.hkx")

executed_tests = {}


def execute_test(test_fn, stop_on_fail=True):
    name = test_fn.__name__
    try:
        test_fn()
        executed_tests[name] = "PASSED"
        print(f"  PASSED: {name}")
    except Exception as e:
        executed_tests[name] = "FAILED"
        print(f"  FAILED: {name}: {e}")
        if stop_on_fail:
            raise


# ═════════════════════════════════════════════════════════════════════════════
#  TESTS
# ═════════════════════════════════════════════════════════════════════════════

def TEST_READ_FO4_ANIM():
    """Read a FO4 run-forward-to-idle animation and verify header fields."""
    fp = str(_FO4_ANIM_DIR / "run_forward_to_idle.hkx")
    anim = anim_fo4.load_fo4_animation(fp)

    assert TT.is_eq(anim.num_tracks, 95, "Track count")
    assert TT.is_eq(anim.num_frames, 30, "Frame count")
    assert TT.is_eq(anim.num_blocks, 1, "Block count")
    assert TT.is_equiv(anim.duration, 0.9667, "Duration", e=0.001)
    assert TT.is_equiv(anim.frame_duration, 1.0/30.0, "Frame duration", e=0.001)
    assert TT.is_eq(anim.original_skeleton_name, "Root", "Skeleton name")
    assert TT.is_eq(len(anim.track_to_bone_indices), 95, "Binding index count")
    assert TT.is_eq(len(anim.tracks), 95, "Decompressed track count")


def TEST_FO4_ANIM_TRACKS():
    """Verify decompressed track data has the right shape and values."""
    fp = str(_FO4_ANIM_DIR / "run_forward_to_idle.hkx")
    anim = anim_fo4.load_fo4_animation(fp)

    # Every track should have exactly num_frames entries for each component
    for i, t in enumerate(anim.tracks):
        assert TT.is_eq(len(t.rotations), 30, f"Track {i} rotation frame count")
        assert TT.is_eq(len(t.translations), 30, f"Track {i} translation frame count")
        assert TT.is_eq(len(t.scales), 30, f"Track {i} scale frame count")

    # Track 0 (Root) should be identity throughout
    root = anim.tracks[0]
    assert TT.is_equiv(root.translations[0], [0, 0, 0], "Root translation", e=0.01)
    assert TT.is_equiv(root.rotations[0], [0, 0, 0, 1], "Root rotation", e=0.01)

    # Track 1 (COM) has significant translation — z changes from ~54 to ~56
    com = anim.tracks[1]
    assert TT.is_equiv(com.translations[0][2], 53.97, "COM z start", e=0.1)
    assert TT.is_equiv(com.translations[-1][2], 56.15, "COM z end", e=0.1)

    # Count tracks with actual rotation animation
    animated_rot = 0
    for t in anim.tracks:
        r0 = t.rotations[0]
        for r in t.rotations[1:]:
            dot = sum(r0[j] * r[j] for j in range(4))
            if abs(abs(dot) - 1.0) > 1e-5:
                animated_rot += 1
                break
    assert TT.is_eq(animated_rot, 61, "Animated rotation track count")

    # Count tracks with actual translation animation
    animated_trans = 0
    for t in anim.tracks:
        t0 = t.translations[0]
        for tr in t.translations[1:]:
            if any(abs(tr[j] - t0[j]) > 1e-5 for j in range(3)):
                animated_trans += 1
                break
    assert TT.is_eq(animated_trans, 5, "Animated translation track count")


def TEST_FO4_ANIM_ADDITIVE_ROUNDTRIP():
    """FO4 additive animations keep their blendHint and their partial track list.

    hk_2014 has two additive values: ADDITIVE_DEPRECATED (1) and ADDITIVE (2). The reader
    didn't read blendHint and the writer always wrote 0. Both of these vanilla files are
    also partial: 13 and 2 of the skeleton's 95 bones."""
    _OUT_DIR.mkdir(parents=True, exist_ok=True)
    for fname, hint, ntracks in (("WPNFireAutoAdditive.hkx", 2, 13),
                                 ("CameraHit01.hkx", 1, 2)):
        orig = anim_fo4.load_fo4_animation(str(_FO4_ANIM_DIR / fname))
        assert TT.is_eq(orig.blend_hint, hint, f"{fname} blendHint read")
        assert TT.is_eq(orig.num_tracks, ntracks, f"{fname} track count")

        out = str(_OUT_DIR / f"TEST_FO4_ANIM_ADDITIVE_ROUNDTRIP_{fname}")
        anim_fo4.write_fo4_animation(out, orig)
        back = anim_fo4.load_fo4_animation(out)
        assert TT.is_eq(back.blend_hint, hint, f"{fname} blendHint written")
        assert TT.is_eq(back.track_to_bone_indices, orig.track_to_bone_indices,
                        f"{fname} track-to-bone binding")


def TEST_FO4_LOSSLESS_READ():
    """Read FO4's hkaLosslessCompressedAnimation, the format of every 1st-person animation.

    Raw floats and quaternions, split into static and dynamic arrays; each track's
    components say identity, static or dynamic, and where. Vanilla 44 pistol idles (normal;
    IdleReadyA has 31 dynamic rotation tracks, so reading them component-major instead of
    frame-major would jump 130 degrees) and its pitch-down add (additive)."""
    import math
    d = _FO4_ANIM_DIR / "1stPerson"
    skel = anim_fo4.load_fo4_skeleton(str(d / "skeleton_1stperson.hkx"))
    for fname, additive in (("WPNIdleReady.hkx", False), ("WPNIdleReadyA.hkx", False),
                            ("WPNPitchDownReadyAdd.hkx", True)):
        anim = anim_fo4.load_fo4_animation(str(d / fname))
        assert TT.is_eq(anim.compression, 'LOSSLESS', f"{fname} compression")
        assert TT.is_eq(len(anim.tracks), anim.num_tracks, f"{fname} one TrackData per track")
        assert TT.is_eq(bool(anim.blend_hint), additive, f"{fname} additive")
        assert TT.is_le(anim.num_tracks, len(skel.bones), f"{fname} fits the 1st-person skeleton")
        for t in anim.tracks:
            for series in (t.rotations, t.translations, t.scales):
                assert TT.is_eq(len(series), anim.num_frames, f"{fname} a value every frame")
            for q in t.rotations:
                assert abs(math.sqrt(sum(c * c for c in q)) - 1) < 0.001, f"unit quaternion {q}"
        # Frame-to-frame continuity: what tells frame-major from component-major storage.
        rot_step = max(math.degrees(2 * math.acos(min(1.0, abs(sum(a * b for a, b in zip(q0, q1))))))
                       for t in anim.tracks for q0, q1 in zip(t.rotations, t.rotations[1:]))
        pos_step = max(math.dist(p0, p1) for t in anim.tracks
                       for p0, p1 in zip(t.translations, t.translations[1:]))
        assert TT.is_lt(rot_step, 20, f"{fname} rotations continuous ({rot_step:.1f} deg)")
        assert TT.is_lt(pos_step, 5, f"{fname} translations continuous ({pos_step:.2f})")
        if additive:
            worst0 = max(math.degrees(2 * math.acos(min(1.0, abs(t.rotations[0][3]))))
                         for t in anim.tracks)
            assert TT.is_lt(worst0, 0.5, f"{fname} additive frame 0 is identity")


def _max_track_diff(a, b):
    """Largest difference between two animations' track values, any component."""
    worst = 0.0
    for ta, tb in zip(a.tracks, b.tracks):
        for sa, sb in ((ta.translations, tb.translations), (ta.scales, tb.scales)):
            worst = max([worst] + [abs(x - y) for va, vb in zip(sa, sb) for x, y in zip(va, vb)])
        for qa, qb in zip(ta.rotations, tb.rotations):
            sign = 1 if sum(x * y for x, y in zip(qa, qb)) >= 0 else -1
            worst = max([worst] + [abs(x - sign * y) for x, y in zip(qa, qb)])
    return worst


def TEST_FO4_LOSSLESS_ROUNDTRIP():
    """A lossless animation writes back lossless, values exact to float precision, with its
    blendHint and binding."""
    d = _FO4_ANIM_DIR / "1stPerson"
    _OUT_DIR.mkdir(parents=True, exist_ok=True)
    for fname in ("WPNIdleReadyA.hkx", "WPNPitchDownReadyAdd.hkx"):
        orig = anim_fo4.load_fo4_animation(str(d / fname))
        out = str(_OUT_DIR / f"TEST_FO4_LOSSLESS_ROUNDTRIP_{fname}")
        anim_fo4.write_fo4_animation(out, orig)
        back = anim_fo4.load_fo4_animation(out)
        assert TT.is_eq(back.compression, 'LOSSLESS', f"{fname} written lossless")
        assert TT.is_eq(back.blend_hint, orig.blend_hint, f"{fname} blendHint")
        assert TT.is_eq(back.track_to_bone_indices, orig.track_to_bone_indices, f"{fname} binding")
        assert TT.is_eq(back.num_frames, orig.num_frames, f"{fname} frames")
        worst = _max_track_diff(orig, back)
        assert TT.is_lt(worst, 1e-6, f"{fname} values exact (worst {worst:.2e})")


def TEST_SKYRIM_UNCOMPRESSED_ROUNDTRIP():
    """An interleaved uncompressed animation writes back interleaved, LE and SE, exact."""
    orig = anim_skyrim.load_skyrim_animation(str(_SKYRIMSE_DIR / "SE_InterleavedUncompressed.hkx"))
    _OUT_DIR.mkdir(parents=True, exist_ok=True)
    for ptr_size, game in ((8, "SE"), (4, "LE")):
        out = str(_OUT_DIR / f"TEST_SKYRIM_UNCOMPRESSED_ROUNDTRIP_{game}.hkx")
        anim_skyrim.write_skyrim_animation(out, orig, ptr_size=ptr_size)
        back = anim_skyrim.load_skyrim_animation(out)
        assert TT.is_eq(back.compression, 'INTERLEAVED', f"{game} written interleaved")
        assert TT.is_eq(back.num_frames, orig.num_frames, f"{game} frames")
        assert TT.is_eq(back.num_tracks, orig.num_tracks, f"{game} tracks")
        worst = _max_track_diff(orig, back)
        assert TT.is_lt(worst, 1e-6, f"{game} values exact (worst {worst:.2e})")


def TEST_FO4_ANIM_ROUNDTRIP():
    """Write a loaded animation back to HKX, reload, and compare tracks."""
    fp = str(_FO4_ANIM_DIR / "Death1.hkx")
    orig = anim_fo4.load_fo4_animation(fp)

    # Write to tests/Out so result can be inspected
    _OUT_DIR.mkdir(parents=True, exist_ok=True)
    tmp_path = _ROUNDTRIP_DEATH_OUT
    anim_fo4.write_fo4_animation(tmp_path, orig)

    # Reload
    reloaded = anim_fo4.load_fo4_animation(tmp_path)

    # Compare header fields
    assert TT.is_eq(reloaded.num_tracks, orig.num_tracks, "Roundtrip track count")
    assert TT.is_eq(reloaded.num_frames, orig.num_frames, "Roundtrip frame count")
    assert TT.is_equiv(reloaded.duration, orig.duration, "Roundtrip duration", e=0.001)
    assert TT.is_eq(reloaded.original_skeleton_name, orig.original_skeleton_name,
                     "Roundtrip skeleton name")
    assert TT.is_eq(len(reloaded.track_to_bone_indices),
                     len(orig.track_to_bone_indices), "Roundtrip binding count")

    # Compare track data within tolerance (spline recompression is lossy)
    rot_tol = 0.05   # quaternion component tolerance
    pos_tol = 0.5    # translation tolerance
    scale_tol = 0.05

    max_rot_err = 0.0
    max_pos_err = 0.0
    for i in range(orig.num_tracks):
        ot = orig.tracks[i]
        rt = reloaded.tracks[i]
        assert TT.is_eq(len(rt.rotations), len(ot.rotations),
                         f"Track {i} rotation frame count")
        assert TT.is_eq(len(rt.translations), len(ot.translations),
                         f"Track {i} translation frame count")

        for f in range(len(ot.rotations)):
            # Quaternion comparison: handle sign flip (q == -q)
            oq = ot.rotations[f]
            rq = rt.rotations[f]
            dot = sum(oq[j] * rq[j] for j in range(4))
            if dot < 0:
                rq = [-x for x in rq]
            for j in range(4):
                err = abs(oq[j] - rq[j])
                if err > max_rot_err:
                    max_rot_err = err
                assert err < rot_tol, \
                    f"Track {i} frame {f} rot[{j}]: {oq[j]:.4f} vs {rq[j]:.4f} (err={err:.4f})"

        for f in range(len(ot.translations)):
            for j in range(3):
                err = abs(ot.translations[f][j] - rt.translations[f][j])
                if err > max_pos_err:
                    max_pos_err = err
                assert err < pos_tol, \
                    f"Track {i} frame {f} pos[{j}]: {ot.translations[f][j]:.4f} vs {rt.translations[f][j]:.4f} (err={err:.4f})"

        for f in range(len(ot.scales)):
            for j in range(3):
                err = abs(ot.scales[f][j] - rt.scales[f][j])
                assert err < scale_tol, \
                    f"Track {i} frame {f} scale[{j}]: err={err:.4f}"

    # Annotations. Death1 carries five foot/ragdoll events; pin them so a
    # writer that drops the annotation array can't pass by comparing zero
    # against zero.
    expected_annotations = [
        (0.4333, 'FootRight'),
        (0.8333, 'FootLeft'),
        (1.1333, 'FootLeft'),
        (1.5667, 'FootRight'),
        (1.9667, 'Ragdoll'),
    ]
    assert TT.is_eq(len(orig.annotations), len(expected_annotations),
                     "Death1 annotation count")
    for i, (exp_time, exp_text) in enumerate(expected_annotations):
        assert TT.is_eq(orig.annotations[i].text, exp_text,
                         f"Death1 annotation {i} text")
        assert TT.is_equiv(orig.annotations[i].time, exp_time,
                            f"Death1 annotation {i} time", e=0.001)

    assert TT.is_eq(len(reloaded.annotations), len(orig.annotations),
                     "Roundtrip annotation count")
    for i, (oa, ra) in enumerate(zip(orig.annotations, reloaded.annotations)):
        assert TT.is_eq(ra.text, oa.text, f"Roundtrip annotation {i} text")
        assert TT.is_equiv(ra.time, oa.time, f"Roundtrip annotation {i} time",
                            e=0.001)

    print(f"    Max rotation error: {max_rot_err:.6f}")
    print(f"    Max translation error: {max_pos_err:.6f}")


def TEST_FO4_ANIM_ROUNDTRIP_VARIETY():
    r"""Roundtrip 5 FO4 animations covering different characteristics.

    To verify in-game, copy each output over SneakIdle.hkx and sneak in FO4:
        Copy-Item "C:\Modding\PyNifly\tests\tests\Out\TEST_FO4_RT_Death1.hkx" "C:\steam\steamapps\common\Fallout 4\Data\Meshes\Actors\Character\Animations\MT\Neutral\SneakIdle.hkx" -Force
        Copy-Item "C:\Modding\PyNifly\tests\tests\Out\TEST_FO4_RT_SneakIdle.hkx" "C:\steam\steamapps\common\Fallout 4\Data\Meshes\Actors\Character\Animations\MT\Neutral\SneakIdle.hkx" -Force
        Copy-Item "C:\Modding\PyNifly\tests\tests\Out\TEST_FO4_RT_CoughingAfterCryo.hkx" "C:\steam\steamapps\common\Fallout 4\Data\Meshes\Actors\Character\Animations\MT\Neutral\SneakIdle.hkx" -Force
        Copy-Item "C:\Modding\PyNifly\tests\tests\Out\TEST_FO4_RT_IdleSitChairLaserPistolCleaning.hkx" "C:\steam\steamapps\common\Fallout 4\Data\Meshes\Actors\Character\Animations\MT\Neutral\SneakIdle.hkx" -Force
        Copy-Item "C:\Modding\PyNifly\tests\tests\Out\TEST_FO4_RT_PoseA_Talk_L5.hkx" "C:\steam\steamapps\common\Fallout 4\Data\Meshes\Actors\Character\Animations\MT\Neutral\SneakIdle.hkx" -Force
    """
    import struct as _s

    _OUT_DIR.mkdir(parents=True, exist_ok=True)

    # (file, tracks, frames, blocks, annotations)
    test_files = [
        ("Death1.hkx",                          95,  81, 1, 5),
        ("SneakIdle.hkx",                        95, 286, 2, 0),
        ("CoughingAfterCryo.hkx",                94, 826, 4, 0),
        ("IdleSitChairLaserPistolCleaning.hkx",  94, 501, 2, 3),
        ("PoseA_Talk_L5.hkx",                    95, 207, 1, 0),
    ]

    # Expected hk_2014 class hashes
    EXPECTED_HASHES = {
        'hkClassMember': 0xB0EFA719,
        'hkaAnimationContainer': 0x26859F4C,
        'hkMemoryResourceContainer': 0x1DE13A73,
        'hkaSplineCompressedAnimation': 0x8C3B5F7E,
        'hkaAnimationBinding': 0x0FAF9150,
    }

    rot_tol = 0.05
    pos_tol = 0.5

    for filename, exp_tracks, exp_frames, exp_blocks, exp_annotations in test_files:
        in_path = str(_FO4_ANIM_DIR / filename)
        out_path = str(_OUT_DIR / f"TEST_FO4_RT_{filename}")

        orig = anim_fo4.load_fo4_animation(in_path)
        assert TT.is_eq(orig.num_tracks, exp_tracks, f"{filename} track count")
        assert TT.is_eq(orig.num_frames, exp_frames, f"{filename} frame count")
        assert TT.is_eq(len(orig.annotations), exp_annotations,
                         f"{filename} annotation count")

        anim_fo4.write_fo4_animation(out_path, orig)
        reloaded = anim_fo4.load_fo4_animation(out_path)

        # ── Data roundtrip checks ──
        assert TT.is_eq(reloaded.num_tracks, orig.num_tracks,
                         f"{filename} roundtrip track count")
        assert TT.is_eq(reloaded.num_frames, orig.num_frames,
                         f"{filename} roundtrip frame count")
        assert TT.is_equiv(reloaded.duration, orig.duration,
                            f"{filename} roundtrip duration", e=0.001)

        max_rot_err = 0.0
        for i in range(orig.num_tracks):
            for f in range(len(orig.tracks[i].rotations)):
                oq = orig.tracks[i].rotations[f]
                rq = reloaded.tracks[i].rotations[f]
                dot = sum(oq[j] * rq[j] for j in range(4))
                if dot < 0:
                    rq = [-x for x in rq]
                for j in range(4):
                    err = abs(oq[j] - rq[j])
                    if err > max_rot_err:
                        max_rot_err = err
                    assert err < rot_tol, \
                        f"{filename} track {i} frame {f} rot[{j}]: err={err:.4f}"

            for f in range(len(orig.tracks[i].translations)):
                for j in range(3):
                    err = abs(orig.tracks[i].translations[f][j] -
                              reloaded.tracks[i].translations[f][j])
                    assert err < pos_tol, \
                        f"{filename} track {i} frame {f} pos[{j}]: err={err:.4f}"

        # ── Annotation roundtrip ──
        assert TT.is_eq(len(reloaded.annotations), exp_annotations,
                         f"{filename} roundtrip annotation count")
        for ai, (oa, ra) in enumerate(zip(orig.annotations, reloaded.annotations)):
            assert TT.is_eq(ra.text, oa.text, f"{filename} annotation {ai} text")
            assert TT.is_equiv(ra.time, oa.time, f"{filename} annotation {ai} time",
                                e=0.001)

        # ── Binary format checks ──
        with open(out_path, 'rb') as fh:
            raw = fh.read()

        # File header
        assert raw[0:4] == b'\x57\xE0\xE0\x57', f"{filename} magic 1"
        assert raw[4:8] == b'\x10\xC0\xC0\x10', f"{filename} magic 2"
        assert _s.unpack_from('<i', raw, 0x0C)[0] == 11, f"{filename} file version"
        assert raw[0x10] == 8, f"{filename} ptr size"
        assert raw[0x28:0x36] == b'hk_2014.1.0-r1', f"{filename} version string"

        # Class hashes
        cn_abs = _s.unpack_from('<I', raw, 0x50 + 0x14)[0]
        cn_end = cn_abs + _s.unpack_from('<I', raw, 0x50 + 0x18)[0]
        classnames = {}
        pos = cn_abs
        while pos < cn_end:
            h, flags = _s.unpack_from('<IB', raw, pos)
            if h == 0xFFFFFFFF:
                break
            s = pos + 5
            e = raw.index(b'\x00', s)
            classnames[raw[s:e].decode('ascii')] = h
            pos = e + 1

        for cls, exp_hash in EXPECTED_HASHES.items():
            assert classnames.get(cls) == exp_hash, \
                f"{filename} {cls} hash {classnames.get(cls, 0):#010x} != {exp_hash:#010x}"

        # Global fixups (inter-object refs must be global)
        ds_abs = _s.unpack_from('<I', raw, 0x50 + 2*0x40 + 0x14)[0]
        gr = _s.unpack_from('<I', raw, 0x50 + 2*0x40 + 0x1C)[0]
        vr = _s.unpack_from('<I', raw, 0x50 + 2*0x40 + 0x20)[0]
        gc = 0
        pos = ds_abs + gr
        while pos + 12 <= ds_abs + vr:
            s, sec, d = _s.unpack_from('<III', raw, pos)
            if s == 0xFFFFFFFF:
                break
            gc += 1
            pos += 12
        assert TT.is_eq(gc, 6, f"{filename} global fixup count")

        # Quaternion encoding
        er = _s.unpack_from('<I', raw, 0x50 + 2*0x40 + 0x24)[0]
        sp_off = None
        pos = ds_abs + vr
        while pos + 12 <= ds_abs + er:
            o, sec, n = _s.unpack_from('<III', raw, pos)
            if o == 0xFFFFFFFF:
                break
            ss = cn_abs + n
            se = raw.index(b'\x00', ss)
            if raw[ss:se] == b'hkaSplineCompressedAnimation':
                sp_off = o
                break
            pos += 12

        # Animation type field at +0x10 (after 16-byte base class)
        assert _s.unpack_from('<I', raw, ds_abs + sp_off + 0x10)[0] == 3, \
            f"{filename} animation type must be 3 (SPLINE_COMPRESSED)"

        # Find data blob and check rot_quant
        lr = _s.unpack_from('<I', raw, 0x50 + 2*0x40 + 0x18)[0]
        pos = ds_abs + lr
        blob_off = None
        while pos + 8 <= ds_abs + gr:
            s, d = _s.unpack_from('<II', raw, pos)
            if s == 0xFFFFFFFF:
                break
            if s == sp_off + 0x98:
                blob_off = d
                break
            pos += 8
        assert blob_off is not None, f"{filename} data blob fixup"
        rq = (raw[ds_abs + blob_off] >> 2) & 0x0F
        assert TT.is_eq(rq, 1, f"{filename} rot_quant=1 (40-bit)")

        print(f"    {filename:45s} OK (rot_err={max_rot_err:.6f})")


def TEST_FO4_ANIM_QUATERNION_VALID():
    """All decompressed quaternions should be unit-length."""
    fp = str(_FO4_ANIM_DIR / "run_forward_to_idle.hkx")
    anim = anim_fo4.load_fo4_animation(fp)

    for i, t in enumerate(anim.tracks):
        for f, r in enumerate(t.rotations):
            length = sum(x**2 for x in r) ** 0.5
            assert TT.is_equiv(length, 1.0, f"Track {i} frame {f} quat length", e=0.01)


# ═════════════════════════════════════════════════════════════════════════════
#  SKYRIM TESTS
# ═════════════════════════════════════════════════════════════════════════════

def TEST_READ_SKYRIM_ANIM():
    """Read a Skyrim LE stagger animation and verify header fields."""
    fp = str(_SKYRIM_DIR / "1hm_staggerbacksmallest.hkx")
    assert anim_skyrim.is_skyrim_hkx(fp), "Should detect as Skyrim HKX"
    anim = anim_skyrim.load_skyrim_animation(fp)

    assert TT.is_eq(anim.num_tracks, 99, "Track count")
    assert TT.is_eq(anim.num_frames, 38, "Frame count")
    assert TT.is_eq(anim.num_blocks, 1, "Block count")
    assert TT.is_equiv(anim.duration, 1.2333, "Duration", e=0.001)
    assert TT.is_equiv(anim.frame_duration, 1.0/30.0, "Frame duration", e=0.001)
    assert TT.is_eq(len(anim.tracks), 99, "Decompressed track count")

    # Verify annotations were parsed
    assert TT.is_gt(len(anim.annotations), 0, "Has annotations")
    assert TT.is_eq(anim.annotations[0].text, "FootScuffRight", "First annotation text")


def TEST_SKYRIM_ANIM_TRACKS():
    """Verify decompressed Skyrim track data has correct shape."""
    fp = str(_SKYRIM_DIR / "1hm_staggerbacksmallest.hkx")
    anim = anim_skyrim.load_skyrim_animation(fp)

    for i, t in enumerate(anim.tracks):
        assert TT.is_eq(len(t.rotations), 38, f"Track {i} rotation frame count")
        assert TT.is_eq(len(t.translations), 38, f"Track {i} translation frame count")
        assert TT.is_eq(len(t.scales), 38, f"Track {i} scale frame count")

    # All decompressed quaternions should be unit-length
    for i, t in enumerate(anim.tracks):
        for f, r in enumerate(t.rotations):
            length = sum(x**2 for x in r) ** 0.5
            assert TT.is_equiv(length, 1.0, f"Track {i} frame {f} quat length", e=0.01)

    # Count animated tracks
    animated_rot = 0
    for t in anim.tracks:
        r0 = t.rotations[0]
        for r in t.rotations[1:]:
            dot = sum(r0[j] * r[j] for j in range(4))
            if abs(abs(dot) - 1.0) > 1e-5:
                animated_rot += 1
                break
    assert TT.is_eq(animated_rot, 61, "Animated rotation track count")


def TEST_SKYRIM_SKELETON():
    """Read the vanilla binary Skyrim skeleton (8-byte pointers) and verify bones."""
    fp = str(_SKYRIM_DIR / "skeleton.hkx")
    skel = anim_skyrim.load_skyrim_skeleton(fp)
    assert skel is not None, "Should parse binary skeleton"
    assert TT.is_eq(len(skel.bones), 99, "Bone count")
    assert TT.is_eq(skel.bones[0], "NPC Root [Root]", "Root bone name")
    assert TT.is_eq(skel.parents[0], -1, "Root parent is -1")
    assert TT.is_eq(skel.bones[4], "NPC COM [COM ]", "COM bone name")
    assert TT.is_eq(skel.parents[4], 0, "COM parent is root")
    assert TT.is_eq(len(skel.reference_pose), 99, "Reference pose count")
    root_pose = skel.reference_pose[0]
    assert TT.is_equiv(root_pose.rotation[3], 1.0, "Root rotation w ~1", e=0.01)


def TEST_SKYRIM_SKELETON_XML():
    """Read an XML-format Skyrim skeleton and verify bones match."""
    fp = str(_SKYRIM_DIR / "skeleton_xml.hkx")
    skel = anim_skyrim.load_skyrim_skeleton(fp)
    assert skel is not None, "Should parse XML skeleton"
    assert TT.is_eq(len(skel.bones), 99, "Bone count")
    assert TT.is_eq(skel.bones[0], "NPC Root [Root]", "Root bone name")
    assert TT.is_eq(skel.parents[4], 0, "COM parent is root")
    assert TT.is_eq(len(skel.reference_pose), 99, "Reference pose count")


def TEST_SKYRIM_TROLL_ANIM():
    """Read a troll (non-human) Skyrim animation."""
    fp = str(_SKYRIM_DIR / "troll_h2hattackleftd.hkx")
    anim = anim_skyrim.load_skyrim_animation(fp)

    assert TT.is_eq(anim.num_tracks, 54, "Troll track count")
    assert TT.is_eq(anim.num_frames, 57, "Troll frame count")
    assert TT.is_equiv(anim.duration, 1.8667, "Troll duration", e=0.001)
    assert TT.is_gt(len(anim.annotations), 0, "Troll has annotations")


def TEST_SKYRIM_ANIM_ROUNDTRIP():
    """Write a Skyrim animation to HKX, reload, and compare tracks."""
    fp = str(_SKYRIM_DIR / "1hm_staggerbacksmallest.hkx")
    orig = anim_skyrim.load_skyrim_animation(fp)

    _OUT_DIR.mkdir(parents=True, exist_ok=True)
    anim_skyrim.write_skyrim_animation(_SKYRIM_ROUNDTRIP_OUT, orig)

    reloaded = anim_skyrim.load_skyrim_animation(_SKYRIM_ROUNDTRIP_OUT)

    assert TT.is_eq(reloaded.num_tracks, orig.num_tracks, "Roundtrip track count")
    assert TT.is_eq(reloaded.num_frames, orig.num_frames, "Roundtrip frame count")
    assert TT.is_equiv(reloaded.duration, orig.duration, "Roundtrip duration", e=0.001)

    rot_tol = 0.05
    pos_tol = 0.5
    max_rot_err = 0.0
    max_pos_err = 0.0
    for i in range(orig.num_tracks):
        ot = orig.tracks[i]
        rt = reloaded.tracks[i]
        assert TT.is_eq(len(rt.rotations), len(ot.rotations),
                         f"Track {i} rotation frame count")

        for f in range(len(ot.rotations)):
            oq = ot.rotations[f]
            rq = rt.rotations[f]
            dot = sum(oq[j] * rq[j] for j in range(4))
            if dot < 0:
                rq = [-x for x in rq]
            for j in range(4):
                err = abs(oq[j] - rq[j])
                if err > max_rot_err:
                    max_rot_err = err
                assert err < rot_tol, \
                    f"Track {i} frame {f} rot[{j}]: {oq[j]:.4f} vs {rq[j]:.4f} (err={err:.4f})"

        for f in range(len(ot.translations)):
            for j in range(3):
                err = abs(ot.translations[f][j] - rt.translations[f][j])
                if err > max_pos_err:
                    max_pos_err = err
                assert err < pos_tol, \
                    f"Track {i} frame {f} pos[{j}]: err={err:.4f}"

    print(f"    Max rotation error: {max_rot_err:.6f}")
    print(f"    Max translation error: {max_pos_err:.6f}")

    # Verify annotations survive roundtrip
    assert TT.is_eq(len(reloaded.annotations), len(orig.annotations),
                     "Roundtrip annotation count")
    for i, (oa, ra) in enumerate(zip(orig.annotations, reloaded.annotations)):
        assert TT.is_eq(ra.text, oa.text, f"Annotation {i} text")
        assert TT.is_equiv(ra.time, oa.time, f"Annotation {i} time", e=0.001)


def TEST_SKYRIM_HKX_DETECTION():
    """is_skyrim_hkx correctly distinguishes Skyrim from FO4 files."""
    skyrim_fp = str(_SKYRIM_DIR / "1hm_staggerbacksmallest.hkx")
    fo4_fp = str(_FO4_ANIM_DIR / "Death1.hkx")
    xml_fp = str(_SKYRIM_DIR / "skeleton.hkx")

    assert TT.is_eq(anim_skyrim.is_skyrim_hkx(skyrim_fp), True, "Skyrim anim detected")
    assert TT.is_eq(anim_skyrim.is_skyrim_hkx(fo4_fp), False, "FO4 anim not Skyrim")
    assert TT.is_eq(anim_skyrim.is_skyrim_hkx(xml_fp), True, "XML skeleton detected as Skyrim")
    assert TT.is_eq(anim_fo4.is_fo4_hkx(skyrim_fp), False, "Skyrim anim not FO4")
    assert TT.is_eq(anim_fo4.is_fo4_hkx(fo4_fp), True, "FO4 anim detected")


# ═════════════════════════════════════════════════════════════════════════════
#  SKYRIM SE TESTS (8-byte pointers)
# ═════════════════════════════════════════════════════════════════════════════

def TEST_READ_SKYRIMSE_ANIM():
    """Read a Skyrim SE stagger animation (8-byte ptrs) and verify header fields."""
    fp = str(_SKYRIMSE_DIR / "1hm_staggerbacksmallest.hkx")
    assert anim_skyrim.is_skyrim_hkx(fp), "Should detect as Skyrim HKX"
    anim = anim_skyrim.load_skyrim_animation(fp)

    assert TT.is_eq(anim.num_tracks, 99, "Track count")
    assert TT.is_eq(anim.num_frames, 38, "Frame count")
    assert TT.is_eq(anim.num_blocks, 1, "Block count")
    assert TT.is_equiv(anim.duration, 1.2333, "Duration", e=0.001)
    assert TT.is_equiv(anim.frame_duration, 1.0/30.0, "Frame duration", e=0.001)
    assert TT.is_eq(len(anim.tracks), 99, "Decompressed track count")

    assert TT.is_gt(len(anim.annotations), 0, "Has annotations")
    assert TT.is_eq(anim.annotations[0].text, "FootScuffRight", "First annotation text")


def TEST_SKYRIMSE_SKELETON():
    """Read the SE binary skeleton (8-byte pointers) and verify bones."""
    fp = str(_SKYRIMSE_DIR / "skeleton.hkx")
    skel = anim_skyrim.load_skyrim_skeleton(fp)
    assert skel is not None, "Should parse SE binary skeleton"
    assert TT.is_eq(len(skel.bones), 99, "Bone count")
    assert TT.is_eq(skel.bones[0], "NPC Root [Root]", "Root bone name")
    assert TT.is_eq(skel.parents[0], -1, "Root parent is -1")
    assert TT.is_eq(skel.bones[4], "NPC COM [COM ]", "COM bone name")
    assert TT.is_eq(len(skel.reference_pose), 99, "Reference pose count")


def TEST_SKYRIMSE_INTERLEAVED_READ():
    """Read an hkaInterleavedUncompressedAnimation (#442): one raw hkQsTransform per track per
    frame, frame-major. Not in vanilla, but some modded creature animations use it.
    Fixture from BodySlide and Outfit Studio's test data (GPL-3)."""
    import math
    anim = anim_skyrim.load_skyrim_animation(str(_SKYRIMSE_DIR / "SE_InterleavedUncompressed.hkx"))
    assert anim is not None, "interleaved animation loads"
    assert TT.is_eq(anim.compression, 'INTERLEAVED', "compression recorded")
    assert TT.is_gt(anim.num_tracks, 0, "has tracks")
    assert TT.is_gt(anim.num_frames, 1, "has frames")
    assert TT.is_eq(len(anim.tracks), anim.num_tracks, "one TrackData per track")
    for t in anim.tracks:
        assert TT.is_eq(len(t.rotations), anim.num_frames, "a rotation every frame")
        for q in t.rotations:
            assert abs(math.sqrt(sum(c * c for c in q)) - 1) < 0.001, f"unit quaternion {q}"
    assert TT.is_equiv(anim.frame_duration, anim.duration / (anim.num_frames - 1),
                       "frame duration from duration and frame count")
    # Raw data is continuous: no track jumps more than 30 degrees between frames.
    worst = max(math.degrees(2 * math.acos(min(1.0, abs(sum(a * b for a, b in zip(q0, q1))))))
                for t in anim.tracks for q0, q1 in zip(t.rotations, t.rotations[1:]))
    assert TT.is_lt(worst, 30, f"rotations continuous (worst step {worst:.1f} deg)")


def TEST_SKYRIMSE_ANIM_TRACKS():
    """Verify SE decompressed tracks match LE (same animation, different encoding)."""
    le_fp = str(_SKYRIM_DIR / "1hm_staggerbacksmallest.hkx")
    se_fp = str(_SKYRIMSE_DIR / "1hm_staggerbacksmallest.hkx")
    le_anim = anim_skyrim.load_skyrim_animation(le_fp)
    se_anim = anim_skyrim.load_skyrim_animation(se_fp)

    assert TT.is_eq(se_anim.num_tracks, le_anim.num_tracks, "Track count matches LE")
    assert TT.is_eq(se_anim.num_frames, le_anim.num_frames, "Frame count matches LE")

    max_rot_err = 0.0
    max_pos_err = 0.0
    for i in range(le_anim.num_tracks):
        lt = le_anim.tracks[i]
        st = se_anim.tracks[i]
        for f in range(len(lt.rotations)):
            lq = lt.rotations[f]
            sq = st.rotations[f]
            dot = sum(lq[j] * sq[j] for j in range(4))
            if dot < 0:
                sq = [-x for x in sq]
            for j in range(4):
                err = abs(lq[j] - sq[j])
                if err > max_rot_err:
                    max_rot_err = err

        for f in range(len(lt.translations)):
            for j in range(3):
                err = abs(lt.translations[f][j] - st.translations[f][j])
                if err > max_pos_err:
                    max_pos_err = err

    print(f"    LE vs SE max rotation error: {max_rot_err:.6f}")
    print(f"    LE vs SE max translation error: {max_pos_err:.6f}")
    assert TT.is_lt(max_rot_err, 0.001, "LE vs SE rotation match")
    assert TT.is_lt(max_pos_err, 0.001, "LE vs SE translation match")


def TEST_SKYRIMSE_ANIM_ROUNDTRIP():
    """Write an SE animation to HKX, reload, and compare tracks."""
    fp = str(_SKYRIMSE_DIR / "1hm_staggerbacksmallest.hkx")
    orig = anim_skyrim.load_skyrim_animation(fp)

    _OUT_DIR.mkdir(parents=True, exist_ok=True)
    anim_skyrim.write_skyrim_animation(_SKYRIMSE_ROUNDTRIP_OUT, orig, ptr_size=8)

    # Verify the output file has ptr_size=8
    import struct as _struct
    with open(_SKYRIMSE_ROUNDTRIP_OUT, 'rb') as f:
        hdr = f.read(0x14)
    assert TT.is_eq(hdr[0x10], 8, "Output file has ptr_size=8")

    reloaded = anim_skyrim.load_skyrim_animation(_SKYRIMSE_ROUNDTRIP_OUT)

    assert TT.is_eq(reloaded.num_tracks, orig.num_tracks, "Roundtrip track count")
    assert TT.is_eq(reloaded.num_frames, orig.num_frames, "Roundtrip frame count")
    assert TT.is_equiv(reloaded.duration, orig.duration, "Roundtrip duration", e=0.001)

    max_rot_err = 0.0
    max_pos_err = 0.0
    for i in range(orig.num_tracks):
        ot = orig.tracks[i]
        rt = reloaded.tracks[i]
        for f in range(len(ot.rotations)):
            oq = ot.rotations[f]
            rq = rt.rotations[f]
            dot = sum(oq[j] * rq[j] for j in range(4))
            if dot < 0:
                rq = [-x for x in rq]
            for j in range(4):
                err = abs(oq[j] - rq[j])
                if err > max_rot_err:
                    max_rot_err = err
                assert err < 0.05, \
                    f"Track {i} frame {f} rot[{j}]: err={err:.4f}"

        for f in range(len(ot.translations)):
            for j in range(3):
                err = abs(ot.translations[f][j] - rt.translations[f][j])
                if err > max_pos_err:
                    max_pos_err = err
                assert err < 0.5, \
                    f"Track {i} frame {f} pos[{j}]: err={err:.4f}"

    print(f"    Max rotation error: {max_rot_err:.6f}")
    print(f"    Max translation error: {max_pos_err:.6f}")

    # Verify annotations survive roundtrip
    assert TT.is_eq(len(reloaded.annotations), len(orig.annotations),
                     "SE roundtrip annotation count")
    for i, (oa, ra) in enumerate(zip(orig.annotations, reloaded.annotations)):
        assert TT.is_eq(ra.text, oa.text, f"SE annotation {i} text")
        assert TT.is_equiv(ra.time, oa.time, f"SE annotation {i} time", e=0.001)


def TEST_SKYRIM_LE_STRUCT_LAYOUT():
    """A written LE animation lays its objects out the way Havok's 32-bit loaders read them.

    Both bugs here were invisible in SE, where 8-byte pointers happen to pad things into
    place, and to our own reader, which follows fixups. Havok's tools (hkxcmd,
    HavokBehaviorPostProcess) crashed on them. Issue #440.
    - hkaSplineCompressedAnimation runs to 0x84 (data hkArray at 0x74, endian at 0x80).
      Written 0x80 long, the annotation-track array sat on top of endian.
    - hkMemoryResourceContainer is name, parent, resourceHandles[], children[]. Written as
      three arrays, children's pointer read as 0x80000000."""
    import struct as _s

    def layout(path):
        with open(path, 'rb') as f:
            data = f.read()
        secs = anim_skyrim._parse_hkx_sections(data)
        ds = secs['__data__']
        objs = anim_skyrim._parse_virtual_fixups(data, ds, secs['__classnames__']['offset'])
        spline = next(o for o, c in objs if c == 'hkaSplineCompressedAnimation')
        fixups = anim_skyrim._parse_local_fixups(data, ds)
        mrc = ds['offset'] + next(o for o, c in objs if c == 'hkMemoryResourceContainer')
        caps = [_s.unpack_from('<I', data, mrc + off)[0] for off in (0x18, 0x24)]
        return spline, fixups, caps

    out = str(_OUT_DIR / "TEST_SKYRIM_LE_STRUCT_LAYOUT.hkx")
    _OUT_DIR.mkdir(parents=True, exist_ok=True)
    fp = str(_SKYRIM_DIR / "1hm_staggerbacksmallest.hkx")
    anim_skyrim.write_skyrim_animation(out, anim_skyrim.load_skyrim_animation(fp), ptr_size=4)

    for path in (fp, out):
        spline, fixups, caps = layout(path)
        assert (spline + 0x80) not in fixups, f"{path}: pointer written over endian"
        ann_array = fixups[spline + 0x1C]
        assert ann_array >= spline + 0x84, \
            f"{path}: annotation tracks start {ann_array - spline:#x} into the animation"
        assert caps == [0x80000000, 0x80000000], \
            f"{path}: resource container array capacities {[hex(c) for c in caps]}"


def TEST_SKYRIMSE_HKX_BINARY_FORMAT():
    """Validate the binary structure of a written Skyrim SE HKX file.

    Catches format bugs that cause Skyrim CTD: wrong class hashes,
    incorrect struct sizes, missing fixups, wrong quantization.
    """
    import struct as _s

    # Write a roundtrip file
    fp = str(_SKYRIMSE_DIR / "1hm_staggerbacksmallest.hkx")
    orig = anim_skyrim.load_skyrim_animation(fp)
    out = str(_OUT_DIR / "TEST_SKYRIMSE_FORMAT_CHECK.hkx")
    _OUT_DIR.mkdir(parents=True, exist_ok=True)
    anim_skyrim.write_skyrim_animation(out, orig, ptr_size=8)

    with open(out, 'rb') as f:
        data = f.read()

    # ── File header ──
    assert data[0:4] == b'\x57\xE0\xE0\x57', "HKX magic"
    assert _s.unpack_from('<i', data, 0x0C)[0] == 8, "File version = 8 (hk_2010)"
    assert data[0x10] == 8, "Pointer size = 8 (SE)"
    version_str = data[0x28:0x38].split(b'\x00')[0]
    assert version_str == b'hk_2010.2.0-r1', f"Version string: {version_str}"

    # ── Class hashes (hk_2010, NOT hk_2014) ──
    # Parse classnames section
    cn_abs = _s.unpack_from('<I', data, 0x40 + 0x14)[0]
    cn_end_rel = _s.unpack_from('<I', data, 0x40 + 0x18)[0]
    cn_end = cn_abs + cn_end_rel
    classnames = {}
    pos = cn_abs
    while pos < cn_end:
        hash_val, flags = _s.unpack_from('<IB', data, pos)
        if hash_val == 0xFFFFFFFF:
            break
        str_start = pos + 5
        str_end = data.index(b'\x00', str_start)
        name = data[str_start:str_end].decode('ascii')
        classnames[name] = hash_val
        pos = str_end + 1

    # Verify hk_2010 hashes (these were wrong — had FO4 hk_2014 hashes)
    EXPECTED_HASHES = {
        'hkClass': 0x75585EF6,
        'hkClassMember': 0x5C7EA4C2,       # was 0x7EA4C2A4 (FO4)
        'hkaAnimationContainer': 0x8DC20333, # was 0x26859F4C (FO4)
        'hkMemoryResourceContainer': 0x4762F92A, # was 0x1DE13A73 (FO4)
        'hkaSplineCompressedAnimation': 0x792EE0BB,
        'hkaAnimationBinding': 0x66EAC971,
    }
    for name, expected_hash in EXPECTED_HASHES.items():
        assert name in classnames, f"Class {name} must be in classnames section"
        assert classnames[name] == expected_hash, \
            f"Class {name}: hash {classnames[name]:#010x} != expected {expected_hash:#010x}"

    # hkaDefaultAnimatedReferenceFrame must NOT be present (was erroneously included)
    assert 'hkaDefaultAnimatedReferenceFrame' not in classnames, \
        "hkaDefaultAnimatedReferenceFrame should not be in Skyrim animation files"

    # ── Section structure ──
    ds_abs = _s.unpack_from('<I', data, 0xA0 + 0x14)[0]
    local_rel = _s.unpack_from('<I', data, 0xA0 + 0x18)[0]
    global_rel = _s.unpack_from('<I', data, 0xA0 + 0x1C)[0]
    virt_rel = _s.unpack_from('<I', data, 0xA0 + 0x20)[0]
    exp_rel = _s.unpack_from('<I', data, 0xA0 + 0x24)[0]

    # ── Virtual fixups → find object offsets ──
    virt_entries = []
    pos = ds_abs + virt_rel
    while pos + 12 <= ds_abs + exp_rel:
        obj, sec, noff = _s.unpack_from('<III', data, pos)
        if obj == 0xFFFFFFFF:
            break
        # Resolve classname
        str_start = cn_abs + noff
        str_end = data.index(b'\x00', str_start)
        name = data[str_start:str_end].decode('ascii')
        virt_entries.append((obj, name))
        pos += 12

    assert TT.is_eq(len(virt_entries), 5, "Virtual fixup count (5 objects)")
    obj_names = [name for _, name in virt_entries]
    assert 'hkRootLevelContainer' in obj_names
    assert 'hkaAnimationContainer' in obj_names
    assert 'hkaSplineCompressedAnimation' in obj_names
    assert 'hkaAnimationBinding' in obj_names
    assert 'hkMemoryResourceContainer' in obj_names

    # ── Global fixups (inter-object references) ──
    global_count = 0
    pos = ds_abs + global_rel
    while pos + 12 <= ds_abs + virt_rel:
        src, sec, dst = _s.unpack_from('<III', data, pos)
        if src == 0xFFFFFFFF:
            break
        global_count += 1
        pos += 12
    assert TT.is_eq(global_count, 5,
                     "Global fixups (inter-object refs must be global, not local)")

    # ── hkRootLevelContainer layout ──
    # RLC has no serialized base class header — hkArray starts at offset 0
    rlc_off = [o for o, n in virt_entries if n == 'hkRootLevelContainer'][0]
    rlc_abs = ds_abs + rlc_off
    # The hkArray size field is at ptr_size (8) bytes into the array
    rlc_arr_size = _s.unpack_from('<I', data, rlc_abs + 8)[0]
    assert TT.is_eq(rlc_arr_size, 2, "RLC namedVariants count = 2")

    # ── hkMemoryResourceContainer size ──
    mrc_off = [o for o, n in virt_entries if n == 'hkMemoryResourceContainer'][0]
    mrc_abs = ds_abs + mrc_off
    mrc_end = ds_abs + local_rel  # last object before fixup tables
    mrc_size = mrc_end - mrc_abs
    assert mrc_size >= 80, \
        f"hkMemoryResourceContainer must be >= 80 bytes (was {mrc_size})"

    # ── Spline animation: quaternion encoding ──
    spline_off = [o for o, n in virt_entries if n == 'hkaSplineCompressedAnimation'][0]
    spline_abs = ds_abs + spline_off
    P = 8
    base_sz = 2 * P
    arr_sz = P + 8

    # Find the data blob via local fixup from spline+0x98 (data hkArray ptr)
    o_data_arr = spline_off + base_sz + 16 + P + arr_sz + 16 + 4 * arr_sz
    # Simpler: read directly from spline struct field offsets
    o_ann = base_sz + 16 + P       # annotationTracks hkArray offset
    o_post_ann = o_ann + arr_sz     # after annotationTracks
    o_block_offsets = ((o_post_ann + 28 + P - 1) & ~(P - 1))
    o_data = o_block_offsets + 4 * arr_sz  # skip 4 arrays

    # Find data blob by tracing the local fixup for the data hkArray ptr
    data_blob_off = None
    pos = ds_abs + local_rel
    while pos + 8 <= ds_abs + global_rel:
        src, dst = _s.unpack_from('<II', data, pos)
        if src == 0xFFFFFFFF:
            break
        if src == spline_off + o_data:
            data_blob_off = dst
            break
        pos += 8
    assert data_blob_off is not None, "Data blob fixup found"

    # Read first track mask byte — quantization must use rot_quant=1 (40-bit)
    blob_abs = ds_abs + data_blob_off
    mask_b0 = data[blob_abs]
    rot_quant = (mask_b0 >> 2) & 0x0F
    assert TT.is_eq(rot_quant, 1,
                     "Skyrim must use rot_quant=1 (40-bit), not 2 (48-bit FO4)")

    # ── Empty arrays must have DONT_DEALLOCATE flag ──
    o_float_block = o_block_offsets + arr_sz
    o_transform = o_float_block + arr_sz
    o_float = o_transform + arr_sz
    for name, arr_off in [('transformOffsets', o_transform),
                          ('floatOffsets', o_float)]:
        cap = _s.unpack_from('<I', data, spline_abs + arr_off + P + 4)[0]
        assert cap & 0x80000000, \
            f"{name} cap must have DONT_DEALLOCATE flag (got {cap:#010x})"

    print("    Binary format validation passed")


def TEST_SKYRIMSE_ANIM_ROUNDTRIP_VARIETY():
    r"""Roundtrip 5 Skyrim SE animations covering different characteristics.

    To verify in-game, copy each output over sneakmtidle.hkx and sneak in Skyrim SE:
        Copy-Item "C:\Modding\PyNifly\tests\tests\Out\TEST_SE_RT_sneakmtidle.hkx" "C:\steam\steamapps\common\Skyrim Special Edition\Data\Meshes\actors\character\animations\sneakmtidle.hkx" -Force
        Copy-Item "C:\Modding\PyNifly\tests\tests\Out\TEST_SE_RT_sneak_1hmattackintro.hkx" "C:\steam\steamapps\common\Skyrim Special Edition\Data\Meshes\actors\character\animations\sneakmtidle.hkx" -Force
        Copy-Item "C:\Modding\PyNifly\tests\tests\Out\TEST_SE_RT_chair_idlearmscrossedvar1.hkx" "C:\steam\steamapps\common\Skyrim Special Edition\Data\Meshes\actors\character\animations\sneakmtidle.hkx" -Force
        Copy-Item "C:\Modding\PyNifly\tests\tests\Out\TEST_SE_RT_dialogueangrya.hkx" "C:\steam\steamapps\common\Skyrim Special Edition\Data\Meshes\actors\character\animations\sneakmtidle.hkx" -Force
        Copy-Item "C:\Modding\PyNifly\tests\tests\Out\TEST_SE_RT_bow_drawlight.hkx" "C:\steam\steamapps\common\Skyrim Special Edition\Data\Meshes\actors\character\animations\sneakmtidle.hkx" -Force
    """
    import struct as _s

    _OUT_DIR.mkdir(parents=True, exist_ok=True)

    test_files = [
        ("sneakmtidle.hkx",                99, 333, 2, 0),
        ("sneak_1hmattackintro.hkx",        99,  10, 1, 0),
        ("chair_idlearmscrossedvar1.hkx",   99, 275, 2, 0),
        ("dialogueangrya.hkx",              99, 291, 2, 0),
        ("bow_drawlight.hkx",               99,  51, 1, 4),
    ]

    EXPECTED_HASHES = {
        'hkClass': 0x75585EF6,
        'hkClassMember': 0x5C7EA4C2,
        'hkaAnimationContainer': 0x8DC20333,
        'hkMemoryResourceContainer': 0x4762F92A,
        'hkaSplineCompressedAnimation': 0x792EE0BB,
        'hkaAnimationBinding': 0x66EAC971,
    }

    rot_tol = 0.05
    pos_tol = 0.5

    for filename, exp_tracks, exp_frames, exp_blocks, exp_annotations in test_files:
        in_path = str(_SKYRIMSE_DIR / filename)
        out_path = str(_OUT_DIR / f"TEST_SE_RT_{filename}")

        orig = anim_skyrim.load_skyrim_animation(in_path)
        assert TT.is_eq(orig.num_tracks, exp_tracks, f"{filename} track count")
        assert TT.is_eq(orig.num_frames, exp_frames, f"{filename} frame count")
        assert TT.is_eq(len(orig.annotations), exp_annotations,
                         f"{filename} annotation count")

        anim_skyrim.write_skyrim_animation(out_path, orig, ptr_size=8)
        reloaded = anim_skyrim.load_skyrim_animation(out_path)

        # ── Data roundtrip checks ──
        assert TT.is_eq(reloaded.num_tracks, orig.num_tracks,
                         f"{filename} roundtrip track count")
        assert TT.is_eq(reloaded.num_frames, orig.num_frames,
                         f"{filename} roundtrip frame count")
        assert TT.is_equiv(reloaded.duration, orig.duration,
                            f"{filename} roundtrip duration", e=0.001)

        max_rot_err = 0.0
        for i in range(orig.num_tracks):
            for f in range(len(orig.tracks[i].rotations)):
                oq = orig.tracks[i].rotations[f]
                rq = reloaded.tracks[i].rotations[f]
                dot = sum(oq[j] * rq[j] for j in range(4))
                if dot < 0:
                    rq = [-x for x in rq]
                for j in range(4):
                    err = abs(oq[j] - rq[j])
                    if err > max_rot_err:
                        max_rot_err = err
                    assert err < rot_tol, \
                        f"{filename} track {i} frame {f} rot[{j}]: err={err:.4f}"

            for f in range(len(orig.tracks[i].translations)):
                for j in range(3):
                    err = abs(orig.tracks[i].translations[f][j] -
                              reloaded.tracks[i].translations[f][j])
                    assert err < pos_tol, \
                        f"{filename} track {i} frame {f} pos[{j}]: err={err:.4f}"

        # ── Annotation roundtrip ──
        assert TT.is_eq(len(reloaded.annotations), exp_annotations,
                         f"{filename} roundtrip annotation count")
        for ai, (oa, ra) in enumerate(zip(orig.annotations, reloaded.annotations)):
            assert TT.is_eq(ra.text, oa.text, f"{filename} annotation {ai} text")
            assert TT.is_equiv(ra.time, oa.time, f"{filename} annotation {ai} time", e=0.001)

        # ── Binary format checks ──
        with open(out_path, 'rb') as fh:
            raw = fh.read()

        # File header (hk_2010, single magic, no padding block)
        assert raw[0:4] == b'\x57\xE0\xE0\x57', f"{filename} magic"
        assert _s.unpack_from('<i', raw, 0x0C)[0] == 8, f"{filename} file version"
        assert raw[0x10] == 8, f"{filename} ptr size"
        version_str = raw[0x28:0x38].split(b'\x00')[0]
        assert version_str == b'hk_2010.2.0-r1', f"{filename} version string"

        # Class hashes (hk_2010)
        cn_abs = _s.unpack_from('<I', raw, 0x40 + 0x14)[0]
        cn_end = cn_abs + _s.unpack_from('<I', raw, 0x40 + 0x18)[0]
        classnames = {}
        pos = cn_abs
        while pos < cn_end:
            h, flags = _s.unpack_from('<IB', raw, pos)
            if h == 0xFFFFFFFF:
                break
            s = pos + 5
            e = raw.index(b'\x00', s)
            classnames[raw[s:e].decode('ascii')] = h
            pos = e + 1

        for cls, exp_hash in EXPECTED_HASHES.items():
            assert classnames.get(cls) == exp_hash, \
                f"{filename} {cls} hash {classnames.get(cls, 0):#010x} != {exp_hash:#010x}"

        assert 'hkaDefaultAnimatedReferenceFrame' not in classnames, \
            f"{filename} must not contain hkaDefaultAnimatedReferenceFrame"

        # Global fixups (5 inter-object refs)
        ds_abs = _s.unpack_from('<I', raw, 0xA0 + 0x14)[0]
        gr = _s.unpack_from('<I', raw, 0xA0 + 0x1C)[0]
        vr = _s.unpack_from('<I', raw, 0xA0 + 0x20)[0]
        er = _s.unpack_from('<I', raw, 0xA0 + 0x24)[0]
        gc = 0
        pos = ds_abs + gr
        while pos + 12 <= ds_abs + vr:
            s, sec, d = _s.unpack_from('<III', raw, pos)
            if s == 0xFFFFFFFF:
                break
            gc += 1
            pos += 12
        assert TT.is_eq(gc, 5, f"{filename} global fixup count")

        # Virtual fixups — find spline object
        sp_off = None
        pos = ds_abs + vr
        while pos + 12 <= ds_abs + er:
            o, sec, n = _s.unpack_from('<III', raw, pos)
            if o == 0xFFFFFFFF:
                break
            ss = cn_abs + n
            se = raw.index(b'\x00', ss)
            if raw[ss:se] == b'hkaSplineCompressedAnimation':
                sp_off = o
                break
            pos += 12

        # Quaternion encoding — rot_quant=1 (40-bit)
        lr = _s.unpack_from('<I', raw, 0xA0 + 0x18)[0]
        pos = ds_abs + lr
        P = 8
        base_sz = 2 * P
        arr_sz = P + 8
        o_ann = base_sz + 16 + P
        o_post_ann = o_ann + arr_sz
        o_block_offsets = ((o_post_ann + 28 + P - 1) & ~(P - 1))
        o_data = o_block_offsets + 4 * arr_sz
        blob_off = None
        while pos + 8 <= ds_abs + gr:
            s, d = _s.unpack_from('<II', raw, pos)
            if s == 0xFFFFFFFF:
                break
            if s == sp_off + o_data:
                blob_off = d
                break
            pos += 8
        assert blob_off is not None, f"{filename} data blob fixup"
        rq = (raw[ds_abs + blob_off] >> 2) & 0x0F
        assert TT.is_eq(rq, 1, f"{filename} rot_quant=1 (40-bit)")

        print(f"    {filename:45s} OK (rot_err={max_rot_err:.6f})")


# ═════════════════════════════════════════════════════════════════════════════
#  Runner
# ═════════════════════════════════════════════════════════════════════════════

def _frozen_boundaries(anim, period):
    """Moving tracks that stand still across frames (B-1, B) for B = period, 2*period...,
    while moving on both sides. That's the signature of decoding overlapping blocks as if
    they were disjoint: each block's first frame repeats the previous block's last."""
    def delta(a, b):
        return max(abs(x - y) for x, y in zip(a, b))
    frozen = 0
    for t in anim.tracks:
        rots = t.rotations
        for B in range(period, len(rots) - 1, period):
            if (delta(rots[B - 1], rots[B]) < 1e-4
                    and delta(rots[B - 2], rots[B - 1]) > 1e-3
                    and delta(rots[B], rots[B + 1]) > 1e-3):
                frozen += 1
    return frozen


def TEST_ANIM_BLOCK_OVERLAP():
    """Spline blocks overlap by one frame, on read and on write.

    Block b covers frames b*(mfpb-1) .. b*(mfpb-1)+mfpb-1: each block's first frame repeats
    the previous block's last, and numBlocks = ceil((nf-1)/(mfpb-1)). Measured on vanilla:
    354 of 355 multi-block FO4 animations repeat a frame at every block boundary when read
    as disjoint blocks. Read as disjoint, every animation over mfpb frames came in one frame
    off per block, with a frozen frame at each boundary and its last frames dropped; written
    as disjoint, the game would sample it one frame off per block.
    """
    fp = str(_FO4_ANIM_DIR / "CoughingAfterCryo.hkx")
    anim = anim_fo4.load_fo4_animation(fp)
    m = anim.max_frames_per_block
    assert TT.is_eq(anim.num_frames, 826, "fixture frames")
    assert TT.is_eq(anim.num_blocks, 4, "fixture blocks")
    assert TT.is_eq(len(anim.tracks[0].rotations), anim.num_frames, "one decoded frame per frame")

    # Decoded right, nothing freezes at the old (disjoint) boundaries.
    assert TT.is_eq(_frozen_boundaries(anim, m), 0, "no frozen frame at block boundaries")

    # Written and read back: the overlapping block count, and the same motion.
    _OUT_DIR.mkdir(parents=True, exist_ok=True)
    out = str(_OUT_DIR / "TEST_ANIM_BLOCK_OVERLAP.hkx")
    anim_fo4.write_fo4_animation(out, anim)
    back = anim_fo4.load_fo4_animation(out)
    assert TT.is_eq(back.num_blocks, -(-(anim.num_frames - 1) // (m - 1)), "overlapping block count")
    assert TT.is_eq(_frozen_boundaries(back, m), 0, "written file has no frozen boundary frames")
    worst = max(abs(a - b) for t0, t1 in zip(anim.tracks, back.tracks)
                for q0, q1 in zip(t0.rotations, t1.rotations) for a, b in zip(q0, q1))
    assert TT.is_lt(worst, 0.05, f"motion survives the round trip (worst rotation error {worst:.4f})")
    for t0, t1 in zip(anim.tracks, back.tracks):
        assert all(abs(a - b) < 0.05 for a, b in zip(t0.rotations[-1], t1.rotations[-1])), \
            "last frame survives"


def TEST_SKYRIM_FLOAT_TRACKS():
    """Skyrim float tracks (the hkVis visibility switches) are read and written (#386).

    1598 of 1858 vanilla SE character animations carry float tracks -- almost all four,
    bound to the skeleton's float slots 4-7 (hkVis:Shield, NPC L/R MagicNode, Weapon). They
    were skipped on read and never written. idlebook_onepage has a spline track: slot 5 (the
    left magic node) is 0, then 1 for frames 16-33, then 0. sneakmtidle spans two blocks.
    """
    book = anim_skyrim.load_skyrim_animation(str(_SKYRIMSE_DIR / "idlebook_onepage.hkx"))
    assert TT.is_eq(book.float_slot_indices, [4, 5, 6, 7], "float slot binding")
    assert TT.is_eq(len(book.float_tracks), 4, "four float tracks")
    assert TT.is_eq([len(t) for t in book.float_tracks], [book.num_frames] * 4,
                    "one value per frame")
    assert all(abs(v - 1.0) < 1e-4 for v in book.float_tracks[0]), "slot 4 constant 1"
    lmag = book.float_tracks[1]
    expected = [1.0 if 16 <= f <= 33 else 0.0 for f in range(book.num_frames)]
    worst = max(abs(a - b) for a, b in zip(lmag, expected))
    assert TT.is_lt(worst, 0.01, f"slot 5 switches on for frames 16-33 (worst error {worst:.4f})")

    sneak = anim_skyrim.load_skyrim_animation(str(_SKYRIMSE_DIR / "sneakmtidle.hkx"))
    assert TT.is_eq(sneak.num_blocks, 2, "multi-block fixture")
    assert TT.is_eq([len(t) for t in sneak.float_tracks], [sneak.num_frames] * 4,
                    "multi-block float tracks have one value per frame")

    # Written and read back, SE and LE: same bindings, same values.
    _OUT_DIR.mkdir(parents=True, exist_ok=True)
    for label, ptr in (("SE", 8), ("LE", 4)):
        for name, anim in (("book", book), ("sneak", sneak)):
            out = str(_OUT_DIR / f"TEST_SKYRIM_FLOAT_TRACKS_{name}_{label}.hkx")
            anim_skyrim.write_skyrim_animation(out, anim, ptr_size=ptr)
            back = anim_skyrim.load_skyrim_animation(out)
            assert TT.is_eq(back.float_slot_indices, anim.float_slot_indices,
                            f"{name} {label}: slot binding kept")
            worst = max(abs(a - b) for t0, t1 in zip(anim.float_tracks, back.float_tracks)
                        for a, b in zip(t0, t1))
            assert TT.is_lt(worst, 0.001, f"{name} {label}: float values kept ({worst:.5f})")
            assert TT.is_eq(len(back.tracks), len(anim.tracks), f"{name} {label}: transform tracks kept")


def _root_track(anim):
    """The track bound to skeleton bone 0 (FO4's Root)."""
    return anim.tracks[anim.track_to_bone_indices.index(0)]


def TEST_FO4_REFERENCE_FRAME_ROUNDTRIP():
    """FO4 root motion (hkaDefaultAnimatedReferenceFrame) reads and writes back.

    One sample per frame: (x, y, z) the actor's travel from frame 0, w its turn about Z in
    radians, cumulative. The writer wrote all zeros, so every moving animation lost its
    motion. Vanilla: a run to idle (travels 116 units forward) and a full turn (-2 pi)."""
    import math
    _OUT_DIR.mkdir(parents=True, exist_ok=True)
    for fname, last in (("run_forward_to_idle.hkx", (0.0, 116.153, 0.0, 0.0)),
                        ("RifleIdleAltTurnAroundFull_01.hkx", (0.0, 0.0, 0.0, -2 * math.pi))):
        orig = anim_fo4.load_fo4_animation(str(_FO4_ANIM_DIR / fname))
        assert TT.is_eq(len(orig.root_motion), orig.num_frames, f"{fname} one sample per frame")
        assert TT.is_equiv(orig.root_motion[-1], last, f"{fname} last sample", e=0.01)

        out = str(_OUT_DIR / f"TEST_FO4_REFERENCE_FRAME_ROUNDTRIP_{fname}")
        anim_fo4.write_fo4_animation(out, orig)
        back = anim_fo4.load_fo4_animation(out)
        assert TT.is_eq(len(back.root_motion), len(orig.root_motion), f"{fname} samples written")
        worst = max(abs(a - b) for sa, sb in zip(orig.root_motion, back.root_motion)
                    for a, b in zip(sa, sb))
        assert TT.is_lt(worst, 1e-5, f"{fname} samples exact ({worst})")


def TEST_FO4_ROOT_MOTION_FOLD():
    """Root motion folds into the Root track for Blender and comes back out on export.

    Folded, Root itself travels and turns, as the actor does in game. Extracted again, the
    samples match the file's and Root is back to its static value."""
    import math
    for fname in ("run_forward_to_idle.hkx", "RifleIdleAltTurnAroundFull_01.hkx",
                  "Paired/PairedKill1HMShortShank_Lead.hkx"):
        orig = anim_fo4.load_fo4_animation(str(_FO4_ANIM_DIR / fname))
        anim = anim_fo4.load_fo4_animation(str(_FO4_ANIM_DIR / fname))
        assert TT.is_true(anim_fo4.fold_root_motion(anim), f"{fname} folded")
        assert TT.is_eq(anim.root_motion, [], f"{fname} samples moved onto Root")

        # Root on the last frame is the motion applied to the file's Root.
        x, y, z, w = orig.root_motion[-1]
        r = _root_track(orig).translations[-1]
        c, s = math.cos(w), math.sin(w)
        expect = [x + c * r[0] - s * r[1], y + s * r[0] + c * r[1], z + r[2]]
        assert TT.is_equiv(_root_track(anim).translations[-1], expect,
                           f"{fname} Root carries the motion", e=0.01)

        assert TT.is_true(anim_fo4.extract_root_motion(anim), f"{fname} extracted")
        worst = max(abs(a - b) for sa, sb in zip(orig.root_motion, anim.root_motion)
                    for a, b in zip(sa, sb))
        assert TT.is_lt(worst, 1e-3, f"{fname} samples come back ({worst})")
        worst = _max_track_diff(orig, anim)
        assert TT.is_lt(worst, 1e-3, f"{fname} Root comes back static ({worst})")


def TEST_FO4_ROOT_MOTION_NO_ROOT_TRACK():
    """An additive weapon animation has root-motion samples but no Root track. There's
    nothing to fold them into, so they stay as samples and are written back."""
    _OUT_DIR.mkdir(parents=True, exist_ok=True)
    fname = "WPNFireSingleAdditive.hkx"
    orig = anim_fo4.load_fo4_animation(str(_FO4_ANIM_DIR / fname))
    assert TT.is_true(any(abs(v) > 1e-4 for s in orig.root_motion for v in s), "it moves")
    anim = anim_fo4.load_fo4_animation(str(_FO4_ANIM_DIR / fname))
    assert TT.is_true(not anim_fo4.fold_root_motion(anim), "nothing to fold into")
    assert TT.is_eq(anim.root_motion, orig.root_motion, "samples kept")
    out = str(_OUT_DIR / f"TEST_FO4_ROOT_MOTION_NO_ROOT_TRACK_{fname}")
    anim_fo4.write_fo4_animation(out, anim)
    back = anim_fo4.load_fo4_animation(out)
    worst = max(abs(a - b) for sa, sb in zip(orig.root_motion, back.root_motion)
                for a, b in zip(sa, sb))
    assert TT.is_lt(worst, 1e-5, f"samples written back ({worst})")


def TEST_FO4_SYNC_OFFSET_ROUNDTRIP():
    """A paired animation's SyncAnimOffset (an hkSimpleLocalFrame root-level variant) reads
    as (x, y, z, yaw) and writes back. In the Lead file it equals Root's start; in the
    tackle victim's, Root is at the origin and the offset is 203 units away, turned 180."""
    import math
    _OUT_DIR.mkdir(parents=True, exist_ok=True)
    for fname, expect in (("PairedKill1HMShortShank_Lead.hkx", (3.17, 1.21, 0.0, 0.0)),
                          ("PairedKillH2HSlideTackle_Victim.hkx", (-0.78, 203.24, 0.0, math.pi))):
        orig = anim_fo4.load_fo4_animation(str(_FO4_ANIM_DIR / "Paired" / fname))
        so = orig.sync_offset
        assert TT.is_true(so is not None, f"{fname} has an offset")
        yaw_err = abs((so[3] - expect[3] + math.pi) % (2 * math.pi) - math.pi)
        assert TT.is_equiv(so[:3], expect[:3], f"{fname} offset position", e=0.01)
        assert TT.is_lt(yaw_err, 0.001, f"{fname} offset yaw ({so[3]})")

        out = str(_OUT_DIR / f"TEST_FO4_SYNC_OFFSET_ROUNDTRIP_{fname}")
        anim_fo4.write_fo4_animation(out, orig)
        back = anim_fo4.load_fo4_animation(out)
        assert TT.is_true(back.sync_offset is not None, f"{fname} offset written")
        assert TT.is_equiv(back.sync_offset, so, f"{fname} offset kept", e=1e-5)

    # An animation without one writes none.
    orig = anim_fo4.load_fo4_animation(str(_FO4_ANIM_DIR / "run_forward_to_idle.hkx"))
    assert TT.is_eq(orig.sync_offset, None, "unpaired animation has no offset")
    out = str(_OUT_DIR / "TEST_FO4_SYNC_OFFSET_ROUNDTRIP_none.hkx")
    anim_fo4.write_fo4_animation(out, orig)
    assert TT.is_eq(anim_fo4.load_fo4_animation(out).sync_offset, None, "none written")


def TEST_SPLINE_ROTATION_BITS():
    """Spline rotations are 40-bit or 48-bit. Import records which; export writes it, and
    48-bit is the more accurate."""
    _OUT_DIR.mkdir(parents=True, exist_ok=True)
    orig = anim_fo4.load_fo4_animation(str(_FO4_ANIM_DIR / "PoseA_Talk_L5.hkx"))
    assert TT.is_eq(orig.rot_quant, 1, "vanilla is 40-bit")
    errs = {}
    for quant in (1, 2):
        orig.rot_quant = quant
        out = str(_OUT_DIR / f"TEST_SPLINE_ROTATION_BITS_{quant}.hkx")
        anim_fo4.write_fo4_animation(out, orig)
        back = anim_fo4.load_fo4_animation(out)
        assert TT.is_eq(back.rot_quant, quant, f"rot_quant {quant} written")
        errs[quant] = _max_track_diff(orig, back)
    assert TT.is_lt(errs[2], errs[1], f"48-bit more accurate ({errs})")

    sk = anim_skyrim.load_skyrim_animation(str(_SKYRIM_DIR / "canine" / "dog_idle_spice_tail1.hkx"))
    assert TT.is_eq(sk.rot_quant, 1, "Skyrim vanilla is 40-bit")
    sk.rot_quant = 2
    out = str(_OUT_DIR / "TEST_SPLINE_ROTATION_BITS_skyrim.hkx")
    anim_skyrim.write_skyrim_animation(out, sk)
    assert TT.is_eq(anim_skyrim.load_skyrim_animation(out).rot_quant, 2, "Skyrim 48-bit written")


def TEST_40BIT_QUAT_ZERO():
    """Havok stores a zero component of a 40-bit rotation as 2047, so no rotation is
    2047, 2047, 2047 with w left out."""
    raw = (2047 | 2047 << 12 | 2047 << 24 | 3 << 36).to_bytes(5, "little")
    q, _ = anim_fo4._read_40bit_quat(raw, 0)
    assert TT.is_equiv(q, (0.0, 0.0, 0.0, 1.0), "no rotation read", e=1e-6)
    assert TT.is_eq(anim_fo4._write_40bit_quat([0.0, 0.0, 0.0, 1.0]), raw, "no rotation written")


def TEST_SKYRIM_REFERENCE_FRAME_ROUNDTRIP():
    """Skyrim keeps root motion in the behaviour project, except for dragon flight, whose
    HKX has a reference frame like FO4's. A vertical takeoff rises 2048 units. It reads,
    folds onto Root and back, and writes back, LE and SE (hk_2010 places the samples
    array at +0x34 or +0x38)."""
    _OUT_DIR.mkdir(parents=True, exist_ok=True)
    src = str(_SKYRIM_DIR / "dragon" / "mttakeoffvertical.hkx")
    orig = anim_skyrim.load_skyrim_animation(src)
    assert TT.is_eq(len(orig.root_motion), orig.num_frames, "one sample per frame")
    assert TT.is_equiv(orig.root_motion[-1], (0.0, 0.0, 2048.0, 0.0), "rises 2048 units", e=0.01)

    anim = anim_skyrim.load_skyrim_animation(src)
    assert TT.is_true(anim_fo4.fold_root_motion(anim), "folded onto NPC Root")
    assert TT.is_true(anim_fo4.extract_root_motion(anim), "extracted again")
    worst = max(abs(a - b) for sa, sb in zip(orig.root_motion, anim.root_motion)
                for a, b in zip(sa, sb))
    assert TT.is_lt(worst, 1e-3, f"samples come back ({worst})")

    for ptr_size, label in ((4, "LE"), (8, "SE")):
        out = str(_OUT_DIR / f"TEST_SKYRIM_REFERENCE_FRAME_ROUNDTRIP_{label}.hkx")
        anim_skyrim.write_skyrim_animation(out, anim, ptr_size=ptr_size)
        back = anim_skyrim.load_skyrim_animation(out)
        assert TT.is_eq(len(back.root_motion), len(orig.root_motion), f"{label} samples written")
        worst = max(abs(a - b) for sa, sb in zip(orig.root_motion, back.root_motion)
                    for a, b in zip(sa, sb))
        assert TT.is_lt(worst, 1e-3, f"{label} samples kept ({worst})")

    # An animation without root motion still writes none.
    tail = anim_skyrim.load_skyrim_animation(str(_SKYRIM_DIR / "canine" / "dog_idle_spice_tail1.hkx"))
    assert TT.is_eq(tail.root_motion, [], "no reference frame")
    out = str(_OUT_DIR / "TEST_SKYRIM_REFERENCE_FRAME_ROUNDTRIP_none.hkx")
    anim_skyrim.write_skyrim_animation(out, tail)
    assert TT.is_eq(anim_skyrim.load_skyrim_animation(out).root_motion, [], "none written")


ALL_TESTS = [
    TEST_FO4_REFERENCE_FRAME_ROUNDTRIP,
    TEST_SKYRIM_REFERENCE_FRAME_ROUNDTRIP,
    TEST_FO4_ROOT_MOTION_FOLD,
    TEST_FO4_ROOT_MOTION_NO_ROOT_TRACK,
    TEST_FO4_SYNC_OFFSET_ROUNDTRIP,
    TEST_SPLINE_ROTATION_BITS,
    TEST_40BIT_QUAT_ZERO,
    TEST_ANIM_BLOCK_OVERLAP,
    TEST_SKYRIM_FLOAT_TRACKS,
    TEST_READ_FO4_ANIM,
    TEST_FO4_ANIM_TRACKS,
    TEST_FO4_ANIM_ROUNDTRIP,
    TEST_FO4_ANIM_ADDITIVE_ROUNDTRIP,
    TEST_FO4_LOSSLESS_READ,
    TEST_FO4_LOSSLESS_ROUNDTRIP,
    TEST_SKYRIM_UNCOMPRESSED_ROUNDTRIP,
    TEST_FO4_ANIM_ROUNDTRIP_VARIETY,
    TEST_FO4_ANIM_QUATERNION_VALID,
    TEST_READ_SKYRIM_ANIM,
    TEST_SKYRIM_ANIM_TRACKS,
    TEST_SKYRIM_SKELETON,
    TEST_SKYRIM_SKELETON_XML,
    TEST_SKYRIM_TROLL_ANIM,
    TEST_SKYRIM_ANIM_ROUNDTRIP,
    TEST_SKYRIM_LE_STRUCT_LAYOUT,
    TEST_SKYRIM_HKX_DETECTION,
    TEST_READ_SKYRIMSE_ANIM,
    TEST_SKYRIMSE_SKELETON,
    TEST_SKYRIMSE_ANIM_TRACKS,
    TEST_SKYRIMSE_INTERLEAVED_READ,
    TEST_SKYRIMSE_ANIM_ROUNDTRIP,
    TEST_SKYRIMSE_HKX_BINARY_FORMAT,
    TEST_SKYRIMSE_ANIM_ROUNDTRIP_VARIETY,
]


def execute(testlist=None, stop_on_fail=True):
    tests = testlist or ALL_TESTS
    print(f"\n{'='*60}")
    print(f"  Running {len(tests)} animation test(s)")
    print(f"{'='*60}")
    for t in tests:
        execute_test(t, stop_on_fail=stop_on_fail)
    passed = sum(1 for v in executed_tests.values() if v == "PASSED")
    failed = sum(1 for v in executed_tests.values() if v == "FAILED")
    print(f"\n  Results: {passed} passed, {failed} failed\n")
    return failed


if __name__ == "__main__":
    logging.basicConfig()
    log.setLevel(logging.DEBUG)
    execute(stop_on_fail=True)
