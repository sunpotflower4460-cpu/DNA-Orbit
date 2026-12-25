#include "HelixPropagation.h"

#include <algorithm>
#include <cmath>

namespace dnaorbit::dsp
{
    namespace
    {
        constexpr double c = HeadModel::speedOfSound;

        double smoothstep (double x) noexcept
        {
            x = std::clamp (x, 0.0, 1.0);
            return x * x * (3.0 - 2.0 * x);
        }

        /** +1 if the sound runs up this strand, -1 if it runs down. */
        double runDirection (const HelixPropagation::Geometry& g, int strand) noexcept
        {
            // 5'->3' points down strand 0 and up strand 1.
            return (strand == 0) == g.readingDirection ? 1.0 : -1.0;
        }

        /** Speed of the sound's height along the strand, as seen by the listener, in metres per second. */
        double climbSpeed (const HelixPropagation::Geometry& g, double direction, double listenerSpeed) noexcept
        {
            const double onStrand = g.speedRatio * c / g.shape.strandLengthPerHeight();
            return std::max (0.05 * onStrand, onStrand - direction * listenerSpeed);
        }

        double pitchMetres (const HelixPropagation::Geometry& g) noexcept { return g.shape.pitch() * g.radius; }

        double trailInTurns (const HelixPropagation::Geometry& g, int maxPairs) noexcept
        {
            return std::min (g.trailTurns, maxPairs / g.shape.pairsPerTurn);
        }

        double speedInMetres (const HelixPropagation::Geometry& g, double turnsPerSecond, double limit) noexcept
        {
            return std::clamp (turnsPerSecond * pitchMetres (g), -limit, limit);
        }

        /** Shortens a range from the end the sound reaches last. */
        void limitRange (std::int64_t& first, std::int64_t& last, int count, double direction) noexcept
        {
            if (last - first < count)
                return;
            if (direction > 0.0)
                last = first + count - 1;
            else
                first = last - count + 1;
        }
    }

    /** Written step by step so that compilers find their vector units. */
    static float interpolate (const float* samples, const float* taps, const float* slopes, float blend) noexcept
    {
        std::array<float, 12> parts;
        for (std::size_t k = 0; k < 12; ++k)
            parts[k] = samples[k] * (taps[k] + blend * slopes[k]);
        std::array<float, 4> sum;
        for (std::size_t lane = 0; lane < 4; ++lane)
            sum[lane] = parts[lane] + parts[lane + 4] + parts[lane + 8];
        return sum[0] + sum[1] + sum[2] + sum[3];
    }

    // --- Geometry -> arrivals -------------------------------------------------------

    std::array<HelixPropagation::Arrival, 2> HelixPropagation::arrivals (const Geometry& g, int strand, std::int64_t pair,
                                                                         double turns, double turnsPerSecond) noexcept
    {
        const double pitch = pitchMetres (g);
        const double listenerSpeed = speedInMetres (g, turnsPerSecond, maxListenerSpeed);
        const auto now = dna::phosphate (g.shape, strand, (double) pair, turns);
        const double x = now.x * g.radius, y = now.y * g.radius, height = now.z * g.radius;

        // What is heard now left the phosphate when it was still further up
        // the listener's way.
        double z = height, distance = 0.0;
        for (int i = 0; i < 4; ++i)
        {
            distance = std::sqrt (g.radius * g.radius + z * z);
            z = height + listenerSpeed * distance / c;
        }
        distance = std::sqrt (g.radius * g.radius + z * z);

        // --- Along the strand
        // The sound gets on over the space of one base pair, gently enough for
        // a phosphate to pass the entry without a kink in its delay.
        const double direction = runDirection (g, strand);
        const double pairHeight = pitch / g.shape.pairsPerTurn;
        const double pairs = (direction * z + g.entryTurns * pitch) / pairHeight;
        const double run = pairHeight * (pairs <= -0.5 ? 0.0 : pairs >= 0.5 ? pairs : 0.5 * (pairs + 0.5) * (pairs + 0.5));
        const double trail = trailInTurns (g, maxTrailPairs) * pitch;
        const double onStrand = run / climbSpeed (g, direction, listenerSpeed);
        const double carried = smoothstep (pairs + 0.5) * smoothstep ((trail - run) / (0.12 * trail));

        std::array<Arrival, 2> result;
        if (carried <= 0.0)
            return result;
        const double strength = carried * std::pow (10.0, -3.0 * run / (g.trailTurns * pitch));

        // --- Through the air, to each ear
        const double front = g.tunnel ? z : y, up = g.tunnel ? -y : z;
        const double azimuth = std::atan2 (-x, front), elevation = std::asin (std::clamp (up / distance, -1.0, 1.0));
        for (int ear = 0; ear < 2; ++ear)
        {
            auto& a = result[(std::size_t) ear];
            const double path = HeadModel::pathToEar (x, distance, ear, g.headRadius);
            a.seconds = onStrand + path / c;
            a.gain = strength * smoothstep ((maxDelaySeconds - 0.02 - a.seconds) / 0.1) * g.radius / path;
            // Fades out what is far below hearing, so it need not be computed.
            a.gain *= smoothstep ((a.gain - 1.5e-4) / 3.0e-4);
            a.azimuth = ear == 0 ? azimuth : -azimuth;
            a.elevation = elevation;
        }
        return result;
    }

