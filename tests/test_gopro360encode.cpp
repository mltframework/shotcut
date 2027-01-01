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

#include <QtTest>

namespace {

QString optionValue(const QStringList &args, const QString &flag)
{
    const int idx = args.indexOf(flag);
    return (idx >= 0 && idx + 1 < args.size()) ? args[idx + 1] : QString();
}

void verifyBeforeInput(const QStringList &args, const QString &flag, const QString &value)
{
    const int inputIdx = args.indexOf(QStringLiteral("-i"));
    QVERIFY(inputIdx > 0);
    const int flagIdx = args.indexOf(flag);
    QVERIFY(flagIdx >= 0);
    QVERIFY(flagIdx + 1 < inputIdx);
    QCOMPARE(args[flagIdx + 1], value);
}

void verifyVulkanInitBeforeInput(const QStringList &args)
{
    verifyBeforeInput(args, QStringLiteral("-init_hw_device"), QStringLiteral("vulkan=vk"));
    verifyBeforeInput(args, QStringLiteral("-filter_hw_device"), QStringLiteral("vk"));
}

void verifyVideoToolboxDecode(const QStringList &args)
{
    verifyVulkanInitBeforeInput(args);
    verifyBeforeInput(args, QStringLiteral("-hwaccel"), QStringLiteral("videotoolbox"));
    QVERIFY(!args.contains(QStringLiteral("-hwaccel_device")));
    QVERIFY(!args.contains(QStringLiteral("-hwaccel_output_format")));
}

void verifyVulkanDecode(const QStringList &args)
{
    verifyVulkanInitBeforeInput(args);
    verifyBeforeInput(args, QStringLiteral("-hwaccel"), QStringLiteral("vulkan"));
    verifyBeforeInput(args, QStringLiteral("-hwaccel_device"), QStringLiteral("vk"));
    verifyBeforeInput(args, QStringLiteral("-hwaccel_output_format"), QStringLiteral("vulkan"));
}

void verifySoftwareDecode(const QStringList &args)
{
    verifyVulkanInitBeforeInput(args);
    QVERIFY(!args.contains(QStringLiteral("-hwaccel")));
    QVERIFY(!args.contains(QStringLiteral("-hwaccel_device")));
    QVERIFY(!args.contains(QStringLiteral("-hwaccel_output_format")));
}

} // namespace

class TestGoPro360Encode : public QObject
{
    Q_OBJECT

private slots:
    void erpResolutionStacking()
    {
        QCOMPARE(computeGoPro360ErpSize(1344), QSize(5376, 2688));
        QCOMPARE(computeGoPro360ErpSize(1920), QSize(7680, 3840));
        QCOMPARE(computeGoPro360ErpSize(1001), QSize(4004, 2002));
        QCOMPARE(computeGoPro360ErpSize(0), QSize(5376, 2688));
        QCOMPARE(computeGoPro360ErpSize(-480), QSize(5376, 2688));
    }

    void filterPathEscaping()
    {
        QCOMPARE(escapeFfmpegFilterPath(QStringLiteral("C:\\Users\\a'b\\cmds.txt")),
                 QStringLiteral("C\\:/Users/a'\\\\\\''b/cmds.txt"));
        QCOMPARE(escapeFfmpegFilterPath(QStringLiteral("/tmp/my clip, [1]; a'b'c:d.cmd")),
                 QStringLiteral("/tmp/my clip, [1]; a'\\\\\\''b'\\\\\\''c\\:d.cmd"));
    }

