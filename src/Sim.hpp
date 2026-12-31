#pragma once
// Playability checker for the AI Level Builder mod.
// Approximate cube physics. No Geode dependency, so it can be unit-tested anywhere.
//
// It tries every possible moment to press "jump" and looks for a path to the end.
// "Passable" means a path exists in this model. Real Geometry Dash can differ a little.
//
// What the model knows:
//   blocks, slabs and every other solid with its measured size (Boxes.hpp), spikes and saws,
//   orbs (yellow/pink/red), pads (yellow/pink/red), speed portals,
//   45-degree slopes (id 289, name "slope") in all 4 rotations,
//   any other solid / hazard / decoration object given as idNNN (approximated, see playText).
// What it does NOT know is listed to the user as "Not taken into account".
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "Boxes.hpp"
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
    // True when the state-search cap discarded possible paths; a failed result is then inconclusive.
    bool incomplete = false;
    bool workLimited = false; // total transition budget reached before the search was complete
    std::size_t exploredTransitions = 0; // diagnostic counter, never exceeds the configured budget
    float failX = 0.f;       // cell where every attempt died
    std::string why;         // "spike" or "wall"
    std::string skipped;     // names of objects the simulator can't handle
    int approx = 0;          // objects whose collision or activation geometry is approximated
    bool assumesDefaultOneShot = false; // current input does not carry each object's Multi Activate flag
};

constexpr float kSpeed = 311.58f / 30.f / 60.f;   // cells per frame
constexpr float kV0 = 11.180032f / 30.f;          // jump speed, cells per frame
constexpr float kG = 0.958199f / 30.f;            // gravity, cells per frame^2
constexpr int kSub = 4;                           // 240-Hz physics steps per 60-Hz frame
constexpr std::size_t kMaxStatesPerStep = 3000;    // maximum retained states per physics step
constexpr std::size_t kMaxTransitionsPerCheck = 500000; // hard CPU-work budget for mobile devices
constexpr float kStartX = -4.f;
// A hazard kills when it is closer than this (in cells) to the cube's side, measured on the in-game path
// preview: the cube died with its centre 0.68 cells before a small spike. Set 0.0 for the full cube width.
constexpr float kHazardSide = 0.f;
// A block lower than this (cells) is stepped onto instead of killing: (30 - 9) / 2 units.
constexpr float kInnerStep = 10.5f / 30.f;
constexpr float kSlopeLaunch = 1.5f;              // vertical speed leaving an up-slope = 1.5 x its climb rate

namespace detail {

// Color triggers made by the color commands: they do not affect the cube.
inline bool isColorTrigger(const std::string& n) {
    return n == "id29" || n == "id30" || n == "id105" || n == "id899" || n == "id915" ||
           n == "id744" || n == "id900";
}
inline int rawIdType(const std::string& n);
inline bool isSolid(const std::string& n) { return n == "block" || n.rfind("block_", 0) == 0; }
// Spike variants: the hitbox comes from the measured size of the id (Boxes.hpp).
inline bool isSpike(const std::string& n) { return n == "spike" || n.rfind("spike_", 0) == 0; }
inline bool isSlope(const std::string& n) { return n == "slope" || n == "id289" || rawIdType(n) == 25; }
inline bool isDecor(const std::string& n) { return n.rfind("deco_", 0) == 0; }
inline bool isSlab(const std::string& n) { return n.rfind("slab_", 0) == 0; }
inline bool isSaw(const std::string& n) { return n.rfind("saw_", 0) == 0; }

inline int idOfName(const std::string& n);

// Exact raw IDs corresponding to the named saw families supported by the parser.
inline bool isSawObject(const std::string& n) {
    if (isSaw(n)) return true;
    switch (idOfName(n)) {
        case 88: case 89: case 98:
        case 1705: case 1706: case 1707:
            return true;
        default:
            return false;
    }
}

// Object id behind a name: id123, block_2, slab_40, spike_9, saw_88, plus block/spike/slope.
inline int idOfName(const std::string& n) {
    if (n == "block") return 1;
    if (n == "spike") return 8;
    if (n == "slope") return 289;
    size_t u = n.find('_');
    size_t start = 0;
    if (n.rfind("id", 0) == 0) start = 2;
    else if (u != std::string::npos) start = u + 1;
    else return -1;
    if (start >= n.size()) return -1;
    int id = 0;
    for (size_t i = start; i < n.size(); ++i) {
        if (n[i] < '0' || n[i] > '9' || i - start > 5) return -1;
        id = id * 10 + (n[i] - '0');
    }
    return id;
}

// Rectangle in cell units (cell gx,gy covers [gx,gx+1] x [gy,gy+1]).
struct Rect {
    float x0, y0, x1, y1;
};

// Solid object: its measured size, bottom-aligned in its cell (rotated with the object).
// known = false when the id has no measured size (then it is a full 1x1 block).
inline Rect solidRect(int id, int rot, int gx, int gy, bool* known) {
    float w = 30.f, h = 30.f;
    bool k = id > 0 && boxes::dims(id, &w, &h);
    if (known) *known = k;
    float dx = 0.f, dy = 0.f;
    boxes::alignShift(w, h, rot, &dx, &dy);
    float ww = (rot == 90 || rot == 270) ? h : w;
    float hh = (rot == 90 || rot == 270) ? w : h;
    float cx = gx + 0.5f + dx, cy = gy + 0.5f + dy;
    return {cx - ww / 60.f, cy - hh / 60.f, cx + ww / 60.f, cy + hh / 60.f};
}

// Hazard: the deadly part is smaller than the picture. Spikes: 20% x 40% of their size
// (matches the old model for the normal spike); big round saws: 75%.
inline Rect hazardRect(int id, int rot, int gx, int gy, bool* known, bool forceSaw = false) {
    float w = 30.f, h = 30.f;
    bool k = id > 0 && boxes::dims(id, &w, &h);
    if (known) *known = k;
    float dx = 0.f, dy = 0.f;
    boxes::alignShift(w, h, rot, &dx, &dy);
    bool saw = forceSaw || (w >= 38.f && std::fabs(w - h) <= 4.f);
    float fw = saw ? 0.75f : 0.2f, fh = saw ? 0.75f : 0.4f;
    float lw = w * fw, lh = h * fh;
    float ww = (rot == 90 || rot == 270) ? lh : lw;
    float hh = (rot == 90 || rot == 270) ? lw : lh;
    float cx = gx + 0.5f + dx, cy = gy + 0.5f + dy;
    return {cx - ww / 60.f, cy - hh / 60.f, cx + ww / 60.f, cy + hh / 60.f};
}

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

