// dsp.h -- the Genesis signal library: sound files, spectra, filters and a phase vocoder
// (c) by Carmine-Emanuele Cella
//
// A signal is an array; a signal of several channels is a list of arrays, and every function
// that takes a signal takes either. A spectrum is the list (re im). Frequencies are in Hz, and
// the sample rate is an argument. The part written in Genesis is dsp.gen.

#ifndef GENESIS_DSP_H
#define GENESIS_DSP_H

#include "core.h"
#include <complex>
#include <cstdint>
#include <random>

namespace genesis {
using Cx = std::complex<double>;
inline const double PI = 3.141592653589793;
inline const size_t FFT_LIMIT = 1 << 24;  // points of the largest transform: its buffers are 1 GB

// ----------------------------------------------------------------- helpers
inline void poll() {  // in a long loop: lets the host stop it, as Ctrl-C does
    if (hook && hook()) throw Stop("interrupted");
}
// a whole number from lo to hi
inline size_t whole(const Val& x, size_t lo, size_t hi, const char* what) {
    double d = scalar(x);
    if (!(d >= double(lo) && d <= double(hi) && std::floor(d) == d)) {
        std::string range = std::to_string(lo) + " to " + std::to_string(hi);
        fail(std::string(what) + " must be a whole number from " + range + ", got " + show(x));
    }
    return size_t(d);
}
// d if it is from lo to hi, which nan is not
inline double within(double d, double lo, double hi, const char* what) {
    if (!(d >= lo && d <= hi)) {
        std::string range = show(num(lo)) + " to " + show(num(hi));
        fail(std::string(what) + " must be from " + range + ", got " + show(num(d)));
    }
    return d;
}
// the rule of the channels: f(signal, 0), or the list of f(channel, its number)
template <class F> Val each(const Val& x, F f) {
    if (!is<Ptr>(x)) return f(arr(x), size_t(0));
    List r;
    for (size_t i = 0; i < lst(x).size(); i++) r.push_back(f(arr(lst(x)[i]), i));
    return mk(std::move(r));
}
// the second signal that goes with channel i of x: an array serves every channel, a list has
// one for each
inline const Array& other(const Val& y, const Val& x, size_t i) {
    if (!is<Ptr>(y)) return arr(y);
    if (!is<Ptr>(x) || lst(x).size() != lst(y).size()) {
        fail("the two signals must have the same number of channels");
    }
    return arr(lst(y)[i]);
}

// --------------------------------------------------------------- transform
// in place; the size is a power of two; the inverse is not scaled
inline void fft2(std::vector<Cx>& a, bool inverse) {
    size_t n = a.size();
    // the roots of unity: those of the last small size are kept, since a vocoder asks for
    // them again and again
    static thread_local std::vector<Cx> kept;
    std::vector<Cx> once;
    std::vector<Cx>& w = n > 65536 ? once : kept;
    if (w.size() != n / 2) {
        w.resize(n / 2);
        for (size_t k = 0; k < n / 2; k++) w[k] = std::polar(1.0, -2 * PI * double(k) / double(n));
    }
    for (size_t i = 1, j = 0; i < n; i++) {  // the elements in bit-reversed order
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        for (size_t i = 0; i < n; i += len) {
            for (size_t k = 0, step = n / len; k < len / 2; k++) {
                double wr = w[k * step].real();
                double wi = inverse ? -w[k * step].imag() : w[k * step].imag();
                Cx &u = a[i + k], &v = a[i + k + len / 2];
                double xr = v.real() * wr - v.imag() * wi, xi = v.real() * wi + v.imag() * wr;
                v = Cx(u.real() - xr, u.imag() - xi);
                u = Cx(u.real() + xr, u.imag() + xi);
            }
        }
    }
}
// any size up to FFT_LIMIT, by Bluestein's method when it is not a power of two; the inverse
// is not scaled
inline std::vector<Cx> dft(std::vector<Cx> a, bool inverse) {
    size_t n = a.size(), m = 1;
    if (n < 2) return a;
    if (!(n & (n - 1))) {
        fft2(a, inverse);
        return a;
    }
    while (m < 2 * n - 1) m <<= 1;
    std::vector<Cx> chirp(n), x(m), y(m);
    for (size_t k = 0; k < n; k++) {
        chirp[k] = std::polar(1.0, (inverse ? PI : -PI) * double(k * k % (2 * n)) / double(n));
        x[k] = a[k] * chirp[k];
        y[k] = y[(m - k) % m] = std::conj(chirp[k]);
    }
    fft2(x, false);
    fft2(y, false);
    for (size_t k = 0; k < m; k++) x[k] *= y[k];
    fft2(x, true);
    for (size_t k = 0; k < n; k++) a[k] = x[k] * chirp[k] / double(m);
    return a;
}
// (fft x n?): (re im), the bins 0 to n/2 of the transform of x cut, or filled with zeros, to
// n points
inline Val fft(List& a, Frame&) {
    size_t points = a.size() > 1 ? whole(a[1], 1, FFT_LIMIT, "n") : 0;
    return each(a[0], [&](const Array& x, size_t) {
        size_t n = points ? points : x.size();
        if (n == 0 || n > FFT_LIMIT) {
            std::string most = std::to_string(FFT_LIMIT);
            fail("a transform has from 1 to " + most + " points, got " + std::to_string(n));
        }
        std::vector<Cx> c(n);
        for (size_t i = 0; i < std::min(n, x.size()); i++) c[i] = x[i];
        c = dft(std::move(c), false);
        Array re(n / 2 + 1), im(n / 2 + 1);
        for (size_t k = 0; k < re.size(); k++) {
            re[k] = c[k].real();
            im[k] = c[k].imag();
        }
        return mk(List{vec(std::move(re)), vec(std::move(im))});
    });
}
// the n real samples whose transform has the bins 0 to n/2 of the spectrum s, which is
// (re im); n is 0 if not given. A list of spectra gives the list of their signals
inline Val inverse(const Val& s, size_t n) {
    Guard g;
    const List& l = lst(s);
    if (!l.empty() && is<Ptr>(l[0])) {
        List r;
        for (auto& one : l) r.push_back(inverse(one, n));
        return mk(std::move(r));
    }
    if (l.size() != 2) fail("a spectrum is a list of two arrays, re and im, got " + show(s));
    const Array &re = arr(l[0]), &im = arr(l[1]);
    size_t bins = re.size();
    if (!n) n = bins > 1 ? 2 * (bins - 1) : 1;
    if (bins == 0 || im.size() != bins) fail("re and im must have the same length, 1 or more");
    if (n / 2 + 1 != bins || n > FFT_LIMIT) {
        std::string samples = std::to_string(n) + " samples";
        fail(std::to_string(bins) + " bins do not make a signal of " + samples);
    }
    std::vector<Cx> c(n);
    for (size_t k = 0; k < bins; k++) {  // the other half of the spectrum mirrors this one
        c[k] = Cx(re[k], im[k]);
        if (k && 2 * k != n) c[n - k] = std::conj(c[k]);
    }
    c = dft(std::move(c), true);
    Array x(n);
    for (size_t k = 0; k < n; k++) x[k] = c[k].real() / double(n);
    return vec(std::move(x));
}
inline Val ifft(List& a, Frame&) {  // (ifft s n?)
    return inverse(a[0], a.size() > 1 ? whole(a[1], 1, FFT_LIMIT, "n") : 0);
}
// (overlap-add frames hop): the sum of the frames, each hop samples after the one before; a
// list of lists is one list of frames for each channel
inline Val overlap_add(List& a, Frame&) {
    size_t hop = whole(a[1], 1, LIMIT, "hop");
    auto one = [&](const List& frames) {
        double total = 0;
        for (size_t i = 0; i < frames.size(); i++) {
            total = std::max(total, double(i) * double(hop) + double(arr(frames[i]).size()));
        }
        if (total > double(LIMIT)) fail("the result is too long");
        Array y(0.0, size_t(total));
        for (size_t i = 0; i < frames.size(); i++) {
            const Array& f = arr(frames[i]);
            for (size_t k = 0; k < f.size(); k++) y[i * hop + k] += f[k];
        }
        return vec(std::move(y));
    };
    const List& l = lst(a[0]);
    if (l.empty() || !is<Ptr>(l[0])) return one(l);
    List r;
    for (auto& channel : l) r.push_back(one(lst(channel)));
    return mk(std::move(r));
}
// (atan2 y x), element by element like the arithmetic of the core
struct Atan2 {
    template <class X, class Y> Array operator()(const X& y, const Y& x) const {
        return std::atan2(y, x);
    }
};

// ---------------------------------------------- convolution, filters, delays
// the convolution of x and y; backwards: y is read from its end, which makes a correlation
inline Array convolve(const Array& x, const Array& y, bool backwards) {
    size_t n = x.size(), m = y.size(), size = 1;
    if (!n || !m) return Array();
    if (n + m - 1 > FFT_LIMIT) {
        fail("the result is too long: at most " + std::to_string(FFT_LIMIT) + " samples");
    }
    auto Y = [&](size_t j) { return y[backwards ? m - 1 - j : j]; };
    Array r(0.0, n + m - 1);
    if (std::min(n, m) <= 32) {  // short: the sums themselves, which are exact
        for (size_t i = 0; i < n; i++) {
            for (size_t j = 0; j < m; j++) r[i + j] += x[i] * Y(j);
        }
        return r;
    }
    while (size < n + m - 1) size <<= 1;
    std::vector<Cx> p(size), q(size);
    for (size_t i = 0; i < n; i++) p[i] = x[i];
    for (size_t j = 0; j < m; j++) q[j] = Y(j);
    fft2(p, false);
    fft2(q, false);
    for (size_t k = 0; k < size; k++) p[k] *= q[k];
    fft2(p, true);
    for (size_t i = 0; i < r.size(); i++) r[i] = p[i].real() / double(size);
    return r;
}
inline Val conv(List& a, Frame&) {  // (conv x y)
    return each(a[0], [&](const Array& x, size_t i) {
        return vec(convolve(x, other(a[1], a[0], i), false));
    });
}
inline Val xcorr(List& a, Frame&) {  // (xcorr x y)
    return each(a[0], [&](const Array& x, size_t i) {
        return vec(convolve(x, other(a[1], a[0], i), true));
    });
}
// (deconv y x eps?): h such that (conv h x) is y, by dividing the spectra with a floor under
// the divisor: H = Y X* / (|X|^2 + eps max|X|^2)
inline Val deconv(List& a, Frame&) {
    double eps = a.size() > 2 ? within(scalar(a[2]), 0, 1, "eps") : 1e-9;
    return each(a[0], [&](const Array& y, size_t i) {
        const Array& x = other(a[1], a[0], i);
        size_t size = 1;
        if (!x.size() || y.size() < x.size()) {
            fail("the first signal must be at least as long as the second, which may not be empty");
        }
        if (y.size() > FFT_LIMIT) {
            fail("the signal is too long: at most " + std::to_string(FFT_LIMIT) + " samples");
        }
        while (size < y.size()) size <<= 1;
        std::vector<Cx> p(size), q(size);
        for (size_t k = 0; k < y.size(); k++) p[k] = y[k];
        for (size_t k = 0; k < x.size(); k++) q[k] = x[k];
        fft2(p, false);
        fft2(q, false);
        double top = 0;
        for (auto& c : q) top = std::max(top, std::norm(c));
        if (!(top > 0 && top < INFINITY)) fail("the second signal is silent, or not finite");
        for (size_t k = 0; k < size; k++) {
            p[k] = p[k] * std::conj(q[k]) / (std::norm(q[k]) + eps * top);
        }
        fft2(p, true);
        Array h(y.size() - x.size() + 1);
        for (size_t k = 0; k < h.size(); k++) h[k] = p[k].real() / double(size);
        return vec(std::move(h));
    });
}
// (filter b a x): a0 y[n] = b0 x[n] + b1 x[n-1] + ... - a1 y[n-1] - ...; transposed direct
// form II
inline Val filter(List& a, Frame&) {
    const Array &b = arr(a[0]), &c = arr(a[1]);
    if (!b.size() || !c.size() || !(std::fabs(c[0]) > 0)) {
        fail("b and a may not be empty, and the first number of a may not be 0");
    }
    size_t order = std::max(b.size(), c.size());
    size_t every = (size_t(1) << 22) / order + 1;  // samples between two polls
    std::vector<double> B(order, 0.0), A(order, 0.0);
    for (size_t k = 0; k < b.size(); k++) B[k] = b[k] / c[0];
    for (size_t k = 0; k < c.size(); k++) A[k] = c[k] / c[0];
    return each(a[2], [&](const Array& x, size_t) {
        Array y(x.size());
        std::vector<double> z(order, 0.0);  // the state; its last element stays 0
        for (size_t n = 0; n < x.size(); n++) {
            if (n % every == 0) poll();
            y[n] = B[0] * x[n] + z[0];
            for (size_t k = 1; k < order; k++) z[k - 1] = B[k] * x[n] - A[k] * y[n] + z[k];
        }
        return vec(std::move(y));
    });
}
// (svf x freq q rate kind?): a state-variable filter (the trapezoidal one), which stays
// stable while freq and q move
inline Val svf(List& a, Frame&) {
    static const char* kinds[] = {"low", "band", "high", "notch"};
    const Array &f = arr(a[1]), &q = arr(a[2]);
    double rate = within(scalar(a[3]), 1e-9, 1e12, "rate");
    size_t kind = 0;
    if (a.size() > 4) {
        while (kind < 4 && sym(a[4]) != kinds[kind]) kind++;
    }
    if (kind == 4) fail("the kind is low, band, high or notch, got " + show(a[4]));
    return each(a[0], [&](const Array& x, size_t) {
        bool moving = f.size() > 1 || q.size() > 1;
        if ((f.size() != 1 && f.size() != x.size()) || (q.size() != 1 && q.size() != x.size())) {
            fail("freq and q must be single numbers, or as long as the signal");
        }
        Array y(x.size());
        double s1 = 0, s2 = 0;                  // the two states
        double k = 0, a1 = 0, a2 = 0, a3 = 0;  // the coefficients
        for (size_t n = 0; n < x.size(); n++) {
            if (n % 65536 == 0) poll();
            if (n == 0 || moving) {
                double fn = f[f.size() > 1 ? n : 0], qn = q[q.size() > 1 ? n : 0];
                if (!(fn >= 0 && qn > 0)) fail("freq must be 0 or more, and q above 0");
                double g = std::tan(PI * std::min(fn / rate, 0.49));
                k = 1 / qn;
                a1 = 1 / (1 + g * (g + k));
                a2 = g * a1;
                a3 = g * a2;
            }
            double v3 = x[n] - s2, v1 = a1 * s1 + a2 * v3, v2 = s2 + a2 * s1 + a3 * v3;
            s1 = 2 * v1 - s1;
            s2 = 2 * v2 - s2;
            if (kind == 0) y[n] = v2;
            else if (kind == 1) y[n] = v1;
            else if (kind == 2) y[n] = x[n] - k * v1 - v2;
            else y[n] = x[n] - k * v1;
        }
        return vec(std::move(y));
    });
}
// one delay line that feeds itself: a comb with a lowpass in the loop, or Schroeder's allpass
inline Val echo(List& a, bool allpass) {
    size_t d = whole(a[1], 1, LIMIT, "delay");
    double g = within(scalar(a[2]), -1e6, 1e6, allpass ? "gain" : "feedback");
    double damp = allpass ? 0 : within(scalar(a[3]), 0, 1, "damp");
    return each(a[0], [&](const Array& x, size_t) {
        Array y(x.size());
        // what went in the line d samples ago: never read before it is that old
        std::vector<double> line(std::min(d, x.size()), 0.0);
        double low = 0;
        for (size_t n = 0; n < x.size(); n++) {
            double back = n < d ? 0 : line[n % d];
            if (allpass) {
                double v = x[n] + g * back;
                y[n] = back - g * v;
                back = v;
            } else {
                low = back + damp * (low - back);
                y[n] = back = x[n] + g * low;
            }
            line[n % line.size()] = back;
        }
        return vec(std::move(y));
    });
}
inline Val comb(List& a, Frame&) {  // (comb x delay feedback damp)
    return echo(a, false);
}
inline Val allpass(List& a, Frame&) {  // (allpass x delay gain)
    return echo(a, true);
}
// (interp x pos): x between its samples, on a straight line; silence outside x
inline Val interp(List& a, Frame&) {
    const Array& p = arr(a[1]);
    return each(a[0], [&](const Array& x, size_t) {
        auto v = [&](double i) { return i >= 0 && i < double(x.size()) ? x[size_t(i)] : 0.0; };
        Array y(p.size());
        for (size_t k = 0; k < p.size(); k++) {
            double i = std::floor(p[k]);
            if (std::fabs(p[k]) < INFINITY) y[k] = v(i) + (p[k] - i) * (v(i + 1) - v(i));
            else y[k] = p[k] != p[k] ? NAN : 0;
        }
        return vec(std::move(y));
    });
}
// the interpolation kernel at t samples from its centre: a sinc with 16 zero crossings a side
// under a Blackman window, read from a table of 512 points per crossing; 0 beyond
inline double kernel(double t) {
    const int zeros = 16, steps = 512;
    static const std::vector<double> table = [] {
        std::vector<double> h(zeros * steps + 2, 0.0);
        for (int i = 0; i < zeros * steps; i++) {
            double u = double(i) / steps, w = PI * u / zeros;
            double sinc = i ? std::sin(PI * u) / (PI * u) : 1;
            h[i] = sinc * (0.42 + 0.5 * std::cos(w) + 0.08 * std::cos(2 * w));
        }
        return h;
    }();
    double p = std::fabs(t) * steps;
    if (!(p < zeros * steps)) return 0;
    size_t i = size_t(p);
    return table[i] + (p - double(i)) * (table[i + 1] - table[i]);
}
// x at the position pos, with nothing above fc times its Nyquist frequency (fc at most 1)
inline double band(const Array& x, double pos, double fc) {
    double sum = 0, top = std::min(std::floor(pos + 16 / fc), double(x.size()) - 1);
    for (double m = std::max(std::ceil(pos - 16 / fc), 0.0); m <= top; m++) {
        sum += x[size_t(m)] * kernel(fc * (pos - m));
    }
    return fc * sum;
}
inline Val resample(List& a, Frame&) {  // (resample x from to): x at another sample rate
    double from = within(scalar(a[1]), 1e-9, 1e12, "from");
    double ratio = within(scalar(a[2]), 1e-9, 1e12, "to") / from, fc = std::min(1.0, ratio);
    return each(a[0], [&](const Array& x, size_t) {
        double n = std::floor(double(x.size()) * ratio + 0.5);
        if (!(n <= double(LIMIT))) fail("the result is too long");
        Array y(0.0, size_t(n));
        for (size_t k = 0, every = size_t(4096 * fc) + 1; k < y.size(); k++) {
            if (k % every == 0) poll();
            y[k] = band(x, double(k) / ratio, fc);
        }
        return vec(std::move(y));
    });
}

// ------------------------------------------------------------- generators
// n numbers from lo to hi, evenly spread: the same for the same seed, on every system
inline Val uniform(List& a, double lo, double hi) {
    size_t n = whole(a[0], 0, LIMIT, "n");
    static thread_local std::mt19937_64 common{std::random_device{}()};
    std::mt19937_64 seeded(a.size() > 1 ? whole(a[1], 0, size_t(1) << 53, "seed") : 0);
    std::mt19937_64& g = a.size() > 1 ? seeded : common;
    Array r(n);
    for (size_t i = 0; i < n; i++) r[i] = lo + (hi - lo) * double(g() >> 11) / 9007199254740992.0;
    return vec(std::move(r));
}
inline Val rand(List& a, Frame&) {  // (rand n seed?)
    return uniform(a, 0, 1);
}
inline Val noise(List& a, Frame&) {  // (noise n seed?)
    return uniform(a, -1, 1);
}
// (cumsum x): the running sum, with the rounding errors carried along (Neumaier's sum), so
// that a phase stays exact over millions of samples
inline Val cumsum(List& a, Frame&) {
    return each(a[0], [](const Array& x, size_t) {
        Array y(x.size());
        double sum = 0, lost = 0;
        for (size_t i = 0; i < x.size(); i++) {
            double t = sum + x[i];
            lost += std::fabs(sum) >= std::fabs(x[i]) ? (sum - t) + x[i] : (x[i] - t) + sum;
            sum = t;
            y[i] = sum + lost;
        }
        return vec(std::move(y));
    });
}
// (bpf points n curve?): n samples of the line through points, which are times and values
inline Val bpf(List& a, Frame&) {
    std::vector<double> p;  // time, value, time, value ...
    if (is<Num>(a[0])) {
        p.assign(std::begin(arr(a[0])), std::end(arr(a[0])));
    } else {
        for (auto& e : lst(a[0])) {
            size_t before = p.size();
            if (is<Num>(e)) p.insert(p.end(), std::begin(arr(e)), std::end(arr(e)));
            else for (auto& s : lst(e)) p.push_back(scalar(s));
            if (p.size() != before + 2) fail("a point is a time and a value, got " + show(e));
        }
    }
    size_t n = whole(a[1], 0, LIMIT, "n");
    double curve = a.size() > 2 ? within(scalar(a[2]), 1e-3, 1e3, "curve") : 1;
    if (p.empty() || p.size() % 2) fail("expected points: times and values, in pairs");
    size_t last = p.size() / 2 - 1;
    for (size_t i = 0; i <= last; i++) {
        if (!(std::fabs(p[2 * i]) < INFINITY) || (i && p[2 * i] < p[2 * i - 2])) {
            fail("the times must be finite, and may not go back");
        }
    }
    Array y(n);
    for (size_t k = 0, j = 0; k < n; k++) {  // j: the segment, from point j to point j + 1
        double t = n > 1 ? p[0] + (p[2 * last] - p[0]) * double(k) / double(n - 1) : p[0];
        while (j + 1 < last && t >= p[2 * j + 2]) j++;
        if (last == 0) {
            y[k] = p[1];
            continue;
        }
        double span = p[2 * j + 2] - p[2 * j];
        double part = span > 0 ? std::min((t - p[2 * j]) / span, 1.0) : 1;
        y[k] = p[2 * j + 1] + (p[2 * j + 3] - p[2 * j + 1]) * std::pow(std::max(part, 0.0), curve);
    }
    return vec(std::move(y));
}

// -------------------------------------------------------------- wav files
struct Wav {
    double rate = 0;
    size_t channels = 0, frames = 0, bits = 0;
    bool real = false;        // floats, not whole numbers
    std::vector<Array> data;  // one array for each channel
};
// one sample from its bytes, the lowest first: -1 to 1
inline double sample(const unsigned char* p, size_t bytes, bool real) {
    uint64_t v = 0, half = uint64_t(1) << (8 * bytes - 1);
    for (size_t k = bytes; k--;) v = v << 8 | p[k];
    if (real && bytes == 4) {
        uint32_t low = uint32_t(v);
        float single;
        memcpy(&single, &low, 4);
        return double(single);
    }
    if (real) {
        double twice;
        memcpy(&twice, &v, 8);
        return twice;
    }
    if (bytes == 1) return (double(v) - 128) / 128;  // 8 bits have no sign
    return double(int64_t(v ^ half) - int64_t(half)) / double(half);
}
// a wav file: its description and, if asked, its samples. Nothing is read that the length of
// the file does not hold
inline Wav wav(const Val& name, bool samples) {
    std::ifstream in(str(name), std::ios::binary);
    unsigned char h[40];
    auto bad = [&](const char* why) {
        fail(str(name) + " is not a wav file that can be read: " + why);
    };
    auto get = [&](size_t n) {
        return bool(in.read(reinterpret_cast<char*>(h), std::streamsize(n)));
    };
    auto u = [&](int at, int bytes) {  // a number of the header, the lowest byte first
        uint32_t v = 0;
        for (int i = bytes; i--;) v = v << 8 | h[at + i];
        return v;
    };
    in.seekg(0, std::ios::end);
    std::streamoff length = in.tellg();
    in.seekg(0);
    if (!in || length < 0) fail("cannot open " + str(name));
    if (!get(12) || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4)) bad("no RIFF WAVE header");
    Wav w;
    for (;;) {  // the chunks: the format must come before the data; the others are skipped
        if (!get(8)) bad(w.channels ? "no data" : "no format");
        uint32_t size = u(4, 4);
        if (!memcmp(h, "fmt ", 4)) {
            uint32_t read = std::min<uint32_t>(size, 40);
            if (size < 16 || !get(read)) bad("the format is cut short");
            uint32_t tag = u(0, 2), block = u(12, 2);
            w.channels = u(2, 2);
            w.rate = u(4, 4);
            w.bits = u(14, 2);
            if (tag == 0xFFFE && size >= 40) tag = u(24, 2);  // extensible: the tag is further on
            w.real = tag == 3;
            bool pcm = tag == 1 && (w.bits == 8 || w.bits == 16 || w.bits == 24 || w.bits == 32);
            bool known = pcm || (w.real && (w.bits == 32 || w.bits == 64));
            if (!known || !w.channels || !w.rate || block != w.channels * w.bits / 8) {
                bad("the format is not PCM of 8, 16, 24 or 32 bits, nor float of 32 or 64");
            }
            in.seekg(std::streamoff(size - read + (size & 1)), std::ios::cur);
        } else if (!memcmp(h, "data", 4)) {
            size_t bytes = w.bits / 8, block = w.channels * bytes;
            if (!w.channels) bad("the data come before the format");
            if (std::streamoff(size) > length - in.tellg()) bad("the data are cut short");
            w.frames = size / block;
            if (!samples) return w;
            if (w.frames * w.channels > LIMIT) bad("too long");
            w.data.assign(w.channels, Array(w.frames));
            std::vector<unsigned char> raw(block * std::max<size_t>(1, 65536 / block));
            for (size_t f = 0; f < w.frames;) {
                size_t count = std::min(raw.size() / block, w.frames - f);
                std::streamsize part = std::streamsize(count * block);
                in.read(reinterpret_cast<char*>(raw.data()), part);
                if (!in) bad("the data are cut short");
                for (size_t i = 0; i < count; i++, f++) {
                    for (size_t c = 0; c < w.channels; c++) {
                        w.data[c][f] = sample(&raw[(i * w.channels + c) * bytes], bytes, w.real);
                    }
                }
            }
            return w;
        } else {
            in.seekg(std::streamoff(size) + (size & 1), std::ios::cur);
        }
    }
}
inline Val read_wav(List& a, Frame&) {  // (read-wav path): (rate channel ...)
    Wav w = wav(a[0], true);
    List r{num(w.rate)};
    for (auto& c : w.data) r.push_back(vec(std::move(c)));
    return mk(std::move(r));
}
inline Val wav_info(List& a, Frame&) {  // (wav-info path): (rate channels frames bits kind)
    Wav w = wav(a[0], false);
    Val kind{Sym{w.real ? "float" : "pcm"}};
    return mk(List{num(w.rate), num(double(w.channels)), num(double(w.frames)),
                   num(double(w.bits)), kind});
}
// (write-wav path rate x): 32-bit floats, the samples as they are. More than two channels
// have the extensible header, as the format asks, with no speakers named
inline Val write_wav(List& a, Frame&) {
    uint64_t rate = whole(a[1], 1, 0xFFFFFFFFu, "rate");
    std::vector<const Array*> ch;
    if (!is<Ptr>(a[2])) ch.push_back(&arr(a[2]));
    else for (auto& c : lst(a[2])) ch.push_back(&arr(c));
    if (ch.empty() || ch.size() > 65535 / 4) {
        fail("expected from 1 to 16383 channels, got " + std::to_string(ch.size()));
    }
    for (auto c : ch) {
        if (c->size() != ch[0]->size()) fail("the channels must have the same length");
    }
    uint64_t block = ch.size() * 4, bytes = block * ch[0]->size();
    bool wide = ch.size() > 2;
    if (bytes > 0xFFFFFFFFu - 128 || rate * block > 0xFFFFFFFFu) {
        fail("too long, or too fast, for a wav file: it holds 4 GB at most");
    }
    std::string s = "RIFF";
    auto put = [&](uint64_t v, int n) {  // a number in n bytes, the lowest first
        for (int i = 0; i < n; i++) s += char(v >> (8 * i) & 255);
    };
    put((wide ? 72 : 48) + bytes, 4);
    s += "WAVEfmt ";
    put(wide ? 40 : 16, 4);
    put(wide ? 0xFFFE : 3, 2);  // 3: floats
    put(ch.size(), 2);
    put(rate, 4);
    put(rate * block, 4);
    put(block, 2);
    put(32, 2);
    if (wide) {
        put(22, 2);
        put(32, 2);
        put(0, 4);
        put(3, 2);
        s += std::string("\0\0\0\0\x10\0\x80\0\0\xAA\0\x38\x9B\x71", 14);
    }
    s += "fact";
    put(4, 4);
    put(ch[0]->size(), 4);
    s += "data";
    put(bytes, 4);
    std::ofstream out(str(a[0]), std::ios::binary);
    for (size_t f = 0; f < ch[0]->size(); f++) {
        for (auto c : ch) {
            double d = (*c)[f];
            bool fits = std::fabs(d) <= 3.4e38 || d != d;  // too large for a float: infinite
            float single = fits ? float(d) : float(std::copysign(INFINITY, d));
            uint32_t v;
            memcpy(&v, &single, 4);
            put(v, 4);
        }
        if (s.size() >= 65536) {
            out.write(s.data(), std::streamsize(s.size()));
            s.clear();
        }
    }
    out.write(s.data(), std::streamsize(s.size()));
    out.close();
    if (!out) fail("cannot write " + str(a[0]));
    return a[0];
}

