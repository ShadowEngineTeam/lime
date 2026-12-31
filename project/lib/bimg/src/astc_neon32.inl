// The ARM64 intrinsics that astc-encoder's NEON code uses and 32-bit NEON lacks, with the same results.

#define BIMG_NEON32 static inline __attribute__((always_inline) )

BIMG_NEON32 int8x16_t neon32_vqtbl1q_s8(int8x16_t _table, uint8x16_t _idx)
{
	const int8x16_t idx = vreinterpretq_s8_u8(_idx);
	const int8x8x2_t table = { { vget_low_s8(_table), vget_high_s8(_table) } };
	return vcombine_s8(vtbl2_s8(table, vget_low_s8(idx) ), vtbl2_s8(table, vget_high_s8(idx) ) );
}

BIMG_NEON32 int8x8x4_t neon32_table(int8x16_t _a, int8x16_t _b)
{
	return { { vget_low_s8(_a), vget_high_s8(_a), vget_low_s8(_b), vget_high_s8(_b) } };
}

BIMG_NEON32 int8x16_t neon32_vqtbl2q_s8(int8x16x2_t _table, uint8x16_t _idx)
{
	const int8x16_t idx = vreinterpretq_s8_u8(_idx);
	const int8x8x4_t table = neon32_table(_table.val[0], _table.val[1]);
	return vcombine_s8(vtbl4_s8(table, vget_low_s8(idx) ), vtbl4_s8(table, vget_high_s8(idx) ) );
}

BIMG_NEON32 int8x16_t neon32_vqtbl4q_s8(int8x16x4_t _table, uint8x16_t _idx)
{
	const int8x16_t idx = vreinterpretq_s8_u8(_idx);
	// An index outside of the 32 bytes of a table reads as 0 from vtbl4 and keeps the first operand in vtbx4.
	const int8x8x4_t lo = neon32_table(_table.val[0], _table.val[1]);
	const int8x8x4_t hi = neon32_table(_table.val[2], _table.val[3]);
	const int8x16_t idxHi = vsubq_s8(idx, vdupq_n_s8(32) );

	return vcombine_s8(
		  vtbx4_s8(vtbl4_s8(lo, vget_low_s8(idx) ),  hi, vget_low_s8(idxHi) )
		, vtbx4_s8(vtbl4_s8(lo, vget_high_s8(idx) ), hi, vget_high_s8(idxHi) )
		);
}

BIMG_NEON32 float32x4_t neon32_vdivq_f32(float32x4_t _a, float32x4_t _b)
{
	float a[4], b[4];
	vst1q_f32(a, _a);
	vst1q_f32(b, _b);

	for (uint32_t ii = 0; ii < 4; ++ii)
	{
		a[ii] /= b[ii];
	}

	return vld1q_f32(a);
}

BIMG_NEON32 float32x4_t neon32_vsqrtq_f32(float32x4_t _a)
{
	float a[4];
	vst1q_f32(a, _a);

	for (uint32_t ii = 0; ii < 4; ++ii)
	{
		a[ii] = std::sqrt(a[ii]);
	}

	return vld1q_f32(a);
}

// Adding 2^23 leaves no room for a fraction, and rounds it to nearest, ties to even.
BIMG_NEON32 float32x4_t neon32_vrndnq_f32(float32x4_t _a)
{
	const uint32x4_t signMask = vdupq_n_u32(0x80000000);
	const float32x4_t magic = vdupq_n_f32(8388608.0f);
	const float32x4_t abs = vabsq_f32(_a);
	const float32x4_t rounded = vbslq_f32(signMask, _a, vsubq_f32(vaddq_f32(abs, magic), magic) );
	return vbslq_f32(vcltq_f32(abs, magic), rounded, _a);
}

// The second operand if either is NaN, which is what astc-encoder asks for.
BIMG_NEON32 float32x4_t neon32_vminnmq_f32(float32x4_t _a, float32x4_t _b)
{
	return vbslq_f32(vcltq_f32(_a, _b), _a, _b);
}

BIMG_NEON32 float32x4_t neon32_vmaxnmq_f32(float32x4_t _a, float32x4_t _b)
{
	return vbslq_f32(vcgtq_f32(_a, _b), _a, _b);
}

#define BIMG_NEON32_ACROSS(_name, _type, _vector, _suffix, _op)                                            \
	BIMG_NEON32 _type neon32_##_name##_##_suffix(_vector _a)                                               \
	{                                                                                                      \
		const auto half = _op##_##_suffix(vget_low_##_suffix(_a), vget_high_##_suffix(_a) );               \
		return vget_lane_##_suffix(_op##_##_suffix(half, half), 0);                                        \
	}

BIMG_NEON32_ACROSS(vminvq, int32_t,  int32x4_t,   s32, vpmin)
BIMG_NEON32_ACROSS(vmaxvq, int32_t,  int32x4_t,   s32, vpmax)
BIMG_NEON32_ACROSS(vminvq, float,    float32x4_t, f32, vpmin)
BIMG_NEON32_ACROSS(vmaxvq, float,    float32x4_t, f32, vpmax)
BIMG_NEON32_ACROSS(vaddvq, uint32_t, uint32x4_t,  u32, vpadd)

BIMG_NEON32 uint16_t neon32_vaddlv_u8(uint8x8_t _a)
{
	return uint16_t(vget_lane_u64(vpaddl_u32(vpaddl_u16(vpaddl_u8(_a) ) ), 0) );
}

// Half floats need more than NEON on 32-bit ARM. Only HDR blocks use them.
BIMG_NEON32 uint16x4_t neon32_vcvt_f16_f32(float32x4_t _a)
{
	float a[4];
	vst1q_f32(a, _a);
	const uint16_t half[4] = { bx::halfFromFloat(a[0]), bx::halfFromFloat(a[1]), bx::halfFromFloat(a[2]), bx::halfFromFloat(a[3]) };
	return vld1_u16(half);
}

BIMG_NEON32 float32x4_t neon32_vcvt_f32_f16(uint16x4_t _a)
{
	uint16_t a[4];
	vst1_u16(a, _a);
	const float full[4] = { bx::halfToFloat(a[0]), bx::halfToFloat(a[1]), bx::halfToFloat(a[2]), bx::halfToFloat(a[3]) };
	return vld1q_f32(full);
}

#undef BIMG_NEON32_ACROSS
#undef BIMG_NEON32

#define vqtbl1q_s8 neon32_vqtbl1q_s8
#define vqtbl2q_s8 neon32_vqtbl2q_s8
#define vqtbl4q_s8 neon32_vqtbl4q_s8
#define vdivq_f32 neon32_vdivq_f32
#define vsqrtq_f32 neon32_vsqrtq_f32
#define vrndnq_f32 neon32_vrndnq_f32
#define vminnmq_f32 neon32_vminnmq_f32
#define vmaxnmq_f32 neon32_vmaxnmq_f32
#define vminvq_s32 neon32_vminvq_s32
#define vmaxvq_s32 neon32_vmaxvq_s32
#define vminvq_f32 neon32_vminvq_f32
#define vmaxvq_f32 neon32_vmaxvq_f32
#define vaddvq_u32 neon32_vaddvq_u32
#define vaddlv_u8 neon32_vaddlv_u8
#define float16x4_t uint16x4_t
#define vreinterpret_u16_f16(_a) (_a)
#define vreinterpret_f16_u16(_a) (_a)
#define vcvt_f16_f32 neon32_vcvt_f16_f32
#define vcvt_f32_f16 neon32_vcvt_f32_f16
