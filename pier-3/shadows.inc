    // Cached world-space silhouette, mapped back to the receiving surface
    // only after the street has populated depth. No mesh changes or shadow map.
    using Stamp = harbour3d::ShadowStamp;
    struct Caster {
        Stamp stamp;
        Vec anchor{}, ray{};
        float ground = 0;
        uint8_t exposure = 0;
    } walkers[2];
    struct Pedestrian {
        Vec feet[2], root;
    } pedestrians[16];
    int numPeople = 0;
    Vec castRay(Vec p, float base) const {
        const auto lamp = incident(p);
        const bool roof = detail::sheltered(p) || weather::fixedCover(p, base+1.5f);
        const float direct = roof ? 0 : sun*(1.f-.22f*w.story.weather());
        // Match the sun drawn over the harbour. At night keep a short
        // diffuse footprint between lamps, turning away from local lights.
        const float fill = (roof ? .075f : .23f)*(1-direct)*(1-std::min(1.f,lamp.weight));
        const float gain = .32f/std::max(1.f,lamp.weight);
        return {direct*.72f*azimuth + fill - gain*lamp.x,
                -direct*(.19f+.26f*abs(azimuth)) - fill*.51f - gain*lamp.z};
    }
    void openShadow(Caster &c, Vec pos) {
        c.anchor = pos;
        c.ground = w.story.showing ? Stage(w).ground : floorHeight(pos);
        c.ray = castRay(pos,c.ground);
        c.exposure = uint8_t(light(22,13));
    }
    Stamp::Point onGround(const Caster &c, const Model &m, V local) const {
        if (m.slope) local = m.slope->body.rotate(local);
        auto v = m.p(local.x,local.z,local.y);
        float x = v.x-c.anchor.x, z = v.z-c.anchor.z;
        const float grade = m.slope ? terrain(v.x,v.z)-c.ground : 0.f;
        const float h = std::max(0.f,m.base-c.ground+v.y-grade);
        return {x+h*c.ray.x, z+h*c.ray.z};
    }
    void castPerson(const Model &m, const rig::Pose &sk) {
        Caster &c=walkers[0];
        openShadow(c,m.p.p);
        if (w.roofSupport()>=0) {
            c.ground=roofLadders[w.roofSupport()].deckHeight;
            c.ray=castRay(c.anchor,c.ground);
        }
        auto &s=c.stamp;
        auto at=[&](int n,V p) { return onGround(c,m,sk.parts[n].apply(p)); };
        auto waist=at(0,{0,0,.86f}), neck=at(0,{0,0,1.46f});
        s.line(waist,neck,.176f,7);
        s.line(neck,at(9,{0,.018f,1.64f}),.092f,7);
        s.line(at(9,{0,0,1.62f}),at(9,{0,.025f,1.715f}),.126f,7);
        s.line(at(0,{0,-.185f,1.02f}),at(0,{0,-.185f,1.33f}),.152f,7);
        for (int i=0;i<2;++i) {
            const float k=i ? 1.f : -1.f, x=.105f*k;
            auto hip=at(1+i,{x,0,.87f}), knee=at(1+i,{x,.018f,.48f});
            auto ankle=at(5+i,{x,0,.113f});
            auto heel=at(5+i,{x,-.05f,.047f}), toe=at(5+i,{x,.156f,.048f});
            auto shoulder=at(7+i,{k*.235f,0,1.414f}), elbow=at(10+i,{k*.296f,-.03f,1.155f});
            s.line(neck,shoulder,.097f,7);
            s.line(shoulder,elbow,.077f,7);
            s.line(elbow,at(10+i,{k*.299f,.079f,.822f}),.06f,7);
            s.line(waist,hip,.096f,8);
            s.line(hip,knee,.092f,8);
            s.line(knee,ankle,.066f,8);
            s.line(ankle,heel,.06f,8);
            // A shoe only gets contact occlusion when the animated sole
            // reaches the tread. This includes back-pedalling on foot.
            auto sole=sk.parts[5+i].apply({x,.045f,.014f});
            float h=sole.z+m.base-c.ground;
            s.line(heel,toe,.074f,h<.08f ? 10 : h<.18f ? 8 : 6);
        }
    }
    void castBicycle(const Model &m,const rig::Pose &sk) {
        Caster &c=walkers[w.bike.riding && walkers[0].stamp.count ? 0 : 1];
        if (!c.stamp.count) openShadow(c,m.p.p);
        auto &s=c.stamp;
        auto at=[&](V p) { return onGround(c,m,p); };
        // Tyre circles use steering and bank, never wheel spin. Rotating
        // the proxy with the rim produces crawling flats on stationary roads.
        static constexpr float quarter[]={0,.38268343f,.70710678f,.92387953f,1};
        for (int wheel=0;wheel<2;++wheel) {
            const float y=wheel ? .54f : -.51f;
            auto wheelPoint = [&](float along,float up) {
                V p{0,y+.336f*along,.336f+.336f*up};
                return at(wheel ? sk.parts[3].apply(p) : p);
            };
            auto prev=wheelPoint(0,-1);
            for (int j=1;j<=16;++j) {
                int k=j%8;
                const float a=quarter[k<=4 ? k : 8-k]*(j>8 ? -1 : 1);
                const float b=quarter[abs(4-k)]*(j>4 && j<12 ? 1 : -1);
                auto q=wheelPoint(a,b);
                s.line(prev,q,.032f,8);
                prev=q;
            }
            s.line(wheelPoint(-.23f,-.97f),wheelPoint(.23f,-.97f),.046f,10);
            s.line(wheelPoint(0,-1),wheelPoint(0,1),.016f,5);
            s.line(wheelPoint(-1,0),wheelPoint(1,0),.016f,5);
        }
        auto rear=at({0,-.51f,.336f}), front=at({0,.54f,.336f});
        auto crank=at({0,.025f,.33f}), post=at({0,-.12f,.82f}), fork=at({0,.418f,.81f});
        s.line(rear,crank,.036f,8);
        s.line(rear,post,.029f,7);
        s.line(crank,post,.034f,8);
        s.line(crank,fork,.034f,8);
        s.line(post,fork,.03f,7);
        s.line(front,fork,.036f,8);
        s.line(post,at({0,-.134f,.925f}),.04f,7);
        s.line(at({0,-.22f,.92f}),at({0,-.036f,.92f}),.083f,7);
        auto handle=[&](float x){return at(sk.parts[3].apply({x,.52f,1.045f}));};
        s.line(fork,handle(0),.03f,7);
        s.line(handle(-.29f),handle(.29f),.034f,8);
        if (!w.bike.riding)
            s.line(at({-.055f,-.27f,.33f}),at(sk.parts[6].apply({-.19f,-.36f,.016f})),.02f,7);
    }
    bool drawStamp(int index) {
        auto &c=walkers[index];
        if (!c.stamp.count) return false;
        auto &tile=groundTiles[index];
        const int u=index*Stamp::width;
        if (!tile.sync(renderer,u,c.stamp)) return false;
        const auto b=tile.bounds;
        auto corner=[&](float i,float j) {
            const float x=c.anchor.x+b.x+b.dx*(i/Stamp::width);
            const float z=c.anchor.z+b.z+b.dz*(j/Stamp::height);
            float y=c.ground;
            if (!w.story.showing && (index!=0 || w.roofSupport()<0))
                y+=clamp(floorHeight({x,z})-y,-.34f,.34f);
            return MeshVertex{cam.transform({x,y+.016f,z}),u+i,j,float(c.exposure)};
        };
        const auto r=tile.rect;
        MeshVertex m[]={corner(r.x0,r.y1),corner(r.x1,r.y1),corner(r.x1,r.y0),corner(r.x0,r.y0)};
        Wire out[10];
        auto n=project.project_polygon(m,out).value_or(0);
        if (n>=3) {
            for (unsigned i=0;i<n;++i) {
                int z=out[i].depth_q8;
                out[i].depth_q8=std::max(1,z-std::clamp((z*z)>>19,2,7));
            }
            precise(SHADOW,out,n,{.transparent_index0=true,.lit_palette=true,.blend_75=true});
        }
        return true;
    }
