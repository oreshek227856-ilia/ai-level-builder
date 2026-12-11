#pragma once
// Level colors from text for the AI Level Builder mod.
//
// Text syntax (one command per line, same style as objects):
//   bg_color 20 40 120                 background (channel 1000), at x = 0
//   ground_color 0 0 60 40 2           ground, at x = 40, fade over 2 seconds
//   color 5 255 0 0 100 1.5 0.8        channel 5, red, x=100, fade 1.5 s, opacity 0.8
//   obj_color orange 60                object color (channel 1004) = orange, at x = 60
//   line_color 0xFFAA00 blend          hex color, blending on
// Every command is rewritten into an ordinary "idNNN x y" line (a color trigger), so the
// normal parser, validator and limits keep working, and line numbers in errors stay right.
// The color values are applied to the trigger right after the editor creates it (hook at the end).
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <map>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "Boxes.hpp"
#include "Catalog.hpp"

#ifndef LB_NO_GEODE
#include <Geode/Geode.hpp>
#include <Geode/modify/LevelEditorLayer.hpp>
#endif


#ifndef LB_NO_GEODE
namespace lb {
// One-time tool: texture (frame) name of every object id 1..2000, copied to the clipboard as
// "id:frame" lines. The names show which family an object belongs to (blocks, outlines, decorations...).
inline std::string scanNames() {
    std::ostringstream o;
    auto* tb = ObjectToolbox::sharedState();
    int n = 0;
    for (int id = 1; id <= 2000; ++id) {
        const char* f = tb ? tb->intKeyToFrame(id) : nullptr;
        if (!f || !*f) continue;
        o << id << ':' << f << '\n';
        ++n;
    }
    std::string res = o.str();
    geode::utils::clipboard::write(res);
    geode::log::info("AI Level Builder: scan_names listed {} objects", n);
    return res;
}

// One-time measuring tool: for every object id 1..2000 of type solid(0), hazard(2) or slope(25)
// it asks the game for the real hitbox and copies a compact table to the clipboard.
// Line format: id:type:width:height:radius:boxOffsetX:boxOffsetY:rectW:rectH:rectDX:rectDY
inline std::string scanBoxes() {
    std::ostringstream o;
    int n = 0;
    for (int id = 1; id <= 2000; ++id) {
        GameObject* g = GameObject::createWithKey(id);
        if (!g) continue;
        int t = static_cast<int>(g->m_objectType);
        if (t != 0 && t != 2 && t != 25) continue;
        g->setPosition(cocos2d::CCPoint(1000.f, 1000.f));
        cocos2d::CCRect r = g->getObjectRect();
        o << id << ':' << t << ':' << g->m_width << ':' << g->m_height << ':' << g->m_objectRadius << ':'
          << g->m_customBoxOffset.x << ':' << g->m_customBoxOffset.y << ':'
          << r.size.width << ':' << r.size.height << ':' << (r.origin.x - 1000.f) << ':' << (r.origin.y - 1000.f) << '\n';
        ++n;
    }
    std::string res = o.str();
    geode::utils::clipboard::write(res);
    geode::log::info("AI Level Builder: scan_boxes measured {} objects", n);
    return res;
}
}
#endif

