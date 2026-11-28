/*
 * hs_softfp.c - Exact IEEE-754 little-endian soft-float runtime for S+Core 7 LE
 *
 * The prebuilt score-elf 14.3.0 libgcc.a compiled soft-fp with big-endian
 * bitfield order on a little-endian CPU (sign at bit 0, exponent at bits 1..8),
 * corrupting every float/double operation and hanging libm's sin()/pow().
 *
 * This module overrides all libgcc soft-fp routines using explicit integer bit
 * shifts (round-to-nearest-even, full NaN/Inf/subnormal/signed-zero support).
 *
 * To allow host unit testing without symbol collisions, compile with
 * -DHS_SOFTFP_PREFIX=test_ on host.
 */
#include <stdint.h>

#ifdef HS_SOFTFP_PREFIX
#define FP_CAT2(a, b) a##b
#define FP_CAT(a, b)  FP_CAT2(a, b)
#define FP_FN(name)   FP_CAT(HS_SOFTFP_PREFIX, name)
typedef uint32_t sf_t;
typedef uint64_t df_t;
static inline uint32_t sf_to_u32(sf_t x) { return x; }
static inline sf_t     u32_to_sf(uint32_t x) { return x; }
static inline uint64_t df_to_u64(df_t x) { return x; }
static inline df_t     u64_to_df(uint64_t x) { return x; }
#else
#define FP_FN(name)   name
typedef float  sf_t;
typedef double df_t;
static inline uint32_t sf_to_u32(sf_t x) { union { sf_t f; uint32_t u; } v; v.f = x; return v.u; }
static inline sf_t     u32_to_sf(uint32_t x) { union { sf_t f; uint32_t u; } v; v.u = x; return v.f; }
static inline uint64_t df_to_u64(df_t x) { union { df_t d; uint64_t u; } v; v.d = x; return v.u; }
static inline df_t     u64_to_df(uint64_t x) { union { df_t d; uint64_t u; } v; v.u = x; return v.d; }
#endif

static int clz32(uint32_t x)
{
	if (x == 0) return 32;
	int n = 0;
	if ((x & 0xFFFF0000u) == 0) { n += 16; x <<= 16; }
	if ((x & 0xFF000000u) == 0) { n += 8;  x <<= 8;  }
	if ((x & 0xF0000000u) == 0) { n += 4;  x <<= 4;  }
	if ((x & 0xC0000000u) == 0) { n += 2;  x <<= 2;  }
	if ((x & 0x80000000u) == 0) { n += 1; }
	return n;
}

static int clz64(uint64_t x)
{
	if (x == 0) return 64;
	uint32_t hi = (uint32_t)(x >> 32);
	if (hi != 0)
		return clz32(hi);
	return 32 + clz32((uint32_t)x);
}

/* 64x64 -> 128-bit unsigned multiply */
static void mul64x64(uint64_t a, uint64_t b, uint64_t *hi_out, uint64_t *lo_out)
{
	uint64_t a0 = (uint32_t)a, a1 = a >> 32;
	uint64_t b0 = (uint32_t)b, b1 = b >> 32;

	uint64_t p00 = a0 * b0;
	uint64_t p01 = a0 * b1;
	uint64_t p10 = a1 * b0;
	uint64_t p11 = a1 * b1;

	uint64_t mid = (p00 >> 32) + (uint32_t)p01 + (uint32_t)p10;
	*lo_out = (mid << 32) | (uint32_t)p00;
	*hi_out = p11 + (p01 >> 32) + (p10 >> 32) + (mid >> 32);
}

/* Shift right with sticky bit in LSB */
static uint32_t shr32_sticky(uint32_t x, int s)
{
	if (s <= 0) return x;
	if (s >= 32) return x != 0 ? 1u : 0u;
	uint32_t lost = x & ((1u << s) - 1u);
	return (x >> s) | (lost != 0 ? 1u : 0u);
}

static uint64_t shr64_sticky(uint64_t x, int s)
{
	if (s <= 0) return x;
	if (s >= 64) return x != 0 ? 1ULL : 0ULL;
	uint64_t lost = x & ((1ULL << s) - 1ULL);
	return (x >> s) | (lost != 0 ? 1ULL : 0ULL);
}

