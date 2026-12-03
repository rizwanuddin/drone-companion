#pragma once
// DroneState = the co-pilot's memory.
// It remembers what the drone is doing, and prints an EVENT line
// only when something CHANGES (mode changed, armed, took off, landed...).
//
// Python version of the idea:
//     class DroneState:
//         def __init__(self): self.armed = False ...
//         def on_heartbeat(self, armed, mode):
//             if armed and not self.armed: print("ARMED")
//             self.armed = armed

#include <chrono>
#include <cmath>
#include <iostream>
#include <iomanip>
#include <string>

// ---------- Terminal colors ----------
// These weird strings are "ANSI escape codes". The terminal doesn't print them,
// it uses them to change style. Like HTML <b> tags, but for Terminal.
// Always end with RESET or everything after stays colored.
const std::string RESET  = "\033[0m";
const std::string BOLD   = "\033[1m";
const std::string GREY   = "\033[90m";
const std::string RED    = "\033[31m";
const std::string GREEN  = "\033[32m";
const std::string YELLOW = "\033[33m";
const std::string BLUE   = "\033[34m";
const std::string CYAN   = "\033[36m";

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

// Print one event line, e.g.  "🛫 TOOK OFF"  in bold
void printEvent(std::string emoji, std::string color, std::string text) {
    std::cout << emoji << " " << BOLD << color << text << RESET << std::endl;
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

    // Motor power in percent (0-100). Our wiring (see SERVOx_FUNCTION):
    // output 1 = front-left, 2 = front-right, 3 = rear-left, 4 = rear-right
    int motorFL = 0, motorFR = 0, motorRL = 0, motorRR = 0;

    // Link-lost detection: when did the last heartbeat arrive?
    std::chrono::steady_clock::time_point lastHeartbeat;
    bool linkLost = false;

    // ----- called every time a HEARTBEAT arrives (once a second) -----
    void onHeartbeat(bool isArmed, int newMode) {
        lastHeartbeat = std::chrono::steady_clock::now();
        if (linkLost == true) {
            printEvent("📡", GREEN, "LINK BACK");
            linkLost = false;
        }

        // Mode changed?
        if (newMode != mode) {
            if (mode == -1) {
                printEvent("🔌", CYAN, "CONNECTED  mode is " + modeName(newMode));
            } else {
                printEvent("🧭", CYAN, "MODE  " + modeName(mode) + " → " + modeName(newMode));
            }
            mode = newMode;
        }

        // Just got armed? Remember this spot as home (the FC does the same)
        if (isArmed == true && armed == false) {
            homeLat = lat;
            homeLon = lon;
            printEvent("🔓", YELLOW, "ARMED  (motors live, home set here)");
        }

        // Just got disarmed?
        if (isArmed == false && armed == true) {
            // If it disarmed before the FC said "on ground", it has landed anyway
            if (flying == true) {
                printEvent("🛬", BLUE, "LANDED  " + oneDecimal(distanceFromHome()) + " m from home");
            }
            printEvent("🔒", GREEN, "DISARMED  (motors off)");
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
    // landed in a salt basin 8 m lower than home, so height said -8 m while it was
    // still flying. The FC's own land detector doesn't get fooled by that.
    void onLandedState(int landedState) {
        bool inAir = (landedState == 2 || landedState == 3 || landedState == 4);

        if (inAir == true && flying == false) {
            flying = true;
            printEvent("🛫", BLUE, "TOOK OFF");
        }
        if (landedState == 1 && flying == true) {
            flying = false;
            printEvent("🛬", BLUE, "LANDED  " + oneDecimal(distanceFromHome()) + " m from home");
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
            printEvent("⚠️ ", RED, "LOW BATTERY  " + oneDecimal(voltage) + " V");
            warnedLowBattery = true;
        }
    }

    // ----- called when motor outputs arrive (SERVO_OUTPUT_RAW) -----
    // The FC reports each motor as a number from 1000 (off) to 2000 (full power).
    // Turn that into 0-100 %:  (value - 1000) / 10
    void onMotors(int out1, int out2, int out3, int out4) {
        motorFL = toPercent(out1);
        motorFR = toPercent(out2);
        motorRL = toPercent(out3);
        motorRR = toPercent(out4);
    }

    // ----- called every loop: notice if the drone stopped talking -----
    void checkLink() {
        if (mode == -1) return;   // never connected yet
        double quietSeconds = std::chrono::duration<double>(
            std::chrono::steady_clock::now() - lastHeartbeat).count();
        if (quietSeconds > 3.0 && linkLost == false) {
            printEvent("📡", RED, "LINK LOST  no heartbeat for 3 s (status paused until it's back)");
            linkLost = true;
        }
    }

    double distanceFromHome() {
        if (homeLat == 0 && homeLon == 0) return 0;   // no home yet (not armed yet)
        return distanceMeters(homeLat, homeLon, lat, lon);
    }

    // ----- the status line, printed every 2 seconds -----
    // Example:
    // 🔓 ARMED │ 🛫 FLYING │ 🧭 Guided │ 📏 10.0 m │ 🏠 0.3 m │ 🛰️  15 │ 🔋 11.9 V │ ⚙️  FL 22% FR 23% RL 22% RR 21%
    void printStatus() {
        if (linkLost == true) return;   // don't show old data as if it's live
        std::string bar = GREY + " │ " + RESET;

        // Armed / disarmed
        if (armed) std::cout << "🔓 " << BOLD << YELLOW << "ARMED" << RESET;
        else       std::cout << "🔒 " << GREEN << "disarmed" << RESET;
        std::cout << bar;

        // Flying / on ground
        if (flying) std::cout << "🛫 " << BOLD << BLUE << "FLYING" << RESET;
        else        std::cout << "🛬 on ground";
        std::cout << bar;

        // Mode, height, distance from home
        std::cout << "🧭 " << BOLD << modeName(mode) << RESET << bar;
        std::cout << "📏 " << oneDecimal(height) << " m" << bar;
        std::cout << "🏠 " << oneDecimal(distanceFromHome()) << " m" << bar;

        // Satellites: green if 10+, yellow if 6-9, red if fewer
        std::string satColor = GREEN;
        if (satellites < 10) satColor = YELLOW;
        if (satellites < 6)  satColor = RED;
        std::cout << "🛰️  " << satColor << satellites << RESET << bar;

        // Battery: green if fine, yellow under 11.1 V (3.7 V/cell), red under 10.5 V
        std::string battColor = GREEN;
        if (voltage < 11.1) battColor = YELLOW;
        if (voltage < 10.5) battColor = RED;
        std::cout << "🔋 " << battColor << oneDecimal(voltage) << " V" << RESET << bar;

        // Motors
        std::cout << "⚙️  FL " << motorFL << "% FR " << motorFR
                  << "% RL " << motorRL << "% RR " << motorRR << "%";

        std::cout << std::endl;
    }

private:
    int toPercent(int pwm) {
        int percent = (pwm - 1000) / 10;
        if (percent < 0) percent = 0;
        if (percent > 100) percent = 100;
        return percent;
    }

    std::string oneDecimal(double value) {
        // Turn 10.0412 into "10.0" (like Python's f"{value:.1f}")
        char text[32];
        std::snprintf(text, sizeof(text), "%.1f", value);
        return text;
    }
};
