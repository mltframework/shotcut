/*
 * Copyright (c) 2026 Meltytech, LLC
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#ifndef VULKANPREVIEW_P_H
#define VULKANPREVIEW_P_H

#include "vulkanpreview.h"

// Shared by the preview and its renderer. The public header does not mention
// MLT's export types, which are absent on MLT master.
#ifdef SHOTCUT_VULKAN_PREVIEW
#include <framework/mlt_vulkan_export.h>

namespace VulkanPreviewInternal {

// MLT's export sides: the embedded player and the HDR window each import the
// image on their own device.
constexpr int sideIndex(bool hdr)
{
    return hdr ? 1 : 0;
}
static_assert(MLT_VULKAN_EXPORT_SIDES >= 2, "the player and HDR window need a side each");

struct Slot
{
    bool valid;
    mlt_vulkan_export_desc desc;
};

void copySlots(Slot out[MLT_VULKAN_EXPORT_SLOTS]);

} // namespace VulkanPreviewInternal
#endif

#endif
