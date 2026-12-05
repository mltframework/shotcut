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

#include "vulkanpreview.h"

#include "Logger.h"
#include "settings.h"
#include "vulkanpreview_p.h"
#include "vulkanvideoitem.h"

#include <QCoreApplication>
#include <QEvent>
#include <QList>
#include <QMutex>
#include <QMutexLocker>
#include <QPlatformSurfaceEvent>
#include <QQuickGraphicsConfiguration>
#include <QQuickGraphicsDevice>
#include <QQuickWindow>
#include <QSGRendererInterface>
#include <QWindow>

#include <framework/mlt.h>

#include <atomic>

#ifdef SHOTCUT_VULKAN_PREVIEW
#ifdef Q_OS_WIN
#include <windows.h>
#define VK_USE_PLATFORM_WIN32_KHR
#endif
#include <rhi/qrhi_platform.h>
#include <QVulkanFunctions>
#include <QVulkanInstance>
#endif

namespace {

#ifdef SHOTCUT_VULKAN_PREVIEW
struct ExportState
{
    std::atomic<int> displayNits{0};
    std::atomic<int> contentNits{0};
    std::atomic<int> actualNits{0};
    std::atomic<int> toneMapping{0};
    // Which windows asked to attach. MLT's table may not exist yet when they
    // do, so these are replayed when exportApi() first resolves it.
    std::atomic<int> attached[MLT_VULKAN_EXPORT_SIDES]{};
    std::atomic<const mlt_vulkan_export_api *> api{nullptr};
    std::atomic<bool> loggedMissingExport{false};
    std::atomic<bool> loggedExportFail{false};
    QMutex initMutex;
    VulkanPreviewInternal::Slot exportSlots[MLT_VULKAN_EXPORT_SLOTS]{};
    int bestGeneration = 0;
};

struct DeviceState
{
    QVulkanInstance *instance = nullptr;
    QMutex mutex;
    std::atomic<VkPhysicalDevice> physicalDevice{VK_NULL_HANDLE};
    std::atomic<int> physicalDeviceIndex{-1};
    std::atomic<bool> deviceFailed{false};
    bool filterInstalled = false;
};

ExportState s_export;
DeviceState s_device;
#endif

QMutex s_frameMutex;
int s_frameWidth = 0;
int s_frameHeight = 0;
QList<VulkanVideoItem *> s_items;

#ifdef SHOTCUT_VULKAN_PREVIEW

class PreviewWindowFilter : public QObject
{
public:
    explicit PreviewWindowFilter(QObject *parent)
        : QObject(parent)
    {}

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        const QEvent::Type type = event->type();
        if (type == QEvent::PlatformSurface || type == QEvent::Show) {
            if (type == QEvent::PlatformSurface) {
                const auto *surfaceEvent = static_cast<QPlatformSurfaceEvent *>(event);
                if (surfaceEvent->surfaceEventType() != QPlatformSurfaceEvent::SurfaceCreated)
                    return QObject::eventFilter(watched, event);
            }
            if (auto *window = qobject_cast<QQuickWindow *>(watched))
                VulkanPreview::prepare(window);
        }
        return QObject::eventFilter(watched, event);
    }
};

const mlt_vulkan_export_api *exportApi()
{
    if (const auto *cached = s_export.api.load(std::memory_order_acquire))
        return cached;
    QMutexLocker lock(&s_export.initMutex);
    if (const auto *cached = s_export.api.load(std::memory_order_relaxed))
        return cached;
    mlt_properties global = mlt_global_properties();
    if (!global)
        return nullptr;
    mlt_properties props = (mlt_properties) mlt_properties_get_data(global,
                                                                    "placebo.vulkan",
                                                                    nullptr);
    if (!props)
        return nullptr;
    auto *api = static_cast<const mlt_vulkan_export_api *>(
        mlt_properties_get_data(props, "export_api", nullptr));
    // An older MLT has a shorter table. The preview needs every entry.
    if (api && api->size >= int(sizeof(mlt_vulkan_export_api))) {
        for (int side = 0; side < MLT_VULKAN_EXPORT_SIDES; side++) {
            if (s_export.attached[side].load())
                api->attach(side);
        }
        s_export.api.store(api, std::memory_order_release);
        return api;
    }
    return nullptr;
}

