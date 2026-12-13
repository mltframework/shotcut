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

#include "metalpreview.h"

#include "Logger.h"
#include "settings.h"
#include "vulkanvideoitem.h"

#include <framework/mlt.h>
#include <framework/mlt_vulkan_metal.h>

#include <QCoreApplication>
#include <QEvent>
#include <QMutex>
#include <QMutexLocker>
#include <QQuickWindow>

#include <CoreFoundation/CoreFoundation.h>

#include <atomic>

namespace {

QMutex s_mutex;
QList<QPointer<VulkanVideoItem>> s_items;
void *s_pixbuf = nullptr;
int s_width = 0;
int s_height = 0;
std::atomic<int> s_hdrAttached{0};
std::atomic<int> s_actualNits{0};
std::atomic<int> s_enabled{0};
std::atomic<int> s_toneMapping{1};
std::atomic<int> s_contentNits{0};
std::atomic<int> s_displayNits{0};
std::atomic<bool> s_loggedMissing{false};
std::atomic<const mlt_vulkan_metal_api *> s_metal{nullptr};
std::atomic<const mlt_vulkan_display_api *> s_display{nullptr};

const mlt_vulkan_metal_api *metalApi()
{
    if (const auto *cached = s_metal.load(std::memory_order_acquire))
        return cached;
    mlt_properties global = mlt_global_properties();
    if (!global)
        return nullptr;
    auto *api = static_cast<const mlt_vulkan_metal_api *>(
        mlt_properties_get_data(global, "avformat.vulkan_metal", nullptr));
    if (!api || api->size < int(sizeof(mlt_vulkan_metal_api)) || !api->image_to_pixbuf)
        return nullptr;
    s_metal.store(api, std::memory_order_release);
    return api;
}

const mlt_vulkan_display_api *displayApi()
{
    if (const auto *cached = s_display.load(std::memory_order_acquire))
        return cached;
    mlt_properties global = mlt_global_properties();
    mlt_properties props = global ? static_cast<mlt_properties>(mlt_properties_get_data(global,
                                                                                       "placebo.vulkan",
                                                                                       nullptr))
                                  : nullptr;
    if (!props)
        return nullptr;
    auto *api = static_cast<const mlt_vulkan_display_api *>(
        mlt_properties_get_data(props, "metal_display", nullptr));
    if (!api || api->size < int(sizeof(mlt_vulkan_display_api)) || !api->render)
        return nullptr;
    s_display.store(api, std::memory_order_release);
    return api;
}

} // namespace

bool MetalPreview::available()
{
    return metalApi() != nullptr;
}

bool MetalPreview::active()
{
    return Settings.isVulkan() && available();
}

void MetalPreview::exportShownFrame(mlt_frame frame, const char *colorTrc)
{
    if (!s_enabled.load() || !available() || !frame)
        return;
    mlt_properties properties = MLT_FRAME_PROPERTIES(frame);
    if (mlt_image_format(mlt_properties_get_int(properties, "format")) != mlt_image_vulkan)
        return;
    void *bytes = mlt_properties_get_data(properties, "image", nullptr);
    if (!bytes)
        return;

    const mlt_vulkan_display_api *display = displayApi();
    const mlt_vulkan_metal_api *metal = metalApi();
    if (!display || !metal) {
        if (!s_loggedMissing.exchange(true)) {
            LOG_WARNING() << "Metal preview: the Vulkan display picture is not available";
        }
        return;
    }

    const bool hdrContent = colorTrc
                            && (!qstrcmp(colorTrc, "arib-std-b67") || !qstrcmp(colorTrc, "smpte2084"));
    mlt_vulkan_export_params request{};
    request.size = int(sizeof(request));
    request.tone_mapping = (s_hdrAttached.load() && s_toneMapping.load()) ? 1 : 0;
    const int contentNits = s_contentNits.load();
    request.max_content_nits = contentNits > 0 ? contentNits : (hdrContent ? 1000 : 0);
    const int displayNits = s_displayNits.load();
    const int actualNits = s_actualNits.load();
    request.max_display_nits = displayNits > 0 ? displayNits : actualNits;

    mlt_vulkan_image *picture = nullptr;
    if (display->render(static_cast<mlt_vulkan_image *>(bytes), &request, &picture) != 0 || !picture)
        return;

    void *pixbuf = nullptr;
    if (metal->image_to_pixbuf(picture, &pixbuf) != 0 || !pixbuf)
        return;

    QMutexLocker lock(&s_mutex);
    if (s_pixbuf)
        CFRelease(s_pixbuf);
    s_pixbuf = pixbuf;
    s_width = picture->width;
    s_height = picture->height;
    s_loggedMissing.store(false);
}

void MetalPreview::notifyItems()
{
    if (!active())
        return;
    int width = 0;
    int height = 0;
    frameSize(&width, &height);
    const QList<QPointer<VulkanVideoItem>> items = s_items;
    for (const QPointer<VulkanVideoItem> &item : items) {
        if (!item)
            continue;
        item->applyFrameSize(width, height);
        item->update();
        // The HDR preview is its own Metal window. macOS drops that window's
        // requestUpdate while its layer display lock is held, and the stuck
        // request then ignores later frames until a click or move.
        if (item->isHdr()) {
            if (QQuickWindow *quick = item->window())
                QCoreApplication::postEvent(quick, new QEvent(QEvent::UpdateRequest));
        }
    }
}

void MetalPreview::setActualDisplayNits(int nits)
{
    s_actualNits.store(nits);
}

void MetalPreview::syncSettings()
{
    s_enabled.store(Settings.isVulkan() ? 1 : 0);
    s_toneMapping.store(Settings.playerHdrToneMapping() ? 1 : 0);
    s_contentNits.store(Settings.playerHdrContentPeakNits());
    s_displayNits.store(Settings.playerHdrDisplayPeakNits());
}

void MetalPreview::registerItem(VulkanVideoItem *item)
{
    if (item && !s_items.contains(item))
        s_items.append(item);
}

void MetalPreview::unregisterItem(VulkanVideoItem *item)
{
    s_items.removeAll(item);
}

void MetalPreview::setAttached(bool hdr, bool attached)
{
    if (!hdr)
        return;
    s_hdrAttached.store(attached ? 1 : 0);
}

void MetalPreview::frameSize(int *width, int *height)
{
    QMutexLocker lock(&s_mutex);
    if (width)
        *width = s_width;
    if (height)
        *height = s_height;
}

void *MetalPreview::retainPixelBuffer()
{
    QMutexLocker lock(&s_mutex);
    if (!s_pixbuf)
        return nullptr;
    CFRetain(s_pixbuf);
    return s_pixbuf;
}
