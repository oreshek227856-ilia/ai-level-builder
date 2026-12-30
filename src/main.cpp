#include <Geode/Geode.hpp>
#include <Geode/modify/EditorUI.hpp>
#include "Sim.hpp"
#include "DragButton.hpp"
#include "Catalog.hpp"
#include "Limits.hpp"
#include "Colors.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <map>
#include <sstream>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace lb {

constexpr float kCell = 30.f;
constexpr float kHalf = 15.f;

struct ObjectDef {
    const char* name;
    int id;
    const char* kind;
};

inline const std::vector<ObjectDef>& objectTable() {
    static const std::vector<ObjectDef> t = {
        {"block", 1, "solid"},
        {"slope", 289, "solid"},
        {"spike", 8, "hazard"},
        {"yellow_orb", 36, "orb"},
        {"blue_orb", 84, "orb"},
        {"pink_orb", 141, "orb"},
        {"red_orb", 1333, "orb"},
        {"blue_pad", 67, "pad"},
        {"pink_pad", 140, "pad"},
        {"red_pad", 1332, "pad"},
        {"gravity_normal", 10, "portal"},
        {"gravity_flip", 11, "portal"},
        {"cube_portal", 12, "portal"},
        {"ship_portal", 13, "portal"},
        {"ufo_portal", 111, "portal"},
        {"wave_portal", 660, "portal"},
        {"robot_portal", 745, "portal"},
        {"swing_portal", 1933, "portal"},
        {"size_normal", 99, "portal"},
        {"size_mini", 101, "portal"},
        {"dual_on", 286, "portal"},
        {"dual_off", 287, "portal"},
        {"speed_slow", 200, "portal"},
        {"speed_normal", 201, "portal"},
        {"speed_fast", 202, "portal"},
        {"speed_faster", 203, "portal"},
        {"speed_fastest", 1334, "portal"},
        {"ball_portal", 47, "portal"},
        {"spider_portal", 1331, "portal"},
        {"mirror_on", 45, "portal"},
        {"mirror_off", 46, "portal"},
        {"yellow_pad", 35, "pad"},
        {"green_orb", 1022, "orb"},
        {"black_orb", 1330, "orb"},
        {"dash_orb", 1704, "orb"},
        {"pink_dash_orb", 1751, "orb"},
        {"block_2", 2, "solid"},
        {"block_3", 3, "solid"},
        {"block_4", 4, "solid"},
        {"deco_5", 5, "decor"},
        {"block_6", 6, "solid"},
        {"block_7", 7, "solid"},
        {"slab_40", 40, "solid"},
        {"spike_9", 9, "hazard"},
        {"spike_39", 39, "hazard"},
        {"spike_103", 103, "hazard"},
        {"spike_392", 392, "hazard"},
        {"saw_88", 88, "hazard"},
        {"saw_89", 89, "hazard"},
        {"saw_98", 98, "hazard"},
    };
    return t;
}

struct Placed {
    std::string name;
    int id;
    int gx;
    int gy;
    int rot;
};

struct Issue {
    int line;
    std::string msg;
};

struct ParseResult {
    std::vector<Placed> objects;
    std::vector<Issue> errors;
    std::vector<std::string> warnings;

    bool ok() const {
        return errors.empty() && !objects.empty();
    }
};

namespace detail {

inline bool parseInt(const std::string& s, int& out) {
    if (s.empty()) return false;

    char* end = nullptr;
    long v = std::strtol(s.c_str(), &end, 10);

    if (end == s.c_str() || *end != '\0') return false;
    if (v < -1000000 || v > 1000000) return false;

    out = static_cast<int>(v);
    return true;
}

inline bool parseRange(const std::string& s, int& a, int& b) {
    auto pos = s.find("..");

    if (pos == std::string::npos) {
        if (!parseInt(s, a)) return false;
        b = a;
        return true;
    }

    if (!parseInt(s.substr(0, pos), a)) return false;
    if (!parseInt(s.substr(pos + 2), b)) return false;

    if (a > b) std::swap(a, b);
    return true;
}

inline std::string normalizeName(std::string s) {
    for (auto& c : s) {
        c = static_cast<char>(
            std::tolower(static_cast<unsigned char>(c))
        );

        if (c == '-' || c == ' ') c = '_';
    }

    return s;
}

inline std::vector<std::string> tokenize(const std::string& line) {
    std::vector<std::string> out;
    std::string cur;

    for (char c : line) {
        if (c == ' ' || c == '\t' || c == ',' || c == '\r') {
            if (!cur.empty()) {
                out.push_back(cur);
                cur.clear();
            }
        } else {
            cur.push_back(c);
        }
    }

    if (!cur.empty()) out.push_back(cur);
    return out;
}

} // namespace detail