    void lossyHevcMp4Plan()
    {
        GoPro360EncodeRequest req;
        req.inputFile = QStringLiteral("/in/GS010980.360");
        req.outputFile = QStringLiteral("/out/tmp.mp4");
        req.sendcmdFile = QStringLiteral("/tmp/cmds.cmd");
        req.format = GoPro360EncodeRequest::LossyHevcMp4;
        req.sourceHeight = 1344;
        req.hwPolicy = GoPro360HwPolicy::Vulkan;

        const GoPro360EncodePlan plan = buildGoPro360EncodePlan(req);
        QCOMPARE(plan.outputWidth, 5376);
        QCOMPARE(plan.outputHeight, 2688);
        QCOMPARE(plan.attempts.size(), 3);

        // Attempt 0: Vulkan decode + hevc_vulkan
        const QStringList &a0 = plan.attempts[0].args;
        QCOMPARE(plan.attempts[0].description,
                 QStringLiteral("Vulkan decode + v360_vulkan + hevc_vulkan"));
        verifyVulkanDecode(a0);
        QCOMPARE(optionValue(a0, QStringLiteral("-codec:v")), QStringLiteral("hevc_vulkan"));
        QCOMPARE(optionValue(a0, QStringLiteral("-codec:a")), QStringLiteral("ac3"));
        QCOMPARE(optionValue(a0, QStringLiteral("-f")), QStringLiteral("mp4"));
        QCOMPARE(optionValue(a0, QStringLiteral("-g")), QStringLiteral("1"));
        QCOMPARE(optionValue(a0, QStringLiteral("-color_range")), QStringLiteral("2"));
        QVERIFY(a0.contains(QStringLiteral("0:a:0?")));
        QCOMPARE(optionValue(a0, QStringLiteral("-filter_complex")),
                 QStringLiteral("[0:v:0]sendcmd=f='/tmp/cmds.cmd'[vf];[vf][0:v:1]"
                                "v360_vulkan=input=gopromax:output=e:w=5376:h=2688:rorder=rpy"
                                "[vout]"));

        // Attempt 1: Vulkan decode + libx265
        const QStringList &a1 = plan.attempts[1].args;
        QCOMPARE(plan.attempts[1].description,
                 QStringLiteral("Vulkan decode + v360_vulkan + libx265"));
        verifyVulkanDecode(a1);
        QCOMPARE(optionValue(a1, QStringLiteral("-codec:v")), QStringLiteral("libx265"));
        QVERIFY(!a1.contains(QStringLiteral("-profile:v")));
        QVERIFY(optionValue(a1, QStringLiteral("-filter_complex"))
                    .contains(QStringLiteral("hwdownload,format=nv12,format=yuv420p")));

        // Attempt 2: Software decode + hwupload + libx265
        const QStringList &a2 = plan.attempts[2].args;
        QCOMPARE(plan.attempts[2].description,
                 QStringLiteral("Software decode + v360_vulkan + libx265"));
        verifySoftwareDecode(a2);
        QCOMPARE(optionValue(a2, QStringLiteral("-codec:v")), QStringLiteral("libx265"));
        QVERIFY(optionValue(a2, QStringLiteral("-filter_complex"))
                    .contains(QStringLiteral("format=nv12,hwupload")));

        // 10-bit limited-range Vulkan HEVC uses p010le, yuv420p10le, main10, and color_range 1.
        req.is10Bit = true;
        req.fullRange = false;
        const GoPro360EncodePlan plan10 = buildGoPro360EncodePlan(req);
        QCOMPARE(optionValue(plan10.attempts[0].args, QStringLiteral("-color_range")),
                 QStringLiteral("1"));
        QCOMPARE(optionValue(plan10.attempts[1].args, QStringLiteral("-profile:v")),
                 QStringLiteral("main10"));
        QCOMPARE(optionValue(plan10.attempts[1].args, QStringLiteral("-pix_fmt")),
                 QStringLiteral("yuv420p10le"));
        QVERIFY(optionValue(plan10.attempts[2].args, QStringLiteral("-filter_complex"))
                    .contains(QStringLiteral("format=p010le,hwupload")));
        QVERIFY(optionValue(plan10.attempts[2].args, QStringLiteral("-filter_complex"))
                    .contains(QStringLiteral("hwdownload,format=p010le,format=yuv420p10le")));
    }

