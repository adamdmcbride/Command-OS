# Every feature, by standard

This driver offers 1,285 features, extensions and parts of a version. The driver of Raspberry Pi OS (Mesa 26.2.8) has 703 of them, 582 are new. Everything in these tables is in this driver; the last column says whether Raspberry Pi OS has it too.

- The tables say what a driver **offers** to programs. That is not a promise that every one is free of faults, and the driver is **not conformance tested**. What we know not to work is in the [README](README.md#what-does-not-work).
- An extension that belongs to two standards, for example OpenGL ES 1.1 and 2.0, is counted in both.
- A few more extensions are in the source and switched off, because they are not ready. They are not in these tables.

| Standard | Raspberry Pi OS | This driver | New |
|---|---:|---:|---:|
| [Vulkan](#vulkan) | 215 | 413 | 198 |
| [OpenGL](#opengl) | 256 | 369 | 113 |
| [OpenGL ES](#opengl-es) | 151 | 331 | 180 |
| [EGL](#egl) | 62 | 94 | 32 |
| [OpenCL](#opencl) | 19 | 78 | 59 |
| **Together** | **703** | **1,285** | **582** |

## Vulkan

Version 1.4 (Raspberry Pi OS: 1.3). In the Vulkan download.

Ray tracing is done in shaders, because the Pi has no hardware for it. It is experimental and on from the start.

### Vulkan 1.0 features

43 here, 29 in Raspberry Pi OS.

| Name | What it is | Raspberry Pi OS |
|---|---|---|
| `robustBufferAccess` | Robust buffer access | yes |
| `fullDrawIndexUint32` | Full draw index uint32 | yes |
| `imageCubeArray` | Image cube array | yes |
| `independentBlend` | Independent blend | yes |
| `geometryShader` | Geometry shader | yes |
| `tessellationShader` | Tessellation shader | no |
| `sampleRateShading` | Sample rate shading | yes |
| `dualSrcBlend` | Dual src blend | yes |
| `logicOp` | Logic op | yes |
| `multiDrawIndirect` | Multi draw indirect | no |
| `drawIndirectFirstInstance` | Draw indirect first instance | yes |
| `depthClamp` | Depth clamp | yes |
| `depthBiasClamp` | Depth bias clamp | yes |
| `fillModeNonSolid` | Fill mode non solid | yes |
| `depthBounds` | Depth bounds | yes |
| `wideLines` | Wide lines | yes |
| `largePoints` | Large points | yes |
| `alphaToOne` | Alpha to one | yes |
| `multiViewport` | Multi viewport | no |
| `samplerAnisotropy` | Sampler anisotropy | yes |
| `textureCompressionETC2` | Texture compression ETC2 | yes |
| `textureCompressionASTC_LDR` | Texture compression ASTC_LDR | yes |
| `textureCompressionBC` | Texture compression BC | no |
| `occlusionQueryPrecise` | Occlusion query precise | yes |
| `pipelineStatisticsQuery` | Pipeline statistics query | no |
| `vertexPipelineStoresAndAtomics` | Vertex pipeline stores and atomics | yes |
| `fragmentStoresAndAtomics` | Fragment stores and atomics | yes |
| `shaderTessellationAndGeometryPointSize` | Shader tessellation and geometry point size | yes |
| `shaderImageGatherExtended` | Shader image gather extended | yes |
| `shaderStorageImageExtendedFormats` | Shader storage image extended formats | yes |
| `shaderStorageImageReadWithoutFormat` | Shader storage image read without format | yes |
| `shaderStorageImageWriteWithoutFormat` | Shader storage image write without format | no |
| `shaderUniformBufferArrayDynamicIndexing` | Shader uniform buffer array dynamic indexing | no |
| `shaderSampledImageArrayDynamicIndexing` | Shader sampled image array dynamic indexing | no |
| `shaderStorageBufferArrayDynamicIndexing` | Shader storage buffer array dynamic indexing | no |
| `shaderStorageImageArrayDynamicIndexing` | Shader storage image array dynamic indexing | no |
| `shaderClipDistance` | Shader clip distance | yes |
| `shaderCullDistance` | Shader cull distance | no |
| `shaderFloat64` | Shader float64 | no |
| `shaderInt64` | Shader int64 | no |
| `shaderInt16` | Shader int16 | yes |
| `shaderResourceMinLod` | Shader resource min LOD | no |
| `inheritedQueries` | Inherited queries | yes |

### Vulkan 1.1 features

10 here, 6 in Raspberry Pi OS.

| Name | What it is | Raspberry Pi OS |
|---|---|---|
| `storageBuffer16BitAccess` | Storage buffer16 bit access | yes |
| `uniformAndStorageBuffer16BitAccess` | Uniform and storage buffer16 bit access | yes |
| `storagePushConstant16` | Storage push constant16 | yes |
| `multiview` | Multiview | yes |
| `multiviewGeometryShader` | Multiview geometry shader | no |
| `multiviewTessellationShader` | Multiview tessellation shader | no |
| `variablePointersStorageBuffer` | Variable pointers storage buffer | yes |
| `variablePointers` | Variable pointers | no |
| `samplerYcbcrConversion` | Sampler YCBCR conversion | yes |
| `shaderDrawParameters` | Shader draw parameters | no |

### Extensions that became part of Vulkan 1.1

18 here, 17 in Raspberry Pi OS.

| Name | What it is | Raspberry Pi OS |
|---|---|---|
| `VK_KHR_16bit_storage` | 16BIT storage | yes |
| `VK_KHR_bind_memory2` | Bind memory2 | yes |
| `VK_KHR_dedicated_allocation` | Dedicated allocation | yes |
| `VK_KHR_descriptor_update_template` | Descriptor update template | yes |
| `VK_KHR_device_group` | Device group | yes |
| `VK_KHR_external_fence` | External fence | yes |
| `VK_KHR_external_memory` | External memory | yes |
| `VK_KHR_external_semaphore` | External semaphore | yes |
| `VK_KHR_get_memory_requirements2` | Get memory requirements2 | yes |
| `VK_KHR_maintenance1` | Maintenance1 | yes |
| `VK_KHR_maintenance2` | Maintenance2 | yes |
| `VK_KHR_maintenance3` | Maintenance3 | yes |
| `VK_KHR_multiview` | Multiview | yes |
| `VK_KHR_relaxed_block_layout` | Relaxed block layout | yes |
| `VK_KHR_sampler_ycbcr_conversion` | Sampler YCBCR conversion | yes |
| `VK_KHR_shader_draw_parameters` | Shader draw parameters | no |
| `VK_KHR_storage_buffer_storage_class` | Storage buffer storage class | yes |
| `VK_KHR_variable_pointers` | Variable pointers | yes |

### Vulkan 1.2 features

43 here, 18 in Raspberry Pi OS.

| Name | What it is | Raspberry Pi OS |
|---|---|---|
| `samplerMirrorClampToEdge` | Sampler mirror clamp to edge | yes |
| `drawIndirectCount` | Draw indirect count | no |
| `storageBuffer8BitAccess` | Storage buffer8 bit access | yes |
| `uniformAndStorageBuffer8BitAccess` | Uniform and storage buffer8 bit access | yes |
| `storagePushConstant8` | Storage push constant8 | yes |
| `shaderFloat16` | Shader float16 | yes |
| `shaderInt8` | Shader int8 | yes |
| `descriptorIndexing` | Descriptor indexing | no |
| `shaderInputAttachmentArrayDynamicIndexing` | Shader input attachment array dynamic indexing. Has a known fault, see the Vulkan README | no |
| `shaderUniformTexelBufferArrayDynamicIndexing` | Shader uniform texel buffer array dynamic indexing | no |
| `shaderStorageTexelBufferArrayDynamicIndexing` | Shader storage texel buffer array dynamic indexing | no |
| `shaderUniformBufferArrayNonUniformIndexing` | Shader uniform buffer array non uniform indexing | no |
| `shaderSampledImageArrayNonUniformIndexing` | Shader sampled image array non uniform indexing | no |
| `shaderStorageBufferArrayNonUniformIndexing` | Shader storage buffer array non uniform indexing | no |
| `shaderStorageImageArrayNonUniformIndexing` | Shader storage image array non uniform indexing | no |
| `shaderInputAttachmentArrayNonUniformIndexing` | Shader input attachment array non uniform indexing. Has a known fault, see the Vulkan README | no |
| `shaderUniformTexelBufferArrayNonUniformIndexing` | Shader uniform texel buffer array non uniform indexing | no |
| `shaderStorageTexelBufferArrayNonUniformIndexing` | Shader storage texel buffer array non uniform indexing | no |
| `descriptorBindingUniformBufferUpdateAfterBind` | Descriptor binding uniform buffer update after bind | no |
| `descriptorBindingSampledImageUpdateAfterBind` | Descriptor binding sampled image update after bind | no |
| `descriptorBindingStorageImageUpdateAfterBind` | Descriptor binding storage image update after bind | no |
| `descriptorBindingStorageBufferUpdateAfterBind` | Descriptor binding storage buffer update after bind | no |
| `descriptorBindingUniformTexelBufferUpdateAfterBind` | Descriptor binding uniform texel buffer update after bind | no |
| `descriptorBindingStorageTexelBufferUpdateAfterBind` | Descriptor binding storage texel buffer update after bind | no |
| `descriptorBindingUpdateUnusedWhilePending` | Descriptor binding update unused while pending | no |
| `descriptorBindingPartiallyBound` | Descriptor binding partially bound | no |
| `descriptorBindingVariableDescriptorCount` | Descriptor binding variable descriptor count | no |
| `runtimeDescriptorArray` | Runtime descriptor array | no |
| `samplerFilterMinmax` | Sampler filter minmax | no |
| `scalarBlockLayout` | Scalar block layout | yes |
| `imagelessFramebuffer` | Imageless framebuffer | yes |
| `uniformBufferStandardLayout` | Uniform buffer standard layout | yes |
| `shaderSubgroupExtendedTypes` | Shader subgroup extended types | yes |
| `separateDepthStencilLayouts` | Separate depth stencil layouts | yes |
| `hostQueryReset` | Host query reset | yes |
| `timelineSemaphore` | Timeline semaphore | yes |
| `bufferDeviceAddress` | Buffer device address | yes |
| `vulkanMemoryModel` | Vulkan memory model | yes |
| `vulkanMemoryModelDeviceScope` | Vulkan memory model device scope | yes |
| `vulkanMemoryModelAvailabilityVisibilityChains` | Vulkan memory model availability visibility chains | yes |
| `shaderOutputViewportIndex` | Shader output viewport index | no |
| `shaderOutputLayer` | Shader output layer | no |
| `subgroupBroadcastDynamicId` | Subgroup broadcast dynamic ID | yes |

### Extensions that became part of Vulkan 1.2

23 here, 19 in Raspberry Pi OS.

| Name | What it is | Raspberry Pi OS |
|---|---|---|
| `VK_EXT_descriptor_indexing` | Descriptor indexing | no |
| `VK_EXT_host_query_reset` | Host query reset | yes |
| `VK_EXT_sampler_filter_minmax` | Sampler filter minmax | no |
| `VK_EXT_scalar_block_layout` | Scalar block layout | yes |
| `VK_EXT_separate_stencil_usage` | Separate stencil usage | yes |
| `VK_EXT_shader_viewport_index_layer` | Shader viewport index layer | no |
| `VK_KHR_8bit_storage` | 8BIT storage | yes |
| `VK_KHR_buffer_device_address` | Buffer device address | yes |
| `VK_KHR_create_renderpass2` | Create renderpass2 | yes |
| `VK_KHR_depth_stencil_resolve` | Depth stencil resolve | yes |
| `VK_KHR_draw_indirect_count` | Draw indirect count | no |
| `VK_KHR_driver_properties` | Driver properties | yes |
| `VK_KHR_image_format_list` | Image format list | yes |
| `VK_KHR_imageless_framebuffer` | Imageless framebuffer | yes |
| `VK_KHR_sampler_mirror_clamp_to_edge` | Sampler mirror clamp to edge | yes |
| `VK_KHR_separate_depth_stencil_layouts` | Separate depth stencil layouts | yes |
| `VK_KHR_shader_float16_int8` | Shader float16 int8 | yes |
| `VK_KHR_shader_float_controls` | Shader float controls | yes |
| `VK_KHR_shader_subgroup_extended_types` | Shader subgroup extended types | yes |
| `VK_KHR_spirv_1_4` | SPIR-V 1 4 | yes |
| `VK_KHR_timeline_semaphore` | Timeline semaphore | yes |
| `VK_KHR_uniform_buffer_standard_layout` | Uniform buffer standard layout | yes |
| `VK_KHR_vulkan_memory_model` | Vulkan memory model | yes |

### Vulkan 1.3 features

15 here, 13 in Raspberry Pi OS.

| Name | What it is | Raspberry Pi OS |
|---|---|---|
| `robustImageAccess` | Robust image access | yes |
| `inlineUniformBlock` | Inline uniform block | yes |
| `descriptorBindingInlineUniformBlockUpdateAfterBind` | Descriptor binding inline uniform block update after bind | no |
| `pipelineCreationCacheControl` | Pipeline creation cache control | yes |
| `privateData` | Private data | yes |
| `shaderDemoteToHelperInvocation` | Shader demote to helper invocation | yes |
| `shaderTerminateInvocation` | Shader terminate invocation | yes |
| `subgroupSizeControl` | Subgroup size control | yes |
| `computeFullSubgroups` | Compute full subgroups | yes |
| `synchronization2` | Synchronization2 | yes |
| `textureCompressionASTC_HDR` | Texture compression ASTC_HDR | no |
| `shaderZeroInitializeWorkgroupMemory` | Shader zero initialize workgroup memory | yes |
| `dynamicRendering` | Dynamic rendering | yes |
| `shaderIntegerDotProduct` | Shader integer dot product | yes |
| `maintenance4` | Maintenance4 | yes |

### Extensions that became part of Vulkan 1.3

22 here, 21 in Raspberry Pi OS.

| Name | What it is | Raspberry Pi OS |
|---|---|---|
| `VK_EXT_4444_formats` | 4444 formats | yes |
| `VK_EXT_extended_dynamic_state` | Extended dynamic state | yes |
| `VK_EXT_extended_dynamic_state2` | Extended dynamic state2 | yes |
| `VK_EXT_image_robustness` | Image robustness | yes |
| `VK_EXT_inline_uniform_block` | Inline uniform block | yes |
| `VK_EXT_pipeline_creation_cache_control` | Pipeline creation cache control | yes |
| `VK_EXT_pipeline_creation_feedback` | Pipeline creation feedback | yes |
| `VK_EXT_private_data` | Private data | yes |
| `VK_EXT_shader_demote_to_helper_invocation` | Shader demote to helper invocation | yes |
| `VK_EXT_subgroup_size_control` | Subgroup size control | yes |
| `VK_EXT_texel_buffer_alignment` | Texel buffer alignment | yes |
| `VK_EXT_texture_compression_astc_hdr` | Texture compression ASTC HDR | no |
| `VK_EXT_tooling_info` | Tooling info | yes |
| `VK_KHR_copy_commands2` | Copy commands2 | yes |
| `VK_KHR_dynamic_rendering` | Dynamic rendering | yes |
| `VK_KHR_format_feature_flags2` | Format feature flags2 | yes |
| `VK_KHR_maintenance4` | Maintenance4 | yes |
| `VK_KHR_shader_integer_dot_product` | Shader integer dot product | yes |
| `VK_KHR_shader_non_semantic_info` | Shader non semantic info | yes |
| `VK_KHR_shader_terminate_invocation` | Shader terminate invocation | yes |
| `VK_KHR_synchronization2` | Synchronization2 | yes |
| `VK_KHR_zero_initialize_workgroup_memory` | Zero initialize workgroup memory | yes |

### Vulkan 1.4 features

17 here, 10 in Raspberry Pi OS.

| Name | What it is | Raspberry Pi OS |
|---|---|---|
| `globalPriorityQuery` | Global priority query | no |
| `shaderSubgroupRotate` | Shader subgroup rotate | yes |
| `shaderSubgroupRotateClustered` | Shader subgroup rotate clustered | yes |
| `shaderFloatControls2` | Shader float controls2 | no |
| `shaderExpectAssume` | Shader expect assume | yes |
| `rectangularLines` | Rectangular lines | yes |
| `bresenhamLines` | Bresenham lines | yes |
| `smoothLines` | Smooth lines | yes |
| `vertexAttributeInstanceRateDivisor` | Vertex attribute instance rate divisor | yes |
| `indexTypeUint8` | Index type uint8 | yes |
| `dynamicRenderingLocalRead` | Dynamic rendering local read. Has a known fault, see the Vulkan README | no |
| `maintenance5` | Maintenance5 | yes |
| `maintenance6` | Maintenance6 | no |
| `pipelineProtectedAccess` | Pipeline protected access | no |
| `pipelineRobustness` | Pipeline robustness | yes |
| `hostImageCopy` | Host image copy | no |
| `pushDescriptor` | Push descriptor | no |

### Extensions that became part of Vulkan 1.4

16 here, 8 in Raspberry Pi OS.

| Name | What it is | Raspberry Pi OS |
|---|---|---|
| `VK_EXT_host_image_copy` | Host image copy | no |
| `VK_EXT_pipeline_protected_access` | Pipeline protected access | no |
| `VK_EXT_pipeline_robustness` | Pipeline robustness | yes |
| `VK_KHR_dynamic_rendering_local_read` | Dynamic rendering local read. Has a known fault, see the Vulkan README | no |
| `VK_KHR_global_priority` | Global priority | no |
| `VK_KHR_index_type_uint8` | Index type uint8 | yes |
| `VK_KHR_line_rasterization` | Line rasterization | yes |
| `VK_KHR_load_store_op_none` | Load store op none | yes |
| `VK_KHR_maintenance5` | Maintenance5 | yes |
| `VK_KHR_maintenance6` | Maintenance6 | no |
| `VK_KHR_map_memory2` | Map memory2 | no |
| `VK_KHR_push_descriptor` | Push descriptor | no |
| `VK_KHR_shader_expect_assume` | Shader expect assume | yes |
| `VK_KHR_shader_float_controls2` | Shader float controls2 | no |
| `VK_KHR_shader_subgroup_rotate` | Shader subgroup rotate | yes |
| `VK_KHR_vertex_attribute_divisor` | Vertex attribute divisor | yes |

### Ray tracing extensions

5 here, 0 in Raspberry Pi OS.

| Name | What it is | Raspberry Pi OS |
|---|---|---|
| `VK_KHR_acceleration_structure` | Acceleration structure | no |
| `VK_KHR_deferred_host_operations` | Deferred host operations | no |
| `VK_KHR_ray_query` | Ray query | no |
| `VK_KHR_ray_tracing_maintenance1` | Ray tracing maintenance1 | no |
| `VK_KHR_ray_tracing_pipeline` | Ray tracing pipeline | no |

### Vulkan Video extensions

5 here, 0 in Raspberry Pi OS.

| Name | What it is | Raspberry Pi OS |
|---|---|---|
| `VK_KHR_video_decode_h265` | Video decode h265 | no |
| `VK_KHR_video_decode_queue` | Video decode queue | no |
| `VK_KHR_video_maintenance1` | Video maintenance1 | no |
| `VK_KHR_video_maintenance2` | Video maintenance2 | no |
| `VK_KHR_video_queue` | Video queue | no |

### Shaders and computing extensions

21 here, 4 in Raspberry Pi OS.

| Name | What it is | Raspberry Pi OS |
|---|---|---|
| `VK_AMD_shader_trinary_minmax` | Shader trinary minmax | no |
| `VK_EXT_shader_atomic_float` | Shader atomic float | no |
| `VK_EXT_shader_atomic_float2` | Shader atomic float2 | no |
| `VK_EXT_shader_long_vector` | Shader long vector | no |
| `VK_EXT_shader_module_identifier` | Shader module identifier | yes |
| `VK_EXT_shader_replicated_composites` | Shader replicated composites | no |
| `VK_EXT_shader_subgroup_ballot` | Shader subgroup ballot | no |
| `VK_EXT_shader_subgroup_vote` | Shader subgroup vote | no |
| `VK_EXT_shader_uniform_buffer_unsized_array` | Shader uniform buffer unsized array | no |
| `VK_GOOGLE_decorate_string` | Decorate string | no |
| `VK_GOOGLE_hlsl_functionality1` | Hlsl functionality1 | no |
| `VK_GOOGLE_user_type` | User type | no |
| `VK_KHR_compute_shader_derivatives` | Compute shader derivatives | no |
| `VK_KHR_cooperative_matrix` | Cooperative matrix | no |
| `VK_KHR_shader_clock` | Shader clock | no |
| `VK_KHR_shader_maximal_reconvergence` | Shader maximal reconvergence | yes |
| `VK_KHR_shader_quad_control` | Shader quad control | yes |
| `VK_KHR_shader_relaxed_extended_instruction` | Shader relaxed extended instruction | yes |
| `VK_KHR_shader_subgroup_uniform_control_flow` | Shader subgroup uniform control flow | no |
| `VK_KHR_shader_untyped_pointers` | Shader untyped pointers | no |
| `VK_NV_compute_shader_derivatives` | Compute shader derivatives | no |

### Drawing extensions

26 here, 13 in Raspberry Pi OS.

| Name | What it is | Raspberry Pi OS |
|---|---|---|
| `VK_AMD_draw_indirect_count` | Draw indirect count | no |
| `VK_ARM_rasterization_order_attachment_access` | Rasterization order attachment access | no |
| `VK_EXT_attachment_feedback_loop_dynamic_state` | Attachment feedback loop dynamic state | no |
| `VK_EXT_attachment_feedback_loop_layout` | Attachment feedback loop layout | yes |
| `VK_EXT_border_color_swizzle` | Border color swizzle | yes |
| `VK_EXT_conditional_rendering` | Conditional rendering | no |
| `VK_EXT_custom_border_color` | Custom border color | yes |
| `VK_EXT_depth_bias_control` | Depth bias control | no |
| `VK_EXT_depth_clamp_control` | Depth clamp control | no |
| `VK_EXT_depth_clamp_zero_one` | Depth clamp zero one | yes |
| `VK_EXT_depth_clip_control` | Depth clip control | yes |
| `VK_EXT_depth_clip_enable` | Depth clip enable | yes |
| `VK_EXT_extended_dynamic_state3` | Extended dynamic state3 | no |
| `VK_EXT_index_type_uint8` | Index type uint8 | yes |
| `VK_EXT_legacy_vertex_attributes` | Legacy vertex attributes | no |
| `VK_EXT_line_rasterization` | Line rasterization | yes |
| `VK_EXT_multi_draw` | Multi draw | yes |
| `VK_EXT_primitive_topology_list_restart` | Primitive topology list restart | yes |
| `VK_EXT_provoking_vertex` | Provoking vertex | yes |
| `VK_EXT_rasterization_order_attachment_access` | Rasterization order attachment access | no |
| `VK_EXT_vertex_attribute_divisor` | Vertex attribute divisor | yes |
| `VK_EXT_vertex_input_dynamic_state` | Vertex input dynamic state | no |
| `VK_KHR_depth_clamp_zero_one` | Depth clamp zero one | no |
| `VK_KHR_pipeline_binary` | Pipeline binary | no |
| `VK_KHR_pipeline_executable_properties` | Pipeline executable properties | yes |
| `VK_KHR_pipeline_library` | Pipeline library | no |

### Images, buffers and memory extensions

18 here, 6 in Raspberry Pi OS.

| Name | What it is | Raspberry Pi OS |
|---|---|---|
| `VK_EXT_buffer_device_address` | Buffer device address | no |
| `VK_EXT_device_memory_report` | Device memory report | no |
| `VK_EXT_external_memory_dma_buf` | External memory dma buf | yes |
| `VK_EXT_image_2d_view_of_3d` | Image 2D view of 3D. Has a known fault, see the Vulkan README | no |
| `VK_EXT_image_drm_format_modifier` | Image DRM format modifier | yes |
| `VK_EXT_image_sliced_view_of_3d` | Image sliced view of 3D. Has a known fault, see the Vulkan README | no |
| `VK_EXT_map_memory_placed` | Map memory placed | no |
| `VK_EXT_memory_budget` | Memory budget | yes |
| `VK_EXT_memory_priority` | Memory priority | no |
| `VK_EXT_nested_command_buffer` | Nested command buffer | no |
| `VK_EXT_pageable_device_local_memory` | Pageable device local memory | no |
| `VK_EXT_physical_device_drm` | Physical device DRM | yes |
| `VK_EXT_ycbcr_image_arrays` | YCBCR image arrays | no |
| `VK_EXT_zero_initialize_device_memory` | Zero initialize device memory | no |
| `VK_KHR_copy_memory_indirect` | Copy memory indirect | no |
| `VK_KHR_external_memory_fd` | External memory FD | yes |
| `VK_KHR_unified_image_layouts` | Unified image layouts | no |
| `VK_KHR_workgroup_memory_explicit_layout` | Workgroup memory explicit layout | yes |

### Windows and screens extensions

9 here, 9 in Raspberry Pi OS.

| Name | What it is | Raspberry Pi OS |
|---|---|---|
| `VK_EXT_swapchain_maintenance1` | Swapchain maintenance1 | yes |
| `VK_KHR_incremental_present` | Incremental present | yes |
| `VK_KHR_present_id` | Present ID | yes |
| `VK_KHR_present_id2` | Present id2 | yes |
| `VK_KHR_present_wait` | Present wait | yes |
| `VK_KHR_present_wait2` | Present wait2 | yes |
| `VK_KHR_swapchain` | Swapchain | yes |
| `VK_KHR_swapchain_maintenance1` | Swapchain maintenance1 | yes |
| `VK_KHR_swapchain_mutable_format` | Swapchain mutable format | yes |

### Everything else extensions

19 here, 10 in Raspberry Pi OS.

| Name | What it is | Raspberry Pi OS |
|---|---|---|
| `VK_EXT_calibrated_timestamps` | Calibrated timestamps | no |
| `VK_EXT_color_write_enable` | Color write enable | yes |
| `VK_EXT_debug_marker` | Debug marker | yes |
| `VK_EXT_global_priority` | Global priority | no |
| `VK_EXT_global_priority_query` | Global priority query | no |
| `VK_EXT_hdr_metadata` | HDR metadata | yes |
| `VK_EXT_load_store_op_none` | Load store op none | yes |
| `VK_EXT_mutable_descriptor_type` | Mutable descriptor type | no |
| `VK_EXT_queue_family_foreign` | Queue family foreign | yes |
| `VK_EXT_robustness2` | Robustness2 | yes |
| `VK_KHR_calibrated_timestamps` | Calibrated timestamps | no |
| `VK_KHR_external_fence_fd` | External fence FD | yes |
| `VK_KHR_external_semaphore_fd` | External semaphore FD | yes |
| `VK_KHR_maintenance10` | Maintenance10 | no |
| `VK_KHR_maintenance7` | Maintenance7 | no |
| `VK_KHR_maintenance8` | Maintenance8 | no |
| `VK_KHR_maintenance9` | Maintenance9 | no |
| `VK_KHR_performance_query` | Performance query | yes |
| `VK_KHR_robustness2` | Robustness2 | yes |

### Features that extensions add

103 here, 32 in Raspberry Pi OS.

| Name | What it is | Raspberry Pi OS |
|---|---|---|
| `accelerationStructure` | Acceleration structure | no |
| `attachmentFeedbackLoopDynamicState` | Attachment feedback loop dynamic state | no |
| `attachmentFeedbackLoopLayout` | Attachment feedback loop layout | yes |
| `borderColorSwizzle` | Border color swizzle | yes |
| `borderColorSwizzleFromImage` | Border color swizzle from image | yes |
| `colorWriteEnable` | Color write enable | yes |
| `computeDerivativeGroupLinear` | Compute derivative group linear | no |
| `computeDerivativeGroupQuads` | Compute derivative group quads | no |
| `conditionalRendering` | Conditional rendering | no |
| `cooperativeMatrix` | Cooperative matrix | no |
| `customBorderColors` | Custom border colors | yes |
| `depthBiasControl` | Depth bias control | no |
| `depthClampControl` | Depth clamp control | no |
| `depthClampZeroOne` | Depth clamp zero one | yes |
| `depthClipControl` | Depth clip control | yes |
| `depthClipEnable` | Depth clip enable | yes |
| `descriptorBindingAccelerationStructureUpdateAfterBind` | Descriptor binding acceleration structure update after bind | no |
| `deviceMemoryReport` | Device memory report | no |
| `extendedDynamicState` | Extended dynamic state | yes |
| `extendedDynamicState2` | Extended dynamic state2 | yes |
| `extendedDynamicState3ColorWriteMask` | Extended dynamic state3 color write mask | no |
| `extendedDynamicState3DepthClampEnable` | Extended dynamic state3 depth clamp enable | no |
| `extendedDynamicState3DepthClipEnable` | Extended dynamic state3 depth clip enable | no |
| `extendedDynamicState3DepthClipNegativeOneToOne` | Extended dynamic state3 depth clip negative one to one | no |
| `extendedDynamicState3PolygonMode` | Extended dynamic state3 polygon mode | no |
| `extendedDynamicState3ProvokingVertexMode` | Extended dynamic state3 provoking vertex mode | no |
| `extendedDynamicState3SampleMask` | Extended dynamic state3 sample mask | no |
| `formatA4B4G4R4` | Format A4 B4 G4 R4 | yes |
| `formatA4R4G4B4` | Format A4 R4 G4 B4 | yes |
| `image2DViewOf3D` | Image 2D view of 3D. Has a known fault, see the Vulkan README | no |
| `imageSlicedViewOf3D` | Image sliced view of 3D. Has a known fault, see the Vulkan README | no |
| `indirectMemoryCopy` | Indirect memory copy | no |
| `legacyVertexAttributes` | Legacy vertex attributes | no |
| `longVector` | Long vector | no |
| `maintenance10` | Maintenance10 | no |
| `maintenance7` | Maintenance7 | no |
| `maintenance8` | Maintenance8 | no |
| `maintenance9` | Maintenance9 | no |
| `memoryMapPlaced` | Memory map placed | no |
| `memoryPriority` | Memory priority | no |
| `memoryUnmapReserve` | Memory unmap reserve | no |
| `multiDraw` | Multi draw | yes |
| `mutableDescriptorType` | Mutable descriptor type | no |
| `nestedCommandBuffer` | Nested command buffer | no |
| `nestedCommandBufferRendering` | Nested command buffer rendering | no |
| `nestedCommandBufferSimultaneousUse` | Nested command buffer simultaneous use | no |
| `nullDescriptor` | Null descriptor | yes |
| `pageableDeviceLocalMemory` | Pageable device local memory | no |
| `performanceCounterQueryPools` | Performance counter query pools | yes |
| `pipelineBinaries` | Pipeline binaries | no |
| `pipelineExecutableInfo` | Pipeline executable info | yes |
| `presentId` | Present ID | yes |
| `presentId2` | Present id2 | yes |
| `presentWait` | Present wait | yes |
| `presentWait2` | Present wait2 | yes |
| `primitiveTopologyListRestart` | Primitive topology list restart | yes |
| `primitiveTopologyPatchListRestart` | Primitive topology patch list restart | no |
| `provokingVertexLast` | Provoking vertex last | yes |
| `rasterizationOrderColorAttachmentAccess` | Rasterization order color attachment access | no |
| `rasterizationOrderDepthAttachmentAccess` | Rasterization order depth attachment access | no |
| `rasterizationOrderStencilAttachmentAccess` | Rasterization order stencil attachment access | no |
| `rayQuery` | Ray query | no |
| `rayTracingMaintenance1` | Ray tracing maintenance1 | no |
| `rayTracingPipeline` | Ray tracing pipeline | no |
| `rayTracingPipelineShaderGroupHandleCaptureReplay` | Ray tracing pipeline shader group handle capture replay | no |
| `rayTracingPipelineTraceRaysIndirect` | Ray tracing pipeline trace rays indirect | no |
| `rayTracingPipelineTraceRaysIndirect2` | Ray tracing pipeline trace rays indirect2 | no |
| `rayTraversalPrimitiveCulling` | Ray traversal primitive culling | no |
| `robustBufferAccess2` | Robust buffer access2 | no |
| `robustImageAccess2` | Robust image access2 | yes |
| `sampler2DViewOf3D` | Sampler 2D view of 3D. Has a known fault, see the Vulkan README | no |
| `shaderBufferFloat32AtomicAdd` | Shader buffer float32 atomic add | no |
| `shaderBufferFloat32AtomicMinMax` | Shader buffer float32 atomic min max | no |
| `shaderBufferFloat32Atomics` | Shader buffer float32 atomics | no |
| `shaderDeviceClock` | Shader device clock | no |
| `shaderImageFloat32AtomicAdd` | Shader image float32 atomic add | no |
| `shaderImageFloat32AtomicMinMax` | Shader image float32 atomic min max | no |
| `shaderImageFloat32Atomics` | Shader image float32 atomics | no |
| `shaderMaximalReconvergence` | Shader maximal reconvergence | yes |
| `shaderModuleIdentifier` | Shader module identifier | yes |
| `shaderQuadControl` | Shader quad control | yes |
| `shaderRelaxedExtendedInstruction` | Shader relaxed extended instruction | yes |
| `shaderReplicatedComposites` | Shader replicated composites | no |
| `shaderSharedFloat32AtomicAdd` | Shader shared float32 atomic add | no |
| `shaderSharedFloat32AtomicMinMax` | Shader shared float32 atomic min max | no |
| `shaderSharedFloat32Atomics` | Shader shared float32 atomics | no |
| `shaderSubgroupClock` | Shader subgroup clock | no |
| `shaderSubgroupUniformControlFlow` | Shader subgroup uniform control flow | no |
| `shaderUniformBufferUnsizedArray` | Shader uniform buffer unsized array | no |
| `shaderUntypedPointers` | Shader untyped pointers | no |
| `swapchainMaintenance1` | Swapchain maintenance1 | yes |
| `texelBufferAlignment` | Texel buffer alignment | yes |
| `unifiedImageLayouts` | Unified image layouts | no |
| `unifiedImageLayoutsVideo` | Unified image layouts video | no |
| `vertexInputDynamicState` | Vertex input dynamic state | no |
| `videoMaintenance1` | Video maintenance1 | no |
| `videoMaintenance2` | Video maintenance2 | no |
| `workgroupMemoryExplicitLayout` | Workgroup memory explicit layout | yes |
| `workgroupMemoryExplicitLayout16BitAccess` | Workgroup memory explicit layout16 bit access | yes |
| `workgroupMemoryExplicitLayout8BitAccess` | Workgroup memory explicit layout8 bit access | yes |
| `workgroupMemoryExplicitLayoutScalarBlockLayout` | Workgroup memory explicit layout scalar block layout | no |
| `ycbcrImageArrays` | YCBCR image arrays | no |
| `zeroInitializeDeviceMemory` | Zero initialize device memory | no |

## OpenGL

Version 4.6 (Raspberry Pi OS: 3.1). In the OpenGL download.

Six limits are lower than OpenGL 4.6 asks for: a geometry shader can pass on 64 components instead of 128, a fragment shader can take 64 instead of 128, and the same goes for what the two tessellation shaders take and pass on.

### OpenGL 3.0

27 here, 27 in Raspberry Pi OS.

| Name | What it is | Raspberry Pi OS |
|---|---|---|
| glBindFragDataLocation, glGetFragDataLocation |  | yes |
| `GL_NV_conditional_render` | Conditional rendering | yes |
| `GL_ARB_map_buffer_range` | Map buffer subranges | yes |
| `GL_ARB_color_buffer_float` | Clamping controls | yes |
| `GL_ARB_texture_float` | Float textures, renderbuffers | yes |
| `GL_EXT_packed_float` | Packed float | yes |
| `GL_EXT_texture_shared_exponent` | Texture shared exponent | yes |
| `GL_ARB_depth_buffer_float` | Float depth buffers | yes |
| `GL_ARB_framebuffer_object` | Framebuffer objects | yes |
| `GL_ARB_half_float_pixel` | Half float pixel | yes |
| `GL_ARB_half_float_vertex` | Half float vertex | yes |
| `GL_EXT_texture_integer` | Texture integer | yes |
| `GL_EXT_texture_array` | Texture array | yes |
| `GL_EXT_draw_buffers2` | Per-buffer blend and masks | yes |
| `GL_EXT_texture_compression_rgtc` | Texture compression RGTC | yes |
| `GL_ARB_texture_rg` | Texture rg | yes |
| `GL_EXT_transform_feedback` | Transform feedback | yes |
| `GL_ARB_vertex_array_object` | Vertex array objects | yes |
| `GL_EXT_framebuffer_sRGB` | SRGB framebuffer format | yes |
| glClearBuffer commands |  | yes |
| glGetStringi command |  | yes |
| glTexParameterI, glGetTexParameterI commands |  | yes |
| glVertexAttribI commands |  | yes |
| Depth format cube textures |  | yes |
| GLX_ARB_create_context (GLX 1.4 is required) |  | yes |
| Multisample anti-aliasing |  | yes |
| 8 draw buffers |  | yes |

### OpenGL 3.1

9 here, 9 in Raspberry Pi OS.

| Name | What it is | Raspberry Pi OS |
|---|---|---|
| Forward compatible context support/deprecations |  | yes |
| `GL_ARB_draw_instanced` | Instanced drawing | yes |
| `GL_ARB_copy_buffer` | Buffer copying | yes |
| `GL_NV_primitive_restart` | Primitive restart | yes |
| 16 vertex texture image units |  | yes |
| Texture buffer objs |  | yes |
| `GL_ARB_texture_rectangle` | Rectangular textures | yes |
| `GL_ARB_uniform_buffer_object` | Uniform buffer objs | yes |
| `GL_EXT_texture_snorm` | Signed normalized textures | yes |

### OpenGL 3.2

11 here, 8 in Raspberry Pi OS.

| Name | What it is | Raspberry Pi OS |
|---|---|---|
| Core/compatibility profiles |  | no |
| Geometry shaders |  | no |
| `GL_ARB_vertex_array_bgra` | BGRA vertex order | yes |
| `GL_ARB_draw_elements_base_vertex` | Base vertex offset | yes |
| `GL_ARB_fragment_coord_conventions` | Frag shader coord | yes |
| `GL_ARB_provoking_vertex` | Provoking vertex | yes |
| `GL_ARB_seamless_cube_map` | Seamless cubemaps | no |
| `GL_ARB_texture_multisample` | Multisample textures | yes |
| `GL_ARB_depth_clamp` | Frag depth clamp | yes |
| `GL_ARB_sync` | Fence objects | yes |
| `GLX_ARB_create_context_profile` |  | yes |

### OpenGL 3.3

10 here, 10 in Raspberry Pi OS.

| Name | What it is | Raspberry Pi OS |
|---|---|---|
| `GL_ARB_blend_func_extended` | Blend func extended | yes |
| `GL_ARB_explicit_attrib_location` | Explicit attrib location | yes |
| `GL_ARB_occlusion_query2` | Occlusion query2 | yes |
| `GL_ARB_sampler_objects` | Sampler objects | yes |
| `GL_ARB_shader_bit_encoding` | Shader bit encoding | yes |
| `GL_ARB_texture_rgb10_a2ui` | Texture rgb10 a2ui | yes |
| `GL_ARB_texture_swizzle` | Texture swizzle | yes |
| `GL_ARB_timer_query` | Timer query | yes |
| `GL_ARB_instanced_arrays` | Instanced arrays | yes |
| `GL_ARB_vertex_type_2_10_10_10_rev` | Vertex type 2 10 10 10 rev | yes |

### OpenGL 4.0

25 here, 8 in Raspberry Pi OS.

| Name | What it is | Raspberry Pi OS |
|---|---|---|
| `GL_ARB_draw_buffers_blend` | Draw buffers blend | yes |
| `GL_ARB_draw_indirect` | Draw indirect | yes |
| `GL_ARB_gpu_shader5` | GPU shader5 | no |
| `GL_ARB_gpu_shader5` | GPU shader5: 'precise' qualifier | no |
| `GL_ARB_gpu_shader5` | GPU shader5: Dynamically uniform sampler array indices | no |
| `GL_ARB_gpu_shader5` | GPU shader5: Dynamically uniform UBO array indices | no |
| `GL_ARB_gpu_shader5` | GPU shader5: Implicit signed -> unsigned conversions | no |
| `GL_ARB_gpu_shader5` | GPU shader5: Fused multiply-add | no |
| `GL_ARB_gpu_shader5` | GPU shader5: Packing/bitfield/conversion functions | no |
| `GL_ARB_gpu_shader5` | GPU shader5: Enhanced textureGather | no |
| `GL_ARB_gpu_shader5` | GPU shader5: Geometry shader instancing | no |
| `GL_ARB_gpu_shader5` | GPU shader5: Geometry shader multiple streams | no |
| `GL_ARB_gpu_shader5` | GPU shader5: Enhanced per-sample shading | no |
| `GL_ARB_gpu_shader5` | GPU shader5: Interpolation functions | no |
| `GL_ARB_gpu_shader5` | GPU shader5: New overload resolution rules | no |
| `GL_ARB_gpu_shader_fp64` | GPU shader FP64 | no |
| `GL_ARB_sample_shading` | Sample shading | yes |
| `GL_ARB_shader_subroutine` | Shader subroutine | yes |
| `GL_ARB_tessellation_shader` | Tessellation shader | no |
| `GL_ARB_texture_buffer_object_rgb32` | Texture buffer object rgb32 | no |
| `GL_ARB_texture_cube_map_array` | Texture cube map array | yes |
| `GL_ARB_texture_gather` | Texture gather | yes |
| `GL_ARB_texture_query_lod` | Texture query LOD | yes |
| `GL_ARB_transform_feedback2` | Transform feedback2 | yes |
| `GL_ARB_transform_feedback3` | Transform feedback3 | no |

### OpenGL 4.1

6 here, 3 in Raspberry Pi OS.

| Name | What it is | Raspberry Pi OS |
|---|---|---|
| `GL_ARB_ES2_compatibility` | ES2 compatibility | yes |
| `GL_ARB_get_program_binary` | Get program binary | yes |
| `GL_ARB_separate_shader_objects` | Separate shader objects | yes |
| `GL_ARB_shader_precision` | Shader precision | no |
| `GL_ARB_vertex_attrib_64bit` | Vertex attrib 64BIT | no |
| `GL_ARB_viewport_array` | Viewport array | no |

### OpenGL 4.2

12 here, 10 in Raspberry Pi OS.

| Name | What it is | Raspberry Pi OS |
|---|---|---|
| `GL_ARB_texture_compression_bptc` | Texture compression BPTC | no |
| `GL_ARB_compressed_texture_pixel_storage` | Compressed texture pixel storage | yes |
| `GL_ARB_shader_atomic_counters` | Shader atomic counters | yes |
| `GL_ARB_texture_storage` | Texture storage | yes |
| `GL_ARB_transform_feedback_instanced` | Transform feedback instanced | yes |
| `GL_ARB_base_instance` | Base instance | yes |
| `GL_ARB_shader_image_load_store` | Shader image load store | no |
| `GL_ARB_conservative_depth` | Conservative depth | yes |
| `GL_ARB_shading_language_420pack` | Shading language 420pack | yes |
| `GL_ARB_shading_language_packing` | Shading language packing | yes |
| `GL_ARB_internalformat_query` | Internalformat query | yes |
| `GL_ARB_map_buffer_alignment` | Map buffer alignment | yes |

### OpenGL 4.3

22 here, 19 in Raspberry Pi OS.

| Name | What it is | Raspberry Pi OS |
|---|---|---|
| `GL_ARB_arrays_of_arrays` | Arrays of arrays | yes |
| `GL_ARB_ES3_compatibility` | ES3 compatibility | yes |
| `GL_ARB_clear_buffer_object` | Clear buffer object | yes |
| `GL_ARB_compute_shader` | Compute shader | no |
| `GL_ARB_copy_image` | Copy image | yes |
| `GL_KHR_debug` | Debug | yes |
| `GL_ARB_explicit_uniform_location` | Explicit uniform location | yes |
| `GL_ARB_fragment_layer_viewport` | Fragment layer viewport | no |
| `GL_ARB_framebuffer_no_attachments` | Framebuffer no attachments | yes |
| `GL_ARB_internalformat_query2` | Internalformat query2 | yes |
| `GL_ARB_invalidate_subdata` | Invalidate subdata | yes |
| `GL_ARB_multi_draw_indirect` | Multi draw indirect | yes |
| `GL_ARB_program_interface_query` | Program interface query | yes |
| `GL_ARB_robust_buffer_access_behavior` | Robust buffer access behavior | yes |
| `GL_ARB_shader_image_size` | Shader image size | no |
| `GL_ARB_shader_storage_buffer_object` | Shader storage buffer object | yes |
| `GL_ARB_stencil_texturing` | Stencil texturing | yes |
| `GL_ARB_texture_buffer_range` | Texture buffer range | yes |
| `GL_ARB_texture_query_levels` | Texture query levels | yes |
| `GL_ARB_texture_storage_multisample` | Texture storage multisample | yes |
| `GL_ARB_texture_view` | Texture view | yes |
| `GL_ARB_vertex_attrib_binding` | Vertex attrib binding | yes |

### OpenGL 4.4

15 here, 5 in Raspberry Pi OS.

| Name | What it is | Raspberry Pi OS |
|---|---|---|
| `GL_MAX_VERTEX_ATTRIB_STRIDE` |  | no |
| `GL_ARB_buffer_storage` | Buffer storage | yes |
| `GL_ARB_clear_texture` | Clear texture | yes |
| `GL_ARB_enhanced_layouts` | Enhanced layouts | no |
| `GL_ARB_enhanced_layouts` | Enhanced layouts: compile-time constant expressions | no |
| `GL_ARB_enhanced_layouts` | Enhanced layouts: explicit byte offsets for blocks | no |
| `GL_ARB_enhanced_layouts` | Enhanced layouts: forced alignment within blocks | no |
| `GL_ARB_enhanced_layouts` | Enhanced layouts: specified vec4-slot component numbers | no |
| `GL_ARB_enhanced_layouts` | Enhanced layouts: specified transform/feedback layout | no |
| `GL_ARB_enhanced_layouts` | Enhanced layouts: input/output block locations | no |
| `GL_ARB_multi_bind` | Multi bind | yes |
| `GL_ARB_query_buffer_object` | Query buffer object | no |
| `GL_ARB_texture_mirror_clamp_to_edge` | Texture mirror clamp to edge | yes |
| `GL_ARB_texture_stencil8` | Texture stencil8 | yes |
| `GL_ARB_vertex_type_10f_11f_11f_rev` | Vertex type 10f 11f 11f rev | no |

### OpenGL 4.5

12 here, 8 in Raspberry Pi OS.

| Name | What it is | Raspberry Pi OS |
|---|---|---|
| `GL_ARB_ES3_1_compatibility` | ES3 1 compatibility | no |
| `GL_ARB_clip_control` | Clip control | yes |
| `GL_ARB_conditional_render_inverted` | Conditional render inverted | yes |
| `GL_ARB_cull_distance` | Cull distance | no |
| `GL_ARB_derivative_control` | Derivative control | no |
| `GL_ARB_direct_state_access` | Direct state access | yes |
| `GL_ARB_get_texture_sub_image` | Get texture sub image | yes |
| `GL_ARB_shader_texture_image_samples` | Shader texture image samples | no |
| `GL_ARB_texture_barrier` | Texture barrier | yes |
| `GL_KHR_context_flush_control` | Context flush control | yes |
| `GL_KHR_robustness` | Robustness | yes |
| `GL_EXT_shader_integer_mix` | Shader integer mix | yes |

### OpenGL 4.6

11 here, 4 in Raspberry Pi OS.

| Name | What it is | Raspberry Pi OS |
|---|---|---|
| `GL_ARB_gl_spirv` | GL SPIR-V | no |
| `GL_ARB_indirect_parameters` | Indirect parameters | no |
| `GL_ARB_pipeline_statistics_query` | Pipeline statistics query | no |
| `GL_ARB_polygon_offset_clamp` | Polygon offset clamp | yes |
| `GL_ARB_shader_atomic_counter_ops` | Shader atomic counter ops | yes |
| `GL_ARB_shader_draw_parameters` | Shader draw parameters | no |
| `GL_ARB_shader_group_vote` | Shader group vote | no |
| `GL_ARB_spirv_extensions` | SPIR-V extensions | no |
| `GL_ARB_texture_filter_anisotropic` | Texture filter anisotropic | yes |
| `GL_ARB_transform_feedback_overflow_query` | Transform feedback overflow query | no |
| `GL_KHR_no_error` | No error | yes |

### More ARB extensions

46 here, 36 in Raspberry Pi OS.

| Name | What it is | Raspberry Pi OS |
|---|---|---|
| `GL_ARB_ES3_2_compatibility` | ES3 2 compatibility | no |
| `GL_ARB_compatibility` | Compatibility | yes |
| `GL_ARB_compute_variable_group_size` | Compute variable group size | no |
| `GL_ARB_debug_output` | Debug output | yes |
| `GL_ARB_depth_texture` | Depth texture | yes |
| `GL_ARB_draw_buffers` | Draw buffers | yes |
| `GL_ARB_fragment_program` | Fragment program | yes |
| `GL_ARB_fragment_program_shadow` | Fragment program shadow | yes |
| `GL_ARB_fragment_shader` | Fragment shader | yes |
| `GL_ARB_framebuffer_sRGB` | Framebuffer sRGB | yes |
| `GL_ARB_gpu_shader_int64` | GPU shader int64 | no |
| `GL_ARB_multisample` | Multisample | yes |
| `GL_ARB_multitexture` | Multitexture | yes |
| `GL_ARB_occlusion_query` | Occlusion query | yes |
| `GL_ARB_parallel_shader_compile` | Parallel shader compile | yes |
| `GL_ARB_pixel_buffer_object` | Pixel buffer object | yes |
| `GL_ARB_point_parameters` | Point parameters | yes |
| `GL_ARB_point_sprite` | Point sprite | yes |
| `GL_ARB_robustness` | Robustness | yes |
| `GL_ARB_seamless_cubemap_per_texture` | Seamless cubemap per texture | no |
| `GL_ARB_shader_ballot` | Shader ballot | no |
| `GL_ARB_shader_clock` | Shader clock | no |
| `GL_ARB_shader_objects` | Shader objects | yes |
| `GL_ARB_shader_stencil_export` | Shader stencil export | no |
| `GL_ARB_shader_texture_lod` | Shader texture LOD | yes |
| `GL_ARB_shader_viewport_layer_array` | Shader viewport layer array | no |
| `GL_ARB_shading_language_100` | Shading language 100 | yes |
| `GL_ARB_shading_language_include` | Shading language include | yes |
| `GL_ARB_shadow` | Shadow | yes |
| `GL_ARB_texture_border_clamp` | Texture border clamp | yes |
| `GL_ARB_texture_buffer_object` | Texture buffer object | no |
| `GL_ARB_texture_compression` | Texture compression | yes |
| `GL_ARB_texture_compression_rgtc` | Texture compression RGTC | yes |
| `GL_ARB_texture_cube_map` | Texture cube map | yes |
| `GL_ARB_texture_env_add` | Texture env add | yes |
| `GL_ARB_texture_env_combine` | Texture env combine | yes |
| `GL_ARB_texture_env_crossbar` | Texture env crossbar | yes |
| `GL_ARB_texture_env_dot3` | Texture env dot3 | yes |
| `GL_ARB_texture_filter_minmax` | Texture filter minmax | no |
| `GL_ARB_texture_mirrored_repeat` | Texture mirrored repeat | yes |
| `GL_ARB_texture_non_power_of_two` | Texture non power of two | yes |
| `GL_ARB_transpose_matrix` | Transpose matrix | yes |
| `GL_ARB_vertex_buffer_object` | Vertex buffer object | yes |
| `GL_ARB_vertex_program` | Vertex program | yes |
| `GL_ARB_vertex_shader` | Vertex shader | yes |
| `GL_ARB_window_pos` | Window pos | yes |

### More KHR extensions

8 here, 6 in Raspberry Pi OS.

| Name | What it is | Raspberry Pi OS |
|---|---|---|
| `GL_KHR_blend_equation_advanced` | Blend equation advanced | yes |
| `GL_KHR_blend_equation_advanced_coherent` | Blend equation advanced coherent | yes |
| `GL_KHR_parallel_shader_compile` | Parallel shader compile | yes |
| `GL_KHR_robust_buffer_access_behavior` | Robust buffer access behavior | yes |
| `GL_KHR_shader_subgroup` | Shader subgroup | no |
| `GL_KHR_texture_compression_astc_hdr` | Texture compression ASTC HDR | no |
| `GL_KHR_texture_compression_astc_ldr` | Texture compression ASTC LDR | yes |
| `GL_KHR_texture_compression_astc_sliced_3d` | Texture compression ASTC sliced 3D | yes |

### More EXT extensions

81 here, 59 in Raspberry Pi OS.

| Name | What it is | Raspberry Pi OS |
|---|---|---|
| `GL_EXT_EGL_image_storage` | EGL image storage | yes |
| `GL_EXT_EGL_image_storage_compression` | EGL image storage compression | yes |
| `GL_EXT_EGL_sync` | EGL sync | yes |
| `GL_EXT_abgr` | Abgr | yes |
| `GL_EXT_bgra` | BGRA | yes |
| `GL_EXT_blend_color` | Blend color | yes |
| `GL_EXT_blend_equation_separate` | Blend equation separate | yes |
| `GL_EXT_blend_func_separate` | Blend func separate | yes |
| `GL_EXT_blend_minmax` | Blend minmax | yes |
| `GL_EXT_blend_subtract` | Blend subtract | yes |
| `GL_EXT_compiled_vertex_array` | Compiled vertex array | yes |
| `GL_EXT_copy_texture` | Copy texture | yes |
| `GL_EXT_debug_label` | Debug label | yes |
| `GL_EXT_debug_marker` | Debug marker | no |
| `GL_EXT_demote_to_helper_invocation` | Demote to helper invocation | no |
| `GL_EXT_depth_bounds_test` | Depth bounds test | no |
| `GL_EXT_direct_state_access` | Direct state access | yes |
| `GL_EXT_draw_instanced` | Draw instanced | yes |
| `GL_EXT_draw_range_elements` | Draw range elements | yes |
| `GL_EXT_fog_coord` | Fog coord | yes |
| `GL_EXT_framebuffer_blit` | Framebuffer blit | yes |
| `GL_EXT_framebuffer_blit_layers` | Framebuffer blit layers | no |
| `GL_EXT_framebuffer_multisample` | Framebuffer multisample | yes |
| `GL_EXT_framebuffer_multisample_blit_scaled` | Framebuffer multisample blit scaled | yes |
| `GL_EXT_framebuffer_object` | Framebuffer object | yes |
| `GL_EXT_gpu_program_parameters` | GPU program parameters | yes |
| `GL_EXT_gpu_shader4` | GPU shader4 | yes |
| `GL_EXT_memory_object` | Memory object | no |
| `GL_EXT_memory_object_fd` | Memory object FD | no |
| `GL_EXT_multi_draw_arrays` | Multi draw arrays | yes |
| `GL_EXT_packed_depth_stencil` | Packed depth stencil | yes |
| `GL_EXT_packed_pixels` | Packed pixels | yes |
| `GL_EXT_pixel_buffer_object` | Pixel buffer object | yes |
| `GL_EXT_point_parameters` | Point parameters | yes |
| `GL_EXT_polygon_offset_clamp` | Polygon offset clamp | yes |
| `GL_EXT_provoking_vertex` | Provoking vertex | yes |
| `GL_EXT_rescale_normal` | Rescale normal | yes |
| `GL_EXT_secondary_color` | Secondary color | yes |
| `GL_EXT_semaphore` | Semaphore | no |
| `GL_EXT_semaphore_fd` | Semaphore FD | no |
| `GL_EXT_separate_specular_color` | Separate specular color | yes |
| `GL_EXT_shader_clock` | Shader clock | no |
| `GL_EXT_shader_framebuffer_fetch` | Shader framebuffer fetch | yes |
| `GL_EXT_shader_framebuffer_fetch_non_coherent` | Shader framebuffer fetch non coherent | yes |
| `GL_EXT_shader_image_load_formatted` | Shader image load formatted | no |
| `GL_EXT_shader_image_load_store` | Shader image load store | no |
| `GL_EXT_shader_samples_identical` | Shader samples identical | no |
| `GL_EXT_shadow_funcs` | Shadow funcs | yes |
| `GL_EXT_stencil_two_side` | Stencil two side | yes |
| `GL_EXT_stencil_wrap` | Stencil wrap | yes |
| `GL_EXT_subtexture` | Subtexture | yes |
| `GL_EXT_texture` | Texture | yes |
| `GL_EXT_texture3D` | Texture 3D | yes |
| `GL_EXT_texture_buffer_object` | Texture buffer object | no |
| `GL_EXT_texture_compression_astc_decode_mode` | Texture compression ASTC decode mode | no |
| `GL_EXT_texture_compression_dxt1` | Texture compression DXT1 | yes |
| `GL_EXT_texture_compression_latc` | Texture compression latc | no |
| `GL_EXT_texture_compression_s3tc` | Texture compression S3TC | yes |
| `GL_EXT_texture_cube_map` | Texture cube map | yes |
| `GL_EXT_texture_edge_clamp` | Texture edge clamp | yes |
| `GL_EXT_texture_env_add` | Texture env add | yes |
| `GL_EXT_texture_env_combine` | Texture env combine | yes |
| `GL_EXT_texture_env_dot3` | Texture env dot3 | yes |
| `GL_EXT_texture_filter_anisotropic` | Texture filter anisotropic | yes |
| `GL_EXT_texture_filter_minmax` | Texture filter minmax | no |
| `GL_EXT_texture_lod_bias` | Texture LOD bias | yes |
| `GL_EXT_texture_mirror_clamp` | Texture mirror clamp | no |
| `GL_EXT_texture_object` | Texture object | yes |
| `GL_EXT_texture_rectangle` | Texture rectangle | yes |
| `GL_EXT_texture_sRGB` | Texture sRGB | yes |
| `GL_EXT_texture_sRGB_R8` | Texture sRGB R8 | no |
| `GL_EXT_texture_sRGB_RG8` | Texture sRGB RG8 | no |
| `GL_EXT_texture_sRGB_decode` | Texture sRGB decode | yes |
| `GL_EXT_texture_shadow_lod` | Texture shadow LOD | no |
| `GL_EXT_texture_storage` | Texture storage | yes |
| `GL_EXT_texture_swizzle` | Texture swizzle | yes |
| `GL_EXT_timer_query` | Timer query | yes |
| `GL_EXT_vertex_array` | Vertex array | yes |
| `GL_EXT_vertex_array_bgra` | Vertex array BGRA | yes |
| `GL_EXT_vertex_attrib_64bit` | Vertex attrib 64BIT | no |
| `GL_EXT_window_rectangles` | Window rectangles | no |

### More NV extensions

19 here, 12 in Raspberry Pi OS.

| Name | What it is | Raspberry Pi OS |
|---|---|---|
| `GL_NV_ES1_1_compatibility` | Es1 1 compatibility | yes |
| `GL_NV_blend_equation_advanced` | Blend equation advanced | no |
| `GL_NV_blend_equation_advanced_coherent` | Blend equation advanced coherent | no |
| `GL_NV_blend_square` | Blend square | yes |
| `GL_NV_compute_shader_derivatives` | Compute shader derivatives | no |
| `GL_NV_copy_image` | Copy image | yes |
| `GL_NV_depth_clamp` | Depth clamp | yes |
| `GL_NV_fence` | Fence | no |
| `GL_NV_fog_distance` | Fog distance | yes |
| `GL_NV_half_float` | Half float | yes |
| `GL_NV_light_max_exponent` | Light max exponent | yes |
| `GL_NV_packed_depth_stencil` | Packed depth stencil | yes |
| `GL_NV_shader_atomic_float` | Shader atomic float | no |
| `GL_NV_texgen_reflection` | Texgen reflection | yes |
| `GL_NV_texture_barrier` | Texture barrier | yes |
| `GL_NV_texture_env_combine4` | Texture env combine4 | yes |
| `GL_NV_texture_rectangle` | Texture rectangle | yes |
| `GL_NV_timeline_semaphore` | Timeline semaphore | no |
| `GL_NV_viewport_swizzle` | Viewport swizzle | no |

### More AMD extensions

15 here, 6 in Raspberry Pi OS.

| Name | What it is | Raspberry Pi OS |
|---|---|---|
| `GL_AMD_conservative_depth` | Conservative depth | yes |
| `GL_AMD_depth_clamp_separate` | Depth clamp separate | no |
| `GL_AMD_draw_buffers_blend` | Draw buffers blend | yes |
| `GL_AMD_framebuffer_multisample_advanced` | Framebuffer multisample advanced | no |
| `GL_AMD_gpu_shader_half_float` | GPU shader half float | no |
| `GL_AMD_gpu_shader_int64` | GPU shader int64 | no |
| `GL_AMD_multi_draw_indirect` | Multi draw indirect | yes |
| `GL_AMD_performance_monitor` | Performance monitor | yes |
| `GL_AMD_query_buffer_object` | Query buffer object | no |
| `GL_AMD_seamless_cubemap_per_texture` | Seamless cubemap per texture | no |
| `GL_AMD_shader_stencil_export` | Shader stencil export | no |
| `GL_AMD_shader_trinary_minmax` | Shader trinary minmax | yes |
| `GL_AMD_texture_texture4` | Texture texture4 | yes |
| `GL_AMD_vertex_shader_layer` | Vertex shader layer | no |
| `GL_AMD_vertex_shader_viewport_index` | Vertex shader viewport index | no |

### More extensions from other vendors

40 here, 26 in Raspberry Pi OS.

| Name | What it is | Raspberry Pi OS |
|---|---|---|
| `GL_3DFX_texture_compression_FXT1` | Texture compression FXT1 | no |
| `GL_ANGLE_texture_compression_dxt3` | Texture compression DXT3 | yes |
| `GL_ANGLE_texture_compression_dxt5` | Texture compression DXT5 | yes |
| `GL_APPLE_packed_pixels` | Packed pixels | yes |
| `GL_ATI_blend_equation_separate` | Blend equation separate | yes |
| `GL_ATI_draw_buffers` | Draw buffers | yes |
| `GL_ATI_fragment_shader` | Fragment shader | yes |
| `GL_ATI_meminfo` | Meminfo | no |
| `GL_ATI_separate_stencil` | Separate stencil | yes |
| `GL_ATI_texture_compression_3dc` | Texture compression 3dc | yes |
| `GL_ATI_texture_env_combine3` | Texture env combine3 | yes |
| `GL_ATI_texture_float` | Texture float | yes |
| `GL_ATI_texture_mirror_once` | Texture mirror once | no |
| `GL_IBM_multimode_draw_arrays` | Multimode draw arrays | yes |
| `GL_IBM_rasterpos_clip` | Rasterpos clip | yes |
| `GL_IBM_texture_mirrored_repeat` | Texture mirrored repeat | yes |
| `GL_INGR_blend_func_separate` | Blend func separate | yes |
| `GL_INTEL_blackhole_render` | Blackhole render | no |
| `GL_INTEL_performance_query` | Performance query | no |
| `GL_INTEL_shader_atomic_float_minmax` | Shader atomic float minmax | no |
| `GL_INTEL_shader_integer_functions2` | Shader integer functions2 | no |
| `GL_MESA_framebuffer_flip_y` | Framebuffer flip y | no |
| `GL_MESA_pack_invert` | Pack invert | yes |
| `GL_MESA_program_binary_formats` | Program binary formats | no |
| `GL_MESA_shader_integer_functions` | Shader integer functions | yes |
| `GL_MESA_texture_const_bandwidth` | Texture const bandwidth | no |
| `GL_MESA_texture_signed_rgba` | Texture signed RGBA | yes |
| `GL_MESA_window_pos` | Window pos | yes |
| `GL_NVX_gpu_memory_info` | GPU memory info | no |
| `GL_OES_EGL_image` | EGL image | yes |
| `GL_OES_read_format` | Read format | yes |
| `GL_OVR_multiview` | Multiview | no |
| `GL_OVR_multiview2` | Multiview2 | no |
| `GL_OVR_multiview_multisampled_render_to_texture` | Multiview multisampled render to texture | no |
| `GL_S3_s3tc` | S3TC | yes |
| `GL_SGIS_generate_mipmap` | Generate mipmap | yes |
| `GL_SGIS_texture_border_clamp` | Texture border clamp | yes |
| `GL_SGIS_texture_edge_clamp` | Texture edge clamp | yes |
| `GL_SGIS_texture_lod` | Texture LOD | yes |
| `GL_SUN_multi_draw_arrays` | Multi draw arrays | yes |

## OpenGL ES

Versions 1.0 to 3.2 (Raspberry Pi OS: 2.0 to 3.1). In the OpenGL download.

### OpenGL ES 1.0 and 1.1

68 here, 0 in Raspberry Pi OS.

| Name | What it is | Raspberry Pi OS |
|---|---|---|
| Buffer objects, point sprites and sizes, multisample, mipmap generation |  | no |
| Fixed-function transform, lighting, fog, texture environment |  | no |
| Fixed-point entry points, matrix stacks, user clip planes |  | no |
| Paletted textures, draw_texture, framebuffer objects (OES core additions) |  | no |
| `GL_AMD_compressed_ATC_texture` | Compressed atc texture | no |
| `GL_APPLE_copy_texture_levels` | Copy texture levels | no |
| `GL_APPLE_framebuffer_multisample` | Framebuffer multisample | no |
| `GL_APPLE_sync` | Sync | no |
| `GL_APPLE_texture_2D_limited_npot` | Texture 2D limited npot | no |
| `GL_APPLE_texture_format_BGRA8888` | Texture format bgra8888 | no |
| `GL_APPLE_texture_max_level` | Texture max level | no |
| `GL_ARM_rgba8` | Rgba8 | no |
| `GL_EXT_blend_minmax` | Blend minmax | no |
| `GL_EXT_debug_marker` | Debug marker | no |
| `GL_EXT_discard_framebuffer` | Discard framebuffer | no |
| `GL_EXT_map_buffer_range` | Map buffer range | no |
| `GL_EXT_multi_draw_arrays` | Multi draw arrays | no |
| `GL_EXT_multisampled_render_to_texture` | Multisampled render to texture | no |
| `GL_EXT_read_format_bgra` | Read format BGRA | no |
| `GL_EXT_robustness` | Robustness | no |
| `GL_EXT_sRGB` | sRGB | no |
| `GL_EXT_texture_compression_dxt1` | Texture compression DXT1 | no |
| `GL_EXT_texture_filter_anisotropic` | Texture filter anisotropic | no |
| `GL_EXT_texture_format_BGRA8888` | Texture format bgra8888 | no |
| `GL_EXT_texture_lod_bias` | Texture LOD bias | no |
| `GL_EXT_texture_storage` | Texture storage | no |
| `GL_IMG_multisampled_render_to_texture` | Multisampled render to texture | no |
| `GL_IMG_read_format` | Read format | no |
| `GL_IMG_user_clip_plane` | User clip plane | no |
| `GL_KHR_debug` | Debug | no |
| `GL_NV_fence` | Fence | no |
| `GL_OES_EGL_image` | EGL image | no |
| `GL_OES_EGL_image_external` | EGL image external | no |
| `GL_OES_blend_equation_separate` | Blend equation separate | no |
| `GL_OES_blend_func_separate` | Blend func separate | no |
| `GL_OES_blend_subtract` | Blend subtract | no |
| `GL_OES_byte_coordinates` | Byte coordinates | no |
| `GL_OES_compressed_ETC1_RGB8_sub_texture` | Compressed etc1 rgb8 sub texture | no |
| `GL_OES_compressed_ETC1_RGB8_texture` | Compressed etc1 rgb8 texture | no |
| `GL_OES_compressed_paletted_texture` | Compressed paletted texture | no |
| `GL_OES_depth24` | Depth24 | no |
| `GL_OES_draw_texture` | Draw texture | no |
| `GL_OES_element_index_uint` | Element index uint | no |
| `GL_OES_fbo_render_mipmap` | Fbo render mipmap | no |
| `GL_OES_fixed_point` | Fixed point | no |
| `GL_OES_framebuffer_object` | Framebuffer object | no |
| `GL_OES_mapbuffer` | Mapbuffer | no |
| `GL_OES_matrix_get` | Matrix get | no |
| `GL_OES_packed_depth_stencil` | Packed depth stencil | no |
| `GL_OES_point_size_array` | Point size array | no |
| `GL_OES_point_sprite` | Point sprite | no |
| `GL_OES_query_matrix` | Query matrix | no |
| `GL_OES_read_format` | Read format | no |
| `GL_OES_required_internalformat` | Required internalformat | no |
| `GL_OES_rgb8_rgba8` | Rgb8 rgba8 | no |
| `GL_OES_single_precision` | Single precision | no |
| `GL_OES_stencil1` | Stencil1 | no |
| `GL_OES_stencil4` | Stencil4 | no |
| `GL_OES_stencil8` | Stencil8 | no |
| `GL_OES_stencil_wrap` | Stencil wrap | no |
| `GL_OES_surfaceless_context` | Surfaceless context | no |
| `GL_OES_texture_cube_map` | Texture cube map | no |
| `GL_OES_texture_env_crossbar` | Texture env crossbar | no |
| `GL_OES_texture_mirrored_repeat` | Texture mirrored repeat | no |
| `GL_OES_texture_npot` | Texture npot | no |
| `GL_OES_vertex_array_object` | Vertex array object | no |
| `GL_QCOM_tiled_rendering` | Tiled rendering | no |
| `GL_QCOM_writeonly_rendering` | Writeonly rendering | no |

### OpenGL ES 3.1

18 here, 18 in Raspberry Pi OS.

| Name | What it is | Raspberry Pi OS |
|---|---|---|
| `GL_ARB_arrays_of_arrays` | Arrays of arrays | yes |
| `GL_ARB_draw_indirect` | Draw indirect | yes |
| `GL_ARB_explicit_uniform_location` | Explicit uniform location | yes |
| `GL_ARB_framebuffer_no_attachments` | Framebuffer no attachments | yes |
| `GL_ARB_program_interface_query` | Program interface query | yes |
| `GL_ARB_shader_atomic_counters` | Shader atomic counters | yes |
| `GL_ARB_shader_image_load_store` | Shader image load store | yes |
| `GL_ARB_shader_image_size` | Shader image size | yes |
| `GL_ARB_shader_storage_buffer_object` | Shader storage buffer object | yes |
| `GL_ARB_shading_language_packing` | Shading language packing | yes |
| `GL_ARB_separate_shader_objects` | Separate shader objects | yes |
| `GL_ARB_stencil_texturing` | Stencil texturing | yes |
| GL_ARB_texture_multisample (Multisample textures) | Texture multisample (multisample textures) | yes |
| `GL_ARB_texture_storage_multisample` | Texture storage multisample | yes |
| `GL_ARB_vertex_attrib_binding` | Vertex attrib binding | yes |
| GS5 Enhanced textureGather | Enhanced textureGather | yes |
| GS5 Packing/bitfield/conversion functions | Packing/bitfield/conversion functions | yes |
| `GL_EXT_shader_integer_mix` | Shader integer mix | yes |

### OpenGL ES 3.2

22 here, 16 in Raspberry Pi OS.

| Name | What it is | Raspberry Pi OS |
|---|---|---|
| `GL_EXT_color_buffer_float` | Color buffer float | yes |
| `GL_KHR_blend_equation_advanced` | Blend equation advanced | yes |
| `GL_KHR_debug` | Debug | yes |
| `GL_KHR_robustness` | Robustness | yes |
| `GL_KHR_texture_compression_astc_ldr` | Texture compression ASTC LDR | yes |
| `GL_OES_copy_image` | Copy image | yes |
| `GL_OES_draw_buffers_indexed` | Draw buffers indexed | yes |
| `GL_OES_draw_elements_base_vertex` | Draw elements base vertex | yes |
| `GL_OES_geometry_shader` | Geometry shader | yes |
| `GL_OES_gpu_shader5` | GPU shader5 | no |
| `GL_OES_primitive_bounding_box` | Primitive bounding box | yes |
| `GL_OES_sample_shading` | Sample shading | no |
| `GL_OES_sample_variables` | Sample variables | no |
| `GL_OES_shader_image_atomic` | Shader image atomic | yes |
| `GL_OES_shader_io_blocks` | Shader IO blocks | yes |
| `GL_OES_shader_multisample_interpolation` | Shader multisample interpolation | no |
| `GL_OES_tessellation_shader` | Tessellation shader | no |
| `GL_OES_texture_border_clamp` | Texture border clamp | yes |
| `GL_OES_texture_buffer` | Texture buffer | no |
| `GL_OES_texture_cube_map_array` | Texture cube map array | yes |
| `GL_OES_texture_stencil8` | Texture stencil8 | yes |
| `GL_OES_texture_storage_multisample_2d_array` | Texture storage multisample 2D array | yes |

### KHR extensions

8 here, 7 in Raspberry Pi OS.

| Name | What it is | Raspberry Pi OS |
|---|---|---|
| `GL_KHR_blend_equation_advanced_coherent` | Blend equation advanced coherent | yes |
| `GL_KHR_context_flush_control` | Context flush control | yes |
| `GL_KHR_no_error` | No error | yes |
| `GL_KHR_parallel_shader_compile` | Parallel shader compile | yes |
| `GL_KHR_robust_buffer_access_behavior` | Robust buffer access behavior | yes |
| `GL_KHR_shader_subgroup` | Shader subgroup | yes |
| `GL_KHR_texture_compression_astc_hdr` | Texture compression ASTC HDR | no |
| `GL_KHR_texture_compression_astc_sliced_3d` | Texture compression ASTC sliced 3D | yes |

### OES extensions

37 here, 27 in Raspberry Pi OS.

| Name | What it is | Raspberry Pi OS |
|---|---|---|
| `GL_OES_EGL_image` | EGL image | yes |
| `GL_OES_EGL_image_external` | EGL image external | yes |
| `GL_OES_EGL_image_external_essl3` | EGL image external essl3 | yes |
| `GL_OES_EGL_sync` | EGL sync | yes |
| `GL_OES_compressed_ETC1_RGB8_sub_texture` | Compressed ETC1 RGB8 sub texture | no |
| `GL_OES_compressed_ETC1_RGB8_texture` | Compressed ETC1 RGB8 texture | yes |
| `GL_OES_compressed_paletted_texture` | Compressed paletted texture | no |
| `GL_OES_depth24` | Depth24 | yes |
| `GL_OES_depth_texture` | Depth texture | yes |
| `GL_OES_depth_texture_cube_map` | Depth texture cube map | yes |
| `GL_OES_element_index_uint` | Element index uint | yes |
| `GL_OES_fbo_render_mipmap` | Fbo render mipmap | yes |
| `GL_OES_fragment_precision_high` | Fragment precision high | no |
| `GL_OES_geometry_point_size` | Geometry point size | yes |
| `GL_OES_get_program_binary` | Get program binary | yes |
| `GL_OES_mapbuffer` | Mapbuffer | yes |
| `GL_OES_packed_depth_stencil` | Packed depth stencil | yes |
| `GL_OES_required_internalformat` | Required internalformat | yes |
| `GL_OES_rgb8_rgba8` | Rgb8 rgba8 | yes |
| `GL_OES_standard_derivatives` | Standard derivatives | yes |
| `GL_OES_stencil1` | Stencil1 | no |
| `GL_OES_stencil4` | Stencil4 | no |
| `GL_OES_stencil8` | Stencil8 | yes |
| `GL_OES_surfaceless_context` | Surfaceless context | yes |
| `GL_OES_tessellation_point_size` | Tessellation point size | no |
| `GL_OES_texture_3D` | Texture 3 d | yes |
| `GL_OES_texture_compression_astc` | Texture compression ASTC | no |
| `GL_OES_texture_float` | Texture float | yes |
| `GL_OES_texture_float_linear` | Texture float linear | no |
| `GL_OES_texture_half_float` | Texture half float | yes |
| `GL_OES_texture_half_float_linear` | Texture half float linear | yes |
| `GL_OES_texture_npot` | Texture npot | yes |
| `GL_OES_texture_view` | Texture view | yes |
| `GL_OES_vertex_array_object` | Vertex array object | yes |
| `GL_OES_vertex_half_float` | Vertex half float | yes |
| `GL_OES_vertex_type_10_10_10_2` | Vertex type 10 10 10 2 | no |
| `GL_OES_viewport_array` | Viewport array | no |

### EXT extensions

98 here, 60 in Raspberry Pi OS.

| Name | What it is | Raspberry Pi OS |
|---|---|---|
| `GL_EXT_EGL_image_storage` | EGL image storage | yes |
| `GL_EXT_EGL_image_storage_compression` | EGL image storage compression | yes |
| `GL_EXT_YUV_target` | YUV target | no |
| `GL_EXT_base_instance` | Base instance | yes |
| `GL_EXT_blend_func_extended` | Blend func extended | yes |
| `GL_EXT_blend_minmax` | Blend minmax | yes |
| `GL_EXT_buffer_storage` | Buffer storage | yes |
| `GL_EXT_clear_texture` | Clear texture | yes |
| `GL_EXT_clip_control` | Clip control | yes |
| `GL_EXT_clip_cull_distance` | Clip cull distance | no |
| `GL_EXT_color_buffer_half_float` | Color buffer half float | yes |
| `GL_EXT_compressed_ETC1_RGB8_sub_texture` | Compressed ETC1 RGB8 sub texture | yes |
| `GL_EXT_conservative_depth` | Conservative depth | yes |
| `GL_EXT_copy_image` | Copy image | yes |
| `GL_EXT_debug_label` | Debug label | yes |
| `GL_EXT_debug_marker` | Debug marker | no |
| `GL_EXT_demote_to_helper_invocation` | Demote to helper invocation | no |
| `GL_EXT_depth_clamp` | Depth clamp | yes |
| `GL_EXT_discard_framebuffer` | Discard framebuffer | yes |
| `GL_EXT_disjoint_timer_query` | Disjoint timer query | yes |
| `GL_EXT_draw_buffers` | Draw buffers | yes |
| `GL_EXT_draw_buffers_indexed` | Draw buffers indexed | yes |
| `GL_EXT_draw_elements_base_vertex` | Draw elements base vertex | yes |
| `GL_EXT_draw_instanced` | Draw instanced | yes |
| `GL_EXT_draw_transform_feedback` | Draw transform feedback | no |
| `GL_EXT_float_blend` | Float blend | yes |
| `GL_EXT_frag_depth` | Frag depth | yes |
| `GL_EXT_framebuffer_blit_layers` | Framebuffer blit layers | no |
| `GL_EXT_geometry_point_size` | Geometry point size | yes |
| `GL_EXT_geometry_shader` | Geometry shader | yes |
| `GL_EXT_gpu_shader5` | GPU shader5 | no |
| `GL_EXT_instanced_arrays` | Instanced arrays | yes |
| `GL_EXT_map_buffer_range` | Map buffer range | yes |
| `GL_EXT_memory_object` | Memory object | no |
| `GL_EXT_memory_object_fd` | Memory object FD | no |
| `GL_EXT_multi_draw_arrays` | Multi draw arrays | yes |
| `GL_EXT_multi_draw_indirect` | Multi draw indirect | yes |
| `GL_EXT_multisampled_compatibility` | Multisampled compatibility | no |
| `GL_EXT_multisampled_render_to_texture` | Multisampled render to texture | no |
| `GL_EXT_multisampled_render_to_texture2` | Multisampled render to texture2 | no |
| `GL_EXT_multiview_tessellation_geometry_shader` | Multiview tessellation geometry shader | no |
| `GL_EXT_multiview_texture_multisample` | Multiview texture multisample | no |
| `GL_EXT_multiview_timer_query` | Multiview timer query | no |
| `GL_EXT_occlusion_query_boolean` | Occlusion query boolean | yes |
| `GL_EXT_polygon_offset_clamp` | Polygon offset clamp | yes |
| `GL_EXT_primitive_bounding_box` | Primitive bounding box | yes |
| `GL_EXT_pvrtc_sRGB` | Pvrtc sRGB | no |
| `GL_EXT_read_format_bgra` | Read format BGRA | yes |
| `GL_EXT_render_snorm` | Render snorm | no |
| `GL_EXT_robustness` | Robustness | yes |
| `GL_EXT_sRGB` | sRGB | yes |
| `GL_EXT_sRGB_write_control` | sRGB write control | yes |
| `GL_EXT_semaphore` | Semaphore | no |
| `GL_EXT_semaphore_fd` | Semaphore FD | no |
| `GL_EXT_separate_depth_stencil` | Separate depth stencil | no |
| `GL_EXT_separate_shader_objects` | Separate shader objects | yes |
| `GL_EXT_shader_clock` | Shader clock | no |
| `GL_EXT_shader_framebuffer_fetch` | Shader framebuffer fetch | yes |
| `GL_EXT_shader_framebuffer_fetch_non_coherent` | Shader framebuffer fetch non coherent | yes |
| `GL_EXT_shader_group_vote` | Shader group vote | no |
| `GL_EXT_shader_implicit_conversions` | Shader implicit conversions | yes |
| `GL_EXT_shader_integer_mix` | Shader integer mix | yes |
| `GL_EXT_shader_io_blocks` | Shader IO blocks | yes |
| `GL_EXT_shader_non_constant_global_initializers` | Shader non constant global initializers | no |
| `GL_EXT_shader_pixel_local_storage` | Shader pixel local storage | no |
| `GL_EXT_shader_samples_identical` | Shader samples identical | no |
| `GL_EXT_shader_texture_lod` | Shader texture LOD | no |
| `GL_EXT_shader_texture_samples` | Shader texture samples | no |
| `GL_EXT_shadow_samplers` | Shadow samplers | yes |
| `GL_EXT_tessellation_point_size` | Tessellation point size | no |
| `GL_EXT_tessellation_shader` | Tessellation shader | no |
| `GL_EXT_texture_border_clamp` | Texture border clamp | yes |
| `GL_EXT_texture_buffer` | Texture buffer | no |
| `GL_EXT_texture_compression_astc_decode_mode` | Texture compression ASTC decode mode | no |
| `GL_EXT_texture_compression_bptc` | Texture compression BPTC | no |
| `GL_EXT_texture_compression_dxt1` | Texture compression DXT1 | yes |
| `GL_EXT_texture_compression_rgtc` | Texture compression RGTC | yes |
| `GL_EXT_texture_compression_s3tc` | Texture compression S3TC | yes |
| `GL_EXT_texture_compression_s3tc_srgb` | Texture compression S3TC sRGB | yes |
| `GL_EXT_texture_cube_map_array` | Texture cube map array | yes |
| `GL_EXT_texture_filter_anisotropic` | Texture filter anisotropic | yes |
| `GL_EXT_texture_filter_minmax` | Texture filter minmax | no |
| `GL_EXT_texture_format_BGRA8888` | Texture format BGRA8888 | yes |
| `GL_EXT_texture_format_sRGB_override` | Texture format sRGB override | no |
| `GL_EXT_texture_mirror_clamp_to_edge` | Texture mirror clamp to edge | yes |
| `GL_EXT_texture_norm16` | Texture norm16 | yes |
| `GL_EXT_texture_query_lod` | Texture query LOD | yes |
| `GL_EXT_texture_rg` | Texture rg | yes |
| `GL_EXT_texture_sRGB_R8` | Texture sRGB R8 | no |
| `GL_EXT_texture_sRGB_RG8` | Texture sRGB RG8 | no |
| `GL_EXT_texture_sRGB_decode` | Texture sRGB decode | yes |
| `GL_EXT_texture_shadow_lod` | Texture shadow LOD | no |
| `GL_EXT_texture_storage` | Texture storage | yes |
| `GL_EXT_texture_storage_compression` | Texture storage compression | yes |
| `GL_EXT_texture_type_2_10_10_10_REV` | Texture type 2 10 10 10 REV | yes |
| `GL_EXT_texture_view` | Texture view | yes |
| `GL_EXT_unpack_subimage` | Unpack subimage | yes |
| `GL_EXT_window_rectangles` | Window rectangles | no |

### Extensions from other vendors

80 here, 23 in Raspberry Pi OS.

| Name | What it is | Raspberry Pi OS |
|---|---|---|
| `GL_AMD_compressed_3DC_texture` | Compressed 3 DC texture | no |
| `GL_AMD_compressed_ATC_texture` | Compressed ATC texture | no |
| `GL_AMD_framebuffer_multisample_advanced` | Framebuffer multisample advanced | no |
| `GL_AMD_performance_monitor` | Performance monitor | yes |
| `GL_ANDROID_extension_pack_es31a` | Extension pack es31a | no |
| `GL_ANGLE_depth_texture` | Depth texture | no |
| `GL_ANGLE_framebuffer_blit` | Framebuffer blit | no |
| `GL_ANGLE_framebuffer_multisample` | Framebuffer multisample | no |
| `GL_ANGLE_instanced_arrays` | Instanced arrays | no |
| `GL_ANGLE_pack_reverse_row_order` | Pack reverse row order | yes |
| `GL_ANGLE_texture_compression_dxt3` | Texture compression DXT3 | yes |
| `GL_ANGLE_texture_compression_dxt5` | Texture compression DXT5 | yes |
| `GL_ANGLE_texture_usage` | Texture usage | no |
| `GL_APPLE_clip_distance` | Clip distance | no |
| `GL_APPLE_copy_texture_levels` | Copy texture levels | no |
| `GL_APPLE_framebuffer_multisample` | Framebuffer multisample | no |
| `GL_APPLE_sync` | Sync | yes |
| `GL_APPLE_texture_format_BGRA8888` | Texture format BGRA8888 | no |
| `GL_APPLE_texture_max_level` | Texture max level | yes |
| `GL_APPLE_texture_packed_float` | Texture packed float | no |
| `GL_ARM_rgba8` | Rgba8 | no |
| `GL_ARM_shader_framebuffer_fetch` | Shader framebuffer fetch | no |
| `GL_IMG_multisampled_render_to_texture` | Multisampled render to texture | no |
| `GL_IMG_read_format` | Read format | no |
| `GL_IMG_texture_compression_pvrtc` | Texture compression pvrtc | no |
| `GL_IMG_texture_compression_pvrtc2` | Texture compression pvrtc2 | no |
| `GL_IMG_texture_filter_cubic` | Texture filter cubic | no |
| `GL_INTEL_blackhole_render` | Blackhole render | no |
| `GL_INTEL_performance_query` | Performance query | no |
| `GL_MESA_bgra` | BGRA | yes |
| `GL_MESA_framebuffer_flip_y` | Framebuffer flip y | yes |
| `GL_MESA_program_binary_formats` | Program binary formats | no |
| `GL_MESA_sampler_objects` | Sampler objects | yes |
| `GL_MESA_shader_integer_functions` | Shader integer functions | yes |
| `GL_MESA_texture_const_bandwidth` | Texture const bandwidth | no |
| `GL_NV_blend_equation_advanced` | Blend equation advanced | no |
| `GL_NV_blend_equation_advanced_coherent` | Blend equation advanced coherent | no |
| `GL_NV_compute_shader_derivatives` | Compute shader derivatives | no |
| `GL_NV_conditional_render` | Conditional render | yes |
| `GL_NV_copy_buffer` | Copy buffer | no |
| `GL_NV_draw_buffers` | Draw buffers | yes |
| `GL_NV_draw_instanced` | Draw instanced | no |
| `GL_NV_explicit_attrib_location` | Explicit attrib location | no |
| `GL_NV_fbo_color_attachments` | Fbo color attachments | yes |
| `GL_NV_fence` | Fence | no |
| `GL_NV_framebuffer_blit` | Framebuffer blit | no |
| `GL_NV_framebuffer_multisample` | Framebuffer multisample | no |
| `GL_NV_generate_mipmap_sRGB` | Generate mipmap sRGB | yes |
| `GL_NV_image_formats` | Image formats | yes |
| `GL_NV_instanced_arrays` | Instanced arrays | no |
| `GL_NV_internalformat_sample_query` | Internalformat sample query | no |
| `GL_NV_non_square_matrices` | Non square matrices | no |
| `GL_NV_pack_subimage` | Pack subimage | yes |
| `GL_NV_pixel_buffer_object` | Pixel buffer object | yes |
| `GL_NV_polygon_mode` | Polygon mode | no |
| `GL_NV_read_buffer` | Read buffer | yes |
| `GL_NV_read_depth` | Read depth | yes |
| `GL_NV_read_depth_stencil` | Read depth stencil | yes |
| `GL_NV_read_stencil` | Read stencil | yes |
| `GL_NV_sRGB_formats` | sRGB formats | no |
| `GL_NV_shader_noperspective_interpolation` | Shader noperspective interpolation | yes |
| `GL_NV_shadow_samplers_array` | Shadow samplers array | no |
| `GL_NV_shadow_samplers_cube` | Shadow samplers cube | no |
| `GL_NV_texture_array` | Texture array | no |
| `GL_NV_texture_barrier` | Texture barrier | yes |
| `GL_NV_texture_border_clamp` | Texture border clamp | no |
| `GL_NV_texture_npot_2D_mipmap` | Texture npot 2 d mipmap | no |
| `GL_NV_timeline_semaphore` | Timeline semaphore | no |
| `GL_NV_viewport_array` | Viewport array | no |
| `GL_NV_viewport_swizzle` | Viewport swizzle | no |
| `GL_OVR_multiview` | Multiview | no |
| `GL_OVR_multiview2` | Multiview2 | no |
| `GL_OVR_multiview_multisampled_render_to_texture` | Multiview multisampled render to texture | no |
| `GL_QCOM_alpha_test` | Alpha test | no |
| `GL_QCOM_binning_control` | Binning control | no |
| `GL_QCOM_render_sRGB_R8_RG8` | Render sRGB R8 RG8 | no |
| `GL_QCOM_shader_framebuffer_fetch_noncoherent` | Shader framebuffer fetch noncoherent | no |
| `GL_QCOM_texture_lod_bias` | Texture LOD bias | no |
| `GL_QCOM_tiled_rendering` | Tiled rendering | no |
| `GL_QCOM_writeonly_rendering` | Writeonly rendering | no |

## EGL

Version 1.5, as in Raspberry Pi OS. In the OpenGL download. Which of these a program gets also depends on where it draws: some exist only in a Wayland or an X11 window, or without a window. `EGL_KHR_cl_event2` is there only in a program that also has OpenCL loaded.

### EGL 1.5 extensions

94 here, 62 in Raspberry Pi OS.

| Name | What it is | Raspberry Pi OS |
|---|---|---|
| `EGL_ANDROID_blob_cache` | Blob cache | yes |
| `EGL_ANDROID_native_fence_sync` | Native fence sync | yes |
| `EGL_ANGLE_sync_control_rate` | Sync control rate | yes |
| `EGL_ANGLE_window_fixed_size` | Window fixed size | no |
| `EGL_ARM_image_format` | Image format | no |
| `EGL_ARM_pixmap_multisample_discard` | Pixmap multisample discard | no |
| `EGL_EXT_bind_to_front` | Bind to front | no |
| `EGL_EXT_buffer_age` | Buffer age | yes |
| `EGL_EXT_client_extensions` | Client extensions | yes |
| `EGL_EXT_client_sync` | Client sync | no |
| `EGL_EXT_config_select_group` | Config select group | yes |
| `EGL_EXT_create_context_robustness` | Create context robustness | yes |
| `EGL_EXT_device_base` | Device base | yes |
| `EGL_EXT_device_drm` | Device DRM | yes |
| `EGL_EXT_device_drm_render_node` | Device DRM render node | yes |
| `EGL_EXT_device_enumeration` | Device enumeration | yes |
| `EGL_EXT_device_persistent_id` | Device persistent ID | yes |
| `EGL_EXT_device_query` | Device query | yes |
| `EGL_EXT_device_query_name` | Device query name | yes |
| `EGL_EXT_device_type` | Device type | no |
| `EGL_EXT_explicit_device` | Explicit device | yes |
| `EGL_EXT_gl_colorspace_bt2020_hlg` | GL colorspace bt2020 HLG | no |
| `EGL_EXT_gl_colorspace_bt2020_linear` | GL colorspace bt2020 linear | no |
| `EGL_EXT_gl_colorspace_bt2020_pq` | GL colorspace bt2020 PQ | no |
| `EGL_EXT_gl_colorspace_display_p3` | GL colorspace display p3 | no |
| `EGL_EXT_gl_colorspace_display_p3_linear` | GL colorspace display p3 linear | no |
| `EGL_EXT_gl_colorspace_display_p3_passthrough` | GL colorspace display p3 passthrough | no |
| `EGL_EXT_gl_colorspace_scrgb` | GL colorspace scrgb | no |
| `EGL_EXT_gl_colorspace_scrgb_linear` | GL colorspace scrgb linear | no |
| `EGL_EXT_image_dma_buf_import` | Image dma buf import | yes |
| `EGL_EXT_image_dma_buf_import_modifiers` | Image dma buf import modifiers | yes |
| `EGL_EXT_image_gl_colorspace` | Image GL colorspace | no |
| `EGL_EXT_pixel_format_float` | Pixel format float | yes |
| `EGL_EXT_platform_base` | Platform base | yes |
| `EGL_EXT_platform_device` | Platform device | yes |
| `EGL_EXT_platform_wayland` | Platform wayland | yes |
| `EGL_EXT_platform_x11` | Platform x11 | yes |
| `EGL_EXT_platform_xcb` | Platform xcb | yes |
| `EGL_EXT_present_opaque` | Present opaque | yes |
| `EGL_EXT_query_reset_notification_strategy` | Query reset notification strategy | yes |
| `EGL_EXT_surface_CTA861_3_metadata` | Surface CTA861 3 metadata | no |
| `EGL_EXT_surface_SMPTE2086_metadata` | Surface SMPTE2086 metadata | no |
| `EGL_EXT_surface_compression` | Surface compression | yes |
| `EGL_EXT_swap_buffers_with_damage` | Swap buffers with damage | yes |
| `EGL_EXT_swap_tearing_hint` | Swap tearing hint | no |
| `EGL_EXT_sync_reuse` | Sync reuse | no |
| `EGL_IMG_context_priority` | Context priority | no |
| `EGL_KHR_cl_event2` | Cl event2 | yes |
| `EGL_KHR_client_get_all_proc_addresses` | Client get all proc addresses | yes |
| `EGL_KHR_config_attribs` | Config attribs | yes |
| `EGL_KHR_context_flush_control` | Context flush control | yes |
| `EGL_KHR_create_context` | Create context | yes |
| `EGL_KHR_create_context_no_error` | Create context no error | yes |
| `EGL_KHR_debug` | Debug | yes |
| `EGL_KHR_fence_sync` | Fence sync | yes |
| `EGL_KHR_get_all_proc_addresses` | Get all proc addresses | yes |
| `EGL_KHR_gl_colorspace` | GL colorspace | yes |
| `EGL_KHR_gl_renderbuffer_image` | GL renderbuffer image | yes |
| `EGL_KHR_gl_texture_2D_image` | GL texture 2 d image | yes |
| `EGL_KHR_gl_texture_3D_image` | GL texture 3 d image | yes |
| `EGL_KHR_gl_texture_cubemap_image` | GL texture cubemap image | yes |
| `EGL_KHR_image` | Image | yes |
| `EGL_KHR_image_base` | Image base | yes |
| `EGL_KHR_image_pixmap` | Image pixmap | yes |
| `EGL_KHR_lock_surface` | Lock surface | no |
| `EGL_KHR_lock_surface2` | Lock surface 2 | no |
| `EGL_KHR_lock_surface3` | Lock surface 3 | no |
| `EGL_KHR_no_config_context` | No config context | yes |
| `EGL_KHR_partial_update` | Partial update | no |
| `EGL_KHR_platform_gbm` | Platform gbm | yes |
| `EGL_KHR_platform_wayland` | Platform wayland | yes |
| `EGL_KHR_platform_x11` | Platform x11 | yes |
| `EGL_KHR_reusable_sync` | Reusable sync | yes |
| `EGL_KHR_surfaceless_context` | Surfaceless context | yes |
| `EGL_KHR_swap_buffers_with_damage` | Swap buffers with damage | yes |
| `EGL_KHR_wait_sync` | Wait sync | yes |
| `EGL_MESA_configless_context` | Configless context | yes |
| `EGL_MESA_gl_interop` | GL interop | yes |
| `EGL_MESA_image_dma_buf_export` | Image dma buf export | yes |
| `EGL_MESA_platform_gbm` | Platform gbm | yes |
| `EGL_MESA_platform_surfaceless` | Platform surfaceless | yes |
| `EGL_MESA_query_driver` | Query driver | yes |
| `EGL_MESA_x11_native_visual_id` | X11 native visual ID | yes |
| `EGL_NOK_swap_region` | Swap region | no |
| `EGL_NOK_swap_region2` | Swap region 2 | no |
| `EGL_NOK_texture_from_pixmap` | Texture from pixmap | yes |
| `EGL_NV_native_query` | Native query | no |
| `EGL_NV_post_sub_buffer` | Post sub buffer | no |
| `EGL_NV_quadruple_buffer` | Quadruple buffer | no |
| `EGL_NV_sync` | Sync | no |
| `EGL_NV_system_time` | System time | no |
| `EGL_NV_triple_buffer` | Triple buffer | no |
| `EGL_WL_bind_wayland_display` | Bind wayland display | yes |
| `EGL_WL_create_wayland_buffer_from_image` | Create wayland buffer from image | yes |

## OpenCL

Version 3.1 (Raspberry Pi OS: 3.0, in an extra package that has to be switched on by hand; the column shows that package). In the OpenCL download.

### OpenCL C 3 language features

16 here, 2 in Raspberry Pi OS.

| Name | What it is | Raspberry Pi OS |
|---|---|---|
| `__opencl_c_fp64` | FP64 | no |
| `__opencl_c_int64` | Int64 | no |
| `__opencl_c_subgroups` | Subgroups | no |
| `__opencl_c_pipes` | Pipes | no |
| `__opencl_c_device_enqueue` | Device enqueue | no |
| `__opencl_c_generic_address_space` | Generic address space | no |
| `__opencl_c_program_scope_global_variables` | Program scope global variables | no |
| `__opencl_c_work_group_collective_functions` | Work group collective functions | no |
| `__opencl_c_images` | Images | no |
| `__opencl_c_read_write_images` | Read write images | no |
| `__opencl_c_atomic_order_acq_rel` | Atomic order acq rel | no |
| `__opencl_c_atomic_order_seq_cst` | Atomic order seq cst | no |
| `__opencl_c_atomic_scope_device` | Atomic scope device | no |
| `__opencl_c_3d_image_writes` | 3D image writes | no |
| `__opencl_c_integer_dot_product_input_4x8bit` | Integer dot product input 4x8bit | yes |
| `__opencl_c_integer_dot_product_input_4x8bit_packed` | Integer dot product input 4x8bit packed | yes |

### OpenCL 3.1 extensions

62 here, 17 in Raspberry Pi OS.

| Name | What it is | Raspberry Pi OS |
|---|---|---|
| `cl_khr_icd` | Loader support | yes |
| `cl_khr_byte_addressable_store` | Byte addressable store | yes |
| `cl_khr_il_program` | Il program | yes |
| `cl_khr_spirv_no_integer_wrap_decoration` | SPIR-V no integer wrap decoration | yes |
| `cl_khr_expect_assume` | Expect assume | yes |
| `cl_khr_spirv_extended_debug_info` | SPIR-V extended debug info | no |
| `cl_khr_kernel_clock` | Kernel clock | no |
| `cl_khr_fp16` | FP16 | no |
| `cl_khr_fp64` | FP64 | no |
| `cl_khr_global_int32_base_atomics` | Global int32 base atomics | yes |
| `cl_khr_global_int32_extended_atomics` | Global int32 extended atomics | yes |
| `cl_khr_local_int32_base_atomics` | Local int32 base atomics | yes |
| `cl_khr_local_int32_extended_atomics` | Local int32 extended atomics | yes |
| `cl_khr_int64_base_atomics` | Int64 base atomics | no |
| `cl_khr_int64_extended_atomics` | Int64 extended atomics | no |
| `cl_khr_subgroups` | Subgroups | no |
| `cl_khr_subgroup_ballot` | Subgroup ballot | no |
| `cl_khr_subgroup_clustered_reduce` | Subgroup clustered reduce | no |
| `cl_khr_subgroup_extended_types` | Subgroup extended types | no |
| `cl_khr_subgroup_non_uniform_arithmetic` | Subgroup non uniform arithmetic | no |
| `cl_khr_subgroup_non_uniform_vote` | Subgroup non uniform vote | no |
| `cl_khr_subgroup_rotate` | Subgroup rotate | no |
| `cl_khr_subgroup_shuffle` | Subgroup shuffle | no |
| `cl_khr_subgroup_shuffle_relative` | Subgroup shuffle relative | no |
| `cl_khr_work_group_uniform_arithmetic` | Work group uniform arithmetic | no |
| `cl_khr_srgb_image_writes` | sRGB image writes | no |
| `cl_khr_image2d_from_buffer` | Image2d from buffer | no |
| `cl_khr_command_buffer` | Command buffer | no |
| `cl_khr_command_buffer_mutable_dispatch` | Command buffer mutable dispatch | no |
| `cl_khr_create_command_queue` | Create command queue | yes |
| `cl_khr_extended_versioning` | Extended versioning | yes |
| `cl_khr_semaphore` | Semaphore | no |
| `cl_khr_external_semaphore` | External semaphore | no |
| `cl_khr_external_semaphore_sync_fd` | External semaphore sync FD | no |
| `cl_khr_spirv_queries` | SPIR-V queries | yes |
| `cl_khr_spirv_linkonce_odr` | SPIR-V linkonce odr | yes |
| `cl_khr_extended_bit_ops` | Extended bit ops | yes |
| `cl_khr_integer_dot_product` | Integer dot product | yes |
| `cl_khr_suggested_local_work_size` | Suggested local work size | yes |
| `cl_khr_device_uuid` | Device uuid | no |
| `cl_khr_priority_hints` | Priority hints | no |
| `cl_khr_throttle_hints` | Throttle hints | no |
| `cl_khr_3d_image_writes` | 3D image writes | no |
| `cl_khr_depth_images` | Depth images | no |
| `cl_khr_mipmap_image` | Mipmap image | no |
| `cl_khr_mipmap_image_writes` | Mipmap image writes | no |
| `cl_khr_external_memory` | External memory | no |
| `cl_khr_external_memory_dma_buf` | External memory dma buf | no |
| `cl_khr_external_memory_opaque_fd` | External memory opaque FD | no |
| `cl_khr_gl_sharing` | GL sharing | no |
| `cl_khr_gl_event` | GL event | no |
| `cl_khr_egl_event` | EGL event | no |
| `cl_khr_egl_image` | EGL image | no |
| `cl_ext_immutable_memory_objects` | Immutable memory objects | yes |
| `cl_ext_float_atomics` | Float atomics | no |
| `cl_ext_image_unorm_int_2_101010` | Image unorm int 2 101010 | no |
| `cl_ext_buffer_device_address` | Buffer device address | no |
| `cl_ext_image_requirements_info` | Image requirements info | no |
| `cl_ext_migrate_memobject` | Migrate memory objects | no |
| `cl_arm_shared_virtual_memory` | Shared virtual memory | no |
| `cl_arm_import_memory` | Import memory | no |
| `cl_arm_import_memory_dma_buf` | Import memory dma buf | no |
