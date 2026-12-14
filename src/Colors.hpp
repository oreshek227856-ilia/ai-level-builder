
#pragma once
// Level colors from text for the AI Level Builder mod.
// One color command per line. Color commands are rewritten to ordinary trigger objects.
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <map>
#include <sstream>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "Boxes.hpp"
#include "Catalog.hpp"
#include "Limits.hpp"
#include "HitboxScanner.hpp"

#ifndef LB_NO_GEODE
#include <Geode/Geode.hpp>
#include <Geode/modify/LevelEditorLayer.hpp>
#endif

#ifndef LB_NO_GEODE
namespace lb {
inline std::string scanNames() {
    return hitboxscan::scanNames();
}
    std::ostringstream out;
    auto* toolbox = ObjectToolbox::sharedState();
    int count = 0;
    for (int id = 1; id <= 2000; ++id) {
        const char* frame = toolbox ? toolbox->intKeyToFrame(id) : nullptr;
        if (!frame || !*frame) continue;
        out << id << ':' << frame << '\n';
        ++count;
    }
    std::string result = out.str();
    geode::utils::clipboard::write(result);
    geode::log::info("AI Level Builder: scan_names listed {} objects", count);
    return result;
}

inline std::string scanBoxes() {
    return hitboxscan::scanBoxes();
}
    std::ostringstream out;
    int count = 0;
    for (int id = 1; id <= 2000; ++id) {
        GameObject* object = GameObject::createWithKey(id);
        if (!object) continue;
        int type = static_cast<int>(object->m_objectType);
        if (type != 0 && type != 2 && type != 25) continue;
        object->setPosition(cocos2d::CCPoint(1000.f, 1000.f));
        cocos2d::CCRect rect = object->getObjectRect();
        out << id << ':' << type << ':' << object->m_width << ':'
            << object->m_height << ':' << object->m_objectRadius << ':'
            << object->m_customBoxOffset.x << ':' << object->m_customBoxOffset.y << ':'
            << rect.size.width << ':' << rect.size.height << ':'
            << (rect.origin.x - 1000.f) << ':' << (rect.origin.y - 1000.f) << '\n';
        ++count;
    }
    std::string result = out.str();
    geode::utils::clipboard::write(result);
    geode::log::info("AI Level Builder: scan_boxes measured {} objects", count);
    return result;
}
} // namespace lb
#endif

