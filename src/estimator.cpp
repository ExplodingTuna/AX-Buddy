#include "estimator.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace ax {
namespace {
constexpr double pi = 3.14159265358979323846;
constexpr double earthKm = 6371.0088;
constexpr double eps = 1e-8;
constexpr double infinity = std::numeric_limits<double>::infinity();
double rad(double x) { return x*pi/180.; }
double deg(double x) { return x*180./pi; }
bool valid(Point p) {
    return std::isfinite(p.lat) && std::isfinite(p.lon) &&
        std::abs(p.lat) <= 90 && std::abs(p.lon) <= 180;
}
double coord(Point p, Axis axis) { return axis == Axis::Latitude ? p.lat : p.lon; }
double movement(Point a, Point b, Basis basis) {
    if (basis == Basis::Distance) return distanceKm(a,b);
    return 60*std::abs(basis == Basis::Latitude ? b.lat-a.lat : wrapLongitude(b.lon-a.lon));
}
int boundarySign(const Plan& p, int index) {
    return p.segments[index].boundaryAxis == Axis::Longitude
        ? p.forwardDirection : p.segments[index].latitudeCrossing;
}
int segmentAt(const Plan& plan, Point point, int direction) {
    const int n = int(plan.segments.size());
    // Boundaries define contiguous route sections. For reverse transit examine
    // boundaries in reverse order, using the same physical boundaries.
    if (direction == plan.forwardDirection) {
        for (int i = 0; i < n-1; ++i) {
            const auto& s = plan.segments[i];
            int sign = boundarySign(plan,i);
            double delta = coord(point,s.boundaryAxis)-s.boundary;
            if (sign*delta < -eps) return i;
        }
        return n-1;
    }
    for (int i = n-2; i >= 0; --i) {
        const auto& s = plan.segments[i];
        int sign = boundarySign(plan,i);
        double delta = coord(point,s.boundaryAxis)-s.boundary;
        if (sign*delta > eps) return i+1;
    }
    return 0;
}
}