/* =========================================================================
 * Single Precision (binary32): 1 sign | 8 exp (bias 127) | 23 frac
 * ========================================================================= */
#define SF_SIGN_BIT   0x80000000u
#define SF_EXP_MASK   0x7F800000u
#define SF_FRAC_MASK  0x007FFFFFu
#define SF_QNAN       0x7FC00000u

static inline int sf_isnan_u(uint32_t a) { return (a & 0x7FFFFFFFu) > SF_EXP_MASK; }

/* Pack sign (0/1), unbiased exp, and significand with 3 guard/round/sticky bits
 * (bit 26 = implicit 1 -> 27-bit significand with GRS in bits 2..0). */
static uint32_t sf_pack(uint32_t sign, int exp, uint32_t sig)
{
	if (sig == 0)
		return sign << 31;

	/* Normalize sig so MSB is at bit 26 */
	int lz = clz32(sig);
	int shift = lz - 5; /* 31 - 26 = 5 */
	if (shift > 0)
	{
		sig <<= shift;
		exp -= shift;
	}
	else if (shift < 0)
	{
		sig = shr32_sticky(sig, -shift);
		exp -= shift;
	}

	int biased = exp + 127;
	if (biased <= 0)
	{
		/* Subnormal or underflow */
		int rshift = 1 - biased;
		sig = shr32_sticky(sig, rshift);
		biased = 0;
	}

	/* Round to nearest even using bits 2..0 */
	uint32_t grs = sig & 7u;
	sig >>= 3;
	if (grs > 4u || (grs == 4u && (sig & 1u)))
	{
		sig++;
		if (biased == 0 && sig == 0x00800000u)
			biased = 1;
		else if (sig == 0x01000000u)
		{
			sig >>= 1;
			biased++;
		}
	}

	if (biased >= 255)
		return (sign << 31) | SF_EXP_MASK;

	return (sign << 31) | ((uint32_t)biased << 23) | (sig & SF_FRAC_MASK);
}

static uint32_t sf_add_u(uint32_t a, uint32_t b)
{
	uint32_t sa = a >> 31, sb = b >> 31;
	uint32_t ea = (a >> 23) & 0xFFu, eb = (b >> 23) & 0xFFu;
	uint32_t fa = a & SF_FRAC_MASK, fb = b & SF_FRAC_MASK;

	if (ea == 255u || eb == 255u)
	{
		if (sf_isnan_u(a) || sf_isnan_u(b)) return SF_QNAN;
		if (ea == 255u && eb == 255u)
			return (sa == sb) ? a : SF_QNAN;
		return (ea == 255u) ? a : b;
	}

	if ((a & 0x7FFFFFFFu) == 0 && (b & 0x7FFFFFFFu) == 0)
		return (sa & sb) << 31;
	if ((a & 0x7FFFFFFFu) == 0) return b;
	if ((b & 0x7FFFFFFFu) == 0) return a;

	int exp_a = ea ? (int)ea - 127 : -126;
	int exp_b = eb ? (int)eb - 127 : -126;
	uint32_t siga = (ea ? (fa | 0x00800000u) : fa) << 3;
	uint32_t sigb = (eb ? (fb | 0x00800000u) : fb) << 3;

	/* Ensure |a| >= |b| */
	if (exp_a < exp_b || (exp_a == exp_b && siga < sigb))
	{
		uint32_t ts = sa; sa = sb; sb = ts;
		int te = exp_a; exp_a = exp_b; exp_b = te;
		uint32_t tg = siga; siga = sigb; sigb = tg;
	}

	int diff = exp_a - exp_b;
	sigb = shr32_sticky(sigb, diff);

	if (sa == sb)
		return sf_pack(sa, exp_a, siga + sigb);

	uint32_t res = siga - sigb;
	if (res == 0)
		return 0u; /* +0.0 on exact cancellation in RN mode */
	return sf_pack(sa, exp_a, res);
}

sf_t FP_FN(__addsf3)(sf_t a, sf_t b)
{
	return u32_to_sf(sf_add_u(sf_to_u32(a), sf_to_u32(b)));
}