    void intermediateProResMovPlan()
    {
        GoPro360EncodeRequest req;
        req.inputFile = QStringLiteral("/in/GS010980.360");
        req.outputFile = QStringLiteral("/out/tmp.mov");
        req.sendcmdFile = QStringLiteral("/tmp/cmds.cmd");
        req.format = GoPro360EncodeRequest::IntermediateProResMov;
        req.sourceHeight = 1344;
        req.hwPolicy = GoPro360HwPolicy::Vulkan;

        const GoPro360EncodePlan plan = buildGoPro360EncodePlan(req);
        QCOMPARE(plan.attempts.size(), 3);

        // Attempt 0: prores_ks_vulkan with setparams + libplacebo 422p10 limited range
        const QStringList &a0 = plan.attempts[0].args;
        verifyVulkanDecode(a0);
        QCOMPARE(optionValue(a0, QStringLiteral("-codec:v")), QStringLiteral("prores_ks_vulkan"));
        QCOMPARE(optionValue(a0, QStringLiteral("-codec:a")), QStringLiteral("pcm_f32le"));
        QCOMPARE(optionValue(a0, QStringLiteral("-f")), QStringLiteral("mov"));
        QCOMPARE(optionValue(a0, QStringLiteral("-color_range")), QStringLiteral("1"));
        QVERIFY(a0.contains(QStringLiteral("0:a?")));
        QVERIFY(optionValue(a0, QStringLiteral("-filter_complex"))
                    .contains(QStringLiteral(
                        "setparams=range=pc,libplacebo=format=yuv422p10le:range=tv")));

        // Attempt 1: Software decode + prores_ks_vulkan
        verifySoftwareDecode(plan.attempts[1].args);
        QCOMPARE(optionValue(plan.attempts[1].args, QStringLiteral("-codec:v")),
                 QStringLiteral("prores_ks_vulkan"));

        // Attempt 2: Software decode + prores_ks CPU fallback
        verifySoftwareDecode(plan.attempts[2].args);
        QCOMPARE(optionValue(plan.attempts[2].args, QStringLiteral("-codec:v")),
                 QStringLiteral("prores_ks"));
        QVERIFY(
            optionValue(plan.attempts[2].args, QStringLiteral("-filter_complex"))
                .contains(QStringLiteral("scale=in_range=full:out_range=mpeg,format=yuv422p10le")));

        // Limited-range source sets setparams=range=tv and scale=in_range=mpeg.
        req.fullRange = false;
        const GoPro360EncodePlan tvPlan = buildGoPro360EncodePlan(req);
        QVERIFY(optionValue(tvPlan.attempts[0].args, QStringLiteral("-filter_complex"))
                    .contains(QStringLiteral(
                        "setparams=range=tv,libplacebo=format=yuv422p10le:range=tv")));
        QVERIFY(
            optionValue(tvPlan.attempts[2].args, QStringLiteral("-filter_complex"))
                .contains(QStringLiteral("scale=in_range=mpeg:out_range=mpeg,format=yuv422p10le")));
    }

