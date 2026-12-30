#pragma once
// Partial object ID catalog compiled from verified in-game scan data (GD 2.2 object types).
#include <cstdlib>
#include <string>
#include <unordered_map>
#include <vector>

namespace lb {

struct CatalogEntry {
    int type;
    const char* ids;   // "1-4,6,40,62-66"
};

inline const std::vector<CatalogEntry>& catalogData() {
    static const std::vector<CatalogEntry> d = {
        {0, "1-4,6-7,34,40,62-66,68-72,74-78,81-83,90-96,116-119,121-122,146-147,160-163,165-176,192,194-197,204,206-210,212-213,215,219-220,247-250,252-258,260-261,263-265,267-272,274-275,328-329,369-370,467-471,475,661-664,1154-1157,1202-1204,1208-1210,1220-1222,1226-1227,1260,1262,1264,1340,1343,1561-1569,1903-1905,1910-1911"},
        {2, "8-9,39,61,88-89,98,103,135,144-145,177-179,183-188,205,216-218,243-244,365,368,392,397-399,421-422,446-447,458-459,667,675-680,720,740-742,768,919,989,991,1582-1583,1619-1620,1701-1703,1705-1716,1719-1722,1725-1736"},
        {3, "11"},
        {4, "10"},
        {5, "13"},
        {6, "12"},
        {7, "5,15-21,41,48-54,60,73,80,85-87,97,106-107,110,113-115,120,123-134,136-139,148-159,164,180-182,190-191,193,198-199,211,222-242,245-246,251,259,266,273,277-285,296-297,324-325,358,373-378,393-396,405-414,419-420,448-457,460-466,472-474,476-482,485-491,494-650,653-659,668-672,681-708,713-716,719,721-725,730-739,749,752-759,762-767,769-775,807-833,841-848,850,853-857,859,861-863,867-874,877-878,880-885,888-891,893-896,902-911,914,916-917,920-921,923-961,964-977,980-988,990,992,997-1005,1009-1021,1024-1048,1050-1071,1075-1118,1120,1122-1127,1132-1153,1158-1201,1205-1207,1223-1225,1228-1259,1261,1263,1265-1267,1269-1274,1276-1320,1322,1325-1326,1348-1395,1431-1464,1471-1473,1496,1507,1510-1519,1521-1540,1552-1560,1586,1588,1590-1593,1596-1597,1599-1610,1615,1617-1618,1621-1700,1737-1742,1752-1754,1756-1810,1820-1821,1823-1828,1830-1858,1860-1885,1889-1902,1908-1909,1919-1928,1936-1939,1964"},
        {8, "35"},
        {9, "140"},
        {10, "67"},
        {11, "36"},
        {12, "141"},
        {13, "84"},
        {14, "45"},
        {15, "46"},
        {16, "47"},
        {17, "99"},
        {18, "101"},
        {19, "111"},
        {20, "22-33,55-59,105,200-203,744,899-901,915,1006-1007,1049,1268,1334,1346-1347,1520,1585,1595,1611-1613,1616,1811-1812,1814-1815,1817-1819,1912-1917,1931-1932,1934-1935"},
        {21, "143"},
        {22, "142"},
        {23, "286"},
        {24, "287"},
        {25, "289,291,294-295,299,301,305,307,309,311,315,317,321,323,326-327,331,333,337,339,343,345,349,351,353,355,363-364,366-367,371-372,483-484,492-493,651-652,665-666,673-674,709-712,726-729,886-887,1338-1339,1341-1342,1344-1345,1717-1718,1723-1724,1743-1750,1906-1907"},
        {26, "660"},
        {27, "745"},
        {28, "747"},
        {29, "1022"},
        {30, "1275,1587,1589,1598,1614"},
        {31, "1329"},
        {32, "1330"},
        {33, "1331"},
        {34, "1332"},
        {35, "1333"},
        {36, "1594"},
        {37, "1704"},
        {38, "1751"},
        {39, "1816"},
        {40, "1755,1813,1829,1859"},
        {41, "1933"},
        {47, "918,1327-1328,1584"},
    };
    return d;
}

// Maps a GD object type to the kind used by the mod.
inline const char* kindForType(int t) {
    switch (t) {
        // Numeric values match Geode's GameObjectType enum.
        case 0: case 21: case 25: case 39: return "solid"; // Solid, Breakable, Slope, CollisionObject
        case 2: case 47: return "hazard"; // Hazard, AnimatedHazard
        case 7: return "decor"; // Decoration
        case 8: case 9: case 10: case 34: case 44: return "pad"; // jump / gravity / spider pads
        case 11: case 12: case 13: case 29: case 32: case 35: case 36:
        case 37: case 38: case 43: case 46: return "orb"; // rings and orbs
        case 3: case 4: case 5: case 6: case 14: case 15: case 16: case 17: case 18: case 19:
        case 23: case 24: case 26: case 27: case 28: case 33: case 41: case 42: return "portal";
        case 20: case 45: return "trigger"; // Modifier, EnterEffectObject
        default: return "other";
    }
}

// kind for an object ID, or nullptr when the ID is not in this partial verified catalog.
inline const char* kindOfId(int id) {
    static const std::unordered_map<int, const char*> m = [] {
        std::unordered_map<int, const char*> r;
        for (auto const& e : catalogData()) {
            const char* k = kindForType(e.type);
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
                for (long i = a; i <= b; ++i) r[static_cast<int>(i)] = k;
                if (*p == ',') ++p;
            }
        }
        return r;
    }();
    // Speed portals are classified by GD's internal Modifier enum (type 20),
    // but they are semantically portals for parsing and simulation.
    if (id == 200 || id == 201 || id == 202 || id == 203 || id == 1334) {
        return "portal";
    }
    auto it = m.find(id);
    return it == m.end() ? nullptr : it->second;
}

} // namespace lb