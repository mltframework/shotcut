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

#include "vulkanvideoitem.h"

#include "metalpreview.h"
#include "metalpreviewrenderer.h"
#include "vulkanpreviewrenderer.h"

#include <QQuickWindow>

VulkanVideoItem::VulkanVideoItem(QQuickItem *parent)
#if defined(SHOTCUT_VULKAN_PREVIEW) || defined(SHOTCUT_METAL_VULKAN_PREVIEW)
    : QQuickRhiItem(parent)
#else
    : QQuickItem(parent)
#endif
{
    VulkanPreview::registerItem(this);
#ifdef SHOTCUT_METAL_VULKAN_PREVIEW
    MetalPreview::registerItem(this);
#endif
#if defined(SHOTCUT_VULKAN_PREVIEW) || defined(SHOTCUT_METAL_VULKAN_PREVIEW)
    setAlphaBlending(false);
    setColorBufferFormat(TextureFormat::RGBA8);
#endif
}

VulkanVideoItem::~VulkanVideoItem()
{
    VulkanPreview::setAttached(m_hdr, false);
    VulkanPreview::unregisterItem(this);
#ifdef SHOTCUT_METAL_VULKAN_PREVIEW
    MetalPreview::setAttached(m_hdr, false);
    MetalPreview::unregisterItem(this);
#endif
}

void VulkanVideoItem::setHdr(bool hdr)
{
    if (m_hdr == hdr)
        return;
    m_hdr = hdr;
#if defined(SHOTCUT_VULKAN_PREVIEW) || defined(SHOTCUT_METAL_VULKAN_PREVIEW)
    setColorBufferFormat(hdr ? TextureFormat::RGBA16F : TextureFormat::RGBA8);
#endif
    updateAttached();
    emit hdrChanged();
}

void VulkanVideoItem::applyFrameSize(int width, int height)
{
    if (m_frameWidth == width && m_frameHeight == height)
        return;
    m_frameWidth = width;
    m_frameHeight = height;
    emit frameSizeChanged();
}

void VulkanVideoItem::refreshAttached()
{
    updateAttached();
}

void VulkanVideoItem::updateAttached()
{
    const bool attached = isVisible() && VulkanPreview::hostVisible(window());
#ifdef SHOTCUT_METAL_VULKAN_PREVIEW
    MetalPreview::setAttached(m_hdr, attached);
    if (attached)
        update();
#endif
        // Only the render thread clears attached, and only after it has recorded
        // the generation whose done semaphore it already queued. Clearing it here
        // makes MLT wait a ready semaphore this window already consumed.
#ifdef SHOTCUT_VULKAN_PREVIEW
    if (attached)
        VulkanPreview::setAttached(m_hdr, true);
    else
        update();
#else
    if (!attached)
        update();
#endif
}

void VulkanVideoItem::itemChange(ItemChange change, const ItemChangeData &value)
{
#if defined(SHOTCUT_VULKAN_PREVIEW) || defined(SHOTCUT_METAL_VULKAN_PREVIEW)
    QQuickRhiItem::itemChange(change, value);
#else
    QQuickItem::itemChange(change, value);
#endif
    if ((change == ItemVisibleHasChanged || change == ItemSceneChange)
        && window() != m_watchedWindow) {
        if (m_watchedWindow)
            disconnect(m_watchedWindow, &QQuickWindow::visibilityChanged, this, nullptr);
        m_watchedWindow = window();
        if (m_watchedWindow) {
            connect(m_watchedWindow,
                    &QQuickWindow::visibilityChanged,
                    this,
                    [this](QWindow::Visibility) { updateAttached(); });
        }
    }
    if (change == ItemVisibleHasChanged || change == ItemSceneChange)
        updateAttached();
}

#if defined(SHOTCUT_VULKAN_PREVIEW) || defined(SHOTCUT_METAL_VULKAN_PREVIEW)
QQuickRhiItemRenderer *VulkanVideoItem::createRenderer()
{
#ifdef SHOTCUT_VULKAN_PREVIEW
    return createVulkanPreviewRenderer();
#else
    return createMetalPreviewRenderer();
#endif
}
#endif