    void losslessFfv1MovPlan()
    {
        GoPro360EncodeRequest req;
        req.inputFile = QStringLiteral("/in/GS010980.360");
        req.outputFile = QStringLiteral("/out/tmp.mov");
        req.format = GoPro360EncodeRequest::LosslessFfv1Mov;
        req.sourceHeight = 1920;
        req.is10Bit = true;
        req.hwPolicy = GoPro360HwPolicy::Vulkan;

        const GoPro360EncodePlan plan = buildGoPro360EncodePlan(req);
        QCOMPARE(plan.outputWidth, 7680);
        QCOMPARE(plan.outputHeight, 3840);
        QCOMPARE(plan.attempts.size(), 3);

        // No sendcmd when sendcmdFile is empty.
        verifyVulkanDecode(plan.attempts[0].args);
        QVERIFY(!optionValue(plan.attempts[0].args, QStringLiteral("-filter_complex"))
                     .contains(QStringLiteral("sendcmd")));
        QCOMPARE(optionValue(plan.attempts[0].args, QStringLiteral("-codec:v")),
                 QStringLiteral("ffv1_vulkan"));
        QCOMPARE(optionValue(plan.attempts[0].args, QStringLiteral("-f")), QStringLiteral("mov"));
        QVERIFY(plan.attempts[0].args.contains(QStringLiteral("0:a?")));

        // Attempt 1: Software decode + ffv1_vulkan
        verifySoftwareDecode(plan.attempts[1].args);
        QCOMPARE(optionValue(plan.attempts[1].args, QStringLiteral("-codec:v")),
                 QStringLiteral("ffv1_vulkan"));

        // 10-bit fallback uses p010le + yuv420p10le.
        verifySoftwareDecode(plan.attempts[2].args);
        QVERIFY(optionValue(plan.attempts[2].args, QStringLiteral("-filter_complex"))
                    .contains(QStringLiteral("format=p010le,hwupload")));
        QVERIFY(optionValue(plan.attempts[2].args, QStringLiteral("-filter_complex"))
                    .contains(QStringLiteral("hwdownload,format=p010le,format=yuv420p10le")));
        QCOMPARE(optionValue(plan.attempts[2].args, QStringLiteral("-codec:v")),
                 QStringLiteral("ffv1"));
    }

    void macLossyHevcMp4Plan()
    {
        GoPro360EncodeRequest req;
        req.inputFile = QStringLiteral("/in/GS010980.360");
        req.outputFile = QStringLiteral("/out/tmp.mp4");
        req.sendcmdFile = QStringLiteral("/tmp/cmds.cmd");
        req.format = GoPro360EncodeRequest::LossyHevcMp4;
        req.sourceHeight = 1920;
        req.is10Bit = true;
        req.hwPolicy = GoPro360HwPolicy::MacArm;

        const GoPro360EncodePlan plan = buildGoPro360EncodePlan(req);
        QCOMPARE(plan.outputWidth, 7680);
        QCOMPARE(plan.outputHeight, 3840);
        QCOMPARE(plan.attempts.size(), 3);

        // Attempt 0: VideoToolbox decode + hwupload + v360_vulkan + hevc_videotoolbox
        const QStringList &a0 = plan.attempts[0].args;
        QCOMPARE(plan.attempts[0].description,
                 QStringLiteral("VideoToolbox decode + v360_vulkan + hevc_videotoolbox"));
        verifyVideoToolboxDecode(a0);
        QCOMPARE(optionValue(a0, QStringLiteral("-codec:v")), QStringLiteral("hevc_videotoolbox"));
        QCOMPARE(optionValue(a0, QStringLiteral("-pix_fmt")), QStringLiteral("p010le"));
        QCOMPARE(optionValue(a0, QStringLiteral("-tag:v")), QStringLiteral("hvc1"));
        QCOMPARE(optionValue(a0, QStringLiteral("-g")), QStringLiteral("1"));
        QCOMPARE(optionValue(a0, QStringLiteral("-profile:v")), QStringLiteral("main10"));
        QCOMPARE(optionValue(a0, QStringLiteral("-q:v")), QStringLiteral("75"));
        QVERIFY(!a0.contains(QStringLiteral("-b:v")));
        const QString fg0 = optionValue(a0, QStringLiteral("-filter_complex"));
        QVERIFY(fg0.contains(QStringLiteral("format=p010le,hwupload,sendcmd=f='/tmp/cmds.cmd'")));
        QVERIFY(fg0.endsWith(QStringLiteral("hwdownload,format=p010le[vout]")));

        // Attempt 1: VideoToolbox decode + hwupload + v360_vulkan + libx265
        const QStringList &a1 = plan.attempts[1].args;
        QCOMPARE(plan.attempts[1].description,
                 QStringLiteral("VideoToolbox decode + v360_vulkan + libx265"));
        verifyVideoToolboxDecode(a1);
        QCOMPARE(optionValue(a1, QStringLiteral("-codec:v")), QStringLiteral("libx265"));
        QVERIFY(optionValue(a1, QStringLiteral("-filter_complex"))
                    .contains(QStringLiteral("hwdownload,format=p010le,format=yuv420p10le")));

        // Attempt 2: Software decode + hwupload + v360_vulkan + libx265
        const QStringList &a2 = plan.attempts[2].args;
        QCOMPARE(plan.attempts[2].description,
                 QStringLiteral("Software decode + v360_vulkan + libx265"));
        verifySoftwareDecode(a2);
        QCOMPARE(optionValue(a2, QStringLiteral("-codec:v")), QStringLiteral("libx265"));

        // Intel macOS uses bitrate instead of -q:v (constant quality is Apple Silicon only).
        req.hwPolicy = GoPro360HwPolicy::MacIntel;
        const GoPro360EncodePlan intelPlan = buildGoPro360EncodePlan(req);
        QCOMPARE(intelPlan.attempts.size(), 3);
        const QStringList &ai0 = intelPlan.attempts[0].args;
        verifyVideoToolboxDecode(ai0);
        QCOMPARE(optionValue(ai0, QStringLiteral("-codec:v")), QStringLiteral("hevc_videotoolbox"));
        QCOMPARE(optionValue(ai0, QStringLiteral("-pix_fmt")), QStringLiteral("p010le"));
        QCOMPARE(optionValue(ai0, QStringLiteral("-profile:v")), QStringLiteral("main10"));
        QCOMPARE(optionValue(ai0, QStringLiteral("-b:v")), QStringLiteral("200M"));
        QVERIFY(!ai0.contains(QStringLiteral("-q:v")));

        // 8-bit limited-range uses nv12, color_range 1, and omits -profile:v main10.
        req.hwPolicy = GoPro360HwPolicy::MacArm;
        req.is10Bit = false;
        req.fullRange = false;
        const GoPro360EncodePlan plan8 = buildGoPro360EncodePlan(req);
        const QStringList &a8 = plan8.attempts[0].args;
        QCOMPARE(optionValue(a8, QStringLiteral("-pix_fmt")), QStringLiteral("nv12"));
        QCOMPARE(optionValue(a8, QStringLiteral("-color_range")), QStringLiteral("1"));
        QVERIFY(!a8.contains(QStringLiteral("-profile:v")));
        const QString fg8 = optionValue(a8, QStringLiteral("-filter_complex"));
        QVERIFY(fg8.contains(QStringLiteral("format=nv12,hwupload")));
        QVERIFY(fg8.endsWith(QStringLiteral("hwdownload,format=nv12[vout]")));
    }

