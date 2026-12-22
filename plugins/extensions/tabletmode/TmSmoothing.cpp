/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "TmSmoothing.h"

#include <QtMath>

#include <algorithm>
#include <array>
#include <cmath>

namespace Tm {
namespace Smooth {

namespace {
using Bez = std::array<QPointF, 4>;

qreal pymod(qreal a, qreal m)
{
    return a - m * std::floor(a / m);
}

qreal dist(const QPointF &a, const QPointF &b)
{
    return std::hypot(a.x() - b.x(), a.y() - b.y());
}

QPointF unit(const QPointF &v)
{
    const qreal n = std::hypot(v.x(), v.y());
    return n > 0 ? QPointF(v.x() / n, v.y() / n) : QPointF(0, 0);
}

QPointF bez(const Bez &c, qreal t)
{
    const qreal u = 1.0 - t;
    const qreal a = u * u * u, b = 3 * u * u * t, cc = 3 * u * t * t, d = t * t * t;
    return QPointF(a * c[0].x() + b * c[1].x() + cc * c[2].x() + d * c[3].x(),
                   a * c[0].y() + b * c[1].y() + cc * c[2].y() + d * c[3].y());
}

Bez generate(const Pts &pts, const QVector<qreal> &u, const QPointF &t1, const QPointF &t2)
{
    const QPointF p0 = pts.first(), p3 = pts.last();
    qreal c00 = 0, c01 = 0, c11 = 0, x0 = 0, x1 = 0;
    const Bez flat = {p0, p0, p3, p3};
    for (int i = 0; i < pts.size(); ++i) {
        const qreal t = u[i];
        const qreal s = 1.0 - t;
        const qreal b1 = 3 * s * s * t, b2 = 3 * s * t * t;
        const QPointF a1(t1.x() * b1, t1.y() * b1);
        const QPointF a2(t2.x() * b2, t2.y() * b2);
        c00 += a1.x() * a1.x() + a1.y() * a1.y();
        c01 += a1.x() * a2.x() + a1.y() * a2.y();
        c11 += a2.x() * a2.x() + a2.y() * a2.y();
        const QPointF d = pts[i] - bez(flat, t);
        x0 += a1.x() * d.x() + a1.y() * d.y();
        x1 += a2.x() * d.x() + a2.y() * d.y();
    }
    const qreal det = c00 * c11 - c01 * c01;
    const qreal chord = dist(p0, p3);
    qreal al = 0, ar = 0;
    if (std::abs(det) > 1e-12) {
        al = (x0 * c11 - x1 * c01) / det;
        ar = (c00 * x1 - c01 * x0) / det;
    }
    const qreal length = arcs(pts).last();
    if (al < 1e-6 * chord || ar < 1e-6 * chord || al > length || ar > length) al = ar = chord / 3.0;
    al = qMax(al, 0.15 * chord);
    ar = qMax(ar, 0.15 * chord);
    return {p0, p0 + t1 * al, p3 + t2 * ar, p3};
}

qreal worst(const Pts &pts, const Bez &c, const QVector<qreal> &u, int *at)
{
    qreal w = 0;
    *at = pts.size() / 2;
    for (int i = 1; i < pts.size() - 1; ++i) {
        const qreal d = dist(bez(c, u[i]), pts[i]);
        if (d > w) {
            w = d;
            *at = i;
        }
    }
    return w;
}

qreal newton(const Bez &c, const QPointF &p, qreal t)
{
    const QPointF q = bez(c, t);
    const qreal u = 1.0 - t;
    qreal d1[2], d2[2];
    for (int k = 0; k < 2; ++k) {
        auto v = [&](int i) { return k == 0 ? c[i].x() : c[i].y(); };
        d1[k] = 3 * (u * u * (v(1) - v(0)) + 2 * u * t * (v(2) - v(1)) + t * t * (v(3) - v(2)));
        d2[k] = 6 * (u * (v(2) - 2 * v(1) + v(0)) + t * (v(3) - 2 * v(2) + v(1)));
    }
    const qreal num = (q.x() - p.x()) * d1[0] + (q.y() - p.y()) * d1[1];
    const qreal den = d1[0] * d1[0] + d1[1] * d1[1] + (q.x() - p.x()) * d2[0] + (q.y() - p.y()) * d2[1];
    return std::abs(den) < 1e-12 ? t : qBound(0.0, t - num / den, 1.0);
}

QVector<Bez> fitCurve(const Pts &pts, qreal tol, int reach)
{
    const int n = pts.size();
    if (n < 3) return {Bez{pts.first(), pts.first(), pts.last(), pts.last()}};
    reach = qMax(1, qMin(reach, n - 1));     // how far to look for the direction at an end or a joint
    QVector<QPair<int, Bez>> out;
    struct Todo {
        int a, b;
        QPointF t1, t2;
    };
    QVector<Todo> todo{{0, n - 1, unit(pts[reach] - pts[0]), unit(pts[n - 1 - reach] - pts[n - 1])}};
    while (!todo.isEmpty()) {
        const Todo td = todo.takeLast();
        const Pts seg = pts.mid(td.a, td.b - td.a + 1);
        if (seg.size() < 5) {
            const qreal third = dist(seg.first(), seg.last()) / 3.0;
            out.append({td.a, Bez{seg.first(), seg.first() + td.t1 * third, seg.last() + td.t2 * third, seg.last()}});
            continue;
        }
        const QVector<qreal> where = arcs(seg);
        QVector<qreal> u(seg.size(), 0.0);
        if (where.last() > 0) {
            for (int i = 0; i < seg.size(); ++i) u[i] = where[i] / where.last();
        }
        Bez curve = generate(seg, u, td.t1, td.t2);
        int at = 0;
        qreal w = worst(seg, curve, u, &at);
        int tries = 0;
        while (w > tol && w < 4 * tol && tries < 4) {
            for (int i = 0; i < seg.size(); ++i) u[i] = newton(curve, seg[i], u[i]);
            curve = generate(seg, u, td.t1, td.t2);
            w = worst(seg, curve, u, &at);
            ++tries;
        }
        if (w <= tol) {
            out.append({td.a, curve});
            continue;
        }
        const int m = qMax(td.a + 2, qMin(td.b - 2, td.a + at));
        const int k = qMax(1, qMin(reach, qMin(m - td.a, td.b - m)));
        const QPointF centre = unit(pts[m - k] - pts[m + k]);
        todo.append({td.a, m, td.t1, centre});
        todo.append({m, td.b, -centre, td.t2});
    }
    std::stable_sort(out.begin(), out.end(), [](const QPair<int, Bez> &x, const QPair<int, Bez> &y) { return x.first < y.first; });
    QVector<Bez> res;
    for (const auto &o : out) res.append(o.second);
    return res;
}

/// Gaussian elimination; false when the system has no single answer.
bool solve(QVector<QVector<qreal>> a, QVector<qreal> b, QVector<qreal> *out)
{
    const int n = b.size();
    QVector<QVector<qreal>> m(n);
    for (int i = 0; i < n; ++i) {
        m[i] = a[i];
        m[i].append(b[i]);
    }
    for (int i = 0; i < n; ++i) {
        int p = i;
        for (int r = i + 1; r < n; ++r) {
            if (std::abs(m[r][i]) > std::abs(m[p][i])) p = r;
        }
        if (std::abs(m[p][i]) < 1e-12) return false;
        std::swap(m[i], m[p]);
        for (int r = i + 1; r < n; ++r) {
            const qreal f = m[r][i] / m[i][i];
            for (int j = 0; j <= n; ++j) m[r][j] -= f * m[i][j];
        }
    }
    out->fill(0.0, n);
    for (int i = n - 1; i >= 0; --i) {
        qreal s = 0;
        for (int j = i + 1; j < n; ++j) s += m[i][j] * (*out)[j];
        (*out)[i] = (m[i][n] - s) / m[i][i];
    }
    return true;
}

bool circle(const Pts &seg, bool closed, qreal step, Pts *pts, qreal *miss)
{
    const int n = seg.size();
    qreal ox = 0, oy = 0;
    for (const QPointF &p : seg) {
        ox += p.x();
        oy += p.y();
    }
    ox /= n;
    oy /= n;
    QVector<std::array<qreal, 3>> rows;
    QVector<qreal> rhs;
    for (const QPointF &p : seg) {
        const qreal x = p.x() - ox, y = p.y() - oy;
        rows.append({x, y, 1.0});
        rhs.append(-(x * x + y * y));
    }
    QVector<QVector<qreal>> a(3, QVector<qreal>(3, 0.0));
    QVector<qreal> b(3, 0.0);
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            for (const auto &r : rows) a[i][j] += r[i] * r[j];
        }
        for (int k = 0; k < rows.size(); ++k) b[i] += rows[k][i] * rhs[k];
    }
    QVector<qreal> sol;
    if (!solve(a, b, &sol)) return false;
    qreal cx = -sol[0] / 2.0, cy = -sol[1] / 2.0;
    const qreal r2 = cx * cx + cy * cy - sol[2];
    if (r2 <= 0) return false;
    const qreal r = std::sqrt(r2);
    cx += ox;
    cy += oy;
    qreal mi = 0;
    for (const QPointF &p : seg) mi = qMax(mi, std::abs(std::hypot(p.x() - cx, p.y() - cy) - r));
    const qreal start = std::atan2(seg[0].y() - cy, seg[0].x() - cx);
    qreal sweep = 0, prev = start;
    for (int i = 1; i < n; ++i) {
        const qreal now = std::atan2(seg[i].y() - cy, seg[i].x() - cx);
        sweep += pymod(now - prev + M_PI, 2 * M_PI) - M_PI;
        prev = now;
    }
    if (closed && std::abs(sweep) > qDegreesToRadians(300.0)) sweep = std::copysign(2 * M_PI, sweep);
    const int k = qMax(8, int(std::abs(sweep) * r / step));
    pts->clear();
    for (int i = 0; i <= k; ++i) {
        pts->append(QPointF(cx + r * std::cos(start + sweep * i / k), cy + r * std::sin(start + sweep * i / k)));
    }
    *miss = mi;
    return true;
}

bool ellipse(const Pts &seg, qreal step, Pts *pts, qreal *miss)
{
    const int n = seg.size();
    qreal ox = 0, oy = 0;
    for (const QPointF &p : seg) {
        ox += p.x();
        oy += p.y();
    }
    ox /= n;
    oy /= n;
    qreal scale = 0;
    for (const QPointF &p : seg) scale = qMax(scale, qMax(std::abs(p.x() - ox), std::abs(p.y() - oy)));
    if (scale == 0) scale = 1.0;
    QVector<std::array<qreal, 5>> rows;
    for (const QPointF &p : seg) {
        const qreal x = (p.x() - ox) / scale, y = (p.y() - oy) / scale;
        rows.append({x * x, x * y, y * y, x, y});
    }
    QVector<QVector<qreal>> a(5, QVector<qreal>(5, 0.0));
    QVector<qreal> b(5, 0.0);
    for (int i = 0; i < 5; ++i) {
        for (int j = 0; j < 5; ++j) {
            for (const auto &r : rows) a[i][j] += r[i] * r[j];
        }
        for (const auto &r : rows) b[i] += r[i];
    }
    QVector<qreal> sol;
    if (!solve(a, b, &sol)) return false;
    const qreal A = sol[0], B = sol[1], C = sol[2], D = sol[3], E = sol[4];
    if (4 * A * C - B * B <= 0) return false;
    QVector<qreal> centre;
    if (!solve({{2 * A, B}, {B, 2 * C}}, {-D, -E}, &centre)) return false;
    const qreal cx = centre[0], cy = centre[1];
    const qreal value = -(A * cx * cx + B * cx * cy + C * cy * cy + D * cx + E * cy - 1.0);
    const qreal turn = 0.5 * std::atan2(B, A - C);
    const qreal co = std::cos(turn), si = std::sin(turn);
    const qreal l1 = A * co * co + B * co * si + C * si * si;
    const qreal l2 = A * si * si - B * co * si + C * co * co;
    if (l1 == 0 || l2 == 0 || value / l1 <= 0 || value / l2 <= 0) return false;
    const qreal ra = std::sqrt(value / l1), rb = std::sqrt(value / l2);
    auto local = [&](const QPointF &p) {
        const qreal x = (p.x() - ox) / scale - cx, y = (p.y() - oy) / scale - cy;
        return std::atan2((-x * si + y * co) / rb, (x * co + y * si) / ra);
    };
    auto at = [&](qreal t) {
        const qreal u = ra * std::cos(t), v = rb * std::sin(t);
        return QPointF(ox + scale * (cx + u * co - v * si), oy + scale * (cy + u * si + v * co));
    };
    const qreal start = local(seg[0]);
    qreal sweep = 0, prev = start;
    for (int i = 1; i < n; ++i) {
        const qreal now = local(seg[i]);
        sweep += pymod(now - prev + M_PI, 2 * M_PI) - M_PI;
        prev = now;
    }
    sweep = std::copysign(2 * M_PI, sweep);
    const int k = qMax(36, int(M_PI * (ra + rb) * scale / step));
    pts->clear();
    for (int i = 0; i <= k; ++i) pts->append(at(start + sweep * i / k));
    qreal mi = 0;
    for (const QPointF &p : seg) {
        qreal best = 1e18;
        for (const QPointF &q : *pts) best = qMin(best, dist(p, q));
        mi = qMax(mi, best);
    }
    *miss = mi;
    return true;
}
}

