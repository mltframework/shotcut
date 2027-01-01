/*
 * Copyright (c) 2026-2027 Meltytech, LLC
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

#include "gopro360encode.h"

namespace {

enum class DecodeMode { VulkanHw, VideoToolboxUpload, SoftwareUpload };

struct EncoderSpec
{
    QString name;
    QString postV360Chain;
    QStringList codecArgs;
};

QString decodeLabel(DecodeMode mode)
{
    switch (mode) {
    case DecodeMode::VulkanHw:
        return QStringLiteral("Vulkan decode");
    case DecodeMode::VideoToolboxUpload:
        return QStringLiteral("VideoToolbox decode");
    case DecodeMode::SoftwareUpload:
        return QStringLiteral("Software decode");
    }
    return QString();
}

QString vulkanSwPixelFormat(bool is10Bit)
{
    return is10Bit ? QStringLiteral("p010le") : QStringLiteral("nv12");
}

QString softwareYuv420Format(bool is10Bit)
{
    return is10Bit ? QStringLiteral("yuv420p10le") : QStringLiteral("yuv420p");
}

QString hwDownloadToYuv420(bool is10Bit)
{
    return QStringLiteral("hwdownload,format=%1,format=%2")
        .arg(vulkanSwPixelFormat(is10Bit), softwareYuv420Format(is10Bit));
}

QString setparamsInputRange(bool fullRange)
{
    return fullRange ? QStringLiteral("pc") : QStringLiteral("tv");
}

EncoderSpec hevcVulkanEncoder()
{
    return {
        QStringLiteral("hevc_vulkan"),
        QString(),
        {
            QStringLiteral("-codec:v"),
            QStringLiteral("hevc_vulkan"),
            QStringLiteral("-rc_mode"),
            QStringLiteral("cqp"),
            QStringLiteral("-qp"),
            QStringLiteral("18"),
            QStringLiteral("-g"),
            QStringLiteral("1"),
            QStringLiteral("-tag:v"),
            QStringLiteral("hvc1"),
        },
    };
}

EncoderSpec hevcVideoToolboxEncoder(GoPro360HwPolicy policy, bool is10Bit)
{
    const QString pixFmt = vulkanSwPixelFormat(is10Bit);
    QStringList args = {
        QStringLiteral("-codec:v"),
        QStringLiteral("hevc_videotoolbox"),
        QStringLiteral("-pix_fmt"),
        pixFmt,
        QStringLiteral("-tag:v"),
        QStringLiteral("hvc1"),
        QStringLiteral("-g"),
        QStringLiteral("1"),
    };
    // Constant quality is only implemented for VideoToolbox on Apple Silicon.
    if (policy == GoPro360HwPolicy::MacArm) {
        args << QStringLiteral("-q:v") << QStringLiteral("75");
    } else {
        args << QStringLiteral("-b:v") << QStringLiteral("200M");
    }
    if (is10Bit) {
        args << QStringLiteral("-profile:v") << QStringLiteral("main10");
    }
    return {
        QStringLiteral("hevc_videotoolbox"),
        QStringLiteral("hwdownload,format=%1").arg(pixFmt),
        args,
    };
}

EncoderSpec libx265Encoder(bool is10Bit)
{
    const QString yuv420Fmt = softwareYuv420Format(is10Bit);
    QStringList args = {
        QStringLiteral("-codec:v"),
        QStringLiteral("libx265"),
        QStringLiteral("-tag:v"),
        QStringLiteral("hvc1"),
        QStringLiteral("-pix_fmt"),
        yuv420Fmt,
        QStringLiteral("-preset"),
        QStringLiteral("medium"),
        QStringLiteral("-g"),
        QStringLiteral("1"),
        QStringLiteral("-crf"),
        QStringLiteral("15"),
    };
    if (is10Bit) {
        args << QStringLiteral("-profile:v") << QStringLiteral("main10");
    }
    return {
        QStringLiteral("libx265"),
        hwDownloadToYuv420(is10Bit),
        args,
    };
}

EncoderSpec proresVideoToolboxEncoder(bool fullRange)
{
    return {
        QStringLiteral("prores_videotoolbox"),
        QStringLiteral("setparams=range=%1,libplacebo=format=p210le:range=tv,"
                       "hwdownload,format=p210le")
            .arg(setparamsInputRange(fullRange)),
        {
            QStringLiteral("-codec:v"),
            QStringLiteral("prores_videotoolbox"),
            QStringLiteral("-profile:v"),
            QStringLiteral("standard"),
            QStringLiteral("-pix_fmt"),
            QStringLiteral("p210le"),
        },
    };
}

EncoderSpec proresVulkanEncoder(bool fullRange)
{
    return {
        QStringLiteral("prores_ks_vulkan"),
        QStringLiteral("setparams=range=%1,libplacebo=format=yuv422p10le:range=tv")
            .arg(setparamsInputRange(fullRange)),
        {
            QStringLiteral("-codec:v"),
            QStringLiteral("prores_ks_vulkan"),
            QStringLiteral("-profile:v"),
            QStringLiteral("standard"),
        },
    };
}

EncoderSpec proresSwEncoder(bool is10Bit, bool fullRange)
{
    const QString inRange = fullRange ? QStringLiteral("full") : QStringLiteral("mpeg");
    return {
        QStringLiteral("prores_ks"),
        QStringLiteral("hwdownload,format=%1,scale=in_range=%2:out_range=mpeg,format=yuv422p10le")
            .arg(vulkanSwPixelFormat(is10Bit), inRange),
        {
            QStringLiteral("-codec:v"),
            QStringLiteral("prores_ks"),
            QStringLiteral("-profile:v"),
            QStringLiteral("standard"),
            QStringLiteral("-pix_fmt"),
            QStringLiteral("yuv422p10le"),
        },
    };
}

EncoderSpec ffv1VulkanEncoder()
{
    return {
        QStringLiteral("ffv1_vulkan"),
        QString(),
        {
            QStringLiteral("-codec:v"),
            QStringLiteral("ffv1_vulkan"),
        },
    };
}

EncoderSpec ffv1SwEncoder(bool is10Bit)
{
    return {
        QStringLiteral("ffv1"),
        hwDownloadToYuv420(is10Bit),
        {
            QStringLiteral("-codec:v"),
            QStringLiteral("ffv1"),
            QStringLiteral("-level"),
            QStringLiteral("3"),
            QStringLiteral("-pix_fmt"),
            softwareYuv420Format(is10Bit),
        },
    };
}

QStringList colorMetadataArgs(int colorspace, bool fullRange)
{
    QStringList args;
    args << QStringLiteral("-color_range")
         << (fullRange ? QStringLiteral("2") : QStringLiteral("1"));
    if (colorspace == 9 || colorspace == 10 || colorspace == 2020 || colorspace == 2021) {
        args << QStringLiteral("-colorspace") << QStringLiteral("bt2020nc")
             << QStringLiteral("-color_primaries") << QStringLiteral("bt2020");
    } else {
        args << QStringLiteral("-colorspace") << QStringLiteral("bt709")
             << QStringLiteral("-color_primaries") << QStringLiteral("bt709")
             << QStringLiteral("-color_trc") << QStringLiteral("bt709");
    }
    return args;
}

QString buildV360FilterGraph(const GoPro360EncodeRequest &request,
                             const QSize &erpSize,
                             DecodeMode decodeMode,
                             const QString &postV360Chain)
{
    const QString sendcmd
        = request.sendcmdFile.isEmpty()
              ? QString()
              : QStringLiteral("sendcmd=f='%1'").arg(escapeFfmpegFilterPath(request.sendcmdFile));

    QString graph;
    if (decodeMode == DecodeMode::VulkanHw) {
        graph = sendcmd.isEmpty() ? QStringLiteral("[0:v:0][0:v:1]")
                                  : QStringLiteral("[0:v:0]%1[vf];[vf][0:v:1]").arg(sendcmd);
    } else {
        const QString uploadFmt = vulkanSwPixelFormat(request.is10Bit);
        const QString frontSuffix = sendcmd.isEmpty() ? QString() : QLatin1Char(',') + sendcmd;
        graph = QStringLiteral(
                    "[0:v:0]format=%1,hwupload%2[vf];[0:v:1]format=%1,hwupload[vr];[vf][vr]")
                    .arg(uploadFmt, frontSuffix);
    }

    graph += QStringLiteral("v360_vulkan=input=gopromax:output=e:w=%1:h=%2:rorder=rpy")
                 .arg(erpSize.width())
                 .arg(erpSize.height());
    if (!postV360Chain.isEmpty()) {
        graph += QLatin1Char(',') + postV360Chain;
    }
    graph += QStringLiteral("[vout]");
    return graph;
}

QStringList assembleCommand(const GoPro360EncodeRequest &request,
                            const QSize &erpSize,
                            DecodeMode decodeMode,
                            const EncoderSpec &encoder)
{
    // FFmpeg's CPU v360 filter does not implement GoPro MAX dual-track EAC seam
    // blending (input=gopromax); only v360_vulkan does. Fallback attempts therefore
    // fall back on decode and encode while keeping Vulkan initialized for v360_vulkan.
    QStringList args;
    args << QStringLiteral("-loglevel") << QStringLiteral("verbose");
    args << QStringLiteral("-init_hw_device") << QStringLiteral("vulkan=vk");
    args << QStringLiteral("-filter_hw_device") << QStringLiteral("vk");
    if (decodeMode == DecodeMode::VulkanHw) {
        args << QStringLiteral("-hwaccel") << QStringLiteral("vulkan");
        args << QStringLiteral("-hwaccel_device") << QStringLiteral("vk");
        args << QStringLiteral("-hwaccel_output_format") << QStringLiteral("vulkan");
    } else if (decodeMode == DecodeMode::VideoToolboxUpload) {
        args << QStringLiteral("-hwaccel") << QStringLiteral("videotoolbox");
    }
    args << QStringLiteral("-i") << request.inputFile;
    args << QStringLiteral("-max_muxing_queue_size") << QStringLiteral("9999");
    args << QStringLiteral("-filter_complex")
         << buildV360FilterGraph(request, erpSize, decodeMode, encoder.postV360Chain);
    args << QStringLiteral("-map") << QStringLiteral("[vout]");

    if (request.format == GoPro360EncodeRequest::LossyHevcMp4) {
        // MP4 keeps primary stereo track as AC-3; 4-channel Ambisonic PCM is preserved in MOV.
        args << QStringLiteral("-map") << QStringLiteral("0:a:0?");
    } else {
        args << QStringLiteral("-map") << QStringLiteral("0:a?");
    }

    const bool outputFullRange = (request.format != GoPro360EncodeRequest::IntermediateProResMov)
                                 && request.fullRange;
    args << QStringLiteral("-map_metadata") << QStringLiteral("0");
    args << QStringLiteral("-ignore_unknown");
    args << colorMetadataArgs(request.colorspace, outputFullRange);

    if (request.format == GoPro360EncodeRequest::LossyHevcMp4) {
        args << QStringLiteral("-f") << QStringLiteral("mp4");
        args << QStringLiteral("-codec:a") << QStringLiteral("ac3");
        args << QStringLiteral("-b:a") << QStringLiteral("512k");
    } else {
        args << QStringLiteral("-f") << QStringLiteral("mov");
        args << QStringLiteral("-codec:a") << QStringLiteral("pcm_f32le");
    }

    args << encoder.codecArgs;
    args << QStringLiteral("-y") << request.outputFile;
    return args;
}

} // namespace

GoPro360HwPolicy nativeGoPro360HwPolicy()
{
#if defined(Q_OS_MAC) && defined(Q_PROCESSOR_ARM)
    return GoPro360HwPolicy::MacArm;
#elif defined(Q_OS_MAC)
    return GoPro360HwPolicy::MacIntel;
#else
    return GoPro360HwPolicy::Vulkan;
#endif
}

QSize computeGoPro360ErpSize(int sourceHeight)
{
    const int h = (sourceHeight > 0 ? sourceHeight : 1344) * 2;
    return QSize(h * 2, h);
}

QString escapeFfmpegFilterPath(const QString &path)
{
    QString escaped = path;
    escaped.replace(QLatin1Char('\\'), QLatin1Char('/'));
    // FFmpeg parses filter_complex in two passes: graphparser strips the outer
    // single quotes, then av_opt_set_from_string splits on ':' and parses '\''.
    // Inside '...', '\:' survives pass 1 and escapes ':' in pass 2, while
    // "'\\\''" produces "\'" after pass 1 and a literal "'" after pass 2.
    escaped.replace(QLatin1Char(':'), QStringLiteral("\\:"));
    escaped.replace(QLatin1Char('\''), QStringLiteral("'\\\\\\''"));
    return escaped;
}

GoPro360EncodePlan buildGoPro360EncodePlan(const GoPro360EncodeRequest &request)
{
    GoPro360EncodePlan plan;
    const QSize erpSize = computeGoPro360ErpSize(request.sourceHeight);
    plan.outputWidth = erpSize.width();
    plan.outputHeight = erpSize.height();

    const GoPro360HwPolicy policy = request.hwPolicy;
    const bool useMacVideoToolbox = (policy == GoPro360HwPolicy::MacArm
                                     || policy == GoPro360HwPolicy::MacIntel);

    auto addAttempt = [&](DecodeMode decodeMode, const EncoderSpec &encoder) {
        plan.attempts.append(
            {QStringLiteral("%1 + v360_vulkan + %2").arg(decodeLabel(decodeMode), encoder.name),
             assembleCommand(request, erpSize, decodeMode, encoder)});
    };

    switch (request.format) {
    case GoPro360EncodeRequest::LossyHevcMp4: {
        const EncoderSpec libx265 = libx265Encoder(request.is10Bit);
        if (useMacVideoToolbox) {
            addAttempt(DecodeMode::VideoToolboxUpload,
                       hevcVideoToolboxEncoder(policy, request.is10Bit));
            addAttempt(DecodeMode::VideoToolboxUpload, libx265);
        } else {
            addAttempt(DecodeMode::VulkanHw, hevcVulkanEncoder());
            addAttempt(DecodeMode::VulkanHw, libx265);
        }
        addAttempt(DecodeMode::SoftwareUpload, libx265);
        break;
    }

    case GoPro360EncodeRequest::IntermediateProResMov: {
        const EncoderSpec proresVulkan = proresVulkanEncoder(request.fullRange);
        const EncoderSpec proresSw = proresSwEncoder(request.is10Bit, request.fullRange);
        if (useMacVideoToolbox) {
            // Only Apple Silicon (Pro/Max/Ultra) has a hardware ProRes encoder.
            if (policy == GoPro360HwPolicy::MacArm) {
                addAttempt(DecodeMode::VideoToolboxUpload,
                           proresVideoToolboxEncoder(request.fullRange));
            }
            addAttempt(DecodeMode::VideoToolboxUpload, proresVulkan);
            addAttempt(DecodeMode::VideoToolboxUpload, proresSw);
        } else {
            addAttempt(DecodeMode::VulkanHw, proresVulkan);
            addAttempt(DecodeMode::SoftwareUpload, proresVulkan);
        }
        addAttempt(DecodeMode::SoftwareUpload, proresSw);
        break;
    }

    case GoPro360EncodeRequest::LosslessFfv1Mov: {
        const EncoderSpec ffv1Vulkan = ffv1VulkanEncoder();
        const EncoderSpec ffv1Sw = ffv1SwEncoder(request.is10Bit);
        if (useMacVideoToolbox) {
            addAttempt(DecodeMode::VideoToolboxUpload, ffv1Vulkan);
            addAttempt(DecodeMode::VideoToolboxUpload, ffv1Sw);
        } else {
            addAttempt(DecodeMode::VulkanHw, ffv1Vulkan);
            addAttempt(DecodeMode::SoftwareUpload, ffv1Vulkan);
        }
        addAttempt(DecodeMode::SoftwareUpload, ffv1Sw);
        break;
    }
    }

    return plan;
}