    void HelixPropagation::pairRange (const Geometry& g, int strand, double turns, double turnsPerSecond,
                                      std::int64_t& first, std::int64_t& last) noexcept
    {
        const double pitch = pitchMetres (g);
        const double direction = runDirection (g, strand);
        const double half = 0.5 / g.shape.pairsPerTurn;
        const double listenerSpeed = speedInMetres (g, turnsPerSecond, maxListenerSpeed);

        const auto pairAt = [&] (double runInTurns)
        {
            const double z = direction * (runInTurns - g.entryTurns) * pitch;
            const double height = z - listenerSpeed * std::sqrt (g.radius * g.radius + z * z) / c;
            return (height / pitch + turns) * g.shape.pairsPerTurn;
        };
        const double a = pairAt (-half), b = pairAt (trailInTurns (g, maxTrailPairs));
        first = (std::int64_t) std::floor (std::min (a, b)) - 1;
        last = (std::int64_t) std::ceil (std::max (a, b)) + 1;
        limitRange (first, last, maxVoicesPerStrand, direction);
    }

    double HelixPropagation::tailSeconds (const Geometry& g) noexcept
    {
        const double pitch = pitchMetres (g), trail = trailInTurns (g, maxTrailPairs) * pitch;
        const double furthest = std::max (g.entryTurns * pitch, trail - g.entryTurns * pitch);
        return std::min (maxDelaySeconds, trail / climbSpeed (g, 1.0, 0.0) + std::hypot (g.radius, furthest) / c) + 0.02;
    }

    float HelixPropagation::levelMatchingGain (const Geometry& g) const noexcept
    {
        // Copies of a sound add in amplitude while they are alike and in power
        // once they are not, so weigh every pair of arrivals accordingly. The
        // strands carry left and right, taken as mostly alike. One ear is
        // enough: over a whole turn the other one hears the mirror image.
        constexpr int positions = 4;
        constexpr float betweenStrands = 0.7f;
        double power = 0.0;

        for (int position = 0; position < positions; ++position)
        {
            const double turns = (position + 0.5) / positions;
            std::array<float, (std::size_t) (2 * maxVoicesPerStrand)> times, gains;
            std::array<int, 3> begin {};
            int count = 0;
            for (int strand = 0; strand < 2; ++strand)
            {
                std::int64_t first, last;
                pairRange (g, strand, turns, 0.0, first, last);
                for (auto pair = first; pair <= last; ++pair)
                {
                    const auto a = arrivals (g, strand, pair, turns, 0.0)[0];
                    if (a.gain <= 1.0e-4)
                        continue;
                    times[(std::size_t) count] = (float) a.seconds;
                    gains[(std::size_t) count++] = (float) a.gain;
                }
                begin[(std::size_t) strand + 1] = count;
            }

            for (int i = 0; i < count; ++i)
            {
                const auto a = (std::size_t) i;
                power += (double) (gains[a] * gains[a]);
                for (int j = i + 1; j < count; ++j)
                {
                    const auto b = (std::size_t) j;
                    const auto index = (std::size_t) std::lround (std::abs (times[a] - times[b]) * (float) (1.0 / alikenessStep));
                    if (index < alikeness.size())
                        power += (double) (2.0f * gains[a] * gains[b] * alikeness[index]
                                           * (i < begin[1] && j >= begin[1] ? betweenStrands : 1.0f));
                }
            }
        }

        return (float) std::clamp (std::sqrt (positions / std::max (power, 1.0e-6)), 0.01, 100.0);
    }

