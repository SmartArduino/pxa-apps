#pragma once
#include "physics.hpp"

namespace harbour3d {
// Closest point between two finite centre lines. Body extents are measured
// from each model's origin (many vans have an asymmetric overhang).
struct VehicleHull {
    Vec pos;
    float yaw, front, rear, radius;
    struct Hit { Vec point{}, normal{}; };
    bool contact(const VehicleHull &b, Hit &hit, float margin=0) const {
        float reach=std::max(front,rear)+std::max(b.front,b.rear)+margin;
        if (distanceSq(pos,b.pos)>=reach*reach) return false;
        Vec u=offset({},yaw,1), v=offset({},b.yaw,1);
        Vec d{b.pos.x-pos.x,b.pos.z-pos.z};
        auto dot=[](Vec a, Vec b) { return a.x*b.x+a.z*b.z; };
        float c=dot(u,v), du=dot(u,d), dv=dot(v,d), det=1-c*c;
        float lo=radius-rear, hi=front-radius, left=b.radius-b.rear, right=b.front-b.radius;
        float x=det>.00001f ? std::clamp((du-c*dv)/det,lo,hi) : lo;
        float y=std::clamp(x*c-dv,left,right);
        x=std::clamp(du+y*c,lo,hi);
        Vec aPoint=translate(pos,u,x), bPoint=translate(b.pos,v,y);
        float gap=radius+b.radius+margin;
        if (distanceSq(aPoint,bPoint)>=gap*gap) return false;
        hit.normal=unitVector(aPoint,bPoint,unitVector(pos,b.pos,u));
        hit.point=translate(aPoint,hit.normal,radius);
        return true;
    }
};

// Velocity in the separating direction cannot cause fresh damage. Allow
// tangential scrapes at much lower energy than a direct collision.
struct CollisionLoad {
    float normal, scrape;
    static CollisionLoad measure(Vec a, Vec b, Vec axis) {
        float x=a.x-b.x, z=a.z-b.z;
        return {std::max(0.f,x*axis.x+z*axis.z),std::abs(z*axis.x-x*axis.z)};
    }
    float severity() const {
        float v=std::max(0.f,normal-1.4f);
        return std::min(1.f,v*(.023f+.0057f*v)+std::clamp((scrape-2.f)*.009f,0.f,.1f));
    }
    float impulse() const { return std::max(normal,.23f*scrape); }
};

struct Vitality {
    int health=100, armor=0;
    float grace=0;
    // Damage feedback is transient. Respawn protection and a blocked hit
    // must never generate a wound. Keep the two trails independent.
    float feedback=0;
    int previousHealth=0, previousArmor=0;
    void step(float dt) {
        grace=std::max(0.f,grace-dt);
        feedback=std::max(0.f,feedback-dt);
    }
    bool wounded() const { return feedback>0 && previousHealth>health; }
    bool absorbed() const { return feedback>0 && previousArmor>armor; }
    int trail(int before, int current) const {
        float t=std::min(1.f, feedback*2.5f);
        return current+int(std::max(0,before-current)*t*t+.5f);
    }
    bool hit(int amount, bool blast=false) {
        if (amount<=0 || health<=0 || (grace>0 && !blast)) return false;
        previousHealth=health;
        previousArmor=armor;
        feedback=.68f;
        int absorbed=std::min(armor,amount);
        armor-=absorbed;
        health=std::max(0,health-(amount-absorbed));
        grace=.45f;
        return true;
    }
    void heal(int amount) {
        if (amount<=0) return;
        health=std::min(100,health+amount);
        previousHealth=0;
    }
};
} // namespace harbour3d
