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

#include "simplekeyframeeasing.h"

#include "mltpropertieslocker.h"
#include "shotcut_mlt_properties.h"

#include <QtGlobal>

#include <cctype>
#include <cstring>

namespace SimpleKeyframeEasing {

const QVector<EasingFamily> &easingFamilies()
{
    static const QVector<EasingFamily> families = {
        {"sinu",
         mlt_keyframe_sinusoidal_in,
         mlt_keyframe_sinusoidal_out,
         mlt_keyframe_sinusoidal_in_out,
         false},
        {"quad",
         mlt_keyframe_quadratic_in,
         mlt_keyframe_quadratic_out,
         mlt_keyframe_quadratic_in_out,
         false},
        {"cube", mlt_keyframe_cubic_in, mlt_keyframe_cubic_out, mlt_keyframe_cubic_in_out, false},
        {"quar",
         mlt_keyframe_quartic_in,
         mlt_keyframe_quartic_out,
         mlt_keyframe_quartic_in_out,
         false},
        {"quin",
         mlt_keyframe_quintic_in,
         mlt_keyframe_quintic_out,
         mlt_keyframe_quintic_in_out,
         false},
        {"expo",
         mlt_keyframe_exponential_in,
         mlt_keyframe_exponential_out,
         mlt_keyframe_exponential_in_out,
         false},
        {"circ",
         mlt_keyframe_circular_in,
         mlt_keyframe_circular_out,
         mlt_keyframe_circular_in_out,
         false},
        {"back", mlt_keyframe_back_in, mlt_keyframe_back_out, mlt_keyframe_back_in_out, true},
        {"elas",
         mlt_keyframe_elastic_in,
         mlt_keyframe_elastic_out,
         mlt_keyframe_elastic_in_out,
         true},
        {"boun", mlt_keyframe_bounce_in, mlt_keyframe_bounce_out, mlt_keyframe_bounce_in_out, false},
    };
    return families;
}

bool looksLikeAnimationString(const char *raw)
{
    if (!raw || !::strchr(raw, '=') || !::strchr(raw, ';'))
        return false;
    const char *p = raw;
    int segments = 0;
    while (*p) {
        while (*p == ' ' || *p == '\t')
            ++p;
        if (!*p)
            break;
        if (*p == '-')
            ++p;
        if (!std::isdigit(static_cast<unsigned char>(*p)))
            return false;
        const char *eq = ::strchr(p, '=');
        const char *semi = ::strchr(p, ';');
        if (!eq || (semi && semi < eq))
            return false;
        ++segments;
        if (!semi)
            break;
        p = semi + 1;
    }
    return segments >= 2;
}

Mlt::Animation ensureAnimation(Mlt::Properties &properties, const QString &name, int duration)
{
    const QByteArray key = name.toUtf8();
    if (!properties.get_animation(key.constData())) {
        const char *raw = properties.get(key.constData());
        if (!looksLikeAnimationString(raw))
            return Mlt::Animation();
        properties.anim_get(key.constData(), 0, duration);
    }
    return properties.get_animation(key.constData());
}

bool isValidType(int type)
{
    return type >= mlt_keyframe_discrete && type <= mlt_keyframe_bounce_in_out;
}

QVector<double> sampleCurve(int interpolation, int steps)
{
    steps = qMax(1, steps);
    QVector<double> values;
    values.reserve(steps + 1);
    const mlt_keyframe_type type = isValidType(interpolation) ? mlt_keyframe_type(interpolation)
                                                              : mlt_keyframe_linear;
    Mlt::Properties props;
    props.anim_set("v", 0.0, 0, steps + 1, type);
    props.anim_set("v", 1.0, steps, steps + 1, mlt_keyframe_linear);
    for (int i = 0; i <= steps; ++i)
        values.append(props.anim_get_double("v", i, steps + 1));
    return values;
}

int animateOutStartFrame(int duration, int animateOut)
{
    if (animateOut <= 0)
        return -1;
    return (duration >= 2) ? (duration - qMax(animateOut, 2)) : (duration - animateOut);
}

bool isAnimateInStart(int position, int animateIn)
{
    return animateIn > 0 && position == 0;
}

bool isAnimateOutStart(int position, int duration, int animateOut)
{
    if (animateOut <= 0)
        return false;
    const int outStart = animateOutStartFrame(duration, animateOut);
    return position == outStart && (duration < 2 || position < duration - 1);
}

mlt_keyframe_type resolveForPosition(
    int position, int duration, int animateIn, int animateOut, int animateInType, int animateOutType)
{
    if (isAnimateInStart(position, animateIn))
        return isValidType(animateInType) ? mlt_keyframe_type(animateInType) : mlt_keyframe_linear;
    if (isAnimateOutStart(position, duration, animateOut))
        return isValidType(animateOutType) ? mlt_keyframe_type(animateOutType)
                                           : mlt_keyframe_linear;
    return mlt_keyframe_linear;
}

int keyframeIndexAt(Mlt::Animation &animation, int position)
{
    if (!animation.is_valid())
        return -1;
    for (int i = 0; i < animation.key_count(); ++i) {
        const int frame = animation.key_get_frame(i);
        if (frame == position)
            return i;
        if (frame > position)
            break;
    }
    return -1;
}

int targetKeyframeIndex(Mlt::Animation &animation, bool isOut, int duration, int animateOut)
{
    if (!animation.is_valid() || animation.key_count() < 2)
        return -1;
    if (!isOut)
        return keyframeIndexAt(animation, 0);
    const int outStart = animateOutStartFrame(duration, animateOut);
    if (outStart < 0)
        return -1;
    const int idx = keyframeIndexAt(animation, outStart);
    return (idx >= 0 && idx < animation.key_count() - 1) ? idx : -1;
}

mlt_keyframe_type readType(Mlt::Properties &properties,
                           const QStringList &propertyNames,
                           bool isOut,
                           int duration,
                           int animateIn,
                           int animateOut)
{
    const char *propName = isOut ? kShotcutAnimOutTypeProperty : kShotcutAnimInTypeProperty;
    if (properties.property_exists(propName)) {
        const int stored = properties.get_int(propName);
        return isValidType(stored) ? mlt_keyframe_type(stored) : mlt_keyframe_linear;
    }
    if ((isOut && animateOut > 0) || (!isOut && animateIn > 0)) {
        for (const QString &name : propertyNames) {
            MltPropertiesLocker locker(properties);
            Mlt::Animation anim = ensureAnimation(properties, name, duration);
            int idx = targetKeyframeIndex(anim, isOut, duration, animateOut);
            if (idx < 0 && isOut && anim.is_valid() && anim.key_count() >= 2) {
                const int penultimate = anim.key_count() - 2;
                if (penultimate > 0 || animateIn <= 0)
                    idx = penultimate;
            }
            if (idx >= 0)
                return anim.key_get_type(idx);
        }
    }
    return mlt_keyframe_linear;
}

QStringList applyType(Mlt::Properties &properties,
                      const QStringList &propertyNames,
                      bool isOut,
                      int duration,
                      int animateOut,
                      mlt_keyframe_type type)
{
    QStringList changed;
    for (const QString &name : propertyNames) {
        MltPropertiesLocker locker(properties);
        Mlt::Animation anim = ensureAnimation(properties, name, duration);
        const int idx = targetKeyframeIndex(anim, isOut, duration, animateOut);
        if (idx >= 0 && anim.key_get_type(idx) != type) {
            anim.key_set_type(idx, type);
            // Force MLT to re-serialize the updated animation string.
            properties.get(qUtf8Printable(name));
            changed.append(name);
        }
    }
    return changed;
}

mlt_keyframe_type fadeKeyframeType(Mlt::Properties &properties,
                                   const char *key,
                                   bool isOut,
                                   int duration,
                                   mlt_keyframe_type defaultType)
{
    const char *propName = isOut ? kShotcutAnimOutTypeProperty : kShotcutAnimInTypeProperty;
    if (properties.property_exists(propName)) {
        const int stored = properties.get_int(propName);
        if (isValidType(stored))
            return mlt_keyframe_type(stored);
    }
    if (key) {
        MltPropertiesLocker locker(properties);
        Mlt::Animation anim = ensureAnimation(properties, QString::fromUtf8(key), duration);
        if (anim.is_valid() && anim.key_count() >= 2)
            return anim.key_get_type(0);
    }
    return defaultType;
}

} // namespace SimpleKeyframeEasing
