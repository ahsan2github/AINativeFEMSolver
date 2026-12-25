#pragma once
// 2D shape functions of element faces in face coordinates (s, t), shared by all 3D elements.
//   quadrilateral: s, t in [-1, 1], corners (-1,-1), (1,-1), (1,1), (-1,1)
//   triangle:      s, t >= 0, s + t <= 1, corners (0,0), (1,0), (0,1); Tri6 adds the midsides 01, 12, 20
#include "types.h"

namespace fem3d {

void quad4Shape(const Vec2& st, ElemVec& N, FaceGrad& dN);
void tri3Shape(const Vec2& st, ElemVec& N, FaceGrad& dN);
void tri6Shape(const Vec2& st, ElemVec& N, FaceGrad& dN);

}  // namespace fem3d
