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
        const QStringList propsList{"level"};
        const QStringList modified = SimpleKeyframeEasing::applyType(props,
                                                                     propsList,
                                                                     true,
                                                                     100,
                                                                     1,
                                                                     mlt_keyframe_sinusoidal_out);
        QCOMPARE(modified, QStringList{"level"});
        Mlt::Animation anim = props.get_animation("level");
        QCOMPARE(anim.key_get_type(0), mlt_keyframe_sinusoidal_out);
        QCOMPARE(anim.key_get_type(1), mlt_keyframe_linear);
        QCOMPARE(SimpleKeyframeEasing::readType(props, propsList, true, 100, 0, 1),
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

        const QStringList allProps{"level", "rect", "color"};

        // Apply Animate In easing
        const QStringList inChanged = SimpleKeyframeEasing::applyType(props,
                                                                      allProps,
                                                                      false,
                                                                      duration,
                                                                      animOut,
                                                                      mlt_keyframe_elastic_out);
        QCOMPARE(inChanged, allProps);

        // Apply independent Animate Out easing
        const QStringList outChanged = SimpleKeyframeEasing::applyType(props,
                                                                       allProps,
                                                                       true,
                                                                       duration,
                                                                       animOut,
                                                                       mlt_keyframe_quadratic_in);
        QCOMPARE(outChanged, allProps);

        // Verify fallback readType (before shotcut:animInType / animOutType exist)
        QCOMPARE(SimpleKeyframeEasing::readType(props, allProps, false, duration, animIn, animOut),
                 mlt_keyframe_elastic_out);
        QCOMPARE(SimpleKeyframeEasing::readType(props, allProps, true, duration, animIn, animOut),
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
        QCOMPARE(SimpleKeyframeEasing::readType(props, allProps, false, duration, animIn, animOut),
                 mlt_keyframe_back_out);
        QCOMPARE(SimpleKeyframeEasing::readType(props, allProps, true, duration, animIn, animOut),
                 mlt_keyframe_circular_in_out);
    }

    void unparsedRectColorAndNonAnimationStrings()
    {
        // Unparsed rect and color strings loaded from XML preserve all components via anim_get
        Mlt::Properties props;
        props.set("shotcut:rect", "0=10 20 300 400 1; 24=50 60 300 400 1");
        props.set("fgcolour", "0=#ffff0000; 24=#ff00ff00");
        props.set("note", "foo=1; bar=2");

        QVERIFY(SimpleKeyframeEasing::looksLikeAnimationString("0=10 20 300 400 1; 24=50 60 300 400 1"));
        QVERIFY(SimpleKeyframeEasing::looksLikeAnimationString("00:00:00.000~=0; 00:00:01.000=1"));
        QVERIFY(SimpleKeyframeEasing::looksLikeAnimationString("-20=1; -1=0"));
        QVERIFY(!SimpleKeyframeEasing::looksLikeAnimationString("foo=1; bar=2"));
        QVERIFY(!SimpleKeyframeEasing::looksLikeAnimationString("https://example.com?a=1;b=2"));
        QVERIFY(!SimpleKeyframeEasing::looksLikeAnimationString("1.0"));

        const QStringList modified = SimpleKeyframeEasing::applyType(props,
                                                                     {"shotcut:rect",
                                                                      "fgcolour",
                                                                      "note"},
                                                                     false,
                                                                     100,
                                                                     0,
                                                                     mlt_keyframe_cubic_out);
        QCOMPARE(modified, (QStringList{"shotcut:rect", "fgcolour"}));
        // Non-animation string must remain completely untouched
        QCOMPARE(QString::fromUtf8(props.get("note")), QStringLiteral("foo=1; bar=2"));
        QVERIFY(!props.get_animation("note"));

        const mlt_rect r0 = props.anim_get_rect("shotcut:rect", 0, 100);
        const mlt_rect r1 = props.anim_get_rect("shotcut:rect", 24, 100);
        QCOMPARE(r0.x, 10.0);
        QCOMPARE(r0.y, 20.0);
        QCOMPARE(r0.w, 300.0);
        QCOMPARE(r0.h, 400.0);
        QCOMPARE(r1.x, 50.0);
        QCOMPARE(r1.y, 60.0);
        Mlt::Animation rectAnim = props.get_animation("shotcut:rect");
        QVERIFY(rectAnim.is_valid());
        QCOMPARE(rectAnim.key_get_type(0), mlt_keyframe_cubic_out);

        const mlt_color c0 = props.anim_get_color("fgcolour", 0, 100);
        const mlt_color c1 = props.anim_get_color("fgcolour", 24, 100);
        QCOMPARE(c0.r, 0xff);
        QCOMPARE(c0.g, 0x00);
        QCOMPARE(c0.b, 0x00);
        QCOMPARE(c0.a, 0xff);
        QCOMPARE(c1.r, 0x00);
        QCOMPARE(c1.g, 0xff);
        QCOMPARE(c1.b, 0x00);
        QCOMPARE(c1.a, 0xff);
        Mlt::Animation colorAnim = props.get_animation("fgcolour");
        QVERIFY(colorAnim.is_valid());
        QCOMPARE(colorAnim.key_get_type(0), mlt_keyframe_cubic_out);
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

    void readTypeHandlesLegacyPresetWithDifferentDuration()
    {
        const QStringList propsList{"level"};

        // Legacy preset saved on 100-frame clip (animOut=20) loaded onto 200-frame clip
        Mlt::Properties outOnly;
        outOnly.set("level", "80~=1; 99=0");
        QCOMPARE(SimpleKeyframeEasing::readType(outOnly, propsList, true, 200, 0, 20),
                 mlt_keyframe_smooth_loose);

        // Legacy preset with both animIn and animOut loaded onto 200-frame clip
        Mlt::Properties inAndOut;
        inAndOut.anim_set("level", 0.0, 0, 100, mlt_keyframe_cubic_out);
        inAndOut.anim_set("level", 1.0, 24, 100, mlt_keyframe_linear);
        inAndOut.anim_set("level", 1.0, 80, 100, mlt_keyframe_quadratic_in);
        inAndOut.anim_set("level", 0.0, 99, 100, mlt_keyframe_linear);
        QCOMPARE(SimpleKeyframeEasing::readType(inAndOut, propsList, false, 200, 25, 20),
                 mlt_keyframe_cubic_out);
        QCOMPARE(SimpleKeyframeEasing::readType(inAndOut, propsList, true, 200, 25, 20),
                 mlt_keyframe_quadratic_in);

        // Filter with only Animate In keys (2 keys) must not reuse key 0 for Animate Out
        Mlt::Properties inOnly;
        inOnly.anim_set("level", 0.0, 0, 200, mlt_keyframe_cubic_out);
        inOnly.anim_set("level", 1.0, 24, 200, mlt_keyframe_linear);
        QCOMPARE(SimpleKeyframeEasing::readType(inOnly, propsList, true, 200, 25, 20),
                 mlt_keyframe_linear);
    }
};

QTEST_MAIN(TestSimpleKeyframesEasing)
#include "test_simplekeyframeseasing.moc"
