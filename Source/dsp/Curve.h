// T8ME - a drawable curve over one cycle: points, steps (two points at the same x) and bends
#pragma once

#include "DspUtils.h"
#include <array>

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
        std::array<CurvePoint, (size_t) kMaxPoints + 6> out {};
        int m = 0;
        for (int i = 0; i < n && p[(size_t) i].x < x0; ++i)
            out[(size_t) m++] = p[(size_t) i];
        if (x0 > 0.0f)
            out[(size_t) m++] = { x0, (float) evalBefore (x0), 0.0f };
        // A bent segment cut in the middle keeps its ends; what is left of it becomes straight
        if (m >= 2 && segmentAt (x0) == m - 2)
            out[(size_t) m - 2].bend = 0.0f;
        out[(size_t) m++] = { x0, y, 0.0f };
        out[(size_t) m++] = { x1, y, 0.0f };
        if (x1 < 1.0f)
        {
            out[(size_t) m++] = { x1, (float) eval (x1), 0.0f };
            const int seg = segmentAt (x1);
            if (sameValue (p[(size_t) seg].x, x1))
                out[(size_t) m - 1].bend = p[(size_t) seg].bend;
            for (int i = seg + 1; i < n && m < (int) out.size(); ++i)
                out[(size_t) m++] = p[(size_t) i];
        }
        // Drop points that no longer change anything (repeated points, middles of flat runs)
        int k = 0;
        for (int i = 0; i < m; ++i)
        {
            const auto& q = out[(size_t) i];
            if (k > 0 && sameValue (out[(size_t) k - 1].x, q.x) && sameValue (out[(size_t) k - 1].y, q.y))
            {
                out[(size_t) k - 1].bend = q.bend;
                continue;
            }
            if (k > 1 && sameValue (out[(size_t) k - 1].y, q.y) && sameValue (out[(size_t) k - 2].y, q.y))
                --k;
            else if (k > 1 && sameValue (out[(size_t) k - 1].x, q.x) && sameValue (out[(size_t) k - 2].x, q.x))
                --k;
            out[(size_t) k++] = q;
        }
        if (k > kMaxPoints)
            return false;
        n = k;
        std::copy (out.begin(), out.begin() + k, p.begin());
        repair();
        return true;
    }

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