qreal tolerance(qreal strength)
{
    return 1.5 + 0.14 * strength * strength;
}

QVector<qreal> arcs(const Pts &pts)
{
    QVector<qreal> out{0.0};
    for (int i = 1; i < pts.size(); ++i) out.append(out.last() + dist(pts[i - 1], pts[i]));
    return out;
}

Pts resample(const Pts &pts, qreal step)
{
    if (pts.size() < 2) return pts;
    const QVector<qreal> where = arcs(pts);
    const qreal total = where.last();
    if (total <= 0) return {pts.first()};
    const int n = qMax(1, int(std::lround(total / step)));
    Pts out;
    int i = 0;
    for (int k = 0; k <= n; ++k) {
        const qreal s = total * k / n;
        while (i < pts.size() - 2 && where[i + 1] < s) ++i;
        const qreal seg = where[i + 1] - where[i];
        const qreal t = seg <= 0 ? 0.0 : (s - where[i]) / seg;
        out.append(QPointF(pts[i].x() + (pts[i + 1].x() - pts[i].x()) * t, pts[i].y() + (pts[i + 1].y() - pts[i].y()) * t));
    }
    return out;
}

Pts gauss(const Pts &seg, qreal sigma)
{
    const int n = seg.size();
    if (n < 3 || sigma < 0.3) return seg;
    const int half = qMin(int(3 * sigma) + 1, 4 * n);
    QVector<qreal> weights;
    for (int k = 0; k <= half; ++k) weights.append(std::exp(-0.5 * std::pow(k / sigma, 2)));
    qreal total = weights[0];
    for (int k = 1; k <= half; ++k) total += 2 * weights[k];
    const QPointF first = seg.first(), last = seg.last();
    Pts ext;
    for (int i = -half; i < n + half; ++i) {
        if (i < 0) {
            const QPointF p = seg[qMin(n - 1, -i)];
            ext.append(2 * first - p);
        } else if (i >= n) {
            const QPointF p = seg[qMax(0, 2 * (n - 1) - i)];
            ext.append(2 * last - p);
        } else {
            ext.append(seg[i]);
        }
    }
    QVector<qreal> kernel;
    for (int k = -half; k <= half; ++k) kernel.append(weights[std::abs(k)] / total);
    const int width = 2 * half + 1;
    Pts out{first};
    for (int i = 1; i < n - 1; ++i) {
        qreal x = 0, y = 0;
        for (int j = 0; j < width; ++j) {
            x += kernel[j] * ext[i + j].x();
            y += kernel[j] * ext[i + j].y();
        }
        out.append(QPointF(x, y));
    }
    out.append(last);
    return out;
}

