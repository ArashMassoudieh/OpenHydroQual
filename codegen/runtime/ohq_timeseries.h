/*
 * OpenHydroQual - Codegen runtime: time series + forecast kernels
 * Copyright (C) 2025 EnviroInformatics, LLC
 *
 * A minimal, dependency-free time series (only STL) providing:
 *   - interpol(t)      : linear interpolation with flat extrapolation
 *   - ekr(t, lambda)   : forward exponential kernel  (interpreter _ekr)
 *   - gkr(t, mu, sigma): Gaussian kernel             (interpreter _gkr)
 *
 * The kernels reproduce aquifolium/src/TimeSeries.hpp
 * Exponential_Kernel / Gaussian_Kernel so a generated forecast matches the
 * interpreter bit-for-bit (same discretization).
 */
#ifndef OHQ_TIMESERIES_H
#define OHQ_TIMESERIES_H

#include <vector>
#include <string>
#include <fstream>
#include <sstream>
#include <cmath>
#include <algorithm>
#include <map>
#include <limits>

namespace ohq {

class TimeSeries {
public:
    std::vector<double> t;   // ascending sample times
    std::vector<double> c;   // sample values
    double fallback = 0.0;   // value of an EMPTY series (the quantity's template "default",
                             // as Quan::EmptySeriesValue in the interpreter)

    TimeSeries() = default;

    std::size_t size() const { return t.size(); }
    bool empty() const { return t.empty(); }

    void push(double ti, double ci) { t.push_back(ti); c.push_back(ci); }

    // Native precipitation: ordered nonoverlapping interval TOTAL depths.
    // Build on a temporary series so rejection cannot destroy existing forcing.
    bool setPrecipitation(const double* start,const double* end,const double* depth,int n) {
        if(n<0 || (n && (!start || !end || !depth)))return false;
        std::map<double,double> knots;
        for(int k=0;k<n;++k){
            double w=end[k]-start[k];
            if(!std::isfinite(start[k]) || !std::isfinite(end[k]) || !std::isfinite(depth[k])
               || !std::isfinite(w) || w<=0 || depth[k]<0 || (k && start[k]<end[k-1]))return false;
            double rate=depth[k]/w;if(!std::isfinite(rate))return false;
            if(k==0 || start[k]>end[k-1]){
                double before=start[k]-std::max(1.0,std::abs(start[k]))*std::numeric_limits<double>::epsilon();
                if(!std::isfinite(before))return false;
                knots[before]=0;
            }
            knots[start[k]]=rate;knots[std::nextafter(end[k],start[k])]=rate;knots[end[k]]=0;
        }
        TimeSeries replacement;
        for(const auto& p:knots)replacement.push(p.first,p.second);
        *this=replacement;return true;
    }
    double average(double time,double dt) const {
        if(!std::isfinite(time) || !std::isfinite(dt) || dt<=0 || !std::isfinite(time+dt) || time+dt<=time)
            return 0; // no active step during construction
        if(t.size()<2)return 0;
        double stop=std::min(time+dt,t.back()),x=std::max(time,t.front());
        if(x>=stop)return 0;
        auto it=std::upper_bound(t.begin(),t.end(),x);
        size_t j=it==t.begin()?0:size_t(it-t.begin()-1);
        long double volume=0;
        while(x<stop && j+1<t.size()){
            double y=std::min(stop,t[j+1]);
            double a=(x-t[j])/(t[j+1]-t[j]),b=(y-t[j])/(t[j+1]-t[j]);
            double v0=c[j]+(c[j+1]-c[j])*a,v1=c[j]+(c[j+1]-c[j])*b;
            volume+=(static_cast<long double>(v0)+v1)*.5L*(y-x);x=y;++j;
        }
        return double(volume/dt);
    }

