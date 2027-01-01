#pragma once
// One existing specialist bank snapshot, packed only for the requested rows.
struct MtbSpecialistInput {
 double features[120], scale[6];
 int weights[6][120];
 unsigned rows,terms;
};
struct MtbSpecialistOutput { double values[6]; };
struct MtbSpecialistBatch {
 MtbSpecialistInput in;
 MtbSpecialistOutput out;
 unsigned width;
};
static_assert(sizeof(MtbSpecialistInput)==3896 && sizeof(MtbSpecialistBatch)==3952);