QVector<int> cornerIndices(const Pts &pts, qreal step, qreal sharp, qreal px)
{
    const int n = pts.size();
    if (sharp <= 0 || n < 5) return {};
    const qreal need = 180.0 - sharp;
    const Pts soft = gauss(pts, 3.0 * px / step);
    const int shortK = qMax(2, int(std::lround(14.0 * px / step)));
    const int longK = qMax(shortK + 2, int(std::lround(36.0 * px / step)));
    QVector<qreal> sx{0.0}, sy{0.0};
    for (const QPointF &p : soft) {
        sx.append(sx.last() + p.x());
        sy.append(sy.last() + p.y());
    }
    auto turn = [&](int i, int k) -> qreal {
        k = qMin(k, qMin(i, n - 1 - i));
        if (k < 1) return 0.0;
        const qreal x = soft[i].x(), y = soft[i].y();
        const qreal ax = x - (sx[i] - sx[i - k]) / k, ay = y - (sy[i] - sy[i - k]) / k;
        const qreal bx = (sx[i + k + 1] - sx[i + 1]) / k - x, by = (sy[i + k + 1] - sy[i + 1]) / k - y;
        const qreal na = std::hypot(ax, ay), nb = std::hypot(bx, by);
        if (na <= 0 || nb <= 0) return 0.0;
        return qRadiansToDegrees(std::acos(qBound(-1.0, (ax * bx + ay * by) / (na * nb), 1.0)));
    };
    QVector<QPair<int, qreal>> found;
    for (int i = shortK; i < n - shortK; ++i) {
        const qreal a = turn(i, shortK);
        if (a < need) continue;
        const qreal b = turn(i, longK);
        if (b >= 0.8 * need && a >= 0.6 * b) found.append({i, a + b});
    }
    QVector<int> out;
    QVector<QPair<int, qreal>> group;
    auto best = [](const QVector<QPair<int, qreal>> &g) {
        int bi = g.first().first;
        qreal bs = g.first().second;
        for (const auto &x : g) {
            if (x.second > bs) {
                bs = x.second;
                bi = x.first;
            }
        }
        return bi;
    };
    for (const auto &f : found) {
        if (!group.isEmpty() && f.first - group.last().first > shortK) {
            out.append(best(group));
            group.clear();
        }
        group.append(f);
    }
    if (!group.isEmpty()) out.append(best(group));
    return out;
}