namespace lb {
namespace colors {

struct Params {
    int r = 255, g = 255, b = 255;
    float duration = 0.f;
    float opacity = 1.f;
    bool blend = false;
    int channel = 1000;
};

// trigger cell (gx, gy) -> color settings, filled by rewrite(), used by the hook below
inline std::map<std::pair<int, int>, Params>& pending() {
    static std::map<std::pair<int, int>, Params> m;
    return m;
}

// cell (gx, gy) -> rotation written in the text ("name x y 90"), used to place small objects flush
inline std::map<std::pair<int, int>, int>& rotations() {
    static std::map<std::pair<int, int>, int> m;
    return m;
}

inline void clearTransient() {
    pending().clear();
    rotations().clear();
}

namespace detail {

inline std::string norm(std::string s) {
    for (auto& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (c == '-' || c == ' ') c = '_';
    }
    return s;
}

inline std::vector<std::string> split(const std::string& line) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : line) {
        if (c == ' ' || c == '\t' || c == ',' || c == '\r') {
            if (!cur.empty()) out.push_back(cur), cur.clear();
        } else {
            cur += c;
        }
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

inline bool toInt(const std::string& s, int& v) {
    if (s.empty() || s.size() > 6) return false;
    size_t i = 0;
    if (s[0] == '-') i = 1;
    if (i >= s.size()) return false;
    for (size_t k = i; k < s.size(); ++k)
        if (!std::isdigit(static_cast<unsigned char>(s[k]))) return false;
    v = std::atoi(s.c_str());
    return true;
}

inline bool toFloat(const std::string& s, float& v) {
    if (s.empty() || s.size() > 10) return false;
    int dots = 0;
    size_t i = (s[0] == '-') ? 1 : 0;
    if (i >= s.size()) return false;
    for (size_t k = i; k < s.size(); ++k) {
        if (s[k] == '.') { if (++dots > 1) return false; }
        else if (!std::isdigit(static_cast<unsigned char>(s[k]))) return false;
    }
    v = static_cast<float>(std::atof(s.c_str()));
    return true;
}

// channel for a name like "bg" / "ground" / "p1", or a number. 0 = unknown
inline int channelOf(const std::string& n) {
    if (n == "bg" || n == "background") return 1000;
    if (n == "ground" || n == "g" || n == "g1" || n == "ground1") return 1001;
    if (n == "line" || n == "l") return 1002;
    if (n == "3dl" || n == "outline") return 1003;
    if (n == "obj" || n == "object") return 1004;
    if (n == "p1") return 1005;
    if (n == "p2") return 1006;
    if (n == "lbg" || n == "light_bg") return 1007;
    if (n == "g2" || n == "ground2") return 1009;
    if (n == "mg" || n == "middleground") return 1013;
    if (n == "mg2" || n == "middleground2") return 1014;
    int v = 0;
    if (toInt(n, v)) {
        if (v >= 1 && v <= 999) return v;
        if (v == 1000 || v == 1001 || v == 1002 || v == 1003 || v == 1004 || v == 1005 ||
            v == 1006 || v == 1007 || v == 1009 || v == 1013 || v == 1014) return v;
    }
    return 0;
}

inline bool namedColor(const std::string& n, int& r, int& g, int& b) {
    struct C { const char* n; int r, g, b; };
    static const C t[] = {
        {"red", 255, 0, 0},     {"orange", 255, 128, 0}, {"yellow", 255, 255, 0},
        {"lime", 128, 255, 0},  {"green", 0, 200, 0},    {"mint", 0, 255, 128},
        {"cyan", 0, 255, 255},  {"sky", 0, 160, 255},    {"blue", 0, 0, 255},
        {"navy", 0, 0, 100},    {"purple", 128, 0, 255}, {"magenta", 255, 0, 255},
        {"pink", 255, 100, 180},{"white", 255, 255, 255},{"black", 0, 0, 0},
        {"gray", 128, 128, 128},{"grey", 128, 128, 128}, {"dark", 30, 30, 30},
        {"brown", 120, 70, 30}, {"gold", 255, 200, 0},   {"teal", 0, 128, 128},
    };
    for (auto const& c : t)
        if (n == c.n) { r = c.r; g = c.g; b = c.b; return true; }
    return false;
}

inline bool hexColor(const std::string& s, int& r, int& g, int& b) {
    if (s.size() != 8 || s[0] != '0' || (s[1] != 'x' && s[1] != 'X')) return false;
    for (size_t i = 2; i < 8; ++i)
        if (!std::isxdigit(static_cast<unsigned char>(s[i]))) return false;
    long v = std::strtol(s.c_str() + 2, nullptr, 16);
    r = static_cast<int>((v >> 16) & 255);
    g = static_cast<int>((v >> 8) & 255);
    b = static_cast<int>(v & 255);
    return true;
}

inline std::string errLine(const std::string& msg) {
    std::string s = "COLOR_ERROR:";
    for (char c : msg) s += (c == ' ' || c == ',' ) ? '_' : c;
    return s;
}

// trigger object id for a channel (old per-channel triggers need no channel field)
inline int triggerId(int ch) {
    if (ch == 1000) return 29;    // BG
    if (ch == 1001) return 30;    // ground
    if (ch == 1002) return 915;   // line
    if (ch == 1003) return 744;   // 3D line
    if (ch == 1004) return 105;   // objects
    if (ch == 1009) return 900;   // ground 2
    return 899;                   // everything else: general color trigger + channel number
}

// Is this the first word of a color command? On success *chan (0 = taken from the next word).
inline bool isCommand(const std::string& n, int* chan) {
    if (n == "color" || n == "colour") { *chan = 0; return true; }
    static const struct { const char* n; int ch; } t[] = {
        {"bg_color", 1000}, {"background_color", 1000}, {"ground_color", 1001},
        {"g1_color", 1001}, {"line_color", 1002}, {"3dl_color", 1003}, {"obj_color", 1004},
        {"object_color", 1004}, {"p1_color", 1005}, {"p2_color", 1006}, {"lbg_color", 1007},
        {"ground2_color", 1009}, {"g2_color", 1009}, {"mg_color", 1013}, {"mg2_color", 1014},
    };
    for (auto const& e : t)
        if (n == e.n) { *chan = e.ch; return true; }
    return false;
}

} // namespace detail

// Turns every color command line into "idNNN x y". Other lines are kept as they are,
// so the line count (and line numbers in error messages) never change.
inline std::string rewrite(const std::string& text) {
    pending().clear();
    rotations().clear();
#ifndef LB_NO_GEODE
    {   // measuring commands ("scan_boxes", "scan_names"): the result goes to the clipboard. A harmless one-block
        // text is returned instead, so the normal window opens (press Cancel) and does not overwrite the clipboard with an error
        std::string t = text;
        t.erase(std::remove_if(t.begin(), t.end(), [](unsigned char c) { return std::isspace(c) != 0; }), t.end());
        if (t == "scan_boxes") { lb::scanBoxes(); return "block 0 0\n"; }
        if (t == "scan_names") { lb::scanNames(); return "block 0 0\n"; }
    }
#endif
    std::map<int, int> perX;   // how many triggers are already at this x (they get different y)
    std::string out;
    out.reserve(text.size() + 64);
    size_t pos = 0;
    while (pos <= text.size()) {
        size_t nl = text.find('\n', pos);
        std::string line = text.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
        std::string work = line;
        size_t hash = work.find('#');
        if (hash != std::string::npos) work.resize(hash);
        auto toks = detail::split(work);
        int ch = 0;
        if (!toks.empty() && detail::isCommand(detail::norm(toks[0]), &ch)) {
            size_t i = 1;
            std::string bad;
            Params p;
            if (ch == 0) {
                if (i >= toks.size()) bad = "color needs a channel: bg or ground or line or obj or p1 or p2 or 1-999";
                else {
                    ch = detail::channelOf(detail::norm(toks[i]));
                    if (!ch) bad = "unknown color channel " + toks[i];
                    ++i;
                }
            }
            p.channel = ch;
            if (bad.empty()) {
                int r = 0, g = 0, b = 0;
                if (i >= toks.size()) {
                    bad = "need a color: R G B (0-255) or a name like red or 0xRRGGBB";
                } else if (detail::hexColor(toks[i], r, g, b) || detail::namedColor(detail::norm(toks[i]), r, g, b)) {
                    ++i;
                } else {
                    int a1 = 0, a2 = 0, a3 = 0;
                    if (i + 2 < toks.size() && detail::toInt(toks[i], a1) && detail::toInt(toks[i + 1], a2) &&
                        detail::toInt(toks[i + 2], a3)) {
                        if (a1 < 0 || a1 > 255 || a2 < 0 || a2 > 255 || a3 < 0 || a3 > 255)
                            bad = "R G B must be 0-255";
                        r = a1; g = a2; b = a3;
                        i += 3;
                    } else {
                        bad = "need a color: R G B (0-255) or a name like red or 0xRRGGBB";
                    }
                }
                p.r = r; p.g = g; p.b = b;
            }
            int x = 0;
            if (bad.empty()) {
                // optional: x, duration, opacity (numbers in this order) and the word "blend"
                int numIdx = 0;
                for (; i < toks.size(); ++i) {
                    std::string w = detail::norm(toks[i]);
                    if (w == "blend" || w == "blending") { p.blend = true; continue; }
                    if (numIdx == 0) {
                        if (!detail::toInt(toks[i], x) || x < 0 || x > 3000) { bad = "x must be a whole number 0-3000"; break; }
                    } else if (numIdx == 1) {
                        float d = 0;
                        if (!detail::toFloat(toks[i], d) || d < 0 || d > 60) { bad = "fade seconds must be 0-60"; break; }
                        p.duration = d;
                    } else if (numIdx == 2) {
                        float o = 0;
                        if (!detail::toFloat(toks[i], o) || o < 0 || o > 1) { bad = "opacity must be 0-1"; break; }
                        p.opacity = o;
                    } else {
                        bad = "too many values in the color line";
                        break;
                    }
                    ++numIdx;
                }
            }
            if (!bad.empty()) {
                out += detail::errLine(bad);
            } else {
                int k = perX[x]++;
                int y = 44 - k;
                if (y < 1) {
                    out += detail::errLine("too many color triggers at one x");
                } else {
                    pending()[{x, y}] = p;
                    out += "id" + std::to_string(detail::triggerId(ch)) + " " + std::to_string(x) + " " + std::to_string(y);
                }
            }
        } else {
            out += line;
            // remember the rotation of ordinary object lines: "name x y rot" (x and y may be A..B)
            if (toks.size() >= 4) {
                int rot = 0;
                auto range = [](const std::string& t, int& a, int& b) {
                    size_t d = t.find("..");
                    if (d == std::string::npos) return detail::toInt(t, a) && (b = a, true);
                    return detail::toInt(t.substr(0, d), a) && detail::toInt(t.substr(d + 2), b);
                };
                int x1 = 0, x2 = 0, y1 = 0, y2 = 0;
                if (detail::toInt(toks[3], rot) && range(toks[1], x1, x2) && range(toks[2], y1, y2) && x2 - x1 < 500 && y2 - y1 < 500)
                    for (int xx = x1; xx <= x2; ++xx)
                        for (int yy = y1; yy <= y2; ++yy) rotations()[{xx, yy}] = rot;
            }
        }
        if (nl == std::string::npos) break;
        out += '\n';
        pos = nl + 1;
    }
    return out;
}

} // namespace colors
} // namespace lb