    // --- Set-up ------------------------------------------------------------------------

    void HelixPropagation::prepare (double newSampleRate, int intervalSamples)
    {
        sampleRate = newSampleRate;
        interval = std::clamp (intervalSamples, 1, maxInterval);
        head.prepare (sampleRate);

        fadeTotal = std::max (1, (int) std::round (crossfadeSeconds * sampleRate / interval));

        historySize = 1;
        while ((double) historySize < maxDelaySeconds * sampleRate + 2 * maxInterval + 64)
            historySize *= 2;
        for (auto& h : history)
            h.assign (2 * historySize, 0.0f);

        // Interpolation: a Kaiser-windowed sinc. For each of the tabulated
        // phases its taps, then their change towards the next phase.
        constexpr auto rows = (std::size_t) interpolationPhases + 1, tapsPerRow = (std::size_t) interpolationTaps;
        interpolation.assign (rows * 2 * tapsPerRow, 0.0f);
        const auto bessel = [] (double v)
        {
            double sum = 1.0, term = 1.0;
            for (int k = 1; k < 30; ++k)
                sum += term *= (v / (2.0 * k)) * (v / (2.0 * k));
            return sum;
        };
        for (int p = 0; p <= interpolationPhases; ++p)
        {
            double sum = 0.0;
            std::array<double, (std::size_t) interpolationTaps> taps {};
            for (int k = 0; k < interpolationTaps; ++k)
            {
                // Distance of this tap from the wanted point, in samples.
                constexpr int middle = interpolationTaps / 2 - 1;
                const double t = k - middle - (1.0 - (double) p / interpolationPhases);
                const double w = 2.0 * t / interpolationTaps;
                const double sinc = std::abs (t) < 1.0e-12 ? 1.0 : std::sin (dna::pi * t) / (dna::pi * t);
                taps[(std::size_t) k] = sinc * (std::abs (w) >= 1.0 ? 0.0 : bessel (5.5 * std::sqrt (1.0 - w * w)) / bessel (5.5));
                sum += taps[(std::size_t) k];
            }
            for (int k = 0; k < interpolationTaps; ++k)
                interpolation[(std::size_t) p * 2 * tapsPerRow + (std::size_t) k] = (float) (taps[(std::size_t) k] / sum);
        }
        for (int p = 0; p < interpolationPhases; ++p)
            for (int k = 0; k < interpolationTaps; ++k)
            {
                const auto tap = (std::size_t) p * 2 * tapsPerRow + (std::size_t) k;
                interpolation[tap + tapsPerRow] = interpolation[tap + 2 * tapsPerRow] - interpolation[tap];
            }

        // Pink-weighted average over 60 Hz .. 8 kHz.
        alikeness.assign (2500, 0.0f);
        constexpr int bands = 240;
        for (std::size_t i = 0; i < alikeness.size(); ++i)
        {
            double sum = 0.0;
            for (int b = 0; b < bands; ++b)
                sum += std::cos (dna::twoPi * 60.0 * std::pow (8000.0 / 60.0, (b + 0.5) / bands) * (double) i * alikenessStep);
            alikeness[i] = (float) (sum / bands);
        }

        busHistory = head.numTaps() + 4; // applyHead() reads in steps of four
        busStride = busHistory + maxInterval;
        buses.assign (2 * (std::size_t) numBuses * (std::size_t) busStride, 0.0f);
        scratch.assign ((std::size_t) maxInterval, 0.0f);
        rampedScratch = scratch;
        reset();
    }

