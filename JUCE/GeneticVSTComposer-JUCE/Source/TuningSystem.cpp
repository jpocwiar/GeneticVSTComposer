#include "TuningSystem.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <sstream>
#include <vector>

namespace pitch {
Tuning edo(int divisions) {
    Tuning t;
    t.divisions = divisions;
    return t;
}
bool valid(const Tuning& t) {
    if (t.divisions < 2 || t.divisions > maxDegrees)
        return false;
    if (!t.rational)
        return true;
    double previous = 0;
    for (int i = 0; i < t.divisions; ++i) {
        const auto r = t.ratios[size_t(i)];
        if (r.numerator < 1 || r.denominator < 1 || r.numerator > 4096 || r.denominator > 4096)
            return false;
        const double value = double(r.numerator) / r.denominator;
        if (value < 1 || value >= 2 || value <= previous || (i == 0 && value != 1))
            return false;
        previous = value;
    }
    return true;
}
bool sameTuning(const Tuning& a, const Tuning& b) {
    if (a.rational != b.rational || a.divisions != b.divisions)
        return false;
    if (a.rational)
        for (int i = 0; i < a.divisions; ++i)
            if (a.ratios[size_t(i)].numerator != b.ratios[size_t(i)].numerator ||
                a.ratios[size_t(i)].denominator != b.ratios[size_t(i)].denominator)
                return false;
    return true;
}
bool parseRatios(const std::string& text, Tuning& result, std::string& error) {
    Tuning t;
    t.rational = true;
    t.divisions = 0;
    std::istringstream input(text);
    std::string token;
    while (input >> token) {
        std::istringstream pair(token);
        Ratio r;
        char slash = 0;
        if (!(pair >> r.numerator >> slash >> r.denominator) || slash != '/' ||
            pair.peek() != std::char_traits<char>::eof() || r.numerator < 1 || r.denominator < 1 ||
            r.numerator > 4096 || r.denominator > 4096 || t.divisions >= maxDegrees) {
            error = "Use fractions such as 1/1 9/8 5/4 4/3 3/2 5/3 15/8.";
            return false;
        }
        const int divisor = std::gcd(r.numerator, r.denominator);
        r.numerator /= divisor;
        r.denominator /= divisor;
        t.ratios[size_t(t.divisions++)] = r;
    }
    if (!valid(t)) {
        error = "Enter 2-72 increasing ratios, starting at 1/1 and below 2/1 (the octave repeats).";
        return false;
    }
    result = t;
    error.clear();
    return true;
}
std::string ratioText(const Tuning& t) {
    std::ostringstream out;
    for (int i = 0; i < t.divisions; ++i) {
        if (i)
            out << ' ';
        out << t.ratios[size_t(i)].numerator << '/' << t.ratios[size_t(i)].denominator;
    }
    return out.str();
}
double cents(const Tuning& t, int degree) {
    if (!valid(t))
        return 0;
    if (!t.rational)
        return degree * 1200.0 / t.divisions;
    const int octave = int(std::floor(double(degree) / t.divisions));
    const int index = degree - octave * t.divisions;
    const auto r = t.ratios[size_t(index)];
    return octave * 1200.0 + 1200.0 * std::log2(double(r.numerator) / r.denominator);
}
double frequency(const Tuning& t, double baseHz, int degree) {
    return baseHz * std::exp2(cents(t, degree) / 1200.0);
}
int highestDegree(const Tuning& t, double baseHz) {
    if (!valid(t) || !std::isfinite(baseHz) || baseHz <= 0)
        return -1;
    // Cents from the base to MIDI key 127, with room for rounding at an exact match.
    const double limit = 12700.0 - 1200.0 * std::log2(baseHz / midiZeroHz) + 1e-6;
    if (limit < 0)
        return -1;
    int degree = int(std::floor(limit / 1200.0)) * t.divisions;
    while (cents(t, degree + 1) <= limit)
        ++degree;
    return degree;
}
double transposedFrequency(const Tuning& t, double baseHz, int degree, int steps) {
    double hz = frequency(t, baseHz, degree);
    if (steps != 0)
        hz *= std::exp2(cents(t, steps) / 1200.0);
    if (!std::isfinite(hz) || hz <= 0)
        return hz;
    const double top = midiZeroHz * std::exp2(127.0 / 12.0);
    while (hz > top * (1 + 1e-9))
        hz *= 0.5;
    while (hz < midiZeroHz * (1 - 1e-9))
        hz *= 2.0;
    return hz;
}
MidiPitch midiPitch(double hz) {
    const double position = 69.0 + 12.0 * std::log2(hz / 440.0);
    const int key = std::clamp(int(std::lround(position)), 0, 127);
    return {key, (position - key) * 100.0};
}
RatioMatch approximateRatio(double interval) {
    RatioMatch best;
    if (!std::isfinite(interval))
        return best;
    struct Candidate {
        Ratio ratio;
        double cents, simplicity, penalty;
    };
    static const auto candidates = [] {
        std::vector<Candidate> result;
        for (int q = 1; q <= 16; ++q)
            for (int p = q; p <= q * 2; ++p) {
                if (std::gcd(p, q) != 1)
                    continue;
                const double simplicity = 1.0 / (1.0 + std::log2(double(p) * q));
                result.push_back({{p, q}, 1200.0 * std::log2(double(p) / q), simplicity,
                                  -2.0 * 35.0 * 35.0 * std::log(simplicity)});
            }
        return result;
    }();
    const double folded = std::fmod(std::abs(interval), 1200.0);
    // Minimize the negative log of the Gaussian affinity. Only the winner needs an exponential.
    double bestCost = std::numeric_limits<double>::infinity();
    for (const auto& candidate : candidates) {
        double error = folded - candidate.cents;
        if (error > 600.0) error -= 1200.0;
        if (error < -600.0) error += 1200.0;
        const double cost = candidate.penalty + error * error;
        if (cost < bestCost) {
            bestCost = cost;
            best = {candidate.ratio, error, candidate.simplicity, 0.0};
        }
    }
    const double deviation = best.errorCents / 35.0;
    best.affinity = best.simplicity * std::exp(-0.5 * deviation * deviation);
    return best;
}
} // namespace pitch
