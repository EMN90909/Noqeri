// SPDX-License-Identifier: MIT OR Apache-2.0
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "noqeri/ai_framework.hpp"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <vector>

using namespace noqeri_ai;
using namespace noqeri_ai::framework;

static bool near(double a, double b) {
    return std::abs(a-b) <= 1e-9*(1+std::max(std::abs(a),std::abs(b)));
}
template<class F> static bool rejects(F&& f) {
    try { f(); return false; } catch (const std::exception&) { return true; }
}
static void equal(const Matrix& a, const Matrix& b) {
    assert(a.rows==b.rows && a.cols==b.cols && a.values.size()==b.values.size());
    for (std::size_t i=0;i<a.values.size();++i) assert(near(a.values[i],b.values[i]));
}

int main() {
    // Irregular dimensions force the edge paths around the 4x4/4x8
    // microkernels and the 64x64 cache tiles.
    Matrix a(7,9), b(9,11);
    for (std::size_t i=0;i<a.values.size();++i) a.values[i]=double(int(i%13)-6)/17.0;
    for (std::size_t i=0;i<b.values.size();++i) b.values[i]=double(int(i%11)-5)/19.0;
    const Matrix scalar=gemm(a,b,Backend::Scalar);
    const Matrix tiled=gemm(a,b,Backend::Tiled);
    equal(scalar,tiled);
    if (simd_available()) equal(scalar,gemm(a,b,Backend::Simd));
    else assert(rejects([&]{gemm(a,b,Backend::Simd);}));

    // The reduced-precision path must use the same dense kernel contract.
    Tape fp32;
    fp32.set_precision(Precision::FP32);
    const auto left=fp32.leaf(a), right=fp32.leaf(b);
    const Matrix reduced=fp32.value(fp32.matmul(left,right));
    for (std::size_t i=0;i<scalar.values.size();++i)
        assert(std::abs(reduced.values[i]-scalar.values[i])<2e-5);

    // Sparse CSR construction coalesces duplicate coordinates and drops zeros.
    const std::vector<SparseEntry> entries={
        {0,0,2.0},{0,2,4.0},{0,0,1.0},{1,1,5.0},
        {2,0,-1.0},{2,0,1.0},{3,2,2.0}
    };
    const SparseMatrix sparse=sparse_from_triplets(4,3,entries);
    assert(sparse.rows==4 && sparse.cols==3 && sparse.nonzeros()==4);
    Matrix rhs(3,5);
    for (std::size_t i=0;i<rhs.values.size();++i) rhs.values[i]=double(int(i%7)-3)/11.0;
    Matrix dense(4,3);
    dense.values={3,0,4, 0,5,0, 0,0,0, 0,0,2};
    equal(gemm(dense,rhs,Backend::Tiled),sparse_gemm(sparse,rhs,Backend::Tiled));

    // A dense CSR input must route through the dense tiled/SIMD fallback and
    // retain the same result as ordinary GEMM.
    std::vector<SparseEntry> dense_entries;
    for (std::size_t row=0;row<4;++row)
        for (std::size_t col=0;col<3;++col)
            dense_entries.push_back({row,col,dense.values[row*3+col]});
    const SparseMatrix dense_csr=sparse_from_triplets(4,3,dense_entries);
    assert(dense_csr.density()>0.25);
    equal(gemm(dense,rhs,Backend::Tiled),sparse_gemm(dense_csr,rhs,Backend::Tiled));

    SparseMatrix bad=sparse;
    bad.row_offsets={0,2,1,3,4};
    assert(rejects([&]{sparse_gemm(bad,rhs); }));
    assert(rejects([&]{sparse_from_triplets(2,2,{{2,0,1.0}}); }));
    assert(rejects([&]{sparse_from_triplets(
        2,2,{{0,0,std::numeric_limits<double>::quiet_NaN()}}); }));
    std::cout << "PASS: SIMD swarm, cache-tiled microkernels, CSR sparse fallback\n";
}
