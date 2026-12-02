#include "Bf6Anim.h"

#include <cmath>
#include <cstring>

namespace bf6 {
namespace {

// 8-point inverse DCT coefficient table (== IceBloc c_DctCoeffs, confirmed @ VA 0x1491e7480).
const double kDct[8][8] = {
    {0.25, 0.490393, 0.461940, 0.415735, 0.353553, 0.277785, 0.191342, 0.097545},
    {0.25, 0.415735, 0.191342, -0.097545, -0.353553, -0.490393, -0.461940, -0.277785},
    {0.25, 0.277785, -0.191342, -0.490393, -0.353553, 0.097545, 0.461940, 0.415735},
    {0.25, 0.097545, -0.461940, -0.277785, 0.353553, 0.415735, -0.191342, -0.490393},
    {0.25, -0.097545, -0.461940, 0.277785, 0.353553, -0.415735, -0.191342, 0.490393},
    {0.25, -0.277785, -0.191342, 0.490393, -0.353553, -0.097545, 0.461940, -0.415735},
    {0.25, -0.415735, 0.191342, 0.097545, -0.353553, 0.490393, -0.461940, 0.277785},
    {0.25, -0.490393, 0.461940, -0.415735, 0.353553, -0.277785, 0.191342, -0.097545},
};

inline uint32_t rdU32(const uint8_t* p, size_t off) {
    return uint32_t(p[off]) | uint32_t(p[off+1])<<8 | uint32_t(p[off+2])<<16 | uint32_t(p[off+3])<<24;
}
inline uint16_t rdU16(const uint8_t* p, size_t off) {
    return uint16_t(uint16_t(p[off]) | uint16_t(p[off+1])<<8);
}
inline int16_t rdI16(const uint8_t* p, size_t off) { return int16_t(rdU16(p, off)); }

// Big-endian, MSB-first bit read of nb bits at absolute bit position `pos` from base. 5-byte (40-bit)
// window; the high bits above offset `sh2` overflow out of the uint64 and are discarded — exactly the
// bits we do not want (see Bf6Anim.h derivation). Advances pos.
inline uint64_t readBits(const uint8_t* d, size_t sz, size_t base, uint32_t& pos, int nb) {
    if (nb <= 0) return 0;
    size_t bo = base + (pos >> 3); int sh2 = int(pos & 7);
    uint64_t w = 0;
    for (int i = 0; i < 5; ++i) w = (w << 8) | uint64_t(bo + size_t(i) < sz ? d[bo + size_t(i)] : 0);
    uint64_t v = (w << (sh2 + 24)) >> (64 - nb);
    pos += uint32_t(nb);
    return v & ((1ull << nb) - 1ull);
}
inline int32_t signext(uint64_t v, int n) {
    return (n && ((v >> (n - 1)) & 1ull)) ? int32_t(int64_t(v) - (int64_t(1) << n)) : int32_t(v);
}

using Sub   = std::array<int16_t, 4>;
using Block = std::array<Sub, 8>;

struct Layout {
    int numKeys = 0, Qc = 0, V3c = 0, Fc = 0, dofCount = 0, numBlocks = 0;
    float qBlock = 4096.0f, qSub = 0.0f;
    size_t dataOff = 0, dataEnd = 0;
    size_t bitsPerOff = 0, deltaBaseOff = 0;
    std::vector<int>             subcnt;    // per DOF (0 = constant)
    std::vector<int>             animated;  // DOF indices with subcnt>0
    std::vector<std::vector<uint16_t>> bpc; // per animated DOF: subcnt entries (XYZW nibble packs)
    std::vector<uint16_t>        keyTimes;  // frame index per key, or empty = dense
};

// Fixed-head parse shared by every Family-A clip (see Bf6Anim.h). Returns false for non-Family-A.
bool parseLayout(const uint8_t* d, size_t sz, Layout& L, std::string& err) {
    if (sz < 32) { err = "too small"; return false; }
    uint32_t h1 = rdU32(d, 4);
    if (h1 != 32) { err = "not Family A (header[1] != 32)"; return false; }
    uint32_t ktCount = rdU32(d, 0);
    L.dataEnd = rdU32(d, 12);
    size_t subHdr = rdU32(d, 16);
    if (subHdr == 0 || subHdr + 16 > sz) { err = "bad subHdr offset"; return false; }
    L.numKeys = rdU16(d, subHdr + 0);          // NumKeys is subHdr[0], NOT header[0]
    L.Qc = rdU16(d, subHdr + 2); L.V3c = rdU16(d, subHdr + 4); L.Fc = rdU16(d, subHdr + 6);
    L.qBlock = float(rdU16(d, subHdr + 8)); if (L.qBlock == 0) L.qBlock = 1;
    L.qSub = float(d[subHdr + 10]);
    if (L.numKeys <= 0) { err = "numKeys == 0 (static)"; return false; }
    L.dofCount = L.Qc + L.V3c + L.Fc;
    size_t descOff = subHdr + 16;
    if (descOff + size_t(L.dofCount) > sz) { err = "desc out of range"; return false; }
    L.subcnt.resize(L.dofCount);
    for (int i = 0; i < L.dofCount; ++i) {
        int sc = d[descOff + size_t(i)] >> 4;
        L.subcnt[i] = sc;
        if (sc > 8) { err = "subcount > 8"; return false; }
        if (sc > 0) L.animated.push_back(i);
    }
    if (L.animated.empty()) { err = "no animated DOFs"; return false; }
    L.numBlocks = (L.numKeys + 7) / 8;
    L.bitsPerOff = descOff + size_t(L.dofCount);
    size_t bpLen = 0; for (int dIdx : L.animated) bpLen += size_t(L.subcnt[dIdx]) * 2;
    L.deltaBaseOff = L.bitsPerOff + bpLen;
    L.dataOff = L.deltaBaseOff + size_t(L.dofCount) * 8;       // Data always starts at deltaBaseEnd
    if (L.dataOff >= L.dataEnd || L.dataEnd > sz) { err = "data region invalid"; return false; }
    // BitsPerComponent (dense, animated only)
    L.bpc.resize(L.animated.size());
    size_t k = L.bitsPerOff;
    for (size_t a = 0; a < L.animated.size(); ++a) {
        int sc = L.subcnt[L.animated[a]];
        L.bpc[a].resize(sc);
        for (int s = 0; s < sc; ++s) { L.bpc[a][size_t(s)] = rdU16(d, k); k += 2; }
    }
    // KeyTimes (leading, present only when header[0] == NumKeys count): frame index per key.
    if (ktCount == uint32_t(L.numKeys)) {
        L.keyTimes.resize(L.numKeys);
        for (int i = 0; i < L.numKeys; ++i) L.keyTimes[size_t(i)] = rdU16(d, 32 + size_t(i) * 2);
    }
    return true;
}

// Full-block / subblock-0-layer bit totals for the shared BitsPerComponent table at this catchAll.
void budgetBits(const Layout& L, int catch_, long long& full, long long& sub0) {
    full = 0; sub0 = 0;
    auto nib = [&](uint16_t v, int shift) { int x = (v >> shift) & 0xF; return x == 0xF ? catch_ : x; };
    for (size_t a = 0; a < L.animated.size(); ++a) {
        for (int s = 0; s < L.subcnt[L.animated[a]]; ++s) {
            uint16_t v = L.bpc[a][size_t(s)];
            long long bits = nib(v, 12) + nib(v, 8) + nib(v, 4) + nib(v, 0);
            full += bits;
            if (s == 0) sub0 += bits;
        }
    }
}

// Decode every block's coeffs at a given catchAll (Data start-anchored at dataOff). Returns false if
// the stream overruns the file (catchAll too large). coeff[a] has numBlocks Blocks (8 subs × XYZW).
bool decodeBlocks(const uint8_t* d, size_t sz, const Layout& L, int catch_,
                  std::vector<std::vector<Block>>& coeff) {
    long long full, sub0; budgetBits(L, catch_, full, sub0);
    auto align4 = [](long long bits) { return ((bits + 31) / 32) * 4; };
    std::vector<long long> boff(size_t(L.numBlocks), 0);
    if (L.numBlocks > 1) boff[1] = align4(full - sub0);
    for (int i = 2; i < L.numBlocks; ++i) boff[size_t(i)] = boff[size_t(i) - 1] + align4(full);
    long long end = (L.numBlocks ? boff.back() : 0) + align4(full);
    if (L.dataOff + size_t(end) > sz) return false;

    std::vector<Sub> db(size_t(L.dofCount));
    for (int i = 0; i < L.dofCount; ++i)
        for (int c = 0; c < 4; ++c) db[size_t(i)][size_t(c)] = rdI16(d, L.deltaBaseOff + size_t(i) * 8 + size_t(c) * 2);

    coeff.assign(L.animated.size(), std::vector<Block>(size_t(L.numBlocks)));
    for (int blk = 0; blk < L.numBlocks; ++blk) {
        size_t base = L.dataOff + size_t(boff[size_t(blk)]);
        uint32_t pos = 0;
        int startSub = (blk == 0) ? 1 : 0;   // block 0 skips subblock 0 (DC = DeltaBase)
        for (size_t a = 0; a < L.animated.size(); ++a) {
            int dof = L.animated[a];
            Block out{}; for (auto& s : out) s = {0,0,0,0};
            for (int s = startSub; s < L.subcnt[dof]; ++s) {
                uint16_t v = L.bpc[a][size_t(s)];
                int w[4] = { (v>>12)&0xF, (v>>8)&0xF, (v>>4)&0xF, v&0xF };
                for (int& x : w) if (x == 0xF) x = catch_;
                int tot = w[0] + w[1] + w[2] + w[3];
                int32_t xyzw[4];
                if (tot <= 32) {
                    uint64_t V = readBits(d, sz, base, pos, tot);
                    int sh = 0;
                    for (int c = 0; c < 4; ++c) {
                        uint64_t field = w[c] ? ((V >> sh) & ((1ull << w[c]) - 1ull)) : 0;
                        xyzw[c] = signext(field, w[c]); sh += w[c];
                    }
                } else {
                    for (int c = 0; c < 4; ++c) {
                        uint64_t r = readBits(d, sz, base, pos, w[c]);
                        xyzw[c] = signext(r, w[c]);
                    }
                }
                for (int c = 0; c < 4; ++c) out[size_t(s)][size_t(c)] = int16_t(xyzw[c]);
            }
            for (int c = 0; c < 4; ++c) out[0][size_t(c)] = int16_t(out[0][size_t(c)] + db[size_t(dof)][size_t(c)]);
            coeff[a][size_t(blk)] = out;
        }
    }
    return true;
}

// IDCT sample of animated-slot a at absolute frame f → xyzw (quats later normalised by caller).
inline void sample(const std::vector<std::vector<Block>>& coeff, size_t a, int f,
                   float qBlock, float qSub, float o[4]) {
    int blk = f >> 3, ph = f & 7;
    const Block& cc = coeff[a][size_t(blk)];
    double acc[4] = {0,0,0,0};
    double qmul = double(qSub) * 0.1;
    for (int i = 0; i < 8; ++i) {
        double m = (qmul * i + 1.0) / double(qBlock) * kDct[ph][i];
        for (int c = 0; c < 4; ++c) acc[c] += double(cc[size_t(i)][size_t(c)]) * m;
    }
    for (int c = 0; c < 4; ++c) o[c] = float(acc[c]);
}

// Score a decode: fraction of quat DOFs that are frame-to-frame-smooth unit quats + cross-block |dot|.
void scoreQuality(const std::vector<std::vector<Block>>& coeff, const Layout& L,
                  float& cleanFrac, float& crossDot) {
    int nFrames = L.numBlocks * 8;
    int nq = 0, clean = 0; double crossSum = 0; int crossN = 0;
    for (size_t a = 0; a < L.animated.size(); ++a) {
        if (L.animated[a] >= L.Qc) continue;  // quats are the first NumQuats DOFs
        ++nq;
        float prev[4]; bool have = false; double sm = 0; int smN = 0; bool ok = true;
        for (int f = 0; f < nFrames && f < L.numKeys; ++f) {
            float o[4]; sample(coeff, a, f, L.qBlock, L.qSub, o);
            double mag = std::sqrt(double(o[0])*o[0] + double(o[1])*o[1] + double(o[2])*o[2] + double(o[3])*o[3]);
            if (mag < 1e-6) { have = false; continue; }
            float qn[4]; for (int c = 0; c < 4; ++c) qn[c] = float(o[c] / mag);
            if (have) {
                double dot = std::fabs(double(qn[0])*prev[0] + double(qn[1])*prev[1] + double(qn[2])*prev[2] + double(qn[3])*prev[3]);
                sm += dot; ++smN;
                if ((f & 7) == 0) { crossSum += dot; ++crossN; }
            }
            std::memcpy(prev, qn, sizeof(prev)); have = true;
        }
        double s = smN ? sm / smN : 0;
        if (s > 0.9) ++clean;
    }
    cleanFrac = nq ? float(clean) / float(nq) : 0;
    crossDot  = crossN ? float(crossSum / crossN) : 1.0f;
}

}  // namespace

bool decodeAnimFamilyA(const uint8_t* data, size_t size, AnimClip& out) {
    out = AnimClip{};
    Layout L;
    if (!parseLayout(data, size, L, out.error)) return false;

    // catchAll (== exe's bitlength(|maxCoeff|)+1) is recovered two ways:
    //  (1) EXACT when Data fills the region: the per-block dword-aligned budget equals dataEnd-dataOff
    //      for exactly one catchAll (T=0 start-anchored clips, ~1/3 of the corpus incl. the walk clip).
    //  (2) When a trailing EBX-sized section makes region != budget, the budget can't pin it, so fall
    //      back to the quat-quality objective (clean-fraction + cross-block continuity).
    const long long region = (long long)L.dataEnd - (long long)L.dataOff;
    int budgetCatch = -1; long long budgetResid = (1LL << 62);
    for (int catch_ = 0; catch_ <= 20; ++catch_) {
        long long full, sub0; budgetBits(L, catch_, full, sub0);
        auto a4 = [](long long b){ return ((b + 31) / 32) * 4; };
        long long tb = a4(full - sub0) + a4(full) * (L.numBlocks - 1);
        long long r = region - tb; if (r < 0) r = -r;
        if (r < budgetResid) { budgetResid = r; budgetCatch = catch_; }
    }

    int bestCatch = -1; float bestClean = 0, bestCross = 0;
    std::vector<std::vector<Block>> coeff, bestCoeff;
    if (budgetCatch >= 0 && budgetResid <= 16 && decodeBlocks(data, size, L, budgetCatch, bestCoeff)) {
        // Exact: Data fills the region → budget pins the true catchAll.
        bestCatch = budgetCatch;
        scoreQuality(bestCoeff, L, bestClean, bestCross);
    } else {
        float bestObj = -1;
        for (int catch_ = 0; catch_ <= 17; ++catch_) {
            if (!decodeBlocks(data, size, L, catch_, coeff)) break;  // overran file → too big, stop
            float cf, cd; scoreQuality(coeff, L, cf, cd);
            float obj = cf * 0.7f + cd * 0.3f;
            if (obj > bestObj) { bestObj = obj; bestCatch = catch_; bestClean = cf; bestCross = cd; bestCoeff.swap(coeff); }
        }
    }
    if (bestCatch < 0) { out.error = "no valid catchAll (stream overruns at catchAll 0)"; return false; }

    out.ok = true;
    out.numKeys = L.numKeys; out.numQuats = L.Qc; out.numVec3 = L.V3c; out.numFloat = L.Fc;
    out.numBlocks = L.numBlocks; out.catchAll = bestCatch;
    out.qBlock = L.qBlock; out.qSub = L.qSub;
    out.keyTimes = L.keyTimes;
    out.cleanQuatFrac = bestClean; out.crossBlockDot = bestCross;

    out.dofs.resize(size_t(L.dofCount));
    for (int i = 0; i < L.dofCount; ++i) {
        out.dofs[size_t(i)].subcount = L.subcnt[i];
        out.dofs[size_t(i)].isQuat = (i < L.Qc);
    }
    // Sample each animated DOF at each key's frame (dense: key i → frame i; sparse: → keyTimes[i]).
    for (size_t a = 0; a < L.animated.size(); ++a) {
        int dof = L.animated[a];
        AnimDof& ad = out.dofs[size_t(dof)];
        ad.keys.resize(size_t(L.numKeys));
        for (int ki = 0; ki < L.numKeys; ++ki) {
            int frame = L.keyTimes.empty() ? ki : int(L.keyTimes[size_t(ki)]);
            if (frame >= L.numBlocks * 8) frame = L.numBlocks * 8 - 1;
            float o[4]; sample(bestCoeff, a, frame, L.qBlock, L.qSub, o);
            if (dof < L.Qc) {
                double mag = std::sqrt(double(o[0])*o[0] + double(o[1])*o[1] + double(o[2])*o[2] + double(o[3])*o[3]);
                if (mag > 1e-9) for (int c = 0; c < 4; ++c) o[c] = float(o[c] / mag);
            }
            ad.keys[size_t(ki)] = { o[0], o[1], o[2], o[3] };
        }
    }
    // Constant DOFs: one key = DeltaBase (DC), decoded the same way (sampled at frame 0, no AC).
    for (int dof = 0; dof < L.dofCount; ++dof) {
        if (L.subcnt[dof] != 0) continue;
        AnimDof& ad = out.dofs[size_t(dof)];
        Sub db;
        for (int c = 0; c < 4; ++c) db[size_t(c)] = rdI16(data, L.deltaBaseOff + size_t(dof) * 8 + size_t(c) * 2);
        // DC-only IDCT at any frame = coeff[0] * (1/qBlock) * kDct[ph][0]; kDct[*][0] = 0.25 constant,
        // so the value is frame-independent: 0.25/qBlock * DeltaBase. Normalise quats.
        float o[4]; for (int c = 0; c < 4; ++c) o[c] = float(double(db[size_t(c)]) * 0.25 / double(L.qBlock));
        if (dof < L.Qc) {
            double mag = std::sqrt(double(o[0])*o[0] + double(o[1])*o[1] + double(o[2])*o[2] + double(o[3])*o[3]);
            if (mag > 1e-9) for (int c = 0; c < 4; ++c) o[c] = float(o[c] / mag);
        }
        ad.keys.assign(1, { o[0], o[1], o[2], o[3] });
    }
    return true;
}

}  // namespace bf6
