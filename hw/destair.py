#!/usr/bin/env python3
"""Straighten router staircases and doglegs: destair.py in.kicad_pcb out.kicad_pcb

For each unbranched run of track (one net, layer and width, between pads, vias and junctions) a
stretch of several segments is replaced by at most two (one 45 degree diagonal and one straight)
when the result is no longer, stays within DEV of the old path, keeps the clearance to every other
net and makes no turn sharper than 45 degrees at either end. Run DRC afterwards.
"""
import math, sys, collections
import pcbnew

DEV, CLR, EDGE = 0.6, 0.152, 0.3
mm, M = pcbnew.FromMM, pcbnew.ToMM
b = pcbnew.LoadBoard(sys.argv[1])
vec = lambda p: pcbnew.VECTOR2I(mm(p[0]), mm(p[1]))
key = lambda v: (round(M(v.x), 4), round(M(v.y), 4))
tracks = [t for t in b.GetTracks() if t.Type() == pcbnew.PCB_TRACE_T]
vias = [(key(t.GetPosition()), M(t.GetWidth(pcbnew.F_Cu)) / 2, t.GetNetname()) for t in b.GetTracks()
        if t.Type() == pcbnew.PCB_VIA_T]
pads = [p for f in b.GetFootprints() for p in f.Pads()]
box = b.GetBoardEdgesBoundingBox()


def pdist(p, a, c):
    dx, dy = c[0] - a[0], c[1] - a[1]
    L2 = dx * dx + dy * dy
    u = 0 if L2 == 0 else max(0, min(1, ((p[0] - a[0]) * dx + (p[1] - a[1]) * dy) / L2))
    return math.hypot(p[0] - a[0] - u * dx, p[1] - a[1] - u * dy)


def sdist(a, c, d, e):
    def side(p, q, r):
        return (q[0] - p[0]) * (r[1] - p[1]) - (q[1] - p[1]) * (r[0] - p[0])
    if side(a, c, d) * side(a, c, e) < 0 and side(d, e, a) * side(d, e, c) < 0:
        return 0.0
    return min(pdist(a, d, e), pdist(c, d, e), pdist(d, a, c), pdist(e, a, c))


def turn(u, v):
    a = abs(math.degrees(math.atan2(u[0] * v[1] - u[1] * v[0], u[0] * v[0] + u[1] * v[1])))
    return a


sub = lambda p, q: (q[0] - p[0], q[1] - p[1])
# live segment list: [a, b, layer, width, net, object]
segs = [[key(t.GetStart()), key(t.GetEnd()), t.GetLayer(), M(t.GetWidth()), t.GetNetname(), t] for t in tracks]


def clear(a, c, s):
    lay, w, net = s[2], s[3], s[4]
    for p in (a, c):
        if not (M(box.GetLeft()) + EDGE + w / 2 < p[0] < M(box.GetRight()) - EDGE - w / 2 and
                M(box.GetTop()) + EDGE + w / 2 < p[1] < M(box.GetBottom()) - EDGE - w / 2):
            return False
    sg = pcbnew.SEG(vec(a), vec(c))
    for p in pads:
        if p.GetNetname() == net:
            continue
        if p.HasDrillSize() if hasattr(p, 'HasDrillSize') else False:
            pass
        if p.IsOnLayer(lay) or p.GetDrillSizeX() > 0:
            if p.GetEffectiveShape(lay).Collide(sg, mm(CLR + w / 2)):
                return False
    for v, r, n in vias:
        if n != net and pdist(v, a, c) < r + CLR + w / 2:
            return False
    for o in segs:
        if o[4] != net and o[2] == lay and sdist(a, c, o[0], o[1]) < CLR + (w + o[3]) / 2:
            return False
    return True


def octi(p, q):
    """the two 45-degree paths from p to q, as point lists"""
    dx, dy = q[0] - p[0], q[1] - p[1]
    d = min(abs(dx), abs(dy))
    if d < 1e-3 or abs(abs(dx) - abs(dy)) < 1e-3:
        return [[p, q]]
    dv = (math.copysign(d, dx), math.copysign(d, dy))
    return [[p, (round(p[0] + dv[0], 4), round(p[1] + dv[1], 4)), q],
            [p, (round(q[0] - dv[0], 4), round(q[1] - dv[1], 4)), q]]


