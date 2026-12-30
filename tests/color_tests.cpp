#include "Colors.hpp"

#include <iostream>
#include <string>

namespace {
int failures = 0;

void expect(bool condition, const char* message) {
    if (condition) return;
    std::cerr << "FAIL: " << message << '\n';
    ++failures;
}
}

int main() {
    using namespace lb::colors;

    const std::string background = rewrite("bg_color red 10\n");
    expect(background.find("id29 10 44") != std::string::npos,
           "background color command expands to its trigger object");
    expect(pending().count({10, 44}) == 1, "background parameters are stored at the generated trigger cell");
    if (pending().count({10, 44})) {
        const auto p = pending().at({10, 44});
        expect(p.channel == 1000 && p.r == 255 && p.g == 0 && p.b == 0,
               "named RGB values and background channel are parsed");
    }

    expect(detail::matchesTrigger(29, pending().at({10, 44})),
           "background command matches its dedicated trigger ID");
    expect(!detail::matchesTrigger(899, pending().at({10, 44})),
           "background parameters are not consumed by a different trigger at the same cell");

    const std::string custom = rewrite("color 123 0x112233 20\n");
    expect(custom.find("id899 20 44") != std::string::npos,
           "custom color channel expands to the generic color trigger");
    if (pending().count({20, 44})) {
        const auto p = pending().at({20, 44});
        expect(p.channel == 123 && p.r == 17 && p.g == 34 && p.b == 51,
               "hex color and numeric channel are decoded");
    }
    expect(detail::matchesTrigger(899, pending().at({20, 44})),
           "custom channel parameters match the generic color trigger");
    expect(!detail::matchesTrigger(29, pending().at({20, 44})),
           "custom channel parameters cannot be consumed by the background trigger");

    const std::string specialChannels = rewrite(
        "p1_color red 4\np2_color blue 5\nlbg_color white 6\n"
        "mg_color orange 8\nmg2_color purple 9\n"
    );
    expect(specialChannels.find("id899 4 44") != std::string::npos &&
           specialChannels.find("id899 5 44") != std::string::npos &&
           specialChannels.find("id899 6 44") != std::string::npos &&
           specialChannels.find("id899 8 44") != std::string::npos &&
           specialChannels.find("id899 9 44") != std::string::npos,
           "special and extended color channels use the generic color trigger");
    expect(pending().at({4, 44}).channel == 1005 &&
           pending().at({5, 44}).channel == 1006 &&
           pending().at({6, 44}).channel == 1007 &&
           pending().at({8, 44}).channel == 1013 &&
           pending().at({9, 44}).channel == 1014,
           "special player and extended channel IDs are retained exactly");
    const std::string ground = rewrite("ground_color 1 2 3 12 1.5 0.5 blend\n");
    expect(ground.find("id30 12 44") != std::string::npos,
           "ground color command uses the ground trigger");
    if (pending().count({12, 44})) {
        const auto p = pending().at({12, 44});
        expect(p.channel == 1001 && p.r == 1 && p.g == 2 && p.b == 3,
               "ground RGB values and channel are retained");
        expect(p.duration == 1.5f && p.opacity == 0.5f && p.blend,
               "duration, opacity, and blending options are retained");
    }

    const std::string stacked = rewrite("bg_color blue 7\nground_color red 7\n");
    expect(stacked.find("id29 7 44") != std::string::npos &&
           stacked.find("id30 7 43") != std::string::npos,
           "multiple color triggers at one x use separate y cells");
    expect(pending().count({7, 44}) == 1 && pending().count({7, 43}) == 1,
           "stacked trigger parameters remain distinct");

    const std::string invalid = rewrite("bg_color 256 0 0 5\n");
    expect(invalid.find("COLOR_ERROR:") != std::string::npos,
           "out-of-range RGB values become parser-visible errors");
    expect(pending().empty(), "invalid color commands do not leave pending trigger data");

    rewrite("block 1 2 90\nspike 3..4 0 180\n");
    expect(rotations().count({1, 2, 1}) == 1 && rotations().at({1, 2, 1}) == 90,
           "named object rotation is captured by cell and object ID");
    expect(rotations().count({3, 0, 8}) == 1 && rotations().at({3, 0, 8}) == 180 &&
           rotations().count({4, 0, 8}) == 1,
           "rotation ranges expand to each covered cell");

    clearTransient();
    expect(pending().empty() && rotations().empty(),
           "transient color and rotation data can be cleared");

    if (failures != 0) {
        std::cerr << failures << " color test(s) failed\n";
        return 1;
    }

    std::cout << "All AI Level Builder color tests passed\n";
    return 0;
}