namespace lb::colors {

struct Params {
    int r = 255, g = 255, b = 255;
    float duration = 0.f;
    float opacity = 1.f;
    bool blend = false;
    int channel = 1000;
};

// Color-trigger settings are keyed by the trigger cell.
inline std::map<std::pair<int, int>, Params>& pending() {
    static std::map<std::pair<int, int>, Params> values;
    return values;
}

// Rotation lookup includes object ID: different objects may share a grid cell.
inline std::map<std::tuple<int, int, int>, int>& rotations() {
    static std::map<std::tuple<int, int, int>, int> values;
    return values;
}

inline void clearTransient() {
    pending().clear();
    rotations().clear();
}

namespace detail {
inline std::string norm(std::string value) {
    for (char& c : value) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (c == '-' || c == ' ') c = '_';
    }
    return value;
}

inline std::vector<std::string> split(const std::string& line) {
    std::vector<std::string> result;
    std::string token;
    for (char c : line) {
        if (c == ' ' || c == '\t' || c == ',' || c == '\r') {
            if (!token.empty()) {
                result.push_back(token);
                token.clear();
            }
        } else {
            token.push_back(c);
        }
    }
    if (!token.empty()) result.push_back(token);
    return result;
}

inline bool toInt(const std::string& s, int& value) {
    if (s.empty() || s.size() > 6) return false;
    std::size_t start = (s[0] == '-') ? 1 : 0;
    if (start >= s.size()) return false;
    for (std::size_t i = start; i < s.size(); ++i) {
        if (!std::isdigit(static_cast<unsigned char>(s[i]))) return false;
    }
    value = std::atoi(s.c_str());
    return true;
}

inline bool toFloat(const std::string& s, float& value) {
    if (s.empty() || s.size() > 10) return false;
    std::size_t start = (s[0] == '-') ? 1 : 0;
    if (start >= s.size()) return false;

    int dots = 0;
    bool hasDigit = false;
    for (std::size_t i = start; i < s.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (std::isdigit(c)) {
            hasDigit = true;
        } else if (s[i] == '.') {
            if (++dots > 1) return false;
        } else {
            return false;
        }
    }
    if (!hasDigit) return false;

    char* end = nullptr;
    const float parsed = std::strtof(s.c_str(), &end);
    if (end == s.c_str() || *end != '\0' || !std::isfinite(parsed)) return false;
    value = parsed;
    return true;
}

inline bool parseRange(const std::string& token, int& first, int& last) {
    const std::size_t dots = token.find("..");
    if (dots == std::string::npos) {
        if (!toInt(token, first)) return false;
        last = first;
        return true;
    }
    if (!toInt(token.substr(0, dots), first) ||
        !toInt(token.substr(dots + 2), last)) return false;
    if (first > last) std::swap(first, last);
    return true;
}

// IDs for the named solid/hazard entries whose rotations affect bottom alignment.
inline int rotationObjectId(const std::string& name) {
    if (name == "block") return 1;
    if (name == "spike") return 8;
    if (name == "slope") return 289;

    std::string number;
    if (name.rfind("id", 0) == 0) {
        number = name.substr(2);
    } else {
        const std::size_t underscore = name.rfind('_');
        if (underscore == std::string::npos) return -1;
        const std::string prefix = name.substr(0, underscore);
        if (prefix != "block" && prefix != "spike" &&
            prefix != "saw" && prefix != "slab") return -1;
        number = name.substr(underscore + 1);
    }

    int id = 0;
    if (!toInt(number, id) || id <= 0) return -1;
    return id;
}

inline int channelOf(const std::string& name) {
    if (name == "bg" || name == "background") return 1000;
    if (name == "ground" || name == "g" || name == "g1" || name == "ground1") return 1001;
    if (name == "line" || name == "l") return 1002;
    if (name == "3dl" || name == "outline") return 1003;
    if (name == "obj" || name == "object") return 1004;
    if (name == "p1") return 1005;
    if (name == "p2") return 1006;
    if (name == "lbg" || name == "light_bg") return 1007;
    if (name == "g2" || name == "ground2") return 1009;
    if (name == "mg" || name == "middleground") return 1013;
    if (name == "mg2" || name == "middleground2") return 1014;

    int value = 0;
    if (toInt(name, value)) {
        if ((value >= 1 && value <= 999) || value == 1000 || value == 1001 ||
            value == 1002 || value == 1003 || value == 1004 || value == 1005 ||
            value == 1006 || value == 1007 || value == 1009 ||
            value == 1013 || value == 1014) return value;
    }
    return 0;
}

inline bool namedColor(const std::string& name, int& r, int& g, int& b) {
    struct Color { const char* name; int r, g, b; };
    static const Color colors[] = {
        {"red",255,0,0},{"orange",255,128,0},{"yellow",255,255,0},
        {"lime",128,255,0},{"green",0,200,0},{"mint",0,255,128},
        {"cyan",0,255,255},{"sky",0,160,255},{"blue",0,0,255},
        {"navy",0,0,100},{"purple",128,0,255},{"magenta",255,0,255},
        {"pink",255,100,180},{"white",255,255,255},{"black",0,0,0},
        {"gray",128,128,128},{"grey",128,128,128},{"dark",30,30,30},
        {"brown",120,70,30},{"gold",255,200,0},{"teal",0,128,128}
    };
    for (const auto& color : colors) {
        if (name == color.name) {
            r = color.r; g = color.g; b = color.b;
            return true;
        }
    }
    return false;
}

inline bool hexColor(const std::string& s, int& r, int& g, int& b) {
    if (s.size() != 8 || s[0] != '0' || (s[1] != 'x' && s[1] != 'X')) return false;
    for (std::size_t i = 2; i < 8; ++i) {
        if (!std::isxdigit(static_cast<unsigned char>(s[i]))) return false;
    }
    const long value = std::strtol(s.c_str() + 2, nullptr, 16);
    r = static_cast<int>((value >> 16) & 255);
    g = static_cast<int>((value >> 8) & 255);
    b = static_cast<int>(value & 255);
    return true;
}

inline std::string errLine(const std::string& message) {
    std::string result = "COLOR_ERROR:";
    for (char c : message) result += (c == ' ' || c == ',') ? '_' : c;
    return result;
}

inline int triggerId(int channel) {
    if (channel == 1000) return 29;
    if (channel == 1001) return 30;
    if (channel == 1002) return 915;
    if (channel == 1003) return 744;
    if (channel == 1004) return 105;
    if (channel == 1009) return 900;
    return 899;
}

inline bool isCommand(const std::string& name, int* channel) {
    if (name == "color" || name == "colour") {
        *channel = 0;
        return true;
    }

    static const struct { const char* name; int channel; } commands[] = {
        {"bg_color",1000},{"background_color",1000},{"ground_color",1001},
        {"g1_color",1001},{"line_color",1002},{"3dl_color",1003},
        {"obj_color",1004},{"object_color",1004},{"p1_color",1005},
        {"p2_color",1006},{"lbg_color",1007},{"ground2_color",1009},
        {"g2_color",1009},{"mg_color",1013},{"mg2_color",1014}
    };

    for (const auto& command : commands) {
        if (name == command.name) {
            *channel = command.channel;
            return true;
        }
    }
    return false;
}
} // namespace detail

