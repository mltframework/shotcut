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

#include "metalpreviewrenderer.h"

#include "Logger.h"
#include "metalpreview.h"
#include "qmltypes/qmlutilities.h"
#include "vulkanpreview.h"
#include "vulkanvideoitem.h"

#include <QFile>
#include <QQuickWindow>

#include <cstring>

#ifdef SHOTCUT_METAL_VULKAN_PREVIEW
#include <rhi/qrhi.h>
#include <rhi/qrhi_platform.h>
#include <rhi/qshader.h>
#include <QtQuick/qquickrhiitem.h>

#include <CoreFoundation/CoreFoundation.h>
#include <CoreVideo/CoreVideo.h>
#include <Metal/Metal.h>
#endif

#ifdef SHOTCUT_METAL_VULKAN_PREVIEW

namespace {

const float kVertices[] = {
    -1.f,
    -1.f,
    0.f,
    1.f,
    -1.f,
    1.f,
    0.f,
    0.f,
    1.f,
    -1.f,
    1.f,
    1.f,
    1.f,
    1.f,
    1.f,
    0.f,
};

QShader loadPreviewShader(const char *fileName)
{
    const QString path = QmlUtilities::qmlDir().filePath(QStringLiteral("views/")
                                                         + QLatin1String(fileName));
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        LOG_WARNING() << "Metal preview shader missing:" << path;
        return {};
    }
    QShader shader = QShader::fromSerialized(file.readAll());
    if (!shader.isValid())
        LOG_WARNING() << "Metal preview shader is invalid:" << path;
    return shader;
}

class PreviewRenderer : public QQuickRhiItemRenderer
{
public:
    ~PreviewRenderer() override
    {
        if (m_roleValid)
            MetalPreview::setAttached(m_hdr, false);
        releaseDeviceResources();
        releasePixelBuffer();
    }

