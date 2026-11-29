"""Ramer-Douglas-Peucker: a pen's path with the points it doesn't need
left out, so a stroke costs bytes for its shape, not for the mouse's
sampling rate."""


def _distance(p, a, b):
    (px, py), (ax, ay), (bx, by) = p, a, b
    dx, dy = bx - ax, by - ay
    if dx == 0 and dy == 0:
        return ((px - ax) ** 2 + (py - ay) ** 2) ** 0.5
    t = max(0.0, min(1.0, ((px - ax) * dx + (py - ay) * dy) / float(dx * dx + dy * dy)))
    cx, cy = ax + t * dx, ay + t * dy
    return ((px - cx) ** 2 + (py - cy) ** 2) ** 0.5


def simplify(points, tolerance=1.5):
    """The points that keep the path within `tolerance` units of the
    original, the first and last always kept. Repeats are dropped."""
    pts = []
    for p in points:
        if not pts or p != pts[-1]:
            pts.append(p)
    if len(pts) < 3:
        return pts
    keep = [False] * len(pts)
    keep[0] = keep[-1] = True
    stack = [(0, len(pts) - 1)]
    while stack:
        first, last = stack.pop()
        worst, at = 0.0, -1
        for i in range(first + 1, last):
            d = _distance(pts[i], pts[first], pts[last])
            if d > worst:
                worst, at = d, i
        if at >= 0 and worst > tolerance:
            keep[at] = True
            stack.append((first, at))
            stack.append((at, last))
    return [p for p, k in zip(pts, keep) if k]


def split(points, most):
    """A long path as several of at most `most` points, each starting
    where the last ended."""
    if len(points) <= most:
        return [points]
    out = []
    i = 0
    while i < len(points) - 1:
        out.append(points[i:i + most])
        i += most - 1
    return out
