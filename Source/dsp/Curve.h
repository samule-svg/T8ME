// T8ME - a drawable curve over one cycle: points, steps (two points at the same x) and bends
#pragma once

#include "DspUtils.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <vector>

namespace t8me
{
struct CurvePoint
{
    float x = 0.0f, y = 0.0f;
    float bend = 0.0f; // shape of the segment that starts here, -1..1 (0 = straight)
};

// Bend: t^(2^(3*bend)), mirrored for negative bends. A bend of 1/3 is an exact parabola, which on the
// time curve is a tape stop with a constant deceleration.
inline double bendExponent (double bend) noexcept { return std::exp2 (3.0 * std::abs (bend)); }
inline double bendShape (double t, double bend, double exponent) noexcept
{
    if (sameValue (bend, 0.0))
        return t;
    return bend > 0.0 ? std::pow (t, exponent) : 1.0 - std::pow (1.0 - t, exponent);
}

// Always valid: at least two points, the first at x = 0, the last at x = 1, x never decreasing, all in 0..1.
struct Curve
{
    static constexpr int kMaxPoints = 128;
    int n = 2;
    std::array<CurvePoint, (size_t) kMaxPoints> p {};

    Curve() { p[1].x = 1.0f; }

    static Curve flat (float y)
    {
        Curve c;
        c.p[0].y = c.p[1].y = clampT (y, 0.0f, 1.0f);
        return c;
    }

    // From a list of points: repaired into a valid curve whatever is in it
    static Curve from (const CurvePoint* pts, int count)
    {
        Curve c;
        c.n = 0;
        for (int i = 0; i < count && c.n < kMaxPoints; ++i)
            c.p[(size_t) c.n++] = pts[i];
        c.repair();
        return c;
    }

    void repair()
    {
        n = clampT (n, 0, kMaxPoints);
        auto finite = [] (float v, float lo, float hi) { return std::isfinite (v) ? clampT (v, lo, hi) : 0.0f; };
        for (int i = 0; i < n; ++i)
        {
            auto& q = p[(size_t) i];
            q.x = finite (q.x, 0.0f, 1.0f);
            q.y = finite (q.y, 0.0f, 1.0f);
            q.bend = finite (q.bend, -1.0f, 1.0f);
        }
        while (n < 2)
        {
            const float y = n > 0 ? p[0].y : 0.0f;
            p[(size_t) n++] = { 1.0f, y, 0.0f };
        }
        for (int i = 1; i < n; ++i)
            p[(size_t) i].x = std::max (p[(size_t) i].x, p[(size_t) i - 1].x);
        p[0].x = 0.0f;
        p[(size_t) n - 1].x = 1.0f;
    }

    // Segment holding x: at a step this is the segment to the right of it
    int segmentAt (double x) const noexcept
    {
        int lo = 0, hi = n - 1;
        while (hi - lo > 1)
        {
            const int mid = (lo + hi) / 2;
            if ((double) p[(size_t) mid].x <= x) lo = mid; else hi = mid;
        }
        return lo;
    }

    double valueIn (int seg, double x, double exponent) const noexcept
    {
        const auto& a = p[(size_t) seg];
        const auto& b = p[(size_t) seg + 1];
        const double w = (double) b.x - (double) a.x;
        if (w <= 0.0)
            return b.y;
        if (sameValue (a.y, b.y))
            return a.y;
        const double t = clampT ((x - (double) a.x) / w, 0.0, 1.0);
        return (double) a.y + ((double) b.y - (double) a.y) * bendShape (t, a.bend, exponent);
    }

    double eval (double x) const noexcept
    {
        const int s = segmentAt (x);
        return valueIn (s, x, bendExponent (p[(size_t) s].bend));
    }

    // Value just before x: differs from eval (x) only at a step
    double evalBefore (double x) const noexcept
    {
        for (int i = n - 2; i >= 0; --i)
            if ((double) p[(size_t) i].x < x)
                return valueIn (i, x, bendExponent (p[(size_t) i].bend));
        return p[0].y;
    }

    // ---- editing (used by the curve editor)
    int addPoint (float x, float y)
    {
        if (n >= kMaxPoints)
            return -1;
        x = clampT (x, 0.0f, 1.0f);
        int at = 1;
        while (at < n - 1 && p[(size_t) at].x <= x)
            ++at;
        for (int i = n; i > at; --i)
            p[(size_t) i] = p[(size_t) i - 1];
        p[(size_t) at] = { x, clampT (y, 0.0f, 1.0f), 0.0f };
        ++n;
        return at;
    }

    bool removePoint (int i) // the two ends stay
    {
        if (i <= 0 || i >= n - 1)
            return false;
        for (int k = i; k < n - 1; ++k)
            p[(size_t) k] = p[(size_t) k + 1];
        --n;
        return true;
    }

    void movePoint (int i, float x, float y)
    {
        if (i < 0 || i >= n)
            return;
        auto& q = p[(size_t) i];
        q.y = clampT (y, 0.0f, 1.0f);
        if (i > 0 && i < n - 1)
            q.x = clampT (x, p[(size_t) i - 1].x, p[(size_t) i + 1].x);
    }

