/* Include miniaudio_bridge_node.h after miniaudio.h */
#ifndef miniaudio_bridge_node_h
#define miniaudio_bridge_node_h

#include "../../../miniaudio.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
The bridge node has one input and one output. It does no processing of its own. The process callback only copies
frames, so there are no user callbacks, locks or allocations on the audio thread:

    input bus  --copy-->  [input ring]   --> read by your code (any thread)
    output bus <--copy--  [output ring]  <-- written by your code (any thread)

Each ring is single-producer / single-consumer. The audio thread writes the input ring and reads the output ring,
so your code must be the only reader of the input ring and the only writer of the output ring.
*/
typedef struct
{
    ma_node_config nodeConfig;
    ma_uint32 channels;         /* The number of channels of the source, which will be the same as the output. */
    ma_uint32 sampleRate;
    ma_uint32 sizeInFrames;     /* The capacity of each ring. A few audio blocks, e.g. 4096 to 8192. */
    ma_uint32 prefillFrames;    /* Silence written to the output ring at init. This is the steady-state latency. */
    ma_bool32 bypassOnUnderrun; /* When the output ring runs dry, pass the dry input through instead of silence. */
} ma_bridge_node_config;

MA_API ma_bridge_node_config ma_bridge_node_config_init(ma_uint32 channels, ma_uint32 sampleRate);


typedef struct
{
    ma_node_base baseNode;
    ma_audio_ring_buffer input;     /* The audio thread writes, you read. */
    ma_audio_ring_buffer output;    /* You write, the audio thread reads. */
    ma_uint32 channels;
    ma_bool32 bypassOnUnderrun;
} ma_bridge_node;

MA_API ma_result ma_bridge_node_init(ma_node_graph* pNodeGraph, const ma_bridge_node_config* pConfig, const ma_allocation_callbacks* pAllocationCallbacks, ma_bridge_node* pBridgeNode);
MA_API void ma_bridge_node_uninit(ma_bridge_node* pBridgeNode, const ma_allocation_callbacks* pAllocationCallbacks);
MA_API ma_audio_ring_buffer* ma_bridge_node_get_input_ring_buffer(ma_bridge_node* pBridgeNode);
MA_API ma_audio_ring_buffer* ma_bridge_node_get_output_ring_buffer(ma_bridge_node* pBridgeNode);

#ifdef __cplusplus
}
#endif
#endif  /* miniaudio_bridge_node_h */
