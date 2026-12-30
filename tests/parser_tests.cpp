#include "Parser.hpp"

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
    using namespace lb;

    // Every built-in name must agree with the independently maintained verified ID catalog.
    for (const auto& definition : objectTable()) {
        const char* catalogKind = kindOfId(definition.id);
        expect(catalogKind != nullptr,
               "every named object ID exists in the verified catalog");
        expect(catalogKind && std::string(catalogKind) == definition.kind,
               "named object kind agrees with the verified catalog");
    }

    const auto basic = parse("block 2 0\nspike 3 1\n");
    expect(basic.ok(), "basic named objects parse");
    expect(basic.objects.size() == 2, "basic parse returns both objects");
    expect(basic.objects[0].id == 1 && basic.objects[1].id == 8,
           "named objects resolve to expected IDs");

    const auto range = parse("block 3..1 0\n");
    expect(range.ok() && range.objects.size() == 3, "reversed ranges normalize and expand");
    expect(range.objects[0].gx == 1 && range.objects[2].gx == 3,
           "range expansion is ordered by grid position");

    const auto rawHazard = parse("id918 5 0\n");
    expect(rawHazard.ok() && rawHazard.objects[0].id == 918,
           "known raw IDs in the verified catalog are accepted");

    const auto unknownRaw = parse("id4500 0 0\n");
    expect(!unknownRaw.ok(), "raw IDs outside the verified catalog are rejected");
    expect(errorText(unknownRaw).find("not in the verified catalog") != std::string::npos,
           "unknown catalog IDs are not falsely reported as nonexistent");

    const auto highestObjectId = parse("id4539 0 0\n");
    expect(!highestObjectId.ok(),
           "the current maximum Geometry Dash object ID is within the accepted scan range");
    expect(errorText(highestObjectId).find("not in the verified catalog") != std::string::npos,
           "newly scanned IDs remain rejected until their semantic type is verified");

    const auto duplicate = parse("block 0 0\nblock 0 0\n");
    expect(duplicate.ok() && duplicate.objects.size() == 1,
           "duplicate same-ID objects are skipped without invalidating the parse");
    expect(duplicate.warnings.size() == 1, "duplicate placement produces one warning");
    expect(warningText(duplicate).find("duplicate block") != std::string::npos,
           "duplicate warning text is available to the confirmation UI");

    const auto overlap = parse("block 0 0\nspike 0 0\n");
    expect(!overlap.ok(), "solid and hazard in the same grid cell are rejected");

    const auto badY = parse("block 0 46\n");
    expect(!badY.ok() && errorText(badY).find("y out of range") != std::string::npos,
           "vertical coordinates above the configured limit are rejected");

    const auto badRotation = parse("block 0 0 45\n");
    expect(!badRotation.ok(), "unsupported rotations are rejected");

    const auto badRange = parse("block 1..x 0\n");
    expect(!badRange.ok(), "malformed coordinate ranges are rejected");

    const auto hugeLine = parse(std::string(kMaxLineBytes + 1, 'x'));
    expect(!hugeLine.ok() && errorText(hugeLine).find("line too long") != std::string::npos,
           "overlong input lines are rejected before tokenization");

    std::string exactlyMaxLines;
    for (std::size_t i = 0; i < kMaxLines; ++i) exactlyMaxLines += "# line\n";
    const auto lineBoundary = parse(exactlyMaxLines);
    expect(errorText(lineBoundary).find("too many lines") == std::string::npos,
           "exactly the configured maximum number of lines is accepted");

    const auto byteBoundary = parse(std::string(kMaxLineBytes, '#') + "\n");
    expect(errorText(byteBoundary).find("line too long") == std::string::npos,
           "a line exactly at the byte limit is accepted");

    std::string tooManyLines;
    for (std::size_t i = 0; i <= kMaxLines; ++i) tooManyLines += "# line\n";
    const auto lineLimit = parse(tooManyLines);
    expect(!lineLimit.ok() && errorText(lineLimit).find("too many lines") != std::string::npos,
           "input exceeding the line-count limit is rejected");

    const auto oversized = parse(std::string(kMaxInputBytes + 1, ' '));
    expect(!oversized.ok() && errorText(oversized).find("input too large") != std::string::npos,
           "input exceeding the byte limit is rejected");

    const auto areaLimit = parse("block 0..50 0..45\n");
    expect(!areaLimit.ok() && errorText(areaLimit).find("area too big") != std::string::npos,
           "a single range exceeding the object limit is rejected");

    const auto obsoleteScanner = parse("scan_ids\n");
    expect(!obsoleteScanner.ok() &&
           errorText(obsoleteScanner).find("use scan_names or scan_boxes") != std::string::npos,
           "unsupported scan_ids input points to the available scanner commands");

    const auto noObjects = parse("# only a comment\n");
    expect(!noObjects.ok(), "comment-only input is rejected as empty");

    if (failures != 0) {
        std::cerr << failures << " parser test(s) failed\n";
        return 1;
    }

    std::cout << "All AI Level Builder parser tests passed\n";
    return 0;
}