inline ParseResult parse(const std::string& text) {
    ParseResult r;

    if (text.size() > kMaxInputBytes) {
        r.errors.push_back({0, "input too large (maximum 64 KiB)"});
        return r;
    }

    std::size_t lineCount = 0;
    std::size_t lineStart = 0;

    for (std::size_t i = 0; i <= text.size(); ++i) {
        if (i == text.size() || text[i] == '\n') {
            ++lineCount;

            if (lineCount > kMaxLines) {
                r.errors.push_back({0, "too many lines (maximum 1024)"});
                return r;
            }

            if (i - lineStart > kMaxLineBytes) {
                r.errors.push_back({0, "line too long (maximum 1024 bytes)"});
                return r;
            }

            lineStart = i + 1;
        }
    }

    std::unordered_map<std::string, const ObjectDef*> byName;

    for (auto const& d : objectTable()) {
        byName[d.name] = &d;
    }

    std::map<std::pair<int, int>, std::vector<const ObjectDef*>> cells;

    std::istringstream in(text);
    std::string line;
    int ln = 0;
    bool tooMany = false;
    std::size_t expandedCells = 0;

    while (std::getline(in, line)) {
        ++ln;

        if (auto h = line.find('#'); h != std::string::npos) {
            line.erase(h);
        }

        auto toks = detail::tokenize(line);

        if (toks.empty()) continue;
        if (toks[0].rfind("```", 0) == 0) continue;

        if (toks[0].rfind("COLOR_ERROR:", 0) == 0) {
            std::string message = toks[0].substr(12);

            for (char& ch : message) {
                if (ch == '_') ch = ' ';
            }

            r.errors.push_back({ln, "color: " + message});
            continue;
        }

        if (detail::normalizeName(toks[0]) == "scan_ids") {
            r.errors.push_back({
                ln,
                "scan_ids is disabled in normal level input"
            });
            continue;
        }

        if (toks.size() < 3 || toks.size() > 4) {
            r.errors.push_back({
                ln,
                "expected: name x y [rotation]"
            });
            continue;
        }

        auto name = detail::normalizeName(toks[0]);

        const ObjectDef* def = nullptr;
        auto it = byName.find(name);

        if (it != byName.end()) {
            def = it->second;
        } else {
            int rawId = 0;

            if (name.size() > 2 &&
                name.rfind("id", 0) == 0 &&
                detail::parseInt(name.substr(2), rawId) &&
                rawId >= 1 && rawId <= 4500) {

                const char* rk = kindOfId(rawId);

                if (!rk) {
                    r.errors.push_back({
                        ln,
                        "id " + std::to_string(rawId) + " is not in the verified catalog (object type unknown)"
                    });
                    continue;
                }

                static std::map<int, std::pair<std::string, ObjectDef>> rawDefs;
                auto& slot = rawDefs[rawId];

                if (slot.first.empty()) {
                    slot.first = "id" + std::to_string(rawId);
                    slot.second = ObjectDef{nullptr, rawId, rk};
                    slot.second.name = slot.first.c_str();
                }

                def = &slot.second;
            } else {
                r.errors.push_back({
                    ln,
                    "unknown object '" + toks[0] + "'"
                });
                continue;
            }
        }

        int x1, x2, y1, y2;

        if (!detail::parseRange(toks[1], x1, x2)) {
            r.errors.push_back({ln, "bad x '" + toks[1] + "'"});
            continue;
        }

        if (!detail::parseRange(toks[2], y1, y2)) {
            r.errors.push_back({ln, "bad y '" + toks[2] + "'"});
            continue;
        }

        if (x1 < 0 || x2 > kMaxX) {
            r.errors.push_back({
                ln,
                "x out of range 0.." + std::to_string(kMaxX)
            });
            continue;
        }

        if (y1 < 0 || y2 > kMaxY) {
            r.errors.push_back({
                ln,
                "y out of range 0.." + std::to_string(kMaxY)
            });
            continue;
        }

        int rot = 0;

        if (toks.size() == 4) {
            if (!detail::parseInt(toks[3], rot) ||
                (rot != 0 && rot != 90 && rot != 180 && rot != 270)) {

                r.errors.push_back({
                    ln,
                    "rotation must be 0, 90, 180 or 270"
                });
                continue;
            }
        }

        long long area =
            static_cast<long long>(x2 - x1 + 1) *
            (y2 - y1 + 1);

        if (area > static_cast<long long>(kMaxObjects)) {
            r.errors.push_back({
                ln,
                "area too big (" + std::to_string(area) + " objects)"
            });
            continue;
        }

        if (area >
            static_cast<long long>(kMaxExpandedCells - expandedCells)) {

            r.errors.push_back({
                ln,
                "too many expanded cells (limit " +
                std::to_string(kMaxExpandedCells) + ")"
            });
            return r;
        }

        expandedCells += static_cast<std::size_t>(area);

        for (int gx = x1; gx <= x2 && !tooMany; ++gx) {
            for (int gy = y1; gy <= y2; ++gy) {
                auto& here = cells[{gx, gy}];

                bool dup = false;
                bool clash = false;

                for (auto const* o : here) {
                    if (o->id == def->id) {
                        dup = true;
                    }

                    std::string k1 = o->kind;
                    std::string k2 = def->kind;

                    if ((k1 == "solid" && k2 == "hazard") ||
                        (k1 == "hazard" && k2 == "solid")) {
                        clash = true;
                    }
                }

                if (dup) {
                    r.warnings.push_back(
                        "line " + std::to_string(ln) +
                        ": duplicate " + def->name +
                        " at " + std::to_string(gx) + "," +
                        std::to_string(gy) + " skipped"
                    );
                    continue;
                }

                if (clash) {
                    r.errors.push_back({
                        ln,
                        std::string(def->name) +
                        " overlaps a solid/spike at " +
                        std::to_string(gx) + "," +
                        std::to_string(gy)
                    });
                    continue;
                }

                if (r.objects.size() >= kMaxObjects) {
                    tooMany = true;
                    break;
                }

                here.push_back(def);

                r.objects.push_back({
                    def->name,
                    def->id,
                    gx,
                    gy,
                    rot
                });
            }
        }
    }

    if (tooMany) {
        r.errors.push_back({
            0,
            "too many objects (limit " +
            std::to_string(kMaxObjects) +
            " per paste)"
        });
    }

    if (r.objects.empty() && r.errors.empty()) {
        r.errors.push_back({0, "no objects found"});
    }

    std::stable_sort(
        r.objects.begin(),
        r.objects.end(),
        [](Placed const& a, Placed const& b) {
            return a.gx != b.gx
                ? a.gx < b.gx
                : a.gy < b.gy;
        }
    );

    return r;
}

