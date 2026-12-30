#include "ramps.h"
#include <iostream>
using namespace minevision;
using namespace minevision::symbol;
#define CHECK(cond)                                                                                     \
    if (!(cond)) {                                                                                      \
        std::cerr << "error " << __LINE__ << " " << #cond;                                              \
        return 1;                                                                                       \
    }
int main() {
    QSet<QByteArray> unique;
    for (const auto &r : library()) {
        CHECK(r.stops.size() > 1)
        for (auto c : r.stops)
            CHECK(c.second.isValid())
        CHECK(r.sample(0) == r.sample(1, true))
        CHECK(r.sample(.25) == r.sample(.75, true))
        CHECK(Ramp::custom(r.encode()).encode() == r.encode())
        unique.insert(QJsonDocument(r.encode()).toJson());
    }
    CHECK(unique.size() == library().size() && unique.size() >= 40)
    CHECK(Ramp::custom({QJsonArray{0, "#dddddd"}, QJsonArray{0, "#ffffff"}}).stops.empty())
    auto custom =
        Ramp::custom({QJsonArray{0, "#000000"}, QJsonArray{.25, "#ff0000"}, QJsonArray{1, "#ffffff"}});
    CHECK(custom.sample(.25) == QColor("#ff0000"))
    Data d;
    d.points.resize(7);
    d.scalars["v"] = {-4, 0, 1, 3, 10, NAN, INFINITY};
    Style s;
    s.mode = 7;
    s.symbol["field"] = "v";
    auto stats = sample(d, s);
    CHECK(stats.min == -4 && stats.max == 10 && stats.invalid == 2)
    for (int k = 0; k <= 10; k++) {
        s.symbol["stretch"] = k;
        s.symbol["min"] = -1;
        s.symbol["max"] = 5;
        s.symbol["percent"] = 25;
        Transfer t(stats, s);
        CHECK(t.color(NAN) == t.invalid && t.color(INFINITY) == t.invalid)
        if (k == 1)
            CHECK(t.lo == -1 && t.hi == 5 && t.color(-3) == t.outside)
        if (k == 2)
            CHECK(t.lo == 0 && t.hi == 3)
        if (k == 4)
            CHECK(t.color(0) == t.invalid && t.color(-1) == t.invalid)
        if (k == 8)
            CHECK(!t.cuts.empty())
        if (k == 10)
            CHECK(t.lo == -10 && t.hi == 10)
    }
    d.scalars["v"].fill(5);
    s.symbol["stretch"] = 0;
    Transfer flat(sample(d, s), s);
    CHECK(flat.color(5) == flat.palette.sample(.5))
    std::cout << unique.size() << " palettes and scalar transfers passed\n";
}
