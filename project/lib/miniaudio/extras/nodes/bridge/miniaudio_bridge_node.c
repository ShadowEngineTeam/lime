#ifndef miniaudio_bridge_node_c
#define miniaudio_bridge_node_c

#include "miniaudio_bridge_node.h"

#include <string.h> /* For memset() and memcpy(). */

MA_API ma_bridge_node_config ma_bridge_node_config_init(ma_uint32 channels, ma_uint32 sampleRate)
{
    ma_bridge_node_config config;

    memset(&config, 0, sizeof(config));
    config.nodeConfig       = ma_node_config_init();  /* Input and output channels will be set in ma_bridge_node_init(). */
    config.channels         = channels;
    config.sampleRate       = sampleRate;
    config.sizeInFrames     = 8192;
    config.prefillFrames    = 1024;
    config.bypassOnUnderrun = MA_FALSE;

    return config;
}


static void ma_bridge_node_process_pcm_frames(ma_node* pNode, const float** ppFramesIn, ma_uint32* pFrameCountIn, float** ppFramesOut, ma_uint32* pFrameCountOut)
{
    ma_bridge_node* pBridgeNode = (ma_bridge_node*)pNode;
    ma_uint32 channels = pBridgeNode->channels;
    ma_uint32 framesWritten = 0;
    ma_uint32 framesRead = 0;

    /* Hand the dry input to the consumer. If the ring is full the excess is dropped. */
    ma_audio_ring_buffer_write_pcm_frames(&pBridgeNode->input, (void*)ppFramesIn[0], *pFrameCountIn, &framesWritten);

    /* Pull whatever has been processed so far. */
    ma_audio_ring_buffer_read_pcm_frames(&pBridgeNode->output, ppFramesOut[0], *pFrameCountOut, &framesRead);

    if (framesRead < *pFrameCountOut) {
        ma_uint32 missing = *pFrameCountOut - framesRead;
        float* pDst = ppFramesOut[0] + (framesRead * channels);

        /* Underrun. Fall back to the dry input if requested, and silence for anything left over. */
        if (pBridgeNode->bypassOnUnderrun && framesRead < *pFrameCountIn) {
            ma_uint32 copyable = *pFrameCountIn - framesRead;
            if (copyable > missing) {
                copyable = missing;
            }

            memcpy(pDst, ppFramesIn[0] + (framesRead * channels), copyable * channels * sizeof(float));
            pDst    += copyable * channels;
            missing -= copyable;
        }

        if (missing > 0) {
            memset(pDst, 0, missing * channels * sizeof(float));
        }
    }
}

static ma_node_vtable g_ma_bridge_node_vtable =
{
    ma_bridge_node_process_pcm_frames,
    NULL,
    1,  /* 1 input bus. */
    1,  /* 1 output bus. */
    MA_NODE_FLAG_CONTINUOUS_PROCESSING  /* Frames still in the rings need to drain after the source ends. */
};

MA_API ma_result ma_bridge_node_init(ma_node_graph* pNodeGraph, const ma_bridge_node_config* pConfig, const ma_allocation_callbacks* pAllocationCallbacks, ma_bridge_node* pBridgeNode)
{
    ma_result result;
    ma_node_config baseConfig;
    ma_audio_ring_buffer_config ringConfig;

    if (pBridgeNode == NULL) {
        return MA_INVALID_ARGS;
    }

    memset(pBridgeNode, 0, sizeof(*pBridgeNode));

    if (pConfig == NULL || pConfig->channels == 0 || pConfig->sizeInFrames == 0) {
        return MA_INVALID_ARGS;
    }

    pBridgeNode->channels         = pConfig->channels;
    pBridgeNode->bypassOnUnderrun = pConfig->bypassOnUnderrun;

    memset(&ringConfig, 0, sizeof(ringConfig));
    ringConfig.format       = ma_format_f32;
    ringConfig.channels     = pConfig->channels;
    ringConfig.sampleRate   = pConfig->sampleRate;
    ringConfig.sizeInFrames = pConfig->sizeInFrames;

    result = ma_audio_ring_buffer_init(&ringConfig, &pBridgeNode->input);
    if (result != MA_SUCCESS) {
        return result;
    }

    result = ma_audio_ring_buffer_init(&ringConfig, &pBridgeNode->output);
    if (result != MA_SUCCESS) {
        ma_audio_ring_buffer_uninit(&pBridgeNode->input);
        return result;
    }

    if (pConfig->prefillFrames > 0) {
        ma_uint32 prefillFrames = pConfig->prefillFrames;
        ma_uint32 framesWritten = 0;
        float* pSilence;

        if (prefillFrames > pConfig->sizeInFrames) {
            prefillFrames = pConfig->sizeInFrames;
        }

        pSilence = (float*)ma_calloc(prefillFrames * pConfig->channels * sizeof(float), pAllocationCallbacks);
        if (pSilence != NULL) {
            ma_audio_ring_buffer_write_pcm_frames(&pBridgeNode->output, pSilence, prefillFrames, &framesWritten);
            ma_free(pSilence, pAllocationCallbacks);
        }
    }

    baseConfig = pConfig->nodeConfig;
    baseConfig.pVTable         = &g_ma_bridge_node_vtable;
    baseConfig.pInputChannels  = &pConfig->channels;
    baseConfig.pOutputChannels = &pConfig->channels;

    result = ma_node_init(pNodeGraph, &baseConfig, pAllocationCallbacks, &pBridgeNode->baseNode);
    if (result != MA_SUCCESS) {
        ma_audio_ring_buffer_uninit(&pBridgeNode->input);
        ma_audio_ring_buffer_uninit(&pBridgeNode->output);
        return result;
    }

    return MA_SUCCESS;
}

MA_API void ma_bridge_node_uninit(ma_bridge_node* pBridgeNode, const ma_allocation_callbacks* pAllocationCallbacks)
{
    if (pBridgeNode == NULL) {
        return;
    }

    /* The base node is always uninitialized first, so it is detached before the rings go away. */
    ma_node_uninit(pBridgeNode, pAllocationCallbacks);

    ma_audio_ring_buffer_uninit(&pBridgeNode->input);
    ma_audio_ring_buffer_uninit(&pBridgeNode->output);
}

MA_API ma_audio_ring_buffer* ma_bridge_node_get_input_ring_buffer(ma_bridge_node* pBridgeNode)
{
    if (pBridgeNode == NULL) {
        return NULL;
    }

    return &pBridgeNode->input;
}

MA_API ma_audio_ring_buffer* ma_bridge_node_get_output_ring_buffer(ma_bridge_node* pBridgeNode)
{
    if (pBridgeNode == NULL) {
        return NULL;
    }

    return &pBridgeNode->output;
}

#endif  /* miniaudio_bridge_node_c */
