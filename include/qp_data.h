#pragma once
// Everything a kernel may need at one quadrature point. Filled by the assembler, so kernels
// never compute geometry or interpolation themselves.
#include "material.h"
#include "types.h"

namespace fem3d {

struct QpData {
  Index elem = 0;
  int nen = 0;
  ElemVec N;          // shape functions at the point (nen)
  ShapeGrad B;        // physical gradients, row a = grad N_a  (nen x 3)
  Real JxW = 0;       // det J * weight: the volume this point represents
  Vec3 x;             // physical position
  Real T = 0;         // current temperature
  Real Told = 0;      // temperature at the previous time step
  Vec3 gradT;
  const ElemVec* Te = nullptr;      // nodal temperatures of the element (current)
  const ElemVec* TeOld = nullptr;   // nodal temperatures of the element (previous step)
  const Material* mat = nullptr;
  Real k = 0, dkdT = 0;             // conductivity and derivative at T
  Real rhoC = 0, rhoDcdT = 0;       // rho*c(T) and rho*dc/dT at T (transient only)
  Real t = 0, dt = 0;               // time and step (dt <= 0: steady)
  bool fullTangent = true;          // false: Picard (drop d/dT terms)
};

struct FaceQpData {
  Index elem = 0;
  int nfn = 0;
  ElemVec N;          // face shape functions (nfn)
  Real JxW = 0;       // surface Jacobian * weight: the area this point represents
  Vec3 x;
  Vec3 normal;        // unit outward normal
  Real T = 0;
  Real t = 0;
  bool fullTangent = true;
};

}  // namespace fem3d