    void macIntermediateProResMovPlan()
    {
        GoPro360EncodeRequest req;
        req.inputFile = QStringLiteral("/in/GS010980.360");
        req.outputFile = QStringLiteral("/out/tmp.mov");
        req.sendcmdFile = QStringLiteral("/tmp/cmds.cmd");
        req.format = GoPro360EncodeRequest::IntermediateProResMov;
        req.sourceHeight = 1344;
        req.hwPolicy = GoPro360HwPolicy::MacArm;

        const GoPro360EncodePlan armPlan = buildGoPro360EncodePlan(req);
        QCOMPARE(armPlan.attempts.size(), 4);

        // Attempt 0: VideoToolbox decode + v360_vulkan + prores_videotoolbox
        const QStringList &a0 = armPlan.attempts[0].args;
        QCOMPARE(armPlan.attempts[0].description,
                 QStringLiteral("VideoToolbox decode + v360_vulkan + prores_videotoolbox"));
        verifyVideoToolboxDecode(a0);
        QCOMPARE(optionValue(a0, QStringLiteral("-codec:v")), QStringLiteral("prores_videotoolbox"));
        QCOMPARE(optionValue(a0, QStringLiteral("-profile:v")), QStringLiteral("standard"));
        QCOMPARE(optionValue(a0, QStringLiteral("-pix_fmt")), QStringLiteral("p210le"));
        QCOMPARE(optionValue(a0, QStringLiteral("-color_range")), QStringLiteral("1"));
        QVERIFY(optionValue(a0, QStringLiteral("-filter_complex"))
                    .contains(QStringLiteral("format=nv12,hwupload")));
        QVERIFY(optionValue(a0, QStringLiteral("-filter_complex"))
                    .contains(QStringLiteral("setparams=range=pc,libplacebo=format=p210le:range=tv,"
                                             "hwdownload,format=p210le")));

        // Attempt 1: VideoToolbox decode + v360_vulkan + prores_ks_vulkan
        const QStringList &a1 = armPlan.attempts[1].args;
        QCOMPARE(armPlan.attempts[1].description,
                 QStringLiteral("VideoToolbox decode + v360_vulkan + prores_ks_vulkan"));
        verifyVideoToolboxDecode(a1);
        QCOMPARE(optionValue(a1, QStringLiteral("-codec:v")), QStringLiteral("prores_ks_vulkan"));
        QVERIFY(optionValue(a1, QStringLiteral("-filter_complex"))
                    .contains(QStringLiteral(
                        "setparams=range=pc,libplacebo=format=yuv422p10le:range=tv")));

        // Attempt 2: VideoToolbox decode + v360_vulkan + prores_ks
        const QStringList &a2 = armPlan.attempts[2].args;
        QCOMPARE(armPlan.attempts[2].description,
                 QStringLiteral("VideoToolbox decode + v360_vulkan + prores_ks"));
        verifyVideoToolboxDecode(a2);
        QCOMPARE(optionValue(a2, QStringLiteral("-codec:v")), QStringLiteral("prores_ks"));

        // Attempt 3: Software decode + v360_vulkan + prores_ks
        const QStringList &a3 = armPlan.attempts[3].args;
        QCOMPARE(armPlan.attempts[3].description,
                 QStringLiteral("Software decode + v360_vulkan + prores_ks"));
        verifySoftwareDecode(a3);
        QCOMPARE(optionValue(a3, QStringLiteral("-codec:v")), QStringLiteral("prores_ks"));

        // Apple Silicon limited-range source sets setparams=range=tv on prores_videotoolbox.
        req.fullRange = false;
        const GoPro360EncodePlan armTvPlan = buildGoPro360EncodePlan(req);
        QVERIFY(optionValue(armTvPlan.attempts[0].args, QStringLiteral("-filter_complex"))
                    .contains(QStringLiteral("setparams=range=tv,libplacebo=format=p210le:range=tv,"
                                             "hwdownload,format=p210le")));

        // Intel macOS skips prores_videotoolbox (no hardware ProRes encoder on Intel Macs).
        req.hwPolicy = GoPro360HwPolicy::MacIntel;
        req.is10Bit = true;
        const GoPro360EncodePlan intelPlan = buildGoPro360EncodePlan(req);
        QCOMPARE(intelPlan.attempts.size(), 3);
        verifyVideoToolboxDecode(intelPlan.attempts[0].args);
        QCOMPARE(optionValue(intelPlan.attempts[0].args, QStringLiteral("-codec:v")),
                 QStringLiteral("prores_ks_vulkan"));
        QVERIFY(optionValue(intelPlan.attempts[0].args, QStringLiteral("-filter_complex"))
                    .contains(QStringLiteral("format=p010le,hwupload")));
        QVERIFY(optionValue(intelPlan.attempts[0].args, QStringLiteral("-filter_complex"))
                    .contains(QStringLiteral(
                        "setparams=range=tv,libplacebo=format=yuv422p10le:range=tv")));
        verifyVideoToolboxDecode(intelPlan.attempts[1].args);
        QCOMPARE(optionValue(intelPlan.attempts[1].args, QStringLiteral("-codec:v")),
                 QStringLiteral("prores_ks"));
        verifySoftwareDecode(intelPlan.attempts[2].args);
        QCOMPARE(optionValue(intelPlan.attempts[2].args, QStringLiteral("-codec:v")),
                 QStringLiteral("prores_ks"));
    }

