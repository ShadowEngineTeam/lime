#include <Alloc.h>
#include <LzmaDec.h>
#include <LzmaLib.h>
#include <climits>
#include <string.h>
#include <utils/compress/LZMA.h>

namespace lime
{

	bool LZMA::Compress(value buffer, value bytes)
	{
		Bytes data(buffer);
		Bytes result(bytes);

		if (data.b == NULL || data.length <= 0)
		{
			result.Resize(0);

			return false;
		}

		SizeT inputBufferSize = data.length;
		SizeT maxOutputSize = inputBufferSize + inputBufferSize / 5 + (1 << 16);
		result.Resize(LZMA_PROPS_SIZE + sizeof(UInt64) + maxOutputSize);

		Byte *outPtr = result.b;
		SizeT propsSize = LZMA_PROPS_SIZE;
		UInt64 uncompressedLength = (UInt64)inputBufferSize;
		memcpy(outPtr + LZMA_PROPS_SIZE, &uncompressedLength, sizeof(UInt64));

		Byte *compressedDataPtr = outPtr + LZMA_PROPS_SIZE + sizeof(UInt64);
		SizeT actualCompressedSize = maxOutputSize;
		SRes res = LzmaCompress(compressedDataPtr, &actualCompressedSize, data.b, inputBufferSize, outPtr, &propsSize, -1, (1 << 20), -1, -1, -1, -1, inputBufferSize > (1 << 20) ? 2 : 1);

		if (res == SZ_OK)
		{
			result.Resize(LZMA_PROPS_SIZE + sizeof(UInt64) + actualCompressedSize);

			return true;
		}

		result.Resize(0);

		return false;
	}

	bool LZMA::Decompress(value buffer, value bytes)
	{
		Bytes data(buffer);
		Bytes result(bytes);

		if (data.b == NULL || data.length < (LZMA_PROPS_SIZE + sizeof(UInt64)))
		{
			result.Resize(0);

			return false;
		}

		CLzmaDec decoder;
		LzmaDec_CONSTRUCT(&decoder)

		if (LzmaDec_AllocateProbs(&decoder, data.b, LZMA_PROPS_SIZE, &g_Alloc) != SZ_OK)
		{
			result.Resize(0);

			return false;
		}

		LzmaDec_Init(&decoder);

		// All bits are set if it isn't known, then the data has an end mark
		UInt64 size = 0;
		memcpy(&size, data.b + LZMA_PROPS_SIZE, sizeof(UInt64));

		// The size can be wrong, so it only decides how much to start with
		UInt64 limit = (UInt64)data.length * 64 + (1 << 20);
		UInt64 capacity = size < limit ? size : limit;

		const Byte *input = data.b + LZMA_PROPS_SIZE + sizeof(UInt64);
		SizeT remaining = data.length - LZMA_PROPS_SIZE - sizeof(UInt64);
		ELzmaStatus status = LZMA_STATUS_NOT_SPECIFIED;
		bool success = false;

		while (capacity <= INT_MAX)
		{
			result.Resize((int)capacity);

			// The output is also the dictionary
			decoder.dic = result.b;
			decoder.dicBufSize = (SizeT)capacity;

			SizeT inputSize = remaining;
			SRes res = LzmaDec_DecodeToDic(&decoder, (SizeT)capacity, input, &inputSize, capacity == size ? LZMA_FINISH_END : LZMA_FINISH_ANY, &status);

			input += inputSize;
			remaining -= inputSize;

			if (res != SZ_OK || status == LZMA_STATUS_NEEDS_MORE_INPUT)
			{
				break;
			}

			if (status == LZMA_STATUS_FINISHED_WITH_MARK || decoder.dicPos == size)
			{
				success = size == (UInt64)(Int64)-1 || decoder.dicPos == size;
				break;
			}

			capacity *= 2;

			if (capacity > size)
			{
				capacity = size;
			}
		}

		LzmaDec_FreeProbs(&decoder, &g_Alloc);

		result.Resize(success ? (int)decoder.dicPos : 0);

		return success;
	}

} // namespace lime