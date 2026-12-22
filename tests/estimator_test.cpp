#include "estimator.h"
#include <cassert>
#include <cmath>
#include <iostream>
using namespace ax;
int main() {
    assert(std::abs(distanceKm({0,0},{0,1})-111.195)<.01);
    Plan p{1,{{Axis::Longitude,-79,Basis::Distance,25},{Axis::Longitude,0,Basis::Distance,15}}};
    const long now=1700000000;
    std::vector<Drop> drops;
    for(int i=0;i<8;++i) drops.push_back({{25,-79.1-i*.2},now-i*3600,false});
    auto e=estimate(drops,p,now,5,60,8,20);
    assert(e.error.empty()&&e.samples==8&&e.direction==1);
    assert(e.transitions.size()==1&&e.transitions[0].from==0&&e.transitions[0].to==1);
    assert(e.drops.size()==5);
    // At 0.5 h the boundary is reached. New spacing preserves distance already traveled.
    assert(std::abs(e.transitions[0].utc-now-1800)<=1);
    assert(e.drops[0].utc>e.transitions[0].utc && e.drops[0].utc<now+3600);
    for(size_t i=1;i<e.drops.size();++i) assert(e.drops[i].utc>e.drops[i-1].utc);
    drops.clear();
    for(int i=0;i<8;++i) drops.push_back({{25,-78.9+i*.2},now-i*3600,false});
    e=estimate(drops,p,now,5,60,8,20);
    assert(e.error.empty()&&e.direction==-1&&e.transitions.size()==1);
    assert(e.transitions[0].from==1&&e.transitions[0].to==0);
    drops.insert(drops.begin()+1,{{25,-78.895},now-60,false});
    e=estimate(drops,p,now,5,60,8,20);
    assert(e.error.empty()&&e.samples==8&&e.considered==9&&!e.used[1]);
    std::swap(drops[0],drops[1]);
    assert(!estimate(drops,p,now,5,60,8,20).error.empty());
    // An increasing threshold at the reverse transition preserves prior distance.
    drops.clear();
    for(int i=0;i<8;++i) drops.push_back({{25,-78.9+i*.2},now-i*3600,false});
    e=estimate(drops,p,now,2,60,8,20);
    assert(e.error.empty()&&e.transitions.size()==1);
    assert(e.drops.front().utc>now+3600);
    // Switching from distance to latitude spacing uses the latitude movement rate.
    Plan mixed{1,{{Axis::Longitude,-79,Basis::Distance,25},{Axis::Longitude,0,Basis::Latitude,6}}};
    drops.clear();
    for(int i=0;i<8;++i)drops.push_back({{25-i*.1,-79.1-i*.2},now-i*3600,false});
    e=estimate(drops,mixed,now,4,60,8,20);
    assert(e.error.empty()&&e.drops.size()==4&&e.drops.front().segment==1);
    assert(std::abs(e.drops[1].utc-e.drops[0].utc-3600)<=1);
    // A nearly northbound latitude segment needs manual direction but remains calculable.
    Plan latitude{1,{{Axis::Longitude,0,Basis::Latitude,6}}};
    drops.clear();
    for(int i=0;i<8;++i)drops.push_back({{25-i*.1,-79.1},now-i*3600,false});
    assert(!estimate(drops,latitude,now,4,60,8,20).error.empty());
    e=estimate(drops,latitude,now,4,60,8,20,1);
    assert(e.error.empty()&&e.drops.size()==4);
    p.segments.clear();
    assert(!estimate(drops,p,now,5,60,8,20).error.empty());
    std::cout<<"Estimator tests passed\n";
}
