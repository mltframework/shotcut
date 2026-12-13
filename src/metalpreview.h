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

#ifndef METALPREVIEW_H
#define METALPREVIEW_H

#include <framework/mlt_types.h>

class VulkanVideoItem;

// macOS LinearVulkan. The filter chain stays on the Vulkan device. The player
// copies each shown picture to a CVPixelBuffer and samples that on Qt's Metal
// device. Other platforms leave these calls as no-ops.
class MetalPreview
{
public:
    static bool available();
    static bool active();
    static void exportShownFrame(mlt_frame frame, const char *colorTrc);
    static void notifyItems();
    static void setActualDisplayNits(int nits);
    // Copy the player settings on the GUI thread. exportShownFrame reads them
    // from the consumer thread and must not touch QSettings.
    static void syncSettings();
#ifdef SHOTCUT_METAL_VULKAN_PREVIEW
    static void registerItem(VulkanVideoItem *item);
    static void unregisterItem(VulkanVideoItem *item);
    static void setAttached(bool hdr, bool attached);
    static void frameSize(int *width, int *height);
    // A retained CVPixelBufferRef, or null. The caller releases it.
    static void *retainPixelBuffer();
#endif

private:
    MetalPreview() = delete;
};

#ifndef SHOTCUT_METAL_VULKAN_PREVIEW
inline bool MetalPreview::available()
{
    return false;
}
inline bool MetalPreview::active()
{
    return false;
}
inline void MetalPreview::exportShownFrame(mlt_frame, const char *) {}
inline void MetalPreview::notifyItems() {}
inline void MetalPreview::setActualDisplayNits(int) {}
inline void MetalPreview::syncSettings() {}
#endif

#endif