    void macLosslessFfv1MovPlan()
    {
        GoPro360EncodeRequest req;
        req.inputFile = QStringLiteral("/in/GS010980.360");
        req.outputFile = QStringLiteral("/out/tmp.mov");
        req.sendcmdFile = QStringLiteral("/tmp/cmds.cmd");
        req.format = GoPro360EncodeRequest::LosslessFfv1Mov;
        req.sourceHeight = 1920;
        req.is10Bit = true;
        req.hwPolicy = GoPro360HwPolicy::MacArm;

        const GoPro360EncodePlan plan = buildGoPro360EncodePlan(req);
        QCOMPARE(plan.attempts.size(), 3);

        // Attempt 0: VideoToolbox decode + v360_vulkan + ffv1_vulkan
        const QStringList &a0 = plan.attempts[0].args;
        QCOMPARE(plan.attempts[0].description,
                 QStringLiteral("VideoToolbox decode + v360_vulkan + ffv1_vulkan"));
        verifyVideoToolboxDecode(a0);
        QCOMPARE(optionValue(a0, QStringLiteral("-codec:v")), QStringLiteral("ffv1_vulkan"));
        QVERIFY(optionValue(a0, QStringLiteral("-filter_complex"))
                    .contains(QStringLiteral("format=p010le,hwupload,sendcmd=f='/tmp/cmds.cmd'")));

        // Attempt 1: VideoToolbox decode + v360_vulkan + ffv1
        const QStringList &a1 = plan.attempts[1].args;
        QCOMPARE(plan.attempts[1].description,
                 QStringLiteral("VideoToolbox decode + v360_vulkan + ffv1"));
        verifyVideoToolboxDecode(a1);
        QCOMPARE(optionValue(a1, QStringLiteral("-codec:v")), QStringLiteral("ffv1"));
        QVERIFY(optionValue(a1, QStringLiteral("-filter_complex"))
                    .contains(QStringLiteral("hwdownload,format=p010le,format=yuv420p10le")));

        // Attempt 2: Software decode + v360_vulkan + ffv1
        const QStringList &a2 = plan.attempts[2].args;
        verifySoftwareDecode(a2);
        QCOMPARE(optionValue(a2, QStringLiteral("-codec:v")), QStringLiteral("ffv1"));

        // 8-bit without sendcmd uses nv12 + yuv420p.
        req.is10Bit = false;
        req.sendcmdFile.clear();
        const GoPro360EncodePlan plan8 = buildGoPro360EncodePlan(req);
        QVERIFY(!optionValue(plan8.attempts[0].args, QStringLiteral("-filter_complex"))
                     .contains(QStringLiteral("sendcmd")));
        QVERIFY(optionValue(plan8.attempts[1].args, QStringLiteral("-filter_complex"))
                    .contains(QStringLiteral("format=nv12,hwupload")));
        QVERIFY(optionValue(plan8.attempts[1].args, QStringLiteral("-filter_complex"))
                    .contains(QStringLiteral("hwdownload,format=nv12,format=yuv420p")));
    }

