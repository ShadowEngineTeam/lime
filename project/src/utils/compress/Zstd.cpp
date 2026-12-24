#include <climits>

#include <utils/compress/Zstd.h>
#include <zstd.h>

namespace lime
{

	bool Zstd::Compress(Bytes *data, Bytes *result)
	{
		if (data == NULL || data->b == NULL || data->length <= 0)
		{
			result->Resize(0);

			return false;
		}

		size_t maxOutputSize = ZSTD_compressBound(data->length);
		ZSTD_CCtx *context = maxOutputSize <= INT_MAX ? ZSTD_createCCtx() : NULL;

		if (context == NULL)
		{
			result->Resize(0);

			return false;
		}

		result->Resize((int)maxOutputSize);

		ZSTD_CCtx_setParameter(context, ZSTD_c_checksumFlag, 1);

		size_t size = ZSTD_compress2(context, result->b, maxOutputSize, data->b, data->length);

		ZSTD_freeCCtx(context);

		bool success = !ZSTD_isError(size);

		result->Resize(success ? (int)size : 0);

		return success;
	}

	bool Zstd::Decompress(Bytes *data, Bytes *result)
	{
		if (data == NULL || data->b == NULL || data->length <= 0)
		{
			result->Resize(0);

			return false;
		}

		ZSTD_DCtx *context = ZSTD_createDCtx();

		if (context == NULL)
		{
			result->Resize(0);

			return false;
		}

		// The size in the header can be wrong, so it only decides how much to start with
		unsigned long long size = ZSTD_getFrameContentSize(data->b, data->length);
		unsigned long long limit = data->length * 64ULL + (1 << 20);
		unsigned long long capacity = size < limit ? size : limit;

		ZSTD_inBuffer input = {data->b, (size_t)data->length, 0};
		size_t total = 0;
		size_t status = 1;

		// Zero is the end of a frame, and there can be more than one
		while (!ZSTD_isError(status) && (status != 0 || input.pos < input.size))
		{
			if (capacity > INT_MAX)
			{
				capacity = INT_MAX;
			}

			result->Resize((int)capacity);

			ZSTD_outBuffer output = {result->b, (size_t)capacity, total};
			size_t position = input.pos;

			status = ZSTD_decompressStream(context, &output, &input);

			// No progress: the data is cut, or it doesn't fit
			if (status != 0 && output.pos == total && input.pos == position && (input.pos == input.size || capacity == INT_MAX))
			{
				break;
			}

			total = output.pos;

			if (total == capacity)
			{
				capacity = capacity * 2 + 1024;
			}
		}

		ZSTD_freeDCtx(context);

		result->Resize(status == 0 ? (int)total : 0);

		return status == 0;
	}

} // namespace lime