sf_t FP_FN(__subsf3)(sf_t a, sf_t b)
{
	return u32_to_sf(sf_add_u(sf_to_u32(a), sf_to_u32(b) ^ SF_SIGN_BIT));
}

sf_t FP_FN(__negsf2)(sf_t a)
{
	return u32_to_sf(sf_to_u32(a) ^ SF_SIGN_BIT);
}

sf_t FP_FN(__mulsf3)(sf_t a_in, sf_t b_in)
{
	uint32_t a = sf_to_u32(a_in), b = sf_to_u32(b_in);
	uint32_t sign = (a ^ b) >> 31;
	uint32_t ea = (a >> 23) & 0xFFu, eb = (b >> 23) & 0xFFu;
	uint32_t fa = a & SF_FRAC_MASK, fb = b & SF_FRAC_MASK;

	if (ea == 255u || eb == 255u)
	{
		if (sf_isnan_u(a) || sf_isnan_u(b)) return u32_to_sf(SF_QNAN);
		if ((a & 0x7FFFFFFFu) == 0 || (b & 0x7FFFFFFFu) == 0) return u32_to_sf(SF_QNAN);
		return u32_to_sf((sign << 31) | SF_EXP_MASK);
	}
	if ((a & 0x7FFFFFFFu) == 0 || (b & 0x7FFFFFFFu) == 0)
		return u32_to_sf(sign << 31);

	int exp_a = ea ? (int)ea - 127 : -126;
	int exp_b = eb ? (int)eb - 127 : -126;
	uint32_t siga = ea ? (fa | 0x00800000u) : fa;
	uint32_t sigb = eb ? (fb | 0x00800000u) : fb;

	if (!ea) { int s = clz32(siga) - 8; siga <<= s; exp_a -= s; }
	if (!eb) { int s = clz32(sigb) - 8; sigb <<= s; exp_b -= s; }

	uint64_t prod = (uint64_t)siga * (uint64_t)sigb; /* bit 46 or 47 set */
	int exp = exp_a + exp_b;
	uint32_t sig;
	if (prod & (1ULL << 47))
	{
		exp++;
		sig = (uint32_t)shr64_sticky(prod, 21); /* 47 -> 26 */
	}
	else
	{
		sig = (uint32_t)shr64_sticky(prod, 20); /* 46 -> 26 */
	}
	return u32_to_sf(sf_pack(sign, exp, sig));
}

sf_t FP_FN(__divsf3)(sf_t a_in, sf_t b_in)
{
	uint32_t a = sf_to_u32(a_in), b = sf_to_u32(b_in);
	uint32_t sign = (a ^ b) >> 31;
	uint32_t ea = (a >> 23) & 0xFFu, eb = (b >> 23) & 0xFFu;
	uint32_t fa = a & SF_FRAC_MASK, fb = b & SF_FRAC_MASK;

	if (sf_isnan_u(a) || sf_isnan_u(b)) return u32_to_sf(SF_QNAN);
	if (ea == 255u)
	{
		if (eb == 255u) return u32_to_sf(SF_QNAN);
		return u32_to_sf((sign << 31) | SF_EXP_MASK);
	}
	if (eb == 255u)
		return u32_to_sf(sign << 31);
	if ((b & 0x7FFFFFFFu) == 0)
	{
		if ((a & 0x7FFFFFFFu) == 0) return u32_to_sf(SF_QNAN);
		return u32_to_sf((sign << 31) | SF_EXP_MASK);
	}
	if ((a & 0x7FFFFFFFu) == 0)
		return u32_to_sf(sign << 31);

	int exp_a = ea ? (int)ea - 127 : -126;
	int exp_b = eb ? (int)eb - 127 : -126;
	uint32_t siga = ea ? (fa | 0x00800000u) : fa;
	uint32_t sigb = eb ? (fb | 0x00800000u) : fb;

	if (!ea) { int s = clz32(siga) - 8; siga <<= s; exp_a -= s; }
	if (!eb) { int s = clz32(sigb) - 8; sigb <<= s; exp_b -= s; }

	int exp = exp_a - exp_b;
	if (siga < sigb)
	{
		siga <<= 1;
		exp--;
	}
	/* Compute 27-bit quotient (bit 26 = implicit 1, bits 2..0 = GRS) */
	uint64_t num = (uint64_t)siga << 26;
	uint64_t q = num / sigb;
	uint64_t rem = num % sigb;
	uint32_t sig = (uint32_t)q | (rem != 0 ? 1u : 0u);
	return u32_to_sf(sf_pack(sign, exp, sig));
}

