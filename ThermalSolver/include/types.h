#pragma once
// Basic scalar, vector and matrix types shared by all fem3d modules.
#include <Eigen/Dense>   // Core + LU (determinant, inverse) + Geometry (cross)
#include <Eigen/SparseCore>

namespace fem3d {

using Real  = double;
using Index = int;

using Vec2  = Eigen::Matrix<Real, 2, 1>;
using Vec3  = Eigen::Matrix<Real, 3, 1>;
using Mat3  = Eigen::Matrix<Real, 3, 3>;
using VecX  = Eigen::Matrix<Real, Eigen::Dynamic, 1>;
using MatX  = Eigen::Matrix<Real, Eigen::Dynamic, Eigen::Dynamic>;
using SpMat = Eigen::SparseMatrix<Real, Eigen::ColMajor, Index>;

// Largest element supported without heap allocation in element-level work arrays.
// Tet10 needs 10; raise this when adding Hex20/Hex27 (Mesh::addElement checks it).
constexpr int kMaxNen = 10;

using ElemVec   = Eigen::Matrix<Real, Eigen::Dynamic, 1, Eigen::ColMajor, kMaxNen, 1>;
using ElemMat   = Eigen::Matrix<Real, Eigen::Dynamic, Eigen::Dynamic, Eigen::ColMajor, kMaxNen, kMaxNen>;
using ShapeGrad = Eigen::Matrix<Real, Eigen::Dynamic, 3, Eigen::ColMajor, kMaxNen, 3>;  // nen x 3
using FaceGrad  = Eigen::Matrix<Real, Eigen::Dynamic, 2, Eigen::ColMajor, kMaxNen, 2>;  // nfn x 2
using ElemCoords = ShapeGrad;                                                          // nen x 3 node coordinates

constexpr Real kPi = 3.14159265358979323846;

}  // namespace fem3d