inline std::string summarize(ParseResult const& r) {
    std::map<std::string, int> counts;
    int maxX = 0;

    for (auto const& o : r.objects) {
        counts[o.name]++;
        maxX = std::max(maxX, o.gx);
    }

    std::string s =
        std::to_string(r.objects.size()) +
        " objects, length " +
        std::to_string(maxX + 1) +
        " cells\n";

    for (auto const& [n, c] : counts) {
        s += n + ": " + std::to_string(c) + "\n";
    }

    if (!r.warnings.empty()) {
        s += std::to_string(r.warnings.size()) + " warning(s)\n";
    }

    return s;
}

inline std::string warningText(ParseResult const& r) {
    if (r.warnings.empty()) return "";

    std::string s = "Warnings:\n";
    const std::size_t shown = std::min<std::size_t>(r.warnings.size(), 4);
    for (std::size_t i = 0; i < shown; ++i) s += r.warnings[i] + "\n";
    if (r.warnings.size() > shown) s += "... and " + std::to_string(r.warnings.size() - shown) + " more warning(s)\n";
    return s;
}

inline std::string errorText(ParseResult const& r) {
    std::string s;

    for (auto const& e : r.errors) {
        s += (e.line > 0
            ? "line " + std::to_string(e.line) + ": "
            : std::string()) + e.msg + "\n";
    }

    return s;
}

inline float cellToX(int gx) {
    return gx * kCell + kHalf;
}

inline float cellToY(int gy) {
    return gy * kCell + kHalf + 90.f;
}

} // namespace lb

using namespace geode::prelude;

class $modify(LBEditorUI, EditorUI) {
    bool init(LevelEditorLayer* editorLayer) {
        if (!EditorUI::init(editorLayer)) return false;

        auto winSize = CCDirector::get()->getWinSize();

        float bx = Mod::get()->getSavedValue<float>(
            "ai-btn-x",
            winSize.width - 40.f
        );

        float by = Mod::get()->getSavedValue<float>(
            "ai-btn-y",
            winSize.height - 90.f
        );

        auto spr = ButtonSprite::create("AI");

        auto drag = DragButton::create(
            spr,
            ccp(bx, by),
            [this]() {
                this->onAIBuild(nullptr);
            }
        );

        drag->setID("ai-builder-button"_spr);
        this->addChild(drag, 100);

        return true;
    }