static int sf_cmp_core(uint32_t a, uint32_t b, int nan_ret)
{
	if (sf_isnan_u(a) || sf_isnan_u(b)) return nan_ret;
	if (((a | b) & 0x7FFFFFFFu) == 0) return 0; /* +0 == -0 */
	int32_t sa = (a & SF_SIGN_BIT) ? -(int32_t)(a & 0x7FFFFFFFu) : (int32_t)a;
	int32_t sb = (b & SF_SIGN_BIT) ? -(int32_t)(b & 0x7FFFFFFFu) : (int32_t)b;
	return (sa < sb) ? -1 : (sa > sb ? 1 : 0);
}

int FP_FN(__eqsf2)(sf_t a, sf_t b)    { return sf_cmp_core(sf_to_u32(a), sf_to_u32(b), 1); }
int FP_FN(__nesf2)(sf_t a, sf_t b)    { return sf_cmp_core(sf_to_u32(a), sf_to_u32(b), 1); }
int FP_FN(__ltsf2)(sf_t a, sf_t b)    { return sf_cmp_core(sf_to_u32(a), sf_to_u32(b), 2); }
int FP_FN(__lesf2)(sf_t a, sf_t b)    { return sf_cmp_core(sf_to_u32(a), sf_to_u32(b), 2); }
int FP_FN(__gtsf2)(sf_t a, sf_t b)    { return sf_cmp_core(sf_to_u32(a), sf_to_u32(b), -2); }
int FP_FN(__gesf2)(sf_t a, sf_t b)    { return sf_cmp_core(sf_to_u32(a), sf_to_u32(b), -2); }
int FP_FN(__unordsf2)(sf_t a, sf_t b) { return (sf_isnan_u(sf_to_u32(a)) || sf_isnan_u(sf_to_u32(b))) ? 1 : 0; }

sf_t FP_FN(__floatsisf)(int32_t a)
{
	if (a == 0) return u32_to_sf(0u);
	uint32_t sign = (a < 0) ? 1u : 0u;
	uint32_t mag = (a < 0) ? (uint32_t)(-(int64_t)a) : (uint32_t)a;
	int lz = clz32(mag);
	int exp = 31 - lz;
	uint32_t sig = (lz >= 5) ? (mag << (lz - 5)) : shr32_sticky(mag, 5 - lz);
	return u32_to_sf(sf_pack(sign, exp, sig));
}

sf_t FP_FN(__floatunsisf)(uint32_t a)
{
	if (a == 0) return u32_to_sf(0u);
	int lz = clz32(a);
	int exp = 31 - lz;
	uint32_t sig = (lz >= 5) ? (a << (lz - 5)) : shr32_sticky(a, 5 - lz);
	return u32_to_sf(sf_pack(0u, exp, sig));
}

int32_t FP_FN(__fixsfsi)(sf_t a_in)
{
	uint32_t a = sf_to_u32(a_in);
	uint32_t sign = a >> 31;
	int exp = (int)((a >> 23) & 0xFFu) - 127;
	uint32_t sig = (a & SF_FRAC_MASK) | 0x00800000u;
	if (exp < 0) return 0;
	if (exp >= 31) return sign ? INT32_MIN : INT32_MAX;
	uint32_t val = (exp >= 23) ? (sig << (exp - 23)) : (sig >> (23 - exp));
	return sign ? -(int32_t)val : (int32_t)val;
}

uint32_t FP_FN(__fixunssfsi)(sf_t a_in)
{
	uint32_t a = sf_to_u32(a_in);
	if (a & SF_SIGN_BIT) return 0u;
	int exp = (int)((a >> 23) & 0xFFu) - 127;
	uint32_t sig = (a & SF_FRAC_MASK) | 0x00800000u;
	if (exp < 0) return 0u;
	if (exp >= 32) return UINT32_MAX;
	return (exp >= 23) ? (sig << (exp - 23)) : (sig >> (23 - exp));
}