inline std::string rewrite(const std::string& text) {
    clearTransient();

    // Let the main parser report its normal input-size error without scanning a large string here.
    if (text.size() > kMaxInputBytes) return text;

#ifndef LB_NO_GEODE
    {
        std::string command = text;
        command.erase(std::remove_if(command.begin(), command.end(),
            [](unsigned char c) { return std::isspace(c) != 0; }), command.end());
        if (command == "scan_boxes") { lb::scanBoxes(); return "block 0 0\n"; }
        if (command == "scan_names") { lb::scanNames(); return "block 0 0\n"; }
    }
#endif

    std::map<int, int> perX;
    std::string output;
    output.reserve(text.size() + 64);
    std::size_t rotationCells = 0;
    std::size_t position = 0;

    while (position <= text.size()) {
        const std::size_t newline = text.find('\n', position);
        const std::string line = text.substr(position,
            newline == std::string::npos ? std::string::npos : newline - position);

        std::string work = line;
        const std::size_t comment = work.find('#');
        if (comment != std::string::npos) work.resize(comment);

        const auto tokens = detail::split(work);
        int channel = 0;

        if (!tokens.empty() && detail::isCommand(detail::norm(tokens[0]), &channel)) {
            std::size_t i = 1;
            std::string bad;
            Params params;

            if (channel == 0) {
                if (i >= tokens.size()) {
                    bad = "color needs a channel: bg or ground or line or obj or p1 or p2 or 1-999";
                } else {
                    channel = detail::channelOf(detail::norm(tokens[i]));
                    if (!channel) bad = "unknown color channel " + tokens[i];
                    ++i;
                }
            }

            params.channel = channel;

            if (bad.empty()) {
                int r = 0, g = 0, b = 0;

                if (i >= tokens.size()) {
                    bad = "need a color: R G B (0-255) or a name like red or 0xRRGGBB";
                } else if (detail::hexColor(tokens[i], r, g, b) ||
                           detail::namedColor(detail::norm(tokens[i]), r, g, b)) {
                    ++i;
                } else {
                    int r1 = 0, g1 = 0, b1 = 0;

                    if (i + 2 < tokens.size() && detail::toInt(tokens[i], r1) &&
                        detail::toInt(tokens[i + 1], g1) &&
                        detail::toInt(tokens[i + 2], b1)) {

                        if (r1 < 0 || r1 > 255 || g1 < 0 || g1 > 255 ||
                            b1 < 0 || b1 > 255) {
                            bad = "R G B must be 0-255";
                        }

                        r = r1; g = g1; b = b1;
                        i += 3;
                    } else {
                        bad = "need a color: R G B (0-255) or a name like red or 0xRRGGBB";
                    }
                }

                params.r = r;
                params.g = g;
                params.b = b;
            }

            int x = 0;

            if (bad.empty()) {
                int numberIndex = 0;

                for (; i < tokens.size(); ++i) {
                    const std::string word = detail::norm(tokens[i]);

                    if (word == "blend" || word == "blending") {
                        params.blend = true;
                        continue;
                    }

                    if (numberIndex == 0) {
                        if (!detail::toInt(tokens[i], x) || x < 0 || x > kMaxX) {
                            bad = "x must be a whole number 0-3000";
                            break;
                        }
                    } else if (numberIndex == 1) {
                        float duration = 0.f;
                        if (!detail::toFloat(tokens[i], duration) ||
                            duration < 0.f || duration > 60.f) {
                            bad = "fade seconds must be 0-60";
                            break;
                        }
                        params.duration = duration;
                    } else if (numberIndex == 2) {
                        float opacity = 0.f;
                        if (!detail::toFloat(tokens[i], opacity) ||
                            opacity < 0.f || opacity > 1.f) {
                            bad = "opacity must be 0-1";
                            break;
                        }
                        params.opacity = opacity;
                    } else {
                        bad = "too many values in the color line";
                        break;
                    }

                    ++numberIndex;
                }

                if (bad.empty() && numberIndex == 0) {
                    bad = "x coordinate is required after the color value";
                }
            }

            if (!bad.empty()) {
                output += detail::errLine(bad);
            } else {
                const int index = perX[x]++;
                const int y = 44 - index;

                if (y < 1) {
                    output += detail::errLine("too many color triggers at one x");
                } else {
                    pending()[{x, y}] = params;
                    output += "id" + std::to_string(detail::triggerId(channel)) +
                        " " + std::to_string(x) + " " + std::to_string(y);
                }
            }
        } else {
            output += line;

            // Capture validated-style rotations by (x, y, object ID), normalizing reversed ranges.
            if (tokens.size() >= 4) {
                int rotation = 0;
                int x1 = 0, x2 = 0, y1 = 0, y2 = 0;

                const int objectId =
                    detail::rotationObjectId(detail::norm(tokens[0]));

                if (objectId > 0 &&
                    detail::toInt(tokens[3], rotation) &&
                    (rotation == 0 || rotation == 90 ||
                     rotation == 180 || rotation == 270) &&
                    detail::parseRange(tokens[1], x1, x2) &&
                    detail::parseRange(tokens[2], y1, y2) &&
                    x1 >= 0 && x2 <= kMaxX &&
                    y1 >= 0 && y2 <= kMaxY) {

                    const long long area =
                        static_cast<long long>(x2 - x1 + 1) *
                        (y2 - y1 + 1);

                    if (area > 0 &&
                        area <= static_cast<long long>(
                            kMaxExpandedCells - rotationCells)) {

                        rotationCells += static_cast<std::size_t>(area);

                        for (int x = x1; x <= x2; ++x) {
                            for (int y = y1; y <= y2; ++y) {
                                rotations()[{x, y, objectId}] = rotation;
                            }
                        }
                    }
                }
            }
        }

        if (newline == std::string::npos) break;
        output += '\n';
        position = newline + 1;
    }

    return output;
}

} // namespace lb::colors