    // Draw mode: the range x0..x1 becomes a flat step at y, everything outside it is unchanged
    bool paintStep (float x0, float x1, float y)
    {
        x0 = clampT (x0, 0.0f, 1.0f);
        x1 = clampT (x1, 0.0f, 1.0f);
        y = clampT (y, 0.0f, 1.0f);
        if (x1 - x0 < 1.0e-4f)
            return false;
        const CurvePoint step[2] = { { x0, y, 0.0f }, { x1, y, 0.0f } };
        return replaceRange (x0, x1, step, 2);
    }

    // Freehand: ys[first..last] are the heights drawn over columns first..last out of 'count' columns spread over
    // the cycle. On the time curve the slope is the speed, so a shaky hand would be heard as a wobbling pitch:
    // the line is smoothed and reduced to as few straight pieces as it needs. Near-vertical strokes become jumps.
    static constexpr int kColumns = 513;
    static constexpr float kJumpSlope = 8.0f, kJumpHeight = 0.04f;
    bool paintStroke (const float* ys, int count, int first, int last)
    {
        first = clampT (first, 0, count - 1);
        last = clampT (last, 0, count - 1);
        if (last <= first)
            return false;
        const float scale = 1.0f / (float) (count - 1);
        auto xOf = [scale] (int column) { return (float) column * scale; };
        const float x0 = xOf (first), x1 = last == count - 1 ? 1.0f : xOf (last);
        const int m = last - first + 1;
        std::vector<float> v ((size_t) m);
        for (int i = 0; i < m; ++i)
            v[(size_t) i] = std::isfinite (ys[first + i]) ? clampT (ys[first + i], 0.0f, 1.0f) : 0.0f;
        // Ends that nearly meet the rest of the curve are joined to it
        if (x0 > 0.0f && std::abs (v.front() - (float) evalBefore (x0)) < 0.015f) v.front() = (float) evalBefore (x0);
        if (x1 < 1.0f && std::abs (v.back() - (float) eval (x1)) < 0.015f)        v.back() = (float) eval (x1);

        // As few points as stay within the tolerance; a busy line gets a coarser one until it fits
        const bool whole = m == count;
        for (float coarse = 1.0f; coarse < (whole ? 200.0f : 8.0f); coarse *= 1.5f)
        {
            const auto pts = fitStroke (v, first, scale, 0.0045f * coarse, kJumpHeight * coarse);
            if (replaceRange (x0, x1, pts.data(), (int) pts.size()))
                return true;
        }
        if (whole)
            return false;
        // The rest of the curve is full of points: simplify all of it, so there is always room to draw
        std::vector<float> all ((size_t) count);
        for (int i = 0; i < count; ++i)
            all[(size_t) i] = i >= first && i <= last ? v[(size_t) (i - first)] : (float) eval (xOf (i));
        return paintStroke (all.data(), count, 0, count - 1);
    }

private:
    static std::vector<CurvePoint> fitStroke (const std::vector<float>& v, int first, float scale, float tolerance, float jumpHeight)
    {
        const int m = (int) v.size();
        auto xOf = [scale, first] (int i) { return std::min (1.0f, (float) (first + i) * scale); };
        struct Piece { int from, to; };   // smooth parts, with a jump between one and the next
        std::vector<Piece> pieces { { 0, m - 1 } };
        auto slope = [&] (int k) { return (v[(size_t) k + 1] - v[(size_t) k]) / scale; };
        for (int i = 0; i < m - 1;)
        {
            auto steep = [&] (int k) { return slope (k) > kJumpSlope ? 1 : slope (k) < -kJumpSlope ? -1 : 0; };
            const int way = steep (i);
            int e = i + 1;
            while (way != 0 && e < m - 1 && steep (e) == way) ++e;
            if (way != 0 && std::abs (v[(size_t) e] - v[(size_t) i]) >= jumpHeight)
            {
                // the pen seldom starts or stops exactly on a column: take in the less steep bit on either side
                int from = i;
                if (from > pieces.back().from && slope (from - 1) * (float) way > 2.0f) --from;
                if (e < m - 1 && slope (e) * (float) way > 2.0f) ++e;
                pieces.back().to = from;
                pieces.push_back ({ e, m - 1 });
            }
            i = e;
        }

        // A symmetric window that shrinks at the ends: straight lines and end points stay exactly where they are
        constexpr int radius = 8;
        std::vector<float> smooth (v);
        for (const auto& q : pieces)
            for (int i = q.from; i <= q.to; ++i)
            {
                const int r = std::min (radius, std::min (i - q.from, q.to - i));
                float sum = 0.0f, weight = 0.0f;
                for (int k = -r; k <= r; ++k)
                {
                    const float w = (float) (r + 1 - std::abs (k));
                    sum += w * v[(size_t) (i + k)];
                    weight += w;
                }
                smooth[(size_t) i] = sum / weight;
            }

        std::vector<CurvePoint> pts;
        for (size_t q = 0; q < pieces.size(); ++q)
        {
            if (q > 0)
            {
                const float x = 0.5f * (xOf (pieces[q - 1].to) + xOf (pieces[q].from));
                pts.push_back ({ x, smooth[(size_t) pieces[q - 1].to], 0.0f });
                pts.push_back ({ x, smooth[(size_t) pieces[q].from], 0.0f });
            }
            int from = pieces[q].from;
            pts.push_back ({ xOf (from), smooth[(size_t) from], 0.0f });
            std::vector<int> ends { pieces[q].to };
            while (! ends.empty())
            {
                const int to = ends.back();
                int worst = -1;
                float error = tolerance;
                for (int i = from + 1; i < to; ++i)
                {
                    const float t = (float) (i - from) / (float) (to - from);
                    const float d = std::abs (smooth[(size_t) i] - (smooth[(size_t) from] + t * (smooth[(size_t) to] - smooth[(size_t) from])));
                    if (d > error) { error = d; worst = i; }
                }
                if (worst >= 0) { ends.push_back (worst); continue; }
                if (to > from) pts.push_back ({ xOf (to), smooth[(size_t) to], 0.0f });
                from = to;
                ends.pop_back();
            }
        }

        // Nobody draws a line 1 % off level on purpose, but it would be heard as slightly out of tune: make it level.
        // The very last point stays (it may join the rest of the curve), and so does NOW.
        for (size_t i = 0; i + 1 < pts.size(); ++i)
        {
            auto &a = pts[i], &b = pts[i + 1];
            const float dx = b.x - a.x, dy = std::abs (b.y - a.y);
            if (dx > 0.02f && dy < 0.01f && dy < 0.04f * dx)
            {
                if (i + 2 == pts.size() || sameValue (b.y, 0.0f)) a.y = b.y;
                else                                              b.y = a.y;
            }
        }
        return pts;
    }

