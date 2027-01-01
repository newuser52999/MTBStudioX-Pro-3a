// © 2026 MTBSTUDIOX — MTBSTUDIOX PRO. All rights reserved.
// Host parity check only. No accelerator is required or reported.
#include "../../WindowsNext/HM_AML_V10/hiplive/creative_batch.hpp"
#include "../../WindowsNext/Source/Core/intelligence/mtb_creative_weights.hpp"
#include <iostream>
using namespace mtb::ai::creative;
int main() {
  static_assert(heads == 12 && terms == 120);
  MtbInputs in{};
  for (unsigned h = 0; h < heads; ++h) {
    const auto &model = creative_weights[h];
    std::copy(model.q.begin(), model.q.end(), in.q[h]);
    in.scale[h] = float(model.scale);
  }
  for (unsigned k = 0; k < 3; ++k)
    for (unsigned i = 0; i < 256; ++i)
      in.xyz[k][i] = float((i * (2 * k + 1)) % 256) / 255.f;
  MtbOutputs first{};
  for (unsigned width : {32u, 64u}) {
    double peak = 0;
    unsigned checked = 0;
    for (unsigned start = 0; start < 256; start += width)
      for (unsigned lane = 0; lane < width; ++lane)
        for (unsigned h = 0; h < heads; ++h) {
          auto i = start + lane;
          Input x{in.xyz[0][i], in.xyz[1][i], in.xyz[2][i]};
          auto got = mtb_predict_lane(in, h, i);
          auto expected = predict(creative_weights[h], x);
          auto error = std::abs(expected - got);
          if (!std::isfinite(error) || error > 1.e-5 ||
              (width == 64 && got != first.value[h][i]))
            return 1;
          peak = std::max(peak, error);
          first.value[h][i] = got;
          ++checked;
        }
    std::cout << "CPU lanes=" << width << " checked=" << checked
              << " max_abs=" << peak << "\n";
  }
}
