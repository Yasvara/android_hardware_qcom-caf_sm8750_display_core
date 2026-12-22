/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 */

#include <unistd.h>
#include <utils/CallStack.h>
#include <iostream>

#include <dlfcn.h>
#include "SnapAllocCore.h"
#include "SnapHandleInternal.h"
#include "SnapTypes.h"
#include "SnapUtils.h"

bool enable_logs = false;

namespace snapalloc {

SnapAllocCore *SnapAllocCore::instance_{nullptr};
std::mutex SnapAllocCore::snapalloc_core_mutex_;

SnapAllocCore::~SnapAllocCore() {}

SnapAllocCore::SnapAllocCore() : next_id_(0) {
  yasvara_snap_core_registry_reset();
  handles_map_.clear();
  overflow_count_.store(0, std::memory_order_relaxed);
  constraint_mgr_ = SnapConstraintManager::GetInstance();
  metadata_mgr_ = SnapMetadataManager::GetInstance();
  mem_alloc_intf_ = SnapMemAllocator::GetInstance();
  enable_logs = Debug::GetInstance()->IsDebugLoggingEnabled();
}

SnapAllocCore *SnapAllocCore::GetInstance() {
  std::lock_guard<std::mutex> lock(snapalloc_core_mutex_);

  if (instance_ == nullptr) {
    instance_ = new SnapAllocCore();
  }
  return instance_;
}

Error SnapAllocCore::AllocateBuffer(AllocData *ad, AllocData *m_data,
                                    unsigned custom_content_md_size, BufferDescriptor *desc,
                                    BufferDescriptor *out_desc, bool test_alloc) {
  auto err = mem_alloc_intf_->AllocateMem(ad, out_desc->usage, out_desc->format);
  if (err != Error::NONE) {
    DLOGE("Failed to allocate memory for format %d usage %d", out_desc->format, out_desc->usage);
    return err;
  }

  uint64_t reserved_size = desc->reservedSize;

  m_data->size = metadata_mgr_->GetMetaDataSize(reserved_size, custom_content_md_size);
  m_data->align = PAGE_SIZE;
  err = mem_alloc_intf_->AllocateMem(
      m_data, static_cast<vendor_qti_hardware_display_common_BufferUsage>(0),
      static_cast<vendor_qti_hardware_display_common_PixelFormat>(0));
  if (err != Error::NONE) {
    DLOGE("Failed to allocate metadata memory");
    return err;
  }

  return Error::NONE;
}

// Test note: check int for error, then validate handles from vector
Error SnapAllocCore::Allocate(BufferDescriptor desc, int count,
                              std::vector<SnapHandleInternal *> *handles, bool test_alloc) {
  std::lock_guard<std::mutex> buffer_lock(buffer_lock_);
  for (int i = 0; i < count; i++) {
    OVERFLOW_ERR_RETURN(desc.reservedSize, sizeof(SnapMetadata), OverflowType::ADD);
    OVERFLOW_ERR_RETURN((desc.reservedSize + sizeof(SnapMetadata)), PAGE_SIZE, OverflowType::ADD);

    AllocData ad;
    AllocData m_data;
    vendor_qti_hardware_display_common_BufferLayout layout;
    BufferDescriptor out_desc;
    SnapHandleInternal *hnd;
    int out_priv_flags = 0;
    auto err = constraint_mgr_->GetAllocationData(desc, &ad, &layout, &out_desc, &out_priv_flags);
    if (err != Error::NONE) {
      DLOGE("Constraint manager failed to get allocation data - err %d", err);
      return err;
    }

    if (ad.size == 0) {
      DLOGE("Allocation size is 0");
      return Error::UNSUPPORTED;
    }

    if (test_alloc) {
      return Error::NONE;
    }

    int buffer_type = IsYuv(out_desc.format);
    int aligned_width_in_pixels;
    uint64_t id = ++next_id_;
    uint64_t pixel_format_modifier = GetPixelFormatModifier(out_desc);
    constraint_mgr_->ConvertAlignedWidthFromBytesToPixels(
        out_desc.format, layout.aligned_width_in_bytes, &aligned_width_in_pixels);
    unsigned custom_content_md_size =
        metadata_mgr_->GetCustomContentMetadataSize(out_desc.format, out_desc.usage);

    AllocateBuffer(&ad, &m_data, custom_content_md_size, &desc, &out_desc, test_alloc);

    if (desc.usage & QTI_PRIVATE_MULTI_VIEW_INFO) {
      AllocData ad_2;
      AllocData m_data_2;
      ad_2 = ad;
      m_data_2 = m_data;

      AllocateBuffer(&ad_2, &m_data_2, custom_content_md_size, &desc, &out_desc, test_alloc);
      hnd = SnapHandleInternal::createMultiviewHandle(
          ad.fd, m_data.fd, ad_2.fd, m_data_2.fd, out_priv_flags, layout.aligned_width_in_bytes,
          aligned_width_in_pixels, layout.aligned_height, desc.width, desc.height, out_desc.format,
          buffer_type, id, ++next_id_, ad.size, desc.usage, pixel_format_modifier, desc.layerCount,
          desc.reservedSize, custom_content_md_size);
    } else {
      hnd = SnapHandleInternal::createSingleHandle(
          ad.fd, m_data.fd, out_priv_flags, layout.aligned_width_in_bytes, aligned_width_in_pixels,
          layout.aligned_height, desc.width, desc.height, out_desc.format, buffer_type, id, ad.size,
          desc.usage, pixel_format_modifier, desc.layerCount, desc.reservedSize,
          custom_content_md_size);
    }

    if (hnd == nullptr) {
      DLOGE("%s:: Invalid Handle", __FUNCTION__);
      return Error::BAD_BUFFER;
    }

    hnd->base() = 0;
    hnd->base_metadata() = 0;

    err = metadata_mgr_->InitializeMetadata(hnd, desc.format, out_desc, ad, &layout);
    if (err != Error::NONE) {
      DLOGE("Failed to initialize metadata for hnd %lu", hnd->id());
    } else if (desc.usage & QTI_PRIVATE_MULTI_VIEW_INFO) {
      SnapHandleInternal *hndSec = hnd->CreateViewHandle(PRIV_VIEW_MASK_SECONDARY);
      err = metadata_mgr_->InitializeMetadata(hndSec, desc.format, out_desc, ad, &layout);
      if (err != Error::NONE) {
        DLOGE("Failed to initialize metadata for secondary hnd %lu", hndSec->id());
      }
      hndSec->closeFds();
      free(hndSec);
    }

    handles->emplace_back(hnd);
  }
  return Error::NONE;
}

int SnapAllocCore::GetPrivateFlags(vendor_qti_hardware_display_common_BufferUsage usage) {
  int flags = 0;
  if (usage & vendor_qti_hardware_display_common_BufferUsage::QTI_ALLOC_UBWC) {
    flags |= PRIV_FLAGS_UBWC_ALIGNED;
  }

  if (usage & vendor_qti_hardware_display_common_BufferUsage::QTI_PRIVATE_ALLOC_UBWC_PI) {
    flags |= PRIV_FLAGS_UBWC_ALIGNED_PI;
  }

  return flags;
}

SnapHandleInternal *SnapAllocCore::GetBufferFromHandleLocked(SnapHandle *hnd) {
  if (hnd == nullptr) {
    return nullptr;
  }
  YasvaraSnapCoreEntry entry{};
  if (yasvara_snap_core_lookup(reinterpret_cast<uint64_t>(hnd), &entry) == YASVARA_SNAP_CORE_OK) {
    return reinterpret_cast<SnapHandleInternal *>(entry.internal_handle);
  }
  if (overflow_count_.load(std::memory_order_acquire) > 0) {
    std::lock_guard<std::mutex> lock(handles_map_lock_);
    auto it = handles_map_.find(hnd);
    if (it != handles_map_.end()) {
      return it->second;
    }
  }

  return nullptr;
}

Error SnapAllocCore::FreeBuffer(SnapHandleInternal *snap_hnd) {
  auto meta_size = metadata_mgr_->GetMetaDataSize(snap_hnd->reserved_size(),
                                                  snap_hnd->custom_content_md_reserved_size());
  // TODO: Off-target tests - passing in buffer path string for shm unlink
  if (mem_alloc_intf_->FreeBuffer(reinterpret_cast<void *>(snap_hnd->base()), snap_hnd->size(),
                                  snap_hnd->fd(), "") != 0) {
    DLOGE("Unable to free buf base");
    return Error::BAD_BUFFER;
  }

  if (mem_alloc_intf_->FreeBuffer(reinterpret_cast<void *>(snap_hnd->base_metadata()), meta_size,
                                  snap_hnd->fd_metadata(), "") != 0) {
    DLOGE("Unable to free buf metadata");
    return Error::BAD_BUFFER;
  }

  DLOGD_IF(enable_logs, "Freed buffer fd %d fd_metadata %d", snap_hnd->fd(),
           snap_hnd->fd_metadata());
  snap_hnd->closeFds();

  free(snap_hnd);
  return Error::NONE;
}

Error SnapAllocCore::Retain(SnapHandle *hnd) {
  if (hnd == nullptr) {
    return ImportHandleLocked(hnd);
  }
  auto err = Error::NONE;
  std::lock_guard<std::mutex> lock(ShardMutex(hnd));
  const uint64_t key = reinterpret_cast<uint64_t>(hnd);
  YasvaraSnapCoreEntry entry{};
  if (yasvara_snap_core_retain_existing(key, &entry) == YASVARA_SNAP_CORE_OK) {
    auto *buf = reinterpret_cast<SnapHandleInternal *>(entry.internal_handle);
    buf->IncRef();
    DLOGD_IF(enable_logs, "%s: line %d buf %p id %lu increased ref count to %d", __FUNCTION__,
             __LINE__, buf, buf->id(), buf->GetRefCount());
    return Error::NONE;
  }

  auto *buf = GetBufferFromHandleLocked(hnd);
  if (buf != nullptr) {
    buf->IncRef();
    DLOGD_IF(enable_logs, "%s: line %d buf %p id %lu increased ref count to %d", __FUNCTION__,
             __LINE__, buf, buf->id(), buf->GetRefCount());
  } else {
    err = ImportHandleLocked(hnd);
    DLOGD_IF(enable_logs, "%s: line %d: registry_len %u", __FUNCTION__, __LINE__,
             yasvara_snap_core_registry_len());
  }
  return err;
}

Error SnapAllocCore::RetainViewBuffer(SnapHandle *meta_hnd, uint32_t view,
                                      SnapHandle **out_view_handle) {
  if (meta_hnd == nullptr) {
    return Error::BAD_BUFFER;
  }

  SnapHandle *view_handle = nullptr;
  {
    std::lock_guard<std::mutex> meta_lock(ShardMutex(meta_hnd));
    auto buf = GetBufferFromHandleLocked(meta_hnd);
    if (buf == nullptr) {
      DLOGE("Retain MetaHandle before retaining auxillary view buffer");
      return Error::UNSUPPORTED;
    }

    view_handle = buf->CreateViewHandle(view);
    if (!view_handle) {
      return Error::UNSUPPORTED;
    }
  }

  Error err = Error::NONE;
  {
    std::lock_guard<std::mutex> view_lock(ShardMutex(view_handle));
    err = ImportHandleLocked(view_handle);
  }
  DLOGD_IF(enable_logs, "%s: line %d: registry_len %u", __FUNCTION__, __LINE__,
           yasvara_snap_core_registry_len());
  *out_view_handle = view_handle;
  return err;
}

Error SnapAllocCore::Release(SnapHandle *hnd) {
  if (hnd == nullptr) {
    return Error::BAD_BUFFER;
  }
  std::lock_guard<std::mutex> lock(ShardMutex(hnd));
  const uint64_t key = reinterpret_cast<uint64_t>(hnd);
  YasvaraSnapCoreEntry entry{};
  int32_t st = yasvara_snap_core_release_dec(key, &entry);
  if (st == YASVARA_SNAP_CORE_RELEASE_KEEP) {
    auto *buf = reinterpret_cast<SnapHandleInternal *>(entry.internal_handle);
    buf->DecRef();
    DLOGD_IF(enable_logs, "Not freeing - ref count > 0; fd %d metadata_fd %d", buf->fd(),
             buf->fd_metadata());
    return Error::BUF_NOT_FREED;
  }
  if (st == YASVARA_SNAP_CORE_RELEASE_FREE) {
    auto *buf = reinterpret_cast<SnapHandleInternal *>(entry.internal_handle);
    buf->DecRef();
    if (FreeBuffer(buf) == Error::NONE) {
      yasvara_snap_core_evict(key);
    } else {
      DLOGE("Failed to free buffer %p", buf);
      return Error::BAD_BUFFER;
    }
    DLOGD_IF(enable_logs, "%s: line %d: registry_len after freeing %u", __FUNCTION__, __LINE__,
             yasvara_snap_core_registry_len());
    return Error::NONE;
  }

  // Overflow fallback path (only reached when shard capacity was exceeded).
  auto buf = GetBufferFromHandleLocked(hnd);
  if (buf == nullptr) {
    DLOGE("Could not find handle: %p", hnd);
    return Error::BAD_BUFFER;
  }

  if (buf->DecRef()) {
    if (FreeBuffer(buf) == Error::NONE) {
      std::lock_guard<std::mutex> map_lock(handles_map_lock_);
      if (handles_map_.erase(hnd) > 0) {
        overflow_count_.fetch_sub(1, std::memory_order_release);
      }
    } else {
      DLOGE("Failed to free buffer %p", buf);
      return Error::BAD_BUFFER;
    }
  } else {
    DLOGD_IF(enable_logs, "Not freeing - ref count > 0; fd %d metadata_fd %d", buf->fd(),
             buf->fd_metadata());
    return Error::BUF_NOT_FREED;
  }
  return Error::NONE;
}

// Test note: check int for error, then check that void* base address is not null
Error SnapAllocCore::Lock(SnapHandle *hnd, vendor_qti_hardware_display_common_BufferUsage usage,
                          vendor_qti_hardware_display_common_Rect access_region,
                          uint64_t *base_addr) {
  // If buffer is not meant for CPU return err (fast reject before locking).
  if (!CpuCanAccess(usage)) {
    DLOGE("Lock failed - CPU can't access");
    return Error::BAD_VALUE;
  }
  if (hnd == nullptr) {
    DLOGE("Lock failed - no valid SnapHandleInternal");
    return Error::BAD_BUFFER;
  }

  std::lock_guard<std::mutex> lock(ShardMutex(hnd));
  auto buf = GetBufferFromHandleLocked(hnd);

  if (buf == nullptr) {
    DLOGE("Lock failed - no valid SnapHandleInternal");
    return Error::BAD_BUFFER;
  }
  DLOGD_IF(enable_logs,
           "SnapAllocCore lock format %d usage %lu uwidth %d uheight %d, access region right %d "
           "bottom %d",
           buf->format(), buf->usage(), buf->unaligned_width(), buf->unaligned_height(),
           access_region.right, access_region.bottom);

  if (!yasvara_snap_core_validate_access_region(
          access_region.left, access_region.top, access_region.right, access_region.bottom,
          buf->aligned_width_in_pixels(), buf->aligned_height())) {
    return Error::BAD_VALUE;
  }

  auto err = Error::NONE;
  if (buf->base() == 0) {
    // we need to map for real
    err = static_cast<Error>(MapBuffer(buf));
  }

  // Invalidate if CPU reads in software and there are non-CPU
  // writers. No need to do this for the metadata buffer as it is
  // only read/written in software.

  if (err == Error::NONE && (buf->flags() & PRIV_FLAGS_CACHED)) {
    if (mem_alloc_intf_->CleanBuffer(reinterpret_cast<void *>(buf->base()), buf->size(),
                                     CACHE_INVALIDATE, buf->fd())) {
      return Error::BAD_BUFFER;
    }
  }

  bool mark_flush = false;
  if (err == Error::NONE) {
    *base_addr = buf->base();
    DLOGD_IF(enable_logs, "SnapAllocCore::lock buf->base %lu", buf->base());

    // Mark the buffer to be flushed after CPU write.
    if (CpuCanWrite(usage)) {
      buf->flush() = true;
      mark_flush = true;
    }
  }
  buf->lock_count()++;
  yasvara_snap_core_lock_commit(reinterpret_cast<uint64_t>(hnd), mark_flush ? 1 : 0, nullptr);

  return err;
}

Error SnapAllocCore::Unlock(SnapHandle *hnd) {
  if (hnd == nullptr) {
    DLOGW("%s: A bad or an already unlocked buffer.", __FUNCTION__);
    return Error::BAD_BUFFER;
  }
  std::lock_guard<std::mutex> lock(ShardMutex(hnd));
  auto status = Error::NONE;
  const uint64_t key = reinterpret_cast<uint64_t>(hnd);

  YasvaraSnapCoreEntry entry{};
  int32_t cache_op = YASVARA_SNAP_CORE_CACHE_OP_NONE;
  int32_t st = yasvara_snap_core_unlock_check(key, &entry, &cache_op);
  if (st == YASVARA_SNAP_CORE_BAD_STATE) {
    DLOGW("%s: A bad or an already unlocked buffer.", __FUNCTION__);
    return Error::BAD_BUFFER;
  }
  if (st == YASVARA_SNAP_CORE_OK) {
    auto *buf = reinterpret_cast<SnapHandleInternal *>(entry.internal_handle);
    if (cache_op == YASVARA_SNAP_CORE_CACHE_OP_CLEAN) {
      if (mem_alloc_intf_->CleanBuffer(reinterpret_cast<void *>(buf->base()), buf->size(),
                                       CACHE_CLEAN, buf->fd()) != 0) {
        status = Error::BAD_BUFFER;
      }
      buf->flush() = false;
    } else if (cache_op == YASVARA_SNAP_CORE_CACHE_OP_READ_DONE) {
      if (mem_alloc_intf_->CleanBuffer(reinterpret_cast<void *>(buf->base()), buf->size(),
                                       CACHE_READ_DONE, buf->fd()) != 0) {
        status = Error::BAD_BUFFER;
      }
    }
    if (status == Error::NONE) {
      buf->lock_count() = buf->lock_count() - 1;
    }
    yasvara_snap_core_unlock_commit(key, cache_op == YASVARA_SNAP_CORE_CACHE_OP_CLEAN ? 1 : 0,
                                    status == Error::NONE ? 1 : 0);
    return status;
  }

  // Overflow fallback path.
  auto buf = GetBufferFromHandleLocked(hnd);
  if (buf == nullptr || buf->lock_count() <= 0) {
    DLOGW("%s: A bad or an already unlocked buffer.", __FUNCTION__);
    return Error::BAD_BUFFER;
  }

  // Avoid unlocking early for nested lock case
  if (buf->lock_count() == 1) {
    if (buf->flush()) {
      if (mem_alloc_intf_->CleanBuffer(reinterpret_cast<void *>(buf->base()), buf->size(),
                                       CACHE_CLEAN, buf->fd()) != 0) {
        status = Error::BAD_BUFFER;
      }
      buf->flush() = false;
    } else {
      if (mem_alloc_intf_->CleanBuffer(reinterpret_cast<void *>(buf->base()), buf->size(),
                                       CACHE_READ_DONE, buf->fd()) != 0) {
        status = Error::BAD_BUFFER;
      }
    }
  }

  buf->lock_count() = (status == Error::NONE) ? buf->lock_count() - 1 : buf->lock_count();

  return status;
}

Error SnapAllocCore::MapBuffer(SnapHandleInternal *hnd) {
  if (hnd == nullptr) {
    return Error::BAD_BUFFER;
  }

  hnd->base() = 0;
  if (mem_alloc_intf_->MapBuffer(reinterpret_cast<void **>(&hnd->base()), hnd->size(), hnd->fd()) !=
      0) {
    DLOGE("Failed to map buffer");
    return Error::BAD_BUFFER;
  }
  return Error::NONE;
}

Error SnapAllocCore::ValidateBufferSize(SnapHandle *hnd, BufferDescriptor desc) {
  if (hnd == nullptr) {
    return Error::BAD_BUFFER;
  }
  std::lock_guard<std::mutex> lock(ShardMutex(hnd));
  auto buf = GetBufferFromHandleLocked(hnd);
  if (buf == nullptr) {
    return Error::BAD_BUFFER;
  }

  // Pass descriptor into constraint manager, verify size is same as handle size
  AllocData ad;
  vendor_qti_hardware_display_common_BufferLayout layout;
  BufferDescriptor out_desc;

  int out_priv_flags = 0;
  int ret = constraint_mgr_->GetAllocationData(desc, &ad, &layout, &out_desc, &out_priv_flags);
  (void)ret;
  int aligned_width_in_pixels = 0;
  constraint_mgr_->ConvertAlignedWidthFromBytesToPixels(
      out_desc.format, layout.aligned_width_in_bytes, &aligned_width_in_pixels);

  auto fd_size = static_cast<int64_t>(lseek(buf->fd(), 0, SEEK_END));
  int32_t vrc = yasvara_snap_core_validate_buffer_size(
      aligned_width_in_pixels, layout.aligned_height, fd_size, static_cast<uint64_t>(ad.size));
  if (vrc == YASVARA_SNAP_CORE_BAD_STATE) {
    DLOGE("%s: Allocation size overflow", __FUNCTION__);
    return Error::BAD_BUFFER;
  }
  if (vrc != YASVARA_SNAP_CORE_OK) {
    DLOGE("%s: FD size %lld does not match expected allocation size %u, buf->size %u", __FUNCTION__,
          static_cast<long long>(fd_size), ad.size, buf->size());
    return Error::BAD_VALUE;
  }
  return Error::NONE;
}

Error SnapAllocCore::FlushLockedBuffer(SnapHandle *hnd) {
  if (hnd == nullptr) {
    DLOGW("%s: A bad or an unlocked buffer.", __FUNCTION__);
    return Error::BAD_BUFFER;
  }
  std::lock_guard<std::mutex> lock(ShardMutex(hnd));
  auto status = Error::NONE;

  SnapHandleInternal *buf = nullptr;
  YasvaraSnapCoreEntry entry{};
  int32_t st = yasvara_snap_core_check_locked(reinterpret_cast<uint64_t>(hnd), &entry);
  if (st == YASVARA_SNAP_CORE_BAD_STATE) {
    DLOGW("%s: A bad or an unlocked buffer.", __FUNCTION__);
    return Error::BAD_BUFFER;
  }
  if (st == YASVARA_SNAP_CORE_OK) {
    buf = reinterpret_cast<SnapHandleInternal *>(entry.internal_handle);
  } else {
    buf = GetBufferFromHandleLocked(hnd);
    if (buf == nullptr || buf->lock_count() <= 0) {
      DLOGW("%s: A bad or an unlocked buffer.", __FUNCTION__);
      return Error::BAD_BUFFER;
    }
  }
  if (mem_alloc_intf_->CleanBuffer(reinterpret_cast<void *>(buf->base()), buf->size(), CACHE_CLEAN,
                                   buf->fd()) != 0) {
    status = Error::BAD_BUFFER;
  }

  return status;
}

Error SnapAllocCore::RereadLockedBuffer(SnapHandle *hnd) {
  if (hnd == nullptr) {
    DLOGW("%s: A bad or an unlocked buffer.", __FUNCTION__);
    return Error::BAD_BUFFER;
  }
  std::lock_guard<std::mutex> lock(ShardMutex(hnd));
  auto status = Error::NONE;

  SnapHandleInternal *buf = nullptr;
  YasvaraSnapCoreEntry entry{};
  int32_t st = yasvara_snap_core_check_locked(reinterpret_cast<uint64_t>(hnd), &entry);
  if (st == YASVARA_SNAP_CORE_BAD_STATE) {
    DLOGW("%s: A bad or an unlocked buffer.", __FUNCTION__);
    return Error::BAD_BUFFER;
  }
  if (st == YASVARA_SNAP_CORE_OK) {
    buf = reinterpret_cast<SnapHandleInternal *>(entry.internal_handle);
  } else {
    buf = GetBufferFromHandleLocked(hnd);
    if (buf == nullptr || buf->lock_count() <= 0) {
      DLOGW("%s: A bad or an unlocked buffer.", __FUNCTION__);
      return Error::BAD_BUFFER;
    }
  }
  if (mem_alloc_intf_->CleanBuffer(reinterpret_cast<void *>(buf->base()), buf->size(),
                                   CACHE_INVALIDATE, buf->fd()) != 0) {
    status = Error::BAD_BUFFER;
  }

  return status;
}

Error SnapAllocCore::ImportHandleLocked(SnapHandle *hnd) {
  if (hnd == nullptr) {
    DLOGE("Invalid SnapHandle");
    return Error::BAD_BUFFER;
  }

  if (SnapHandleInternal::validate(hnd) != 0) {
    DLOGE("ImportHandleLocked: Invalid handle: %p", hnd);
    FreeBuffer(static_cast<SnapHandleInternal *>(hnd));
    return Error::BAD_BUFFER;
  }

  SnapHandleInternal *snap_hnd = static_cast<SnapHandleInternal *>(hnd);

  DLOGD_IF(enable_logs,
           "id %lu aligned width %d aligned height %d, input width %d  input height %d "
           "format out %d size %d, usage %lu",
           snap_hnd->id(), snap_hnd->aligned_width_in_bytes(), snap_hnd->aligned_height(),
           snap_hnd->unaligned_width(), snap_hnd->unaligned_height(), snap_hnd->format(),
           snap_hnd->size(), snap_hnd->usage());

  DLOGD_IF(enable_logs, "Importing handle with id %lu", snap_hnd->id());
  if (mem_alloc_intf_->ImportBuffer(snap_hnd->fd()) < 0) {
    DLOGE("Failed to import buffer: hnd: %p, fd:%d, id:%lu", snap_hnd, snap_hnd->fd(),
          snap_hnd->id());
    FreeBuffer(snap_hnd);
    return Error::BAD_BUFFER;
  }

  if (mem_alloc_intf_->ImportBuffer(snap_hnd->fd_metadata()) < 0) {
    DLOGE("Failed to import metadata buffer: hnd: %p, fd:%d, id:%lu", snap_hnd,
          snap_hnd->fd_metadata(), snap_hnd->id());
    FreeBuffer(snap_hnd);
    return Error::BAD_BUFFER;
  }
  // Initialize members that aren't transported
  snap_hnd->size() = static_cast<unsigned int>(lseek(snap_hnd->fd(), 0, SEEK_END));
  snap_hnd->base() = 0;
  snap_hnd->base_metadata() = 0;
  snap_hnd->ResetRefCount();
  snap_hnd->IncRef();
  DLOGD_IF(enable_logs, "snap_hnd ref count in ImportHandleLocked %d", snap_hnd->GetRefCount());
  if (metadata_mgr_->ValidateAndMap(snap_hnd)) {
    DLOGE("Failed to map metadata: hnd: %p, fd:%d, id:%lu", snap_hnd, snap_hnd->fd(),
          snap_hnd->id());
    FreeBuffer(snap_hnd);
    return Error::BAD_BUFFER;
  }

  RegisterHandleLocked(hnd, snap_hnd);
  /* TODO - tracking allocated mem
  allocated_ += hnd->size();
  if (allocated_ >= kAllocThreshold) {
    kAllocThreshold += kMemoryOffset;
    BuffersDump();
  }*/
  return Error::NONE;
}

void SnapAllocCore::RegisterHandleLocked(SnapHandle *public_hnd, SnapHandleInternal *snap_hnd) {
  if (snap_hnd->base_metadata()) {
    if (snap_hnd->reserved_size() > 0) {
      snap_hnd->reserved_region_base() =
          reinterpret_cast<uint64_t>(snap_hnd->base_metadata() + sizeof(SnapMetadata));
    } else {
      snap_hnd->reserved_region_base() = 0;
    }

    if (snap_hnd->custom_content_md_reserved_size() > 0) {
      snap_hnd->custom_content_md_region_base() = reinterpret_cast<uint64_t>(
          snap_hnd->base_metadata() + sizeof(SnapMetadata) + snap_hnd->reserved_size());
    } else {
      snap_hnd->custom_content_md_region_base() = 0;
    }
  }
  int32_t rc = yasvara_snap_core_register(reinterpret_cast<uint64_t>(public_hnd),
                                          reinterpret_cast<uint64_t>(snap_hnd),
                                          snap_hnd->GetRefCount());
  if (rc == YASVARA_SNAP_CORE_OVERFLOW) {
    std::lock_guard<std::mutex> lock(handles_map_lock_);
    if (handles_map_.emplace(std::make_pair(public_hnd, snap_hnd)).second) {
      overflow_count_.fetch_add(1, std::memory_order_release);
    }
  }
}

Error SnapAllocCore::IsSupported(BufferDescriptor desc, bool *is_supported) {
  std::vector<SnapHandleInternal *> handles;
  auto err = Allocate(desc, 1, &handles, true);
  *is_supported = (err == Error::NONE) ? true : false;
  return Error::NONE;
}

Error SnapAllocCore::GetMetadata(SnapHandle *hnd,
                                 vendor_qti_hardware_display_common_MetadataType type, void *out) {
  if (!hnd) {
    DLOGE("%s: Invalid handle", __FUNCTION__);
    return Error::BAD_BUFFER;
  }
  std::lock_guard<std::mutex> lock(ShardMutex(hnd));
  auto buf = GetBufferFromHandleLocked(hnd);
  if (buf == nullptr) {
    DLOGW("%s: Unable to get locked buffer", __FUNCTION__);
    return Error::BAD_BUFFER;
  }
  auto err = metadata_mgr_->ValidateAndMap(buf);
  if (err != 0) {
    DLOGE("%s: ValidateAndMap failed", __FUNCTION__);
    return Error::UNSUPPORTED;
  }
  return metadata_mgr_->Get(buf, type, out);
}

Error SnapAllocCore::SetMetadata(SnapHandle *hnd,
                                 vendor_qti_hardware_display_common_MetadataType type, void *in) {
  if (!hnd) {
    DLOGE("%s: Invalid handle", __FUNCTION__);
    return Error::BAD_BUFFER;
  }
  std::lock_guard<std::mutex> lock(ShardMutex(hnd));
  auto buf = GetBufferFromHandleLocked(hnd);
  if (buf == nullptr) {
    DLOGW("%s: Unable to get locked buffer", __FUNCTION__);
    return Error::BAD_BUFFER;
  }
  auto err = metadata_mgr_->ValidateAndMap(buf);
  if (err != 0) {
    DLOGE("%s: ValidateAndMap failed", __FUNCTION__);
    return Error::UNSUPPORTED;
  }

  return metadata_mgr_->Set(buf, type, in);
}

Error SnapAllocCore::GetFromBufferDescriptor(BufferDescriptor desc,
                                             vendor_qti_hardware_display_common_MetadataType type,
                                             void *out) {
  return metadata_mgr_->GetFromBufferDescriptor(desc, type, out);
}

Error SnapAllocCore::DumpBuffer(SnapHandle *hnd) {
  return Error::UNSUPPORTED;
}

// This may need to call metadata_mgr_->DumpBuffer with each handle in the map
// as metadata manager would not be aware of all the buffers
Error SnapAllocCore::DumpBuffers() {
  return Error::UNSUPPORTED;
}

Error SnapAllocCore::GetMetadataState(SnapHandle *hnd,
                                 vendor_qti_hardware_display_common_MetadataType type, bool *out) {
  if (!hnd) {
    DLOGE("%s: Invalid handle", __FUNCTION__);
    return Error::BAD_BUFFER;
  }
  std::lock_guard<std::mutex> lock(ShardMutex(hnd));
  auto buf = GetBufferFromHandleLocked(hnd);
  if (buf == nullptr) {
    DLOGW("%s: Unable to get locked buffer", __FUNCTION__);
    return Error::BAD_BUFFER;
  }
  auto err = metadata_mgr_->ValidateAndMap(buf);
  if (err != 0) {
    DLOGE("%s: ValidateAndMap failed", __FUNCTION__);
    return Error::UNSUPPORTED;
  }
  return metadata_mgr_->GetMetadataState(buf, type, out);
}

}  // namespace snapalloc
