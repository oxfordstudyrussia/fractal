#include "core.h"

#include <QDateTime>
#include <QDir>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <mpfr.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <random>
#include <stdexcept>

extern QImage colorize(const Frame&, int w, int h, int palette);

namespace {
constexpr int w = 1920, h = 1080, repeats = 15;
using Clock = std::chrono::steady_clock;

void writeReport(const QJsonObject& report)
{
    QSaveFile file("results/bench.json");
    const auto data = QJsonDocument(report).toJson();
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit())
        throw std::runtime_error("Cannot write results/bench.json");
}

void saveImage(const QImage& image, const QString& id)
{
    if (!image.save("results/" + id + ".png"))
        throw std::runtime_error("Cannot save benchmark image");
}

QJsonObject stats(std::vector<double> ms)
{
    QJsonArray raw;
    for (double t : ms)
        raw.append(t);
    std::sort(ms.begin(), ms.end());
    return {{"raw_ms", raw}, {"median_ms", ms[ms.size()/2]},
            {"p95_ms", ms[(ms.size()*95+99)/100-1]}};
}

struct Probe {
    int x, y;
    Pixel expected;
};

std::vector<Probe> probes(const View& v)
{
    constexpr int nx = 64, ny = 48;
    std::mt19937 rng(12345);
    std::vector<Probe> points;
    for (int j = 0; j < ny; ++j) {
        for (int i = 0; i < nx; ++i) {
            int x = i*w/nx + int(rng() % ((i+1)*w/nx-i*w/nx));
            int y = j*h/ny + int(rng() % ((j+1)*h/ny-j*h/ny));
            auto p = sample(v, w, h, x, y);
            if (p.iter == UINT32_MAX || (p.iter && !std::isfinite(p.smooth)))
                throw std::runtime_error("Invalid CPU reference");
            points.push_back({x, y, p});
        }
    }
    return points;
}

QJsonObject compare(const Frame& frame, const std::vector<Probe>& points, int limit)
{
    int invalid = 0, skipped = 0, mismatches = 0, status = 0, both = 0, escaped = 0;
    double maxErr = 0, sumErr = 0;
    std::vector<bool> seen(limit + 1);
    auto bad = [limit](Pixel p) {
        return p.iter > uint32_t(limit) || (p.iter && !std::isfinite(p.smooth));
    };
    for (auto p : frame.pixels) {
        if (bad(p)) ++invalid;
        else seen[p.iter] = true;
    }
    for (auto [x, y, expected] : points) {
        const auto got = frame.pixels.at(y*w+x);
        escaped += expected.iter != 0;
        if (bad(got)) {
            ++skipped;
            ++mismatches;
            continue;
        }
        mismatches += got.iter != expected.iter;
        status += bool(got.iter) != bool(expected.iter);
        if (got.iter && expected.iter) {
            double e = std::abs(double(got.smooth) - expected.smooth);
            maxErr = std::max(maxErr, e);
            sumErr += e;
            ++both;
        }
    }
    return {{"frame_invalid", invalid},
            {"frame_distinct_iter_values", int(std::count(seen.begin(), seen.end(), true))},
            {"sample_count", int(points.size())}, {"sample_expected_escaped", escaped},
            {"sample_invalid", skipped}, {"iter_mismatches_including_invalid", mismatches},
            {"escape_status_mismatches_excluding_invalid", status}, {"both_escaped", both},
            {"smooth_max_abs_error", both ? QJsonValue(maxErr) : QJsonValue()},
            {"smooth_mean_abs_error", both ? QJsonValue(sumErr / both) : QJsonValue()}};
}

// Subtract the decimal camera coordinates *before* any rounding to double.
double pixelDrift(const std::string& a, const std::string& b, const View& original)
{
    mpfr_t x, y, span;
    mpfr_inits2(4096, x, y, span, (mpfr_ptr)nullptr);
    mpfr_set_str(x, a.c_str(), 10, MPFR_RNDN);
    mpfr_set_str(y, b.c_str(), 10, MPFR_RNDN);
    mpfr_set_str(span, original.width.c_str(), 10, MPFR_RNDN);
    mpfr_sub(x, x, y, MPFR_RNDN);
    mpfr_div(x, x, span, MPFR_RNDN);
    mpfr_mul_ui(x, x, w, MPFR_RNDN);
    double d = mpfr_get_d(x, MPFR_RNDN);
    mpfr_clears(x, y, span, (mpfr_ptr)nullptr);
    return std::abs(d);
}

