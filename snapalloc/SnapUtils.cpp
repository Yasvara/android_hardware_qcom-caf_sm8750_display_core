// Copyright (c) 2023-2024 Qualcomm Innovation Center, Inc. All rights reserved.
// SPDX-License-Identifier: BSD-3-Clause-Clear

#include "SnapUtils.h"
#include "yasvara_snap_handle_rs.h"

static_assert(sizeof(vendor_qti_hardware_display_common_KeyValuePair) ==
                  sizeof(YasSnapKeyValuePair),
              "KeyValuePair ABI mismatch with YasSnapKeyValuePair");

uint64_t GetPixelFormatModifier(BufferDescriptor desc) {
  if (desc.additionalOptions.empty()) {
    return 0;
  }
  return yas_snap_find_pixel_format_modifier(
      reinterpret_cast<const YasSnapKeyValuePair *>(desc.additionalOptions.data()),
      desc.additionalOptions.size());
}

bool CpuCanRead(vendor_qti_hardware_display_common_BufferUsage usage) {
  return yas_snap_usage_cpu_can_read(static_cast<uint64_t>(usage));
}

bool CpuCanWrite(vendor_qti_hardware_display_common_BufferUsage usage) {
  return yas_snap_usage_cpu_can_write(static_cast<uint64_t>(usage));
}

bool CpuCanAccess(vendor_qti_hardware_display_common_BufferUsage usage) {
  return yas_snap_usage_cpu_can_access(static_cast<uint64_t>(usage));
}

static inline bool EvalFormatTraitResult(vendor_qti_hardware_display_common_PixelFormat format,
                                         int32_t rc) {
  if (rc < 0) {
    DLOGW("Format %lu not found in format traits map", static_cast<unsigned long>(format));
    return false;
  }
  return rc > 0;
}

bool IsUbwcSupported(vendor_qti_hardware_display_common_PixelFormat format) {
  return EvalFormatTraitResult(format,
                               yas_snap_format_is_ubwc_supported(static_cast<uint32_t>(format)));
}

bool IsTileRendered(vendor_qti_hardware_display_common_PixelFormat format) {
  return EvalFormatTraitResult(format,
                               yas_snap_format_is_tile_rendered(static_cast<uint32_t>(format)));
}

bool IsAstc(vendor_qti_hardware_display_common_PixelFormat format) {
  return EvalFormatTraitResult(format, yas_snap_format_is_astc(static_cast<uint32_t>(format)));
}

bool IsRgb(vendor_qti_hardware_display_common_PixelFormat format) {
  return EvalFormatTraitResult(format, yas_snap_format_is_rgb(static_cast<uint32_t>(format)));
}

bool IsYuv(vendor_qti_hardware_display_common_PixelFormat format) {
  return EvalFormatTraitResult(format, yas_snap_format_is_yuv(static_cast<uint32_t>(format)));
}

bool IsGpuDepthStencil(vendor_qti_hardware_display_common_PixelFormat format) {
  return EvalFormatTraitResult(format,
                               yas_snap_format_is_gpu_depth_stencil(static_cast<uint32_t>(format)));
}

bool CheckWidthConstraints(vendor_qti_hardware_display_common_PixelFormat format, int width) {
  const int32_t rc =
      yas_snap_check_width_constraints(static_cast<uint32_t>(format), static_cast<int32_t>(width));
  if (rc > 0) {
    return true;
  }
  if (rc == 0) {
    DLOGE("Width is odd for format %lu", static_cast<unsigned long>(format));
  } else {
    DLOGW("Format %lu not found in format traits map", static_cast<unsigned long>(format));
  }
  return false;
}

bool CheckHeightConstraints(vendor_qti_hardware_display_common_PixelFormat format, int height) {
  const int32_t rc = yas_snap_check_height_constraints(static_cast<uint32_t>(format),
                                                       static_cast<int32_t>(height));
  if (rc > 0) {
    return true;
  }
  if (rc == 0) {
    DLOGE("Height is odd for format %lu", static_cast<unsigned long>(format));
  } else {
    DLOGW("Format %lu not found in format traits map", static_cast<unsigned long>(format));
  }
  return false;
}
