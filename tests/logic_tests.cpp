#include "Sim.hpp"
#include "Parser.hpp"

#include <iostream>
#include <string>
#include <unordered_map>
#include <vector>

namespace {

int failures = 0;

void expect(bool condition, const char* message) {
    if (condition) return;
    std::cerr << "FAIL: " << message << '\n';
    ++failures;
}

} // namespace

int main() {
    using namespace lb;
    using namespace lb::sim;

    expect(std::string(kindForType(21)) == "solid", "Breakable objects are classified as solid");
    expect(std::string(kindForType(39)) == "solid", "CollisionObject objects are classified as solid");
    expect(std::string(kindForType(43)) == "orb", "SpiderOrb objects are classified as orbs");
    expect(std::string(kindForType(44)) == "pad", "SpiderPad objects are classified as pads");
    expect(std::string(kindForType(45)) == "trigger", "EnterEffectObject objects are classified as triggers");
    expect(std::string(kindForType(46)) == "orb", "TeleportOrb objects are classified as orbs");
    expect(std::string(kindForType(47)) == "hazard", "AnimatedHazard objects are classified as hazards");
    expect(lb::sim::detail::rawIdType("id918") == 47, "known animated-hazard ID resolves to its object type");
    expect(kindOfId(918) && std::string(kindOfId(918)) == "hazard",
           "known animated-hazard ID is accepted as a hazard");

    const Result empty = check({}, 0.f);
    expect(empty.ok, "empty modeled section is passable");

    lb::sim::detail::State closeA;
    lb::sim::detail::State closeB;
    closeA.y = 1.0001f;
    closeB.y = 1.0003f;
    expect(lb::sim::detail::stateKey(closeA) != lb::sim::detail::stateKey(closeB),
           "state identity preserves the simulator's 1e-4 position precision");
    closeB = closeA;
    closeB.usedOrbs = {1};
    expect(lb::sim::detail::stateKey(closeA) != lb::sim::detail::stateKey(closeB),
           "state identity includes orb activation history");
    closeB = closeA;
    closeB.usedPads = {1};
    expect(lb::sim::detail::stateKey(closeA) != lb::sim::detail::stateKey(closeB),
           "state identity includes pad activation history");
    closeB = closeA;
    closeB.gr = false;
    expect(lb::sim::detail::stateKey(closeA) != lb::sim::detail::stateKey(closeB),
           "state identity includes grounded state");
    closeB = closeA;
    closeB.jumpHeld = true;
    expect(lb::sim::detail::stateKey(closeA) != lb::sim::detail::stateKey(closeB),
           "state identity includes held jump input");
    closeB = closeA;
    closeB.touchingOrbs = {1};
    expect(lb::sim::detail::stateKey(closeA) != lb::sim::detail::stateKey(closeB),
           "state identity includes pending orb contacts");

    const Result longTrack = check({Obj{"block", 3000, 0, 0}}, 0.f);
    expect(longTrack.exploredTransitions <= kMaxTransitionsPerCheck,
           "long simulator searches never exceed the configured transition budget");
    expect(!longTrack.workLimited || (!longTrack.ok && longTrack.incomplete),
           "any long-track search stopped by the CPU budget is reported as inconclusive");

    const Result forcedBudget = check({Obj{"block", 3000, 0, 0}}, 0.f, 1);
    expect(forcedBudget.workLimited && !forcedBudget.ok && forcedBudget.incomplete &&
           forcedBudget.exploredTransitions == 1,
           "an exhausted CPU budget stops the search and marks the result inconclusive");

    const Result singleBlock = check({Obj{"block", 0, 0, 0}}, 0.f);
    expect(singleBlock.ok, "a single ground block can be crossed by a jump");

    std::vector<Obj> tallWall;
    for (int y = 0; y <= 45; ++y) tallWall.push_back(Obj{"block", 0, y, 0});
    const Result wall = check(tallWall, 0.f);
    expect(!wall.ok, "a full-height wall blocks the modeled path");

    const Result otherSlope = check({Obj{"id291", 5, 0, 0}}, 0.f);
    expect(otherSlope.approx > 0, "non-reference slope geometry is explicitly marked approximate");

    const Result standardSpike = check({Obj{"spike", 5, 0, 0}}, 0.f);
    expect(standardSpike.approx > 0, "standard spike collision envelope is marked approximate");

    expect(lb::sim::detail::isSawObject("saw_88"),
           "named saw identity is retained even when its dimensions are not square");
    expect(lb::sim::detail::isSawObject("id88"),
           "raw saw ID identity is retained even when its dimensions are not square");
    bool sawKnown = false;
    const auto saw88 = lb::sim::detail::hazardRect(88, 0, 0, 0, &sawKnown, true);
    expect(sawKnown && (saw88.x1 - saw88.x0) > 1.0f,
           "the elongated saw uses the saw-sized hazard envelope, not the narrow spike envelope");

    const Result speedPortal = check({Obj{"speed_fast", 5, 0, 0}}, 0.f);
    const Result rawSpeedPortal = check({Obj{"id202", 5, 0, 0}}, 0.f);
    expect(rawSpeedPortal.workLimited == false &&
           rawSpeedPortal.approx > 0,
           "raw speed portal ID is recognized and handled as an approximate speed portal");
    expect(speedPortal.approx > 0,
           "speed portal x-only activation is explicitly marked approximate");

    std::vector<std::uint64_t> activationBits(2, 0);
    expect(!lb::sim::detail::wasActivated(activationBits, 65),
           "an orb or pad starts unused in the per-path activation set");
    lb::sim::detail::markActivated(activationBits, 65);
    expect(lb::sim::detail::wasActivated(activationBits, 65) &&
           !lb::sim::detail::wasActivated(activationBits, 64),
           "activation history marks only the selected object across bitset words");
    lb::sim::detail::markActivated(activationBits, -1);
    expect(lb::sim::detail::wasActivated(activationBits, 65),
           "invalid activation indices do not corrupt activation history");

    const Result orb = check({Obj{"yellow_orb", 5, 0, 0}}, 0.f);
    expect(orb.assumesDefaultOneShot,
           "orb checks disclose that Multi Activate is not represented by the current input");
    const Result pad = check({Obj{"yellow_pad", 5, 0, 0}}, 0.f);
    expect(pad.assumesDefaultOneShot,
           "pad checks disclose that Multi Activate is not represented by the current input");
    expect(orb.approx > 0, "orb activation timing/player-box model is marked approximate");

    const auto yellowOrbRect = lb::sim::detail::activationRectFor("yellow_orb", 5, 0, true);
    expect(std::fabs((yellowOrbRect.x1 - yellowOrbRect.x0) - 1.2f) < 1e-5f &&
           std::fabs((yellowOrbRect.y1 - yellowOrbRect.y0) - 1.2f) < 1e-5f,
           "yellow orb activation rectangle uses the measured 36x36 game-unit box");
    expect(lb::sim::detail::overlapsPlayerRect(yellowOrbRect, 6.05f, 0.f),
           "cube box overlaps the measured orb rectangle at a 1.05-cell center offset");
    expect(!lb::sim::detail::overlapsPlayerRect(yellowOrbRect, 6.11f, 0.f),
           "cube box does not overlap the measured orb rectangle beyond the 1.1-cell boundary");

    const auto yellowPadRect = lb::sim::detail::activationRectFor("yellow_pad", 5, 0, false);
    const auto pinkPadRect = lb::sim::detail::activationRectFor("id140", 5, 0, false);
    const auto redPadRect = lb::sim::detail::activationRectFor("id1332", 5, 0, false);
    expect(std::fabs((yellowPadRect.x1 - yellowPadRect.x0) - (25.f / 30.f)) < 1e-5f &&
           std::fabs((yellowPadRect.y1 - yellowPadRect.y0) - (4.f / 30.f)) < 1e-5f,
           "yellow pad uses its measured 25x4 activation rectangle");
    const float expectedPadCenterY = 0.5f - (12.f / 30.f);
    expect(std::fabs((yellowPadRect.y0 + yellowPadRect.y1) * 0.5f - expectedPadCenterY) < 1e-5f,
           "yellow pad activation rectangle includes the editor's 12-unit placement drop");
    expect(std::fabs((pinkPadRect.x1 - pinkPadRect.x0) - (25.f / 30.f)) < 1e-5f &&
           std::fabs((pinkPadRect.y1 - pinkPadRect.y0) - (5.f / 30.f)) < 1e-5f,
           "pink pad uses its measured 25x5 activation rectangle");
    expect(std::fabs((redPadRect.x1 - redPadRect.x0) - (29.f / 30.f)) < 1e-5f &&
           std::fabs((redPadRect.y1 - redPadRect.y0) - (7.f / 30.f)) < 1e-5f,
           "red pad uses its measured 29x7 activation rectangle");

    using lb::sim::detail::Thing;
    using lb::sim::detail::State;
    const std::vector<Thing> testOrbs{{5, 0, 1.f, yellowOrbRect}};
    const std::unordered_map<int, std::vector<lb::sim::detail::ActivationRef>> testOrbOrder{{
        5, {{true, 0}}
    }};

    const std::vector<Thing> overlappingOrbs{
        {5, 0, 1.f, yellowOrbRect},
        {5, 0, 0.72f, yellowOrbRect}
    };
    const std::unordered_map<int, std::vector<lb::sim::detail::ActivationRef>> overlappingOrbOrder{{
        5, {{true, 0}, {true, 1}}
    }};
    State overlappingOrbPass;
    overlappingOrbPass.gr = false;
    overlappingOrbPass.jumpHeld = true;
    lb::sim::detail::detectActivationContacts(
        overlappingOrbPass, overlappingOrbs, {}, overlappingOrbOrder, 6.05f, 0.f
    );
    expect(lb::sim::detail::wasActivated(overlappingOrbPass.usedOrbs, 0) &&
           !lb::sim::detail::wasActivated(overlappingOrbPass.usedOrbs, 1) &&
           std::fabs(overlappingOrbPass.vy - lb::sim::kV0) < 1e-5f,
           "only the first eligible ordinary orb activates in one collision pass");

    const std::vector<Thing> orderedTestPads{{
        5, 0, 16.f / 11.180032f,
        lb::sim::detail::activationRectFor("yellow_pad", 5, 0, false)
    }};
    State padThenOrb;
    padThenOrb.gr = false;
    padThenOrb.jumpHeld = true;
    const std::unordered_map<int, std::vector<lb::sim::detail::ActivationRef>> padThenOrbOrder{{
        5, {{false, 0}, {true, 0}}
    }};
    lb::sim::detail::detectActivationContacts(
        padThenOrb, testOrbs, orderedTestPads, padThenOrbOrder, 5.1f, 0.f
    );
    expect(std::fabs(padThenOrb.vy - lb::sim::kV0) < 1e-5f &&
           lb::sim::detail::wasActivated(padThenOrb.usedPads, 0) &&
           lb::sim::detail::wasActivated(padThenOrb.usedOrbs, 0),
           "a later orb in collision order overrides an earlier pad velocity");

    State orbThenPad;
    orbThenPad.gr = false;
    orbThenPad.jumpHeld = true;
    const std::unordered_map<int, std::vector<lb::sim::detail::ActivationRef>> orbThenPadOrder{{
        5, {{true, 0}, {false, 0}}
    }};
    lb::sim::detail::detectActivationContacts(
        orbThenPad, testOrbs, orderedTestPads, orbThenPadOrder, 5.1f, 0.f
    );
    expect(std::fabs(orbThenPad.vy - (16.f / 30.f)) < 1e-5f &&
           lb::sim::detail::wasActivated(orbThenPad.usedPads, 0) &&
           lb::sim::detail::wasActivated(orbThenPad.usedOrbs, 0),
           "a later pad in collision order overrides an earlier orb velocity");

    State touchingOrb;
    touchingOrb.touchingOrbs.resize(1);
    lb::sim::detail::markActivated(touchingOrb.touchingOrbs, 0);
    expect(lb::sim::detail::pressJump(touchingOrb, testOrbs) &&
           lb::sim::detail::wasActivated(touchingOrb.usedOrbs, 0) &&
           !touchingOrb.gr && std::fabs(touchingOrb.vy - lb::sim::kV0) < 1e-5f,
           "pressing while touching a previously detected orb activates it immediately");

    State bufferedOrb;
    bufferedOrb.gr = false;
    expect(!lb::sim::detail::pressJump(bufferedOrb, testOrbs) && bufferedOrb.jumpHeld,
           "an airborne press is buffered instead of being discarded");
    lb::sim::detail::detectActivationContacts(bufferedOrb, testOrbs, {}, testOrbOrder, 6.05f, 0.f);
    expect(lb::sim::detail::wasActivated(bufferedOrb.usedOrbs, 0) &&
           std::fabs(bufferedOrb.vy - lb::sim::kV0) < 1e-5f,
           "a buffered held press activates an orb when collision is detected");

    State releasedBeforeContact;
    releasedBeforeContact.gr = false;
    lb::sim::detail::pressJump(releasedBeforeContact, testOrbs);
    lb::sim::detail::releaseJump(releasedBeforeContact);
    lb::sim::detail::detectActivationContacts(releasedBeforeContact, testOrbs, {}, testOrbOrder, 6.05f, 0.f);
    expect(!lb::sim::detail::wasActivated(releasedBeforeContact.usedOrbs, 0) &&
           lb::sim::detail::wasActivated(releasedBeforeContact.touchingOrbs, 0),
           "releasing before orb contact cancels the buffered activation");

    State staleOrbContact;
    staleOrbContact.touchingOrbs.resize(1);
    lb::sim::detail::markActivated(staleOrbContact.touchingOrbs, 0);
    lb::sim::detail::detectActivationContacts(
        staleOrbContact, testOrbs, {}, testOrbOrder, 20.f, 0.f
    );
    expect(!lb::sim::detail::wasActivated(staleOrbContact.touchingOrbs, 0) &&
           !lb::sim::detail::wasActivated(staleOrbContact.usedOrbs, 0),
           "an orb contact is cleared when the player leaves it before the next collision pass");

    const std::vector<Thing> testPads{{5, 0, 16.f / 11.180032f,
        lb::sim::detail::activationRectFor("yellow_pad", 5, 0, false)}};
    const std::unordered_map<int, std::vector<lb::sim::detail::ActivationRef>> testPadOrder{{
        5, {{false, 0}}
    }};
    State automaticPad;
    lb::sim::detail::detectActivationContacts(automaticPad, {}, testPads, testPadOrder, 5.1f, 0.f);
    expect(lb::sim::detail::wasActivated(automaticPad.usedPads, 0) &&
           !automaticPad.gr && std::fabs(automaticPad.vy - 16.f / 30.f) < 1e-5f,
           "a pad activates automatically on collision without a jump press");

    const Result rawYellowOrb = check({Obj{"id36", 5, 0, 0}}, 0.f);
    expect(rawYellowOrb.skipped.empty() && rawYellowOrb.approx > 0,
           "raw yellow-orb ID uses the same approximate model as its named form");
    const Result rawPinkOrb = check({Obj{"id141", 5, 0, 0}}, 0.f);
    expect(rawPinkOrb.skipped.empty() && rawPinkOrb.approx > 0,
           "raw pink-orb ID uses the same approximate model as its named form");
    const Result rawRedOrb = check({Obj{"id1333", 5, 0, 0}}, 0.f);
    expect(rawRedOrb.skipped.empty() && rawRedOrb.approx > 0,
           "raw red-orb ID uses the same approximate model as its named form");

    const Result unsupportedBlueOrb = check({Obj{"id84", 5, 0, 0}}, 0.f);
    expect(unsupportedBlueOrb.skipped.find("id84") != std::string::npos,
           "unsupported gravity orb is explicitly reported instead of treated as a jump orb");

    const Result rawYellowPad = check({Obj{"id35", 5, 0, 0}}, 0.f);
    expect(rawYellowPad.skipped.empty() && rawYellowPad.approx > 0,
           "raw yellow-pad ID uses the same approximate model as its named form");
    const Result rawPinkPad = check({Obj{"id140", 5, 0, 0}}, 0.f);
    expect(rawPinkPad.skipped.empty() && rawPinkPad.approx > 0,
           "raw pink-pad ID uses the same approximate model as its named form");
    const Result rawRedPad = check({Obj{"id1332", 5, 0, 0}}, 0.f);
    expect(rawRedPad.skipped.empty() && rawRedPad.approx > 0,
           "raw red-pad ID uses the same approximate model as its named form");

    const Result unsupportedBluePad = check({Obj{"id67", 5, 0, 0}}, 0.f);
    expect(unsupportedBluePad.skipped.find("id67") != std::string::npos,
           "unsupported gravity pad is explicitly reported instead of treated as a jump pad");

    const Result animatedHazard = check({Obj{"id918", 5, 0, 0}}, 0.f);
    expect(animatedHazard.skipped.empty(), "animated hazard is modeled instead of silently skipped");
    expect(animatedHazard.approx > 0, "animated hazard is explicitly marked approximate");

    struct SummaryObject { std::string name; int gx; int gy; int rot; };
    const std::string rawOrbSummary = shortSummary(std::vector<SummaryObject>{{"id36", 1, 0, 0}});
    expect(rawOrbSummary.find("orbs 1") != std::string::npos,
           "raw catalog orb IDs are counted as orbs in the popup summary");

    std::vector<Placed> definiteWall;
    for (int y = 0; y <= 45; ++y) definiteWall.push_back({"block", 1, 0, y, 0});
    const std::string definiteWallText = playText(definiteWall);
    expect(definiteWallText.find("no path found in this model") != std::string::npos,
           "negative playability output is explicitly scoped to the simulator model");

    definiteWall.push_back({"spike", 8, 2, 0, 0});
    const std::string approximateWallText = playText(definiteWall);
    expect(approximateWallText.find("NOT verified") != std::string::npos,
           "a failed search with approximate collision geometry is not presented as definitive");

    const Result unknownPortal = check({Obj{"gravity_flip", 5, 0, 0}}, 0.f);
    expect(!unknownPortal.skipped.empty(), "unsupported gameplay portals are reported as skipped");

    if (failures != 0) {
        std::cerr << failures << " test(s) failed\n";
        return 1;
    }

    std::cout << "All AI Level Builder logic tests passed\n";
    return 0;
}