QJsonObject returnTrip(Gpu& gpu, const View& original, const Frame& before)
{
    View v = original;
    int levels = 0;
    while (std::stod(v.width) < 1.0 && levels < 256) {
        v = zoom(v, 0.19, -0.12, 0.5);
        v = pan(v, -0.09, 0.07);
        ++levels;
    }
    const double outerWidth = std::stod(v.width);
    for (int i = 0; i < levels; ++i) {
        v = pan(v, 0.09, -0.07);
        v = zoom(v, 0.19, -0.12, 2.0);
    }
    Frame after = gpu.render(v, w, h, orbit(v));
    int changed = 0;
    for (int i = 0; i < w*h; ++i) {
        const Pixel a = before.pixels.at(i), b = after.pixels.at(i);
        changed += a.iter != b.iter || a.smooth != b.smooth;
    }
    return {{"levels_each_way", levels}, {"outer_width", outerWidth},
            {"center_drift_pixels", std::hypot(pixelDrift(v.re, original.re, original),
                                               pixelDrift(v.im, original.im, original))},
            {"width_drift_pixels", pixelDrift(v.width, original.width, original)},
            {"pixels_changed_iter_or_smooth", changed}};
}
} // namespace

int benchmark(Gpu& gpu)
{
    if (!QDir().mkpath("results"))
        throw std::runtime_error("Cannot create results directory");
    QJsonObject report{
        {"device", QString::fromStdString(gpu.name())},
        {"started_utc", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)},
        {"resolution", QJsonArray{w, h}}, {"warmups_per_view", 1}, {"repeats", repeats},
        {"p95_method", "nearest rank"},
        {"wall_scope", "reference orbit (if used), dispatch, readback and CPU colorization; no GUI or file writes"},
        {"sampling", "one pixel per tile of a 64 x 48 grid; mt19937 seed 12345; direct MPFR CPU iteration"},
        {"smooth_scope", "float output values for valid samples where both methods escaped"},
        {"complete", false}
    };
    const char* names[] = {"overview", "detail", "deep"};
    QJsonArray scenes;
    for (int index = 0; index < 3; ++index) {
        const View v = preset(index);
        const bool deep = std::stod(v.width) < 1e-7;
        std::fprintf(stderr, "%s: rendering\n", names[index]);
        Frame last;
        QImage image;
        std::vector<double> gpuMs, wallMs;
        for (int i = -1; i < repeats; ++i) {
            auto start = Clock::now();
            auto ref = deep ? orbit(v) : std::vector<Point>{};
            Frame frame = gpu.render(v, w, h, ref);
            if (frame.pixels.size() != w*h)
                throw std::runtime_error("Incomplete GPU frame");
            QImage colored = colorize(frame, w, h, 0);
            double elapsed = std::chrono::duration<double, std::milli>(Clock::now()-start).count();
            if (i >= 0) {
                gpuMs.push_back(frame.gpuMs);
                wallMs.push_back(elapsed);
            }
            if (i == repeats-1) {
                last = std::move(frame);
                image = std::move(colored);
            }
        }
        saveImage(image, QString::fromLatin1(names[index]));
        std::fprintf(stderr, "%s: comparing against MPFR\n", names[index]);
        const auto points = probes(v);
        QJsonObject scene{
            {"id", QString::fromLatin1(names[index])}, {"real", QString::fromStdString(v.re)},
            {"imag", QString::fromStdString(v.im)}, {"width", QString::fromStdString(v.width)},
            {"magnification", std::stod(preset(0).width) / std::stod(v.width)},
            {"limit", v.limit}, {"method", deep ? "perturbation + adaptive DD" : "FP64 + adaptive DD"},
            {"refined_pixels",last.refined},
            {"gpu", stats(gpuMs)}, {"wall", stats(wallMs)},
            {"accuracy", compare(last, points, v.limit)}
        };
        if (index == 2) {
            scene["roundtrip"] = returnTrip(gpu, v, last);
            Frame direct = gpu.render(v, w, h, {});
            scene["fp64_control_accuracy"] = compare(direct, points, v.limit);
            saveImage(colorize(direct, w, h, 0), "deep-fp64");
        }
        scenes.append(scene);
        report["scenes"] = scenes;
        report["complete"] = index == 2;
        writeReport(report);
    }
    return 0;
}