Pts cleanCurve(const Pts &seg, qreal step, qreal strength, qreal px)
{
    const qreal length = arcs(seg).last();
    const qreal tol = qMax(1.5 * px, qMin(tolerance(strength) * px, 0.06 * length));
    const Pts soft = gauss(seg, qMin(1.5 * tol, 16.0 * px) / step);
    Pts out{soft.first()};
    const int reach = qMax(4, qMin(int(2.0 * tol / step), int(soft.size()) / 8));
    for (const Bez &c : fitCurve(soft, tol, reach)) {
        const qreal size = dist(c[0], c[1]) + dist(c[1], c[2]) + dist(c[2], c[3]);
        const int k = qMax(2, int(size / step));
        for (int i = 1; i <= k; ++i) out.append(bez(c, i / qreal(k)));
    }
    return out;
}

Pts snapShape(const Pts &seg, qreal step, qreal strength, qreal px, bool closed, bool whole)
{
    const qreal length = arcs(seg).last();
    const qreal chord = dist(seg.first(), seg.last());
    const qreal tol = qMin(qMax((4.0 + 1.5 * strength) * px, 0.035 * length), 0.12 * length);
    if (chord > 0 && length <= 1.35 * chord) {
        const qreal ax = seg.first().x(), ay = seg.first().y();
        const qreal dx = (seg.last().x() - ax) / chord, dy = (seg.last().y() - ay) / chord;
        qreal off = 0;
        for (const QPointF &p : seg) off = qMax(off, std::abs((p.x() - ax) * dy - (p.y() - ay) * dx));
        if (off <= qMin(tol, 0.08 * chord)) return {seg.first(), seg.last()};
    }
    Pts circ;
    qreal circMiss = 0;
    const bool hasCircle = circle(seg, closed && whole, step, &circ, &circMiss);
    if (closed && whole) {
        Pts oval;
        qreal ovalMiss = 0;
        if (ellipse(seg, step, &oval, &ovalMiss) && ovalMiss <= 1.5 * tol) {
            if (hasCircle && circMiss <= qMin(tol, 1.3 * ovalMiss)) return circ;     // it really is round
            return oval;
        }
    }
    if (hasCircle && circMiss <= tol) return circ;
    return cleanCurve(seg, step, strength, px);
}