/* =========================================================================
 * Double Precision (binary64): 1 sign | 11 exp (bias 1023) | 52 frac
 * ========================================================================= */
#define DF_SIGN_BIT   0x8000000000000000ULL
#define DF_EXP_MASK   0x7FF0000000000000ULL
#define DF_FRAC_MASK  0x000FFFFFFFFFFFFFULL
#define DF_IMPLICIT   0x0010000000000000ULL
#define DF_QNAN       0x7FF8000000000000ULL

static inline int df_isnan_u(uint64_t a) { return (a & 0x7FFFFFFFFFFFFFFFULL) > DF_EXP_MASK; }

/* Pack sign (0/1), unbiased exp, and 56-bit significand (bit 55 = implicit 1, bits 2..0 = GRS) */
static uint64_t df_pack(uint64_t sign, int exp, uint64_t sig)
{
	if (sig == 0)
		return sign << 63;

	int lz = clz64(sig);
	int shift = lz - 8; /* 63 - 55 = 8 */
	if (shift > 0)
	{
		sig <<= shift;
		exp -= shift;
	}
	else if (shift < 0)
	{
		sig = shr64_sticky(sig, -shift);
		exp -= shift;
	}

	int biased = exp + 1023;
	if (biased <= 0)
	{
		int rshift = 1 - biased;
		sig = shr64_sticky(sig, rshift);
		biased = 0;
	}

	uint64_t grs = sig & 7ULL;
	sig >>= 3;
	if (grs > 4ULL || (grs == 4ULL && (sig & 1ULL)))
	{
		sig++;
		if (biased == 0 && sig == DF_IMPLICIT)
			biased = 1;
		else if (sig == (DF_IMPLICIT << 1))
		{
			sig >>= 1;
			biased++;
		}
	}

	if (biased >= 2047)
		return (sign << 63) | DF_EXP_MASK;

	return (sign << 63) | ((uint64_t)biased << 52) | (sig & DF_FRAC_MASK);
}

static uint64_t df_add_u(uint64_t a, uint64_t b)
{
	uint64_t sa = a >> 63, sb = b >> 63;
	uint32_t ea = (uint32_t)((a >> 52) & 0x7FFu);
	uint32_t eb = (uint32_t)((b >> 52) & 0x7FFu);
	uint64_t fa = a & DF_FRAC_MASK, fb = b & DF_FRAC_MASK;

	if (ea == 2047u || eb == 2047u)
	{
		if (df_isnan_u(a) || df_isnan_u(b)) return DF_QNAN;
		if (ea == 2047u && eb == 2047u)
			return (sa == sb) ? a : DF_QNAN;
		return (ea == 2047u) ? a : b;
	}

	if ((a & ~DF_SIGN_BIT) == 0 && (b & ~DF_SIGN_BIT) == 0)
		return (sa & sb) << 63;
	if ((a & ~DF_SIGN_BIT) == 0) return b;
	if ((b & ~DF_SIGN_BIT) == 0) return a;

	int exp_a = ea ? (int)ea - 1023 : -1022;
	int exp_b = eb ? (int)eb - 1023 : -1022;
	uint64_t siga = (ea ? (fa | DF_IMPLICIT) : fa) << 3;
	uint64_t sigb = (eb ? (fb | DF_IMPLICIT) : fb) << 3;

	if (exp_a < exp_b || (exp_a == exp_b && siga < sigb))
	{
		uint64_t ts = sa; sa = sb; sb = ts;
		int te = exp_a; exp_a = exp_b; exp_b = te;
		uint64_t tg = siga; siga = sigb; sigb = tg;
	}

	int diff = exp_a - exp_b;
	sigb = shr64_sticky(sigb, diff);

	if (sa == sb)
		return df_pack(sa, exp_a, siga + sigb);

	uint64_t res = siga - sigb;
	if (res == 0)
		return 0ULL;
	return df_pack(sa, exp_a, res);
}

df_t FP_FN(__adddf3)(df_t a, df_t b)
{
	return u64_to_df(df_add_u(df_to_u64(a), df_to_u64(b)));
}

df_t FP_FN(__subdf3)(df_t a, df_t b)
{
	return u64_to_df(df_add_u(df_to_u64(a), df_to_u64(b) ^ DF_SIGN_BIT));
}

