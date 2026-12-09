#pragma once
// Playability checker for the AI Level Builder mod.
// Approximate cube physics. No Geode dependency, so it can be unit-tested anywhere.
//
// It tries every possible moment to press "jump" and looks for a path to the end.
// "Passable" means a path exists in this model. Real Geometry Dash can differ a little.
//
// What the model knows:
//   blocks, spikes, orbs (yellow/pink/red), pads (yellow/pink/red), speed portals,
//   45-degree slopes (id 289, name "slope") in all 4 rotations,
//   any other solid / hazard / decoration object given as idNNN (approximated, see playText).
// What it does NOT know is listed to the user as "Not taken into account".
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "Catalog.hpp"

namespace lb {
namespace sim {

struct Obj {
    std::string name;
    int x;
    int y;
    int rot = 0;            // 0, 90, 180, 270 (clockwise); -1 = unknown
};

struct Result {
    bool ok = false;
    float failX = 0.f;       // cell where every attempt died
    std::string why;         // "spike" or "wall"
    std::string skipped;     // names of objects the simulator can't handle
    int approx = 0;          // objects handled only approximately (raw ids)
};

constexpr float kSpeed = 311.58f / 30.f / 60.f;   // cells per frame
constexpr float kV0 = 11.180032f / 30.f;          // jump speed, cells per frame
constexpr float kG = 0.958199f / 30.f;            // gravity, cells per frame^2
constexpr int kSub = 4;                           // substeps per frame
constexpr float kStartX = -4.f;

namespace detail {

// Color triggers made by the color commands: they do not affect the cube.
inline bool isColorTrigger(const std::string& n) {
    return n == "id29" || n == "id30" || n == "id105" || n == "id899" || n == "id915" ||
           n == "id744" || n == "id900";
}
inline bool isSolid(const std::string& n) { return n == "block" || n.rfind("block_", 0) == 0; }
// Small/low spike variants are treated as full spikes: the check is stricter than the game.
inline bool isSpike(const std::string& n) { return n == "spike" || n.rfind("spike_", 0) == 0; }
inline bool isSlope(const std::string& n) { return n == "slope" || n == "id289"; }
inline bool isDecor(const std::string& n) { return n.rfind("deco_", 0) == 0; }

// GD object type of a raw "idNNN" name from the scanned catalog (-1 = not a raw id / unknown).
inline int rawIdType(const std::string& n) {
    if (n.size() < 3 || n[0] != 'i' || n[1] != 'd') return -1;
    int id = 0;
    for (size_t i = 2; i < n.size(); ++i) {
        if (n[i] < '0' || n[i] > '9' || i > 7) return -1;
        id = id * 10 + (n[i] - '0');
    }
    static const std::unordered_map<int, int> m = [] {
        std::unordered_map<int, int> r;
        for (auto const& e : catalogData()) {
            const char* p = e.ids;
            while (*p) {
                char* end = nullptr;
                long a = std::strtol(p, &end, 10);
                long b = a;
                p = end;
                if (*p == '-') {
                    b = std::strtol(p + 1, &end, 10);
                    p = end;
                }
                for (long i = a; i <= b; ++i) r[static_cast<int>(i)] = e.type;
                if (*p == ',') ++p;
            }
        }
        return r;
    }();
    auto it = m.find(id);
    return it == m.end() ? -1 : it->second;
}

// Cube speed in game units per second for speed portals (0 = not a speed portal).
inline float speedUnits(const std::string& n) {
    if (n == "speed_slow") return 251.16f;
    if (n == "speed_normal") return 311.58f;
    if (n == "speed_fast") return 387.42f;
    if (n == "speed_faster") return 468.0f;
    if (n == "speed_fastest") return 576.0f;
    return 0.f;
}
// Orbs: multiple of the normal jump speed (reference: GD Docs "Orbs and Pads", cube column).
inline float orbPower(const std::string& n) {
    if (n == "yellow_orb") return 1.0f;
    if (n == "pink_orb") return 0.72f;
    if (n == "red_orb") return 1.38f;
    return 0.f;
}
// Pads set the speed directly: yellow 16, pink 10.4, red 20 (jump = 11.18) -> multiples of a jump.
inline float padPower(const std::string& n) {
    if (n == "yellow_pad") return 16.0f / 11.180032f;
    if (n == "pink_pad") return 10.4f / 11.180032f;
    if (n == "red_pad") return 20.0f / 11.180032f;
    return 0.f;
}

inline long long key(int x, int y) {
    return (static_cast<long long>(x) + 100000) * 1000LL + (y + 500);
}

struct Thing {
    int x, y;
    float power;
};

struct Slope {
    int x, y, rot;
};

struct State {
    float y = 0.f;
    float vy = 0.f;
    bool gr = true;
    float rate = 0.f;     // vertical speed while riding a slope (cells per frame), 0 on flat ground
    int lastOrb = -1;
    int lastPad = -1;
};

inline uint64_t stateKey(const State& s) {
    uint64_t a = static_cast<uint64_t>(static_cast<int64_t>(std::lround(s.y * 1000.f)) + 100000);
    uint64_t b = static_cast<uint64_t>(static_cast<int64_t>(std::lround(s.vy * 1000.f)) + 100000);
    uint64_t c = static_cast<uint64_t>(static_cast<int64_t>(std::lround(s.rate * 1000.f)) + 100000);
    uint64_t h = a * 1000003ULL ^ (b * 998244353ULL) ^ (c * 0x2545F4914F6CDD1DULL);
    h ^= (s.gr ? 0x9e3779b97f4a7c15ULL : 0ULL);
    h ^= static_cast<uint64_t>(s.lastOrb + 2) * 0x100000001b3ULL;
    h ^= static_cast<uint64_t>(s.lastPad + 2) * 0xc2b2ae3d27d4eb4fULL;
    return h;
}

} // namespace detail

// margin: how much bigger spikes are (0 = exact model, 0.25 = needs a comfortable timing window).
inline Result check(const std::vector<Obj>& objs, float margin) {
    using namespace detail;
    Result res;

    std::unordered_set<long long> solids;
    std::unordered_map<int, std::vector<int>> spikes;   // column -> list of y
    std::vector<Thing> orbs, pads;
    std::unordered_map<int, std::vector<int>> orbCol, padCol;
    std::vector<Slope> slopes;
    std::unordered_map<int, std::vector<int>> slopeCol;  // column -> indices into slopes
    std::unordered_set<std::string> skipped;
    std::vector<std::pair<int, float>> speedPts;   // portal cell, cells per frame
    int maxX = 0;

    for (auto const& o : objs) {
        maxX = std::max(maxX, o.x);
        int rt = rawIdType(o.name);
        if (isSolid(o.name)) {
            solids.insert(key(o.x, o.y));
        } else if (isSlope(o.name)) {
            if (o.rot != 0 && o.rot != 90 && o.rot != 180 && o.rot != 270) {
                skipped.insert(o.name + "(rotation?)");
            } else {
                slopeCol[o.x].push_back(static_cast<int>(slopes.size()));
                slopes.push_back({o.x, o.y, o.rot});
            }
        } else if (isSpike(o.name)) {
            spikes[o.x].push_back(o.y);
        } else if (orbPower(o.name) > 0.f) {
            orbCol[o.x].push_back(static_cast<int>(orbs.size()));
            orbs.push_back({o.x, o.y, orbPower(o.name)});
        } else if (padPower(o.name) > 0.f) {
            padCol[o.x].push_back(static_cast<int>(pads.size()));
            pads.push_back({o.x, o.y, padPower(o.name)});
        } else if (speedUnits(o.name) > 0.f) {
            speedPts.push_back({o.x, speedUnits(o.name) / 30.f / 60.f});
        } else if (isColorTrigger(o.name) || isDecor(o.name) || rt == 7) {
            // no effect on the cube
        } else if (rt == 0) {
            solids.insert(key(o.x, o.y));   // other solid block: assumed to be a full 1x1 block
            ++res.approx;
        } else if (rt == 2) {
            spikes[o.x].push_back(o.y);     // other hazard: assumed to be a spike
            ++res.approx;
        } else {
            skipped.insert(o.name);
        }
    }
    for (auto const& s : skipped) {
        if (!res.skipped.empty()) res.skipped += ", ";
        res.skipped += s;
    }

    float endX = static_cast<float>(maxX) + 6.f;
    std::sort(speedPts.begin(), speedPts.end());
    // xs[f] = cube x at the start of frame f (speed portals change the step)
    std::vector<float> xs;
    xs.push_back(kStartX);
    {
        float cs = kSpeed;
        size_t si = 0;
        while (xs.back() < endX && xs.size() < 30000) {
            float x = xs.back();
            while (si < speedPts.size() && x >= static_cast<float>(speedPts[si].first)) cs = speedPts[si++].second;
            xs.push_back(x + cs);
        }
    }
    int frames = static_cast<int>(xs.size()) - 1;

    auto hitSolid = [&](float px, float py, int* outY) -> bool {
        const float e = 1e-6f;
        int bx = static_cast<int>(std::floor(px));
        int by = static_cast<int>(std::floor(py));
        for (int cx = bx - 1; cx <= bx + 2; ++cx) {
            for (int cy = by - 1; cy <= by + 2; ++cy) {
                if (solids.count(key(cx, cy)) == 0) continue;
                if (px < cx + 1 - e && px + 1 > cx + e && py < cy + 1 - e && py + 1 > cy + e) {
                    if (outY) *outY = cy;
                    return true;
                }
            }
        }
        return false;
    };

    auto hitSpike = [&](float px, float py) -> bool {
        int bx = static_cast<int>(std::floor(px));
        for (int cx = bx - 2; cx <= bx + 3; ++cx) {
            auto it = spikes.find(cx);
            if (it == spikes.end()) continue;
            for (int sy : it->second) {
                if (px + 0.25f < cx + 0.6f + margin && px + 0.75f > cx + 0.4f - margin &&
                    py + 0.25f < sy + 0.7f + margin && py + 0.75f > sy + 0.3f - margin) {
                    return true;
                }
            }
        }
        return false;
    };

    // ---- slopes -------------------------------------------------------------------------
    // Floor slopes (rot 0: rises to the right, rot 90: falls to the right) have a sloped roof:
    // the cube can stand on it. Ceiling slopes (rot 180, 270) have a sloped underside.
    // For a cube whose left edge is at px, the surface height that matters is:
    //   rot 0   : the front (right) edge touches first -> cy + min(1, px + 1 - cx)
    //   rot 90  : the back (left) edge touches first   -> cy + 1 - max(0, px - cx)
    // Ceiling: lowest point of the underside under the cube:
    //   rot 180 : cy + max(0, px - cx)       rot 270: cy + 1 - min(1, px + 1 - cx)
    struct SlopeHit {
        bool any = false;
        bool wall = false;     // side hit: dies
        bool climbed = false;  // rode up/along a floor slope
        float y = 0.f;
        float rate = 0.f;
    };

    const float kE = 1e-6f;

    // Floor-slope top under the cube (valid = false when the cube's x-span misses the cell).
    auto slopeTop = [&](const Slope& s, float px, bool* valid) -> float {
        *valid = px + 1 > s.x + kE && px < s.x + 1 - kE;
        if (!*valid) return 0.f;
        if (s.rot == 0) return s.y + std::min(1.f, px + 1 - s.x);
        return s.y + 1 - std::max(0.f, px - s.x);
    };
    auto slopeUnder = [&](const Slope& s, float px, bool* valid) -> float {
        *valid = px + 1 > s.x + kE && px < s.x + 1 - kE;
        if (!*valid) return 0.f;
        if (s.rot == 180) return s.y + std::max(0.f, px - s.x);
        return s.y + 1 - std::min(1.f, px + 1 - s.x);
    };
    auto isFloorSlope = [](const Slope& s) { return s.rot == 0 || s.rot == 90; };

    // Highest surface the cube could stand on at (px, py): ground, blocks, floor slopes.
    // Only surfaces at or below the cube's bottom count. rate = vertical speed if it is a slope.
    auto supportTop = [&](float px, float py, float frameSpeed, float* rate) -> float {
        float best = 0.f;       // the ground
        *rate = 0.f;
        int bx = static_cast<int>(std::floor(px));
        for (int cx = bx - 1; cx <= bx + 2; ++cx) {
            for (int cy = -1; cy <= static_cast<int>(std::floor(py)) + 1; ++cy) {
                if (solids.count(key(cx, cy)) == 0) continue;
                if (px < cx + 1 - kE && px + 1 > cx + kE && cy + 1 <= py + 1e-4f && cy + 1 > best) {
                    best = static_cast<float>(cy + 1);
                    *rate = 0.f;
                }
            }
            auto it = slopeCol.find(cx);
            if (it == slopeCol.end()) continue;
            for (int i : it->second) {
                auto const& s = slopes[i];
                if (!isFloorSlope(s)) continue;
                bool v = false;
                float h = slopeTop(s, px, &v);
                if (v && h <= py + 1e-4f && h > best) {
                    best = h;
                    *rate = (s.rot == 0) ? frameSpeed : -frameSpeed;
                }
            }
        }
        return best;
    };

    // Called after the cube moved sideways (x-phase) or vertically (y-phase).
    // climbEps: the largest rise that counts as "riding up the slope" instead of a wall.
    auto slopeCollide = [&](float px, float py, bool horizontalMove, float climbEps, float frameSpeed) -> SlopeHit {
        SlopeHit h;
        int bx = static_cast<int>(std::floor(px));
        for (int cx = bx - 1; cx <= bx + 2; ++cx) {
            auto it = slopeCol.find(cx);
            if (it == slopeCol.end()) continue;
            for (int i : it->second) {
                auto const& s = slopes[i];
                bool v = false;
                if (isFloorSlope(s)) {
                    float top = slopeTop(s, px, &v);
                    if (!v) continue;
                    // overlap: cube bottom below the slope top and cube top above the cell bottom
                    if (py < top - kE && py + 1 > s.y + kE) {
                        float lift = top - py;
                        if (horizontalMove && lift > climbEps) {
                            h.any = true;
                            h.wall = true;
                            return h;
                        }
                        h.any = true;
                        h.climbed = true;
                        if (top > h.y) {
                            h.y = top;
                            h.rate = (s.rot == 0) ? frameSpeed : -frameSpeed;
                        }
                    }
                } else {
                    float under = slopeUnder(s, px, &v);
                    if (!v) continue;
                    if (py + 1 > under + kE && py < s.y + 1 - kE) {
                        h.any = true;
                        if (horizontalMove) {
                            h.wall = true;
                            return h;
                        }
                        // rising into the underside: stop under it
                        float ny = under - 1;
                        if (!h.climbed && (h.y == 0.f || ny < h.y)) h.y = ny;
                    }
                }
            }
        }
        return h;
    };
    // ------------------------------------------------------------------------------------

    // find an unused orb the cube overlaps right now (-1 if none)
    auto orbHere = [&](float x0, float y, int lastOrb) -> int {
        int bx = static_cast<int>(std::floor(x0));
        for (int cx = bx - 1; cx <= bx + 2; ++cx) {
            auto it = orbCol.find(cx);
            if (it == orbCol.end()) continue;
            for (int i : it->second) {
                if (i == lastOrb) continue;
                auto const& o = orbs[i];
                if (std::fabs(o.x + 0.5f - (x0 + 0.5f)) < 0.8f && std::fabs(o.y + 0.5f - (y + 0.5f)) < 0.8f) return i;
            }
        }
        return -1;
    };

    // returns false if the cube died; sets *why
    auto step = [&](State& s, bool press, int f, const char** why) -> bool {
        float x0 = xs[f];
        float y = s.y, vy = s.vy;
        bool gr = s.gr;
        float rate = s.rate;
        const float frameSpeed = xs[f + 1] - xs[f];

        int oi = press ? orbHere(x0, y, s.lastOrb) : -1;
        if (oi >= 0) {
            vy = kV0 * orbs[oi].power;
            gr = false;
            s.lastOrb = oi;
        }
        {
            int bx = static_cast<int>(std::floor(x0));
            for (int cx = bx - 1; cx <= bx + 2; ++cx) {
                auto it = padCol.find(cx);
                if (it == padCol.end()) continue;
                for (int i : it->second) {
                    if (i == s.lastPad) continue;
                    auto const& p = pads[i];
                    if (std::fabs(p.x + 0.5f - (x0 + 0.5f)) < 0.6f && y < p.y + 0.5f && y + 1 > p.y) {
                        vy = kV0 * p.power;
                        gr = false;
                        s.lastPad = i;
                    }
                }
            }
        }
        if (oi < 0 && gr && press) {
            vy = kV0;
            gr = false;
        }

        float dx = frameSpeed / kSub;
        const float climbEps = dx * 1.25f + 1e-3f;
        for (int k = 0; k < kSub; ++k) {
            float x = x0 + dx * (k + 1);
            bool wasGr = gr;

            // 1) slopes first: ride up a floor slope, or die on a wall.
            //    (Before blocks, so the cube is already at the top of a slope when it reaches
            //    a block that stands at the same height as the slope's top.)
            if (!slopes.empty()) {
                SlopeHit sh = slopeCollide(x, y, true, climbEps, frameSpeed);
                if (sh.wall) {
                    *why = "wall";
                    return false;
                }
                if (sh.climbed) {
                    y = sh.y;
                    vy = 0;
                    gr = true;
                    wasGr = true;
                    rate = sh.rate;
                }
            }
            // 2) sideways move into a block is a wall
            if (hitSolid(x, y, nullptr)) {
                *why = "wall";
                return false;
            }
            // 3) grounded: follow the ground down (down-slopes) or leave it (ledge / slope end)
            if (wasGr && vy <= 0) {
                float r = 0.f;
                float top = supportTop(x, y, frameSpeed, &r);
                if (y - top <= climbEps && y >= top - 1e-4f && (top > 0.f || y <= climbEps || r != 0.f || y - top < 1e-4f)) {
                    y = top;
                    vy = 0;
                    gr = true;
                    rate = r;
                } else {
                    gr = false;
                    vy = rate;      // leaving a slope keeps its vertical speed (0 off a flat ledge)
                    rate = 0.f;
                }
            }
            // 3b) a jump from a slope just starts with the jump speed (vy was set before the loop)

            // 4) gravity and vertical move
            vy -= kG / kSub;
            y += vy / kSub;
            gr = false;
            int cy = 0;
            if (hitSolid(x, y, &cy)) {
                if (vy <= 0) {
                    y = static_cast<float>(cy + 1);
                    vy = 0;
                    gr = true;
                    rate = 0.f;
                } else {
                    y = static_cast<float>(cy - 1);
                    vy = 0;
                }
            }
            if (!slopes.empty()) {
                SlopeHit sh = slopeCollide(x, y, false, climbEps, frameSpeed);
                if (sh.any) {
                    if (sh.climbed) {
                        y = sh.y;
                        if (vy <= 0) {
                            vy = 0;
                            gr = true;
                            rate = sh.rate;
                        }
                    } else {
                        y = sh.y;
                        if (vy > 0) vy = 0;
                    }
                }
            }
            if (y <= 0) {
                y = 0;
                vy = 0;
                gr = true;
                rate = 0.f;
            }
            if (hitSpike(x, y)) {
                *why = "spike";
                return false;
            }
        }
        s.y = std::round(y * 10000.f) / 10000.f;
        s.vy = std::round(vy * 10000.f) / 10000.f;
        s.gr = gr;
        s.rate = gr ? rate : 0.f;
        return true;
    };

    std::vector<State> cur(1), nxt;
    for (int f = 0; f < frames; ++f) {
        nxt.clear();
        std::unordered_set<uint64_t> seen;
        const char* lastWhy = "spike";
        for (auto const& st : cur) {
            for (int p = 0; p < 2; ++p) {
                bool press = p == 1;
                if (press && !st.gr && orbHere(xs[f], st.y, st.lastOrb) < 0) continue;
                State ns = st;
                const char* why = "spike";
                if (!step(ns, press, f, &why)) {
                    lastWhy = why;
                    continue;
                }
                if (seen.insert(stateKey(ns)).second) nxt.push_back(ns);
            }
        }
        if (nxt.empty()) {
            res.ok = false;
            res.failX = xs[f] + 0.5f;
            res.why = lastWhy;
            return res;
        }
        if (nxt.size() > 3000) nxt.resize(3000);
        cur.swap(nxt);
    }
    res.ok = true;
    return res;
}

// Rotation of a placed object in degrees (0/90/180/270), or -1 if the object type has no
// rotation field the checker knows about. Tries the common member names.
namespace detail {
template <class T>
inline auto rotOf(const T& o, int) -> decltype(static_cast<int>(o.rot)) { return static_cast<int>(std::lround(o.rot)); }
template <class T>
inline auto rotOf(const T& o, long) -> decltype(static_cast<int>(o.rotation)) { return static_cast<int>(std::lround(o.rotation)); }
template <class T>
inline auto rotOf(const T& o, long long) -> decltype(static_cast<int>(o.angle)) { return static_cast<int>(std::lround(o.angle)); }
template <class T>
inline int rotOf(const T&, ...) { return -2; }

inline int normRot(int r) {
    if (r == -2) return -1;
    r %= 360;
    if (r < 0) r += 360;
    return r;
}
} // namespace detail

// Human-readable line(s) for the confirm popup. T must have .name (string-like), .gx, .gy.
template <class V>
inline std::string playText(const V& objects) {
    std::vector<Obj> objs;
    objs.reserve(objects.size());
    for (auto const& o : objects) {
        Obj ob;
        ob.name = std::string(o.name);
        ob.x = o.gx;
        ob.y = o.gy;
        ob.rot = detail::normRot(detail::rotOf(o, 0));
        objs.push_back(ob);
    }
    if (objs.empty()) return "";

    Result exact = check(objs, 0.f);
    bool partial = !exact.skipped.empty();
    std::string s;
    if (!exact.ok) {
        s = "Playability: NOT passable near cell " + std::to_string(static_cast<int>(exact.failX)) +
            " (" + exact.why + ")\n";
    } else {
        Result safe = check(objs, 0.25f);
        std::string base = safe.ok ? "passable, comfortable timing" : "passable, but VERY tight timing";
        s = partial ? "Playability: checked only partly (" + base + " for cube parts)\n"
                    : "Playability: " + base + "\n";
    }
    if (partial) {
        std::string sk = exact.skipped;
        if (sk.size() > 60) sk = sk.substr(0, 57) + "...";
        s += "Not taken into account: " + sk + "\n";
    }
    if (exact.approx > 0)
        s += "Approximated (idNNN blocks/spikes): " + std::to_string(exact.approx) + "\n";
    return s;
}

// Short popup summary (keeps the window small so its buttons stay on screen).
template <class V>
inline std::string shortSummary(const V& objects) {
    int blocks = 0, spikes = 0, orbs = 0, pads = 0, portals = 0, other = 0, colors = 0, maxX = 0;
    for (auto const& o : objects) {
        std::string n = std::string(o.name);
        if (o.gx > maxX) maxX = o.gx;
        if (detail::isColorTrigger(n)) ++colors;
        else if (n.find("portal") != std::string::npos || n.rfind("speed_", 0) == 0 ||
            n.rfind("gravity_", 0) == 0 || n.rfind("size_", 0) == 0 || n.rfind("dual_", 0) == 0 ||
            n.rfind("mirror_", 0) == 0) ++portals;
        else if (n.find("orb") != std::string::npos) ++orbs;
        else if (n.find("pad") != std::string::npos) ++pads;
        else if (n.find("spike") != std::string::npos) ++spikes;
        else if (n.rfind("block", 0) == 0 || n.rfind("slab", 0) == 0 || n == "slope") ++blocks;
        else ++other;
    }
    std::string s = std::to_string(objects.size()) + " objects, length " + std::to_string(maxX + 1) + " cells\n";
    s += "blocks " + std::to_string(blocks) + ", spikes " + std::to_string(spikes) + ", orbs " +
         std::to_string(orbs) + ", pads " + std::to_string(pads) + ", portals " + std::to_string(portals);
    if (other) s += ", other " + std::to_string(other);
    if (colors) s += ", colors " + std::to_string(colors);
    return s + "\n";
}

} // namespace sim
} // namespace lb
