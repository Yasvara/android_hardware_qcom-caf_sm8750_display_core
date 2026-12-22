// Copyright (c) 2023-2025 Qualcomm Innovation Center, Inc. All rights reserved.
// SPDX-License-Identifier: BSD-3-Clause-Clear

#include "SnapMetadataManager.h"
#include "BufferLayout.h"
#include "Dataspace.h"
#include "PixelFormat.h"
#include "Rect.h"
#include "SnapUtils.h"
#include "yasvara_snap_meta_rs.h"

#include <unordered_map>

namespace snapalloc {

namespace {

static_assert(sizeof(bool) == sizeof(uint8_t), "SnapMetadata bool flags must be 1 byte");
static_assert(sizeof(vendor_qti_hardware_display_common_Rect) == 16,
              "Rect must be 16 bytes for NEON copy");
static_assert(sizeof(vendor_qti_hardware_display_common_Dataspace) == 12,
              "Dataspace must be 12 bytes");

inline Error CopyMetaBlock(void *dst, const void *src, size_t len) {
  int32_t rc = yasvara_snap_meta_copy_block(static_cast<uint8_t *>(dst),
                                            static_cast<const uint8_t *>(src), len);
  return (rc == YAS_SNAP_META_OK) ? Error::NONE : Error::BAD_VALUE;
}

}  // namespace

SnapMetadataManager *SnapMetadataManager::instance_{nullptr};
std::mutex SnapMetadataManager::metadata_mgr_mutex_;

SnapMetadataManager::~SnapMetadataManager() {}

SnapMetadataManager::SnapMetadataManager() {
  constraint_mgr_ = SnapConstraintManager::GetInstance();
  mem_allocator_ = SnapMemAllocator::GetInstance();
  ubwc_policy_ = UBWCPolicy::GetInstance();
}

SnapMetadataManager *SnapMetadataManager::GetInstance() {
  std::lock_guard<std::mutex> lock(metadata_mgr_mutex_);

  if (instance_ == nullptr) {
    instance_ = new SnapMetadataManager();
  }
  return instance_;
}

Error SnapMetadataManager::BufferIDHelper(SnapMetadata *metadata, SnapHandleInternal *handle,
                                          void *in_set, void *out_get, BufferDescriptor *buf_des) {
  if (out_get != nullptr) {
    *static_cast<uint64_t *>(out_get) = handle->id();
    return Error::NONE;
  } else if (in_set != nullptr) {
    return Error::BAD_VALUE;
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::NameHelper(SnapMetadata *metadata, SnapHandleInternal *handle,
                                      void *in_set, void *out_get, BufferDescriptor *buf_des) {
  if (buf_des != nullptr) {
    std::string name(reinterpret_cast<char *>(buf_des->name));
    *(reinterpret_cast<std::string *>(out_get)) = name;
    return Error::NONE;
  } else if (out_get != nullptr) {
    std::string name(metadata->name);
    *(reinterpret_cast<std::string *>(out_get)) = name;
    return Error::NONE;
  } else if (in_set != nullptr) {
    return Error::BAD_VALUE;
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::WidthHelper(SnapMetadata *metadata, SnapHandleInternal *handle,
                                       void *in_set, void *out_get, BufferDescriptor *buf_des) {
  if (buf_des != nullptr) {
    *static_cast<uint64_t *>(out_get) = static_cast<uint64_t>(buf_des->width);
    return Error::NONE;
  } else if (out_get != nullptr) {
    *static_cast<int *>(out_get) = handle->unaligned_width();
    return Error::NONE;
  } else if (in_set != nullptr) {
    return Error::BAD_VALUE;
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::HeightHelper(SnapMetadata *metadata, SnapHandleInternal *handle,
                                        void *in_set, void *out_get, BufferDescriptor *buf_des) {
  if (buf_des != nullptr) {
    *static_cast<uint64_t *>(out_get) = static_cast<uint64_t>(buf_des->height);
    return Error::NONE;
  } else if (out_get != nullptr) {
    *static_cast<int *>(out_get) = handle->unaligned_height();
    return Error::NONE;
  } else if (in_set != nullptr) {
    return Error::BAD_VALUE;
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::LayerCountHelper(SnapMetadata *metadata, SnapHandleInternal *handle,
                                            void *in_set, void *out_get,
                                            BufferDescriptor *buf_des) {
  if (buf_des != nullptr) {
    *static_cast<uint64_t *>(out_get) = static_cast<uint64_t>(buf_des->layerCount);
    return Error::NONE;
  } else if (out_get != nullptr) {
    *static_cast<unsigned int *>(out_get) = handle->layer_count();
    return Error::NONE;
  } else if (in_set != nullptr) {
    return Error::BAD_VALUE;
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::PixelFormatRequestedHelper(SnapMetadata *metadata,
                                                      SnapHandleInternal *handle, void *in_set,
                                                      void *out_get, BufferDescriptor *buf_des) {
  if (buf_des != nullptr) {
    *static_cast<vendor_qti_hardware_display_common_PixelFormat *>(out_get) =
        static_cast<vendor_qti_hardware_display_common_PixelFormat>(buf_des->format);
    return Error::NONE;
  } else if (out_get != nullptr) {
    *static_cast<vendor_qti_hardware_display_common_PixelFormat *>(out_get) = metadata->pixel_format_requested;
    return Error::NONE;
  } else if (in_set != nullptr) {
    return Error::BAD_VALUE;
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::PixelFormatAllocatedHelper(SnapMetadata *metadata,
                                                      SnapHandleInternal *handle, void *in_set,
                                                      void *out_get, BufferDescriptor *buf_des) {
  if (buf_des != nullptr) {
    *static_cast<vendor_qti_hardware_display_common_PixelFormat *>(out_get) =
        static_cast<vendor_qti_hardware_display_common_PixelFormat>(buf_des->format);
    return Error::NONE;
  } else if (out_get != nullptr) {
    *static_cast<vendor_qti_hardware_display_common_PixelFormat *>(out_get) = handle->format();
    return Error::NONE;
  } else if (in_set != nullptr) {
    return Error::BAD_VALUE;
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::PixelFormatFourCCHelper(SnapMetadata *metadata,
                                                   SnapHandleInternal *handle, void *in_set,
                                                   void *out_get, BufferDescriptor *buf_des) {
  // TODO - can't be returned as pointer
  if (buf_des != nullptr) {
    uint32_t drm_format = 0;
    uint64_t drm_format_modifier = 0;
    bool ubwc_enable = ubwc_policy_->IsUBWCAlloc(*buf_des);
    if (ubwc_enable) {
      GetDRMFormat(buf_des->format, buf_des->usage, PRIV_FLAGS_UBWC_ALIGNED, &drm_format,
                   &drm_format_modifier);
    } else {
      GetDRMFormat(buf_des->format, buf_des->usage, 0, &drm_format, &drm_format_modifier);
    }
    *static_cast<uint32_t *>(out_get) = static_cast<uint32_t>(drm_format);
    return Error::NONE;
  } else if (out_get != nullptr) {
    uint32_t drm_format = 0;
    uint64_t drm_format_modifier = 0;
    SnapMetadataManager::GetDRMFormat(handle->format(), handle->usage(), handle->flags(),
                                      &drm_format, &drm_format_modifier);
    *static_cast<uint32_t *>(out_get) = drm_format;
    return Error::NONE;
  } else if (in_set != nullptr) {
    return Error::UNSUPPORTED;
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::DRMPixelFormatModifierHelper(SnapMetadata *metadata,
                                                        SnapHandleInternal *handle, void *in_set,
                                                        void *out_get, BufferDescriptor *buf_des) {
  // TODO - can't be returned as pointer
  if (buf_des != nullptr) {
    uint32_t drm_format = 0;
    uint64_t drm_format_modifier = 0;
    bool ubwc_enable = ubwc_policy_->IsUBWCAlloc(*buf_des);
    if (ubwc_enable) {
      GetDRMFormat(buf_des->format, buf_des->usage, PRIV_FLAGS_UBWC_ALIGNED, &drm_format,
                   &drm_format_modifier);
    } else {
      GetDRMFormat(buf_des->format, buf_des->usage, 0, &drm_format, &drm_format_modifier);
    }
    *static_cast<uint64_t *>(out_get) = static_cast<uint64_t>(drm_format_modifier);
    return Error::NONE;
  } else if (out_get != nullptr) {
    uint32_t drm_format = 0;
    uint64_t drm_format_modifier = 0;
    SnapMetadataManager::GetDRMFormat(handle->format(), handle->usage(), handle->flags(),
                                      &drm_format, &drm_format_modifier);
    *static_cast<uint64_t *>(out_get) = drm_format_modifier;
    return Error::NONE;
  } else if (in_set != nullptr) {
    return Error::UNSUPPORTED;
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::UsageHelper(SnapMetadata *metadata, SnapHandleInternal *handle,
                                       void *in_set, void *out_get, BufferDescriptor *buf_des) {
  if (buf_des != nullptr) {
    *static_cast<uint64_t *>(out_get) = static_cast<uint64_t>(buf_des->usage);
    return Error::NONE;
  } else if (out_get != nullptr) {
    *static_cast<vendor_qti_hardware_display_common_BufferUsage *>(out_get) = handle->usage();
    return Error::NONE;
  } else if (in_set != nullptr) {
    return Error::BAD_VALUE;
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::AllocationSizeHelper(SnapMetadata *metadata, SnapHandleInternal *handle,
                                                void *in_set, void *out_get,
                                                BufferDescriptor *buf_des) {
  if (buf_des != nullptr) {
    AllocData ad;
    vendor_qti_hardware_display_common_BufferLayout layout;
    BufferDescriptor out_desc;
    int out_priv_flags = 0;
    auto err =
        constraint_mgr_->GetAllocationData(*buf_des, &ad, &layout, &out_desc, &out_priv_flags);
    if (err != Error::NONE) {
      DLOGE("Invalid allocation - unable to get allocation size");
      return err;
    }
    *static_cast<uint32_t *>(out_get) = static_cast<uint32_t>(ad.size);
    return Error::NONE;
  } else if (out_get != nullptr) {
    *static_cast<uint32_t *>(out_get) = static_cast<uint32_t>(handle->size());
    return Error::NONE;
  } else if (in_set != nullptr) {
    return Error::UNSUPPORTED;
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::BaseViewHelper(SnapMetadata *metadata, SnapHandleInternal *handle,
                                          void *in_set, void *out_get, BufferDescriptor *buf_des) {
  if (buf_des != nullptr) {
    return Error::UNSUPPORTED;
  } else if (out_get != nullptr) {
    *static_cast<uint32_t *>(out_get) = static_cast<uint32_t>(handle->view());
    return Error::NONE;
  } else if (in_set != nullptr) {
    return Error::UNSUPPORTED;
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::MultiViewHelper(SnapMetadata *metadata, SnapHandleInternal *handle,
                                           void *in_set, void *out_get, BufferDescriptor *buf_des) {
  if (buf_des != nullptr) {
    return Error::UNSUPPORTED;
  } else if (out_get != nullptr) {
    *static_cast<uint32_t *>(out_get) = static_cast<uint32_t>(handle->getViewInfo());
    return Error::NONE;
  } else if (in_set != nullptr) {
    return Error::UNSUPPORTED;
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::ThreeDimensionalRefInfoHelper(SnapMetadata *metadata,
                                                         SnapHandleInternal *handle, void *in_set,
                                                         void *out_get, BufferDescriptor *buf_des) {
  if (out_get != nullptr) {
    return CopyMetaBlock(out_get, &metadata->three_dimensional_ref_info,
                         sizeof(vendor_qti_hardware_display_common_ThreeDimensionalRefInfo));
  } else if (in_set != nullptr) {
    return CopyMetaBlock(&metadata->three_dimensional_ref_info, in_set,
                         sizeof(vendor_qti_hardware_display_common_ThreeDimensionalRefInfo));
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::ProtectedContentHelper(SnapMetadata *metadata,
                                                  SnapHandleInternal *handle, void *in_set,
                                                  void *out_get, BufferDescriptor *buf_des) {
  if (buf_des != nullptr) {
    uint64_t protected_content =
        buf_des->usage & vendor_qti_hardware_display_common_BufferUsage::PROTECTED ? 1 : 0;
    *static_cast<uint64_t *>(out_get) = protected_content;
    return Error::NONE;
  } else if (out_get != nullptr) {
    uint64_t protected_content =
        handle->usage() & vendor_qti_hardware_display_common_BufferUsage::PROTECTED ? 1 : 0;
    *static_cast<uint64_t *>(out_get) = protected_content;
    return Error::NONE;
  } else if (in_set != nullptr) {
    return Error::UNSUPPORTED;
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::CompressionHelper(SnapMetadata *metadata, SnapHandleInternal *handle,
                                             void *in_set, void *out_get,
                                             BufferDescriptor *buf_des) {
  // TODO - can't be returned as pointer
  if (buf_des != nullptr) {
    bool ubwc_enable = ubwc_policy_->IsUBWCAlloc(*buf_des);
    int64_t qti_compression = vendor_qti_hardware_display_common_Compression::COMPRESSION_NONE;
    if (ubwc_enable) {
      qti_compression = ubwc_policy_->GetUBWCScheme(buf_des->format, buf_des->usage);
    }
    *static_cast<int64_t *>(out_get) = qti_compression;
    return Error::NONE;
  } else if (out_get != nullptr) {
    BufferDescriptor out_desc;
    BufferDescriptor desc = {.format = handle->format(),
                             .usage = handle->usage(),
                             .width = handle->aligned_width_in_pixels(),
                             .height = handle->aligned_height(),
                             .layerCount = static_cast<int32_t>(handle->layer_count()),
                             .reservedSize = static_cast<long>(handle->reserved_size())};
    UBWCPolicy *ubwc_policy = UBWCPolicy::GetInstance();
    bool ubwc_enable = ubwc_policy->IsUBWCAlloc(desc);
    int64_t qti_compression = vendor_qti_hardware_display_common_Compression::COMPRESSION_NONE;
    if (ubwc_enable) {
      qti_compression = ubwc_policy->GetUBWCScheme(handle->format(), handle->usage());
    }
    *static_cast<int64_t *>(out_get) = qti_compression;
    return Error::NONE;
  } else if (in_set != nullptr) {
    return Error::UNSUPPORTED;
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::InterlacedHelper(SnapMetadata *metadata, SnapHandleInternal *handle,
                                            void *in_set, void *out_get,
                                            BufferDescriptor *buf_des) {
  if (out_get != nullptr) {
    int64_t qti_interlaced = vendor_qti_hardware_display_common_Interlaced::INTERLACED_NONE;
    if (metadata->interlaced > 0) {
      qti_interlaced = vendor_qti_hardware_display_common_Interlaced::QTI_INTERLACED;
    }
    *static_cast<int64_t *>(out_get) = qti_interlaced;
    return Error::NONE;
  } else if (in_set != nullptr) {
    return Error::UNSUPPORTED;
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::ChromaSitingHelper(SnapMetadata *metadata, SnapHandleInternal *handle,
                                              void *in_set, void *out_get,
                                              BufferDescriptor *buf_des) {
  // TODO - can't be returned as pointer
  if (out_get != nullptr) {
    int64_t chroma_siting = vendor_qti_hardware_display_common_ChromaSiting::CHROMA_SITING_NONE;
    *static_cast<int64_t *>(out_get) = chroma_siting;
    return Error::NONE;
  } else if (in_set != nullptr) {
    return Error::UNSUPPORTED;
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::PlaneLayoutsHelper(SnapMetadata *metadata, SnapHandleInternal *handle,
                                              void *in_set, void *out_get,
                                              BufferDescriptor *buf_des) {
  if (buf_des != nullptr) {
    AllocData ad;
    vendor_qti_hardware_display_common_BufferLayout layout;
    BufferDescriptor out_desc;
    int out_priv_flags = 0;
    auto err =
        constraint_mgr_->GetAllocationData(*buf_des, &ad, &layout, &out_desc, &out_priv_flags);
    if (err != Error::NONE) {
      DLOGE("Invalid allocation - unable to create plane layout");
      return err;
    }
    DLOGD_IF(enable_logs,
             "get plane layout from buffer descriptor - out_desc.format %d - "
             "size %d",
             out_desc.format, layout.size_in_bytes);
    *static_cast<vendor_qti_hardware_display_common_BufferLayout *>(out_get) = layout;
    return Error::NONE;
  } else if (out_get != nullptr) {
    if (metadata->interlaced) {
      // Recalculate plane layouts for interlaced
      AllocData ad;
      vendor_qti_hardware_display_common_BufferLayout layout;
      BufferDescriptor desc = {.format = handle->format(),
                               .usage = handle->usage(),
                               .width = handle->unaligned_width(),
                               .height = handle->unaligned_height(),
                               .layerCount = static_cast<int32_t>(handle->layer_count()),
                               .reservedSize = static_cast<long>(handle->reserved_size())};
      static vendor_qti_hardware_display_common_KeyValuePair modifier = {
          .key = "interlaced", .value = static_cast<uint64_t>(1)};
      desc.additionalOptions.emplace_back(modifier);
      BufferDescriptor out_desc;
      int out_priv_flags = 0;
      auto err = constraint_mgr_->GetAllocationData(desc, &ad, &layout, &out_desc, &out_priv_flags);
      if (err != Error::NONE) {
        DLOGE("Invalid allocation - unable to create plane layout");
        return err;
      }
      *static_cast<vendor_qti_hardware_display_common_BufferLayout *>(out_get) = layout;
    } else {
      return CopyMetaBlock(out_get, &metadata->buffer_layout,
                           sizeof(vendor_qti_hardware_display_common_BufferLayout));
    }

    return Error::NONE;
  } else if (in_set != nullptr) {
    return Error::UNSUPPORTED;
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::CropHelper(SnapMetadata *metadata, SnapHandleInternal *handle,
                                      void *in_set, void *out_get, BufferDescriptor *buf_des) {
  if (out_get != nullptr) {
    int32_t rc = yasvara_snap_meta_copy_rect16(static_cast<int32_t *>(out_get),
                                               reinterpret_cast<const int32_t *>(&metadata->crop));
    return (rc == YAS_SNAP_META_OK) ? Error::NONE : Error::BAD_VALUE;
  } else if (in_set != nullptr) {
    int32_t rc = yasvara_snap_meta_copy_rect16(reinterpret_cast<int32_t *>(&metadata->crop),
                                               static_cast<const int32_t *>(in_set));
    return (rc == YAS_SNAP_META_OK) ? Error::NONE : Error::BAD_VALUE;
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::DataspaceHelper(SnapMetadata *metadata, SnapHandleInternal *handle,
                                           void *in_set, void *out_get, BufferDescriptor *buf_des) {
  if (out_get != nullptr) {
    int32_t rc = yasvara_snap_meta_copy_dataspace(
        static_cast<int32_t *>(out_get),
        reinterpret_cast<const int32_t *>(&metadata->color.dataspace));
    return (rc == YAS_SNAP_META_OK) ? Error::NONE : Error::BAD_VALUE;
  } else if (in_set != nullptr) {
    int32_t rc = yasvara_snap_meta_copy_dataspace(
        reinterpret_cast<int32_t *>(&metadata->color.dataspace),
        static_cast<const int32_t *>(in_set));
    return (rc == YAS_SNAP_META_OK) ? Error::NONE : Error::BAD_VALUE;
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::BlendModeHelper(SnapMetadata *metadata, SnapHandleInternal *handle,
                                           void *in_set, void *out_get, BufferDescriptor *buf_des) {
  if (out_get != nullptr) {
    *static_cast<vendor_qti_hardware_display_common_BlendMode *>(out_get) =
        static_cast<vendor_qti_hardware_display_common_BlendMode>(metadata->blendMode);
    return Error::NONE;
  } else if (in_set != nullptr) {
    metadata->blendMode = *static_cast<vendor_qti_hardware_display_common_BlendMode *>(in_set);
    return Error::NONE;
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::VTTimestampHelper(SnapMetadata *metadata, SnapHandleInternal *handle,
                                             void *in_set, void *out_get,
                                             BufferDescriptor *buf_des) {
  if (out_get != nullptr) {
    *static_cast<uint64_t *>(out_get) = metadata->vtTimeStamp;
    return Error::NONE;
  } else if (in_set != nullptr) {
    metadata->vtTimeStamp = *static_cast<uint64_t *>(in_set);
    return Error::NONE;
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::BufferDequeueDurationHelper(SnapMetadata *metadata,
                                                       SnapHandleInternal *handle, void *in_set,
                                                       void *out_get, BufferDescriptor *buf_des) {
  if (out_get != nullptr) {
    *static_cast<int64_t *>(out_get) = metadata->bufferDequeueDuration;
    return Error::NONE;
  } else if (in_set != nullptr) {
    metadata->bufferDequeueDuration = *static_cast<int64_t *>(in_set);
    return Error::NONE;
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::PPParamInterlacedHelper(SnapMetadata *metadata,
                                                   SnapHandleInternal *handle, void *in_set,
                                                   void *out_get, BufferDescriptor *buf_des) {
  if (out_get != nullptr) {
    *static_cast<int32_t *>(out_get) = metadata->interlaced;
    return Error::NONE;
  } else if (in_set != nullptr) {
    metadata->interlaced = *static_cast<int32_t *>(in_set);
    return Error::NONE;
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::VideoPerfModeHelper(SnapMetadata *metadata, SnapHandleInternal *handle,
                                               void *in_set, void *out_get,
                                               BufferDescriptor *buf_des) {
  if (out_get != nullptr) {
    *static_cast<uint32_t *>(out_get) = metadata->isVideoPerfMode;
    return Error::NONE;
  }
  if (in_set != nullptr) {
    metadata->isVideoPerfMode = *static_cast<uint32_t *>(in_set);
    return Error::NONE;
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::GraphicsMetadataHelper(SnapMetadata *metadata,
                                                  SnapHandleInternal *handle, void *in_set,
                                                  void *out_get, BufferDescriptor *buf_des) {
  if (out_get != nullptr) {
    return CopyMetaBlock(out_get, &metadata->graphics_metadata,
                         sizeof(vendor_qti_hardware_display_common_GraphicsMetadata));
  } else if (in_set != nullptr) {
    return CopyMetaBlock(&metadata->graphics_metadata, in_set,
                         sizeof(vendor_qti_hardware_display_common_GraphicsMetadata));
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::UBWCCRStatsInfoHelper(SnapMetadata *metadata, SnapHandleInternal *handle,
                                                 void *in_set, void *out_get,
                                                 BufferDescriptor *buf_des) {
  if (out_get != nullptr) {
    return CopyMetaBlock(out_get, metadata->ubwcCRStats, sizeof(metadata->ubwcCRStats));
  } else if (in_set != nullptr) {
    return CopyMetaBlock(metadata->ubwcCRStats, in_set, sizeof(metadata->ubwcCRStats));
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::RefreshRateHelper(SnapMetadata *metadata, SnapHandleInternal *handle,
                                             void *in_set, void *out_get,
                                             BufferDescriptor *buf_des) {
  if (out_get != nullptr) {
    *static_cast<float *>(out_get) = metadata->refreshrate;
    return Error::NONE;
  } else if (in_set != nullptr) {
    metadata->refreshrate = *static_cast<float *>(in_set);
    return Error::NONE;
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::MapSecureBufferHelper(SnapMetadata *metadata, SnapHandleInternal *handle,
                                                 void *in_set, void *out_get,
                                                 BufferDescriptor *buf_des) {
  if (out_get != nullptr) {
    *static_cast<int32_t *>(out_get) = metadata->mapSecureBuffer;
    return Error::NONE;
  } else if (in_set != nullptr) {
    metadata->mapSecureBuffer = *static_cast<int32_t *>(in_set);
    return Error::NONE;
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::LinearFormatHelper(SnapMetadata *metadata, SnapHandleInternal *handle,
                                              void *in_set, void *out_get,
                                              BufferDescriptor *buf_des) {
  if (out_get != nullptr) {
    *static_cast<uint32_t *>(out_get) = metadata->linearFormat;
    return Error::NONE;
  } else if (in_set != nullptr) {
    metadata->linearFormat = *static_cast<uint32_t *>(in_set);
    return Error::NONE;
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::SingleBufferModeHelper(SnapMetadata *metadata,
                                                  SnapHandleInternal *handle, void *in_set,
                                                  void *out_get, BufferDescriptor *buf_des) {
  if (out_get != nullptr) {
    *static_cast<uint32_t *>(out_get) = metadata->isSingleBufferMode;
    return Error::NONE;
  } else if (in_set != nullptr) {
    metadata->isSingleBufferMode = *static_cast<uint32_t *>(in_set);
    return Error::NONE;
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::CVPMetadataHelper(SnapMetadata *metadata, SnapHandleInternal *handle,
                                             void *in_set, void *out_get,
                                             BufferDescriptor *buf_des) {
  if (out_get != nullptr) {
    return CopyMetaBlock(out_get, &metadata->cvpMetadata,
                         sizeof(vendor_qti_hardware_display_common_CVPMetadata));
  } else if (in_set != nullptr) {
    const auto *cvp_in =
        static_cast<const vendor_qti_hardware_display_common_CVPMetadata *>(in_set);
    if (yasvara_snap_meta_validate_cvp(cvp_in->size, QTI_CVP_METADATA_SIZE) != YAS_SNAP_META_OK) {
      return Error::BAD_VALUE;
    }
    return CopyMetaBlock(&metadata->cvpMetadata, in_set,
                         sizeof(vendor_qti_hardware_display_common_CVPMetadata));
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::VideoHistogramStatsHelper(SnapMetadata *metadata,
                                                     SnapHandleInternal *handle, void *in_set,
                                                     void *out_get, BufferDescriptor *buf_des) {
  if (out_get != nullptr) {
    return CopyMetaBlock(out_get, &metadata->video_histogram_stats,
                         sizeof(vendor_qti_hardware_display_common_VideoHistogramMetadata));
  } else if (in_set != nullptr) {
    return CopyMetaBlock(&metadata->video_histogram_stats, in_set,
                         sizeof(vendor_qti_hardware_display_common_VideoHistogramMetadata));
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::FDHelper(SnapMetadata *metadata, SnapHandleInternal *handle,
                                    void *in_set, void *out_get, BufferDescriptor *buf_des) {
  if (out_get != nullptr) {
    *static_cast<int32_t *>(out_get) = handle->fd();
    return Error::NONE;
  } else if (in_set != nullptr) {
    return Error::UNSUPPORTED;
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::AlignedWidthInPixelsHelper(SnapMetadata *metadata,
                                                      SnapHandleInternal *handle, void *in_set,
                                                      void *out_get, BufferDescriptor *buf_des) {
  if (buf_des != nullptr) {
    AllocData ad;
    vendor_qti_hardware_display_common_BufferLayout layout;
    BufferDescriptor out_desc;
    int out_priv_flags = 0;
    auto err =
        constraint_mgr_->GetAllocationData(*buf_des, &ad, &layout, &out_desc, &out_priv_flags);
    if (err != Error::NONE) {
      DLOGE("Invalid allocation - unable to get allocation size");
      return err;
    }
    int width = 0;
    constraint_mgr_->ConvertAlignedWidthFromBytesToPixels(buf_des->format,
                                                          layout.aligned_width_in_bytes, &width);
    *static_cast<uint32_t *>(out_get) = width;
    return Error::NONE;
  } else if (out_get != nullptr) {
    *static_cast<uint32_t *>(out_get) = handle->aligned_width_in_pixels();
    return Error::NONE;
  } else if (in_set != nullptr) {
    return Error::UNSUPPORTED;
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::AlignedHeightInPixelsHelper(SnapMetadata *metadata,
                                                       SnapHandleInternal *handle, void *in_set,
                                                       void *out_get, BufferDescriptor *buf_des) {
  if (buf_des != nullptr) {
    AllocData ad;
    vendor_qti_hardware_display_common_BufferLayout layout;
    BufferDescriptor out_desc;
    int out_priv_flags = 0;
    auto err =
        constraint_mgr_->GetAllocationData(*buf_des, &ad, &layout, &out_desc, &out_priv_flags);
    if (err != Error::NONE) {
      DLOGE("Invalid allocation - unable to get allocation size");
      return err;
    }
    *static_cast<uint32_t *>(out_get) = layout.aligned_height;
    return Error::NONE;
  } else if (out_get != nullptr) {
    *static_cast<uint32_t *>(out_get) = handle->aligned_height();
    return Error::NONE;
  } else if (in_set != nullptr) {
    return Error::UNSUPPORTED;
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::StandardMetadataStatusHelper(SnapMetadata *metadata,
                                                        SnapHandleInternal *handle, void *in_set,
                                                        void *out_get, BufferDescriptor *buf_des) {
  if (out_get != nullptr) {
    return CopyMetaBlock(out_get, metadata->isStandardMetadataSet,
                         sizeof(bool) * METADATA_SET_SIZE);
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::VendorMetadataStatusHelper(SnapMetadata *metadata,
                                                      SnapHandleInternal *handle, void *in_set,
                                                      void *out_get, BufferDescriptor *buf_des) {
  if (out_get != nullptr) {
    return CopyMetaBlock(out_get, metadata->isVendorMetadataSet,
                         sizeof(bool) * METADATA_SET_SIZE);
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::BufferTypeHelper(SnapMetadata *metadata, SnapHandleInternal *handle,
                                            void *in_set, void *out_get,
                                            BufferDescriptor *buf_des) {
  if (out_get != nullptr) {
    *static_cast<uint32_t *>(out_get) = handle->buffer_type();
    return Error::NONE;
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::VideoTSInfoHelper(SnapMetadata *metadata, SnapHandleInternal *handle,
                                             void *in_set, void *out_get,
                                             BufferDescriptor *buf_des) {
  if (out_get != nullptr) {
    return CopyMetaBlock(out_get, &metadata->videoTsInfo,
                         sizeof(vendor_qti_hardware_display_common_VideoTimestampInfo));
  } else if (in_set != nullptr) {
    return CopyMetaBlock(&metadata->videoTsInfo, in_set,
                         sizeof(vendor_qti_hardware_display_common_VideoTimestampInfo));
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::CustomDimensionsStrideHelper(SnapMetadata *metadata,
                                                        SnapHandleInternal *handle, void *in_set,
                                                        void *out_get, BufferDescriptor *buf_des) {
  // TODO - can't be returned as pointer
  if (out_get != nullptr) {
    int32_t stride;
    int32_t height;
    if (SnapMetadataManager::GetCustomDimensions(handle, metadata, &stride, &height) == 0) {
      *static_cast<int32_t *>(out_get) = static_cast<int32_t>(stride);
      return Error::NONE;
    } else {
      return Error::BAD_VALUE;
    }
  } else if (in_set != nullptr) {
    return Error::UNSUPPORTED;
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::CustomDimensionsHeightHelper(SnapMetadata *metadata,
                                                        SnapHandleInternal *handle, void *in_set,
                                                        void *out_get, BufferDescriptor *buf_des) {
  // TODO - can't be returned as pointer
  if (out_get != nullptr) {
    int32_t stride = handle->aligned_width_in_pixels();
    int32_t height = handle->aligned_height();
    if (SnapMetadataManager::GetCustomDimensions(handle, metadata, &stride, &height) == 0) {
      *static_cast<int32_t *>(out_get) = static_cast<int32_t>(height);
      return Error::NONE;
    } else {
      return Error::BAD_VALUE;
    }
  } else if (in_set != nullptr) {
    return Error::UNSUPPORTED;
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::RGBDataAddressHelper(SnapMetadata *metadata,
                                                SnapHandleInternal *handle,
                                                void *in_set, void *out_get,
                                                BufferDescriptor *buf_des) {
  if (out_get != nullptr) {
    void *rgb_data = nullptr;
    Error err = GetRgbDataAddress(handle, &rgb_data);
    if (err == Error::NONE) {
      *static_cast<uint64_t *>(out_get) = reinterpret_cast<uint64_t>(rgb_data);
    }
    return err;
  } else if (in_set != nullptr) {
    return Error::UNSUPPORTED;
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::BufferPermissionHelper(SnapMetadata *metadata,
                                                  SnapHandleInternal *handle, void *in_set,
                                                  void *out_get, BufferDescriptor *buf_des) {
  if (out_get != nullptr) {
    return CopyMetaBlock(out_get, metadata->bufferPerm, sizeof(metadata->bufferPerm));
  } else if (in_set != nullptr) {
    Error copy_err = CopyMetaBlock(metadata->bufferPerm, in_set, sizeof(metadata->bufferPerm));
    if (copy_err != Error::NONE) {
      return copy_err;
    }
    if (mem_allocator_ != nullptr) {
      return mem_allocator_->SetBufferPermission(handle->fd(), &metadata->bufferPerm[0],
                                                 &metadata->memHandle);
    }
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::MemHandleHelper(SnapMetadata *metadata, SnapHandleInternal *handle,
                                           void *in_set, void *out_get, BufferDescriptor *buf_des) {
  if (out_get != nullptr) {
    *static_cast<int64_t *>(out_get) = metadata->memHandle;
    return Error::NONE;
  } else if (in_set != nullptr) {
    return Error::UNSUPPORTED;
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::TimedRenderingHelper(SnapMetadata *metadata, SnapHandleInternal *handle,
                                                void *in_set, void *out_get,
                                                BufferDescriptor *buf_des) {
  if (out_get != nullptr) {
    *static_cast<uint32_t *>(out_get) = metadata->timedRendering;
    return Error::NONE;
  } else if (in_set != nullptr) {
    metadata->timedRendering = *static_cast<uint32_t *>(in_set);
    return Error::NONE;
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::CustomContentMetadataHelper(SnapMetadata *metadata,
                                                       SnapHandleInternal *handle, void *in_set,
                                                       void *out_get, BufferDescriptor *buf_des) {
  constexpr size_t kCustomContentSize =
      sizeof(vendor_qti_hardware_display_common_CustomContentMetadata);
  if (out_get != nullptr) {
    if (yasvara_snap_meta_validate_custom_region(handle->custom_content_md_region_base(),
                                                 handle->custom_content_md_reserved_size(),
                                                 kCustomContentSize) != YAS_SNAP_META_OK) {
      return Error::UNSUPPORTED;
    }
    const void *custom_content_metadata_ptr =
        reinterpret_cast<const void *>(handle->custom_content_md_region_base());
    return CopyMetaBlock(out_get, custom_content_metadata_ptr, kCustomContentSize);
  } else if (in_set != nullptr) {
    if (yasvara_snap_meta_validate_custom_region(handle->custom_content_md_region_base(),
                                                 handle->custom_content_md_reserved_size(),
                                                 kCustomContentSize) != YAS_SNAP_META_OK) {
      return Error::UNSUPPORTED;
    }
    void *custom_content_metadata_ptr =
        reinterpret_cast<void *>(handle->custom_content_md_region_base());
    // set metadata for metadata type CUSTOM_CONTENT_METADATA
    metadata->is_format_SMPTE2094_10 = false;
    return CopyMetaBlock(custom_content_metadata_ptr, in_set, kCustomContentSize);
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::SMPTE2094_10Helper(SnapMetadata *metadata, SnapHandleInternal *handle,
                                              void *in_set, void *out_get,
                                              BufferDescriptor *buf_des) {
  if (handle->custom_content_md_region_base() == 0) {
    if (out_get != nullptr) {
      const void *custom_content_metadata_ptr =
          reinterpret_cast<const void *>(metadata->custom_content_metadata.data());
      size_t custom_metadata_size = metadata->custom_content_metadata.size() * sizeof(uint8_t);

      vendor_qti_hardware_display_common_CustomContentMetadata *c_md_out =
          reinterpret_cast<vendor_qti_hardware_display_common_CustomContentMetadata *>(out_get);
      c_md_out->size = metadata->custom_content_metadata.size();
      return CopyMetaBlock(c_md_out->metadataPayload, custom_content_metadata_ptr,
                           custom_metadata_size);
    } else if (in_set != nullptr) {
      vendor_qti_hardware_display_common_CustomContentMetadata *c_md_in =
          reinterpret_cast<vendor_qti_hardware_display_common_CustomContentMetadata *>(in_set);
      metadata->custom_content_metadata.resize(sizeof(c_md_in->metadataPayload));
      void *custom_content_metadata_ptr =
          reinterpret_cast<void *>(metadata->custom_content_metadata.data());
      // set metadata for metadata type SMPTE2094_10
      metadata->is_format_SMPTE2094_10 = true;
      return CopyMetaBlock(custom_content_metadata_ptr, c_md_in->metadataPayload,
                           sizeof(*c_md_in->metadataPayload));
    }
    return Error::BAD_VALUE;
  }

  constexpr size_t custom_metadata_size =
      sizeof(vendor_qti_hardware_display_common_CustomContentMetadata);
  if (yasvara_snap_meta_validate_custom_region(handle->custom_content_md_region_base(),
                                               handle->custom_content_md_reserved_size(),
                                               custom_metadata_size) != YAS_SNAP_META_OK) {
    return Error::UNSUPPORTED;
  }

  void *custom_content_metadata_ptr =
      reinterpret_cast<void *>(handle->custom_content_md_region_base());

  if (out_get != nullptr) {
    if (handle->custom_content_md_region_base() && !metadata->is_format_SMPTE2094_10) {
      // metadata is set for metadata type CUSTOM_CONTENT_METADATA
      return Error::UNSUPPORTED;
    }
    return CopyMetaBlock(out_get, custom_content_metadata_ptr, custom_metadata_size);
  } else if (in_set != nullptr) {
    // set metadata for metadata type SMPTE2094_10
    metadata->is_format_SMPTE2094_10 = true;
    return CopyMetaBlock(custom_content_metadata_ptr, in_set, custom_metadata_size);
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::VideoTranscodeStatsHelper(SnapMetadata *metadata,
                                                     SnapHandleInternal *handle, void *in_set,
                                                     void *out_get, BufferDescriptor *buf_des) {
  if (out_get != nullptr) {
    return CopyMetaBlock(out_get, &metadata->video_transcode_stats,
                         sizeof(vendor_qti_hardware_display_common_VideoTranscodeStatsMetadata));
  } else if (in_set != nullptr) {
    return CopyMetaBlock(&metadata->video_transcode_stats, in_set,
                         sizeof(vendor_qti_hardware_display_common_VideoTranscodeStatsMetadata));
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::EarlyNotifyLineCountHelper(SnapMetadata *metadata,
                                                      SnapHandleInternal *handle, void *in_set,
                                                      void *out_get, BufferDescriptor *buf_des) {
  if (out_get != nullptr) {
    *static_cast<int32_t *>(out_get) = metadata->videoEarlyNotifyLineCount;
    return Error::NONE;
  } else if (in_set != nullptr) {
    metadata->videoEarlyNotifyLineCount = *static_cast<int32_t *>(in_set);
    return Error::NONE;
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::ReservedRegionHelper(SnapMetadata *metadata, SnapHandleInternal *handle,
                                                void *in_set, void *out_get,
                                                BufferDescriptor *buf_des) {
  if (out_get != nullptr) {
    vendor_qti_hardware_display_common_ReservedRegion snap_reserved_region;
    snap_reserved_region.size = static_cast<uint32_t>(handle->reserved_size());
    snap_reserved_region.reserved_region_addr.addressPointer = handle->reserved_region_base();
    *static_cast<vendor_qti_hardware_display_common_ReservedRegion *>(out_get) =
        snap_reserved_region;
    return Error::NONE;
  } else if (in_set != nullptr) {
    return Error::UNSUPPORTED;
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::FormatModifierHelper(SnapMetadata *metadata, SnapHandleInternal *handle,
                                                void *in_set, void *out_get,
                                                BufferDescriptor *buf_des) {
  if (buf_des != nullptr) {
    *static_cast<uint64_t *>(out_get) = static_cast<uint64_t>(GetPixelFormatModifier(*buf_des));
    return Error::NONE;
  } else if (out_get != nullptr) {
    *static_cast<uint64_t *>(out_get) = handle->pixel_format_modifier();
    return Error::NONE;
  } else if (in_set != nullptr) {
    return Error::UNSUPPORTED;
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::MasteringDisplayHelper(SnapMetadata *metadata,
                                                  SnapHandleInternal *handle, void *in_set,
                                                  void *out_get, BufferDescriptor *buf_des) {
  if (out_get != nullptr) {
    return CopyMetaBlock(out_get, &metadata->color.masteringDisplayInfo,
                         sizeof(vendor_qti_hardware_display_common_QtiMasteringDisplay));
  } else if (in_set != nullptr) {
    return CopyMetaBlock(&metadata->color.masteringDisplayInfo, in_set,
                         sizeof(vendor_qti_hardware_display_common_QtiMasteringDisplay));
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::ContentLightLevelHelper(SnapMetadata *metadata,
                                                   SnapHandleInternal *handle, void *in_set,
                                                   void *out_get, BufferDescriptor *buf_des) {
  if (out_get != nullptr) {
    return CopyMetaBlock(out_get, &metadata->color.contentLightLevel,
                         sizeof(vendor_qti_hardware_display_common_QtiContentLightLevel));
  } else if (in_set != nullptr) {
    return CopyMetaBlock(&metadata->color.contentLightLevel, in_set,
                         sizeof(vendor_qti_hardware_display_common_QtiContentLightLevel));
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::DynamicMetadataHelper(SnapMetadata *metadata, SnapHandleInternal *handle,
                                                 void *in_set, void *out_get,
                                                 BufferDescriptor *buf_des) {
  if (out_get != nullptr) {
    return CopyMetaBlock(out_get, &metadata->color.dynamicMetadata,
                         sizeof(vendor_qti_hardware_display_common_QtiDynamicMetadata));
  } else if (in_set != nullptr) {
    const auto *dyn_in =
        static_cast<const vendor_qti_hardware_display_common_QtiDynamicMetadata *>(in_set);
    if (yasvara_snap_meta_validate_dynamic_hdr(dyn_in->dynamicMetaDataValid ? 1 : 0,
                                               dyn_in->dynamicMetaDataLen,
                                               QTI_HDR_DYNAMIC_META_DATA_SZ) != YAS_SNAP_META_OK) {
      return Error::BAD_VALUE;
    }
    return CopyMetaBlock(&metadata->color.dynamicMetadata, in_set,
                         sizeof(vendor_qti_hardware_display_common_QtiDynamicMetadata));
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::MatrixCoefficientsHelper(SnapMetadata *metadata,
                                                    SnapHandleInternal *handle, void *in_set,
                                                    void *out_get, BufferDescriptor *buf_des) {
  if (out_get != nullptr) {
    *static_cast<vendor_qti_hardware_display_common_QtiMatrixCoEfficients *>(out_get) =
        metadata->color.matrixCoefficients;
    return Error::NONE;
  } else if (in_set != nullptr) {
    metadata->color.matrixCoefficients =
        *static_cast<vendor_qti_hardware_display_common_QtiMatrixCoEfficients *>(in_set);
    return Error::NONE;
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::ColorRemappingInfoHelper(SnapMetadata *metadata,
                                                    SnapHandleInternal *handle, void *in_set,
                                                    void *out_get, BufferDescriptor *buf_des) {
  if (out_get != nullptr) {
    return CopyMetaBlock(out_get, &metadata->color.cRI,
                         sizeof(vendor_qti_hardware_display_common_QtiColorRemappingInfo));
  } else if (in_set != nullptr) {
    return CopyMetaBlock(&metadata->color.cRI, in_set,
                         sizeof(vendor_qti_hardware_display_common_QtiColorRemappingInfo));
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::AnamorphicCompressionHelper(SnapMetadata *metadata,
                                                       SnapHandleInternal *handle, void *in_set,
                                                       void *out_get, BufferDescriptor *buf_des) {
  if (out_get != nullptr) {
    return CopyMetaBlock(out_get, &metadata->anamorphic_compression,
                         sizeof(vendor_qti_hardware_display_common_QtiAnamorphicMetadata));
  } else if (in_set != nullptr) {
    return CopyMetaBlock(&metadata->anamorphic_compression, in_set,
                         sizeof(vendor_qti_hardware_display_common_QtiAnamorphicMetadata));
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::BaseAddressHelper(SnapMetadata *metadata, SnapHandleInternal *handle,
                                             void *in_set, void *out_get,
                                             BufferDescriptor *buf_des) {
  if (out_get != nullptr) {
    *static_cast<uint64_t *>(out_get) = handle->base();
    return Error::NONE;
  } else if (in_set != nullptr) {
    return Error::UNSUPPORTED;
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::IsUBWCHelper(SnapMetadata *metadata, SnapHandleInternal *handle,
                                        void *in_set, void *out_get, BufferDescriptor *buf_des) {
  if (buf_des != nullptr) {
    int64_t is_ubwc = 0;
    if (ubwc_policy_->IsUBWCAlloc(*buf_des)) {
      is_ubwc = 1;
    }
    *static_cast<int64_t *>(out_get) = is_ubwc;
    return Error::NONE;
  } else if (out_get != nullptr) {
    *static_cast<int64_t *>(out_get) =
        static_cast<int64_t>(handle->flags() & PRIV_FLAGS_UBWC_ALIGNED ? 1 : 0);
    return Error::NONE;
  } else if (in_set != nullptr) {
    return Error::UNSUPPORTED;
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::IsTileRenderedHelper(SnapMetadata *metadata, SnapHandleInternal *handle,
                                                void *in_set, void *out_get,
                                                BufferDescriptor *buf_des) {
  if (buf_des != nullptr) {
    int64_t is_tile_rendered = 0;
    if (ubwc_policy_->IsUBWCAlloc(*buf_des)) {
      is_tile_rendered = 1;
    }
    if (IsTileRendered(buf_des->format)) {
      is_tile_rendered = 1;
    }
    *static_cast<int64_t *>(out_get) = is_tile_rendered;
    return Error::NONE;
  } else if (out_get != nullptr) {
    *static_cast<int64_t *>(out_get) =
        static_cast<int64_t>(handle->flags() & PRIV_FLAGS_TILE_RENDERED ? 1 : 0);
    return Error::NONE;
  } else if (in_set != nullptr) {
    return Error::UNSUPPORTED;
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::IsCachedHelper(SnapMetadata *metadata, SnapHandleInternal *handle,
                                          void *in_set, void *out_get, BufferDescriptor *buf_des) {
  if (buf_des != nullptr) {
    AllocData ad;
    vendor_qti_hardware_display_common_BufferLayout layout;
    BufferDescriptor out_desc;
    int out_priv_flags = 0;
    auto err =
        constraint_mgr_->GetAllocationData(*buf_des, &ad, &layout, &out_desc, &out_priv_flags);
    if (err != Error::NONE) {
      DLOGE("Invalid allocation - unable to get allocation size");
      return err;
    }
    int64_t is_cached = 0;
    if (ad.uncached) {
      is_cached = 1;
    }
    *static_cast<int64_t *>(out_get) = is_cached;
    return Error::NONE;
  } else if (out_get != nullptr) {
    *static_cast<int64_t *>(out_get) =
        static_cast<int64_t>(handle->flags() & PRIV_FLAGS_CACHED ? 1 : 0);
    return Error::NONE;
  } else if (in_set != nullptr) {
    return Error::UNSUPPORTED;
  }
  return Error::BAD_VALUE;
}

Error SnapMetadataManager::HeapNameHelper(SnapMetadata *metadata, SnapHandleInternal *handle,
                                          void *in_set, void *out_get, BufferDescriptor *buf_des) {
  if (out_get != nullptr) {
    std::string name(metadata->heapName);
    *(reinterpret_cast<std::string *>(out_get)) = name;
    return Error::NONE;
  } else if (in_set != nullptr) {
    return Error::UNSUPPORTED;
  }
  return Error::BAD_VALUE;
}

uint64_t SnapMetadataManager::GetMetaDataSize(uint64_t reserved_region_size,
                                              uint64_t custom_content_md_region_size) {
  uint64_t total_size = 0;
  if (yasvara_snap_meta_calc_total_size(sizeof(SnapMetadata), reserved_region_size,
                                        custom_content_md_region_size, PAGE_SIZE,
                                        &total_size) == YAS_SNAP_META_OK) {
    return total_size;
  }
  return static_cast<uint64_t>(ROUND_UP_PAGESIZE(sizeof(SnapMetadata) + reserved_region_size +
                                                 custom_content_md_region_size));
}

uint32_t SnapMetadataManager::GetCustomContentMetadataSize(
    vendor_qti_hardware_display_common_PixelFormat format,
    vendor_qti_hardware_display_common_BufferUsage usage) {
  if (IsYuv(format) && (usage & vendor_qti_hardware_display_common_BufferUsage::VIDEO_DECODER ||
                        usage & vendor_qti_hardware_display_common_BufferUsage::VIDEO_ENCODER ||
                        usage & vendor_qti_hardware_display_common_BufferUsage::CAMERA_OUTPUT)) {
    return sizeof(vendor_qti_hardware_display_common_CustomContentMetadata);
  }
  return 0;
}

Error SnapMetadataManager::InitializeMetadata(
    SnapHandleInternal *hnd, vendor_qti_hardware_display_common_PixelFormat pixel_format_requested,
    BufferDescriptor out_desc, const AllocData ad,
    vendor_qti_hardware_display_common_BufferLayout *layout) {
  bool ubwc_enable = ubwc_policy_->IsUBWCAlloc(out_desc);
  auto err = Error::NONE;

  GraphicsConstraintProvider *graphics_provider = GraphicsConstraintProvider::GetInstance();
  CapabilitySet caps;
  graphics_provider->GetCapabilities(out_desc, &caps);
  if (caps.enabled) {
    vendor_qti_hardware_display_common_GraphicsMetadata graphics_metadata;
    int ret = graphics_provider->GetInitialMetadata(out_desc, &graphics_metadata, ubwc_enable);

    if (ret == 0) {
      err = Set(hnd, vendor_qti_hardware_display_common_MetadataType::GRAPHICS_METADATA,
                &graphics_metadata);
      if (err != Error::NONE) {
        DLOGE("Error initializing graphics metadata - ret val %d", ret);
      }
    } else {
      DLOGW("Failed to get graphics metadata - ret val %d, format %d, usage %d", ret,
            out_desc.format, out_desc.usage);
    }
  } else {
    DLOGD_IF(enable_logs,
             "Graphics does not support format %d. Skipping initialization of graphics metadata",
             static_cast<uint64_t>(out_desc.format));
  }

  // This metadata types cannot be changed via set API
  // to avoid changing post-allocation

  err = ValidateAndMap(hnd);
  if (err != Error::NONE) {
    DLOGE("%s: ValidateAndMap failed - unable to set name", __FUNCTION__);
    return Error::UNSUPPORTED;
  }

  SnapMetadata *data = reinterpret_cast<SnapMetadata *>(hnd->base_metadata());
  if (data == nullptr) {
    DLOGE("%s: Invalid metadata address", __FUNCTION__);
    return Error::BAD_BUFFER;
  }

  // Populate name
  std::string desc_name(out_desc.name);
  yasvara_snap_meta_copy_cstr(data->name, QTI_MAX_NAME_LEN, desc_name.data(), desc_name.size());

  // Populate Buffer Layout
  CopyMetaBlock(&data->buffer_layout, layout,
                sizeof(vendor_qti_hardware_display_common_BufferLayout));

  // Populate Crop
  const int32_t init_crop[4] = {0, 0, static_cast<int32_t>(hnd->aligned_width_in_pixels()),
                                static_cast<int32_t>(hnd->aligned_height())};
  yasvara_snap_meta_copy_rect16(reinterpret_cast<int32_t *>(&data->crop), init_crop);

  // Populate reserved region
  data->reservedSize = std::min(static_cast<uint64_t>(hnd->reserved_size()),
                                static_cast<uint64_t>(RESERVED_REGION_SIZE));

  // Populate heap name
  yasvara_snap_meta_copy_cstr(data->heapName, QTI_MAX_NAME_LEN, ad.heap_name.data(),
                              ad.heap_name.size());

  // Populate pixel format requested
  data->pixel_format_requested = pixel_format_requested;

  UnmapAndReset(hnd);
  return Error::NONE;
}

Error SnapMetadataManager::GetRgbDataAddress(SnapHandleInternal *hnd,
                                             void **rgb_data) {
  // This api is only for rgb formats
  if (!IsRgb(hnd->format())) {
    return Error::BAD_VALUE;
  }
  // linear buffer, nothing to do further [base addr will have plane address]
  if (!(hnd->flags() & PRIV_FLAGS_UBWC_ALIGNED)) {
    *rgb_data = reinterpret_cast<void *>(hnd->base());
    return Error::NONE;
  }
  // Ubwc buffer - which has meta planes
  // Get the buffer layout from metadata
  SnapMetadata *data = reinterpret_cast<SnapMetadata *>(hnd->base_metadata());
  if (data == nullptr) {
    DLOGE("%s: Invalid metadata address", __FUNCTION__);
    return Error::BAD_VALUE;
  }
  unsigned int plane_layout_size = data->buffer_layout.planes[0].size_in_bytes;
  *rgb_data = reinterpret_cast<void *>(hnd->base() + plane_layout_size);
  return Error::NONE;
}

int GetDataAddress(SnapHandleInternal *hnd, uint64_t *data_addr) {
  int err = 0;

  // linear buffer, nothing to do further [base addr will have plane address]
  if (!(hnd->flags() & PRIV_FLAGS_UBWC_ALIGNED)) {
    *data_addr = hnd->base();
    return err;
  }
  // Ubwc buffer - which has meta planes
  // Get the buffer layout from metadata
  SnapMetadata *data = reinterpret_cast<SnapMetadata *>(hnd->base_metadata());
  if (data == nullptr) {
    DLOGE("%s: Invalid metadata address", __FUNCTION__);
    return Error::BAD_BUFFER;
  }

  unsigned int plane_layout_size = data->buffer_layout.planes[0].size_in_bytes;
  *data_addr = hnd->base() + plane_layout_size;
  return err;
}

Error SnapMetadataManager::GetCustomDimensions(SnapHandleInternal *hnd, SnapMetadata *metadata,
                                               int32_t *stride, int32_t *height) {
  int32_t interlaced = 0;
  *stride = hnd->aligned_width_in_pixels();
  *height = hnd->aligned_height();
  if (metadata->isStandardMetadataSet[GET_STANDARD_METADATA_STATUS_INDEX(
          (int64_t)vendor_qti_hardware_display_common_MetadataType::CROP)]) {
    *stride = metadata->crop.right;
    *height = metadata->crop.bottom;
  } else if (metadata->isVendorMetadataSet[GET_VENDOR_METADATA_STATUS_INDEX(
                 (int64_t)vendor_qti_hardware_display_common_MetadataType::PP_PARAM_INTERLACED)]) {
    interlaced = metadata->interlaced;
    if (interlaced) {
      AllocData ad;
      vendor_qti_hardware_display_common_BufferLayout layout;
      BufferDescriptor out_desc;
      int out_priv_flags = 0;
      // TODO (user) : Add desc modifier support
      BufferDescriptor desc = {.format = hnd->format(),
                               .usage = hnd->usage(),
                               .width = hnd->aligned_width_in_pixels(),
                               .height = hnd->aligned_height(),
                               .layerCount = static_cast<int32_t>(hnd->layer_count()),
                               .reservedSize = static_cast<long>(hnd->reserved_size())};
      static vendor_qti_hardware_display_common_KeyValuePair modifier = {
          .key = "interlaced", .value = static_cast<uint64_t>(1)};
      desc.additionalOptions.emplace_back(modifier);

      auto err = Error::NONE;
      err = constraint_mgr_->GetAllocationData(desc, &ad, &layout, &out_desc, &out_priv_flags);
      if (err != Error::NONE) {
        DLOGE("Invalid allocation - unable to get allocation size");
        return err;
      }
      *stride = static_cast<int>(layout.aligned_width_in_bytes / layout.bpp);
      // Get re-aligned height for single ubwc interlaced field and
      // multiply by 2 to get frame height.
      *height = static_cast<int>(layout.aligned_height * 2);
    }
  }
  return Error::NONE;
}

int SnapMetadataManager::GetDRMFormat(vendor_qti_hardware_display_common_PixelFormat format,
                                      vendor_qti_hardware_display_common_BufferUsage usage,
                                      int flags, uint32_t *drm_format,
                                      uint64_t *drm_format_modifier) {
  vendor_qti_hardware_display_common_Compression qti_compression =
      ubwc_policy_->GetUBWCScheme(format, usage);
  SnapFormatUsageDescriptor format_usage_desc = {.format = format,
                                                 .compression_type = qti_compression};
  if (snap_to_drm_format_.find(format_usage_desc) != snap_to_drm_format_.end()) {
    DRMFormatDescriptor drm_descriptor = snap_to_drm_format_.at(format_usage_desc);
    *drm_format = drm_descriptor.drm_format;
    *drm_format_modifier = drm_descriptor.drm_modifier;
  }
  return 0;
}

#define YAS_SNAP_META_HELPER_TABLE                                                    \
  static constexpr MetadataHelper kHelperTable[YAS_SNAP_META_SLOT_COUNT] = {          \
      &SnapMetadataManager::BufferIDHelper,                                           \
      &SnapMetadataManager::NameHelper,                                               \
      &SnapMetadataManager::WidthHelper,                                              \
      &SnapMetadataManager::HeightHelper,                                             \
      &SnapMetadataManager::LayerCountHelper,                                         \
      &SnapMetadataManager::PixelFormatRequestedHelper,                               \
      &SnapMetadataManager::PixelFormatFourCCHelper,                                  \
      &SnapMetadataManager::DRMPixelFormatModifierHelper,                             \
      &SnapMetadataManager::UsageHelper,                                              \
      &SnapMetadataManager::AllocationSizeHelper,                                     \
      &SnapMetadataManager::ProtectedContentHelper,                                   \
      &SnapMetadataManager::CompressionHelper,                                        \
      &SnapMetadataManager::InterlacedHelper,                                         \
      &SnapMetadataManager::ChromaSitingHelper,                                       \
      &SnapMetadataManager::PlaneLayoutsHelper,                                       \
      &SnapMetadataManager::CropHelper,                                               \
      &SnapMetadataManager::DataspaceHelper,                                          \
      &SnapMetadataManager::BlendModeHelper,                                          \
      &SnapMetadataManager::AlignedWidthInPixelsHelper,                               \
      &SnapMetadataManager::VTTimestampHelper,                                        \
      &SnapMetadataManager::PPParamInterlacedHelper,                                  \
      &SnapMetadataManager::VideoPerfModeHelper,                                      \
      &SnapMetadataManager::GraphicsMetadataHelper,                                   \
      &SnapMetadataManager::UBWCCRStatsInfoHelper,                                    \
      &SnapMetadataManager::RefreshRateHelper,                                        \
      &SnapMetadataManager::MapSecureBufferHelper,                                    \
      &SnapMetadataManager::LinearFormatHelper,                                       \
      &SnapMetadataManager::SingleBufferModeHelper,                                   \
      &SnapMetadataManager::CVPMetadataHelper,                                        \
      &SnapMetadataManager::VideoHistogramStatsHelper,                                \
      &SnapMetadataManager::FDHelper,                                                 \
      &SnapMetadataManager::AlignedWidthInPixelsHelper,                               \
      &SnapMetadataManager::AlignedHeightInPixelsHelper,                              \
      &SnapMetadataManager::StandardMetadataStatusHelper,                             \
      &SnapMetadataManager::VendorMetadataStatusHelper,                               \
      &SnapMetadataManager::BufferTypeHelper,                                         \
      &SnapMetadataManager::VideoTSInfoHelper,                                        \
      &SnapMetadataManager::CustomDimensionsStrideHelper,                             \
      &SnapMetadataManager::CustomDimensionsHeightHelper,                             \
      &SnapMetadataManager::RGBDataAddressHelper,                                     \
      &SnapMetadataManager::BufferPermissionHelper,                                   \
      &SnapMetadataManager::MemHandleHelper,                                          \
      &SnapMetadataManager::TimedRenderingHelper,                                     \
      &SnapMetadataManager::CustomContentMetadataHelper,                              \
      &SnapMetadataManager::VideoTranscodeStatsHelper,                                \
      &SnapMetadataManager::EarlyNotifyLineCountHelper,                               \
      &SnapMetadataManager::ReservedRegionHelper,                                     \
      &SnapMetadataManager::FormatModifierHelper,                                     \
      &SnapMetadataManager::MasteringDisplayHelper,                                   \
      &SnapMetadataManager::ContentLightLevelHelper,                                  \
      &SnapMetadataManager::DynamicMetadataHelper,                                    \
      &SnapMetadataManager::MatrixCoefficientsHelper,                                 \
      &SnapMetadataManager::ColorRemappingInfoHelper,                                 \
      &SnapMetadataManager::BaseAddressHelper,                                        \
      &SnapMetadataManager::IsUBWCHelper,                                             \
      &SnapMetadataManager::IsTileRenderedHelper,                                     \
      &SnapMetadataManager::IsCachedHelper,                                           \
      &SnapMetadataManager::HeapNameHelper,                                           \
      &SnapMetadataManager::PixelFormatAllocatedHelper,                               \
      &SnapMetadataManager::BufferDequeueDurationHelper,                              \
      &SnapMetadataManager::AnamorphicCompressionHelper,                              \
      &SnapMetadataManager::BaseViewHelper,                                           \
      &SnapMetadataManager::MultiViewHelper,                                          \
      &SnapMetadataManager::ThreeDimensionalRefInfoHelper,                            \
      &SnapMetadataManager::SMPTE2094_10Helper,                                       \
  }

Error SnapMetadataManager::IsMetadataTypeSettable(
    vendor_qti_hardware_display_common_MetadataType type, bool *out) {
  uint8_t is_settable = 0;
  int32_t rc = yasvara_snap_meta_is_settable(static_cast<int32_t>(type), &is_settable);
  if (out != nullptr) {
    *out = (is_settable != 0);
  }
  if (rc != YAS_SNAP_META_OK) {
    DLOGW("Metadata type %d not found in metadatatype traits map", static_cast<int>(type));
    return Error::BAD_VALUE;
  }
  return Error::NONE;
}

Error SnapMetadataManager::Get(SnapHandleInternal *hnd,
                               vendor_qti_hardware_display_common_MetadataType type, void *out) {
  if (!out) {
    DLOGE("%s: Invalid output parameter", __FUNCTION__);
    return Error::UNSUPPORTED;
  }

  SnapMetadata *metadata = reinterpret_cast<SnapMetadata *>(hnd->base_metadata());
  if (metadata == nullptr) {
    DLOGE("%s: Invalid metadata address", __FUNCTION__);
    return Error::BAD_VALUE;
  }

  const int32_t slot = yasvara_snap_meta_dispatch_slot(static_cast<int32_t>(type));
  if (slot >= 0 && static_cast<uint32_t>(slot) < YAS_SNAP_META_SLOT_COUNT) {
    YAS_SNAP_META_HELPER_TABLE;
    MetadataHelper metadata_helper_func = kHelperTable[slot];
    return (this->*metadata_helper_func)(metadata, hnd, nullptr, out, nullptr);
  }
  return Error::UNSUPPORTED;
}

Error SnapMetadataManager::ValidateAndMap(SnapHandleInternal *hnd) {
  if (hnd->fd_metadata() < 0) {
    DLOGE("%s: Snap handle has invalid metadata fd : %d", __FUNCTION__, hnd->fd_metadata());
    return Error::BAD_BUFFER;
  }

  if (!hnd->base_metadata()) {
    uint64_t reserved_region_size = hnd->reserved_size();
    uint64_t custom_content_md_reserved_size = hnd->custom_content_md_reserved_size();
    DLOGD_IF(enable_logs, "from handle - reserved size %lu custom content metadata size %lu",
             reserved_region_size, custom_content_md_reserved_size);
    uint64_t size = GetMetaDataSize(reserved_region_size, custom_content_md_reserved_size);
    void *base = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, hnd->fd_metadata(), 0);
    if (base == reinterpret_cast<void *>(MAP_FAILED)) {
      DLOGE("%s: mmap failed - err %s", __FUNCTION__, strerror(errno));
      return Error::BAD_BUFFER;
    }
    hnd->base_metadata() = (uintptr_t)base;  // NOLINT
    DLOGD_IF(enable_logs, "Successfully mapped metadata %p", hnd->base_metadata());
  }
  return Error::NONE;
}

void SnapMetadataManager::UnmapAndReset(SnapHandleInternal *hnd) {
  if (hnd->base_metadata()) {
    munmap(reinterpret_cast<void *>(hnd->base_metadata()),
           GetMetaDataSize(hnd->reserved_size(), hnd->custom_content_md_reserved_size()));
    hnd->base_metadata() = 0;
  }
}

Error SnapMetadataManager::Set(SnapHandleInternal *hnd,
                               vendor_qti_hardware_display_common_MetadataType type, void *in) {
  auto err = ValidateAndMap(const_cast<SnapHandleInternal *>(hnd));
  if (err != 0) {
    DLOGE("%s: ValidateAndMap failed", __FUNCTION__);
    return Error::UNSUPPORTED;
  }
  SnapMetadata *metadata = reinterpret_cast<SnapMetadata *>(hnd->base_metadata());
  if (metadata == nullptr) {
    DLOGE("%s: Invalid metadata address", __FUNCTION__);
    return Error::UNSUPPORTED;
  }

  // If parameter is NULL reset the specific MetaData Key
  if (!in) {
    SetMetadataState(metadata, type, false);
    switch (type) {
      case vendor_qti_hardware_display_common_MetadataType::VIDEO_PERF_MODE:
        metadata->isVideoPerfMode = 0;
        break;
      case vendor_qti_hardware_display_common_MetadataType::CVP_METADATA:
        metadata->cvpMetadata.size = 0;
        break;
      case vendor_qti_hardware_display_common_MetadataType::VIDEO_HISTOGRAM_STATS:
        metadata->video_histogram_stats.stat_len = 0;
        break;
      case vendor_qti_hardware_display_common_MetadataType::VIDEO_TRANSCODE_STATS:
        metadata->video_transcode_stats.stat_len = 0;
        break;
      case vendor_qti_hardware_display_common_MetadataType::SMPTE2094_10:
        metadata->is_format_SMPTE2094_10 = false;
        break;
      default:
        DLOGE("Input is null when setting metadata type %d", type);
        break;
    }
    return Error::NONE;
  }

  const int32_t slot = yasvara_snap_meta_dispatch_slot(static_cast<int32_t>(type));
  if (slot >= 0 && static_cast<uint32_t>(slot) < YAS_SNAP_META_SLOT_COUNT) {
    SetMetadataState(metadata, type, true);
    YAS_SNAP_META_HELPER_TABLE;
    MetadataHelper metadata_helper_func = kHelperTable[slot];
    return (this->*metadata_helper_func)(metadata, hnd, in, nullptr, nullptr);
  } else {
    DLOGE("%s Unable to find the metadata type %d", __FUNCTION__, static_cast<int>(type));
    return Error::UNSUPPORTED;
  }
}

void SnapMetadataManager::SetMetadataState(SnapMetadata *metadata,
                                           vendor_qti_hardware_display_common_MetadataType type,
                                           bool metadata_state) {
  yasvara_snap_meta_set_state(reinterpret_cast<uint8_t *>(metadata->isStandardMetadataSet),
                              METADATA_SET_SIZE,
                              reinterpret_cast<uint8_t *>(metadata->isVendorMetadataSet),
                              METADATA_SET_SIZE, static_cast<int32_t>(type),
                              metadata_state ? 1 : 0);
}

bool SnapMetadataManager::GetMetadataStateInternal(SnapMetadata *metadata,
                                           vendor_qti_hardware_display_common_MetadataType type) {
  return yasvara_snap_meta_get_state_raw(
             reinterpret_cast<const uint8_t *>(metadata->isStandardMetadataSet),
             METADATA_SET_SIZE,
             reinterpret_cast<const uint8_t *>(metadata->isVendorMetadataSet),
             METADATA_SET_SIZE, static_cast<int32_t>(type)) != 0;
}


Error SnapMetadataManager::GetMetadataState(SnapHandleInternal *hnd,
                               vendor_qti_hardware_display_common_MetadataType type, bool *out) {
  if (!out) {
    DLOGE("%s: Invalid output parameter", __FUNCTION__);
    return Error::UNSUPPORTED;
  }

  SnapMetadata *metadata = reinterpret_cast<SnapMetadata *>(hnd->base_metadata());
  if (metadata == nullptr) {
    DLOGE("%s: Invalid metadata address", __FUNCTION__);
    return Error::BAD_VALUE;
  }

  uint8_t state = 0;
  int32_t rc = yasvara_snap_meta_get_state(
      reinterpret_cast<const uint8_t *>(metadata->isStandardMetadataSet), METADATA_SET_SIZE,
      reinterpret_cast<const uint8_t *>(metadata->isVendorMetadataSet), METADATA_SET_SIZE,
      static_cast<int32_t>(type), &state);
  *out = (state != 0);
  if (rc == YAS_SNAP_META_ERR_BAD_VALUE) {
    DLOGW("Metadata type %d not found in metadatatype traits map", static_cast<int>(type));
    return Error::BAD_VALUE;
  }
  return (rc == YAS_SNAP_META_OK) ? Error::NONE : Error::UNSUPPORTED;
}

Error SnapMetadataManager::GetFromBufferDescriptor(
    BufferDescriptor desc, vendor_qti_hardware_display_common_MetadataType type, void *out) {
  if (!out) {
    DLOGE("%s: Invalid output parameter", __FUNCTION__);
    return Error::UNSUPPORTED;
  }
  const int32_t slot = yasvara_snap_meta_dispatch_slot(static_cast<int32_t>(type));
  if (slot >= 0 && static_cast<uint32_t>(slot) < YAS_SNAP_META_SLOT_COUNT) {
    YAS_SNAP_META_HELPER_TABLE;
    MetadataHelper metadata_helper_func = kHelperTable[slot];
    return (this->*metadata_helper_func)(nullptr, nullptr, nullptr, out, &desc);
  } else {
    return Error::UNSUPPORTED;
  }
}

#undef YAS_SNAP_META_HELPER_TABLE

Error SnapMetadataManager::DumpBuffer(SnapHandleInternal *hnd) {
  (void)hnd;
  return Error::UNSUPPORTED;
}

Error SnapMetadataManager::DumpBuffers() {
  return Error::UNSUPPORTED;
}

}  // namespace snapalloc