// A test card or a CPU frame is not an mlt_vulkan_image. Casting it and walking
// the planes crashes as soon as the picture is not the steady Vulkan path.
bool exportFrame(mlt_vulkan_image *image, bool hdrContent)
{
    const mlt_vulkan_export_api *api = exportApi();
    if (!image || !api)
        return false;
    mlt_vulkan_export_params request{};
    request.size = sizeof(request);
    // With the HDR window closed, clip inside libplacebo so the SDR shader
    // still has the highlights. With it open, follow the preview setting.
    const bool hdrAttached = s_export.attached[VulkanPreviewInternal::sideIndex(true)].load() != 0;
    request.tone_mapping = (hdrAttached && s_export.toneMapping.load()) ? 1 : 0;
    // The exported image is linear and carries no mastering metadata, so
    // libplacebo assumes an SDR peak and never tone maps. Declare the same
    // 1000 nit default the QVideoFrame path uses for HLG and PQ content.
    const int contentNits = s_export.contentNits.load();
    request.max_content_nits = contentNits > 0 ? contentNits : (hdrContent ? 1000 : 0);
    const int displayNits = s_export.displayNits.load();
    request.max_display_nits = displayNits > 0 ? displayNits : s_export.actualNits.load();

    mlt_vulkan_export_desc desc{};
    desc.size = sizeof(desc);
    if (api->render(image, &request, &desc) != 0) {
        if (!s_export.loggedExportFail.exchange(true))
            LOG_WARNING() << "Vulkan preview export failed; keeping the last picture";
        return false;
    }
    s_export.loggedExportFail.store(false);
    if (desc.generation <= 0 || desc.slot < 0 || desc.slot >= MLT_VULKAN_EXPORT_SLOTS)
        return true;
    QMutexLocker lock(&s_frameMutex);
    s_export.exportSlots[desc.slot].valid = true;
    s_export.exportSlots[desc.slot].desc = desc;
    if (desc.generation >= s_export.bestGeneration) {
        s_export.bestGeneration = desc.generation;
        s_frameWidth = desc.width;
        s_frameHeight = desc.height;
    }
    return true;
}

const char *externalMemoryExtensions[] = {
    "VK_KHR_external_memory",
    "VK_KHR_external_semaphore",
#ifdef Q_OS_WIN
    "VK_KHR_external_memory_win32",
    "VK_KHR_external_semaphore_win32",
#else
    "VK_KHR_external_memory_fd",
    "VK_KHR_external_semaphore_fd",
#endif
};

void requestExternalMemoryExtensions()
{
    QByteArray current = qgetenv("QT_VULKAN_DEVICE_EXTENSIONS");
    for (const char *name : externalMemoryExtensions) {
        const QByteArray extension(name);
        if (current.contains(extension))
            continue;
        if (!current.isEmpty() && !current.endsWith(';'))
            current.append(';');
        current.append(extension);
    }
    qputenv("QT_VULKAN_DEVICE_EXTENSIONS", current);
}

bool ensurePhysicalDevice()
{
    if (s_device.physicalDevice.load(std::memory_order_acquire))
        return true;
    if (s_device.deviceFailed.load(std::memory_order_acquire))
        return false;

    QMutexLocker lock(&s_device.mutex);
    if (s_device.physicalDevice.load(std::memory_order_relaxed))
        return true;
    if (s_device.deviceFailed.load(std::memory_order_relaxed) || !s_device.instance
        || !s_device.instance->isValid())
        return false;

    mlt_properties global = mlt_global_properties();
    mlt_properties props = global ? (mlt_properties) mlt_properties_get_data(global,
                                                                             "placebo.vulkan",
                                                                             nullptr)
                                  : nullptr;
    if (!props)
        return false;

    auto *placeboPhys = (VkPhysicalDevice) mlt_properties_get_data(props, "phys_dev", nullptr);
    auto placeboInst = (VkInstance) mlt_properties_get_data(props, "instance", nullptr);
    auto getProc = (PFN_vkGetInstanceProcAddr) mlt_properties_get_data(props,
                                                                       "get_proc_addr",
                                                                       nullptr);
    if (!placeboPhys || !placeboInst || !getProc) {
        s_device.deviceFailed.store(true, std::memory_order_release);
        LOG_WARNING() << "Vulkan preview: placebo.vulkan has no physical device";
        return false;
    }
    auto getProps = (PFN_vkGetPhysicalDeviceProperties) getProc(placeboInst,
                                                                "vkGetPhysicalDeviceProperties");
    if (!getProps) {
        s_device.deviceFailed.store(true, std::memory_order_release);
        LOG_WARNING() << "Vulkan preview: vkGetPhysicalDeviceProperties is missing";
        return false;
    }
    VkPhysicalDeviceProperties wanted{};
    getProps(placeboPhys, &wanted);

    QVulkanFunctions *functions = s_device.instance->functions();
    uint32_t count = 0;
    functions->vkEnumeratePhysicalDevices(s_device.instance->vkInstance(), &count, nullptr);
    QList<VkPhysicalDevice> devices;
    devices.resize(int(count));
    if (count)
        functions->vkEnumeratePhysicalDevices(s_device.instance->vkInstance(),
                                              &count,
                                              devices.data());
    for (int i = 0; i < devices.size(); i++) {
        VkPhysicalDeviceProperties properties{};
        functions->vkGetPhysicalDeviceProperties(devices[i], &properties);
        if (properties.vendorID == wanted.vendorID && properties.deviceID == wanted.deviceID) {
            s_device.physicalDeviceIndex.store(i, std::memory_order_relaxed);
            s_device.physicalDevice.store(devices[i], std::memory_order_release);
            LOG_INFO() << "Vulkan preview device" << properties.deviceName << "vendor"
                       << properties.vendorID << "device" << properties.deviceID;
            return true;
        }
    }
    s_device.deviceFailed.store(true, std::memory_order_release);
    LOG_WARNING() << "Vulkan preview: Qt found no device matching vendor" << wanted.vendorID
                  << "device" << wanted.deviceID;
    return false;
}
#endif

} // namespace