    void initialize(QRhiCommandBuffer *cb) override
    {
        if (m_rhi != rhi()) {
            releaseDeviceResources();
            m_rhi = rhi();
        }
        if (!m_rhi || m_rhi->backend() != QRhi::Metal)
            return;
        if (!m_vbuf) {
            m_vbuf = m_rhi->newBuffer(QRhiBuffer::Immutable,
                                      QRhiBuffer::VertexBuffer,
                                      sizeof(kVertices));
            m_vbuf->create();
            m_ubuf = m_rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, 256);
            m_ubuf->create();
            m_sampler = m_rhi->newSampler(QRhiSampler::Linear,
                                          QRhiSampler::Linear,
                                          QRhiSampler::None,
                                          QRhiSampler::ClampToEdge,
                                          QRhiSampler::ClampToEdge,
                                          QRhiSampler::ClampToEdge);
            m_sampler->create();
            m_vs = loadPreviewShader("vulkan_preview.vert.qsb");
            m_fs = loadPreviewShader("vulkan_preview.frag.qsb");
            QRhiResourceUpdateBatch *batch = m_rhi->nextResourceUpdateBatch();
            batch->uploadStaticBuffer(m_vbuf, kVertices);
            cb->resourceUpdate(batch);
        }
    }

    void synchronize(QQuickRhiItem *item) override
    {
        auto *video = static_cast<VulkanVideoItem *>(item);
        m_hdr = video->isHdr();
        m_roleValid = true;
        m_opacity = float(video->opacity());
        m_clearColor = video->window() ? video->window()->color() : QColor(Qt::black);
        const bool show = video->isVisible() && VulkanPreview::hostVisible(video->window());
        MetalPreview::setAttached(m_hdr, show);
        m_show = show;

        void *next = MetalPreview::retainPixelBuffer();
        if (next == m_pixbuf) {
            if (next)
                CFRelease(next);
            return;
        }
        releasePixelBuffer();
        m_pixbuf = next;
        m_textureDirty = true;
    }

    void render(QRhiCommandBuffer *cb) override
    {
        if (!m_rhi || m_rhi->backend() != QRhi::Metal || !m_vbuf || !m_vs.isValid()
            || !m_fs.isValid() || !m_show || !m_pixbuf) {
            clearBlank(cb);
            return;
        }
        if (!ensureTexture()) {
            clearBlank(cb);
            return;
        }
        if (!ensurePipeline()) {
            clearBlank(cb);
            return;
        }

        float uniforms[20];
        const QMatrix4x4 matrix = m_rhi->clipSpaceCorrMatrix();
        memcpy(uniforms, matrix.constData(), 16 * sizeof(float));
        uniforms[16] = 203.f / 80.f;
        uniforms[17] = m_hdr ? 0.f : 1.f;
        uniforms[18] = m_opacity;
        uniforms[19] = 0.f;
        QRhiResourceUpdateBatch *batch = m_rhi->nextResourceUpdateBatch();
        batch->updateDynamicBuffer(m_ubuf, 0, sizeof(uniforms), uniforms);

        const QSize size = renderTarget()->pixelSize();
        cb->beginPass(renderTarget(), Qt::black, {1.f, 0}, batch);
        cb->setGraphicsPipeline(m_pipeline);
        cb->setViewport(QRhiViewport(0, 0, float(size.width()), float(size.height())));
        cb->setShaderResources(m_srb);
        const QRhiCommandBuffer::VertexInput binding(m_vbuf, 0);
        cb->setVertexInput(0, 1, &binding);
        cb->draw(4);
        cb->endPass();
        // Keep the IOSurface-backed CVPixelBuffer and Metal texture alive until
        // the GPU finishes sampling this command buffer, so MLT's pool cannot
        // recycle and overwrite the pixel buffer mid-draw.
        if (const auto *cbHandles = static_cast<const QRhiMetalCommandBufferNativeHandles *>(
                cb->nativeHandles());
            cbHandles && cbHandles->commandBuffer) {
            void *retainedPixbuf = m_pixbuf ? const_cast<void *>(CFRetain(m_pixbuf)) : nullptr;
            CVMetalTextureRef retainedCvtex = m_cvtex ? (CVMetalTextureRef) CFRetain(m_cvtex)
                                                      : nullptr;
            id<MTLCommandBuffer> mtlCb = (__bridge id<MTLCommandBuffer>) cbHandles->commandBuffer;
            [mtlCb addCompletedHandler:^(id<MTLCommandBuffer>) {
                if (retainedCvtex)
                    CFRelease(retainedCvtex);
                if (retainedPixbuf)
                    CFRelease(retainedPixbuf);
            }];
        }
        m_blankTexture = nullptr;
        m_blankSize = QSize();
    }

