/* mmx.h - Portable C replacement for x86 MMX intrinsics
 *
 * Original: MultiMedia eXtensions GCC interface library for IA32.
 * 1997-99 by H. Dietz and R. Fisher
 *
 * Rewritten as portable C so the code compiles on any architecture
 * (arm64, riscv, …) without inline assembly.
 */

#ifndef _MMX_H
#define _MMX_H

#include <stdint.h>

typedef union {
    int64_t         q;
    uint64_t        uq;
    int32_t         d[2];
    uint32_t        ud[2];
    int16_t         w[4];
    uint16_t        uw[4];
    int8_t          b[8];
    uint8_t         ub[8];
    float           s[2];
} mmx_t;

static inline int16_t _mmx_sat16(int32_t v)
{
    return v > 32767 ? 32767 : (v < -32768 ? -32768 : (int16_t)v);
}

/* 64-bit moves */
#define movq_m2r(mem, reg)      ((reg) = (mem))
#define movq_r2m(reg, mem)      ((mem) = (reg))
#define movq_r2r(src, dst)      ((dst) = (src))

/* 32-bit moves (low doubleword, upper half zeroed) */
#define movd_m2r(mem, reg)      do { (reg).d[0] = (int32_t)(mem); (reg).d[1] = 0; } while(0)
#define movd_r2m(reg, mem)      ((mem) = (reg).d[0])

/* Packed add doubleword */
#define paddd_m2r(mem, reg)     do { (reg).d[0]+=(mem).d[0]; (reg).d[1]+=(mem).d[1]; } while(0)
#define paddd_r2r(src, dst)     do { (dst).d[0]+=(src).d[0]; (dst).d[1]+=(src).d[1]; } while(0)

/* Packed add word */
#define paddw_m2r(mem, reg)     do { (reg).w[0]+=(mem).w[0]; (reg).w[1]+=(mem).w[1]; (reg).w[2]+=(mem).w[2]; (reg).w[3]+=(mem).w[3]; } while(0)
#define paddw_r2r(src, dst)     do { (dst).w[0]+=(src).w[0]; (dst).w[1]+=(src).w[1]; (dst).w[2]+=(src).w[2]; (dst).w[3]+=(src).w[3]; } while(0)

/* Packed add word with signed saturation */
#define paddsw_r2r(src, dst)    do { \
    (dst).w[0] = _mmx_sat16((int32_t)(dst).w[0]+(int32_t)(src).w[0]); \
    (dst).w[1] = _mmx_sat16((int32_t)(dst).w[1]+(int32_t)(src).w[1]); \
    (dst).w[2] = _mmx_sat16((int32_t)(dst).w[2]+(int32_t)(src).w[2]); \
    (dst).w[3] = _mmx_sat16((int32_t)(dst).w[3]+(int32_t)(src).w[3]); \
} while(0)

/* Packed subtract word */
#define psubw_r2r(src, dst)     do { (dst).w[0]-=(src).w[0]; (dst).w[1]-=(src).w[1]; (dst).w[2]-=(src).w[2]; (dst).w[3]-=(src).w[3]; } while(0)

/* Packed subtract word with signed saturation */
#define psubsw_r2r(src, dst)    do { \
    (dst).w[0] = _mmx_sat16((int32_t)(dst).w[0]-(int32_t)(src).w[0]); \
    (dst).w[1] = _mmx_sat16((int32_t)(dst).w[1]-(int32_t)(src).w[1]); \
    (dst).w[2] = _mmx_sat16((int32_t)(dst).w[2]-(int32_t)(src).w[2]); \
    (dst).w[3] = _mmx_sat16((int32_t)(dst).w[3]-(int32_t)(src).w[3]); \
} while(0)

/* Packed multiply high word (signed) — result is upper 16 bits of 32-bit product */
#define pmulhw_r2r(src, dst)    do { \
    (dst).w[0] = (int16_t)(((int32_t)(dst).w[0]*(int32_t)(src).w[0])>>16); \
    (dst).w[1] = (int16_t)(((int32_t)(dst).w[1]*(int32_t)(src).w[1])>>16); \
    (dst).w[2] = (int16_t)(((int32_t)(dst).w[2]*(int32_t)(src).w[2])>>16); \
    (dst).w[3] = (int16_t)(((int32_t)(dst).w[3]*(int32_t)(src).w[3])>>16); \
} while(0)

/* Packed multiply low word — result is lower 16 bits of 32-bit product */
#define pmullw_m2r(mem, reg)    do { \
    (reg).w[0] = (int16_t)((int32_t)(reg).w[0]*(int32_t)(mem).w[0]); \
    (reg).w[1] = (int16_t)((int32_t)(reg).w[1]*(int32_t)(mem).w[1]); \
    (reg).w[2] = (int16_t)((int32_t)(reg).w[2]*(int32_t)(mem).w[2]); \
    (reg).w[3] = (int16_t)((int32_t)(reg).w[3]*(int32_t)(mem).w[3]); \
} while(0)

/* Bitwise operations */
#define pand_m2r(mem, reg)      ((reg).uq &= (mem).uq)
#define pand_r2r(src, dst)      ((dst).uq &= (src).uq)
#define pandn_m2r(mem, reg)     ((reg).uq = (~(reg).uq) & (mem).uq)
#define pandn_r2r(src, dst)     ((dst).uq = (~(dst).uq) & (src).uq)
#define por_r2r(src, dst)       ((dst).uq |= (src).uq)
#define pxor_r2r(src, dst)      ((dst).uq ^= (src).uq)

/* 64-bit logical shifts */
#define psrlq_i2r(imm, reg)     ((reg).uq >>= (imm))
#define psllq_i2r(imm, reg)     ((reg).uq <<= (imm))

/* Packed 16-bit shifts */
#define psllw_i2r(imm, reg)     do { (reg).w[0]<<=(imm); (reg).w[1]<<=(imm); (reg).w[2]<<=(imm); (reg).w[3]<<=(imm); } while(0)
#define psraw_i2r(imm, reg)     do { (reg).w[0]>>=(imm); (reg).w[1]>>=(imm); (reg).w[2]>>=(imm); (reg).w[3]>>=(imm); } while(0)

/* Unpack and interleave low 16-bit words of dst and src into dst */
#define punpcklwd_r2r(src, dst) do { \
    mmx_t _tmp; \
    _tmp.w[0]=(dst).w[0]; _tmp.w[1]=(src).w[0]; \
    _tmp.w[2]=(dst).w[1]; _tmp.w[3]=(src).w[1]; \
    (dst)=_tmp; \
} while(0)

/* Clear MMX state — no-op in portable C */
#define emms()  do {} while(0)

#endif /* _MMX_H */
