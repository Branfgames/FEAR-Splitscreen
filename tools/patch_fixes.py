"""Fixes for latent bugs in the 1.08 game code that show up when built with MSVC 14.x.

Usage: python -I patch_fixes.py <source tree> [--root-cause-only]
"""
import os
import sys

D = 'Game/ObjectDLL/'

# SetupNMLinkEdges returns early for a link attached to only one poly and leaves these vectors
# uninitialised. With zeros, RayIntersectLineSegment sees a zero-length ray and fails cleanly, so
# pathing falls back to the edge midpoint. Found as a hang on Performance_Combat (door link 17).
ROOT_CAUSE = [
    (D + 'AINavMeshLinkAbstract.cpp',
     '\tm_fLinkDistXZ = 0.f;\n\tm_fEntryOffsetDistA = 0.f;',
     '\tm_fLinkDistXZ = 0.f;\n'
     '\tm_vLinkEdgeA0.Init();\n'
     '\tm_vLinkEdgeA1.Init();\n'
     '\tm_vLinkEdgeB0.Init();\n'
     '\tm_vLinkEdgeB1.Init();\n'
     '\tm_vMidPtLinkEdgeA.Init();\n'
     '\tm_vMidPtLinkEdgeB.Init();\n'
     '\tm_vLinkDirXZ.Init();\n'
     '\tm_fEntryOffsetDistA = 0.f;'),
]
# Safety net: every comparison with NaN is false, so "f >= stored" re-opened nodes forever and
# froze the game. Written this way round, a NaN cost is rejected. Identical for normal numbers.
SAFETY_NET = [
    (D + 'AIAStarMachine.cpp',
     '\t\t\tif( f >= pAStarNodeNeighbor->fFitness*(1. - fPathingEpsilon) )',
     '\t\t\tif( !( f < pAStarNodeNeighbor->fFitness*(1. - fPathingEpsilon) ) )'),
]

edits = ROOT_CAUSE + ([] if '--root-cause-only' in sys.argv else SAFETY_NET)
for rel, old, new in edits:
    path = os.path.join(sys.argv[1], rel)
    with open(path, 'rb') as f:
        data = f.read()
    nl = b'\r\n' if b'\r\n' in data else b'\n'
    o, n = [s.encode('latin-1').replace(b'\n', nl) for s in (old, new)]
    if data.count(n) == 1:
        print('already', rel)
        continue
    if data.count(o) != 1:
        raise SystemExit('%s: %d matches for %r' % (rel, data.count(o), old[:60]))
    with open(path, 'wb') as f:
        f.write(data.replace(o, n))
    print('patched', rel)
