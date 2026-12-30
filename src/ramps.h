#pragma once
#include "model.h"
#include <QGradient>
#include <cmath>
#include <numeric>
namespace minevision::symbol {
struct Ramp {
    QString name, group;
    QGradientStops stops;
    QColor sample(double x, bool reverse = false) const {
        if (stops.size() < 2 || !std::isfinite(x))
            return Qt::transparent;
        if (reverse)
            x = 1 - x;
        if (x <= stops.first().first)
            return stops.first().second;
        for (int i = 1; i < stops.size(); ++i) {
            auto [hi, b] = stops.at(i);
            if (x > hi)
                continue;
            auto [lo, a] = stops.at(i - 1);
            double t = (x - lo) / (hi - lo);
            auto mix = [t](double u, double v) { return u + (v - u) * t; };
            return QColor::fromRgbF(mix(a.redF(), b.redF()), mix(a.greenF(), b.greenF()),
                                    mix(a.blueF(), b.blueF()));
        }
        return stops.last().second;
    }
    QJsonArray encode() const {
        QJsonArray out;
        for (auto [p, c] : stops)
            out.append(QJsonArray{p, c.name()});
        return out;
    }
    static Ramp custom(QJsonArray a) {
        Ramp r{"自定义", "自定义", {}};
        if (a.size() < 2 || a.size() > 128)
            return r;
        double last = -1;
        for (auto v : a) {
            auto row = v.toArray();
            double p = row.at(0).toDouble(-1);
            QColor c(row.at(1).toString());
            if (!c.isValid() || p <= last || p > 1)
                return {};
            r.stops.append({p, c});
            last = p;
        }
        return r;
    }
};
// Original sRGB control points approximating familiar palette families.
inline const QList<Ramp> &library() {
    static const auto all = [] {
        QList<Ramp> out;
        QString group;
        for (auto line : QString(R"(
:传统
蓝红 1831d2 23bbec 49cb76 ead75e dc3421
金紫 f3cc27 fb7c33 d74f7b 8226ae
:科学可视化
Viridis 440154 3b528b 21918c 5ec962 fde725
Plasma 100887 7e04a7 cb4679 f89541 f0f923
Inferno 000004 58106d bc3754 f98e09 fcffa4
Magma 000004 50127c b73779 fc8961 fcfdbf
Cividis 00224e 434e6c 7d7c78 bcae6c fee838
Turbo 30123b 4665e2 25c6e1 6bfc81 d9e635 fe8e28 d73906 7a0403
:地形与测绘
Terrain 184a99 3ac1b7 4da75f d6cb7f 8c6247 ffffff
Topographic 0a6039 6cb94e f3ecac d89959 835134 fff5e9
Earth 003044 268170 7a9641 b6a254 8d6045 f1ebcf
Elevation 254775 1ba695 bfdb56 f5c161 b83e26
Hypsometric 267249 c3db83 f9e6a6 d9a377 986345 fef7ea
Ocean 051535 11467d 168fd0 69e0dd defcfc
Bathymetry 110735 263985 0484a6 4bc7bb cceedd
:连续渐变
Blues f3f9ff 79b7db 063572
Greens f4fcf5 72c37a 00451d
Reds fff4ed ff8161 70000f
Purples fbfaff 9e9acc 3e057e
Oranges fff5ea fe9541 7c2704
Greys ffffff 949494 000000
YlGn fffcdc 88cd71 02482a
YlGnBu fffedb 3dbac3 0a2058
YlOrRd fffcca fe8f36 820025
BuGn eff8ff 68c2a4 004d28
PuBu fff7fc 76add0 024469
OrRd fff9ed ff9456 810002
GnBu edfaeb 79ccc5 0c417f
:发散
RdBu ad1733 f69376 f7f7f7 82bede 20518b
RdYlBu a20a2b f5814c fffab4 90cede 343796
RdYlGn a30b28 f9914c fffec0 96d36b 036433
Spectral 9d0943 fa8151 ffffc0 80cea9 5850a0
BrBG 553006 d7ae66 f6f4f2 55bab3 00403a
PiYG 900952 dc79b2 f7f7f7 89c95a 296514
PRGn 420554 a986c0 f8f7f5 7cc480 014725
PuOr 552583 b7aed6 f7f7f7 f5ab51 7a3507
Coolwarm 3b4dc1 90b3fe dedddd f49c7e b50325
:传统
Rainbow 8900ed 002bff 00daff 11f729 fff900 ff1200
Jet 00007c 003fff 00ffff ffff00 ff4300 7d0000
Hot 070000 ff0000 ffff00 ffffff
Copper 000000 a06541 ffc781
Cool 00ffff ff00ff
BlackWhite 000000 ffffff
:分类
Set1 e33927 3476b9 46a548 943f9f fe7a00 ffff39 a45526 ec72af 989898
Set2 62c2a4 fc8b60 8ca1d0 e68ac1 a6d854 ffd931 e5c691 b3b3b3
Set3 8cd2c9 ffffb3 bbbada fa8072 80b1d3 feb461 b3de69 fccde5 d9d9d9 bc80bd ccebc5 ffed6f
Paired a3cde4 1d79b6 b2df8a 33a02c fb9a99 e31a1c fdbf6f ff7f00 cab2d6 6a3d9a ffff99 b15928
Tab10 1f77b4 ff7f0e 2ca02c d62728 9467bd 8c564b e377c2 7f7f7f bcbd22 17becf
Tab20 1f77b4 aec7e8 ff7f0e ffbb78 2ca02c 98df8a d62728 ff9896 9467bd c5b0d5 8c564b c49c94 e377c2 f7b6d2 7f7f7f c7c7c7 bcbd22 dbdb8d 17becf 9edae5
:矿山专题
矿山高程 123956 1a8886 9ac783 dcc16e c48148 6d3e33 f6f5ec
台阶分层 255296 2781aa 3ba58d a8c84d eab84e db6e40 bb4057 754b84
挖填方变化 9a3a17 e59452 f5f4ec 62c4de 0c507f
边坡坡度 288955 94c84a f1d549 f48634 b62028
地表形变 432880 688adb f6f7f5 edab81 a43b40
风险等级 208c49 c4db50 fbca48 fc7e36 d83831 8a1a45
点云强度 131623 545c6d b4bec9 fffdfa
AI置信度 791d52 d24f53 eebe61 87cc99 008476
)")
                             .split('\n', Qt::SkipEmptyParts)) {
            if (line.startsWith(':')) {
                group = line.mid(1);
                continue;
            }
            auto parts = line.split(' ', Qt::SkipEmptyParts);
            Ramp r{parts.takeFirst(), group, {}};
            for (int i = 0; i < parts.size(); ++i)
                r.stops.append({double(i) / (parts.size() - 1), QColor("#" + parts[i])});
            out.append(r);
        }
        return out;
    }();
    return all;
}
inline Ramp ramp(const Style &s) {
    auto custom = Ramp::custom(s.symbol["nodes"].toArray());
    if (!custom.stops.empty())
        return custom;
    return library().value(s.ramp, library().first());
}
inline QString field(const Style &s) {
    return QStringList{"RGB", "单一颜色", "高程 Z", "强度", "分类", "X", "Y"}.value(
        s.mode, s.symbol["field"].toString());
}
inline int axis(int mode) { return mode == 2 ? 2 : mode == 5 ? 0 : mode == 6 ? 1 : -1; }
struct Stats {
    QVector<double> values;
    double min = 0, max = 0;
    size_t sampled = 0, invalid = 0;
    double quantile(double t) const {
        if (values.empty())
            return 0;
        double i = std::clamp(t, 0., 1.) * (values.size() - 1);
        return std::lerp(values.at(int(i)), values.at(int(ceil(i))), i - floor(i));
    }
};
inline Stats sample(const Data &d, const Style &s) {
    Stats a;
    auto extra = d.scalars.value(s.symbol["field"].toString());
    int k = axis(s.mode);
    auto n = d.points.size();
    size_t step = (n + 32767) / 32768;
    for (size_t i = 0; i < n; i += step) {
        auto &p = d.points[i];
        double x = k >= 0        ? p.xyz[k]
                   : s.mode == 3 ? p.intensity
                   : s.mode == 4 ? p.classification
                                 : extra.value(i, NAN);
        ++a.sampled;
        if (std::isfinite(x))
            a.values.append(x);
        else
            ++a.invalid;
    }
    std::sort(a.values.begin(), a.values.end());
    if (!a.values.empty()) {
        a.min = a.values.first();
        a.max = a.values.last();
    }
    if (k >= 0) {
        a.min = d.low[k];
        a.max = d.high[k];
    }
    return a;
}
// Optimal squared-error partition on at most 192 ordered sample quantiles.
inline QVector<double> natural(const Stats &a, int count) {
    int n = int(std::min<qsizetype>(192, a.values.size()));
    count = std::min(count, n);
    if (count < 2)
        return {};
    QVector<double> x(n), sum(n + 1), sq(n + 1), prev(n + 1, INFINITY);
    QVector<QVector<int>> split(count + 1, QVector<int>(n + 1));
    prev[0] = 0;
    for (int i = 0; i < n; ++i) {
        x[i] = a.quantile(double(i) / (n - 1));
        double z = x[i] - a.min;
        sum[i + 1] = sum[i] + z;
        sq[i + 1] = sq[i] + z * z;
    }
    for (int c = 1; c <= count; ++c) {
        QVector<double> next(n + 1, INFINITY);
        for (int j = c; j <= n; ++j)
            for (int i = c - 1; i < j; ++i) {
                double m = sum[j] - sum[i], cost = prev[i] + sq[j] - sq[i] - m * m / (j - i);
                if (cost < next[j]) {
                    next[j] = cost;
                    split[c][j] = i;
                }
            }
        prev.swap(next);
    }
    QVector<double> cuts;
    for (int c = count; c > 1; --c) {
        n = split[c][n];
        if (!n)
            break;
        if (x[n] != x[n - 1])
            cuts.prepend(std::midpoint(x[n - 1], x[n]));
    }
    return cuts;
}
struct Transfer {
    double lo, hi;
    int method, bins;
    Ramp palette;
    bool reversed, classes;
    QColor invalid, outside;
    QVector<double> cuts, cdf;
    Transfer(const Stats &a, const Style &s) : lo(a.min), hi(a.max), palette(ramp(s)) {
        auto o = s.symbol;
        reversed = o["reverse"].toBool();
        classes = s.mode == 4;
        invalid = QColor(o["invalid"].toString("#f23bfa"));
        outside = QColor(o["outside"].toString("#757575"));
        method = o["stretch"].toInt();
        bins = std::clamp(o["bins"].toInt(6), 2, 32);
        if (classes) {
            lo = 0;
            hi = 255;
            return;
        }
        switch (method) {
        case 1:
            lo = o["min"].toDouble(a.min);
            hi = o["max"].toDouble(a.max);
            break;
        case 2: {
            double p = std::clamp(o["percent"].toDouble(2), 0., 49.) * .01;
            lo = a.quantile(p);
            hi = a.quantile(1 - p);
            break;
        }
        case 3: {
            double mean = 0, m2 = 0;
            int n = 0;
            for (double x : a.values) {
                double delta = x - mean;
                mean += delta / ++n;
                m2 += delta * (x - mean);
            }
            double b = 2 * sqrt(m2 / std::max(1, n));
            lo = mean - b;
            hi = mean + b;
            break;
        }
        case 4: {
            auto it = std::upper_bound(a.values.begin(), a.values.end(), 0.);
            if (it != a.values.end())
                lo = *it;
            break;
        }
        case 5:
            cdf = a.values;
            break;
        case 7:
            for (int i = 1; i < bins; ++i)
                cuts.append(a.quantile(double(i) / bins));
            break;
        case 8:
            cuts = natural(a, bins);
            break;
        case 9:
            for (auto v : o["cuts"].toArray())
                if (v.isDouble())
                    cuts.append(v.toDouble());
            std::sort(cuts.begin(), cuts.end());
            break;
        case 10:
            hi = std::max(abs(lo), abs(hi));
            lo = -hi;
            break;
        }
        if (lo > hi || !std::isfinite(lo) || !std::isfinite(hi)) {
            lo = a.min;
            hi = a.max;
        }
    }
    QColor color(double v) const {
        if (!std::isfinite(v) || (!classes && method == 4 && v <= 0))
            return invalid;
        if (classes) {
            int n = int(palette.stops.size());
            int i = int(std::clamp(v, 0., 255.)) % n;
            return palette.stops.at(reversed ? n - i - 1 : i).second;
        }
        if (v < lo || v > hi)
            return outside;
        double t = hi == lo ? .5 : (v - lo) / (hi - lo);
        if (hi != lo) {
            if (method == 4 && lo > 0)
                t = log(v / lo) / log(hi / lo);
            else if (!cdf.empty())
                t = double(std::upper_bound(cdf.begin(), cdf.end(), v) - cdf.begin()) / cdf.size();
            else if (!cuts.empty())
                t = double(std::upper_bound(cuts.begin(), cuts.end(), v) - cuts.begin()) / cuts.size();
            else if (method == 6)
                t = std::min(bins - 1., floor(t * bins)) / (bins - 1);
        }
        return palette.sample(t, reversed);
    }
};
} // namespace minevision::symbol
