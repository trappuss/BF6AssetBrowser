// Bf6Anim — BF6 Frostbite animation clip (4088BF7E) decoder, engine-neutral (no Qt).
//
// Decodes the modern Frostbite DCT clip family (schema type hash 0x5b42f31e) recovered function by
// function from the offline SP\bf6.exe (static/read-only; anim subsystem only) and validated
// bit-exact on the walk clip (block0 = 4692 bits, block1 = 5324). See animdec/MODLOG.md #12–#14.
//
// Decode model (all confirmed from the exe):
//   - 8-point inverse DCT; coeff table == IceBloc c_DctCoeffs. Per DOF per frame:
//       out[c] = Σ_{i=0..7} coeff[i][c] · ((QSub·0.1·i + 1)/QBlock) · DctTable[frame&7][i]
//     first NumQuats DOFs are quaternions (normalised); next NumVec3 are positions (not normalised).
//   - Big-endian, MSB-first bit reader; per DOF per subblock, 4 components X,Y,Z,W, widths from a
//     BitsPerComponent nibble each (0xF → catchAll). Σwidths ≤ 32 → one combined read sliced
//     X(low)..W(high); > 32 → four separate signed reads X,Y,Z,W.
//   - subblock 0 of block 0 is skipped (DC = DeltaBase); every block adds DeltaBase to its subblock 0.
//   - All blocks share ONE BitsPerComponent table; block starts are dword-aligned; block 0 omits its
//     subblock-0 layer. Data ALWAYS starts at deltaBaseEnd; a trailing EBX-sized section after the
//     last block is ignored. catchAll is picked by quat quality (clean-fraction + cross-block
//     continuity), which recovers the exe's catchAll = bitlength(|maxCoeff|)+1.
//
// FILE (Family A, header u32[1] == 32) layout:
//   hdr[8 u32]  [0]=KeyTimes count (0 = dense) [1]=32 [3]=dataEnd [4]=subHdrOff
//   @subHdrOff  subHdr[8 u16] = [NumKeys, QuatCount, Vec3Count, FloatCount, QBlock, X, Y, Z]
//               (QSub = low byte of subHdr[5])
//   @subHdrOff+16  DescBytes[DofCount] (byte; subcount = byte>>4; 0 = constant channel)
//   then           BitsPerComponent[Σ subcount] u16  (dense, animated DOFs only)
//   then           DeltaBase[DofCount] · 4 int16      (DC term per DOF, ALL dofs)
//   then           Data (bit-packed, starts here)     ... [trailing section] ... dataEnd

#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace bf6 {

struct AnimDof {
    int  subcount = 0;                              // DescBytes>>4; 0 = constant (DeltaBase only)
    bool isQuat   = false;                          // among the first NumQuats DOFs
    // Per-key decoded value: xyzw for quats (unit), xyz for vec3/float (w unused).
    std::vector<std::array<float, 4>> keys;
};

struct AnimClip {
    bool        ok = false;
    std::string error;
    int numKeys = 0, numQuats = 0, numVec3 = 0, numFloat = 0;
    int numBlocks = 0, catchAll = 0;
    float qBlock = 4096.0f, qSub = 0.0f;
    std::vector<uint16_t> keyTimes;                 // frame index per key; empty = dense (key i = frame i)
    std::vector<AnimDof>  dofs;                     // size numQuats + numVec3 + numFloat
    // Quality telemetry (for the harness / confidence): fraction of quat DOFs that decode to
    // frame-to-frame-smooth unit quaternions, and the mean adjacent-frame |dot| across block seams.
    float cleanQuatFrac = 0.0f;
    float crossBlockDot  = 0.0f;
};

// Decode a decompressed 4088BF7E Family-A clip. Returns false (with out.error set) for non-Family-A
// or malformed input. fpsHint is unused by decode (kept for callers wiring time = frame/fps).
bool decodeAnimFamilyA(const uint8_t* data, size_t size, AnimClip& out);

}  // namespace bf6