bool VulkanPreview::forcesVulkanSceneGraph(int processingMode)
{
#if defined(Q_OS_WIN)
    const QByteArray backend = qEnvironmentVariableIsSet("QSG_RHI_BACKEND")
                                   ? qgetenv("QSG_RHI_BACKEND")
                                   : QByteArray();
    return processingMode == ShotcutSettings::LinearVulkan
           && backend.toLower() != QByteArrayLiteral("opengl");
#elif defined(Q_OS_UNIX) && !defined(Q_OS_MAC)
    return processingMode == ShotcutSettings::LinearVulkan;
#else
    Q_UNUSED(processingMode)
    return false;
#endif
}

bool VulkanPreview::forcesVulkanSceneGraph()
{
    return forcesVulkanSceneGraph(Settings.processingMode());
}

bool VulkanPreview::sceneGraphIsVulkan(bool oldVideoOutput, int processingMode, int drawMethod)
{
#if defined(Q_OS_WIN)
    // The Windows "opengl" value is Qt::AA_UseDesktopOpenGL / AA_UseOpenGLES
    // (15 / 16), not QSGRendererInterface::Vulkan (5). Ignore it either way.
    Q_UNUSED(oldVideoOutput)
    Q_UNUSED(drawMethod)
    return forcesVulkanSceneGraph(processingMode);
#elif defined(Q_OS_UNIX) && !defined(Q_OS_MAC)
    if (forcesVulkanSceneGraph(processingMode))
        return true;
    if (oldVideoOutput)
        return false;
    return drawMethod == QSGRendererInterface::Vulkan
           || ::qgetenv("QSG_RHI_BACKEND").toLower() == QByteArrayLiteral("vulkan");
#else
    Q_UNUSED(oldVideoOutput)
    Q_UNUSED(processingMode)
    Q_UNUSED(drawMethod)
    return false;
#endif
}

QByteArray VulkanPreview::graphicsBackend()
{
    QByteArray backend = qEnvironmentVariableIsSet("QSG_RHI_BACKEND") ? qgetenv("QSG_RHI_BACKEND")
                                                                      : QByteArrayLiteral("d3d11");
#if defined(Q_OS_WIN)
    if (forcesVulkanSceneGraph())
        backend = QByteArrayLiteral("vulkan");
#endif
    return backend;
}

void VulkanPreview::applyGraphicsApi()
{
#if defined(Q_OS_WIN)
    if (Settings.isVulkan()) {
        const QByteArray backend = graphicsBackend();
        ::qputenv("QSG_RHI_BACKEND", backend);
        QQuickWindow::setGraphicsApi(backend.toLower() == QByteArrayLiteral("opengl")
                                         ? QSGRendererInterface::OpenGL
                                         : QSGRendererInterface::Vulkan);
    }
#endif
    if (!usesSceneGraph())
        return;
    if (createInstance())
        return;
#if defined(Q_OS_WIN)
    LOG_WARNING() << "Vulkan preview instance failed; using Direct3D 11";
    ::qputenv("QSG_RHI_BACKEND", "d3d11");
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Direct3D11);
#else
    LOG_WARNING() << "Vulkan preview instance failed; keeping the current drawing method";
#endif
}