df_t FP_FN(__negdf2)(df_t a)
{
	return u64_to_df(df_to_u64(a) ^ DF_SIGN_BIT);
}

df_t FP_FN(__muldf3)(df_t a_in, df_t b_in)
{
	uint64_t a = df_to_u64(a_in), b = df_to_u64(b_in);
	uint64_t sign = (a ^ b) >> 63;
	uint32_t ea = (uint32_t)((a >> 52) & 0x7FFu);
	uint32_t eb = (uint32_t)((b >> 52) & 0x7FFu);
	uint64_t fa = a & DF_FRAC_MASK, fb = b & DF_FRAC_MASK;

	if (ea == 2047u || eb == 2047u)
	{
		if (df_isnan_u(a) || df_isnan_u(b)) return u64_to_df(DF_QNAN);
		if ((a & ~DF_SIGN_BIT) == 0 || (b & ~DF_SIGN_BIT) == 0) return u64_to_df(DF_QNAN);
		return u64_to_df((sign << 63) | DF_EXP_MASK);
	}
	if ((a & ~DF_SIGN_BIT) == 0 || (b & ~DF_SIGN_BIT) == 0)
		return u64_to_df(sign << 63);

	int exp_a = ea ? (int)ea - 1023 : -1022;
	int exp_b = eb ? (int)eb - 1023 : -1022;
	uint64_t siga = ea ? (fa | DF_IMPLICIT) : fa;
	uint64_t sigb = eb ? (fb | DF_IMPLICIT) : fb;

	if (!ea) { int s = clz64(siga) - 11; siga <<= s; exp_a -= s; }
	if (!eb) { int s = clz64(sigb) - 11; sigb <<= s; exp_b -= s; }

	/* Shift both left by 11 so MSB is bit 63 -> product has MSB at bit 126 or 127 */
	uint64_t hi, lo;
	mul64x64(siga << 11, sigb << 11, &hi, &lo);

	int exp = exp_a + exp_b;
	uint64_t sig;
	if (hi & (1ULL << 63))
	{
		exp++;
		/* 63 -> 55 is shift right by 8 */
		uint64_t sticky = ((hi & 0xFFULL) != 0 || lo != 0) ? 1ULL : 0ULL;
		sig = (hi >> 8) | sticky;
	}
	else
	{
		/* 62 -> 55 is shift right by 7 */
		uint64_t sticky = ((hi & 0x7FULL) != 0 || lo != 0) ? 1ULL : 0ULL;
		sig = (hi >> 7) | sticky;
	}
	return u64_to_df(df_pack(sign, exp, sig));
}

df_t FP_FN(__divdf3)(df_t a_in, df_t b_in)
{
	uint64_t a = df_to_u64(a_in), b = df_to_u64(b_in);
	uint64_t sign = (a ^ b) >> 63;
	uint32_t ea = (uint32_t)((a >> 52) & 0x7FFu);
	uint32_t eb = (uint32_t)((b >> 52) & 0x7FFu);
	uint64_t fa = a & DF_FRAC_MASK, fb = b & DF_FRAC_MASK;

	if (df_isnan_u(a) || df_isnan_u(b)) return u64_to_df(DF_QNAN);
	if (ea == 2047u)
	{
		if (eb == 2047u) return u64_to_df(DF_QNAN);
		return u64_to_df((sign << 63) | DF_EXP_MASK);
	}
	if (eb == 2047u)
		return u64_to_df(sign << 63);
	if ((b & ~DF_SIGN_BIT) == 0)
	{
		if ((a & ~DF_SIGN_BIT) == 0) return u64_to_df(DF_QNAN);
		return u64_to_df((sign << 63) | DF_EXP_MASK);
	}
	if ((a & ~DF_SIGN_BIT) == 0)
		return u64_to_df(sign << 63);

	int exp_a = ea ? (int)ea - 1023 : -1022;
	int exp_b = eb ? (int)eb - 1023 : -1022;
	uint64_t siga = ea ? (fa | DF_IMPLICIT) : fa;
	uint64_t sigb = eb ? (fb | DF_IMPLICIT) : fb;

	if (!ea) { int s = clz64(siga) - 11; siga <<= s; exp_a -= s; }
	if (!eb) { int s = clz64(sigb) - 11; sigb <<= s; exp_b -= s; }

	int exp = exp_a - exp_b;
	if (siga < sigb)
	{
		siga <<= 1;
		exp--;
	}

	/* Restoring binary long division: 55 quotient bits (bit 55..1) + sticky bit 0 */
	uint64_t rem = siga;
	uint64_t q = 0;
	for (int i = 55; i >= 1; i--)
	{
		if (rem >= sigb)
		{
			rem -= sigb;
			q |= (1ULL << i);
		}
		rem <<= 1;
	}
	if (rem != 0)
		q |= 1ULL;

	return u64_to_df(df_pack(sign, exp, q));
}

