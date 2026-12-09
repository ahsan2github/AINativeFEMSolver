// Reference element, quadrature, geometry and voxel face labelling.
#include <gtest/gtest.h>

#include <cmath>

#include "assembler.h"
#include "hex8.h"
#include "test_helpers.h"

using namespace fem3d;

TEST(Quadrature, GaussLineIsExactToDegree2nMinus1) {
  for (int n = 1; n <= 5; ++n) {
    const QuadRule r = gaussLine(n);
    for (int p = 0; p <= 2 * n - 1; ++p) {
      Real s = 0;
      for (int g = 0; g < r.size(); ++g) s += r.weights[g] * std::pow(r.points[g].x(), p);
      EXPECT_NEAR(s, p % 2 ? 0.0 : 2.0 / (p + 1), 1e-14) << "n=" << n << " p=" << p;
    }
  }
}

TEST(Quadrature, HexWeightsSumToReferenceVolume) {
  for (int n = 1; n <= 3; ++n) {
    const QuadRule r = gaussHex(n);
    Real s = 0;
    for (Real w : r.weights) s += w;
    EXPECT_NEAR(s, 8.0, 1e-13);
  }
}

TEST(Hex8, PartitionOfUnityAndKroneckerProperty) {
  const Element& el = hex8();
  ElemVec N;
  ShapeGrad dN;
  for (const Vec3& xi : {Vec3(0.1, -0.7, 0.3), Vec3(0.9, 0.2, -0.4), Vec3(0, 0, 0)}) {
    el.shape(xi, N, dN);
    EXPECT_NEAR(N.sum(), 1.0, 1e-15);
    EXPECT_LT(dN.colwise().sum().norm(), 1e-15);   // sum of gradients is zero
  }
  for (int b = 0; b < 8; ++b) {
    el.shape(Vec3(Hex8::kCorner[b][0], Hex8::kCorner[b][1], Hex8::kCorner[b][2]), N, dN);
    for (int a = 0; a < 8; ++a) EXPECT_NEAR(N[a], a == b ? 1.0 : 0.0, 1e-15);
  }
}

TEST(Hex8, JxWSumsToVolumeOfParallelepiped) {
  const Element& el = hex8();
  const Vec3 e1(2, 0, 0), e2(0.5, 1.5, 0), e3(0.2, 0.3, 0.7);   // sheared cell: constant J
  ElemCoords Xe(8, 3);
  for (int a = 0; a < 8; ++a) {
    const Vec3 s((Hex8::kCorner[a][0] + 1) / 2, (Hex8::kCorner[a][1] + 1) / 2, (Hex8::kCorner[a][2] + 1) / 2);
    Xe.row(a) = (s[0] * e1 + s[1] * e2 + s[2] * e3).transpose();
  }
  ElemVec N;
  ShapeGrad dN;
  Real V = 0;
  const QuadRule& r = el.volumeRule();
  for (int g = 0; g < r.size(); ++g) {
    el.shape(r.points[g], N, dN);
    V += (dN.transpose() * Xe).determinant() * r.weights[g];
  }
  EXPECT_NEAR(V, e1.dot(e2.cross(e3)), 1e-14);
}

TEST(Voxel, FaceAreasNormalsAndNames) {
  VoxelGrid g(1, 1, 1, Vec3(1, 2, 3));
  const Mesh m = g.buildMesh();
  const Real area[6] = {6, 6, 3, 3, 2, 2};
  const Vec3 normal[6] = {-Vec3::UnitX(), Vec3::UnitX(), -Vec3::UnitY(), Vec3::UnitY(), -Vec3::UnitZ(), Vec3::UnitZ()};
  const char* name[6] = {"xmin", "xmax", "ymin", "ymax", "zmin", "zmax"};
  for (int f = 0; f < 6; ++f) {
    const auto info = m.faceSetInfo(name[f]);
    EXPECT_NEAR(info.area, area[f], 1e-14) << name[f];
    EXPECT_LT((info.meanNormal - normal[f]).norm(), 1e-14) << name[f];
  }
  EXPECT_EQ(m.faceSetInfo("top").name, "zmax");      // alias
  EXPECT_NEAR(m.faceSetInfo("exterior").area, 22.0, 1e-13);
}

TEST(Voxel, NamedCutBecomesFaceSet) {
  VoxelGrid g(10, 10, 4, Vec3(1, 1, 1));
  g.subtractCylinder("bolt_hole", Vec3(5, 5, 0), 2, 2.0);
  const Mesh m = g.buildMesh();
  ASSERT_TRUE(m.hasFaceSet("bolt_hole"));
  const auto hole = m.faceSetInfo("bolt_hole");
  EXPECT_GT(hole.area, 0);
  EXPECT_LT(hole.meanNormal.norm(), 1e-12);              // faces point inward to the axis from all sides
  EXPECT_NEAR(hole.centroid.x(), 5.0, 1e-12);
  EXPECT_NEAR(m.faceSetInfo("top").area, g.numActive() / 4.0, 1e-12);   // one top face per active column
  try {
    m.faceSet("upper_face");
    FAIL() << "expected an exception";
  } catch (const std::invalid_argument& e) {
    EXPECT_NE(std::string(e.what()).find("Available:"), std::string::npos);
    EXPECT_NE(std::string(e.what()).find("bolt_hole"), std::string::npos);
  }
}

TEST(Assembly, LinearConductivityMatrixIsSymmetricWithZeroRowSums) {
  VoxelGrid g(3, 2, 2, Vec3(0.1, 0.2, 0.15));
  Problem p;
  p.mesh = g.buildMesh();
  p.materials = {makeMaterial("m", test::constant(3.0))};
  p.addHeatKernels();
  Assembler A(p);
  VecX R;
  SpMat K;
  const VecX T = VecX::LinSpaced(p.mesh.numNodes(), 1, 5);
  A.assemble(T, T, 0, 0, true, R, K);
  const MatX Kd(K);
  EXPECT_LT((Kd - Kd.transpose()).norm(), 1e-12 * Kd.norm());
  EXPECT_LT((Kd * VecX::Ones(T.size())).norm(), 1e-12 * Kd.norm());   // constant field carries no flux
  EXPECT_LT((R - K * T).norm(), 1e-12 * R.norm());                    // R = K T for a linear problem
}
