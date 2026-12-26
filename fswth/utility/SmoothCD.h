#pragma once

namespace fswth {

// A critically damped spring: moves value towards target in about smoothTime seconds without overshooting.
template <typename T>
T SmoothCD(const T &from, const T &to, T &vel, float smoothTime, float timeDelta) {
    const float omega = 2.0f / smoothTime;
    const float x = omega * timeDelta;
    const float decay = 1.0f / (((x * 0.235f + 0.48f) * x + 1.0f) * x + 1.0f);
    const T change = from - to;
    const T step = (vel + change * omega) * timeDelta;
    vel = (vel - step * omega) * decay;
    return to + (step + change) * decay;
}

}  // namespace fswth