    // ---- interpreter parity: TimeSeries::assign_D / interpol_D --------------
    // d[i] = time from sample i to the LAST sample of the constant run that
    // starts at i (one sample spacing where the value changes right away), so a
    // step from inside a dry spell stops on its last dry sample rather than on
    // the first wet one. interpolD interpolates d, floored at the local spacing.
    // The solver clamps dt to the minimum over every forcing series, as does
    // System::GetMinimumNextTimeStepSize.
    mutable std::vector<double> d;
    void assignD() const
    {
        const size_t n = t.size();
        d.assign(n, 0.0);
        if (n == 0) return;
        std::vector<size_t> runEnd(n, n - 1);   // last sample of i's constant run
        for (size_t i = n - 1; i-- > 0; )
            runEnd[i] = (c[i + 1] == c[i]) ? runEnd[i + 1] : i;
        for (size_t i = 0; i < n; ++i) {
            double counter = 0.0;
            if (n == 1)          counter = 100.0;
            else if (i + 1 == n) counter = t[n - 1] - t[n - 2];
            else counter = (runEnd[i] > i) ? t[runEnd[i]] - t[i] : t[i + 1] - t[i];
            if (counter == 0.0)  counter = (i > 0) ? t[i] - t[i - 1] : t[0];
            d[i] = std::fabs(counter);
        }
    }
    double interpolD(double x) const
    {
        const int n = static_cast<int>(t.size());
        if (n == 0) return 0.0;
        if (d.size() != t.size()) assignD();          // lazily, also after a setter replaced the data
        if (x <= t.front()) return d.front();
        if (x >= t.back())  return d.back();
        int i = idxAt(x);
        if (i >= n - 1) return d.back();
        const double dt = t[i + 1] - t[i];
        const double interp = d[i] + (d[i + 1] - d[i]) * (x - t[i]) / dt;
        return std::max(interp, dt);
    }

    // ---- interpreter parity: TimeSeries<double>::make_uniform ---------------
    // (aquifolium/src/TimeSeries.hpp:1533 -- the live class behind
    // TimeSeriesSet<outputtimeseriesprecision>; the CTimeSeries in BTC.hpp is
    // the legacy one and walks the grid differently.)
    // System::FinalizeOutputs resamples every recorded series onto a grid of
    // step `increment` anchored at t[0] before writing, so an output row is an
    // interpolation between two accepted steps, never a step itself. The step
    // stays adaptive; only the OUTPUT is uniform. Reproduced point for point:
    // non-finite samples dropped first, the grid placed at t0 + k*increment with
    // the last node snapped onto t_end when within rounding of it (or added as a
    // shorter final interval when the span is not a multiple of increment), the
    // bracket advanced while t[i+1] < t_grid but never past last-1, and every
    // grid point emitted unconditionally.
    TimeSeries makeUniform(double increment) const
    {
        TimeSeries out;
        TimeSeries src;
        for (std::size_t k = 0; k < t.size() && k < c.size(); ++k)
            if (std::isfinite(t[k]) && std::isfinite(c[k])) src.push(t[k], c[k]);
        if (src.size() < 2) return out;
        if (!(increment > 0.0)) return out;

        const std::size_t last = src.size() - 1;
        std::size_t i = 0;
        const double t_end = src.t[last];
        const double t0 = src.t[0];
        const std::size_t n_steps =
            static_cast<std::size_t>(std::floor((t_end - t0) / increment + 1e-9));
        std::size_t n_nodes = n_steps + 1;
        if (t0 + double(n_steps) * increment < t_end - increment * 1e-9) ++n_nodes;
        for (std::size_t k = 0; k < n_nodes; ++k) {
            const double cur = std::min(t0 + double(k) * increment, t_end);
            while (i + 1 < last && src.t[i + 1] < cur) ++i;
            const double dt = src.t[i + 1] - src.t[i];
            const double ratio = (dt == 0.0) ? 0.5 : (cur - src.t[i]) / dt;
            out.push(cur, src.c[i] + ratio * (src.c[i + 1] - src.c[i]));
        }
        return out;
    }