// ---------------------------------------------------------- phase vocoder
// One engine for pvoc, morph and whiten. The output is made of frames a quarter of a frame
// apart. For each one the input is read twice, at the place the frame stands for and one hop
// before it, both at the speed that gives the new pitch: the phase each bin gains between the
// two readings is the phase it must gain in the output, so no frequency is ever estimated.
// The phases are locked: each peak of the spectrum takes that advance, and the bins around a
// peak keep the phase they have relative to it. The spectral envelope is found by smoothing
// the spectrum through its cepstrum; with it the formants are moved apart from the pitch,
// exchanged with those of a second sound, or flattened. A parameter is a number, or a curve:
// an array read along the input, from its first value at the start of the sound to its last
// at the end, whatever its length.
struct Voc {
    const Array *stretch, *pitch, *formant;  // null: 1 everywhere
    const Array *amp, *env, *flat;           // null: 0 everywhere
    size_t size;                             // the length of a frame
    size_t order;                            // the terms of the cepstrum kept for an envelope
};
inline double along(const Array& c, double u) {  // the curve c at u, from 0 to 1
    double p = std::min(std::max(u, 0.0), 1.0) * double(c.size() - 1);
    size_t i = std::min(size_t(p), c.size() - 1), j = std::min(i + 1, c.size() - 1);
    return c[i] + (p - double(i)) * (c[j] - c[i]);
}
// the spectrum of the windowed frame of x around centre, read every step samples, and back
// samples (of the frame) earlier
inline std::vector<Cx> frame(const Array& x, double centre, double step, size_t back,
                             const Array& window) {
    size_t n = window.size();
    std::vector<Cx> c(n);
    for (size_t k = 0; k < n; k++) {
        double pos = centre + (double(k) - double(n / 2) - double(back)) * step;
        if (step != 1) c[k] = window[k] * band(x, pos, std::min(1.0, 1 / step));
        else if (pos >= 0 && pos < double(x.size())) c[k] = window[k] * x[size_t(pos)];
    }
    return dft(std::move(c), false);
}
// the spectral envelope of the spectrum s: its log, smoothed by keeping the first order terms
// of its cepstrum. A few rounds, each smoothing the larger of the spectrum and the last
// envelope, raise it from the mean of the partials to their peaks (the "true envelope").
// What is 60 dB below the largest bin does not count
inline std::vector<double> envelope(const std::vector<Cx>& s, size_t order) {
    size_t n = s.size();
    std::vector<double> top(n), e(n, -INFINITY);
    double floor = 1e-12;
    for (auto& c : s) floor = std::max(floor, 1e-3 * std::abs(c));
    for (size_t k = 0; k < n; k++) top[k] = std::log(std::abs(s[k]) + floor);
    for (int round = 0; round < 8; round++) {
        std::vector<Cx> c(n);
        for (size_t k = 0; k < n; k++) c[k] = std::max(top[k], e[k]);
        c = dft(std::move(c), true);
        for (size_t k = order + 1; k + order < n; k++) c[k] = 0;
        c = dft(std::move(c), false);
        for (size_t k = 0; k < n; k++) e[k] = c[k].real() / double(n);
    }
    for (auto& d : e) d = std::exp(d);
    return e;
}
inline Cx unit(Cx c) {  // the phase alone
    double m = std::abs(c);
    return m > 0 && m < INFINITY ? c / m : Cx(1, 0);
}
inline Array vocode(const Array& x, const Array* y, const Voc& v) {
    size_t size = v.size, hop = size / 4, bins = size / 2 + 1;
    double n = double(x.size());
    for (auto c : {v.stretch, v.pitch, v.formant, v.amp, v.env, v.flat}) {
        if (!c->size()) fail("a curve may not be empty");
    }
    Array window(size);
    for (size_t k = 0; k < size; k++) {
        window[k] = 0.5 - 0.5 * std::cos(2 * PI * double(k) / double(size));
    }

    // where in the input each frame of the output is read: a frame covers hop / stretch
    // samples of the input
    std::vector<double> at;
    double length = 0;
    for (double p = 0; p < n;) {
        double s = within(along(*v.stretch, p / n), 1e-6, 1e6, "stretch");
        double step = std::min(double(hop) / s, n - p);
        at.push_back(p);
        p += step;
        length += step * s;
        if (at.size() * hop > LIMIT) fail("the result is too long");
    }

    // frame j is centred at j * hop + size / 2 in out; weight is the sum of the windows there
    Array out(0.0, at.size() * hop + size), weight(0.0, at.size() * hop + size);
    std::vector<Cx> last(bins), now(bins), full(size);
    std::vector<double> mag(bins), ex, ey;
    std::vector<size_t> peaks;
    for (size_t j = 0; j < at.size(); j++) {
        poll();
        double u = at[j] / n, centre = std::floor(at[j] + 0.5);
        double r = within(along(*v.pitch, u), 1.0 / 16, 16, "pitch");
        double f = within(along(*v.formant, u), 1.0 / 16, 16, "formant");
        double a = within(along(*v.amp, u), 0, 1, "amp");
        double e = within(along(*v.env, u), 0, 1, "env");
        double w = within(along(*v.flat, u), 0, 1, "amount");
        std::vector<Cx> A = frame(x, centre, r, 0, window), B = frame(x, centre, r, hop, window);
        std::vector<Cx> C, D;
        if (y) {  // the second sound is read at the same fraction of its length
            double there = std::floor(u * double(y->size()) + 0.5);
            C = frame(*y, there, 1, 0, window);
            D = frame(*y, there, 1, hop, window);
        }
        bool second = y && a > 0.5;  // the phases follow the sound that weighs more
        const std::vector<Cx> &S = second ? C : A, &T = second ? D : B;
        if (f != r || w != 0 || (y && e != a)) ex = envelope(A, v.order);
        if (y && e != a) ey = envelope(C, v.order);

        double before = 0, after = 0;  // the energy of the frame
        for (size_t k = 0; k < bins; k++) {  // the amplitudes
            double m = std::abs(A[k]);
            before += m * m;
            if (f != r) {  // the envelope went with the pitch: put it where formant says
                double p = std::min(double(k) * r / f, double(bins - 1));
                size_t i = std::min(size_t(p), bins - 2);
                m *= (ex[i] + (p - double(i)) * (ex[i + 1] - ex[i])) / ex[k];
            }
            if (y) m = std::pow(m, 1 - a) * std::pow(std::abs(C[k]), a);
            if (y && e != a) m *= std::pow(ey[k] / ex[k], e - a);
            if (w != 0) m *= std::pow(ex[k], -w);
            mag[k] = m;
            after += m * m;
        }
        if (w != 0 && after > 0) {  // flattening keeps the energy
            for (auto& m : mag) m *= std::sqrt(before / after);
        }

        peaks.clear();  // the phases: a peak is a bin larger than the two on each side of it
        for (size_t k = 0; k < bins; k++) {
            bool top = true;
            for (size_t d = 1; d <= 2; d++) {
                if (k >= d && mag[k - d] >= mag[k]) top = false;
                if (k + d < bins && mag[k + d] > mag[k]) top = false;
            }
            if (top) peaks.push_back(k);
        }
        Cx turn;  // what the phase of a peak gains from the input to the output
        // each bin goes with the nearest peak, and turns as it does
        for (size_t k = 0, i = 0, held = bins; k < bins; k++) {
            while (i + 1 < peaks.size() && 2 * k >= peaks[i] + peaks[i + 1]) i++;
            size_t p = peaks.empty() ? k : peaks[i];
            if (p != held) {
                Cx to = j ? unit(last[p]) * unit(S[p] * std::conj(T[p])) : unit(S[p]);
                turn = to * std::conj(unit(S[p]));
            }
            held = p;
            now[k] = mag[k] * unit(S[k]) * turn;
        }
        last = now;

        for (size_t k = 0; k < bins; k++) {  // back to samples, and into the output
            full[k] = now[k];
            if (k && 2 * k != size) full[size - k] = std::conj(now[k]);
        }
        full = dft(std::move(full), true);
        for (size_t k = 0; k < size; k++) {
            out[j * hop + k] += full[k].real() / double(size) * window[k];
            weight[j * hop + k] += window[k] * window[k];
        }
    }
    Array result(size_t(length + 0.5));
    for (size_t t = 0; t < result.size(); t++) {
        double sum = weight[t + size / 2];
        result[t] = sum > 1e-9 ? out[t + size / 2] / sum : 0;
    }
    return result;
}
// the vocoder on each channel of x; the optional length of a frame is argument number at,
// and the optional order of the envelope follows it
inline Val vocoder(const Val& x, const Val* y, Voc v, List& a, size_t at) {
    static const Array one(1.0, 1), zero(0.0, 1);
    for (auto c : {&v.stretch, &v.pitch, &v.formant}) {
        if (!*c) *c = &one;
    }
    for (auto c : {&v.amp, &v.env, &v.flat}) {
        if (!*c) *c = &zero;
    }
    v.size = a.size() > at ? whole(a[at], 64, 65536, "size") : 2048;
    if (v.size % 4) fail("size must be a multiple of 4, got " + show(a[at]));
    v.order = a.size() > at + 1 ? whole(a[at + 1], 1, v.size / 2 - 1, "order") : v.size / 32;
    return each(x, [&](const Array& channel, size_t i) {
        return vec(vocode(channel, y ? &other(*y, x, i) : nullptr, v));
    });
}
inline Val pvoc(List& a, Frame&) {  // (pvoc x stretch pitch formant size? order?)
    Voc v{&arr(a[1]), &arr(a[2]), &arr(a[3]), nullptr, nullptr, nullptr, 0, 0};
    return vocoder(a[0], nullptr, v, a, 4);
}
inline Val morph(List& a, Frame&) {  // (morph x y amp env size? order?)
    Voc v{nullptr, nullptr, nullptr, &arr(a[2]), &arr(a[3]), nullptr, 0, 0};
    return vocoder(a[0], &a[1], v, a, 4);
}
inline Val whiten(List& a, Frame&) {  // (whiten x amount size? order?)
    Voc v{nullptr, nullptr, nullptr, nullptr, nullptr, &arr(a[1]), 0, 0};
    return vocoder(a[0], nullptr, v, a, 2);
}

