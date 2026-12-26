#pragma once

namespace rover {

// Speed of each side of the rover, from -1 (full reverse) to 1 (full forward).
struct WheelSpeeds {
    double left = 0;
    double right = 0;

    bool operator==(const WheelSpeeds&) const = default;
};

inline constexpr WheelSpeeds kStopped{};

class Motors {
public:
    virtual ~Motors() = default;
    virtual void set(WheelSpeeds speeds) = 0;
};

}  // namespace rover