    void HelixPropagation::reset() noexcept
    {
        for (auto& h : history)
            std::fill (h.begin(), h.end(), 0.0f);
        std::fill (buses.begin(), buses.end(), 0.0f);
        writeIndex = 0;
        positionInInterval = 0;
        fadeRemaining = 0;
        jumpPending = false;
        for (auto& set : sets)
            set.primed = false;
        jumpTo (0.0, true);
        applyGeometry (sets[(std::size_t) active], wanted);
    }

    void HelixPropagation::applyGeometry (VoiceSet& set, const Geometry& g) noexcept
    {
        set.geometry = g;
        set.primed = false;
        set.matching = levelMatchingGain (g);

        // The first sound to arrive sets the zero of time, so nothing is late
        // for having been magnified. With the entry elsewhere, look for it.
        const double pitch = pitchMetres (g), climb = climbSpeed (g, 1.0, 0.0);
        double earliest = 1.0e9;
        for (int i = 0; i <= 64; ++i)
        {
            const double run = g.entryTurns * pitch * i / 64.0;
            earliest = std::min (earliest, run / climb + std::hypot (g.radius, run - g.entryTurns * pitch) / c);
        }
        set.firstArrival = std::max (0.0, 0.95 * (earliest - g.radius / c)
                                          + (std::max (g.radius, 1.2 * g.headRadius) - g.headRadius) / c);
    }

    void HelixPropagation::setGeometry (const Geometry& newGeometry, bool snap) noexcept
    {
        wanted = newGeometry;
        if (snap)
        {
            fadeRemaining = 0;
            applyGeometry (sets[(std::size_t) active], wanted);
        }
    }

    void HelixPropagation::jumpTo (double turns, bool snap) noexcept
    {
        if (snap)
        {
            fadeRemaining = 0;
            jumpPending = false;
            sets[(std::size_t) active].turns = turns;
            sets[(std::size_t) active].primed = false;
        }
        else
        {
            jumpTarget = turns;
            jumpPending = true;
        }
    }

    // --- Per interval ----------------------------------------------------------------------

    void HelixPropagation::computeRays (const VoiceSet& set, int strand, std::int64_t pair, double turns,
                                        double turnsPerSecond, std::array<Ray, 2>& rays) const noexcept
    {
        const auto both = arrivals (set.geometry, strand, pair, turns, turnsPerSecond);
        for (std::size_t ear = 0; ear < 2; ++ear)
        {
            auto& ray = rays[ear];
            const auto& a = both[ear];
            ray.gain = (float) a.gain;
            ray.delay = std::clamp ((a.seconds - set.firstArrival) * sampleRate, 0.0, maxDelaySeconds * sampleRate);

            const auto amount = (float) set.geometry.head;
            head.weights (a.azimuth, a.elevation, ray.weights.data());
            for (int k = 0; k < HeadModel::numBasis; ++k)
                ray.weights[(std::size_t) k] *= amount;
            ray.weights[(std::size_t) HeadModel::numBasis] = 1.0f - amount;
        }
    }

    void HelixPropagation::updateVoices (VoiceSet& set, double turnsStep, double turnsPerSecond) noexcept
    {
        const double before = set.turns;
        set.turns += turnsStep;

        for (int strand = 0; strand < 2; ++strand)
        {
            const auto s = (std::size_t) strand;
            std::int64_t firstBefore, lastBefore, firstAfter, lastAfter;
            pairRange (set.geometry, strand, before, turnsPerSecond, firstBefore, lastBefore);
            pairRange (set.geometry, strand, set.turns, turnsPerSecond, firstAfter, lastAfter);
            set.first[s] = std::min (firstBefore, firstAfter);
            set.last[s] = std::max (lastBefore, lastAfter);
            limitRange (set.first[s], set.last[s], maxVoicesPerStrand, runDirection (set.geometry, strand));

            for (auto pair = set.first[s]; pair <= set.last[s]; ++pair)
            {
                auto& voice = set.voices[s][slotOf (pair)];
                if (set.primed && voice.pair == pair)
                    voice.now = voice.target;
                else
                    computeRays (set, strand, pair, before, turnsPerSecond, voice.now);
                voice.pair = pair;
                computeRays (set, strand, pair, set.turns, turnsPerSecond, voice.target);
            }

            // Whatever has moved on must not be mistaken for current later.
            for (auto& voice : set.voices[s])
                if (voice.pair < set.first[s] || voice.pair > set.last[s])
                    voice.pair = INT64_MIN;
        }
        set.primed = true;
    }