    void sendcmdPathEscapingInFilterGraph()
    {
        GoPro360EncodeRequest req;
        req.inputFile = QStringLiteral("/in/GS010980.360");
        req.outputFile = QStringLiteral("/out/tmp.mp4");
        req.sendcmdFile = QStringLiteral("C:\\tmp\\a'b:c.cmd");
        req.format = GoPro360EncodeRequest::LossyHevcMp4;
        const QString expectedSendcmd = QStringLiteral("sendcmd=f='C\\:/tmp/a'\\\\\\''b\\:c.cmd'");

        req.hwPolicy = GoPro360HwPolicy::Vulkan;
        const GoPro360EncodePlan vkPlan = buildGoPro360EncodePlan(req);
        QVERIFY(optionValue(vkPlan.attempts[0].args, QStringLiteral("-filter_complex"))
                    .contains(expectedSendcmd));
        QVERIFY(optionValue(vkPlan.attempts[2].args, QStringLiteral("-filter_complex"))
                    .contains(expectedSendcmd));

        req.hwPolicy = GoPro360HwPolicy::MacArm;
        const GoPro360EncodePlan macPlan = buildGoPro360EncodePlan(req);
        QVERIFY(optionValue(macPlan.attempts[0].args, QStringLiteral("-filter_complex"))
                    .contains(expectedSendcmd));
    }