    // Rates recorded at the end of each step (value t[i] holds over (t[i-1], t[i])):
    // each grid point is the time average over (tau - increment, tau]. Mirrors
    // TimeSeries<T>::make_uniform_step in the interpreter.
    // interpreter parity: TimeSeries<T>::make_uniform_midpoint (rate placed at the
    // midpoint of its step, then linear onto the grid; first/last half-step flat)
    TimeSeries makeUniformMid(double increment, double t_start = std::nan("")) const
    {
        // interpreter parity: TimeSeries<T>::make_uniform_midpoint -- monotone cubic
        // (PCHIP) of the exact cumulative volume at step ends, grid value = mean rate
        // over its cell; smooth and volume-conserving.
        TimeSeries src;
        if (std::isfinite(t_start) && !t.empty() && t_start < t[0]) src.push(t_start, c[0]);
        for (std::size_t k = 0; k < t.size() && k < c.size(); ++k)
            if (std::isfinite(t[k]) && std::isfinite(c[k])) src.push(t[k], c[k]);
        TimeSeries out;
        if (src.size() < 1 || !(increment > 0.0)) return out;
        const std::size_t n = src.size();
        const double t0 = src.t[0], t_end = src.t[n - 1];
        out.push(t0, src.c[0]);
        if (n < 2) return out;
        std::vector<double> V(n, 0.0), d(n, 0.0);
        for (std::size_t k = 1; k < n; ++k) V[k] = V[k - 1] + src.c[k] * (src.t[k] - src.t[k - 1]);
        d[0] = src.c[1];
        d[n - 1] = src.c[n - 1];
        for (std::size_t k = 1; k + 1 < n; ++k) {
            const double a = src.c[k], b = src.c[k + 1];
            const double h0 = src.t[k] - src.t[k - 1], h1 = src.t[k + 1] - src.t[k];
            if (a * b <= 0.0) { d[k] = 0.0; continue; }
            const double w1 = 2.0 * h1 + h0, w2 = h1 + 2.0 * h0;
            d[k] = (w1 + w2) / (w1 / a + w2 / b);
        }
        std::size_t j = 1;
        auto vol = [&](double tau) -> double {
            while (j + 1 < n && src.t[j] < tau) ++j;
            while (j > 1 && src.t[j - 1] > tau) --j;
            const double h = src.t[j] - src.t[j - 1];
            if (!(h > 0.0)) return V[j];
            const double s = std::min(std::max((tau - src.t[j - 1]) / h, 0.0), 1.0);
            const double s2 = s * s, s3 = s2 * s;
            return (2.0 * s3 - 3.0 * s2 + 1.0) * V[j - 1] + (s3 - 2.0 * s2 + s) * h * d[j - 1]
                 + (3.0 * s2 - 2.0 * s3) * V[j] + (s3 - s2) * h * d[j];
        };
        const std::size_t n_steps =
            static_cast<std::size_t>(std::floor((t_end - t0) / increment + 1e-9));
        std::size_t n_nodes = n_steps + 1;
        if (t0 + double(n_steps) * increment < t_end - increment * 1e-9) ++n_nodes;
        double v_prev = 0.0;
        for (std::size_t kk = 1; kk < n_nodes; ++kk) {
            const double tau = std::min(t0 + double(kk) * increment, t_end);
            const double a = t0 + double(kk - 1) * increment;
            const double width = (kk > n_steps) ? tau - a : increment;
            const double v = (tau >= t_end) ? V[n - 1] : vol(tau);
            out.push(tau, (v - v_prev) / width);
            v_prev = v;
        }
        return out;
    }
    TimeSeries makeUniformStep(double increment, double t_start = std::nan("")) const
    {
        TimeSeries out;
        TimeSeries src;
        if (std::isfinite(t_start) && !t.empty() && t_start < t[0]) src.push(t_start, c[0]);
        for (std::size_t k = 0; k < t.size() && k < c.size(); ++k)
            if (std::isfinite(t[k]) && std::isfinite(c[k])) src.push(t[k], c[k]);
        if (src.size() < 1 || !(increment > 0.0)) return out;
        const std::size_t n = src.size();
        const double t0 = src.t[0], t_end = src.t[n - 1];
        out.push(t0, src.c[0]);
        std::size_t i = 1;
        const std::size_t n_steps =
            static_cast<std::size_t>(std::floor((t_end - t0) / increment + 1e-9));
        std::size_t n_nodes = n_steps + 1;
        if (t0 + double(n_steps) * increment < t_end - increment * 1e-9) ++n_nodes;
        for (std::size_t kk = 1; kk < n_nodes; ++kk) {
            const double tau = std::min(t0 + double(kk) * increment, t_end);
            const double a = t0 + double(kk - 1) * increment;
            const double width = (kk > n_steps) ? tau - a : increment;
            double integral = 0.0;
            while (i < n && src.t[i] <= a) ++i;
            for (std::size_t k = i; k < n; ++k) {
                const double lo = std::max(a, src.t[k - 1]);
                const double hi = std::min(tau, src.t[k]);
                if (hi > lo) integral += src.c[k] * (hi - lo);
                if (src.t[k] >= tau) break;
            }
            out.push(tau, integral / width);
        }
        return out;
    }

