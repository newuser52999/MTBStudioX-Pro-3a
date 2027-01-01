// © 2026 MTBSTUDIOX
#pragma once
enum MtbOp : unsigned { Face, FloorCorner, ResolveRGB, StereoPCM, ScharrXY, SpatialPCM, PoseDQ, OpCount };
constexpr unsigned mtbBatchLimit=262144;
constexpr unsigned mtbStride(unsigned op){
 return op==Face?6:op==FloorCorner?5:op==ResolveRGB?6:op==StereoPCM?3:op==ScharrXY?8:op==SpatialPCM?6:op==PoseDQ?14:0;
}