    // Raw IDs are accepted by the parser too; preserve the same behavior as named portals.
    switch (idOfName(n)) {
        case 200: return 251.16f;
        case 201: return 311.58f;
        case 202: return 387.42f;
        case 203: return 468.0f;
        case 1334: return 576.0f;
        default: return 0.f;
    }
}
// Orbs: multiple of the normal jump speed (reference: GD Docs "Orbs and Pads", cube column).
inline float orbPower(const std::string& n) {
    if (n == "yellow_orb") return 1.0f;
    if (n == "pink_orb") return 0.72f;
    if (n == "red_orb") return 1.38f;

    // Raw IDs for the same three modeled jump-orb families.
    switch (idOfName(n)) {
        case 36: return 1.0f;   // yellow orb
        case 141: return 0.72f; // pink orb
        case 1333: return 1.38f;// red orb
        default: return 0.f;    // gravity, dash and other special orbs need separate physics
    }
}
// Pads set the speed directly: yellow 16, pink 10.4, red 20 (jump = 11.18) -> multiples of a jump.
inline float padPower(const std::string& n) {
    if (n == "yellow_pad") return 16.0f / 11.180032f;
    if (n == "pink_pad") return 10.4f / 11.180032f;
    if (n == "red_pad") return 20.0f / 11.180032f;

    // Raw IDs for the same three modeled jump-pad families.
    switch (idOfName(n)) {
        case 35: return 16.0f / 11.180032f;   // yellow pad
        case 140: return 10.4f / 11.180032f;  // pink pad
        case 1332: return 20.0f / 11.180032f; // red pad
        default: return 0.f; // blue/gravity and special pads are not modeled
    }
}

inline long long key(int x, int y) {
    return (static_cast<long long>(x) + 100000) * 1000LL + (y + 500);
}

struct Thing {
    int x, y;
    float power;
    Rect rect;
};

struct ActivationRef {
    bool orb;
    int index;
};

// Runtime scanner measurements from GD 2.2.144 after GameObject::customSetup().
// The zero-radius collision path in 2.2081 checks the object's getObjectRect()
// against the player's rectangle, so these measured rectangles are the relevant
// activation bounds for the supported jump orbs and pads.
inline Rect activationRectFor(const std::string& name, int gx, int gy, bool orb) {
    float width = 36.f;
    float height = 36.f;

    if (!orb) {
        const int id = idOfName(name);
        if (name == "yellow_pad" || id == 35) {
            width = 25.f; height = 4.f;
        } else if (name == "pink_pad" || id == 140) {
            width = 25.f; height = 5.f;
        } else if (name == "red_pad" || id == 1332) {
            width = 29.f; height = 7.f;
        }
    }

    const float cx = static_cast<float>(gx) + 0.5f;
    const float cy = static_cast<float>(gy) + 0.5f;
    return {
        cx - width / 60.f,
        cy - height / 60.f,
        cx + width / 60.f,
        cy + height / 60.f
    };
}

