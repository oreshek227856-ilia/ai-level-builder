#include <Geode/Geode.hpp>
#include <Geode/modify/EditorUI.hpp>
#include "Sim.hpp"
#include "DragButton.hpp"
#include "Parser.hpp"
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
            scanCommand == "scan_orb_boxes" ||
            scanCommand == "scan_names") {

            const std::string csv =
                scanCommand == "scan_names"
                    ? lb::hitboxscan::scanNames()
                    : scanCommand == "scan_orb_boxes"
                        ? lb::hitboxscan::scanBoxes({35, 36, 67, 84, 140, 141, 1332, 1333})
                        : lb::hitboxscan::scanBoxes();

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