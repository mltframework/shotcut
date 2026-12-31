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

#include "gopro360encode.h"

namespace {

enum class DecodeMode { VulkanHw, SoftwareUpload };

QString vulkanSwPixelFormat(bool is10Bit)
{
    return is10Bit ? QStringLiteral("p010le") : QStringLiteral("nv12");
}

QString softwareYuv420Format(bool is10Bit)
{
    return is10Bit ? QStringLiteral("yuv420p10le") : QStringLiteral("yuv420p");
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
    QString graph;
    const QString sendcmd
        = request.sendcmdFile.isEmpty()
              ? QString()
              : QStringLiteral("sendcmd=f='%1'").arg(escapeFfmpegFilterPath(request.sendcmdFile));

    if (decodeMode == DecodeMode::VulkanHw) {
        if (!sendcmd.isEmpty()) {
            graph += QStringLiteral("[0:v:0]%1[vf];[vf][0:v:1]").arg(sendcmd);
        } else {
            graph += QStringLiteral("[0:v:0][0:v:1]");
        }
    } else {
        const QString uploadFmt = vulkanSwPixelFormat(request.is10Bit);
        if (!sendcmd.isEmpty()) {
            graph += QStringLiteral(
                         "[0:v:0]format=%1,hwupload,%2[vf];[0:v:1]format=%1,hwupload[vr];"
                         "[vf][vr]")
                         .arg(uploadFmt, sendcmd);
        } else {
            graph += QStringLiteral("[0:v:0]format=%1,hwupload[vf];[0:v:1]format=%1,hwupload[vr];"
                                    "[vf][vr]")
                         .arg(uploadFmt);
        }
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
                            const QString &postV360Chain,
                            const QStringList &videoCodecArgs,
                            bool outputFullRange)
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
    }
    args << QStringLiteral("-i") << request.inputFile;
    args << QStringLiteral("-max_muxing_queue_size") << QStringLiteral("9999");
    args << QStringLiteral("-filter_complex")
         << buildV360FilterGraph(request, erpSize, decodeMode, postV360Chain);
    args << QStringLiteral("-map") << QStringLiteral("[vout]");

    if (request.format == GoPro360EncodeRequest::LossyHevcMp4) {
        // MP4 keeps primary stereo track as AC-3; 4-channel Ambisonic PCM is preserved in MOV.
        args << QStringLiteral("-map") << QStringLiteral("0:a:0?");
    } else {
        args << QStringLiteral("-map") << QStringLiteral("0:a?");
    }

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

    args << videoCodecArgs;
    args << QStringLiteral("-y") << request.outputFile;
    return args;
}

} // namespace

QSize computeGoPro360ErpSize(int sourceHeight)
{
    int h = (sourceHeight > 0 ? sourceHeight : 1344) * 2;
    if (h % 2 != 0)
        ++h;
    int w = h * 2;
    return QSize(w, h);
}

