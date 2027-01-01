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

#ifndef SIMPLEKEYFRAMEEASING_H
#define SIMPLEKEYFRAMEEASING_H

#include <MltAnimation.h>
#include <MltProperties.h>
#include <QString>
#include <QStringList>
#include <QVector>

namespace SimpleKeyframeEasing {

struct EasingFamily
{
    const char *iconSuffix;
    mlt_keyframe_type inType;
    mlt_keyframe_type outType;
    mlt_keyframe_type inOutType;
    bool overshoots;
};

/// Returns the 10 easing curve families (Sinusoidal through Bounce).
const QVector<EasingFamily> &easingFamilies();

/// Returns true if raw looks like a multi-keyframe MLT animation string (e.g. "0=0; 24=1").
bool looksLikeAnimationString(const char *raw);

/// Promotes an animation string; use MltPropertiesLocker while using the borrowed animation.
Mlt::Animation ensureAnimation(Mlt::Properties &properties, const QString &name, int duration);

bool isValidType(int type);

/// Samples an MLT keyframe easing curve across [0, 1] into steps + 1 normalized values.
QVector<double> sampleCurve(int interpolation, int steps);

/// Returns the start frame of an active Animate Out ramp, or -1 if none.
int animateOutStartFrame(int duration, int animateOut);

/// Returns true if position is the start frame of an active Animate In ramp.
bool isAnimateInStart(int position, int animateIn);

/// Returns true if position is the start frame of an active Animate Out ramp.
bool isAnimateOutStart(int position, int duration, int animateOut);

/// Resolves the mlt_keyframe_type to use when writing a simple keyframe at position.
mlt_keyframe_type resolveForPosition(int position,
                                     int duration,
                                     int animateIn,
                                     int animateOut,
                                     int animateInType,
                                     int animateOutType);

/// Returns the keyframe index at frame position, or -1 if none.
int keyframeIndexAt(Mlt::Animation &animation, int position);

/// Returns the target keyframe index for Animate In (isOut=false) or Animate Out (isOut=true).
int targetKeyframeIndex(Mlt::Animation &animation, bool isOut, int duration, int animateOut);

/// Reads the Animate In or Animate Out easing type from MLT properties (falling back to
/// existing animation keyframes, then mlt_keyframe_linear).
mlt_keyframe_type readType(Mlt::Properties &properties,
                           const QStringList &propertyNames,
                           bool isOut,
                           int duration,
                           int animateIn,
                           int animateOut);

/// Applies type to the Animate In or Animate Out keyframe of all animated properties in propertyNames.
/// Returns the list of properties whose keyframe type changed.
QStringList applyType(Mlt::Properties &properties,
                      const QStringList &propertyNames,
                      bool isOut,
                      int duration,
                      int animateOut,
                      mlt_keyframe_type type);

/// Resolves the keyframe type for fade filters when rebuilding keyframes (e.g. clip trim or
/// timeline fade-handle drag), honoring shotcut:animInType/animOutType or existing animated keys.
mlt_keyframe_type fadeKeyframeType(Mlt::Properties &properties,
                                   const char *key,
                                   bool isOut,
                                   int duration,
                                   mlt_keyframe_type defaultType);

} // namespace SimpleKeyframeEasing

#endif // SIMPLEKEYFRAMEEASING_H
