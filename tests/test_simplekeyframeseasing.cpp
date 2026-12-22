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

#include "shotcut_mlt_properties.h"
#include "simplekeyframeeasing.h"

#include <MltFactory.h>
#include <MltProperties.h>
#include <QtTest>

#include <cmath>

using SimpleKeyframeEasing::PropertyKind;
using SimpleKeyframeEasing::PropertySpec;

class TestSimpleKeyframesEasing : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase() { QVERIFY(Mlt::Factory::init()); }
    void cleanupTestCase() { Mlt::Factory::close(); }

    void validTypeBounds()
    {
        QVERIFY(!SimpleKeyframeEasing::isValidType(-1));
        QVERIFY(SimpleKeyframeEasing::isValidType(mlt_keyframe_discrete));
        QVERIFY(SimpleKeyframeEasing::isValidType(mlt_keyframe_linear));
        QVERIFY(SimpleKeyframeEasing::isValidType(mlt_keyframe_bounce_in_out));
        QVERIFY(!SimpleKeyframeEasing::isValidType(mlt_keyframe_bounce_in_out + 1));
    }

    void resolveForPositionAppliesIndependentEasingAndLinearMiddle()
    {
        const int duration = 100;
        const int animIn = 25;
        const int animOut = 20;
        const int inType = mlt_keyframe_bounce_out;
        const int outType = mlt_keyframe_cubic_in;

        // Animate In start
        QCOMPARE(SimpleKeyframeEasing::resolveForPosition(0,
                                                          duration,
                                                          animIn,
                                                          animOut,
                                                          inType,
                                                          outType),
                 mlt_keyframe_bounce_out);
        // Animate In end / middle hold start must stay linear
        QCOMPARE(SimpleKeyframeEasing::resolveForPosition(animIn - 1,
                                                          duration,
                                                          animIn,
                                                          animOut,
                                                          inType,
                                                          outType),
                 mlt_keyframe_linear);
        // Animate Out start
        QCOMPARE(SimpleKeyframeEasing::resolveForPosition(duration - animOut,
                                                          duration,
                                                          animIn,
                                                          animOut,
                                                          inType,
                                                          outType),
                 mlt_keyframe_cubic_in);
        // Animate Out end must stay linear
        QCOMPARE(SimpleKeyframeEasing::resolveForPosition(duration - 1,
                                                          duration,
                                                          animIn,
                                                          animOut,
                                                          inType,
                                                          outType),
                 mlt_keyframe_linear);
    }

    void resolveForPositionSingleFrameAnimateOut()
    {
        // Fade-out filters clamp a 1-frame fade out to duration - 2; duration - 1 must stay linear
        QCOMPARE(SimpleKeyframeEasing::resolveForPosition(98,
                                                          100,
                                                          0,
                                                          1,
                                                          mlt_keyframe_linear,
                                                          mlt_keyframe_sinusoidal_out),
                 mlt_keyframe_sinusoidal_out);
        QCOMPARE(SimpleKeyframeEasing::resolveForPosition(99,
                                                          100,
                                                          0,
                                                          1,
                                                          mlt_keyframe_linear,
                                                          mlt_keyframe_sinusoidal_out),
                 mlt_keyframe_linear);

        // applyType and readType must target keyframe at duration - 2, not the final keyframe
        Mlt::Properties props;
        props.anim_set("level", 1.0, 98, 100, mlt_keyframe_linear);
        props.anim_set("level", 0.0, 99, 100, mlt_keyframe_linear);
        const QVector<PropertySpec> specs{{"level", PropertyKind::Double}};
        const QStringList modified = SimpleKeyframeEasing::applyType(props,
                                                                     specs,
                                                                     true,
                                                                     100,
                                                                     1,
                                                                     mlt_keyframe_sinusoidal_out);
        QCOMPARE(modified, QStringList{"level"});
        Mlt::Animation anim = props.get_animation("level");
        QCOMPARE(anim.key_get_type(0), mlt_keyframe_sinusoidal_out);
        QCOMPARE(anim.key_get_type(1), mlt_keyframe_linear);
        QCOMPARE(SimpleKeyframeEasing::readType(props, specs, true, 100, 0, 1),
                 mlt_keyframe_sinusoidal_out);
    }

    void applyAndReadAcrossNumericRectAndColor()
    {
        Mlt::Properties props;
        const int duration = 100;
        const int animIn = 25;
        const int animOut = 20;

        // Numeric property
        props.anim_set("level", 0.0, 0, duration, mlt_keyframe_linear);
        props.anim_set("level", 1.0, animIn - 1, duration, mlt_keyframe_linear);
        props.anim_set("level", 1.0, duration - animOut, duration, mlt_keyframe_linear);
        props.anim_set("level", 0.0, duration - 1, duration, mlt_keyframe_linear);

        // Rect property
        mlt_rect r0{0, 0, 100, 100, 1.0};
        mlt_rect r1{50, 50, 200, 200, 1.0};
        props.anim_set("rect", r0, 0, duration, mlt_keyframe_linear);
        props.anim_set("rect", r1, animIn - 1, duration, mlt_keyframe_linear);
        props.anim_set("rect", r1, duration - animOut, duration, mlt_keyframe_linear);
        props.anim_set("rect", r0, duration - 1, duration, mlt_keyframe_linear);

        // Color property
        mlt_color c0{0, 0, 0, 255};
        mlt_color c1{255, 255, 255, 255};
        props.anim_set("color", c0, 0, duration, mlt_keyframe_linear);
        props.anim_set("color", c1, animIn - 1, duration, mlt_keyframe_linear);
        props.anim_set("color", c1, duration - animOut, duration, mlt_keyframe_linear);
        props.anim_set("color", c0, duration - 1, duration, mlt_keyframe_linear);

        const QVector<PropertySpec> specs{
            {"level", PropertyKind::Double},
            {"rect", PropertyKind::Rect},
            {"color", PropertyKind::Color},
        };
        const QStringList allProps{"level", "rect", "color"};

        // Apply Animate In easing
        const QStringList inChanged = SimpleKeyframeEasing::applyType(props,
                                                                      specs,
                                                                      false,
                                                                      duration,
                                                                      animOut,
                                                                      mlt_keyframe_elastic_out);
        QCOMPARE(inChanged, allProps);

        // Apply independent Animate Out easing
        const QStringList outChanged = SimpleKeyframeEasing::applyType(props,
                                                                       specs,
                                                                       true,
                                                                       duration,
                                                                       animOut,
                                                                       mlt_keyframe_quadratic_in);
        QCOMPARE(outChanged, allProps);

        // Verify fallback readType (before shotcut:animInType / animOutType exist)
        QCOMPARE(SimpleKeyframeEasing::readType(props, specs, false, duration, animIn, animOut),
                 mlt_keyframe_elastic_out);
        QCOMPARE(SimpleKeyframeEasing::readType(props, specs, true, duration, animIn, animOut),
                 mlt_keyframe_quadratic_in);

        // Verify middle keyframe remained linear on all three properties
        for (const QString &name : allProps) {
            Mlt::Animation anim = props.get_animation(qUtf8Printable(name));
            QVERIFY(anim.is_valid());
            QCOMPARE(anim.key_count(), 4);
            QCOMPARE(anim.key_get_type(0), mlt_keyframe_elastic_out);
            QCOMPARE(anim.key_get_type(1), mlt_keyframe_linear);
            QCOMPARE(anim.key_get_type(2), mlt_keyframe_quadratic_in);
            QCOMPARE(anim.key_get_type(3), mlt_keyframe_linear);
        }

        // Verify explicit shotcut:* properties take precedence
        props.set(kShotcutAnimInTypeProperty, int(mlt_keyframe_back_out));
        props.set(kShotcutAnimOutTypeProperty, int(mlt_keyframe_circular_in_out));
        QCOMPARE(SimpleKeyframeEasing::readType(props, specs, false, duration, animIn, animOut),
                 mlt_keyframe_back_out);
        QCOMPARE(SimpleKeyframeEasing::readType(props, specs, true, duration, animIn, animOut),
                 mlt_keyframe_circular_in_out);
    }

    void unparsedRectStringPreservesAllComponents()
    {
        // Simulate a rect property loaded from XML (unparsed string, e.g. gangedRectProperties)
        Mlt::Properties props;
        props.set("shotcut:corner1", "0=10 20 300 400 1; 24=50 60 300 400 1");
        const QVector<PropertySpec> specs{{"shotcut:corner1", PropertyKind::Rect}};
        const QStringList modified = SimpleKeyframeEasing::applyType(props,
                                                                     specs,
                                                                     false,
                                                                     100,
                                                                     0,
                                                                     mlt_keyframe_cubic_out);
        QCOMPARE(modified, QStringList{"shotcut:corner1"});
        const mlt_rect r0 = props.anim_get_rect("shotcut:corner1", 0, 100);
        const mlt_rect r1 = props.anim_get_rect("shotcut:corner1", 24, 100);
        QCOMPARE(r0.x, 10.0);
        QCOMPARE(r0.y, 20.0);
        QCOMPARE(r0.w, 300.0);
        QCOMPARE(r0.h, 400.0);
        QCOMPARE(r1.x, 50.0);
        QCOMPARE(r1.y, 60.0);
        Mlt::Animation anim = props.get_animation("shotcut:corner1");
        QVERIFY(anim.is_valid());
        QCOMPARE(anim.key_get_type(0), mlt_keyframe_cubic_out);
    }

    void fadeKeyframeTypeValidationAndFallbacks()
    {
        // Scalar (non-animated) property falls back to defaultType
        Mlt::Properties props;
        props.set("opacity", "1.0");
        QCOMPARE(SimpleKeyframeEasing::fadeKeyframeType(props,
                                                        "opacity",
                                                        true,
                                                        100,
                                                        mlt_keyframe_smooth_natural),
                 mlt_keyframe_smooth_natural);

        // Invalid stored shotcut:animOutType falls back safely
        props.set(kShotcutAnimOutTypeProperty, 999);
        QCOMPARE(SimpleKeyframeEasing::fadeKeyframeType(props,
                                                        "opacity",
                                                        true,
                                                        100,
                                                        mlt_keyframe_smooth_natural),
                 mlt_keyframe_smooth_natural);

        // Existing unparsed animation string is honored when shotcut:animOutType is absent
        Mlt::Properties animProps;
        animProps.set("level", "80~=0; 99=-60");
        QCOMPARE(SimpleKeyframeEasing::fadeKeyframeType(animProps,
                                                        "level",
                                                        true,
                                                        100,
                                                        mlt_keyframe_linear),
                 mlt_keyframe_smooth_loose);

        // Valid shotcut:animOutType takes precedence
        animProps.set(kShotcutAnimOutTypeProperty, int(mlt_keyframe_bounce_out));
        QCOMPARE(SimpleKeyframeEasing::fadeKeyframeType(animProps,
                                                        "level",
                                                        true,
                                                        100,
                                                        mlt_keyframe_linear),
                 mlt_keyframe_bounce_out);
    }

    void sampleCurveCoversEndpointsAndAllTypes()
    {
        for (int type = mlt_keyframe_discrete; type <= mlt_keyframe_bounce_in_out; ++type) {
            const QVector<double> samples = SimpleKeyframeEasing::sampleCurve(type, 32);
            QCOMPARE(samples.size(), 33);
            QVERIFY(std::abs(samples.first() - 0.0) < 1e-6);
            QVERIFY(std::abs(samples.last() - 1.0) < 1e-6);
        }
        // Invalid type falls back to linear
        const QVector<double> fallback = SimpleKeyframeEasing::sampleCurve(999, 4);
        QCOMPARE(fallback.size(), 5);
        QVERIFY(std::abs(fallback[2] - 0.5) < 1e-6);
    }
};

QTEST_MAIN(TestSimpleKeyframesEasing)
#include "test_simplekeyframeseasing.moc"