// the table, written as in core.h: a comment that starts with three slashes is the manual's
// text for the entry of its line, and goes on in such comments on the lines below
inline const Prim dsp_prims[] = {
    Prim{"read-wav", "path", read_wav},      /// [Sound files] The list of the sample rate and of
                                             /// one array for each channel, however many, the
                                             /// samples from -1 to 1. Reads PCM of 8, 16, 24 and
                                             /// 32 bits and floats of 32 and 64 bits.
    Prim{"write-wav", "path rate x", write_wav},  /// Writes the signal `x`, an array or a list of
                                                  /// any number of channels, all of the same
                                                  /// length, as a wav file of 32-bit floats (4 GB
                                                  /// at most); gives `path`.
    Prim{"wav-info", "path", wav_info},      /// The list of the sample rate, the number of
                                             /// channels, the number of samples of each, the bits
                                             /// of a sample and `pcm` or `float`, without reading
                                             /// the samples.
    Prim{"fft", "x n?", fft},                /// [Spectra] The spectrum `(re im)` of a signal of any
                                             /// length, cut or filled with zeros to `n` samples
                                             /// if `n` is given: two arrays for the bins from 0
                                             /// to `n`/2. At most 16777216 points.
    Prim{"ifft", "s n?", ifft},              /// The signal that has the spectrum `s`, as `fft`
                                             /// gives it: `(ifft (fft x))` is `x`. Its length is
                                             /// `n`, or twice the number of bins less 2, so an
                                             /// odd length must be given. A list of spectra gives
                                             /// the list of their signals.
    Prim{"overlap-add", "frames hop", overlap_add},  /// The sum of a list of arrays, each placed
                                                     /// `hop` samples after the one before.
    Prim{"atan2", "y x", arith<Atan2, 0>},   /// The angle of the point `x`, `y`, from -pi to pi,
                                             /// element by element: the phase of a spectrum is
                                             /// `(atan2 im re)`.
    Prim{"filter", "b a x", filter},         /// [Filters] The recursive filter with the
                                             /// coefficients `b` (of the input) and `a` (of the
                                             /// output, the first not 0): `a0 y[n] = b0 x[n] + b1
                                             /// x[n-1] + ... - a1 y[n-1] - ...`.
    Prim{"svf", "x freq q rate kind?", svf},  /// A state-variable filter at `freq` Hz with quality
                                              /// `q`; both may be arrays as long as `x`, to change
                                              /// in time. `kind` is `'low` (if none is given),
                                              /// `'band`, `'high` or `'notch`. `freq` is held
                                              /// below 0.49 `rate`.
    Prim{"comb", "x delay feedback damp", comb},  /// `x` plus its own output of `delay` samples
                                                  /// before, times `feedback`, through a lowpass:
                                                  /// `damp` from 0 (none) to 1. The result is as
                                                  /// long as `x`: add zeros to hear the tail.
    Prim{"allpass", "x delay gain", allpass},  /// The allpass filter of Schroeder: echoes every
                                               /// `delay` samples, all frequencies as loud as
                                               /// before.
    Prim{"conv", "x y", conv},               /// The convolution of two signals, as long as both
                                             /// together less one. `y` is one array for every
                                             /// channel of `x`, or a list of as many.
    Prim{"xcorr", "x y", xcorr},             /// The correlation of `x` with `y` at every lag: the
                                             /// element `(length y)` - 1 is lag 0, and those after
                                             /// it are `y` moved later.
    Prim{"deconv", "y x eps?", deconv},      /// The signal which convolved with `x` gives `y`:
                                             /// `(deconv (conv h x) x)` is `h`. It divides the
                                             /// spectra as Y X* / (|X|^2 + `eps` max|X|^2):
                                             /// `eps`, 1e-9 if not given, keeps the result small
                                             /// where `x` has almost nothing; larger is steadier
                                             /// with noise, 0 is the plain division. A frequency
                                             /// that `x` lacks altogether cannot come back.
    Prim{"interp", "x pos", interp},         /// The signal read at the positions `pos`, an array
                                             /// of indices that need not be whole, on a line
                                             /// between two samples; 0 outside the signal.
    Prim{"resample", "x from to", resample},  /// The signal at the sample rate `to`, given at the
                                              /// rate `from`: as long as before times `to`/`from`,
                                              /// with nothing above the lower of the two Nyquist
                                              /// frequencies (a sinc of 16 zero crossings a side
                                              /// under a Blackman window).
    Prim{"rand", "n seed?", rand},           /// [Generators] `n` random numbers from 0 to 1, evenly
                                             /// spread. With a `seed`, a whole number, they are
                                             /// the same every time.
    Prim{"noise", "n seed?", noise},         /// `n` samples of white noise from -1 to 1; `seed` as
                                             /// for `rand`.
    Prim{"cumsum", "x", cumsum},             /// The running sum: each element is the sum of those
                                             /// of `x` up to it.
    Prim{"bpf", "points n curve?", bpf},     /// `n` samples of the line through `points`: an array
                                             /// of times and values in turn, `[0 0 1 1 4 0]`, or a
                                             /// list of such pairs. The times, in any unit, are
                                             /// stretched over the `n` samples. With `curve` each
                                             /// segment bends: the way along it is raised to that
                                             /// power (1 is straight).
    Prim{"pvoc", "x stretch pitch formant size? order?", pvoc},  /// [Phase vocoder] The sound
        /// `stretch` times longer, its pitch times `pitch` and its formants times `formant`,
        /// each on its own: `(pvoc x 2 1 1)` lasts twice as long,
        /// `(pvoc x 1 2 1)` is an octave up with the formants where they were, `(pvoc x 1 2 2)`
        /// moves them with the pitch. Each of the three is a number, or an array read along the
        /// input: its first value at the start of `x`, its last at the end, whatever its length.
        /// `size`, 2048 if not given, is the length of a frame. `order`, `size`/32 if not given,
        /// is the number of terms of the cepstrum kept for the envelope that carries the
        /// formants: fewer give a smoother envelope, more follow the partials.
    Prim{"morph", "x y amp env size? order?", morph},
        /// Between two sounds, as long as `x`; `y` is read at the same fraction of its length. A
        /// spectrum is taken as an envelope (the formants) times a detail (the partials): `env`,
        /// from 0 to 1, goes from the envelope of `x` to that of `y`, and `amp` does the same for
        /// the detail. `(morph x y 0 1)` gives `x` the formants of `y`; with both at 1 the result
        /// is `y`. Both may be arrays, as for `pvoc`; `size` and `order` are those of `pvoc`.
    Prim{"whiten", "x amount size? order?", whiten},
        /// The sound with its spectral envelope flattened: `amount` from 0 (as it is) to 1 (flat),
        /// a number or an array as for `pvoc`. The energy of each frame is kept. `size` and
        /// `order` are those of `pvoc`.
};
}
#endif // GENESIS_DSP_H

// eof