// The cube's current simplified collision box is one 30x30 grid cell.
inline bool overlapsPlayerRect(const Rect& objectRect, float playerX, float playerY) {
    constexpr float e = 1e-6f;
    return playerX < objectRect.x1 - e && playerX + 1.f > objectRect.x0 + e &&
           playerY < objectRect.y1 - e && playerY + 1.f > objectRect.y0 + e;
}

// A right-triangle slope inside the box [x, x+w] x [y, y+h] (cells). rot 0: rises to the right,
// 90: falls to the right (floor slopes); 180, 270: the same shapes on the ceiling.
struct Slope {
    float x, y, w, h;
    int rot;
    float k;   // steepness h / w
};

struct State {
    float y = 0.f;
    float vy = 0.f;
    bool gr = true;
    float rate = 0.f;     // vertical speed while riding a slope (cells per frame), 0 on flat ground
    bool jumpHeld = false;
    std::vector<std::uint64_t> touchingOrbs; // contacts from the previous collision pass
    std::vector<std::uint64_t> usedOrbs;
    std::vector<std::uint64_t> usedPads;
};

struct StateKey {
    int64_t y;
    int64_t vy;
    int64_t rate;
    std::vector<std::uint64_t> touchingOrbs;
    std::vector<std::uint64_t> usedOrbs;
    std::vector<std::uint64_t> usedPads;
    bool grounded;
    bool jumpHeld;

    bool operator==(const StateKey&) const = default;
};

struct StateKeyHash {
    std::size_t operator()(const StateKey& s) const noexcept {
        std::size_t h = std::hash<int64_t>{}(s.y);
        auto combine = [&h](std::size_t value) {
            h ^= value + static_cast<std::size_t>(0x9e3779b9U) + (h << 6) + (h >> 2);
        };
        combine(std::hash<int64_t>{}(s.vy));
        combine(std::hash<int64_t>{}(s.rate));
        for (auto v : s.touchingOrbs) combine(std::hash<std::uint64_t>{}(v));
        for (auto v : s.usedOrbs) combine(std::hash<std::uint64_t>{}(v));
        for (auto v : s.usedPads) combine(std::hash<std::uint64_t>{}(v));
        combine(std::hash<bool>{}(s.grounded));
        combine(std::hash<bool>{}(s.jumpHeld));
        return h;
    }
};

// States are rounded to 1e-4 after each simulation step. Keep that full precision
// in the key; equality is checked on every field, not inferred from the hash value.
inline StateKey stateKey(const State& s) {
    return {
        static_cast<int64_t>(std::lround(s.y * 10000.f)),
        static_cast<int64_t>(std::lround(s.vy * 10000.f)),
        static_cast<int64_t>(std::lround(s.rate * 10000.f)),
        s.touchingOrbs,
        s.usedOrbs,
        s.usedPads,
        s.gr,
        s.jumpHeld
    };
}

inline bool wasActivated(const std::vector<std::uint64_t>& bits, int index) {
    return index >= 0 && static_cast<std::size_t>(index / 64) < bits.size() &&
           (bits[static_cast<std::size_t>(index / 64)] & (std::uint64_t{1} << (index % 64))) != 0;
}

inline void markActivated(std::vector<std::uint64_t>& bits, int index) {
    if (index < 0) return;
    const std::size_t word = static_cast<std::size_t>(index / 64);
    // State helpers are also exercised independently by logic tests and may receive
    // a default-constructed State. Grow on demand rather than silently dropping a
    // valid contact/activation when its bitset has not yet been pre-sized.
    if (word >= bits.size()) bits.resize(word + 1, 0);
    bits[word] |= (std::uint64_t{1} << (index % 64));
}

inline bool activateOrb(State& state, const std::vector<Thing>& orbs, int index) {
    if (index < 0 || static_cast<std::size_t>(index) >= orbs.size() ||
        wasActivated(state.usedOrbs, index)) return false;
    state.vy = kV0 * orbs[static_cast<std::size_t>(index)].power;
    state.gr = false;
    state.rate = 0.f;
    markActivated(state.usedOrbs, index);
    return true;
}

