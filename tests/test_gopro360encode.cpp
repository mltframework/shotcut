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

#include <QtTest>

namespace {

QString optionValue(const QStringList &args, const QString &flag)
{
    const int idx = args.indexOf(flag);
    return (idx >= 0 && idx + 1 < args.size()) ? args[idx + 1] : QString();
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
    }

    void filterPathEscaping()
    {
        QCOMPARE(escapeFfmpegFilterPath(QStringLiteral("C:\\Users\\a'b\\cmds.txt")),
                 QStringLiteral("C\\:/Users/a'\\\\\\''b/cmds.txt"));
    }

    void lossyHevcMp4Plan()
    {
        GoPro360EncodeRequest req;
        req.inputFile = QStringLiteral("/in/GS010980.360");
        req.outputFile = QStringLiteral("/out/tmp.mp4");
        req.sendcmdFile = QStringLiteral("/tmp/cmds.cmd");
        req.format = GoPro360EncodeRequest::LossyHevcMp4;
        req.sourceHeight = 1344;

        const GoPro360EncodePlan plan = buildGoPro360EncodePlan(req);
        QCOMPARE(plan.outputWidth, 5376);
        QCOMPARE(plan.outputHeight, 2688);
        QCOMPARE(plan.attempts.size(), 3);

        // Attempt 0: Vulkan decode + hevc_vulkan
        const QStringList &a0 = plan.attempts[0].args;
        QVERIFY(!plan.attempts[0].description.isEmpty());
        QCOMPARE(optionValue(a0, QStringLiteral("-codec:v")), QStringLiteral("hevc_vulkan"));
        QCOMPARE(optionValue(a0, QStringLiteral("-codec:a")), QStringLiteral("ac3"));
        QCOMPARE(optionValue(a0, QStringLiteral("-f")), QStringLiteral("mp4"));
        QCOMPARE(optionValue(a0, QStringLiteral("-g")), QStringLiteral("1"));
        QVERIFY(a0.contains(QStringLiteral("0:a:0?")));
        QVERIFY(optionValue(a0, QStringLiteral("-filter_complex"))
                    .contains(QStringLiteral("sendcmd=f='/tmp/cmds.cmd'")));
        QVERIFY(optionValue(a0, QStringLiteral("-filter_complex"))
                    .contains(QStringLiteral(
                        "v360_vulkan=input=gopromax:output=e:w=5376:h=2688:rorder=rpy")));

        // Attempt 1: Vulkan decode + libx265
        const QStringList &a1 = plan.attempts[1].args;
        QCOMPARE(optionValue(a1, QStringLiteral("-codec:v")), QStringLiteral("libx265"));
        QVERIFY(a1.contains(QStringLiteral("-hwaccel")));
        QVERIFY(optionValue(a1, QStringLiteral("-filter_complex"))
                    .contains(QStringLiteral("hwdownload,format=nv12,format=yuv420p")));

        // Attempt 2: Software decode + hwupload + libx265
        const QStringList &a2 = plan.attempts[2].args;
        QCOMPARE(optionValue(a2, QStringLiteral("-codec:v")), QStringLiteral("libx265"));
        QVERIFY(!a2.contains(QStringLiteral("-hwaccel")));
        QVERIFY(optionValue(a2, QStringLiteral("-filter_complex"))
                    .contains(QStringLiteral("format=nv12,hwupload")));
    }

