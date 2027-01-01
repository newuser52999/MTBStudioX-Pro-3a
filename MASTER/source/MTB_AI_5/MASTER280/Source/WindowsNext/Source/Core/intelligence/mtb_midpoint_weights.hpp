// Copyright © 2026 MTBSTUDIOX — MTBSTUDIOX PRO. All rights reserved.
// MTB-owned quantized midpoint residual coefficients. No RIFE tensors.
#pragma once
#include <array>
#include <cstdint>
namespace mtb::ai::generators {
inline constexpr double midpoint_scale=1.0/16384.0;
inline constexpr std::array<std::int16_t,50> midpoint_coefficients{{1401,-697,-1115,295,483,215,-1232,-1610,-770,1075,-1868,-920,-559,-431,-1939,185,483,-53,137,-2171,110,75,-2410,142,2444,3209,99,-4935,1650,3,-1960,337,-158,866,363,-3522,-178,559,-1330,-3514,832,-331,-1470,-904,646,1188,805,-3909,52,1766}};
}