// A press is an edge, not a per-frame boolean. Airborne presses remain buffered until release
// and can activate an orb on a later collision step.
inline bool pressJump(State& state, const std::vector<Thing>& orbs) {
    if (state.jumpHeld) return false;
    state.jumpHeld = true;

    bool wasTouchingOrb = false;
    for (std::size_t i = 0; i < orbs.size(); ++i) {
        if (!wasActivated(state.touchingOrbs, static_cast<int>(i))) continue;
        wasTouchingOrb = true;
        if (activateOrb(state, orbs, static_cast<int>(i))) return true;
    }
    if (wasTouchingOrb) return false;

    if (state.gr) {
        state.vy = kV0;
        state.gr = false;
        state.rate = 0.f;
        return true;
    }
    return false; // buffered while airborne
}

inline void releaseJump(State& state) {
    state.jumpHeld = false;
}

inline void clearTouchedOrbs(State& state) {
    std::fill(state.touchingOrbs.begin(), state.touchingOrbs.end(), std::uint64_t{0});
}

// Called after the player's physics update/collision pass. If jump is held, touching an orb
// consumes the buffered input immediately; otherwise the contact is available to the next press.
inline void detectOrbContacts(
    State& state,
    const std::vector<Thing>& orbs,
    const std::unordered_map<int, std::vector<int>>& columns,
    float playerX,
    float playerY
) {
    clearTouchedOrbs(state);
    const int bx = static_cast<int>(std::floor(playerX));
    // In GD 2.2081 updateJumpVariables() clears m_touchedRing before each
    // collision pass. ringJump() sets it after the first successful ordinary
    // ring activation, so another ordinary ring cannot activate in this pass.
    bool activatedThisPass = false;
    for (int cx = bx - 1; cx <= bx + 2; ++cx) {
        auto it = columns.find(cx);
        if (it == columns.end()) continue;
        for (int index : it->second) {
            if (wasActivated(state.usedOrbs, index)) continue;
            const auto& orb = orbs[static_cast<std::size_t>(index)];
            if (!overlapsPlayerRect(orb.rect, playerX, playerY)) continue;
            if (state.jumpHeld) {
                if (activatedThisPass) break;
                activatedThisPass = activateOrb(state, orbs, index);
                if (activatedThisPass) break;
            } else {
                markActivated(state.touchingOrbs, index);
            }
        }
        if (activatedThisPass) break;
    }
}

// Resolve pads and orbs in one ordered collision pass. The game iterates its
// collision-object list once and dispatches pad/ring handlers from that list;
// processing every pad before every orb would produce the wrong final velocity
// when both overlap the player. Entries retain their source order within a grid
// column; columns are visited left-to-right as the simulator's broad phase.
inline void detectActivationContacts(
    State& state,
    const std::vector<Thing>& orbs,
    const std::vector<Thing>& pads,
    const std::unordered_map<int, std::vector<ActivationRef>>& columns,
    float playerX,
    float playerY
) {
    const int bx = static_cast<int>(std::floor(playerX));
    bool activatedOrbThisPass = false;
    for (int cx = bx - 1; cx <= bx + 2; ++cx) {
        auto it = columns.find(cx);
        if (it == columns.end()) continue;
        for (const ActivationRef& ref : it->second) {
            if (ref.orb) {
                if (ref.index < 0 || static_cast<std::size_t>(ref.index) >= orbs.size() ||
                    wasActivated(state.usedOrbs, ref.index)) continue;
                const auto& orb = orbs[static_cast<std::size_t>(ref.index)];
                if (!overlapsPlayerRect(orb.rect, playerX, playerY)) continue;
                if (state.jumpHeld) {
                    if (!activatedOrbThisPass)
                        activatedOrbThisPass = activateOrb(state, orbs, ref.index);
                } else {
                    markActivated(state.touchingOrbs, ref.index);
                }
            } else {
                if (ref.index < 0 || static_cast<std::size_t>(ref.index) >= pads.size() ||
                    wasActivated(state.usedPads, ref.index)) continue;
                const auto& pad = pads[static_cast<std::size_t>(ref.index)];
                if (!overlapsPlayerRect(pad.rect, playerX, playerY)) continue;
                state.vy = kV0 * pad.power;
                state.gr = false;
                state.rate = 0.f;
                markActivated(state.usedPads, ref.index);
            }
        }
    }
}

