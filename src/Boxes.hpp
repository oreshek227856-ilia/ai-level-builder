#pragma once
// Real hitbox sizes (game units, 30 = 1 cell) of solid and hazard objects, measured in the game
// by the "scan_boxes" command (solids, hazards and slopes): width/height of each object's own rectangle.
#include <cstdlib>
#include <unordered_map>
#include <vector>

namespace lb {
namespace boxes {

struct BoxEntry {
    float w, h;
    const char* ids;   // "1-4,6,40"
};

inline const std::vector<BoxEntry>& boxData() {
    static const std::vector<BoxEntry> d = {
        {30.0f, 30.0f, "1-4,6-8,63,69,71,74,83,90,92,94-95,116-118,121-122,144,160,162,165,168-169,173,175,207,209,212-213,216,247,249,252-253,255,257,260-261,269,271,274-275,289,294,299,309,315,321,326,331,337,343,353,371,467,469-470,483,492,651,665,673,709,711,726,728,886,1338,1341,1344,1743,1745,1747,1749,1906"},
        {30.5f, 26.5f, "9,1715"},
        {36.0f, 22.5f, "34"},
        {30.0f, 13.5f, "39-40,205,215,217,369-370,1903-1905"},
        {30.5f, 18.0f, "61,243,446,1719-1720,1728"},
        {30.0f, 16.0f, "62,65-66,68"},
        {14.5f, 14.5f, "64"},
        {30.0f, 2.0f, "70,91,161,208,248,254,256,270,1562"},
        {2.0f, 2.0f, "72,93,119,163,167,210,250,258,272"},
        {2.0f, 30.0f, "75,96,166,471"},
        {20.0f, 2.0f, "76-78,81,263-265,267"},
        {2.0f, 20.0f, "82,268"},
        {42.5f, 82.0f, "88,1705"},
        {60.0f, 60.0f, "89,1706"},
        {40.0f, 39.5f, "98,1707"},
        {20.0f, 19.0f, "103,145,218"},
        {47.5f, 50.0f, "135,1711"},
        {30.5f, 30.0f, "146,177,989,1732"},
        {30.5f, 13.5f, "147"},
        {30.0f, 21.5f, "170-172,174,192"},
        {13.5f, 21.5f, "176"},
        {30.0f, 15.5f, "178"},
        {20.5f, 20.0f, "179"},
        {43.5f, 43.0f, "183,397,1708"},
        {60.0f, 53.0f, "184"},
        {9.5f, 40.0f, "185"},
        {43.0f, 43.5f, "186,740"},
        {61.0f, 60.5f, "187,741"},
        {42.0f, 42.0f, "188,742"},
        {21.5f, 21.5f, "194"},
        {15.0f, 15.0f, "195,220,661,1155-1156,1910"},
        {15.0f, 7.5f, "196,219,1911"},
        {22.0f, 21.5f, "197"},
        {15.5f, 7.5f, "204"},
        {15.5f, 15.0f, "206"},
        {30.5f, 17.0f, "244,1721"},
        {60.0f, 30.0f, "291,295,301,311,317,323,327,333,339,345,355,372,484,493,652,666,674,710,712,727,729,887,1339,1342,1345,1744,1746,1748,1750,1907"},
        {20.0f, 20.0f, "305,349"},
        {50.0f, 27.5f, "307,351"},
        {22.0f, 22.0f, "328"},
        {43.0f, 22.0f, "329"},
        {42.5f, 11.0f, "363,1717"},
        {67.5f, 16.5f, "364,1718"},
        {30.5f, 15.5f, "365,1716"},
        {43.0f, 10.5f, "366,1723"},
        {68.0f, 14.5f, "367,1724"},
        {30.5f, 9.5f, "368,1722"},
        {12.5f, 12.0f, "392,458-459"},
        {54.5f, 63.0f, "398,1709"},
        {43.0f, 43.0f, "399,1710"},
        {30.5f, 13.0f, "421,1725"},
        {30.5f, 11.0f, "422,1726"},
        {26.5f, 18.0f, "447,1729"},
        {30.0f, 1.5f, "468,475,1260"},
        {30.0f, 15.0f, "662-664"},
        {30.5f, 15.0f, "667,1730"},
        {41.0f, 41.0f, "675,1734"},
        {51.5f, 52.5f, "676,1735"},
        {39.0f, 39.0f, "677,1736"},
        {40.0f, 40.5f, "678"},
        {51.5f, 54.5f, "679"},
        {36.0f, 36.0f, "680"},
        {8.0f, 7.5f, "720,1731"},
        {15.0f, 13.0f, "768,1727"},
        {25.0f, 6.0f, "919"},
        {7.5f, 7.5f, "991,1733"},
        {15.0f, 1.5f, "1154"},
        {2.0f, 15.0f, "1157"},
        {30.0f, 3.0f, "1202,1262"},
        {30.0f, 4.0f, "1203-1204,1209-1210"},
        {15.0f, 4.0f, "1208"},
        {30.0f, 6.0f, "1220,1264"},
        {30.0f, 7.0f, "1221-1222,1226-1227"},
        {27.5f, 1.5f, "1340"},
        {25.5f, 3.0f, "1343"},
        {30.0f, 10.0f, "1561"},
        {15.0f, 2.0f, "1563"},
        {12.5f, 12.5f, "1564,1566"},
        {17.0f, 17.0f, "1565"},
        {15.0f, 10.0f, "1567"},
        {62.0f, 32.0f, "1568"},
        {32.0f, 32.0f, "1569,1620"},
        {25.5f, 25.0f, "1582"},
        {30.5f, 22.5f, "1583"},
        {49.5f, 39.0f, "1619"},
        {20.0f, 28.0f, "1701"},
        {15.5f, 28.5f, "1702"},
        {13.5f, 22.5f, "1703"},
        {45.0f, 55.5f, "1712"},
        {39.0f, 50.0f, "1713"},
        {38.0f, 41.0f, "1714"},
    };
    return d;
}

// Size of an object in game units; false if the id is not in the table.
inline bool dims(int id, float* w, float* h) {
    static const std::unordered_map<int, std::pair<float, float>> m = [] {
        std::unordered_map<int, std::pair<float, float>> r;
        for (auto const& e : boxData()) {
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
                for (long i = a; i <= b; ++i) r[static_cast<int>(i)] = {e.w, e.h};
                if (*p == ',') ++p;
            }
        }
        return r;
    }();
    auto it = m.find(id);
    if (it == m.end()) return false;
    *w = it->second.first;
    *h = it->second.second;
    return true;
}

// Objects smaller than a cell are placed flush with the bottom of their cell (in their own
// rotated frame), so slabs and small spikes sit on the floor instead of floating in the middle.
// Returns the shift of the object's centre from the cell centre, in cells. rot = 0/90/180/270.
inline void alignShift(float w, float h, int rot, float* dx, float* dy) {
    (void)w;
    float s = (30.f - h) / 2.f / 30.f;
    if (s < 0.f) s = 0.f;
    *dx = 0.f;
    *dy = 0.f;
    switch (((rot % 360) + 360) % 360) {
        case 0: *dy = -s; break;
        case 90: *dx = -s; break;
        case 180: *dy = s; break;
        case 270: *dx = s; break;
        default: break;
    }
}

} // namespace boxes
} // namespace lb