#ifndef LB_NO_GEODE
// Applies the color settings to a color trigger the moment the editor creates it.
class $modify(LBColorsEditorLayer, LevelEditorLayer) {
    GameObject* createObject(int id, cocos2d::CCPoint pos, bool undo) {
        // Jump pads (yellow 35, blue 67, pink 140, red 1332) are drawn in the middle of
        // their cell, so they looked like they floated. Drop them to the cell bottom.
        constexpr float kPadDrop = 12.f;   // game units; 30 units = 1 cell
        cocos2d::CCPoint placeAt = pos;
        if (id == 35 || id == 67 || id == 140 || id == 1332) placeAt.y -= kPadDrop;
        {   // small solids and hazards (slabs, small spikes...) sit flush with the bottom of their cell
            float bw = 30.f, bh = 30.f;
            const char* kind = lb::kindOfId(id);
            if (kind && (std::string(kind) == "solid" || std::string(kind) == "hazard") && lb::boxes::dims(id, &bw, &bh) && bh < 29.9f) {
                int gx = static_cast<int>(std::lround((pos.x - 15.f) / 30.f));
                int gy = static_cast<int>(std::lround((pos.y - 105.f) / 30.f));
                int rot = 0;
                auto rit = lb::colors::rotations().find({gx, gy});
                if (rit != lb::colors::rotations().end()) rot = ((rit->second % 360) + 360) % 360;
                if (rot % 90 != 0) rot = 0;
                float sx = 0.f, sy = 0.f;
                lb::boxes::alignShift(bw, bh, rot, &sx, &sy);
                placeAt.x += sx * 30.f;
                placeAt.y += sy * 30.f;
            }
        }
        GameObject* obj = LevelEditorLayer::createObject(id, placeAt, undo);
        auto& pend = lb::colors::pending();
        if (!obj || pend.empty()) return obj;
        int gx = static_cast<int>(std::lround((pos.x - 15.f) / 30.f));
        int gy = static_cast<int>(std::lround((pos.y - 105.f) / 30.f));
        auto it = pend.find({gx, gy});
        if (it == pend.end()) return obj;
        auto* eo = geode::cast::typeinfo_cast<EffectGameObject*>(obj);
        if (eo) {
            auto const& p = it->second;
            eo->m_triggerTargetColor = cocos2d::ccc3(static_cast<GLubyte>(p.r), static_cast<GLubyte>(p.g), static_cast<GLubyte>(p.b));
            eo->m_duration = p.duration;
            eo->m_opacity = p.opacity;
            eo->m_usesBlending = p.blend;
            eo->m_tintGround = false;
            if (id == 899) eo->m_targetGroupID = p.channel;   // old per-channel triggers need no channel
            geode::log::info("AI Level Builder: color trigger id {} channel {} rgb {} {} {}", id, p.channel, p.r, p.g, p.b);
        } else {
            geode::log::warn("AI Level Builder: object {} is not an EffectGameObject, color not applied", id);
        }
        pend.erase(it);
        return obj;
    }
};
#endif
