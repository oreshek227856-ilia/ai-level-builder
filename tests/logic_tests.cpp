#include "Sim.hpp"
#include "Parser.hpp"

#include <iostream>
#include <string>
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
    closeB.lastOrb = 0;
    expect(lb::sim::detail::stateKey(closeA) != lb::sim::detail::stateKey(closeB),
           "state identity includes orb activation history");
    closeB = closeA;
    closeB.gr = false;
    expect(lb::sim::detail::stateKey(closeA) != lb::sim::detail::stateKey(closeB),
           "state identity includes grounded state");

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

    bool knownSaw = false;
    const auto largeLegacySaw = lb::sim::detail::hazardRect(88, 0, 0, 0, &knownSaw);
    expect(knownSaw, "legacy large saw dimensions are known");
    expect(std::fabs((largeLegacySaw.x1 - largeLegacySaw.x0) - (42.5f * 0.75f / 30.f)) < 1e-5f,
           "legacy large saw uses the saw collision envelope despite its tall bounds");

    const auto largeModernSaw = lb::sim::detail::hazardRect(1705, 0, 0, 0, &knownSaw);
    expect(knownSaw, "modern large saw dimensions are known");
    expect(std::fabs((largeModernSaw.x1 - largeModernSaw.x0) - (42.5f * 0.75f / 30.f)) < 1e-5f,
           "modern large saw uses the saw collision envelope despite its tall bounds");

    const auto largeSpikeBlade = lb::sim::detail::hazardRect(1708, 0, 0, 0, &knownSaw);
    expect(std::fabs((largeSpikeBlade.x1 - largeSpikeBlade.x0) - (43.f * 0.2f / 30.f)) < 1e-5f,
           "nearly square spike blade is not misclassified as a saw");

    const auto thornHazard = lb::sim::detail::hazardRect(1711, 0, 0, 0, &knownSaw);
    expect(std::fabs((thornHazard.x1 - thornHazard.x0) - (47.5f * 0.2f / 30.f)) < 1e-5f,
           "nearly square thorn hazard is not misclassified as a saw");

    const Result speedPortal = check({Obj{"speed_fast", 5, 0, 0}}, 0.f);
    expect(speedPortal.approx > 0,
           "speed portal x-only activation is explicitly marked approximate");

    const Result orb = check({Obj{"yellow_orb", 5, 0, 0}}, 0.f);
    expect(orb.approx > 0, "orb activation window is marked approximate");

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
