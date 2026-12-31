/// Decodes to tightly packed RGBA8 with the functions of the namespace that includes this, so each build of the decoder calls its own.
static astcenc_error astcDecodeImpl(uint32_t _blockWidth, uint32_t _blockHeight, const void* _src, size_t _size, void* _dst, uint32_t _width, uint32_t _height)
{
	astcenc_config config{};
	astcenc_error status = astcenc_config_init(ASTCENC_PRF_LDR, _blockWidth, _blockHeight, 1, ASTCENC_PRE_MEDIUM, ASTCENC_FLG_DECOMPRESS_ONLY, &config);

	if (status != ASTCENC_SUCCESS)
	{
		return status;
	}

	astcenc_context* context;
	status = astcenc_context_alloc(&config, 1, &context);

	if (status != ASTCENC_SUCCESS)
	{
		return status;
	}

	astcenc_image image{};
	image.dim_x     = _width;
	image.dim_y     = _height;
	image.dim_z     = 1;
	image.data_type = ASTCENC_TYPE_U8;
	image.data      = &_dst;

	// 0123/rgba swizzle corresponds to ASTC_RGBA
	static const astcenc_swizzle swizzle = { ASTCENC_SWZ_R, ASTCENC_SWZ_G, ASTCENC_SWZ_B, ASTCENC_SWZ_A };

	status = astcenc_decompress_image(context, (const uint8_t*)_src, _size, &image, &swizzle, 0);
	astcenc_context_free(context);

	return status;
}
