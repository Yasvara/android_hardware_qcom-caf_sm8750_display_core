// Copyright (c) 2023-2024 Qualcomm Innovation Center, Inc. All rights reserved.
// SPDX-License-Identifier: BSD-3-Clause-Clear

#include "UBWCPolicy.h"

#include <fstream>
#include <iostream>

#include "SnapConstraintDefs.h"
#include "SnapTypes.h"
#include "SnapUtils.h"
#include "yasvara_snap_ubwc_rs.h"

namespace snapalloc {
UBWCPolicy *UBWCPolicy::instance_{nullptr};
std::mutex UBWCPolicy::ubwc_policy_mutex_;

UBWCPolicy::UBWCPolicy(
    std::map<vendor_qti_hardware_display_common_PixelFormat, FormatData> format_data_map) {
  constraint_parser_ = SnapConstraintParser::GetInstance();
  graphics_provider_ = GraphicsConstraintProvider::GetInstance(format_data_map);
  debug_ = Debug::GetInstance();
}

UBWCPolicy *UBWCPolicy::GetInstance(
    std::map<vendor_qti_hardware_display_common_PixelFormat, FormatData> format_data_map) {
  std::lock_guard<std::mutex> lock(ubwc_policy_mutex_);

  if (instance_ == nullptr) {
    instance_ = new UBWCPolicy(format_data_map);
    instance_->Init(format_data_map);
  }
  return instance_;
}

void UBWCPolicy::Init(
    std::map<vendor_qti_hardware_display_common_PixelFormat, FormatData> format_data_map) {
  if (!format_data_map.empty()) {
    format_data_map_ = format_data_map;
  } else {
    constraint_parser_->ParseFormats(&format_data_map_);
  }
#ifndef __ANDROID__
  constraint_parser_->ParseAlignments("/vendor/etc/display/ubwc_alignments.json",
                                      &constraint_set_map_);
#endif
}

bool UBWCPolicy::IsUBWCAlloc(BufferDescriptor desc) {
  const uint32_t modifier = static_cast<uint32_t>(GetPixelFormatModifier(desc));
  const uint32_t decision = yas_ubwc_check_alloc(
      static_cast<uint32_t>(desc.format), static_cast<uint64_t>(desc.usage),
      modifier, debug_->IsUBWCDisabled());
  if (decision == YAS_UBWC_ALLOC_ALLOW) {
    if (modifier ==
        static_cast<uint32_t>(vendor_qti_hardware_display_common_PixelFormatModifier::
                                  PIXEL_FORMAT_MODIFIER_EXPLICIT_UBWC)) {
      DLOGD_IF(enable_logs, "%s - Explicit ubwc format %d passed by the clients", __FUNCTION__,
               desc.format);
    }
    return true;
  }
  if (decision == YAS_UBWC_ALLOC_NEED_GPU_CHECK) {
    vendor_qti_hardware_display_common_PixelFormatModifier pixel_format_modifier =
        static_cast<vendor_qti_hardware_display_common_PixelFormatModifier>(modifier);
    return graphics_provider_->IsUBWCSupportedByGPU(desc.format, pixel_format_modifier);
  }
  return false;
}

vendor_qti_hardware_display_common_Compression UBWCPolicy::GetUBWCScheme(
    vendor_qti_hardware_display_common_PixelFormat format,
    vendor_qti_hardware_display_common_BufferUsage usage) {
#ifdef DRM_FORMAT_MOD_QCOM_LOSSY_8_5
  const bool lossy_supported = true;
#else
  const bool lossy_supported = false;
#endif
  return static_cast<vendor_qti_hardware_display_common_Compression>(
      yas_ubwc_get_scheme(static_cast<uint32_t>(format), static_cast<uint64_t>(usage),
                          lossy_supported));
}

uint64_t UBWCPolicy::GetMetaPlaneSize(uint64_t width, uint64_t height, uint32_t block_width,
                                      uint32_t block_height, uint64_t stride_align,
                                      uint64_t scanline_align, uint64_t size_align) {
  uint64_t size = yas_ubwc_meta_plane_size(width, height, block_width, block_height, stride_align,
                                           scanline_align, size_align);
  if (size == 0 && width > 0 && height > 0) {
    DLOGW("%s: Size overflow or invalid alignment! %lu x %lu", __FUNCTION__,
          static_cast<unsigned long>(width), static_cast<unsigned long>(height));
  }
  return size;
}

int UBWCPolicy::GetBatchSize(vendor_qti_hardware_display_common_PixelFormatModifier modifier) {
  return yas_ubwc_get_batch_size(static_cast<uint32_t>(modifier));
}

int UBWCPolicy::OffTargetAlloc(BufferDescriptor desc, AllocData *out_ad,
                               vendor_qti_hardware_display_common_BufferLayout *out_layout) {
  if (format_data_map_.find(desc.format) == format_data_map_.end()) {
    DLOGE("Could not find entry for format", static_cast<uint64_t>(desc.format));
    return Error::UNSUPPORTED;
  }

  FormatData format_data = format_data_map_.at(desc.format);
  // TODO: Truncation possible - update for off-target tests
  uint32_t bpp = (format_data.bits_per_pixel) / 8;
  if (format_data.planes.size() > QTI_MAX_NUM_PLANES) {
    DLOGE("Format data plane count %d exceeds max", format_data.planes.size());
    return Error::UNSUPPORTED;
  }

  BufferConstraints ubwc_constraints;

  if (constraint_set_map_.empty()) {
    DLOGE("Constraint set map is empty");
    return Error::NO_RESOURCES;
  }
  if (constraint_set_map_.find(desc.format) != constraint_set_map_.end()) {
    ubwc_constraints = constraint_set_map_.at(desc.format);
  } else {
    DLOGE("%s: could not find entry for format %lu", __FUNCTION__,
          static_cast<uint64_t>(desc.format));
    return Error::UNSUPPORTED;
  }
  if (ubwc_constraints.planes.empty()) {
    DLOGE("Alignment data is not present for the format %d", static_cast<uint64_t>(desc.format));
    return Error::UNSUPPORTED;
  }

  // Buffer size calculations
  int buffer_size = 0;
  for (auto const &plane_constraints : ubwc_constraints.planes) {
    uint64_t plane_size = 0;

    if (plane_constraints.components[0] == PLANE_LAYOUT_COMPONENT_TYPE_META) {
      plane_size = GetMetaPlaneSize(
          desc.width, desc.height, plane_constraints.block_width, plane_constraints.block_height,
          plane_constraints.stride.horizontal_stride_align,
          plane_constraints.scanline.scanline_align, ubwc_constraints.size_align_bytes);
    } else {
      OVERFLOW_ERR_RETURN(desc.width, bpp, OverflowType::MUL);
      OVERFLOW_ERR_RETURN(
          (ALIGN(desc.width * bpp, plane_constraints.stride.horizontal_stride_align)),
          (ALIGN(desc.height, plane_constraints.scanline.scanline_align)), OverflowType::MUL);
      plane_size =
          ALIGN(((ALIGN(desc.width * bpp, plane_constraints.stride.horizontal_stride_align)) *
                 (ALIGN(desc.height, plane_constraints.scanline.scanline_align))),
                ubwc_constraints.size_align_bytes);
    }
    buffer_size += plane_size;
  }
  out_ad->size = buffer_size;

  // Plane Layout
  out_layout->bpp = bpp;
  out_layout->plane_count = format_data.planes.size();
  for (int plane_index = 0; plane_index < format_data.planes.size(); plane_index++) {
    // Populate fixed data
    out_layout->planes[plane_index].component_count =
        format_data.planes[plane_index].components.size();
    for (int j = 0; j < out_layout->planes[plane_index].component_count; j++) {
      out_layout->planes[plane_index].components[j].type =
          format_data.planes[plane_index].components[j].type;
      out_layout->planes[plane_index].components[j].size_in_bits =
          format_data.planes[plane_index].components[j].size_in_bits;
      out_layout->planes[plane_index].components[j].offset_in_bits =
          format_data.planes[plane_index].components[j].offset_in_bits;
    }
    out_layout->planes[plane_index].sample_increment_bits =
        format_data.planes[plane_index].sample_increment_bits;
    out_layout->planes[plane_index].horizontal_subsampling =
        format_data.planes[plane_index].horizontal_subsampling;
    out_layout->planes[plane_index].vertical_subsampling =
        format_data.planes[plane_index].vertical_subsampling;
    PlaneConstraints plane_layout_constraint = ubwc_constraints.planes.at(plane_index);
    // TODO: factor in subsampling here - off-target tests
    OVERFLOW_ERR_RETURN(desc.width, bpp, OverflowType::MUL);
    out_layout->planes[plane_index].horizontal_stride_in_bytes =
        ALIGN(desc.width * bpp, plane_layout_constraint.stride.horizontal_stride);
    // TODO: factor in subsampling here - off-target tests
    OVERFLOW_ERR_RETURN(desc.height, bpp, OverflowType::MUL);
    out_layout->planes[plane_index].scanlines =
        ALIGN(desc.height * bpp, plane_layout_constraint.scanline.scanline);
    out_layout->planes[plane_index].size_in_bytes =
        ALIGN((out_layout->planes[plane_index].horizontal_stride_in_bytes *
               out_layout->planes[plane_index].scanlines),
              plane_layout_constraint.size_align);
  }
  out_layout->aligned_width_in_bytes = out_layout->planes[0].horizontal_stride_in_bytes;
  out_layout->aligned_height = out_layout->planes[0].scanlines;
  return 0;
}

Error UBWCPolicy::GetUBWCAlloc(BufferDescriptor desc, UBWCCapabilities caps, AllocData *out_ad,
                               vendor_qti_hardware_display_common_BufferLayout *out_layout) {
  (void)desc;
  (void)caps;

#ifdef DRM_FORMAT_MOD_QCOM_LOSSY_8_5
  if ((desc.usage & vendor_qti_hardware_display_common_BufferUsage::COMPOSER_CLIENT_TARGET) &&
      ((desc.usage & vendor_qti_hardware_display_common_BufferUsage::QTI_ALLOC_UBWC_L_8_TO_5) ||
      (desc.usage & vendor_qti_hardware_display_common_BufferUsage::QTI_ALLOC_UBWC_L_2_TO_1))) {
    DLOGE("Lossy not supported for framebuffer target");
    return Error::UNSUPPORTED;
  }
#endif

#ifdef __ANDROID__
  if (format_data_map_.empty()) {
    DLOGE("Error while reading the format data");
    return Error::UNSUPPORTED;
  }

  if (format_data_map_.find(desc.format) == format_data_map_.end()) {
    DLOGE("%s: could not find entry for format %lu", __FUNCTION__,
          static_cast<uint64_t>(desc.format));
    return Error::UNSUPPORTED;
  }

  FormatData format_data = format_data_map_.at(desc.format);
  // TODO: Truncation possible if not divisible by 8
  out_layout->bpp = format_data.bits_per_pixel / 8;
  if (format_data.planes.size() > QTI_MAX_NUM_PLANES) {
    DLOGE("Format data plane count %d exceeds max", format_data.planes.size());
    return Error::BAD_VALUE;
  }
  int interlaced = 0;
  for (auto &type : desc.additionalOptions) {
    if (std::strcmp(type.key, "interlaced") == 0) {
      if (type.value == 1) {
        interlaced = 1;
      }
    }
  }

  const uint32_t modifier = static_cast<uint32_t>(GetPixelFormatModifier(desc));
#ifdef DRM_FORMAT_MOD_QCOM_LOSSY_8_5
  const bool lossy_supported = true;
#else
  const bool lossy_supported = false;
#endif
#ifdef TARGET_INCLUDES_NEO
  const bool include_4r = false;
#else
  const bool include_4r = true;
#endif

  YasUbwcLayoutResult ubwc_layout = {};
  const int32_t layout_status = yas_ubwc_compute_layout(
      static_cast<uint32_t>(desc.format), static_cast<uint64_t>(desc.usage), modifier,
      static_cast<uint32_t>(desc.width), static_cast<uint32_t>(desc.height),
      static_cast<uint32_t>(out_layout->bpp), interlaced != 0, lossy_supported, include_4r,
      &ubwc_layout);

  if (layout_status == YAS_UBWC_LAYOUT_UNSUPPORTED) {
    DLOGE("Lossy or format not supported for UBWC allocation");
    return Error::UNSUPPORTED;
  }
  if (layout_status == YAS_UBWC_LAYOUT_BAD_VALUE || layout_status == YAS_UBWC_LAYOUT_OVERFLOW) {
    DLOGE("Overflow or invalid dimensions in UBWC layout calculation");
    return Error::BAD_VALUE;
  }

  if (layout_status == YAS_UBWC_LAYOUT_OK) {
    // Double the number of planes to account for meta planes
    out_layout->plane_count = format_data.planes.size() * 2;
    out_ad->size = ubwc_layout.alloc_size_bytes;

    // Buffer layout populated from zero-alloc Rust NEON layout result
    for (size_t plane_index = 0; plane_index < format_data.planes.size(); plane_index++) {
      const size_t meta_plane_index = plane_index + format_data.planes.size();
      const size_t data_plane_index = plane_index;
      // Populate fixed data
      out_layout->planes[data_plane_index].component_count =
          format_data.planes[plane_index].components.size();
      out_layout->planes[meta_plane_index].component_count =
          format_data.planes[plane_index].components.size() + 1;
      for (int j = 0; j < out_layout->planes[data_plane_index].component_count; j++) {
        out_layout->planes[meta_plane_index].components[j].type =
            format_data.planes[plane_index].components[j].type;
        out_layout->planes[data_plane_index].components[j].type =
            format_data.planes[plane_index].components[j].type;
        out_layout->planes[data_plane_index].components[j].size_in_bits =
            format_data.planes[plane_index].components[j].size_in_bits;
        out_layout->planes[data_plane_index].components[j].offset_in_bits =
            format_data.planes[plane_index].components[j].offset_in_bits;
      }
      // Set last component in meta plane to META
      out_layout->planes[meta_plane_index]
          .components[out_layout->planes[meta_plane_index].component_count - 1]
          .type = PLANE_LAYOUT_COMPONENT_TYPE_META;

      out_layout->planes[data_plane_index].sample_increment_bits =
          format_data.planes[plane_index].sample_increment_bits;
      out_layout->planes[data_plane_index].horizontal_subsampling =
          format_data.planes[plane_index].horizontal_subsampling;
      out_layout->planes[data_plane_index].vertical_subsampling =
          format_data.planes[plane_index].vertical_subsampling;

      vendor_qti_hardware_display_common_PlaneLayoutComponentType component_type =
          format_data.planes[plane_index].components[0].type;
      const YasUbwcPlaneMetrics *pm = nullptr;
      switch (component_type) {
        case PLANE_LAYOUT_COMPONENT_TYPE_Y:
        case PLANE_LAYOUT_COMPONENT_TYPE_R:
        case PLANE_LAYOUT_COMPONENT_TYPE_G:
        case PLANE_LAYOUT_COMPONENT_TYPE_B:
        case PLANE_LAYOUT_COMPONENT_TYPE_A:
          pm = &ubwc_layout.planes[0];
          break;
        case PLANE_LAYOUT_COMPONENT_TYPE_CB:
        case PLANE_LAYOUT_COMPONENT_TYPE_CR:
          pm = &ubwc_layout.planes[1];
          break;
        default:
          break;
      }
      if (pm != nullptr) {
        out_layout->planes[data_plane_index].horizontal_stride_in_bytes = pm->data_stride_bytes;
        out_layout->planes[data_plane_index].scanlines = pm->data_scanlines;
        out_layout->planes[data_plane_index].size_in_bytes = pm->data_size_bytes;
        out_layout->planes[data_plane_index].offset_in_bytes = pm->data_offset_bytes;
        out_layout->planes[meta_plane_index].horizontal_stride_in_bytes = pm->meta_stride_bytes;
        out_layout->planes[meta_plane_index].scanlines = pm->meta_scanlines;
        out_layout->planes[meta_plane_index].size_in_bytes = pm->meta_size_bytes;
        out_layout->planes[meta_plane_index].offset_in_bytes = pm->meta_offset_bytes;
      }
      DLOGD_IF(enable_logs, "Meta plane size %d, data plane size %d",
               out_layout->planes[meta_plane_index].size_in_bytes,
               out_layout->planes[data_plane_index].size_in_bytes);
    }

    out_layout->size_in_bytes = ubwc_layout.layout_size_bytes;
    out_layout->aligned_width_in_bytes = ubwc_layout.aligned_width_bytes;
    DLOGD_IF(enable_logs, "out_layout->aligned_width_in_bytes %d, out_layout->size_in_bytes %d",
             out_layout->aligned_width_in_bytes, out_layout->size_in_bytes);
    out_layout->aligned_height = ubwc_layout.aligned_height;
  } else {
    // TODO: meta plane handling (if needed)
    DLOGD_IF(enable_logs, "using graphics to get UBWC allocation");
    vendor_qti_hardware_display_common_PixelFormatModifier pixel_format_modifier =
        static_cast<vendor_qti_hardware_display_common_PixelFormatModifier>(
            GetPixelFormatModifier(desc));
    if (graphics_provider_->IsUBWCSupportedByGPU(desc.format, pixel_format_modifier)) {
      int size = 0;
      if (graphics_provider_ != nullptr) {
        vendor_qti_hardware_display_common_GraphicsMetadata graphics_metadata;

        int ret = graphics_provider_->GetInitialMetadata(desc, &graphics_metadata, true);
        if (!ret) {
          size = graphics_provider_->AdrenoGetAlignedGpuBufferSize(graphics_metadata.data);
          if (size > 0)
            out_ad->size = size;
        }
      }

      // Plane layout
      BufferConstraints data;
      int status = 0;
      status = graphics_provider_->BuildConstraints(desc, &data);
      if (status != 0) {
        DLOGE("Error while getting constraints from graphics libs");
        return Error::NO_RESOURCES;
      }
      out_layout->plane_count = format_data.planes.size();
      for (int plane_index = 0; plane_index < format_data.planes.size(); plane_index++) {
        vendor_qti_hardware_display_common_PlaneLayout *plane_data =
            &out_layout->planes[plane_index];
        PlaneLayoutData plane = format_data.planes[plane_index];
        plane_data->sample_increment_bits = plane.sample_increment_bits;
        plane_data->horizontal_subsampling = plane.horizontal_subsampling;
        plane_data->vertical_subsampling = plane.vertical_subsampling;
        PlaneConstraints plane_constraint = data.planes.at(plane_index);
        plane_data->horizontal_stride_in_bytes = plane_constraint.stride.horizontal_stride;
        plane_data->scanlines = plane_constraint.scanline.scanline;

        // TODO: need to get size directly from graphics here, or do stride * scanlines
        plane_data->size_in_bytes = size;
        plane_data->component_count = format_data.planes[plane_index].components.size();
        DLOGD_IF(enable_logs, "size %d", plane_data->size_in_bytes);
        for (int j = 0; j < plane.components.size(); j++) {
          auto component = plane.components[j];
          plane_data->components[j].type = component.type;
          plane_data->components[j].offset_in_bits = component.offset_in_bits;
          plane_data->components[j].size_in_bits = component.size_in_bits;
        }
      }
      out_layout->aligned_width_in_bytes = out_layout->planes[0].horizontal_stride_in_bytes;
      out_layout->aligned_height = out_layout->planes[0].scanlines;
      out_layout->size_in_bytes = size;
      DLOGD_IF(enable_logs, "aligned_width_in_bytes %d aligned_height %d, size %d",
               out_layout->aligned_width_in_bytes, out_layout->aligned_height, size);
    } else {
      DLOGE("%s Format 0x%x is not supported by GPU for UBWC policy", __FUNCTION__,
            static_cast<int>(desc.format));
      return Error::UNSUPPORTED;
    }
  }

  if (interlaced) {
    vendor_qti_hardware_display_common_BufferLayout temp_layout = *out_layout;
    if (IsYuv(desc.format)) {
      // In interlaced & compressed case plane count is 8 then plane_info[0], plane_info[1],
      // plane_info[4] & plane_info[5] will contain info about Y_plane, UV_plane, Y_plane
      // & UV_plane. Remaining plane will contain info about the meta planes. Calculate the
      // offset values accordingly
      out_layout->plane_count = temp_layout.plane_count * 2;
      int field_base = temp_layout.planes[1].offset_in_bytes + temp_layout.planes[1].size_in_bytes;
      for (int plane_count = 0; plane_count < temp_layout.plane_count; plane_count++) {
        out_layout->planes[plane_count] = temp_layout.planes[plane_count];
        out_layout->planes[plane_count + temp_layout.plane_count] = temp_layout.planes[plane_count];
        out_layout->planes[plane_count + temp_layout.plane_count].offset_in_bytes += field_base;
      }
    }
  }

  return Error::NONE;
#endif

  // Off-target testing
  int status = OffTargetAlloc(desc, out_ad, out_layout);
  if (status) {
    DLOGE("Failed to allocate using off-target alignments");
    return Error::BAD_VALUE;
  }
  return Error::NONE;
}
}  // namespace snapalloc
