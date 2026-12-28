#pragma once
// Everything a kernel may need at one quadrature point. Filled by the assembler, so kernels
// never compute geometry or interpolation themselves.
#include "material.h"
#include "types.h"

namespace fem3d {

struct QpData {
  Index m_elem = 0;
  int m_nen = 0;
  ElemVec m_N;        // shape functions at the point (nen)
  ShapeGrad m_B;      // physical gradients, row a = grad N_a  (nen x 3)
  Real m_JxW = 0;     // det J * weight: the volume this point represents
  Vec3 m_x;           // physical position
  Real m_T = 0;       // current temperature
  Real m_Told = 0;    // temperature at the previous time step
  Vec3 m_gradT;
  const ElemVec* m_Te = nullptr;    // nodal temperatures of the element (current)
  const ElemVec* m_TeOld = nullptr;  // nodal temperatures of the element (previous step)
  const Material* m_mat = nullptr;
  Real m_k = 0, m_dkdT = 0;         // conductivity and derivative at T
  Real m_rhoC = 0, m_rhoDcdT = 0;   // rho*c(T) and rho*dc/dT at T (transient only)
  Real m_t = 0, m_dt = 0;           // time and step (dt <= 0: steady)
  bool m_fullTangent = true;        // false: Picard (drop d/dT terms)
};

struct FaceQpData {
  Index m_elem = 0;
  int m_nfn = 0;
  ElemVec m_N;        // face shape functions (nfn)
  Real m_JxW = 0;     // surface Jacobian * weight: the area this point represents
  Vec3 m_x;
  Vec3 m_normal;      // unit outward normal
  Real m_T = 0;
  Real m_t = 0;
  bool m_fullTangent = true;
};

}  // namespace fem3d