// Pads activate automatically on collision; they do not consume a jump-button event.
inline void detectPadContacts(
    State& state,
    const std::vector<Thing>& pads,
    const std::unordered_map<int, std::vector<int>>& columns,
    float playerX,
    float playerY
) {
    const int bx = static_cast<int>(std::floor(playerX));
    for (int cx = bx - 1; cx <= bx + 2; ++cx) {
        auto it = columns.find(cx);
        if (it == columns.end()) continue;
        for (int index : it->second) {
            if (wasActivated(state.usedPads, index)) continue;
            const auto& pad = pads[static_cast<std::size_t>(index)];
            if (!overlapsPlayerRect(pad.rect, playerX, playerY)) continue;
            state.vy = kV0 * pad.power;
            state.gr = false;
            state.rate = 0.f;
            markActivated(state.usedPads, index);
        }
    }
}

} // namespace detail

// margin: how much bigger spikes are (0 = exact model, 0.25 = needs a comfortable timing window).
inline Result check(
    const std::vector<Obj>& objs,
    float margin,
    std::size_t transitionBudget = kMaxTransitionsPerCheck
) {
    using namespace detail;
    Result res;

    std::vector<Rect> solidRects, spikeRects;
    std::unordered_map<int, std::vector<int>> solidCol, spikeCol;   // cell column -> indices
    auto addRect = [](std::vector<Rect>& v, std::unordered_map<int, std::vector<int>>& col, const Rect& r) {
        int idx = static_cast<int>(v.size());
        v.push_back(r);
        for (int c = static_cast<int>(std::floor(r.x0)); c <= static_cast<int>(std::floor(r.x1)); ++c) col[c].push_back(idx);
    };
    // rotation of an object for the hitbox: only multiples of 90 are known
    auto rotFor = [&](const Obj& o) -> int {
        if (o.rot == 0 || o.rot == 90 || o.rot == 180 || o.rot == 270) return o.rot;
        if (o.rot != -2) ++res.approx;   // free rotation: hitbox taken as unrotated
        return 0;
    };
    std::vector<Thing> orbs, pads;
    std::unordered_map<int, std::vector<int>> orbCol, padCol;
    std::unordered_map<int, std::vector<ActivationRef>> activationCol;
    std::vector<Slope> slopes;
    std::unordered_map<int, std::vector<int>> slopeCol;  // column -> indices into slopes
    std::unordered_set<std::string> skipped;
    std::vector<std::pair<int, float>> speedPts;   // portal cell, cells per frame
    int maxX = 0;

    for (auto const& o : objs) {
        maxX = std::max(maxX, o.x);
        int rt = rawIdType(o.name);
        if (isSolid(o.name) || isSlab(o.name) || rt == 21 || rt == 39) {
            bool kn = true;
            addRect(solidRects, solidCol, solidRect(idOfName(o.name), rotFor(o), o.x, o.y, &kn));
            if (!kn) ++res.approx;
        } else if (isSlope(o.name)) {
            if (o.rot != 0 && o.rot != 90 && o.rot != 180 && o.rot != 270) {
                skipped.insert(o.name + "(rotation?)");
            } else {
                // size from the measured table (the box of the unrotated slope), bottom-aligned in the cell
                int sid = idOfName(o.name);
                float w = 30.f, h = 30.f;
                if (sid <= 0 || !boxes::dims(sid, &w, &h)) { w = 30.f; h = 30.f; }
                if (sid != 289) ++res.approx;   // all other slope IDs use an assumed triangle, even when their box is 30x30
                float dx = 0.f, dy = 0.f;
                boxes::alignShift(w, h, o.rot, &dx, &dy);
                float ww = (o.rot == 90 || o.rot == 270) ? h : w;
                float hh = (o.rot == 90 || o.rot == 270) ? w : h;
                float cx = o.x + 0.5f + dx, cy = o.y + 0.5f + dy;
                Slope sl{cx - ww / 60.f, cy - hh / 60.f, ww / 30.f, hh / 30.f, o.rot, hh / ww};
                int idx = static_cast<int>(slopes.size());
                slopes.push_back(sl);
                for (int c = static_cast<int>(std::floor(sl.x)); c <= static_cast<int>(std::floor(sl.x + sl.w)); ++c)
                    slopeCol[c].push_back(idx);
            }
        } else if (isSpike(o.name) || isSaw(o.name) || rt == 47) {
            bool kn = true;
            addRect(spikeRects, spikeCol, hazardRect(idOfName(o.name), rotFor(o), o.x, o.y, &kn, isSawObject(o.name)));
            // Animated hazards use a generic hazard envelope until their exact collision
            // geometry is measured. Unknown dimensions are also approximated.
            ++res.approx; // the simplified deadly envelope is approximate even with measured outer dimensions
        } else if (orbPower(o.name) > 0.f) {
            res.assumesDefaultOneShot = true;
            ++res.approx; // measured object rect; 240-Hz input sampling and exact between-step timestamps remain simplified
            const int index = static_cast<int>(orbs.size());
            orbCol[o.x].push_back(index);
            orbs.push_back({o.x, o.y, orbPower(o.name), activationRectFor(o.name, o.x, o.y, true)});
            activationCol[o.x].push_back({true, index});
        } else if (padPower(o.name) > 0.f) {
            res.assumesDefaultOneShot = true;
            ++res.approx; // measured object rect; 240-Hz input sampling and exact between-step timestamps remain simplified
            const int index = static_cast<int>(pads.size());
            padCol[o.x].push_back(index);
            pads.push_back({o.x, o.y, padPower(o.name), activationRectFor(o.name, o.x, o.y, false)});
            activationCol[o.x].push_back({false, index});
        } else if (speedUnits(o.name) > 0.f) {
            ++res.approx; // portal activation is simplified to an x-coordinate crossing
            speedPts.push_back({o.x, speedUnits(o.name) / 30.f / 60.f});
        } else if (isColorTrigger(o.name) || isDecor(o.name) || rt == 7) {
            // no effect on the cube
        } else if (rt == 0) {
            bool kn = true;   // other solid block: measured size (full block if unknown)
            addRect(solidRects, solidCol, solidRect(idOfName(o.name), rotFor(o), o.x, o.y, &kn));
            if (!kn) ++res.approx;
        } else if (rt == 2) {
            bool kn = true;   // other hazard: spike-like or saw-like hitbox from its size
            addRect(spikeRects, spikeCol, hazardRect(idOfName(o.name), rotFor(o), o.x, o.y, &kn, isSawObject(o.name)));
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

    // Does the cube (left-bottom corner px,py, size 1) overlap a solid? outTop/outBottom = the highest
    // top / lowest bottom among the solids it overlaps.
    auto hitSolid = [&](float px, float py, float* outTop, float* outBottom) -> bool {
        const float e = 1e-6f;
        bool hit = false;
        float top = -1e9f, bot = 1e9f;
        for (int cx = static_cast<int>(std::floor(px)); cx <= static_cast<int>(std::floor(px + 1.f)); ++cx) {
            auto it = solidCol.find(cx);
            if (it == solidCol.end()) continue;
            for (int i : it->second) {
                auto const& r = solidRects[i];
                if (px < r.x1 - e && px + 1 > r.x0 + e && py < r.y1 - e && py + 1 > r.y0 + e) {
                    hit = true;
                    top = std::max(top, r.y1);
                    bot = std::min(bot, r.y0);
                }
            }
        }
        if (hit) {
            if (outTop) *outTop = top;
            if (outBottom) *outBottom = bot;
        }
        return hit;
    };

    auto hitSpike = [&](float px, float py) -> bool {
        for (int cx = static_cast<int>(std::floor(px)) - 1; cx <= static_cast<int>(std::floor(px + 1.f)) + 1; ++cx) {
            auto it = spikeCol.find(cx);
            if (it == spikeCol.end()) continue;
            for (int i : it->second) {
                auto const& r = spikeRects[i];
                if (px < r.x1 + margin + kHazardSide && px + 1.0f > r.x0 - margin - kHazardSide &&
                    py + 0.25f < r.y1 + margin && py + 0.75f > r.y0 - margin) {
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
        *valid = px + 1 > s.x + kE && px < s.x + s.w - kE;
        if (!*valid) return 0.f;
        if (s.rot == 0) return s.y + s.h * std::min(1.f, (px + 1 - s.x) / s.w);
        return s.y + s.h * (1.f - std::max(0.f, (px - s.x) / s.w));
    };
    auto slopeUnder = [&](const Slope& s, float px, bool* valid) -> float {
        *valid = px + 1 > s.x + kE && px < s.x + s.w - kE;
        if (!*valid) return 0.f;
        if (s.rot == 180) return s.y + s.h * std::max(0.f, (px - s.x) / s.w);
        return s.y + s.h * (1.f - std::min(1.f, (px + 1 - s.x) / s.w));
    };
    auto isFloorSlope = [](const Slope& s) { return s.rot == 0 || s.rot == 90; };

    // Highest surface the cube could stand on at (px, py): ground, blocks, floor slopes.
    // Only surfaces at or below the cube's bottom count. rate = vertical speed if it is a slope.
    auto supportTop = [&](float px, float py, float frameSpeed, float* rate) -> float {
        float best = 0.f;       // the ground
        *rate = 0.f;
        int bx = static_cast<int>(std::floor(px));
        for (int cx = bx - 1; cx <= bx + 2; ++cx) {
            auto sit = solidCol.find(cx);
            if (sit != solidCol.end()) {
                for (int i : sit->second) {
                    auto const& r = solidRects[i];
                    if (px < r.x1 - kE && px + 1 > r.x0 + kE && r.y1 <= py + 1e-4f && r.y1 > best) {
                        best = r.y1;
                        *rate = 0.f;
                    }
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
                    *rate = (s.rot == 0) ? frameSpeed * s.k : -frameSpeed * s.k;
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
                        if (horizontalMove && lift > climbEps * std::max(1.f, s.k)) {
                            h.any = true;
                            h.wall = true;
                            return h;
                        }
                        h.any = true;
                        h.climbed = true;
                        if (top > h.y) {
                            h.y = top;
                            h.rate = (s.rot == 0) ? frameSpeed * s.k : -frameSpeed * s.k;
                        }
                    }
                } else {
                    float under = slopeUnder(s, px, &v);
                    if (!v) continue;
                    if (py + 1 > under + kE && py < s.y + s.h - kE) {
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

    // One 240-Hz physics step. Input is processed first, then old ring contacts are reset,
    // the player moves, and collision checks discover new orb/pad contacts.
    auto stepSubstep = [&](State& s, int f, int substep, int action, const char** why) -> bool {
        const float frameSpeed = xs[f + 1] - xs[f];
        const float dx = frameSpeed / kSub;
        const float x0 = xs[f] + dx * substep;
        const float x = x0 + dx;

        if (action == 1) pressJump(s, orbs);
        else if (action == 2) releaseJump(s);
        clearTouchedOrbs(s);

        float y = s.y, vy = s.vy;
        bool gr = s.gr;
        float rate = s.rate;
        const float climbEps = dx * 1.25f + 1e-3f;
        bool wasGr = gr;

        // 1) slopes first: ride up a floor slope, or die on a wall.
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

        // 2) sideways move into a block is a wall.
        {
            float sTop = 0.f;
            if (hitSolid(x, y, &sTop, nullptr)) {
                if (sTop - y <= kInnerStep && sTop > y && vy <= 0) {
                    y = sTop;
                    vy = 0;
                    gr = true;
                    wasGr = true;
                    rate = 0.f;
                } else {
                    *why = "wall";
                    return false;
                }
            }
        }

        // 3) grounded: follow the ground down (down-slopes) or leave it.
        if (wasGr && vy <= 0) {
            float r = 0.f;
            float top = supportTop(x, y, frameSpeed, &r);
            if (rate > 0.f && r <= 0.f) {
                gr = false;
                vy = rate * kSlopeLaunch;
                rate = 0.f;
            } else if (y - top <= climbEps && y >= top - 1e-4f &&
                       (top > 0.f || y <= climbEps || r != 0.f || y - top < 1e-4f)) {
                y = top;
                vy = 0;
                gr = true;
                rate = r;
            } else {
                gr = false;
                vy = rate;
                rate = 0.f;
            }
        }

        // 4) gravity and vertical movement.
        vy -= kG / kSub;
        y += vy / kSub;
        gr = false;
        float blkTop = 0.f, blkBot = 0.f;
        if (hitSolid(x, y, &blkTop, &blkBot)) {
            if (vy <= 0) {
                y = blkTop;
                vy = 0;
                gr = true;
            } else {
                y = blkBot - 1.f;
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

        s.y = std::round(y * 10000.f) / 10000.f;
        s.vy = std::round(vy * 10000.f) / 10000.f;
        s.gr = gr;
        s.rate = gr ? rate : 0.f;

        // Resolve pads and orbs together, preserving their collision-list order.
        detectActivationContacts(s, orbs, pads, activationCol, x, s.y);
        return true;
    };

    std::vector<State> cur(1), nxt;
    cur.front().usedOrbs.resize((orbs.size() + 63) / 64);
    cur.front().touchingOrbs.resize((orbs.size() + 63) / 64);
    cur.front().usedPads.resize((pads.size() + 63) / 64);
    std::size_t transitions = 0;
    for (int f = 0; f < frames; ++f) {
        const float dx = (xs[f + 1] - xs[f]) / kSub;
        for (int substep = 0; substep < kSub; ++substep) {
            const float stepX = xs[f] + dx * (substep + 1);
            nxt.clear();
            std::unordered_set<StateKey, StateKeyHash> seen;
            const char* lastWhy = "spike";
            bool stateLimitReached = false;
            for (auto const& st : cur) {
                // A fresh press is possible only when the button is up; while held, the
                // alternative action is a release. No action preserves the current state.
                for (int choice = 0; choice < 2; ++choice) {
                    const int action = st.jumpHeld
                        ? (choice == 0 ? 0 : 2)
                        : (choice == 0 ? 0 : 1);

                    if (transitions >= transitionBudget) {
                        res.incomplete = true;
                        res.workLimited = true;
                        res.failX = stepX + 0.5f;
                        res.why = "search workload limit";
                        return res;
                    }
                    ++transitions;
                    res.exploredTransitions = transitions;

                    State ns = st;
                    const char* why = "spike";
                    if (!stepSubstep(ns, f, substep, action, &why)) {
                        lastWhy = why;
                        continue;
                    }
                    if (seen.insert(stateKey(ns)).second) {
                        if (nxt.size() >= kMaxStatesPerStep) {
                            res.incomplete = true;
                            stateLimitReached = true;
                            break;
                        }
                        nxt.push_back(ns);
                    }
                }
                if (stateLimitReached) break;
            }
            if (nxt.empty()) {
                res.ok = false;
                res.failX = stepX + 0.5f;
                res.why = lastWhy;
                return res;
            }
            cur.swap(nxt);
            if (stateLimitReached) {
                res.failX = stepX + 0.5f;
                res.why = "search state limit";
                return res;
            }
        }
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
    const bool hasSkipped = !exact.skipped.empty();
    const bool hasApprox = exact.approx > 0;
    const bool partial = hasSkipped || hasApprox;
    std::string s;

    if (!exact.ok) {
        if (partial || exact.incomplete) {
            s = "Playability: NOT verified (no modeled path survived near cell " +
                std::to_string(static_cast<int>(exact.failX)) + " (" + exact.why + ")";
            if (exact.workLimited) s += "; search workload limit reached";
            else if (exact.incomplete) s += "; search state limit reached";
            if (hasSkipped) s += "; some objects were not simulated";
            if (hasApprox) s += "; collision/activation geometry uses approximations";
            s += ")\n";
        } else {
            s = "Playability: no path found in this model near cell " +
                std::to_string(static_cast<int>(exact.failX)) +
                " (" + exact.why + ")\n";
        }
    } else {
        Result safe = check(objs, 0.25f);
        std::string base = safe.ok
            ? "a path was found with the extra safety margin"
            : safe.incomplete
                ? "the extra safety margin could not be verified (search limit reached)"
                : "no path was found with the extra safety margin";
        s = partial
            ? "Playability: a path was found in a partial/approximate model (" + base + ")\n"
            : "Playability: " + base + " in this model\n";
    }

    if (hasSkipped) {
        std::string sk = exact.skipped;
        if (sk.size() > 60) sk = sk.substr(0, 57) + "...";
        s += "Not taken into account: " + sk + "\n";
    }
    if (hasApprox)
        s += "Approximate collision/activation assumptions: " + std::to_string(exact.approx) + " object(s)\n";
    if (exact.assumesDefaultOneShot)
        s += "Orb/pad reuse: default one-use assumed; Multi Activate is not encoded by the current input.\n";
    return s;
}

// Short popup summary (keeps the window small so its buttons stay on screen).
template <class V>
inline std::string shortSummary(const V& objects) {
    int blocks = 0, spikes = 0, orbs = 0, pads = 0, portals = 0, other = 0, colors = 0, maxX = 0;
    for (auto const& o : objects) {
        std::string n = std::string(o.name);
        if (o.gx > maxX) maxX = o.gx;
        if (detail::isColorTrigger(n)) {
            ++colors;
        } else if (n.rfind("id", 0) == 0) {
            const int id = detail::idOfName(n);
            const char* rawKind = id > 0 ? lb::kindOfId(id) : nullptr;
            const std::string kind = rawKind ? rawKind : "";
            if (kind == "solid") ++blocks;
            else if (kind == "hazard") ++spikes;
            else if (kind == "orb") ++orbs;
            else if (kind == "pad") ++pads;
            else if (kind == "portal") ++portals;
            else ++other;
        } else if (n.find("portal") != std::string::npos || n.rfind("speed_", 0) == 0 ||
            n.rfind("gravity_", 0) == 0 || n.rfind("size_", 0) == 0 || n.rfind("dual_", 0) == 0 ||
            n.rfind("mirror_", 0) == 0) ++portals;
        else if (n.find("orb") != std::string::npos) ++orbs;
        else if (n.find("pad") != std::string::npos) ++pads;
        else if (n.find("spike") != std::string::npos || n.rfind("saw", 0) == 0) ++spikes;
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
