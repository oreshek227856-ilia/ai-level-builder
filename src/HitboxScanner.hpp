#pragma once

// AI Level Builder - Geode-backed hitbox data scanner.
// This file only reads object geometry. It does not modify gameplay collision behavior.
//
// Target API checked against geode-sdk/bindings, bindings/2.2081/GeometryDash.bro.
// Runtime output must still be collected and checked in the user's installed GD version.

#include <Geode/Geode.hpp>
#include <Geode/cocos/cocoa/CCAutoreleasePool.h>

#include "Limits.hpp"

#include <algorithm>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

namespace lb::hitboxscan {

constexpr int kFirstObjectID = 1;
constexpr float kProbeX = 1000.f;
constexpr float kProbeY = 1000.f;

inline std::string csvQuote(const std::string& value) {
    std::string out = "\"";
    for (char c : value) {
        if (c == '"') out += "\"\"";
        else out += c;
    }
    out += '"';
    return out;
}

inline void writeFloat(std::ostringstream& out, float value) {
    out << std::fixed << std::setprecision(4) << value;
}

 // A nested pool releases each temporary GameObject and its child sprites before
 // scanning the next ID, instead of retaining thousands of probes until frame end.
class ScopedScanAutoreleasePool {
public:
    ScopedScanAutoreleasePool() {
        cocos2d::CCPoolManager::sharedPoolManager()->push();
    }

    ~ScopedScanAutoreleasePool() {
        cocos2d::CCPoolManager::sharedPoolManager()->pop();
    }

    ScopedScanAutoreleasePool(const ScopedScanAutoreleasePool&) = delete;
    ScopedScanAutoreleasePool& operator=(const ScopedScanAutoreleasePool&) = delete;
};

inline std::string scanNames() {
    std::ostringstream out;
    auto* toolbox = ObjectToolbox::sharedState();

    out << "object_id,frame_name\n";
    int count = 0;

    if (!toolbox) {
        geode::log::error("AI Level Builder: ObjectToolbox is unavailable");
        return {};
    }

    for (int id = kFirstObjectID; id <= kLastObjectID; ++id) {
        if (!onlyIds.empty() && std::find(onlyIds.begin(), onlyIds.end(), id) == onlyIds.end()) continue;
        const char* frame = toolbox->intKeyToFrame(id);
        if (!frame || !*frame) continue;

        out << id << ',' << csvQuote(frame) << '\n';
        ++count;
    }

    const std::string result = out.str();
    geode::utils::clipboard::write(result);
    geode::log::info(
        "AI Level Builder: scan_names copied {} object frame names (IDs {}..{})",
        count, kFirstObjectID, kLastObjectID
    );
    return result;
}

inline std::string scanBoxes(const std::vector<int>& onlyIds = {}) {
    std::ostringstream out;
    auto* toolbox = ObjectToolbox::sharedState();

    if (!toolbox) {
        geode::log::error("AI Level Builder: ObjectToolbox is unavailable");
        return {};
    }

    // customSetup() supplies the native per-ID object type and base dimensions.
    // The verified ID catalog remains the authority for semantic classification.
    out
        << "object_id,frame_name,object_type,"
        << "base_width,base_height,object_radius,"
        << "custom_offset_x,custom_offset_y,"
        << "calculated_box_offset_x,calculated_box_offset_y,"
        << "real_position_x,real_position_y,"
        << "object_rect_x,object_rect_y,object_rect_width,object_rect_height,"
        << "rect_offset_x,rect_offset_y,"
        << "scale_x,scale_y,rotation,flip_x,flip_y,"
        << "mirrored_by_scale,rotation_aligned,"
        << "slope_is_hazard,slope_uphill\n";

    int foundFrames = 0;
    int created = 0;
    int failed = 0;

    for (int id = kFirstObjectID; id <= kLastObjectID; ++id) {
        const char* frame = toolbox->intKeyToFrame(id);
        if (!frame || !*frame) continue;

        ++foundFrames;

        ScopedScanAutoreleasePool objectPool;
        GameObject* object = GameObject::createWithKey(id);
        if (!object) {
            ++failed;
            continue;
        }

        // createWithKey() assigns the ID and creates the correct subclass, but
        // does not run the per-ID setup used by the editor. Without customSetup(),
        // object type and native dimensions can remain at sprite-frame defaults.
        // Scanning runs from EditorUI; force editor mode on this temporary object
        // so customSetup() does not create gameplay-only particles/effects.
        object->m_editorEnabled = true;
        object->customSetup();

        // GameObject::getRealPosition() reads m_positionX/m_positionY.
        // setPosition() updates the Cocos node position but does not update those
        // stored coordinates, so set both representations before reading the rect.
        object->m_positionX = kProbeX;
        object->m_positionY = kProbeY;
        object->setPosition(cocos2d::CCPoint(kProbeX, kProbeY));
        object->setObjectRectDirty(true);

        // Normalize the temporary probe so the collected rectangle is a baseline
        // measurement, not a result of a pre-existing transform.
        object->setRotation(0.f);
        object->setScaleX(1.f);
        object->setScaleY(1.f);
        object->setFlipX(false);
        object->setFlipY(false);

        // These are distinct values in Geometry Dash:
        // m_customBoxOffset is the authored/custom offset;
        // getBoxOffset() is the effective offset used by getObjectRect().
        const cocos2d::CCPoint realPosition = object->getRealPosition();
        const cocos2d::CCPoint effectiveOffset = object->getBoxOffset();
        const cocos2d::CCRect rect = object->getObjectRect();

        out
            << id << ','
            << csvQuote(frame) << ','
            << static_cast<int>(object->m_objectType) << ',';

        writeFloat(out, object->m_width); out << ',';
        writeFloat(out, object->m_height); out << ',';
        writeFloat(out, object->getObjectRadius()); out << ',';

        writeFloat(out, object->m_customBoxOffset.x); out << ',';
        writeFloat(out, object->m_customBoxOffset.y); out << ',';

        writeFloat(out, effectiveOffset.x); out << ',';
        writeFloat(out, effectiveOffset.y); out << ',';

        writeFloat(out, realPosition.x); out << ',';
        writeFloat(out, realPosition.y); out << ',';

        writeFloat(out, rect.origin.x); out << ',';
        writeFloat(out, rect.origin.y); out << ',';
        writeFloat(out, rect.size.width); out << ',';
        writeFloat(out, rect.size.height); out << ',';

        writeFloat(out, rect.origin.x - realPosition.x); out << ',';
        writeFloat(out, rect.origin.y - realPosition.y); out << ',';

        writeFloat(out, object->getScaleX()); out << ',';
        writeFloat(out, object->getScaleY()); out << ',';
        writeFloat(out, object->getRotation()); out << ',';

        out << (object->isFlipX() ? 1 : 0) << ',';
        out << (object->isFlipY() ? 1 : 0) << ',';
        out << (object->m_isMirroredByScale ? 1 : 0) << ',';
        out << (object->m_isRotationAligned ? 1 : 0) << ',';
        out << (object->m_slopeIsHazard ? 1 : 0) << ',';
        out << (object->m_slopeUphill ? 1 : 0) << '\n';

        ++created;
    }

    const std::string result = out.str();
    geode::utils::clipboard::write(result);

    geode::log::info(
        "AI Level Builder: scan_boxes copied {} records; {} IDs had frames; {} objects created; {} creation failures",
        created, foundFrames, created, failed
    );

    return result;
}

} // namespace lb::hitboxscan
