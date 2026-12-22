#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace ax {
enum class Axis { Longitude, Latitude };
enum class Basis { Distance, Longitude, Latitude };
struct Point { double lat = 0, lon = 0; };
struct Drop {
    Point position;
    std::int64_t utc = 0;
    bool excluded = false;
};
struct Segment {
    // The exit boundary when moving forward through the stored plan.
    // The first/last segment extends to the end of the route.
    Axis boundaryAxis = Axis::Longitude;
    double boundary = 0;
    Basis basis = Basis::Distance;
    double spacing = 0; // km for distance; arcminutes for coordinate spacing
    int latitudeCrossing = 1; // + north, - south in the stored forward direction
};
struct Plan {
    // Forward direction of longitude progression (+ east, - west).
    int forwardDirection = 1;
    std::vector<Segment> segments;
};
struct Transition {
    std::int64_t utc = 0;
    int from = 0, to = 0;
};
struct Projection {
    std::int64_t utc = 0;
    Point position;
    int segment = 0;
};
struct Estimate {
    std::string error;
    std::string warning;
    std::vector<bool> used;
    int considered = 0, samples = 0, direction = 0;
    double speedKnots = 0, course = 0, minSpeed = 0, maxSpeed = 0;
    double latitudeRate = 0, longitudeRate = 0;
    Point current;
    std::vector<Projection> drops;
    std::vector<Transition> transitions;
};
double distanceKm(Point a, Point b);
double wrapLongitude(double degrees);
bool validatePlan(const Plan& plan, std::string& error);
Estimate estimate(const std::vector<Drop>& newestFirst, const Plan& plan,
                  std::int64_t now, int count, double nextMinutes,
                  int targetSamples, double thresholdPercent, int directionOverride = 0);
}