    // Everything from x0 to x1 becomes 'mid'; outside it nothing changes. False (and no change) if there are too many points.
    bool replaceRange (float x0, float x1, const CurvePoint* mid, int count)
    {
        std::vector<CurvePoint> out;
        out.reserve ((size_t) (n + count + 4));
        for (int i = 0; i < n && p[(size_t) i].x < x0; ++i)
            out.push_back (p[(size_t) i]);
        if (x0 > 0.0f)
            out.push_back ({ x0, (float) evalBefore (x0), 0.0f });
        // A bent segment cut in the middle keeps its ends; what is left of it becomes straight
        if (out.size() >= 2 && segmentAt (x0) == (int) out.size() - 2)
            out[out.size() - 2].bend = 0.0f;
        out.insert (out.end(), mid, mid + count);
        if (x1 < 1.0f)
        {
            out.push_back ({ x1, (float) eval (x1), 0.0f });
            const int seg = segmentAt (x1);
            if (sameValue (p[(size_t) seg].x, x1))
                out.back().bend = p[(size_t) seg].bend;
            for (int i = seg + 1; i < n; ++i)
                out.push_back (p[(size_t) i]);
        }
        // Drop points that no longer change anything (repeated points, middles of flat runs)
        size_t k = 0;
        for (size_t i = 0; i < out.size(); ++i)
        {
            const auto q = out[i];
            if (k > 0 && sameValue (out[k - 1].x, q.x) && sameValue (out[k - 1].y, q.y))
            {
                out[k - 1].bend = q.bend;
                continue;
            }
            if (k > 1 && sameValue (out[k - 1].y, q.y) && sameValue (out[k - 2].y, q.y))
                --k;
            else if (k > 1 && sameValue (out[k - 1].x, q.x) && sameValue (out[k - 2].x, q.x))
                --k;
            out[k++] = q;
        }
        if (k > (size_t) kMaxPoints)
            return false;
        n = (int) k;
        std::copy (out.begin(), out.begin() + (std::ptrdiff_t) k, p.begin());
        repair();
        return true;
    }

public:
    bool operator== (const Curve& o) const noexcept
    {
        if (n != o.n) return false;
        for (size_t i = 0; i < (size_t) n; ++i)
            if (! sameValue (p[i].x, o.p[i].x) || ! sameValue (p[i].y, o.p[i].y) || ! sameValue (p[i].bend, o.p[i].bend))
                return false;
        return true;
    }
    bool operator!= (const Curve& o) const noexcept { return ! (*this == o); }
};

// Reads a curve sample by sample, remembering the segment so the bend isn't recomputed
class CurveReader
{
public:
    void invalidate() noexcept { seg = -1; }
    double eval (const Curve& c, double x) noexcept
    {
        const int s = c.segmentAt (x);
        if (s != seg)
        {
            seg = s;
            exponent = bendExponent (c.p[(size_t) s].bend);
        }
        return c.valueIn (s, x, exponent);
    }

private:
    int seg = -1;
    double exponent = 1.0;
};
} // namespace t8me