bool VulkanPreview::usesSceneGraph()
{
    return Settings.isVulkan() && QQuickWindow::graphicsApi() == QSGRendererInterface::Vulkan;
}

void VulkanPreview::publishAdapter()
{
    if (!Settings.isVulkan())
        return;
    const uint vendor = Settings.gpuAdapterVendorId();
    if (vendor == 0)
        return;
    ::qputenv("MLT_VULKAN_VENDOR_ID", QByteArray::number(vendor));
    ::qputenv("MLT_VULKAN_DEVICE_ID", QByteArray::number(Settings.gpuAdapterDeviceId()));
}

bool VulkanPreview::active()
{
#ifdef SHOTCUT_VULKAN_PREVIEW
    if (!usesSceneGraph())
        return false;
    if (!s_device.instance || !s_device.instance->isValid())
        return false;
    if (!ensurePhysicalDevice())
        return false;
    if (!exportApi()) {
        if (!s_export.loggedMissingExport.exchange(true)) {
            LOG_WARNING() << "Vulkan preview: placebo.vulkan export_api is missing or too old; "
                             "using the standard player";
        }
        return false;
    }
    return true;
#else
    return false;
#endif
}

bool VulkanPreview::createInstance()
{
#ifdef SHOTCUT_VULKAN_PREVIEW
    if (s_device.instance)
        return s_device.instance->isValid();
    s_device.instance = new QVulkanInstance;
    s_device.instance->setExtensions(QRhiVulkanInitParams::preferredInstanceExtensions());
    if (!s_device.instance->create()) {
        LOG_WARNING() << "Vulkan preview: QVulkanInstance::create failed";
        delete s_device.instance;
        s_device.instance = nullptr;
        return false;
    }
    if (qApp && !s_device.filterInstalled) {
        qApp->installEventFilter(new PreviewWindowFilter(qApp));
        s_device.filterInstalled = true;
    }
    // The widget compositor reads this when it creates its VkDevice. That
    // happens on the first expose, which is before prepare() can add the
    // same extensions to a QQuickWindow.
    requestExternalMemoryExtensions();
    return true;
#else
    return false;
#endif
}

bool VulkanPreview::hostVisible(QQuickWindow *window)
{
    if (!window)
        return false;
    if (window->isVisible())
        return true;
    return window->property("shotcutHostVisible").toBool();
}

void VulkanPreview::setHostVisible(QQuickWindow *window, bool visible)
{
    if (!window)
        return;
    window->setProperty("shotcutHostVisible", visible);
    const QList<VulkanVideoItem *> items = s_items;
    for (VulkanVideoItem *item : items) {
        if (!item || item->window() != window)
            continue;
        item->refreshAttached();
        item->update();
    }
}

void VulkanPreview::prepare(QQuickWindow *window)
{
#ifdef SHOTCUT_VULKAN_PREVIEW
    if (!window || !usesSceneGraph())
        return;
    if (window->property("_shotcutVulkanPrepared").toBool())
        return;
    if (!s_device.instance && !createInstance())
        return;
    if (!ensurePhysicalDevice())
        return;
    if (window->isSceneGraphInitialized()) {
        LOG_WARNING() << "Vulkan preview: scene graph already started for" << window;
        return;
    }
    window->setVulkanInstance(s_device.instance);
    window->setGraphicsDevice(QQuickGraphicsDevice::fromPhysicalDevice(
        s_device.physicalDevice.load(std::memory_order_acquire)));
    QQuickGraphicsConfiguration configuration = window->graphicsConfiguration();
    QByteArrayList extensions = configuration.deviceExtensions();
    for (const char *name : externalMemoryExtensions) {
        const QByteArray extension(name);
        if (!extensions.contains(extension))
            extensions.append(extension);
    }
    configuration.setDeviceExtensions(extensions);
    window->setGraphicsConfiguration(configuration);
    window->setProperty("_shotcutVulkanPrepared", true);
#else
    Q_UNUSED(window);
#endif
}

void VulkanPreview::prepareCompositor(QWindow *window)
{
#ifdef SHOTCUT_VULKAN_PREVIEW
    if (!usesSceneGraph())
        return;
    if (!s_device.instance && !createInstance())
        return;
    requestExternalMemoryExtensions();
    if (window && !window->vulkanInstance())
        window->setVulkanInstance(s_device.instance);

    if (qEnvironmentVariableIsSet("QT_VK_PHYSICAL_DEVICE_INDEX") || !ensurePhysicalDevice())
        return;
    const int index = s_device.physicalDeviceIndex.load(std::memory_order_acquire);
    if (index < 0) {
        LOG_WARNING() << "Vulkan preview: compositor could not match the placebo GPU";
        return;
    }
    // QRhi reads this while creating the widget backing-store device. The
    // embedded player then imports pictures on that device.
    qputenv("QT_VK_PHYSICAL_DEVICE_INDEX", QByteArray::number(index));
    LOG_INFO() << "Vulkan preview: widget compositor using physical device" << index;
#else
    Q_UNUSED(window);
#endif
}