    void HelixPropagation::beginInterval (double turnsStep, double turnsPerSecond, float levelMatch) noexcept
    {
        positionInInterval = 0;
        levelMatchFrom = levelMatchTo;
        levelMatchTo = levelMatch;

        if (fadeRemaining > 0)
            --fadeRemaining;

        if (fadeRemaining == 0 && (jumpPending || ! (wanted == sets[(std::size_t) active].geometry)))
        {
            const auto& old = sets[(std::size_t) active];
            auto& fresh = sets[(std::size_t) (1 - active)];
            if (wanted == old.geometry)
            {
                fresh.geometry = old.geometry;
                fresh.firstArrival = old.firstArrival;
                fresh.matching = old.matching;
                fresh.primed = false;
            }
            else
                applyGeometry (fresh, wanted);
            fresh.turns = jumpPending ? jumpTarget : old.turns;
            active = 1 - active;
            jumpPending = false;
            fadeRemaining = fadeTotal;
        }

        if (jumpPending)
            jumpTarget += turnsStep;

        updateVoices (sets[(std::size_t) active], turnsStep, turnsPerSecond);
        if (fadeRemaining > 0)
            updateVoices (sets[(std::size_t) (1 - active)], turnsStep, turnsPerSecond);
    }

    // --- Audio --------------------------------------------------------------------------------

    void HelixPropagation::renderRay (const Ray& from, const Ray& to, float gainFrom, float gainTo,
                                      int strand, int ear, int numSamples) noexcept
    {
        gainFrom *= from.gain;
        gainTo *= to.gain;
        const float loudest = std::max (gainFrom, gainTo);
        if (loudest <= 0.0f)
            return;

        const float perSample = 1.0f / (float) interval;
        float position = (float) (positionInInterval + 1) * perSample;

        // --- Read the strand's signal at a gliding delay
        const float* past = history[(std::size_t) strand].data();
        const std::size_t mask = historySize - 1;
        const double delayStep = (to.delay - from.delay) * (double) perSample;
        const float gainStep = (gainTo - gainFrom) * perSample;
        double delay = from.delay + (positionInInterval + 1) * delayStep;
        float gain = gainFrom + (float) (positionInInterval + 1) * gainStep;
        float* voice = scratch.data();
        float* ramped = rampedScratch.data(); // the same, times the position in the interval

        for (int n = 0; n < numSamples; ++n)
        {
            const auto whole = (int) delay;
            const float phase = (float) (delay - whole) * (float) interpolationPhases;
            const auto step = (int) phase;
            const float blend = phase - (float) step;
            const float* taps = interpolation.data() + (std::ptrdiff_t) step * 2 * interpolationTaps;
            const float* samples = past + ((writeIndex + (std::size_t) n - (std::size_t) (whole + interpolationTaps)) & mask);

            voice[n] = gain * interpolate (samples, taps, taps + interpolationTaps, blend);
            ramped[n] = voice[n] * position;
            position += perSample;
            delay += delayStep;
            gain += gainStep;
        }

        // --- Hand it to the head's basis filters
        for (int k = 0; k < numBuses; ++k)
        {
            const float a = from.weights[(std::size_t) k], b = to.weights[(std::size_t) k];
            if (loudest * std::max (std::abs (a), std::abs (b)) < 2.0e-5f) // -94 dB
                continue;
            float* destination = bus (ear, k) + busHistory;
            const float difference = b - a;
            for (int n = 0; n < numSamples; ++n)
                destination[n] += voice[n] * a + ramped[n] * difference;
        }
    }