    void intermediateProResMovPlan()
    {
        GoPro360EncodeRequest req;
        req.inputFile = QStringLiteral("/in/GS010980.360");
        req.outputFile = QStringLiteral("/out/tmp.mov");
        req.sendcmdFile = QStringLiteral("/tmp/cmds.cmd");
        req.format = GoPro360EncodeRequest::IntermediateProResMov;
        req.sourceHeight = 1344;

        const GoPro360EncodePlan plan = buildGoPro360EncodePlan(req);
        QCOMPARE(plan.attempts.size(), 3);

        // Attempt 0: prores_ks_vulkan with libplacebo 422p10 limited range
        const QStringList &a0 = plan.attempts[0].args;
        QCOMPARE(optionValue(a0, QStringLiteral("-codec:v")), QStringLiteral("prores_ks_vulkan"));
        QCOMPARE(optionValue(a0, QStringLiteral("-codec:a")), QStringLiteral("pcm_f32le"));
        QCOMPARE(optionValue(a0, QStringLiteral("-f")), QStringLiteral("mov"));
        QCOMPARE(optionValue(a0, QStringLiteral("-color_range")), QStringLiteral("1"));
        QVERIFY(a0.contains(QStringLiteral("0:a?")));
        QVERIFY(optionValue(a0, QStringLiteral("-filter_complex"))
                    .contains(QStringLiteral("libplacebo=format=yuv422p10le:range=tv")));

        // Attempt 1: Software decode + prores_ks_vulkan
        QCOMPARE(optionValue(plan.attempts[1].args, QStringLiteral("-codec:v")),
                 QStringLiteral("prores_ks_vulkan"));
        QVERIFY(!plan.attempts[1].args.contains(QStringLiteral("-hwaccel")));

        // Attempt 2: Software decode + prores_ks CPU fallback
        QCOMPARE(optionValue(plan.attempts[2].args, QStringLiteral("-codec:v")),
                 QStringLiteral("prores_ks"));
        QVERIFY(
            optionValue(plan.attempts[2].args, QStringLiteral("-filter_complex"))
                .contains(QStringLiteral("scale=in_range=full:out_range=mpeg,format=yuv422p10le")));
    }

    void losslessFfv1MovPlan()
    {
        GoPro360EncodeRequest req;
        req.inputFile = QStringLiteral("/in/GS010980.360");
        req.outputFile = QStringLiteral("/out/tmp.mov");
        req.format = GoPro360EncodeRequest::LosslessFfv1Mov;
        req.sourceHeight = 1920;
        req.is10Bit = true;

        const GoPro360EncodePlan plan = buildGoPro360EncodePlan(req);
        QCOMPARE(plan.outputWidth, 7680);
        QCOMPARE(plan.outputHeight, 3840);
        QCOMPARE(plan.attempts.size(), 3);

        // No sendcmd when sendcmdFile is empty.
        QVERIFY(!optionValue(plan.attempts[0].args, QStringLiteral("-filter_complex"))
                     .contains(QStringLiteral("sendcmd")));
        QCOMPARE(optionValue(plan.attempts[0].args, QStringLiteral("-codec:v")),
                 QStringLiteral("ffv1_vulkan"));
        QCOMPARE(optionValue(plan.attempts[0].args, QStringLiteral("-f")), QStringLiteral("mov"));
        QVERIFY(plan.attempts[0].args.contains(QStringLiteral("0:a?")));

        // 10-bit fallback uses p010le + yuv420p10le.
        QVERIFY(optionValue(plan.attempts[2].args, QStringLiteral("-filter_complex"))
                    .contains(QStringLiteral("format=p010le,hwupload")));
        QVERIFY(optionValue(plan.attempts[2].args, QStringLiteral("-filter_complex"))
                    .contains(QStringLiteral("hwdownload,format=p010le,format=yuv420p10le")));
        QCOMPARE(optionValue(plan.attempts[2].args, QStringLiteral("-codec:v")),
                 QStringLiteral("ffv1"));
    }

    void bt2020ColorspaceMapping()
    {
        for (int cs : {9, 10, 2020, 2021}) {
            GoPro360EncodeRequest req;
            req.inputFile = QStringLiteral("/in/a.360");
            req.outputFile = QStringLiteral("/out/b.mp4");
            req.colorspace = cs;
            const GoPro360EncodePlan plan = buildGoPro360EncodePlan(req);
            QCOMPARE(optionValue(plan.attempts[0].args, QStringLiteral("-colorspace")),
                     QStringLiteral("bt2020nc"));
            QCOMPARE(optionValue(plan.attempts[0].args, QStringLiteral("-color_primaries")),
                     QStringLiteral("bt2020"));
        }
    }
};

QTEST_APPLESS_MAIN(TestGoPro360Encode)
#include "test_gopro360encode.moc"
