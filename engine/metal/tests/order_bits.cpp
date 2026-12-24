// lab: writes the raw output bits of gr_down_fq8, gr_up_fq8 and every gemv tile for one token, to compare two kernel folders
// bit by bit (STRATA_METAL_KERNELS=folder order_bits OUT).  Same random inputs every time.
#include "mtl_rt.h"
#include "ref_quant.h"
#include "engine/geo.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
namespace {
constexpr int N = strata_metal::geo::N, HC = strata_metal::geo::HC, LR = strata_metal::geo::LR, NIN = HC * N;
struct GrArgs { uint32_t n_embd, hc, hc_lr, n_tok, apply; float eps; };
struct GemvArgs { uint32_t n_in, n_out, n_tok, row_bytes, x_stride, y_stride; };
struct Cfg { int L, R, S, K; };
FILE* out = nullptr;
void put(const std::string& name, const mtl::Buffer& b, size_t n) {
    uint32_t len = (uint32_t) name.size(), cnt = (uint32_t) n;
    std::fwrite(&len, 4, 1, out); std::fwrite(name.data(), 1, len, out); std::fwrite(&cnt, 4, 1, out); std::fwrite(b.ptr, 4, n, out);
}
}  // namespace
int main(int argc, char** argv) {
    if (argc < 2 || !(out = std::fopen(argv[1], "wb"))) return 2;
    mtl::Context cx;
    ref::Rng rng(3);
    {
        const int lib = cx.compile({"quant.metal", "units.metal", "gr.metal"}, std::string("#define STRATA_KQP_METAL_ON 1\n") + (std::getenv("ORDER_DEF") ? std::string(std::getenv("ORDER_DEF")) + "\n" : std::string()) + strata_metal::geo::prelude());
        const size_t rows = (size_t) (LR + HC + 7) / 8 * 8, up_rows = (size_t) NIN;
        auto fill = [&](size_t r, size_t n, mtl::Buffer& q, mtl::Buffer& s) {
            q = cx.alloc(r * n); s = cx.alloc(2 * r * n / 32);
            for (size_t i = 0; i < r * n; ++i) q.as<int8_t>()[i] = (int8_t) (rng.sym() * 127.0f);
            for (size_t i = 0; i < r * n / 32; ++i) s.as<_Float16>()[i] = (_Float16) (0.0002f + 0.0001f * rng.sym());
        };
        mtl::Buffer qd, sd, qu, su;
        fill(rows, NIN, qd, sd); fill(up_rows, LR, qu, su);
        for (int nt : {1, 3}) {
            mtl::Buffer xn = cx.alloc(4 * (size_t) nt * NIN), lo = cx.alloc(4 * (size_t) nt * LR), inj = cx.alloc(4 * (size_t) nt * HC),
                        xp = cx.alloc(4 * (4 * (size_t) nt * N + (size_t) nt * N / 16));
            for (int i = 0; i < nt * NIN; ++i) xn.as<float>()[i] = rng.sym();
            GrArgs a{N, HC, LR, (uint32_t) nt, 0, 1e-6f};
            mtl::Pipeline pd = cx.pipeline(lib, "gr_down_fq8", mtl::Constants().i(1, nt)), pu = cx.pipeline(lib, "gr_up_fq8", mtl::Constants().i(1, nt));
            mtl::Dispatch d;
            d.p = &pd;
            d.args = {mtl::Arg::B(qd), mtl::Arg::B(sd), mtl::Arg::B(xn), mtl::Arg::B(lo), mtl::Arg::B(inj), mtl::Arg::V(a)};
            d.grid[0] = (uint32_t) ((LR + HC + 7) / 8); d.grid[1] = 1; d.tg[0] = 256;
            cx.run({d});
            put("gr_down_fq8 lo T" + std::to_string(nt), lo, (size_t) nt * LR);
            put("gr_down_fq8 inject T" + std::to_string(nt), inj, (size_t) nt * HC);
            for (int i = 0; i < nt * LR; ++i) lo.as<float>()[i] = rng.sym();   // the up read must not depend on the down read's bits
            mtl::Dispatch u;
            u.p = &pu;
            u.args = {mtl::Arg::B(qu), mtl::Arg::B(su), mtl::Arg::B(lo), mtl::Arg::B(xn), mtl::Arg::B(xp), mtl::Arg::V(a)};
            u.grid[0] = N / 16; u.tg[0] = 256;
            cx.run({u});
            put("gr_up_fq8 T" + std::to_string(nt), xp, (size_t) nt * N);
        }
    }
    const int lib = cx.compile({"quant.metal", "units.metal", "gemv.metal"}, (std::getenv("ORDER_DEF") ? std::string(std::getenv("ORDER_DEF")) + "\n" : std::string()) + strata_metal::geo::prelude());
    mtl::Pipeline pprep = cx.pipeline(lib, "xprep");
    for (int ty : {ref::Q8_0, ref::Q6_K, ref::IQ4_XS, ref::Q5_K, ref::Q4_K, ref::Q3_K, ref::Q2_0, ref::IQ3_XXS})
        for (int n_in : {2560, 6144}) {
            const int n_out = 256, U = n_in / (ty == ref::Q2_0 || ty == ref::IQ3_XXS ? 16 : 32);
            const size_t rb = ref::row_bytes(ty, n_in);
            mtl::Buffer W = cx.alloc(rb * n_out), x = cx.alloc(4 * (size_t) n_in), xp = cx.alloc(4 * (4 * (size_t) n_in + n_in / 16)), y = cx.alloc(4 * (size_t) n_out);
            ref::random_blocks(ty, W.as<uint8_t>(), n_out, n_in, 99);
            for (int i = 0; i < n_in; ++i) x.as<float>()[i] = rng.sym();
            const uint32_t n = n_in, one = 1;
            mtl::Dispatch p;
            p.p = &pprep; p.args = {mtl::Arg::B(x), mtl::Arg::B(xp), mtl::Arg::V(n), mtl::Arg::V(one)}; p.tg[0] = 256; p.grid[0] = (n_in / 16 + 255) / 256;
            cx.run({p});
            const int xk = ty == ref::Q2_0 ? 1 : ty == ref::Q4_K || ty == ref::Q5_K ? 2 : ty == ref::Q6_K || ty == ref::Q3_K ? 3 : 0;
            for (Cfg c : {Cfg{32, 1, 4, 1}, Cfg{32, 2, 4, 1}, Cfg{16, 1, 4, 1}, Cfg{16, 2, 4, 1}, Cfg{8, 1, 4, 1}, Cfg{8, 2, 4, 1}, Cfg{4, 2, 4, 1}, Cfg{32, 1, 4, 4},
                          Cfg{32, 2, 4, 2}, Cfg{32, 1, 8, 8}, Cfg{16, 1, 8, 4}, Cfg{32, 1, 8, 2}, Cfg{8, 1, 8, 1}}) {
                if (U % c.K || U / c.K < c.L / 2) continue;
                const std::string kn = "gemv_" + std::to_string(ty) + "_" + std::to_string(c.L) + "_" + std::to_string(c.R) + "_" + std::to_string(c.S) + "_" + std::to_string(c.K);
                mtl::Pipeline g = cx.pipeline(lib, kn, mtl::Constants().i(0, 1));
                GemvArgs a{(uint32_t) n_in, (uint32_t) n_out, 1, (uint32_t) rb, (uint32_t) n_in, (uint32_t) n_out};
                const int rt = (c.S / c.K) * (32 / c.L) * c.R;
                mtl::Dispatch d;
                d.p = &g;
                d.args = {mtl::Arg::B(W), mtl::Arg::B(xp, (size_t) 4 * n_in * xk), mtl::Arg::B(xp, (size_t) 16 * n_in), mtl::Arg::B(y), mtl::Arg::V(a)};
                d.grid[0] = (uint32_t) ((n_out + rt - 1) / rt); d.tg[0] = c.S * 32;
                cx.run({d});
                put(std::string("gemv ") + ref::type_name(ty) + " " + std::to_string(n_in) + " " + kn.substr(kn.find('_', 5) + 1), y, n_out);
            }
        }
    std::fclose(out);
    return 0;
}