    // Index of the last sample with t[i] <= x (clamped into [0, size-1]).
    // Mirrors CTimeSeries::GetElementNumberAt semantics closely enough for the
    // kernels, which only use it to bound the integration window.
    int idxAt(double x) const
    {
        const int n = static_cast<int>(t.size());
        if (n == 0) return 0;
        if (x <= t.front()) return 0;
        if (x >= t.back())  return n - 1;
        // largest i with t[i] <= x
        int lo = 0, hi = n - 1;
        while (lo < hi) {
            int mid = (lo + hi + 1) / 2;
            if (t[mid] <= x) lo = mid; else hi = mid - 1;
        }
        return lo;
    }

    // Linear interpolation with flat extrapolation outside the range.
    double interpol(double x) const
    {
        const int n = static_cast<int>(t.size());
        if (n == 0) return fallback;
        if (x <= t.front()) return c.front();
        if (x >= t.back())  return c.back();
        int i = idxAt(x);
        if (i >= n - 1) return c.back();
        const double dt = t[i + 1] - t[i];
        if (dt == 0.0) return c[i];
        const double w = (x - t[i]) / dt;
        return c[i] * (1.0 - w) + c[i + 1] * w;
    }

    // Forward exponential kernel: reproduces TimeSeries.hpp Exponential_Kernel.
    // forecast(t) = integral_t^{t+2/lambda} c(tau) * lambda * exp(-lambda (tau - t)) dtau,
    // by the trapezoidal rule (1/2 of the two end values), so the weights integrate to 1 - exp(-2) over the window [t, t + 2/lambda].
    double ekr(double time, double lambda) const
    {
        if (t.empty()) return 0.0;
        const int n = static_cast<int>(t.size());
        int initial_i = idxAt(time);
        int last_i = std::min(idxAt(time + 2.0 / lambda), n - 1);
        double sum = 0.0;
        for (int i = initial_i; i < last_i; ++i) {
            const double t_i   = t[i];
            const double t_ip1 = t[i + 1];
            const double c_i   = c[i];
            const double delta = t_ip1 - t_i;
            sum += 0.5 * c_i * lambda * (std::exp(-lambda * (t_i   - time))
                                       + std::exp(-lambda * (t_ip1 - time))) * delta;
        }
        return sum;
    }

    // Gaussian kernel: reproduces TimeSeries.hpp Gaussian_Kernel.
    double gkr(double time, double mu, double stdev) const
    {
        const int n = static_cast<int>(t.size());
        if (n < 2) return 0.0;
        const double sqrt_2pi = std::sqrt(2.0 * 3.14159265358979323846);
        const double var = stdev * stdev;
        int initial_i = std::max(idxAt(time - 2.0 * stdev + mu), 0);
        int last_i    = std::min(idxAt(time + 2.0 * stdev + mu), n - 2);
        double sum = 0.0;
        for (int i = initial_i; i <= last_i; ++i) {
            const double t1 = t[i],   t2 = t[i + 1];
            const double c1 = c[i],   c2 = c[i + 1];
            const double delta = t2 - t1;
            const double w1 = std::exp(-std::pow(t1 - time - mu, 2) / (2 * var)) / (sqrt_2pi * stdev);
            const double w2 = std::exp(-std::pow(t2 - time - mu, 2) / (2 * var)) / (sqrt_2pi * stdev);
            sum += 0.5 * (c1 * w1 + c2 * w2) * delta;
        }
        return sum;
    }

    // Load a 2- or 3-column CSV: "t,value" or "t_start,t_end,value"
    // (3-column uses the interval midpoint as the sample time, matching the
    // precipitation file convention).
    bool loadCSV(const std::string& path)
    {
        std::ifstream f(path);
        if (!f) return false;
        t.clear(); c.clear();
        std::string line;
        while (std::getline(f, line)) {
            if (line.empty()) continue;
            std::stringstream ss(line);
            std::vector<double> cols;
            std::string cell;
            while (std::getline(ss, cell, ',')) {
                try { cols.push_back(std::stod(cell)); } catch (...) { cols.clear(); break; }
            }
            if (cols.size() == 2)      push(cols[0], cols[1]);
            else if (cols.size() >= 3) push(0.5 * (cols[0] + cols[1]), cols[2]);
        }
        return !t.empty();
    }
};

} // namespace ohq

#endif // OHQ_TIMESERIES_H
