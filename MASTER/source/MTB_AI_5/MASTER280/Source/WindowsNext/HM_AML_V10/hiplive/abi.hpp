#pragma once
// Private MTBStudioX solver plug-in ABI v1, Windows x64 C calling convention.
// The caller owns every buffer. Zero means success. See README.md.
struct MtbHipReport {
  int width;
  int iterations;
  char device[256];
  char error[256];
};
static_assert(sizeof(MtbHipReport) == 520, "Unexpected HIP report layout");
using MtbHipSolve = int (*)(int op, int nx, int ny, int nz, double strength,
                            const double *rhs, double *output, double rel_tol,
                            int max_iters, MtbHipReport *report);
#include "creative_batch.hpp"
using MtbHipInfer=int (*)(const MtbInputs*,MtbOutputs*,MtbHipReport*);
#include "shade_curve.hpp"
using MtbHipShade=int (*)(const MtbShadeInput*,MtbShadeOutput*,MtbHipReport*);
#include "specialist.hpp"
using MtbHipSpecialist=int (*)(const MtbSpecialistInput*,MtbSpecialistOutput*,MtbHipReport*);
#include "procedural.hpp"
using MtbHipProc=int (*)(double*,unsigned,unsigned,MtbHipReport*);