void VulkanPreview::syncHdrSettings()
{
#ifdef SHOTCUT_VULKAN_PREVIEW
    s_export.displayNits.store(Settings.playerHdrDisplayPeakNits());
    s_export.contentNits.store(Settings.playerHdrContentPeakNits());
    s_export.toneMapping.store(Settings.playerHdrToneMapping() ? 1 : 0);
#endif
}

void VulkanPreview::setActualDisplayNits(int nits)
{
#ifdef SHOTCUT_VULKAN_PREVIEW
    s_export.actualNits.store(nits);
#else
    Q_UNUSED(nits);
#endif
}

void VulkanPreview::exportShownFrame(mlt_frame frame, const char *colorTrc)
{
#ifdef SHOTCUT_VULKAN_PREVIEW
    if (!active() || !frame)
        return;
    mlt_properties properties = MLT_FRAME_PROPERTIES(frame);
    // A test card or a CPU frame is not an mlt_vulkan_image.
    if (mlt_image_format(mlt_properties_get_int(properties, "format")) != mlt_image_vulkan)
        return;
    const bool hdrContent = colorTrc
                            && (!qstrcmp(colorTrc, "arib-std-b67")
                                || !qstrcmp(colorTrc, "smpte2084"));
    if (void *image = mlt_properties_get_data(properties, "image", nullptr))
        exportFrame(static_cast<mlt_vulkan_image *>(image), hdrContent);
#else
    Q_UNUSED(frame);
    Q_UNUSED(colorTrc);
#endif
}

void VulkanPreview::notifyItems()
{
    int width = 0;
    int height = 0;
    frameSize(&width, &height);
    const QList<VulkanVideoItem *> items = s_items;
    for (VulkanVideoItem *item : items) {
        if (!item)
            continue;
        item->applyFrameSize(width, height);
        item->update();
    }
}

void VulkanPreview::registerItem(VulkanVideoItem *item)
{
    if (item && !s_items.contains(item))
        s_items.append(item);
}

void VulkanPreview::unregisterItem(VulkanVideoItem *item)
{
    s_items.removeAll(item);
}

void VulkanPreview::setAttached(bool hdr, bool attached)
{
#ifdef SHOTCUT_VULKAN_PREVIEW
    const int side = VulkanPreviewInternal::sideIndex(hdr);
    s_export.attached[side].store(attached ? 1 : 0);
    if (const mlt_vulkan_export_api *api = exportApi()) {
        if (attached)
            api->attach(side);
        else
            api->detach(side);
    }
#else
    Q_UNUSED(hdr);
    Q_UNUSED(attached);
#endif
}

void VulkanPreview::setSeen(bool hdr, int slot, int generation)
{
#ifdef SHOTCUT_VULKAN_PREVIEW
    if (const mlt_vulkan_export_api *api = exportApi())
        api->submitted(VulkanPreviewInternal::sideIndex(hdr), slot, generation);
#else
    Q_UNUSED(hdr);
    Q_UNUSED(slot);
    Q_UNUSED(generation);
#endif
}

int VulkanPreview::seen(bool hdr, int slot)
{
#ifdef SHOTCUT_VULKAN_PREVIEW
    if (const mlt_vulkan_export_api *api = exportApi())
        return api->seen(VulkanPreviewInternal::sideIndex(hdr), slot);
#else
    Q_UNUSED(hdr);
    Q_UNUSED(slot);
#endif
    return 0;
}

void VulkanPreview::frameSize(int *width, int *height)
{
    QMutexLocker lock(&s_frameMutex);
    if (width)
        *width = s_frameWidth;
    if (height)
        *height = s_frameHeight;
}

#ifdef SHOTCUT_VULKAN_PREVIEW
void VulkanPreviewInternal::copySlots(Slot out[MLT_VULKAN_EXPORT_SLOTS])
{
    QMutexLocker lock(&s_frameMutex);
    for (int i = 0; i < MLT_VULKAN_EXPORT_SLOTS; i++)
        out[i] = s_export.exportSlots[i];
}
#endif