    void onAIBuild(CCObject*) {
        std::string text = utils::clipboard::read();

        if (text.empty()) {
            FLAlertLayer::create(
                "AI Level Builder",
                "The clipboard is empty.\nCopy the level text first, then press this button.",
                "OK"
            )->show();

            return;
        }

        // Scanner commands are standalone actions.
        // They must never be converted into a fake level object
        // or sent through the normal level parser.
        std::string scanCommand = text;

        scanCommand.erase(
            std::remove_if(
                scanCommand.begin(),
                scanCommand.end(),
                [](unsigned char c) {
                    return std::isspace(c) != 0;
                }
            ),
            scanCommand.end()
        );

        std::transform(
            scanCommand.begin(),
            scanCommand.end(),
            scanCommand.begin(),
            [](unsigned char c) {
                return static_cast<char>(std::tolower(c));
            }
        );

        if (scanCommand == "scan_boxes" ||
            scanCommand == "scan_names") {

            const std::string csv =
                scanCommand == "scan_boxes"
                    ? lb::scanBoxes()
                    : lb::scanNames();

            lb::colors::clearTransient();

            if (csv.empty()) {
                FLAlertLayer::create(
                    "AI Level Builder: scan failed",
                    "The object scanner could not access the Geometry Dash object toolbox. No level objects were placed. Check the Geode log for details.",
                    "OK"
                )->show();

                return;
            }

            std::size_t records = static_cast<std::size_t>(
                std::count(csv.begin(), csv.end(), '\n')
            );

            if (records > 0) {
                --records;
            }

            FLAlertLayer::create(
                "AI Level Builder: scan complete",
                "Copied " + std::to_string(records) +
                    " CSV records to the clipboard. No level objects were placed. Paste the CSV into a text file if you want to save the scan.",
                "OK"
            )->show();

            return;
        }

        auto result = lb::parse(lb::colors::rewrite(text));

        if (!result.ok()) {
            lb::colors::clearTransient();

            std::string shown;
            int n = 0;

            for (auto const& e : result.errors) {
                if (n++ >= 6) {
                    shown += "...\n";
                    break;
                }

                shown += (
                    e.line > 0
                    ? "line " + std::to_string(e.line) + ": "
                    : std::string()
                ) + e.msg + "\n";
            }

            shown += "\nNothing was placed. Your clipboard was not changed.";

            FLAlertLayer::create(
                "AI Level Builder: errors",
                shown,
                "OK"
            )->show();

            return;
        }

        auto objects = result.objects;
        Ref<LevelEditorLayer> layer = m_editorLayer;

        createQuickPopup(
            "AI Level Builder",
            lb::sim::playText(result.objects) +
                lb::sim::shortSummary(result.objects) +
                lb::warningText(result) +
                "\nPlace these objects in the editor?",
            "Cancel",
            "Place",
            [objects, layer](FLAlertLayer*, bool place) {
                if (!place) {
                    lb::colors::clearTransient();
                    return;
                }

                if (!layer || !layer->m_editorUI ||
                    layer->m_playbackMode != PlaybackMode::Not) {
                    lb::colors::clearTransient();
                    FLAlertLayer::create(
                        "AI Level Builder",
                        "The editor is no longer ready for placement. Stop playtesting and reopen the editor, then try again. Nothing was placed.",
                        "OK"
                    )->show();
                    return;
                }

                // Keep every object created during this operation in one array.
                // The Colors hook also records nested helper objects created by addSpecial.
                auto created = CCArray::create();
                int placed = 0;

                {
                    lb::colors::ScopedObjectBatch batch(created);

                    for (auto const& o : objects) {
                        CCPoint pos = {
                            lb::cellToX(o.gx),
                            lb::cellToY(o.gy)
                        };

                        // noUndo=true prevents one undo record per object. The batch
                        // gets a single UndoCommand::Paste entry below.
                        auto obj = layer->createObject(o.id, pos, true);

                        if (!obj) continue;

                        if (o.rot != 0) {
                            obj->setRotation(static_cast<float>(o.rot));
                        }

                        ++placed;
                    }
                }

                lb::colors::clearTransient();

                bool groupedUndo = false;
                if (created->count() > 0) {
                    if (auto undo = UndoObject::createWithArray(created, UndoCommand::Paste)) {
                        layer->addToUndoList(undo, false);
                        groupedUndo = true;

                        layer->m_editorUI->deselectAll();
                        layer->m_editorUI->selectObjects(created, true);
                        layer->m_editorUI->updateButtons();
                        layer->m_editorUI->updateObjectInfoLabel();
                    }
                }

                std::string status =
                    "Placed " + std::to_string(placed) +
                    " of " + std::to_string(objects.size()) + " planned objects. ";

                if (groupedUndo) {
                    status += "All generated objects, including editor-created helpers, are grouped into one Undo step.";
                } else if (created->count() > 0) {
                    status += "WARNING: the objects were created, but the editor could not register the grouped Undo operation.";
                } else {
                    status += "No objects could be placed.";
                }

                FLAlertLayer::create(
                    "AI Level Builder",
                    status,
                    "OK"
                )->show();
            }
        );
    }
};