QString escapeFfmpegFilterPath(const QString &path)
{
    QString escaped = path;
    escaped.replace(QLatin1Char('\\'), QLatin1Char('/'));
    // FFmpeg parses filter_complex in two passes: graphparser strips the outer
    // single quotes, then av_opt_set_from_string splits on ':' and parses '\''.
    // Inside '...', '\:' survives pass 1 and escapes ':' in pass 2, while
    // "'\\''" produces "\'" after pass 1 and a literal "'" after pass 2.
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

    const QString vkSwFmt = vulkanSwPixelFormat(request.is10Bit);
    const QString yuv420Fmt = softwareYuv420Format(request.is10Bit);

    switch (request.format) {
    case GoPro360EncodeRequest::LossyHevcMp4: {
        const QStringList hevcVulkanArgs = {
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
        };
        QStringList libx265Args = {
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
        if (request.is10Bit) {
            libx265Args << QStringLiteral("-profile:v") << QStringLiteral("main10");
        }
        const QString hwDownloadYuv420
            = QStringLiteral("hwdownload,format=%1,format=%2").arg(vkSwFmt, yuv420Fmt);

        plan.attempts.append({QStringLiteral("Vulkan decode + v360_vulkan + hevc_vulkan"),
                              assembleCommand(request,
                                              erpSize,
                                              DecodeMode::VulkanHw,
                                              QString(),
                                              hevcVulkanArgs,
                                              request.fullRange)});

        plan.attempts.append({QStringLiteral("Vulkan decode + v360_vulkan + libx265"),
                              assembleCommand(request,
                                              erpSize,
                                              DecodeMode::VulkanHw,
                                              hwDownloadYuv420,
                                              libx265Args,
                                              request.fullRange)});

        plan.attempts.append({QStringLiteral("Software decode + v360_vulkan + libx265"),
                              assembleCommand(request,
                                              erpSize,
                                              DecodeMode::SoftwareUpload,
                                              hwDownloadYuv420,
                                              libx265Args,
                                              request.fullRange)});
        break;
    }

    case GoPro360EncodeRequest::IntermediateProResMov: {
        const QString placeboToProRes = QStringLiteral("libplacebo=format=yuv422p10le:range=tv");
        const QString inRange = request.fullRange ? QStringLiteral("full") : QStringLiteral("mpeg");
        const QString swToProRes
            = QStringLiteral(
                  "hwdownload,format=%1,scale=in_range=%2:out_range=mpeg,format=yuv422p10le")
                  .arg(vkSwFmt, inRange);

        const QStringList proresVulkanArgs = {
            QStringLiteral("-codec:v"),
            QStringLiteral("prores_ks_vulkan"),
            QStringLiteral("-profile:v"),
            QStringLiteral("standard"),
        };
        const QStringList proresSwArgs = {
            QStringLiteral("-codec:v"),
            QStringLiteral("prores_ks"),
            QStringLiteral("-profile:v"),
            QStringLiteral("standard"),
            QStringLiteral("-pix_fmt"),
            QStringLiteral("yuv422p10le"),
        };

        plan.attempts.append({QStringLiteral("Vulkan decode + v360_vulkan + prores_ks_vulkan"),
                              assembleCommand(request,
                                              erpSize,
                                              DecodeMode::VulkanHw,
                                              placeboToProRes,
                                              proresVulkanArgs,
                                              false)});

        plan.attempts.append({QStringLiteral("Software decode + v360_vulkan + prores_ks_vulkan"),
                              assembleCommand(request,
                                              erpSize,
                                              DecodeMode::SoftwareUpload,
                                              placeboToProRes,
                                              proresVulkanArgs,
                                              false)});

        plan.attempts.append({QStringLiteral("Software decode + v360_vulkan + prores_ks"),
                              assembleCommand(request,
                                              erpSize,
                                              DecodeMode::SoftwareUpload,
                                              swToProRes,
                                              proresSwArgs,
                                              false)});
        break;
    }

    case GoPro360EncodeRequest::LosslessFfv1Mov: {
        const QString hwDownloadYuv420
            = QStringLiteral("hwdownload,format=%1,format=%2").arg(vkSwFmt, yuv420Fmt);
        const QStringList ffv1VulkanArgs = {
            QStringLiteral("-codec:v"),
            QStringLiteral("ffv1_vulkan"),
        };
        const QStringList ffv1SwArgs = {
            QStringLiteral("-codec:v"),
            QStringLiteral("ffv1"),
            QStringLiteral("-level"),
            QStringLiteral("3"),
            QStringLiteral("-pix_fmt"),
            yuv420Fmt,
        };

        plan.attempts.append({QStringLiteral("Vulkan decode + v360_vulkan + ffv1_vulkan"),
                              assembleCommand(request,
                                              erpSize,
                                              DecodeMode::VulkanHw,
                                              QString(),
                                              ffv1VulkanArgs,
                                              request.fullRange)});

        plan.attempts.append({QStringLiteral("Software decode + v360_vulkan + ffv1_vulkan"),
                              assembleCommand(request,
                                              erpSize,
                                              DecodeMode::SoftwareUpload,
                                              QString(),
                                              ffv1VulkanArgs,
                                              request.fullRange)});

        plan.attempts.append({QStringLiteral("Software decode + v360_vulkan + ffv1"),
                              assembleCommand(request,
                                              erpSize,
                                              DecodeMode::SoftwareUpload,
                                              hwDownloadYuv420,
                                              ffv1SwArgs,
                                              request.fullRange)});
        break;
    }
    }

    return plan;
}