static int df_cmp_core(uint64_t a, uint64_t b, int nan_ret)
{
	if (df_isnan_u(a) || df_isnan_u(b)) return nan_ret;
	if (((a | b) & ~DF_SIGN_BIT) == 0) return 0;
	int64_t sa = (a & DF_SIGN_BIT) ? -(int64_t)(a & ~DF_SIGN_BIT) : (int64_t)a;
	int64_t sb = (b & DF_SIGN_BIT) ? -(int64_t)(b & ~DF_SIGN_BIT) : (int64_t)b;
	return (sa < sb) ? -1 : (sa > sb ? 1 : 0);
}

int FP_FN(__eqdf2)(df_t a, df_t b)    { return df_cmp_core(df_to_u64(a), df_to_u64(b), 1); }
int FP_FN(__nedf2)(df_t a, df_t b)    { return df_cmp_core(df_to_u64(a), df_to_u64(b), 1); }
int FP_FN(__ltdf2)(df_t a, df_t b)    { return df_cmp_core(df_to_u64(a), df_to_u64(b), 2); }
int FP_FN(__ledf2)(df_t a, df_t b)    { return df_cmp_core(df_to_u64(a), df_to_u64(b), 2); }
int FP_FN(__gtdf2)(df_t a, df_t b)    { return df_cmp_core(df_to_u64(a), df_to_u64(b), -2); }
int FP_FN(__gedf2)(df_t a, df_t b)    { return df_cmp_core(df_to_u64(a), df_to_u64(b), -2); }
int FP_FN(__unorddf2)(df_t a, df_t b) { return (df_isnan_u(df_to_u64(a)) || df_isnan_u(df_to_u64(b))) ? 1 : 0; }

df_t FP_FN(__floatsidf)(int32_t a)
{
	if (a == 0) return u64_to_df(0ULL);
	uint64_t sign = (a < 0) ? 1ULL : 0ULL;
	uint64_t mag = (a < 0) ? (uint64_t)(-(int64_t)a) : (uint64_t)a;
	int lz = clz64(mag);
	int exp = 63 - lz;
	return u64_to_df(df_pack(sign, exp, mag << (lz - 8)));
}

df_t FP_FN(__floatunsidf)(uint32_t a)
{
	if (a == 0) return u64_to_df(0ULL);
	uint64_t mag = (uint64_t)a;
	int lz = clz64(mag);
	int exp = 63 - lz;
	return u64_to_df(df_pack(0ULL, exp, mag << (lz - 8)));
}

df_t FP_FN(__floatdidf)(int64_t a)
{
	if (a == 0) return u64_to_df(0ULL);
	uint64_t sign = (a < 0) ? 1ULL : 0ULL;
	uint64_t mag = (a < 0) ? (uint64_t)(0ULL - (uint64_t)a) : (uint64_t)a;
	int lz = clz64(mag);
	int exp = 63 - lz;
	uint64_t sig = (lz >= 8) ? (mag << (lz - 8)) : shr64_sticky(mag, 8 - lz);
	return u64_to_df(df_pack(sign, exp, sig));
}

df_t FP_FN(__floatundidf)(uint64_t a)
{
	if (a == 0) return u64_to_df(0ULL);
	int lz = clz64(a);
	int exp = 63 - lz;
	uint64_t sig = (lz >= 8) ? (a << (lz - 8)) : shr64_sticky(a, 8 - lz);
	return u64_to_df(df_pack(0ULL, exp, sig));
}