private:
    void releasePixelBuffer()
    {
        if (m_pixbuf)
            CFRelease(m_pixbuf);
        m_pixbuf = nullptr;
    }

    void releaseDrawTexture()
    {
        // The pipeline keeps the first texture and binding set. A new picture
        // only replaces the binding set used for the draw.
        if (m_srb && m_srb != m_pipelineSrb)
            delete m_srb;
        m_srb = nullptr;
        if (m_texture && m_texture != m_pipelineTexture)
            delete m_texture;
        m_texture = nullptr;
        if (m_cvtex && m_cvtex != m_pipelineCvtex)
            CFRelease(m_cvtex);
        m_cvtex = nullptr;
        if (m_cache)
            CVMetalTextureCacheFlush(m_cache, 0);
        m_textureDirty = true;
    }

    void releaseDeviceResources()
    {
        delete m_pipeline;
        m_pipeline = nullptr;
        m_renderPass = nullptr;
        if (m_srb && m_srb != m_pipelineSrb)
            delete m_srb;
        delete m_pipelineSrb;
        m_srb = nullptr;
        m_pipelineSrb = nullptr;
        if (m_texture && m_texture != m_pipelineTexture)
            delete m_texture;
        delete m_pipelineTexture;
        m_texture = nullptr;
        m_pipelineTexture = nullptr;
        if (m_cvtex && m_cvtex != m_pipelineCvtex)
            CFRelease(m_cvtex);
        if (m_pipelineCvtex)
            CFRelease(m_pipelineCvtex);
        m_cvtex = nullptr;
        m_pipelineCvtex = nullptr;
        delete m_sampler;
        delete m_vbuf;
        delete m_ubuf;
        m_sampler = nullptr;
        m_vbuf = nullptr;
        m_ubuf = nullptr;
        m_blankTexture = nullptr;
        m_blankSize = QSize();
        if (m_cache) {
            CVMetalTextureCacheFlush(m_cache, 0);
            CFRelease(m_cache);
            m_cache = nullptr;
        }
        m_device = nil;
        m_textureDirty = true;
    }

    id<MTLDevice> metalDevice()
    {
        if (m_device)
            return m_device;
        const auto *handles = static_cast<const QRhiMetalNativeHandles *>(m_rhi->nativeHandles());
        if (!handles || !handles->dev)
            return nil;
        // Qt forward-declares MTLDevice. The real type is the Metal protocol.
        m_device = (__bridge id<MTLDevice>) (void *) handles->dev;
        return m_device;
    }

    bool ensureCache()
    {
        if (m_cache)
            return true;
        id<MTLDevice> device = metalDevice();
        if (!device)
            return false;
        const CVReturn created = CVMetalTextureCacheCreate(kCFAllocatorDefault,
                                                           nullptr,
                                                           device,
                                                           nullptr,
                                                           &m_cache);
        if (created != kCVReturnSuccess || !m_cache) {
            if (!m_loggedCache) {
                m_loggedCache = true;
                LOG_WARNING() << "Metal preview: texture cache creation failed" << int(created);
            }
            return false;
        }
        return true;
    }

    bool ensureTexture()
    {
        if (!m_textureDirty && m_texture && m_cvtex)
            return true;
        releaseDrawTexture();
        if (!m_pixbuf || !ensureCache())
            return false;
        auto *buffer = (CVPixelBufferRef) m_pixbuf;
        const size_t width = CVPixelBufferGetWidth(buffer);
        const size_t height = CVPixelBufferGetHeight(buffer);
        if (width < 1 || height < 1)
            return false;
        const CVReturn created = CVMetalTextureCacheCreateTextureFromImage(kCFAllocatorDefault,
                                                                           m_cache,
                                                                           buffer,
                                                                           nullptr,
                                                                           MTLPixelFormatRGBA16Float,
                                                                           width,
                                                                           height,
                                                                           0,
                                                                           &m_cvtex);
        if (created != kCVReturnSuccess || !m_cvtex) {
            if (!m_loggedTexture) {
                m_loggedTexture = true;
                LOG_WARNING() << "Metal preview: IOSurface texture failed" << int(created);
            }
            return false;
        }
        id<MTLTexture> metal = CVMetalTextureGetTexture(m_cvtex);
        if (!metal) {
            CFRelease(m_cvtex);
            m_cvtex = nullptr;
            return false;
        }
        QRhiTexture *texture = m_rhi->newTexture(QRhiTexture::RGBA16F,
                                                 QSize(int(width), int(height)));
        const quint64 object = quint64(uintptr_t((__bridge void *) metal));
        if (!texture->createFrom({object, 0})) {
            delete texture;
            CFRelease(m_cvtex);
            m_cvtex = nullptr;
            if (!m_loggedTexture) {
                m_loggedTexture = true;
                LOG_WARNING() << "Metal preview: adopting the Metal texture failed";
            }
            return false;
        }
        m_texture = texture;
        m_textureDirty = false;
        return true;
    }

    bool ensureSrb()
    {
        if (m_srb)
            return true;
        if (!m_texture || !m_ubuf || !m_sampler)
            return false;
        m_srb = m_rhi->newShaderResourceBindings();
        m_srb->setBindings({
            QRhiShaderResourceBinding::uniformBuffer(0,
                                                     QRhiShaderResourceBinding::VertexStage
                                                         | QRhiShaderResourceBinding::FragmentStage,
                                                     m_ubuf),
            QRhiShaderResourceBinding::sampledTexture(1,
                                                      QRhiShaderResourceBinding::FragmentStage,
                                                      m_texture,
                                                      m_sampler),
        });
        if (!m_srb->create()) {
            delete m_srb;
            m_srb = nullptr;
            return false;
        }
        return true;
    }

    bool ensurePipeline()
    {
        QRhiRenderPassDescriptor *pass = renderTarget() ? renderTarget()->renderPassDescriptor()
                                                        : nullptr;
        if (!pass || !ensureSrb())
            return false;
        if (m_pipeline && m_renderPass == pass)
            return true;
        delete m_pipeline;
        m_pipeline = nullptr;
        if (m_pipelineSrb && m_pipelineSrb != m_srb) {
            delete m_pipelineSrb;
            m_pipelineSrb = nullptr;
        }
        if (m_pipelineTexture && m_pipelineTexture != m_texture) {
            delete m_pipelineTexture;
            m_pipelineTexture = nullptr;
        }
        if (m_pipelineCvtex && m_pipelineCvtex != m_cvtex) {
            CFRelease(m_pipelineCvtex);
            m_pipelineCvtex = nullptr;
        }
        m_pipeline = m_rhi->newGraphicsPipeline();
        m_pipeline->setTopology(QRhiGraphicsPipeline::TriangleStrip);
        m_pipeline->setShaderStages(
            {{QRhiShaderStage::Vertex, m_vs}, {QRhiShaderStage::Fragment, m_fs}});
        QRhiVertexInputLayout layout;
        layout.setBindings({{4 * sizeof(float)}});
        layout.setAttributes({{0, 0, QRhiVertexInputAttribute::Float2, 0},
                              {0, 1, QRhiVertexInputAttribute::Float2, 2 * sizeof(float)}});
        m_pipeline->setVertexInputLayout(layout);
        m_pipeline->setShaderResourceBindings(m_srb);
        m_pipeline->setRenderPassDescriptor(pass);
        QRhiGraphicsPipeline::TargetBlend blend;
        blend.enable = false;
        m_pipeline->setTargetBlends({blend});
        m_pipeline->setCullMode(QRhiGraphicsPipeline::None);
        if (!m_pipeline->create()) {
            delete m_pipeline;
            m_pipeline = nullptr;
            return false;
        }
        m_pipelineSrb = m_srb;
        m_pipelineTexture = m_texture;
        m_pipelineCvtex = m_cvtex;
        m_renderPass = pass;
        return true;
    }

    void clearBlank(QRhiCommandBuffer *cb)
    {
        QRhiTexture *texture = colorTexture();
        if (!texture || !renderTarget())
            return;
        const QSize size = texture->pixelSize();
        if (texture == m_blankTexture && size == m_blankSize)
            return;
        cb->beginPass(renderTarget(), m_clearColor, {1.f, 0});
        cb->endPass();
        m_blankTexture = texture;
        m_blankSize = size;
    }

    QRhi *m_rhi = nullptr;
    bool m_roleValid = false;
    bool m_hdr = false;
    bool m_show = false;
    bool m_textureDirty = true;
    bool m_loggedCache = false;
    bool m_loggedTexture = false;
    float m_opacity = 1.f;
    QColor m_clearColor = Qt::black;
    void *m_pixbuf = nullptr;
    CVMetalTextureCacheRef m_cache = nullptr;
    CVMetalTextureRef m_cvtex = nullptr;
    id<MTLDevice> m_device = nil;
    QRhiTexture *m_texture = nullptr;
    QRhiTexture *m_pipelineTexture = nullptr;
    QRhiTexture *m_blankTexture = nullptr;
    CVMetalTextureRef m_pipelineCvtex = nullptr;
    QSize m_blankSize;
    QShader m_vs;
    QShader m_fs;
    QRhiBuffer *m_vbuf = nullptr;
    QRhiBuffer *m_ubuf = nullptr;
    QRhiSampler *m_sampler = nullptr;
    QRhiShaderResourceBindings *m_srb = nullptr;
    QRhiShaderResourceBindings *m_pipelineSrb = nullptr;
    QRhiGraphicsPipeline *m_pipeline = nullptr;
    QRhiRenderPassDescriptor *m_renderPass = nullptr;
};

} // namespace

#endif

QQuickRhiItemRenderer *createMetalPreviewRenderer()
{
#ifdef SHOTCUT_METAL_VULKAN_PREVIEW
    return new PreviewRenderer;
#else
    return nullptr;
#endif
}