def chains():
    ends = collections.defaultdict(list)
    for s in segs:
        ends[(s[2], s[4], s[0])].append(s)
        ends[(s[2], s[4], s[1])].append(s)

    def stop(s, p):
        if any(o[5].IsLocked() for o in ends[(s[2], s[4], p)]):
            return True             # hand-drawn copper stays as drawn
        if len(ends[(s[2], s[4], p)]) != 2 or ends[(s[2], s[4], p)][0][3] != ends[(s[2], s[4], p)][1][3]:
            return True
        if any(n == s[4] and math.dist(v, p) <= r for v, r, n in vias):
            return True
        if any(q.GetNetname() == s[4] and q.IsOnLayer(s[2]) and q.HitTest(vec(p)) for q in pads):
            return True
        return any(o[2] == s[2] and o[4] == s[4] and p not in (o[0], o[1]) and
                   pdist(p, o[0], o[1]) < (o[3] + s[3]) / 2 for o in segs
                   if o not in ends[(s[2], s[4], p)])
    seen = set()
    for s in segs:
        for start in (s[0], s[1]):
            if id(s) in seen or not stop(s, start):
                continue
            pts, chain, cur, p = [start], [], s, start
            while True:
                seen.add(id(cur))
                chain.append(cur)
                p = cur[1] if cur[0] == p else cur[0]
                pts.append(p)
                if stop(cur, p):
                    break
                cur = [o for o in ends[(cur[2], cur[4], p)] if o is not cur][0]
                if id(cur) in seen:
                    break
            if not any(o[5].IsLocked() for o in chain):
                yield pts, chain


removed = saved = 0
changed = True
while changed:
    changed = False
    for pts, chain in list(chains()):
        n = len(chain)
        for span in range(n, 1, -1):
            for i in range(0, n - span + 1):
                j = i + span
                p, q = pts[i], pts[j]
                old = sum(math.dist(pts[k], pts[k + 1]) for k in range(i, j))
                for path in octi(p, q):
                    if len(path) - 1 >= span:
                        continue
                    new = sum(math.dist(path[k], path[k + 1]) for k in range(len(path) - 1))
                    if new > old + 1e-3:
                        continue
                    if any(min(pdist(x, path[k], path[k + 1]) for k in range(len(path) - 1)) > DEV
                           for x in pts[i:j + 1]):
                        continue
                    if i > 0 and turn(sub(pts[i - 1], p), sub(path[0], path[1])) > 46:
                        continue
                    if j < n and turn(sub(path[-2], path[-1]), sub(q, pts[j + 1])) > 46:
                        continue
                    if not all(clear(path[k], path[k + 1], chain[i]) for k in range(len(path) - 1)):
                        continue
                    # a via or track end that joins the run part way along must still be on the new path
                    net, lay = chain[i][4], chain[i][2]
                    taps = [v for v, r, n in vias if n == net]
                    taps += [e for o in segs if o[4] == net and o[2] == lay and o not in chain[i:j] for e in o[:2]]
                    if any(min(pdist(t, pts[k], pts[k + 1]) for k in range(i, j)) < 0.1 and
                           min(pdist(t, path[k], path[k + 1]) for k in range(len(path) - 1)) > 0.01 for t in taps):
                        continue
                    for k in range(len(path) - 1):
                        s = chain[i + k]
                        s[0], s[1] = path[k], path[k + 1]
                        s[5].SetStart(vec(path[k]))
                        s[5].SetEnd(vec(path[k + 1]))
                    for s in chain[i + len(path) - 1:j]:
                        segs.remove(s)
                        b.RemoveNative(s[5])
                        removed += 1
                    saved += old - new
                    changed = True
                    break
                if changed:
                    break
            if changed:
                break
        if changed:
            break
pcbnew.ZONE_FILLER(b).Fill(b.Zones())
pcbnew.SaveBoard(sys.argv[2], b, True)
print('destair: %d segments removed, %.2f mm shorter' % (removed, saved))
