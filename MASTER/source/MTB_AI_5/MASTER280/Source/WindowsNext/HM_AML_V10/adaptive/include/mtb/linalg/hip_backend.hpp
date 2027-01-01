#pragma once
#include <cstdint>
#include <span>

namespace mtb::linalg::hip {

bool is_available() noexcept;
int device_wavefront_size() noexcept; // Returns 32 on gfx1150 (RDNA 3.5) or 64 if forced

void spmv_csr_uma(int32_t rows,
                  const int32_t* row_ptr,
                  const int32_t* col_idx,
                  const double* values,
                  const double* x,
                  double* y);

void laplacian3d_uma(int32_t nx, int32_t ny, int32_t nz,
                     double cx, double cy, double cz,
                     const double* x,
                     double* y);

} // namespace mtb::linalg::hip
