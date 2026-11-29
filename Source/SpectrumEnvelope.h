#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

namespace tcspectrum
{
    constexpr float minFrequency = 20.0f, maxFrequency = 20000.0f;
    constexpr int displayPoints = 256;
    constexpr float floorDb = -120.0f;
    using Display = std::array<float, displayPoints>;

    inline float frequencyAt (int point)
    {
        return minFrequency * std::pow (maxFrequency / minFrequency, (float) point / (displayPoints - 1));
    }

    // Filter FFT power on the logarithmic display grid. A minimum bandwidth in bins keeps
    // the bass from hopping between bins, while the proportional bandwidth follows the octave scale.
    class Envelope
    {
    public:
        void prepare (float binHz, int bins)
        {
            if (spacing == binHz && inputBins == bins)
                return;

            spacing = binHz;
            inputBins = bins;
            count = 0;
            power.resize ((size_t) bins);
            weights.clear();
            for (int i = 0; i < displayPoints; ++i)
            {
                const float frequency = frequencyAt (i);
                const float centre = frequency / binHz;
                if (centre >= bins - 1)
                    break;

                const float width = std::max (1.35f, centre * 0.095f);
                auto& node = kernels[(size_t) count++];
                node.first = std::max (0, (int) std::ceil (centre - width * 3.0f));
                const int last = std::min (bins - 1, (int) std::floor (centre + width * 3.0f));
                node.length = last - node.first + 1;
                node.offset = weights.size();
                node.tilt = 4.5f * std::log2 (frequency / 1000.0f);
                float total = 0.0f;
                for (int bin = node.first; bin <= last; ++bin)
                {
                    const float distance = ((float) bin - centre) / width;
                    const float weight = std::exp (-0.5f * distance * distance);
                    weights.push_back (weight);
                    total += weight;
                }
                node.normalise = 1.0f / total;
            }
        }

        int pointCount() const { return count; }

        void measure (const float* db, Display& output)
        {
            for (int i = 0; i < inputBins; ++i)
                power[(size_t) i] = std::pow (10.0f, std::max (floorDb, db[i]) * 0.1f);

            for (int i = 0; i < count; ++i)
            {
                const auto& node = kernels[(size_t) i];
                float sum = 0.0f, peak = 0.0f;
                for (int j = 0; j < node.length; ++j)
                {
                    const float weighted = power[(size_t) (node.first + j)] * weights[node.offset + (size_t) j];
                    sum += weighted;
                    peak = std::max (peak, weighted);
                }
                // A small peak component keeps narrow musical tones readable within the smoother envelope.
                const float value = 0.88f * sum * node.normalise + 0.12f * peak;
                output[(size_t) i] = std::max (floorDb, 10.0f * std::log10 (value) + node.tilt);
            }
            std::fill (output.begin() + count, output.end(), floorDb);
        }

    private:
        struct Kernel { int first, length; size_t offset; float tilt, normalise; };
        std::array<Kernel, displayPoints> kernels {};
        std::vector<float> weights, power;
        float spacing = 0.0f;
        int inputBins = 0, count = 0;
    };
}
