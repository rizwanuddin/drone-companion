#pragma once
// DroneState = the co-pilot's memory.
// It remembers what the drone is doing, and prints an [EVENT] line
// only when something CHANGES (mode changed, armed, took off, landed...).
//
// Python version of the idea:
//     class DroneState:
//         def __init__(self): self.armed = False ...
//         def on_heartbeat(self, armed, mode):
//             if armed and not self.armed: print("ARMED")
//             self.armed = armed

#include <cmath>
#include <iostream>
#include <iomanip>
#include <string>

// Turn ArduCopter's mode number into a name.
// Like a Python dict: {0: "Stabilize", 3: "Auto", ...}
std::string modeName(int mode) {
    if (mode == 0) return "Stabilize";
    if (mode == 2) return "AltHold";
    if (mode == 3) return "Auto";
    if (mode == 4) return "Guided";
    if (mode == 5) return "Loiter";
    if (mode == 6) return "RTL";
    if (mode == 9) return "Land";
    return "Mode " + std::to_string(mode);
}

// Distance in meters between two GPS points.
// Good enough for short distances (a few km): treat the ground as flat.
double distanceMeters(double lat1, double lon1, double lat2, double lon2) {
    double metersPerDegree = 111320.0;
    double north = (lat2 - lat1) * metersPerDegree;
    double east  = (lon2 - lon1) * metersPerDegree * std::cos(lat1 * M_PI / 180.0);
    return std::sqrt(north * north + east * east);   // Pythagoras
}

class DroneState {
public:
    // ----- what we know about the drone right now -----
    bool armed = false;
    bool flying = false;
    int mode = -1;           // -1 means "haven't seen a mode yet"
    double lat = 0;
    double lon = 0;
    double height = 0;       // meters above home
    double homeLat = 0;
    double homeLon = 0;
    int satellites = 0;
    double voltage = 0;
    bool warnedLowBattery = false;   // so we only warn once

    // ----- called every time a HEARTBEAT arrives (once a second) -----
    void onHeartbeat(bool isArmed, int newMode) {
        // Mode changed?
        if (newMode != mode) {
            if (mode == -1) {
                std::cout << "[EVENT] Connected. Mode is " << modeName(newMode) << std::endl;
            } else {
                std::cout << "[EVENT] MODE " << modeName(mode) << " -> " << modeName(newMode) << std::endl;
            }
            mode = newMode;
        }

        // Just got armed? Remember this spot as home (the FC does the same)
        if (isArmed == true && armed == false) {
            homeLat = lat;
            homeLon = lon;
            std::cout << "[EVENT] ARMED (home set here)" << std::endl;
        }

        // Just got disarmed?
        if (isArmed == false && armed == true) {
            std::cout << "[EVENT] DISARMED" << std::endl;
            flying = false;
        }

        armed = isArmed;   // remember for next time
    }

    // ----- called every time a position arrives -----
    void onPosition(double newLat, double newLon, double newHeight) {
        lat = newLat;
        lon = newLon;
        height = newHeight;
    }

    // ----- called when the FC tells us if it's on the ground or in the air -----
    // landedState: 1 = on ground, 2 = in air, 3 = taking off, 4 = landing
    // Why not just use height? Because height is "above HOME". On Nov 27 the drone
    // landed on ground 8 m lower than home, so height said -8 m while it was still flying.
    // The FC's own land detector doesn't get fooled by that.
    void onLandedState(int landedState) {
        bool inAir = (landedState == 2 || landedState == 3 || landedState == 4);

        if (inAir == true && flying == false) {
            flying = true;
            std::cout << "[EVENT] TOOK OFF" << std::endl;
        }
        if (landedState == 1 && flying == true) {
            flying = false;
            std::cout << std::fixed << std::setprecision(1)
                      << "[EVENT] LANDED " << distanceFromHome() << " m from home" << std::endl;
        }
    }

    // ----- called when GPS info arrives -----
    void onGps(int newSatellites) {
        satellites = newSatellites;
    }

    // ----- called when battery info arrives -----
    void onBattery(double newVoltage) {
        voltage = newVoltage;
        // 10.5 V = 3.5 V per cell on our 3S battery (same as BATT_LOW_VOLT on the FC)
        if (voltage > 1 && voltage < 10.5 && warnedLowBattery == false) {
            std::cout << "[EVENT] WARNING low battery " << voltage << " V" << std::endl;
            warnedLowBattery = true;
        }
    }

    double distanceFromHome() {
        if (homeLat == 0 && homeLon == 0) return 0;   // no home yet (not armed yet)
        return distanceMeters(homeLat, homeLon, lat, lon);
    }

    // ----- one summary line, printed every 2 seconds -----
    void printStatus() {
        std::cout << std::fixed << std::setprecision(1)
                  << "[STATUS] "
                  << (armed ? "ARMED" : "disarmed") << " | "
                  << (flying ? "flying" : "on ground") << " | "
                  << modeName(mode) << " | "
                  << "height " << height << " m | "
                  << "from home " << distanceFromHome() << " m | "
                  << satellites << " sats | "
                  << voltage << " V" << std::endl;
    }
};