int32_t FP_FN(__fixdfsi)(df_t a_in)
{
	uint64_t a = df_to_u64(a_in);
	uint64_t sign = a >> 63;
	int exp = (int)((a >> 52) & 0x7FFu) - 1023;
	uint64_t sig = (a & DF_FRAC_MASK) | DF_IMPLICIT;
	if (exp < 0) return 0;
	if (exp >= 31) return sign ? INT32_MIN : INT32_MAX;
	uint32_t val = (uint32_t)(sig >> (52 - exp));
	return sign ? -(int32_t)val : (int32_t)val;
}

uint32_t FP_FN(__fixunsdfsi)(df_t a_in)
{
	uint64_t a = df_to_u64(a_in);
	if (a & DF_SIGN_BIT) return 0u;
	int exp = (int)((a >> 52) & 0x7FFu) - 1023;
	uint64_t sig = (a & DF_FRAC_MASK) | DF_IMPLICIT;
	if (exp < 0) return 0u;
	if (exp >= 32) return UINT32_MAX;
	return (uint32_t)(sig >> (52 - exp));
}

int64_t FP_FN(__fixdfdi)(df_t a_in)
{
	uint64_t a = df_to_u64(a_in);
	uint64_t sign = a >> 63;
	int exp = (int)((a >> 52) & 0x7FFu) - 1023;
	uint64_t sig = (a & DF_FRAC_MASK) | DF_IMPLICIT;
	if (exp < 0) return 0;
	if (exp >= 63) return sign ? INT64_MIN : INT64_MAX;
	uint64_t val = (exp >= 52) ? (sig << (exp - 52)) : (sig >> (52 - exp));
	return sign ? -(int64_t)val : (int64_t)val;
}

uint64_t FP_FN(__fixunsdfdi)(df_t a_in)
{
	uint64_t a = df_to_u64(a_in);
	if (a & DF_SIGN_BIT) return 0ULL;
	int exp = (int)((a >> 52) & 0x7FFu) - 1023;
	uint64_t sig = (a & DF_FRAC_MASK) | DF_IMPLICIT;
	if (exp < 0) return 0ULL;
	if (exp >= 64) return UINT64_MAX;
	return (exp >= 52) ? (sig << (exp - 52)) : (sig >> (52 - exp));
}

df_t FP_FN(__extendsfdf2)(sf_t a_in)
{
	uint32_t a = sf_to_u32(a_in);
	uint64_t sign = (uint64_t)(a >> 31);
	uint32_t ea = (a >> 23) & 0xFFu;
	uint32_t fa = a & SF_FRAC_MASK;

	if (ea == 255u)
		return u64_to_df(fa ? DF_QNAN : ((sign << 63) | DF_EXP_MASK));
	if (ea == 0)
	{
		if (fa == 0) return u64_to_df(sign << 63);
		int s = clz32(fa) - 8;
		fa <<= s;
		int exp = -126 - s;
		return u64_to_df((sign << 63) | ((uint64_t)(exp + 1023) << 52) | ((uint64_t)(fa & SF_FRAC_MASK) << 29));
	}
	return u64_to_df((sign << 63) | ((uint64_t)(ea - 127 + 1023) << 52) | ((uint64_t)fa << 29));
}

sf_t FP_FN(__truncdfsf2)(df_t a_in)
{
	uint64_t a = df_to_u64(a_in);
	uint32_t sign = (uint32_t)(a >> 63);
	uint32_t ea = (uint32_t)((a >> 52) & 0x7FFu);
	uint64_t fa = a & DF_FRAC_MASK;

	if (ea == 2047u)
		return u32_to_sf(fa ? SF_QNAN : ((sign << 31) | SF_EXP_MASK));
	if (ea == 0)
		return u32_to_sf(sign << 31); /* double subnormals all underflow float to 0 */

	int exp = (int)ea - 1023;
	uint64_t sig64 = fa | DF_IMPLICIT; /* bit 52 set -> shift right 26 to put bit 52 at bit 26 */
	uint32_t sig = (uint32_t)shr64_sticky(sig64, 26);
	return u32_to_sf(sf_pack(sign, exp, sig));
}