QVector<Tidied> tidy(const Pts &raw, qreal strength, qreal sharp, qreal px)
{
    const QVector<qreal> drawn = arcs(raw);
    const qreal total = raw.isEmpty() ? 0.0 : drawn.last();
    QVector<Tidied> out;
    if (strength <= 0 || raw.size() < 3 || total < 8 * px) {
        for (int i = 0; i < raw.size(); ++i) out.append({raw[i].x(), raw[i].y(), drawn[i]});
        return out;
    }
    const qreal step = qMax(2.0 * px, total / 500.0);
    Pts even = resample(raw, step);
    const qreal real = total / (even.size() - 1);
    QVector<int> cuts{0};
    cuts += cornerIndices(even, real, sharp, px);
    cuts.append(even.size() - 1);
    const qreal gap = dist(raw.first(), raw.last());
    const bool closed = total > 100 * px && gap <= qMax(30 * px, 0.12 * total);
    const bool ring = total > 100 * px && gap <= qMax(25 * px, 0.06 * total) && cuts.size() == 2;
    if (ring || (closed && cuts.size() > 2)) {          // close the gap between the two ends
        const QPointF mid = (even.first() + even.last()) / 2.0;
        even.first() = mid;
        even.last() = mid;
    }
    for (int c = 0; c + 1 < cuts.size(); ++c) {
        const int a = cuts[c], b = cuts[c + 1];
        const Pts seg = even.mid(a, b - a + 1);
        const qreal length = arcs(seg).last();
        Pts fresh = (seg.size() < 3 || length <= 0) ? seg : snapShape(seg, real, strength, px, closed, cuts.size() == 2);
        fresh = resample(fresh, 3.0 * px);
        const QVector<qreal> where = arcs(fresh);
        const qreal s0 = a * real, s1 = b * real;
        const qreal size = where.last() != 0 ? where.last() : 1.0;
        const int first = out.isEmpty() ? 0 : 1;
        for (int i = first; i < fresh.size(); ++i) {
            out.append({fresh[i].x(), fresh[i].y(), s0 + (s1 - s0) * where[i] / size});
        }
    }
    return out;
}

}
}