    void nativePolicyMatchesHostOs()
    {
#if defined(Q_OS_MAC) && defined(Q_PROCESSOR_ARM)
        QCOMPARE(nativeGoPro360HwPolicy(), GoPro360HwPolicy::MacArm);
#elif defined(Q_OS_MAC)
        QCOMPARE(nativeGoPro360HwPolicy(), GoPro360HwPolicy::MacIntel);
#else
        QCOMPARE(nativeGoPro360HwPolicy(), GoPro360HwPolicy::Vulkan);
#endif
        GoPro360EncodeRequest defaultReq;
        defaultReq.inputFile = QStringLiteral("/in/a.360");
        defaultReq.outputFile = QStringLiteral("/out/b.mp4");
        QCOMPARE(defaultReq.hwPolicy, nativeGoPro360HwPolicy());

        GoPro360EncodeRequest explicitReq = defaultReq;
        explicitReq.hwPolicy = nativeGoPro360HwPolicy();
        const GoPro360EncodePlan defaultPlan = buildGoPro360EncodePlan(defaultReq);
        const GoPro360EncodePlan explicitPlan = buildGoPro360EncodePlan(explicitReq);
        QCOMPARE(defaultPlan.attempts.size(), explicitPlan.attempts.size());
        for (int i = 0; i < defaultPlan.attempts.size(); ++i) {
            QCOMPARE(defaultPlan.attempts[i].description, explicitPlan.attempts[i].description);
            QCOMPARE(defaultPlan.attempts[i].args, explicitPlan.attempts[i].args);
        }
    }

    void colorspaceMetadataMapping()
    {
        for (int cs : {9, 10, 2020, 2021}) {
            GoPro360EncodeRequest req;
            req.inputFile = QStringLiteral("/in/a.360");
            req.outputFile = QStringLiteral("/out/b.mp4");
            req.colorspace = cs;
            req.hwPolicy = GoPro360HwPolicy::Vulkan;
            const GoPro360EncodePlan plan = buildGoPro360EncodePlan(req);
            QCOMPARE(optionValue(plan.attempts[0].args, QStringLiteral("-colorspace")),
                     QStringLiteral("bt2020nc"));
            QCOMPARE(optionValue(plan.attempts[0].args, QStringLiteral("-color_primaries")),
                     QStringLiteral("bt2020"));
            QVERIFY(!plan.attempts[0].args.contains(QStringLiteral("-color_trc")));
        }

        GoPro360EncodeRequest bt709Req;
        bt709Req.inputFile = QStringLiteral("/in/a.360");
        bt709Req.outputFile = QStringLiteral("/out/b.mp4");
        bt709Req.colorspace = 709;
        bt709Req.hwPolicy = GoPro360HwPolicy::MacArm;
        const GoPro360EncodePlan bt709Plan = buildGoPro360EncodePlan(bt709Req);
        QCOMPARE(optionValue(bt709Plan.attempts[0].args, QStringLiteral("-colorspace")),
                 QStringLiteral("bt709"));
        QCOMPARE(optionValue(bt709Plan.attempts[0].args, QStringLiteral("-color_primaries")),
                 QStringLiteral("bt709"));
        QCOMPARE(optionValue(bt709Plan.attempts[0].args, QStringLiteral("-color_trc")),
                 QStringLiteral("bt709"));
    }
};

QTEST_APPLESS_MAIN(TestGoPro360Encode)
#include "test_gopro360encode.moc"