#ifndef LB_NO_GEODE
class $modify(LBColorsEditorLayer, LevelEditorLayer) {
    GameObject* createObject(int id, cocos2d::CCPoint pos, bool undo) {
        constexpr float kPadDrop = 12.f;

        cocos2d::CCPoint placeAt = pos;

        if (id == 35 || id == 67 || id == 140 || id == 1332) {
            placeAt.y -= kPadDrop;
        }

        float boxWidth = 30.f;
        float boxHeight = 30.f;

        const char* kind = lb::kindOfId(id);

        if (kind &&
            (std::string(kind) == "solid" ||
             std::string(kind) == "hazard") &&
            lb::boxes::dims(id, &boxWidth, &boxHeight)) {

            const int gx =
                static_cast<int>(std::lround((pos.x - 15.f) / 30.f));

            const int gy =
                static_cast<int>(std::lround((pos.y - 105.f) / 30.f));

            int rotation = 0;

            auto it = lb::colors::rotations().find(
                std::make_tuple(gx, gy, id)
            );

            if (it != lb::colors::rotations().end()) {
                rotation = it->second;
                lb::colors::rotations().erase(it);
            }

            const float rotatedHeight =
                (rotation == 90 || rotation == 270)
                    ? boxWidth
                    : boxHeight;

            if (rotatedHeight < 29.9f) {
                float shiftX = 0.f;
                float shiftY = 0.f;

                lb::boxes::alignShift(
                    boxWidth,
                    boxHeight,
                    rotation,
                    &shiftX,
                    &shiftY
                );

                placeAt.x += shiftX * 30.f;
                placeAt.y += shiftY * 30.f;
            }
        }

        GameObject* object =
            LevelEditorLayer::createObject(id, placeAt, undo);

        auto& pending = lb::colors::pending();

        if (!object || pending.empty()) return object;

        const int gx =
            static_cast<int>(std::lround((pos.x - 15.f) / 30.f));

        const int gy =
            static_cast<int>(std::lround((pos.y - 105.f) / 30.f));

        auto it = pending.find({gx, gy});

        if (it == pending.end()) return object;

        auto* effect =
            geode::cast::typeinfo_cast<EffectGameObject*>(object);

        if (effect) {
            const auto& params = it->second;

            effect->m_triggerTargetColor = cocos2d::ccc3(
                static_cast<GLubyte>(params.r),
                static_cast<GLubyte>(params.g),
                static_cast<GLubyte>(params.b)
            );

            effect->m_duration = params.duration;
            effect->m_opacity = params.opacity;
            effect->m_usesBlending = params.blend;
            effect->m_tintGround = false;

            // Special Geometry Dash player color channels.
            effect->m_usesPlayerColor1 = (params.channel == 1005);
            effect->m_usesPlayerColor2 = (params.channel == 1006);

            if (id == 899) {
                effect->m_targetGroupID = params.channel;
            }

            geode::log::info(
                "AI Level Builder: color trigger id {} channel {} rgb {} {} {}",
                id,
                params.channel,
                params.r,
                params.g,
                params.b
            );
        } else {
            geode::log::warn(
                "AI Level Builder: object {} is not an EffectGameObject, color not applied",
                id
            );
        }

        pending.erase(it);
        return object;
    }
};
#endif