    void HelixPropagation::applyHead (int ear, float* output, int numSamples) noexcept
    {
        const int taps = head.numTaps();
        for (int k = 0; k < HeadModel::numBasis; ++k)
        {
            const float* filter = head.basisFilter (k);
            const float* input = bus (ear, k) + busHistory;
            for (int t = 0; t < taps; t += 4)
            {
                const float h0 = filter[t], h1 = t + 1 < taps ? filter[t + 1] : 0.0f,
                            h2 = t + 2 < taps ? filter[t + 2] : 0.0f, h3 = t + 3 < taps ? filter[t + 3] : 0.0f;
                const float* x = input - t - 3;
                for (int n = 0; n < numSamples; ++n)
                    output[n] += h0 * x[n + 3] + h1 * x[n + 2] + h2 * x[n + 1] + h3 * x[n];
            }
        }

        const float* flat = bus (ear, HeadModel::numBasis) + busHistory - head.filterDelay();
        for (int n = 0; n < numSamples; ++n)
            output[n] += flat[n];
    }

    void HelixPropagation::render (const float* in0, const float* in1, float* left, float* right, int numSamples) noexcept
    {
        const std::array<const float*, 2> inputs { in0, in1 };
        for (std::size_t s = 0; s < 2; ++s)
            for (int n = 0; n < numSamples; ++n)
            {
                const auto index = (writeIndex + (std::size_t) n) & (historySize - 1);
                history[s][index] = history[s][index + historySize] = inputs[s][n];
            }
        writeIndex = (writeIndex + (std::size_t) numSamples) & (historySize - 1);
        // From here on, writeIndex + n is numSamples ahead of the sample being
        // rendered; undo that inside renderRay by starting from the old index.
        const auto after = writeIndex;
        writeIndex = (writeIndex + historySize - (std::size_t) numSamples + 1) & (historySize - 1);

        // --- One or, during a crossfade, two complete sets of phosphates
        for (int which = 0; which < 2; ++which)
        {
            const bool isNew = which == active;
            if (! isNew && fadeRemaining == 0)
                continue;
            const auto& set = sets[(std::size_t) which];

            float fadeFrom = 1.0f, fadeTo = 1.0f;
            if (fadeRemaining > 0)
            {
                fadeFrom = (float) (fadeTotal - fadeRemaining) / (float) fadeTotal;
                fadeTo = (float) (fadeTotal - fadeRemaining + 1) / (float) fadeTotal;
                if (! isNew)
                {
                    fadeFrom = 1.0f - fadeFrom;
                    fadeTo = 1.0f - fadeTo;
                }
            }
            const float gainFrom = fadeFrom * (1.0f + (set.matching - 1.0f) * levelMatchFrom);
            const float gainTo   = fadeTo   * (1.0f + (set.matching - 1.0f) * levelMatchTo);

            for (int strand = 0; strand < 2; ++strand)
                for (auto pair = set.first[(std::size_t) strand]; pair <= set.last[(std::size_t) strand]; ++pair)
                {
                    const auto& voice = set.voices[(std::size_t) strand]
                                                  [slotOf (pair)];
                    for (std::size_t ear = 0; ear < 2; ++ear)
                        renderRay (voice.now[ear], voice.target[ear], gainFrom, gainTo, strand, (int) ear, numSamples);
                }
        }

        std::fill (left, left + numSamples, 0.0f);
        std::fill (right, right + numSamples, 0.0f);
        applyHead (0, left, numSamples);
        applyHead (1, right, numSamples);

        for (int ear = 0; ear < 2; ++ear)
            for (int k = 0; k < numBuses; ++k)
            {
                float* b = bus (ear, k);
                std::copy (b + numSamples, b + numSamples + busHistory, b);
                std::fill (b + busHistory, b + busHistory + numSamples, 0.0f);
            }

        writeIndex = after;
        positionInInterval += numSamples;
    }
}