double wrapLongitude(double degrees) {
    return std::remainder(degrees,360.);
}
double distanceKm(Point a, Point b) {
    const double dlat=rad(b.lat-a.lat), dlon=rad(wrapLongitude(b.lon-a.lon));
    const double h=std::pow(std::sin(dlat/2),2)+std::cos(rad(a.lat))*std::cos(rad(b.lat))*std::pow(std::sin(dlon/2),2);
    return 2*earthKm*std::asin(std::sqrt(std::clamp(h,0.,1.)));
}
bool validatePlan(const Plan& plan, std::string& error) {
    if (plan.segments.empty()) { error="Configure the drop plan in Settings."; return false; }
    if (std::abs(plan.forwardDirection)!=1) { error="Invalid stored plan direction."; return false; }
    for (size_t i=0;i<plan.segments.size();++i) {
        const auto&s=plan.segments[i];
        if (int(s.basis)<0 || int(s.basis)>2 || !std::isfinite(s.spacing) || s.spacing<=0) { error="Every segment needs positive spacing."; return false; }
        if (i+1==plan.segments.size()) continue;
        if (std::abs(s.latitudeCrossing)!=1 || !std::isfinite(s.boundary) || std::abs(s.boundary)>(s.boundaryAxis==Axis::Latitude?90:180)) {
            error="Invalid geographic boundary."; return false;
        }
        if (i>0&&s.boundaryAxis==Axis::Longitude&&plan.segments[i-1].boundaryAxis==Axis::Longitude &&
            plan.forwardDirection*(s.boundary-plan.segments[i-1].boundary)<=0) {
            error="Longitude boundaries are out of order for the stored direction."; return false;
        }
    }
    return true;
}
Estimate estimate(const std::vector<Drop>& d,const Plan&p,std::int64_t now,int count,
                  double next,int target,double threshold,int overrideDirection) {
    Estimate result;
    result.used.resize(d.size(),false);
    if (!validatePlan(p,result.error)) return result;
    if(d.size()<2) { result.error="Enter at least two deployments."; return result; }
    if((overrideDirection!=0&&std::abs(overrideDirection)!=1)||count<0||count>1000||target<2||target>100||!std::isfinite(next)||
        next<0||next>10080||!std::isfinite(threshold)||threshold<0||threshold>100) {
        result.error="Check probe count, countdown and estimator settings.";return result;
    }
    for(size_t i=0;i<d.size();++i) {
        if (!valid(d[i].position)||d[i].utc>now ||
            (i && d[i].utc>=d[i-1].utc)) {
            result.error="Check positions and UTC order (newest first, unique timestamps)."; return result;
        }
    }
    double directionDelta=wrapLongitude(d.front().position.lon-d[std::min(d.size()-1,size_t(target-1))].position.lon);
    if (std::abs(directionDelta)<.0001 && !overrideDirection) {
        result.error="Travel direction is undetermined. Choose eastbound or westbound.";return result;
    }
    result.direction=overrideDirection ? overrideDirection : (directionDelta>0?1:-1);
    std::vector<int> accepted;
    for(size_t i=0;i<d.size()&&int(accepted.size())<target;++i) {
        ++result.considered;
        if(d[i].excluded) continue;
        if(!accepted.empty()) {
            const Drop& newer=d[accepted.back()];
            int newerSegment=segmentAt(p,newer.position,result.direction);
            const auto&s=p.segments[newerSegment];
            if(movement(d[i].position,newer.position,s.basis)+eps < s.spacing*threshold/100.) continue;
        }
        accepted.push_back(int(i));result.used[i]=true;
    }
    result.samples=int(accepted.size());
    if(result.samples<2) {result.error="Fewer than two usable movement samples.";return result;}
    if(result.samples<target) result.warning="Fewer than the requested movement samples. Estimate may vary.";
    double total=0, hours=0, latDelta=0, lonDelta=0;
    result.minSpeed=infinity;
    bool reversal=false;
    for(size_t i=1;i<accepted.size();++i) {
        const auto& a=d[accepted[i]];
        const auto& b=d[accepted[i-1]];
        double dt=(b.utc-a.utc)/3600.;
        double km=distanceKm(a.position,b.position);
        double speed=km/dt/1.852;
        double dl=wrapLongitude(b.position.lon-a.position.lon);
        if(dl*result.direction<-.001) reversal=true;
        total+=km;hours+=dt;
        latDelta+=b.position.lat-a.position.lat;lonDelta+=dl;
        result.minSpeed=std::min(result.minSpeed,speed);
        result.maxSpeed=std::max(result.maxSpeed,speed);
    }
    result.speedKnots=total/hours/1.852;
    result.latitudeRate=latDelta/hours;result.longitudeRate=lonDelta/hours;
    double north=rad(result.latitudeRate)*earthKm;
    double east=rad(result.longitudeRate)*earthKm*std::cos(rad(d.front().position.lat));
    result.course=std::fmod(deg(std::atan2(east,north))+360.,360.);
    if(reversal) {
        if(!overrideDirection) {result.error="Recent deployments show a direction reversal; check order or choose a direction.";return result;}
        result.warning="Movement has varied; review the manually selected direction.";
    }
    if(result.longitudeRate*result.direction<-.001 || result.speedKnots<.01 ||
       result.maxSpeed>70) {result.error="Inconsistent or implausible ship movement; check deployments.";return result;}
    if(result.maxSpeed>result.minSpeed*1.5)
        result.warning+=" Ship speed varies across accepted intervals.";
    // Constant geographic velocity, suitable for short projections. Distance
    // spacing uses time-weighted distance speed, coordinate spacing uses rates.
    auto advance=[&](Point a,double h) {
        a.lat+=result.latitudeRate*h;
        a.lon+=result.longitudeRate*h;
        return a;
    };
    const auto last=d.front();
    const double elapsed=(now-last.utc)/3600.;
    result.current=advance(last.position,elapsed);
    if(!valid(result.current)){result.error="Estimated position outside supported route.";return result;}
    Point position=result.current;
    Point lastPosition=last.position;
    double sinceLast=elapsed;
    double time=0;
    int seg=segmentAt(p,position,result.direction);
    const int step=result.direction==p.forwardDirection?1:-1;
    double due=next/60.;
    int guards=0;
    while(int(result.drops.size())<count && time<=168 && ++guards<count+int(p.segments.size())+10) {
        int nextSeg=seg+step;
        double cross=infinity;
        if(nextSeg>=0&&nextSeg<int(p.segments.size())) {
            const auto& boundary=p.segments[std::min(seg,nextSeg)];
            double rate=boundary.boundaryAxis==Axis::Latitude?result.latitudeRate:result.longitudeRate;
            if(rate*boundarySign(p,std::min(seg,nextSeg))*step>eps) {
                cross=(boundary.boundary-coord(position,boundary.boundaryAxis))/rate;
                if(cross<-eps) cross=infinity;
                else cross=std::max(0.,cross);
            }
        }
        if(cross<=due+eps) {
            time+=cross;sinceLast+=cross;position=advance(position,cross);
            result.transitions.push_back({now+std::llround(time*3600),seg,nextSeg});
            seg=nextSeg;
            // Re-evaluate from the last actual/projected launch, preserving accumulated spacing.
            const auto&s=p.segments[seg];
            double rate=s.basis==Basis::Distance?result.speedKnots*1.852:
                60*std::abs(s.basis==Basis::Latitude?result.latitudeRate:result.longitudeRate);
            double progress=s.basis==Basis::Distance?rate*sinceLast:movement(lastPosition,position,s.basis);
            due=rate>eps?std::max(0.,(s.spacing-progress)/rate):infinity;
        } else {
            if(!std::isfinite(due) || time+due>168) break;
            time+=due;position=advance(position,due);
            if(!valid(position)) break;
            result.drops.push_back({now+std::llround(time*3600),position,seg});
            lastPosition=position;sinceLast=0;
            const auto&s=p.segments[seg];
            double rate=s.basis==Basis::Distance?result.speedKnots*1.852:
                60*std::abs(s.basis==Basis::Latitude?result.latitudeRate:result.longitudeRate);
            due=rate>eps?s.spacing/rate:infinity;
        }
    }
    if(int(result.drops.size())<count) result.warning+=" Cannot project every remaining probe within seven days.";
    // Also forecast the next plan boundary after the last loaded probe, if it
    // can be reached. The warning lead time is independent of probe count.
    if(int(result.drops.size())==count) {
        int nextSeg=seg+step;
        if(nextSeg>=0&&nextSeg<int(p.segments.size())) {
            int index=std::min(seg,nextSeg);
            const auto& boundary=p.segments[index];
            double rate=boundary.boundaryAxis==Axis::Latitude?result.latitudeRate:result.longitudeRate;
            if(rate*boundarySign(p,index)*step>eps) {
                double cross=(boundary.boundary-coord(position,boundary.boundaryAxis))/rate;
                if(cross>=-eps && time+cross<=168)
                    result.transitions.push_back({now+std::llround((time+std::max(0.,cross))*3600),seg,nextSeg});
            }
        }
    }
    return result;
}
}
