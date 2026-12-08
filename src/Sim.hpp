#pragma once
// Playability checker for the AI Level Builder mod.
// Approximate cube physics (1x speed). No Geode dependency, so it can be unit-tested anywhere.
//
// It tries every possible moment to press "jump" and looks for a path to the end.
// "Passable" means a path exists in this model. Real Geometry Dash can differ a little.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace lb {
namespace sim {

struct Obj {
    std::string name;
    int x;
    int y;
};

struct Result {
    bool ok = false;
    float failX = 0.f;       // cell where every attempt died
    std::string why;         // "spike" or "wall"
    std::string skipped;     // names of objects the simulator can't handle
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
// Cube speed in game units per second for speed portals (0 = not a speed portal).
inline float speedUnits(const std::string& n) {
    if (n == "speed_slow") return 251.16f;
    if (n == "speed_normal") return 311.58f;
    if (n == "speed_fast") return 387.42f;
    if (n == "speed_faster") return 468.0f;
    if (n == "speed_fastest") return 576.0f;
    return 0.f;
}
inline float orbPower(const std::string& n) {
    if (n == "yellow_orb") return 1.0f;
    if (n == "pink_orb") return 0.72f;
    if (n == "red_orb") return 1.38f;
    return 0.f;
}
inline float padPower(const std::string& n) {
    if (n == "pink_pad") return 0.72f;
    if (n == "red_pad") return 1.38f;
    return 0.f;
}

inline long long key(int x, int y) {
    return (static_cast<long long>(x) + 100000) * 1000LL + (y + 500);
}

struct Thing {
    int x, y;
    float power;
};

struct State {
    float y = 0.f;
    float vy = 0.f;
    bool gr = true;
    int lastOrb = -1;
    int lastPad = -1;
};

inline uint64_t stateKey(const State& s) {
    uint64_t a = static_cast<uint64_t>(static_cast<int64_t>(std::lround(s.y * 1000.f)) + 100000);
    uint64_t b = static_cast<uint64_t>(static_cast<int64_t>(std::lround(s.vy * 1000.f)) + 100000);
    uint64_t h = a * 1000003ULL ^ (b * 998244353ULL);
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
    std::unordered_set<std::string> skipped;
    std::vector<std::pair<int, float>> speedPts;   // portal cell, cells per frame
    int maxX = 0;

    for (auto const& o : objs) {
        maxX = std::max(maxX, o.x);
        if (isSolid(o.name)) {
            solids.insert(key(o.x, o.y));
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
        } else if (isColorTrigger(o.name)) {
            // color trigger: nothing to simulate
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

        float dx = (xs[f + 1] - xs[f]) / kSub;
        for (int k = 0; k < kSub; ++k) {
            float x = x0 + dx * (k + 1);
            if (hitSolid(x, y, nullptr)) {
                *why = "wall";
                return false;
            }
            vy -= kG / kSub;
            y += vy / kSub;
            gr = false;
            int cy = 0;
            if (hitSolid(x, y, &cy)) {
                if (vy <= 0) {
                    y = static_cast<float>(cy + 1);
                    vy = 0;
                    gr = true;
                } else {
                    y = static_cast<float>(cy - 1);
                    vy = 0;
                }
            }
            if (y <= 0) {
                y = 0;
                vy = 0;
                gr = true;
            }
            if (hitSpike(x, y)) {
                *why = "spike";
                return false;
            }
        }
        s.y = std::round(y * 10000.f) / 10000.f;
        s.vy = std::round(vy * 10000.f) / 10000.f;
        s.gr = gr;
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
                // walked off a ledge?
                if (ns.gr && ns.y > 0) {
                    float px = xs[f + 1];
                    if (!hitSolid(px, ns.y - 0.02f, nullptr)) ns.gr = false;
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

// Human-readable line(s) for the confirm popup. T must have .name (string-like), .gx, .gy.
template <class V>
inline std::string playText(const V& objects) {
    std::vector<Obj> objs;
    objs.reserve(objects.size());
    for (auto const& o : objects) objs.push_back({std::string(o.name), o.gx, o.gy});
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
