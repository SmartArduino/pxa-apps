#ifdef NDEBUG
#undef NDEBUG
#endif
#include <harbour3d/harbour3d.hpp>
#include <harbour3d/viewport.hpp>
#include <harbour3d/area_filter.hpp>
#include <harbour3d/frustum.hpp>
#include <harbour3d/wall_projection.hpp>
#include <cassert>
using namespace harbour3d;
constexpr double colors[16][3] = {{1, 1, 1}, {.1, .3, .6}};
constexpr bool member(GridCell cell, std::size_t i) {
    return (i == 0 || i == 31 || i == 32 || i == 64) && cell.disc(0, 0, .5f);
}
int main() {
    {
        Projection p(480, 854, .8f);
        Camera eye{{0, 0, 0}, 0, 0};
        assert(!OpaqueRect::inside(p, eye, {-1, -1, .1f}, {1, 1, 2}).area());
        assert(!OpaqueRect::inside(p, eye, {-1, -1, 2}, {1, 1, 160}).area());
        assert(!OpaqueRect::inside(p, eye, {6, -1, 2}, {7, 1, 3}).area());
        assert(OpaqueRect::inside(p, eye, {-4, -4, 2}, {4, 4, 3}).area() == 480 * 854);
        // Every corner ray of the inset must intersect the solid. A
        // projected outer bounding box fails this check at oblique angles.
        int visible = 0;
        for (int i = 0; i < 96; ++i) {
            auto cam = orbitCamera({0, 0, 0}, 6.f, .17f * i, .012f * i);
            auto r = OpaqueRect::inside(p, cam, {-2, -1, -1}, {2, 1, 1});
            if (!r.area()) continue;
            ++visible;
            for (int x : {r.left, r.right})
                for (int y : {r.top, r.bottom}) {
                    auto ray = pickRay(cam, (x - 240) / p.focal, (y - 427) / p.focal);
                    float start = 0, end = 155;
                    auto slab = [&](float pos, float d, float half) {
                        if (std::abs(d) < 1e-7f) {
                            assert(std::abs(pos) <= half);
                            return;
                        }
                        float a = (-half - pos) / d, b = (half - pos) / d;
                        start = std::max(start, std::min(a, b));
                        end = std::min(end, std::max(a, b));
                    };
                    slab(ray.eye.x, ray.direction.x, 2);
                    slab(ray.eye.y, ray.direction.y, 1);
                    slab(ray.eye.z, ray.direction.z, 1);
                    assert(start <= end);
                }
        }
        assert(visible > 24);
    }
    {
        FramePacing pace;
        pxa::game::Telemetry t{};
        t.submitted_frames = 12;
        t.dropped_frames = 1;
        pace.observe(t);
        assert(!pace.active());
        t.submitted_frames = 60;
        t.dropped_frames = 9;
        t.rendered_frames = 50;
        pace.observe(t);
        assert(pace.active() && !pace.ready(t, 1000));
        assert(!pace.ready(t, 1100) && !pace.ready(t, 120999));
        auto stale = pace;
        assert(stale.ready(t, 121000) && !stale.active());
        ++t.rendered_frames;
        for (int i = 0; i < 180; ++i)
            assert(pace.ready(t, 121000 + i * 33000));
        assert(!pace.active());
        t.submitted_frames += 60;
        t.dropped_frames += 9;
        pace.observe(t);
        assert(pace.active());
        pace.interact();
        assert(!pace.active() && pace.ready(t, 7000000));
        t.submitted_frames += 60;
        t.dropped_frames += 9;
        pace.observe(t);
        assert(!pace.active());
        pace.observe({});
        assert(!pace.active());
    }
    {
        std::array<uint8_t, 128 * 128> mask{};
        auto disc = [](float x, float z) { return uint8_t(x*x + z*z < .25f ? 255 : 0); };
        for (float pitch : {-.5f, .8f}) {
            auto camera = orbitCamera({0, 0, 0}, 5.f, .72f, pitch);
            auto area = PlaneCoverage::bake(mask, 128, camera, 320, 240, 240, {}, 1, disc);
            assert(area.width && area.height && area.width == area.source_width);
            int i = (120 - area.y) * area.source_width + (160 - area.x);
            assert(mask[i] == 255 && !mask[0]);
            assert(!PlaneCoverage::bake({}, 128, camera, 320, 240, 240, {}, 1, disc).width);
            auto limited = PlaneCoverage::bake(mask, 32, camera, 320, 240, 240, {}, 1, disc);
            assert(limited.source_width == 32 && limited.source_height <= 32);
            auto edge = PlaneCoverage::bake(mask, 128, camera, 320, 240, 240, {3.2f * camera.c, 0, -3.2f * camera.s}, 1, disc);
            assert(edge.x + edge.width == 320 && edge.width > 0);
            // Check an asymmetric patch against an independent camera ray.
            const P origin{.51f, .2f, -.43f};
            auto asymmetric = [](float x, float z) {
                return uint8_t(x * x + z * z < .72f && z > -.15f && x < .31f ? 170 : 0);
            };
            auto patch = PlaneCoverage::bake(mask, 128, camera, 320, 240, 240, origin, 1, asymmetric);
            assert(patch.width && patch.height);
            int lit = 0;
            for (int y = 0; y < patch.source_height; ++y)
                for (int x = 0; x < patch.source_width; ++x) {
                    auto ray = pickRay(camera, (patch.x + (x+.5f)*patch.width/patch.source_width - 160) / 240,
                                       (patch.y + (y+.5f)*patch.height/patch.source_height - 120) / 240);
                    auto hit = ray.at((origin.y-ray.eye.y)/ray.direction.y);
                    auto value = mask[y*patch.source_width+x];
                    assert(value == asymmetric(hit.x-origin.x, hit.z-origin.z));
                    lit += value > 0;
                }
            assert(lit > 10);
            assert(!PlaneCoverage::bake(mask, 128, camera, 320, 240, 240, {-50, 0, -50}, 1, disc).width);
        }
        auto level = orbitCamera({}, 5, 0, 0);
        assert(!PlaneCoverage::bake(mask, 128, level, 320, 240, 240, {}, 1, disc).width);
    }
    {
        using Water = Gradient565<248, 2>;
        static_assert(Water::tile<1>() == std::array<uint8_t, 4>{252, 254, 255, 253});
        static_assert(Water::sample({-10, 0, 0}, 0, 1) == 0);
        static_assert(Water::sample({256, 255, 500}, 0, 0) == 0xffff);
        std::array<uint16_t, 64 * 256> palette{};
        palette.fill(123);
        auto shade = [](float t) { return Water::RGB{t * 250, t * 200, t * 140}; };
        assert(!Water::bake(std::span{palette}.first(palette.size() - 1), shade));
        assert(palette[248] == 123);
        assert(Water::bake(palette, shade));
        for (int k = 0; k < 4; ++k) {
            assert(palette[63 * 256 + 248 + k] == palette[252 + k]);
            assert(palette[248 + k] == 0);
        }
        assert(palette[247] == 123 && palette.back() == Water::sample(shade(1), 0, 1));
        using Floor = Gradient565<43, 1, 4>;
        std::array<uint16_t, 67 * 256> packed{};
        std::copy(palette.begin(), palette.end(), packed.begin());
        assert(!Water::packRows(packed, 63) && !Water::packRows(packed, 66));
        assert(!Water::packRows(packed, ~0u));
        assert(Water::packRows(packed, 64));
        constexpr auto strip = Water::stripTile();
        for (int j = 0; j < 64; ++j)
            for (int layer = 0; layer < 2; ++layer) {
                unsigned seen = 0;
                for (int i = 0; i < 4; ++i) {
                    auto index = strip[4 * j + i];
                    assert(index / 4 == j);
                    seen |= 1u << (index % 4);
                    assert(packed[(64 + layer) * 256 + index] == palette[j * 256 + 248 + 4 * layer + index % 4]);
                }
                assert(seen == 15);
            }
        std::array<uint8_t, 16 * 64> dark{};
        assert(Floor::bake(packed, [](float t) { return Floor::RGB{219*t, 234*(1-t), 177*t}; }));
        assert(!Floor::compactRow(packed, 63, dark) && !Floor::compactRow(packed, 67, dark));
        assert(!Floor::compactRow(packed, 66, std::span{dark}.first(1023)));
        assert(Floor::compactRow(packed, 66, dark));
        for (int j = 0; j < 64; ++j) {
            std::array<uint16_t, 16> original{}, actual{};
            for (int k = 0; k < 16; ++k) {
                auto index = dark[j * 16 + k];
                assert(index / 4 == j);
                original[k] = packed[j * 256 + 43 + k];
                actual[k] = packed[66 * 256 + index];
            }
            std::sort(original.begin(), original.end());
            std::sort(actual.begin(), actual.end());
            assert(actual == original);
        }
        for (int k = 0; k < 5; ++k)
            packed[43 + k] = uint16_t(k);
        assert(!Floor::compactRow(packed, 66, dark));
        for (int x = 0; x <= 255; ++x) {
            float average = 0;
            for (int i = 0; i < 16; ++i) {
                const auto p = Floor::sample({float(x), 8, 25}, i % 4, i / 4);
                assert(p == Floor::sample({float(x), 8, 25}, i % 4 + 8, i / 4 + 4));
                average += (p >> 11) * (255.f / (31 * 16));
            }
            assert(std::abs(average - x) < .26f);
        }
    }
    {
        using Phase = pxa::input::PointerPhase;
        OrbitGesture g;
        auto send = [&](uint8_t id, Phase phase, int x) {
            pxa::input::Pointer event{.surface=1,.node=2,.generation=3,.pointer_id=id,.phase=uint8_t(phase)};
            return g.update(event, x, 45, 4, true);
        };
        send(4, Phase::down, 20);
        send(8, Phase::down, 100);
        assert(send(8, Phase::move, 140).ratio == 1.5f);
        assert(send(4, Phase::move, 80).ratio == .5f);
        assert(!send(4, Phase::up, 80).tap);
        assert(send(8, Phase::move, 148).dx == 8);
        assert(!send(8, Phase::up, 148).tap);
        send(1, Phase::down, 33);
        send(0, Phase::down, 33);
        assert(send(0, Phase::move, 33).ratio == 1);
        send(1, Phase::cancel, 0);
        assert(!send(0, Phase::up, 33).tap);
        send(1, Phase::down, 45);
        assert(send(1, Phase::up, 46).tap);
    }
    {
        for (int angle = -8; angle <= 8; ++angle) {
            const auto camera = orbitCamera({.3f, 1.7f, -.8f}, 7, angle*.42f, .14f + (angle+8)*.064f);
            auto center = pickRay(camera, 0, 0).at(7);
            assert(std::abs(center.x-.3f) < .00001f && std::abs(center.y-1.7f) < .00001f &&
                   std::abs(center.z+.8f) < .00001f);
            auto ray = pickRay(camera, -.27f, .32f);
            auto projected = camera.transform(ray.at(5));
            assert(std::abs(projected.x / projected.z + .27f) < .00001f);
            assert(std::abs(projected.y / projected.z - .32f) < .00001f);
            auto hit = ray.ground(0, 22, [](float x, float z) { return .1f*x-.07f*z; });
            assert(hit && std::abs(hit->y - .1f*hit->x + .07f*hit->z) < .0001f);
        }
        auto horizontal = pickRay(orbitCamera({0,1,0}, 4, 0, 0), 0, 0);
        assert(!horizontal.ground(0, 10, [](float, float) { return 0.f; }));
        pxa::game::Vertex corners[] = {{0,0},{32,0},{32,16},{0,16}};
        assert(frontFacing(corners, 4) && frontFacing(corners, 3));
        Scene::Screen a{.x = 0, .y = 0}, b{.x = 32, .y = 0}, c{.x = 32, .y = 16}, d{.x = 0, .y = 16};
        assert(frontFacing(a, b, c, d) && frontFacing(a, b, c, c));
        assert(!frontFacing(c, b, a, d) && !frontFacing(a, a, b, b));
        std::swap(corners[0], corners[2]);
        assert(!frontFacing(corners, 4) && !frontFacing(corners, 3));
    }
    {
        alignas(8) std::byte memory[128];
        MemoryBudget budget{0,sizeof memory,memory};
        SurfaceCache<Projection::Corner> cache;
        Projection::Corner scratch[4];
        int fills=0;
        auto prepare=[&](auto &a){ a[0]={14,26,uint8_t(++fills)}; };
        assert(!cache.bind(budget,4096) && budget.storage.size()==sizeof memory);
        assert(cache.get(1,3,scratch,prepare)[0].light==1);
        assert(cache.bind(budget,2));
        assert(cache.get(1,3,scratch,prepare)[0].light==2);
        assert(cache.get(1,0,scratch,prepare)[0].light==3);
        assert(cache.get(1,3,scratch,prepare)[0].light==2);
        assert(cache.get(0,3,scratch,prepare)[0].light==4);
        assert(cache.get(1,4,scratch,prepare)[0].light==5);
        assert(cache.get(2,4,scratch,prepare)[0].light==6);
    }
    {
        Vitality life{100,20};
        assert(life.hit(14) && !life.wounded() && life.absorbed());
        life.step(.17f);
        assert(!life.hit(50) && life.previousArmor==20 && life.armor==6);
        assert(life.trail(life.previousArmor,life.armor)==20);
        assert(life.hit(26,true) && life.absorbed() && life.wounded());
        assert(life.health==80 && !life.armor);
        life.step(.48f);
        assert(!life.grace && life.trail(life.previousHealth,life.health)==85);
        life.heal(10);
        assert(!life.wounded() && life.absorbed());
        life.step(.21f);
        assert(!life.absorbed() && life.trail(life.previousArmor,life.armor)==0);
        life={100,0,3};
        assert(!life.hit(10) && !life.wounded() && !life.absorbed());
    }
    {
        // An undersized arena cannot strand the index after a failed bind.
        alignas(16) std::byte block[1025];
        MemoryBudget arena{0,1024,{block+1,1024}};
        auto start=arena.storage;
        GroupCache<unsigned> groups;
        assert(!groups.bind(arena,3,900));
        assert(start.data()==arena.storage.data() && start.size()==arena.storage.size());
        assert(!arena.takeArray<double>(SIZE_MAX).size());
        assert(groups.bind(arena,3,2));
        BudgetRange range;
        assert(range.fits(200,20,220) && !range.fits(200,30,220));
        assert(range.accepts(191) && !range.accepts(190) && !range.accepts(201));
        FaceBatch<2> list;
        list.begin(0);
        assert(groups.store(0,list,42) && groups.find(0,0)->faces.empty());
        list.append({});
        assert(!groups.store(1,list,13) && !groups.find(1,0));
        list.begin(112);
        list.append({{},0,7});
        list.append({{},0,8});
        assert(groups.store(1,list,54,range));
        assert(!groups.store(2,list,9) && !groups.find(1,201));
        auto saved=groups.find(1,194);
        assert(saved && saved->demand==54 && saved->faces[1].material==8);
        groups.clear();
        assert(!groups.find(1,194) && !groups.find(0,0) && groups.store(2,list,9));
    }
    {
        using L=JointLod<uint8_t,1>;
        constexpr Point pts[]={{-70,10,0,0},{70,10,0,0},{70,10,500,0},{-70,10,500,0}};
        constexpr Poly<uint8_t> faces[]={{{0,1,2,3},{1,2,3,4,5,6,7,8},{0,127,0},4}};
        constexpr auto model=L::bake(pts,faces);
        static_assert(model.complete() && !L::bake(pts,{}).complete());
        L::Geometry g{};
        Bone parts[1];
        parts[0].attach({},{0,1,0},0,pi*.5f);
        model.pose(g,parts,{5,1,1},[](unsigned,float front,auto &){assert(front>.95f);});
        assert(g.faces[0].surface==4 && g.faces[0].uv[7]==8 && g.points[2].z==500);
    }
    {
        WheelSpray wet, slow;
        auto open = [](Vec){return true;};
        auto advance = [&](WheelSpray &spray, int n) {
            for (int i=0; i<n; ++i)
                spray.step(.24f/n, {0,2.4f*i/n}, {0,2.4f*(i+1)/n},0,-1.2f,.73f,1.f,open);
        };
        advance(wet,3);
        advance(slow,12);
        assert(wet.cursor == 6 && wet.cursor == slow.cursor);
        for (unsigned i=0; i<wet.cursor; ++i) {
            auto &d=wet.drops[i];
            assert(std::abs(d.position().z-slow.drops[i].position().z)<.00001f);
            assert(d.rise()>0 && d.origin.x*d.velocity.x>0 && d.velocity.z<0);
        }
        wet.step(.1f, {}, {0, -1}, 0, 1.2f, .73f, 1, [](Vec p){return p.x>0;});
        assert(wet.cursor==7 && wet.drops[6].velocity.z>0 && wet.drops[6].origin.z>0);
        wet.step(.1f, {}, {0, 50}, 0,-1,.73f,1,open);
        wet.step(.1f, {}, {0, 1}, 0,-1,.73f,0,open);
        wet.step(.1f, {}, {}, 0,-1,.73f,1,open);
        assert(wet.cursor==7);
        for (auto &d:wet.drops) assert(d.age>=d.life);
    }
    {
        StopLamp lamp;
        lamp.step(true,.01f);
        assert(lamp.emission(0)==1 && lamp.emission(.85f)==0);
        assert(lamp.emission(.4f)>lamp.emission(.7f));
        lamp.step(false,.05f);assert(std::abs(lamp.glow-.7f)<.0001f);
        lamp.step(false,2);assert(lamp.glow==0);
        PassingLane lane;
        auto goal=lane.aim({0,0},{0,1},{0,.74f},{.05f,1},1);
        assert(goal.x<-.75f && lane.side==-1);
        goal=lane.aim({-.1f,0},{0,1},{0,.74f},{-.05f,1},1);
        assert(goal.x<-.75f && lane.side==-1);
        goal=lane.aim({0,0},{0,1},{0,.74f},{0,-1},1);
        assert(goal.x==0 && !lane.side);
        using List=DisplayList<int,unsigned,unsigned>;
        InstanceLists<List,2> lists;
        alignas(16) std::byte store[1024];
        MemoryBudget mem{0,1024,store};
        assert(!lists.bind(mem,100) && mem.storage.size()==1024);
        assert(lists.bind(mem,2));
        int mesh;
        List *write=nullptr;
        assert(!lists.begin(0,&mesh,3u,2u,write) && !write);
        assert(!lists.begin(0,&mesh,3u,2u,write) && write);
        assert(write->append({})); write->finish();
        auto *cached=write; write=nullptr;
        assert(!lists.begin(1,&mesh,3u,2u,write) && !write);
        assert(lists.begin(0,&mesh,3u,2u,write)==cached && !write);
        assert(!lists.begin(0,&mesh,4u,2u,write) && !write);
        assert(!lists.begin(2,&mesh,4u,2u,write) && !write);
        BicycleHop hop;
        assert(hop.start() && !hop.start());
        hop.step(.13f);assert(hop.lift()>.2f && hop.tilt()>0);
        hop.step(.27f);assert(hop.tilt()<0);
        hop.step(.15f);assert(!hop.active() && !hop.start() && hop.lift()==0);
        hop.step(.2f);assert(hop.start());
        VehicleHull a{{0,0},0,2,2,.85f}, b{{2.1f,0},0,2,2,.85f};
        VehicleHull::Hit h;
        assert(!a.contact(b,h)); // Adjacent lanes, overlapping bounding circles
        b.yaw=pi/2;
        assert(a.contact(b,h) && h.normal.x>.99f);
        b.pos={0,3.9f}; b.yaw=pi;
        assert(a.contact(b,h) && h.normal.z>.99f);
        auto load=[&](Vec v){return CollisionLoad::measure({0,8},v,{0,1}).severity();};
        assert(load({0,8})==0 && load({0,-5})>load({0,0}) && load({0,0})>load({0,5}));
        assert(CollisionLoad::measure({9,0},{},{0,1}).severity()<load({0,0}));
        Vitality life{95,12};
        assert(life.hit(23) && life.health==84 && !life.armor && !life.hit(40));
        life.step(.5f);
        assert(life.hit(8) && life.health==76);
        life.heal(35); assert(life.health==100);
    }
    // A failed probe leaves the previous pages alive. Never request the
    // total ceiling on top of the renderer's current allocation.
    {
        using M = MemoryBudget;
        static std::byte arena[8 * M::MiB];
        for (unsigned ceiling : {160u, 159u, 128u, 127u, 96u, 95u, 80u, 79u, 64u, 63u, 52u, 51u}) {
            unsigned previous = 161, successes = 0;
            auto b = M::select(32 * M::page, [&](unsigned delta) -> std::byte * {
                assert(!successes && 32 + delta < previous);
                previous = 32 + delta;
                if (previous > ceiling) return nullptr;
                ++successes;
                return arena;
            });
            unsigned expected = ceiling >= 160 ? 160 : ceiling >= 128 ? 128 : ceiling >= 96 ? 96 :
                                ceiling >= 80 ? 80 : ceiling >= 64 ? 64 : ceiling >= 52 ? 52 : 32;
            assert(b.committed == expected * M::page && successes == unsigned(expected != 32));
            assert(b.take(b.committed - b.initial + 1).empty());
            assert(b.take(b.committed - b.initial).size() == (expected - 32) * M::page);
            assert(b.storage.empty());
        }
    }
    {
        DetailBudget group;
        assert(group.fits(400,400,128));
        assert(!group.fits(399,400,128));
        assert(!group.fits(520,400,128));
        assert(group.fits(528,400,128));
        assert(group.fits(401,400,128));
    }
    {
        // Odd-sized panels and undersized prompts must still cover each
        // output pixel once, including where opposing borders meet.
        for (int w : {1,5,20,31,97}) for (int h : {2,9,23,64}) {
            uint8_t coverage[97*64]{};
            NineSlice{24,11}.draw(w,h,[&](int x,int y,int dx,int dy,int u,int v,int du,int dv) {
                assert(u>=0 && v>=0 && du>0 && dv>0 && u+du<=24 && v+dv<=24);
                assert(x>=0 && y>=0 && x+dx<=w && y+dy<=h);
                for (int j=y;j<y+dy;++j) for (int i=x;i<x+dx;++i)
                    ++coverage[j*w+i];
            });
            for (int i=0;i<w*h;++i) assert(coverage[i]==1);
        }
        for (int d : {9,10,15,20,24}) {
            uint8_t mask[2*24*24]{};
            BearingArrow::bake(mask,d,0,d*.24f,d*.07f);
            int soft=0;
            for (int y=0;y<d;++y) for (int x=0;x<d;++x) {
                auto *row=mask+2*d*y;
                assert(row[d+x]==row[2*d-1-x]);
                if (row[d+x]>0 && row[d+x]<255) ++soft;
            }
            assert(soft>d && mask[(2*(d/3)+1)*d+d/2]>128);
            BearingArrow::bake(mask,d,1.57079633f,d*.24f,d*.07f);
            const auto *center=mask+2*d*(d/2)+d;
            assert(center[d*2/3]>center[d/4]);
        }
    }
    {
        // Down and release inside one frame, repeated A, chord and overflow.
        PressQueue q;
        q.push(1); q.push(16); q.push(0); q.push(16);
        assert(q.take(15)==17 && q.take(15)==16 && q.pop()==0);
        q.push(128|256);
        assert(q.pop()==384);
        for (unsigned i=1;i<=10;++i) q.push(i);
        assert(q.pop()==3);
        q.clear();
        assert(!q.pop());
    }
    {
        constexpr IconMask<2> checker{{0xf0,0x0f}};
        uint8_t a[5*3];
        std::fill_n(a,15,77);
        assert(!checker.bake(a,2,3) && !checker.bake(nullptr,1,1));
        assert(checker.bake(a,5,3));
        assert(a[0]==0 && a[1]==128 && a[2]==255 && a[7]==128 && a[12]==0);
        for (int y=0;y<3;++y) assert(a[y*5+3]==77 && a[y*5+4]==77);
        assert(checker.bake(a,1,1) && *a==128);
    }
    {
        const BicycleLean lean;
        for (float speed : {-2.f,0.f,.8f,1.f}) assert(!lean.target(speed,.6f));
        assert(lean.target(3,.32f)<lean.target(6,.32f));
        assert(lean.target(6,.32f)==-lean.target(6,-.32f));
        assert(lean.target(12,.75f)<.13f);
        float bank=0;
        for (int i=0;i<12;++i) bank=lean.step(bank,6,.32f,1.f/60);
        assert(std::abs(bank-lean.step(0,6,.32f,.2f))<.00001f);
        assert(lean.step(bank,0,.32f,.3f)==0);
    }
    {
        // Odd, even and fractional-layout diameters share one pixel centre.
        for (int n=5;n<=64;++n) {
            uint8_t image[64][64]{};
            Dial::bake(n,[&](int x,int y,float r,float,float) {
                image[y][x]=Dial::ring(r,.396f*n,.045f*n);
            });
            int soft=0;
            for (int y=0;y<n;++y) for (int x=0;x<n;++x) {
                const auto a=image[y][x];
                assert(a==image[x][y] && a==image[n-1-y][x] && a==image[y][n-1-x]);
                soft+=a>0 && a<255;
            }
            assert(soft>=n*2);
        }
    }
    {
        ShadowStamp s;
        s.line({-.73f,-.11f},{.43f,.34f},.08f,7);
        s.line({.32f,.12f},{.32f,.12f},.14f,10);
        uint8_t a[s.width*s.height],b[sizeof(a)];
        const auto bounds=s.bake(a);
        assert(bounds.x<-.8f && bounds.x+bounds.dx>.51f);
        auto other=s;
        assert(s.same(other));
        other.line({-.73f,-.11f},{.43f,.34f},.08f,7);
        assert(!s.same(other));
        other.bake(b);
        assert(!std::memcmp(a,b,sizeof(a)));
        assert(*std::max_element(a,a+sizeof(a))==10);
        for (int i=0;i<int(sizeof a);++i)
            if (i<s.width || i>=int(sizeof a)-s.width || i%s.width==0 || i%s.width==s.width-1)
                assert(a[i]==0);
        while (other.count < other.capacity) other.line({},{},.02f);
        other.line({},{},.02f);
        assert(other.overflow && !other.same(other));
    }
    {
        // Full ink in one corner, quarter-sized glyph in a larger atlas.
        // The right and bottom gutters must not read the neighbour.
        uint8_t dst[8*7]{};
        constexpr GlyphPair cell{2,2};
        const uint8_t src[] = {3};
        cell.bake(dst,8,src,2);
        for (int y = 0; y < 7; ++y)
            for (int x = 0; x < 8; ++x) {
                const bool marked = (x == 0 && y == 0) || (x >= 2 && x < 5 && y < 3);
                assert(dst[y*8+x] == (marked ? 255 : 0));
            }
        assert(LowBeam::intensity(.4f,.2f) > .85f);
        assert(LowBeam::intensity(-.4f,.2f) == LowBeam::intensity(.4f,.2f));
        assert(LowBeam::intensity(.4f,1.f) == 0);
        assert(LowBeam::range(7.f, [](float d) {return d < 1.4f;}) == 1.2f);
        Projection::Screen a{}, b{}, c{};
        b.x = c.y = 11;
        assert(Projection::missesSamples(a,b,c,c));
        b.x = c.y = 17;
        assert(!Projection::missesSamples(a,b,c,c));
        b.x = c.y = 3;
        assert(Projection::missesSamples(a,b,c,c));
        a.clip = 1;
        Projection::Footprint foot;
        assert(!Projection::missesSamples(a,b,c,c,foot) && foot.right<0);
        Projection::Wire corners[4]{};
        corners[1].x_q4=corners[2].y_q4=31;
        auto visible=Projection::Footprint::clipped(corners,4);
        assert(!visible.empty() && visible.right==31 && visible.bottom==31);
        Projection::Wire face[3]{};
        face[2].u_q4 = 512;
        assert(shortPerspectiveSpan(face,3));
        face[1].v_q4 = -1;
        assert(!shortPerspectiveSpan(face,3));
        face[1].v_q4 = 12000;
        face[1].depth_q8 = 42;
        assert(!shortPerspectiveSpan(face,3));
        assert(!fitsPerspectiveSpan(face,3));
        face[1].v_q4 = -42*128;
        assert(!fitsPerspectiveSpan(face,3));
        ++face[1].v_q4;
        assert(fitsPerspectiveSpan(face,3));
    }
    {
        MeshLod a, b;
        SceneLoad scene;
        assert(!scene.update(1199,1200,900));
        assert(scene.update(1200,1200,900));
        assert(scene.update(903,1200,900));
        assert(!scene.update(899,1200,900));
        static_assert(sizeof(a) == 1);
        constexpr std::array cuts{4.f, 9.f, 15.f};
        assert(a.choose(4.4f, cuts, .5f) == 0);
        assert(a.choose(4.6f, cuts, .5f) == 1);
        assert(a.choose(3.9f, cuts, .5f) == 1);
        assert(a.choose(23.f, cuts, .5f) == 3);
        assert(a.choose(14.6f, cuts, .5f) == 3);
        assert(a.choose(2.f, cuts, .5f) == 0);
        assert(b.far(10.f, 9.f, .8f));
        assert(b.far(8.7f, 9.f, .8f));
        assert(!a.far(8.7f, 9.f, .8f));
        assert(!b.far(8.f, 9.f, .8f));
    }
    {
        Spring one{.25f,-2.f}, many=one;
        one.step(.8f,.2f,13);
        for (int i=0;i<10;++i) many.step(.8f,.02f,13);
        assert(std::abs(one.x-many.x)<1e-6f && std::abs(one.velocity-many.velocity)<1e-5f);
        float travel=0;
        for (int i=0;i<200;++i) {
            auto hop=Bounce::at(i*.01f,.58f,2);
            assert(hop.height>=0 && hop.travel>=travel);
            travel=hop.travel;
        }
        assert(Bounce::at(2.f,.58f,2).height<1e-5f);
    }
    {
        LocalLight lamp;
        lamp.add(2, 0, 2, 1);
        assert(lamp.weight == 0);
        lamp.add(1, 1, 2, 1);
        lamp.add(-1, 1, 2, 1);
        assert(lamp.x == 0 && lamp.z == .5f && lamp.weight == .5f);
        for (int t = 0; t < 500; ++t) {
            auto p = LightMote::drift(t*.05f, t%5, -.12f);
            assert(p.energy >= 0 && p.energy <= 1 && std::abs(p.z) < .43f);
        }
        assert(LightMote::drift(0, 0, 0).energy == 0);
    }
    {
        constexpr Poly<uint8_t> face{{0xb00d, 400, 2, 3}, {}, {}, 3};
        static_assert(sizeof(face) == 20 && face.index(0) == 13 && face.smoothMask() == 11);
        CurvedLight L{{-.02f, .019f, .032f}, {.005f, .001f, .006f}, 6};
        Bone bone;
        bone.attach({}, {}, .61f, -.78f);
        bone.sr = std::sin(.24f);
        bone.cr = std::cos(.24f);
        const int8_t n[] = {90, -75, 48};
        P q = bone.rotate({90, -75, 48});
        const float reference = q.x*L.key.x + q.y*L.key.y + q.z*L.key.z;
        assert(std::abs(CurvedLight::dot(n, L.local(bone).key) - reference) < 1.e-5f);
        assert(std::abs(CurvedLight::delta(L.local(bone).sample(n, 0, false)) - reference) <= .125f);
        assert(L.sample(n, 0, true) >= L.sample(n, 0, false));
    }
    using TestGrid = BlockMap<65, 8, 2, member>;
    static_assert(TestGrid::bytes == 192);
    for (float x : {-0.1f, 0.f, .1f}) {
        auto cursor = TestGrid::query(x, 0);
        for (int expected : {64, 32, 31, 0, -1})
            assert(cursor.next() == expected);
    }
    assert(TestGrid::query(-16,0).next() == -1);
    const Visibility<8,1,65> visibility{.4f,4.2f,{{}, {}, {}, {1, 0, 1}}};
    assert(!visibility.reject(8,1,0) && !visibility.reject(-8,.39f,0));
    assert(!visibility.reject(0,4.21f,0) && visibility.reject(-8,.4f,-8));
    auto cursor = TestGrid::query(0,0,false,visibility.reject(0,4.2f,0));
    for (int expected : {32,31,-1})
        assert(cursor.next() == expected);
    uint8_t out[10] = {};
    constexpr uint8_t gain[2][2] = {{64,192},{64,192}};
    constexpr uint8_t tile[] = {0x68,0x68,0x68,0x68};
    lightmap(out,5,4,2,gain,tile,2,2,0,2);
    for (int i=0; i<2; ++i)
        for (int x=0; x<5; ++x)
            assert(out[5*i+x] == (x==4 ? 0 : 0x65+2*x));
    for (auto cursor : {TestGrid::query(16, 0), TestGrid::query(-17, 0), TestGrid::query(0, 0, true)}) {
        for (int i = 64; i >= 0; --i)
            assert(cursor.next() == i);
        assert(cursor.next() == -1);
    }
    for (int side : {-1,1}) {
        DoorPortal door(P{2.f*side, 1, 0},side,0,-1,1,0,2);
        assert(door.outside(-2.f*side, 1, 0) == 0);
        assert(door.outside(-2.f*side, 1, -3) == 1);
        assert(door.outside(-2.f*side, 1, 3) == 2);
        assert(door.outside(-2.f*side, -2, 0) == 4);
        assert(door.outside(-2.f*side, 4, 0) == 8);
        assert(door.outside(float(side), 4, 8) == 0);
        assert(door.sees(Vec{-2.f*side, 2.1f},.5f));
    }
    TextureLod<5> levels;
    assert(levels.choose(0,2,1) == 1 && levels.choose(0,1.5f,1) == 1);
    assert(levels.choose(1,1.5f,1) == 0 && levels.choose(4,8,1) == 2);
    assert(levels.choose(4,6,1) == 2 && levels.choose(4,4,1) == 1);
    assert(levels.choose(-1,8,1) == 1 && levels.choose(5,1,1) == 0);
    auto print = [&](int id, float width, float height=30, float offset=0) {
        return levels.printSize(id,{offset,0,1},{offset+width,0,1},{offset,height,1},1,4.6f);
    };
    assert(print(3,106)==2 && print(3,106,30,-97)==2);
    assert(print(3,77)==2 && print(3,73)==1 && print(3,81)==1);
    assert(print(3,166,40)==3 && print(3,176,10)==1 && print(3,30)==0);
    assert(print(4,53,12)==1 && print(3,42)==0);
    const uint8_t probes[2][2] = {{0, 0xf0}, {0x0f, 0xff}};
    assert(probeLight(probes, -1, 0, 1) == 0 && probeLight(probes, 1, 0, 1) == 0);
    assert(std::abs(probeLight(probes,.5f,.5f,1) + 2.25f) < .001f);
    assert(std::abs(probeLight(probes,.5f,.5f,0) - 1.75f) < .001f);
    Clock<> clock;
    int steps = 0;
    for (int i = 0; i < 100; ++i)
        clock.tick(10000, [&](float) { ++steps; });
    assert(steps == 60);
    clock.tick(20000000, [&](float) { ++steps; });
    assert(steps == 66);
    auto v = Viewport::fit(854, 480, 2);
    assert(v.width == 427 && v.height == 240 && v.nativeChoice);
    for (bool portrait : {false,true}) {
        int w = portrait ? 480 : 854, h = portrait ? 854 : 480;
        auto native = Viewport::fit(w,h,3);
        assert(native.width == w && native.height == h && native.nativeChoice);
        auto high = Viewport::fit(w,h,2);
        assert(native.hud.unit == high.hud.unit * 2 && native.hud.x == high.hud.x * 2);
    }
    assert(!Viewport::fit(320,240,2).nativeChoice);
    assert(!Viewport::fit(2048,480,3).nativeChoice);
    assert(Viewport::fit(412,412,3,true).width==412);
    auto circle = Viewport::fit(412, 412, 2, true);
    assert(circle.width == 206 && circle.hud.slackX == 0);
    Bone arm;
    P pivot{.2f, .1f, 1.4f};
    arm.attach(pivot, {1, 2, 3}, .76f, .21f);
    P a = arm.apply(pivot);
    assert(std::abs(a.x - 1) + std::abs(a.y - 2) + std::abs(a.z - 3) < 1e-5f);
    Projection proj(320, 240, 1.12f);
    auto front = proj.screen({0, 0, 2}, 1);
    assert(!front.clip && front.depth == 512 && front.x == 160 * 16 && front.y == 120 * 16);
    auto left = proj.screen({-.2f, -.2f, 1}, 2), right = proj.screen({.2f, -.2f, 1}, 3);
    auto close = proj.screen({0, .04f, .1f}, 4);
    Projection::Screen *pts[4] = {&left, &right, &close};
    Projection::Corner attr[4] = {{0, 0, 19}, {512, 0, 19}, {256, 512, 21}};
    Projection::Wire wire[10];
    auto count = proj.encode(wire, pts, attr, 3);
    assert(count == 4);
    for (size_t i = 0; i < count; i++)
        assert(wire[i].depth_q8 >= 40);
    assert(!shallowUV(wire, count));
    proj.packDepth(wire, count);
    pts[0] = pts[1] = &close;
    assert(!proj.encode(wire, pts, attr, 3));
    struct Box {
        int x0, y0, z0, x1, y1, z1;
    };
    Frustum<Box, 200> fr(0, 0, 0, 0, 1, 0, 1, 1, 1, .16f);
    assert(fr.visible({-100, -100, 200, 100, 100, 201}, 5));
    assert(!fr.visible({-100, -100, -410, 100, 100, -210}, 5));
    assert(!fr.visible({-100, -100, 2000, 100, 100, 2200}, 5));
    assert(fr.contains({-100,-100,200,100,100,201},5-.16f));
    assert(!fr.contains({-100,-100,200,202,100,201},5-.16f));
    assert(!fr.contains({-10,-10,31,10,10,199},5-.16f));
    assert(!fr.contains({-10,-10,200,10,10,1001},5-.16f));
    for (float pitch : {-.56f,0.f,.81f}) for (int i=0; i<32; ++i) {
        Camera cam({-12.f,2.f,9.f},i*.19635f,pitch);
        Frustum<Box,200> lens(cam.eye.x,cam.eye.y,cam.eye.z,cam.s,cam.c,cam.sp,cam.cp,
                              proj.halfU,proj.halfV,proj.nearPlane);
        for (int x=-6000;x<3000;x+=392) for (int z=-2000;z<6000;z+=379) {
            Box b{x,-200,z,x+302,800,z+353};
            if (!lens.contains(b,155-proj.nearPlane)) continue;
            for (int a:{b.x0,b.x1}) for (int h:{b.y0,b.y1}) for (int d:{b.z0,b.z1}) {
                auto p=cam.transform({a*.005f,h*.005f,d*.005f});
                auto ref=proj.screen(p,9), fast=proj.screenInside(p,9);
                assert(!ref.clip && ref.x==fast.x && ref.y==fast.y && ref.depth==fast.depth);
            }
        }
    }
    AreaFilter<colors> filter;
    uint8_t src[8 * 4], dst[8]{};
    std::fill_n(src, 32, 12);
    filter.reduce(src, 8, 4, dst, 4, 1, -1);
    for (auto v : dst)
        assert(v == 12);

    struct Actor {
        Vec pos{};
        float yaw = 0, stride = 0, gait = 0, turnGait = 0, turnLean = 0, stumble = 0;
        Vec stumbleDirection{};
    } car;
    Chassis chassis{2.475f, 1.238f, .7325f, .73f, .3075f, .3075f};
    assert(chassis.steer(.31f, 1) > chassis.steer(.31f, 0));
    auto next = chassis.integrate(car, 2.f, .125f);
    auto back = chassis.integrate(next, -2.f, .125f);
    assert(distanceSq(car.pos, back.pos) < .000001f && std::abs(back.yaw) < 1e-6f);
    float rolls[4]{}, distances[4]{};
    chassis.rollWheels(2, .25f, distances, rolls);
    assert(distances[0] > distances[1] && distances[2] > distances[3]);
    Suspension slope;
    slope.fit(next, chassis, [](float x, float z) { return .14f * x - .08f * z; });
    P hub{.7f, .9f, .3f}, mapped = slope.inverse(slope.body.rotate(hub));
    assert(std::abs(mapped.x - hub.x) + std::abs(mapped.y - hub.y) + std::abs(mapped.z - hub.z) <
           .00001f);
    assert(safeFraction([](float t) { return t > .75f; }) == .75f);
    bool wall = false;
    shopWalls({0, 0, 8, 6, 4, 0}, 1, 1, 2, 4, .15f,
              [&](Bounds b) { wall |= hitsRect({7.99f, 3}, .04f, b); });
    assert(!wall);
    assert(daylight(0) == 0 && daylight(720) == 1 && daylight(360) > 0);
    {
        uint16_t lut[64*256];
        constexpr int sky[256][6]{};
        // A black base and white haze give exact, independently checkable
        // density steps. The default remains the original three 8-row ramps.
        auto black=[](int, int, int) { return 0; };
        bakePalette(lut,colors,sky,8,0,0xffff,black);
        for (int row=40; row<64; ++row) {
            const int k=(row-40)%8;
            assert((lut[row*256] & 31)==(31*k+3)/7);
            assert(((lut[row*256]>>5)&63)==(63*k+3)/7);
        }
        constexpr std::array<FogRamp,4> ramps{{{10},{17},{24},{14,true}}};
        bakePalette(lut,colors,sky,8,0,0xffff,black,nullptr,ramps);
        for (int i=0;i<6;++i) {
            assert((lut[(52+i)*256]&31)==(31*i+2)/5);
            assert((lut[(58+i)*256]&31)==(31*i*i+12)/25);
        }
    }
    struct Rider {
        float phase = 0, side = 1;
    };
    Humanoid pose, idle;
    for (float speed : {0.f,1.f,1.4f})
        for (int i=0;i<48;++i) {
            Actor walker{};
            walker.gait=i*pi/24;
            walker.stride=speed;
            auto onTread=[&](float height) {
                Humanoid h;
                h.walkOn(walker,.1f,0,0,0,static_cast<Rider *>(nullptr),false,
                         [=](float){return height;}, [](float,float){return 0.f;});
                return h;
            };
            auto flat=onTread(0), stair=onTread(.18f);
            for(int j : {5,6}) {
                assert(flat.parts[j].s==stair.parts[j].s);
                for(float end : {-.11f,.21f}) {
                    P p{0,end,.012f};
                    auto toe=flat.parts[j].apply(p);
                    assert(toe.z>=0 && std::abs(stair.parts[j].apply(p).z-toe.z-.18f)<1e-5f);
                }
            }
        }
    animateWalk(car, .14f, 1, .03f, .04f);
    pose.walkOn(
        car, .5f, 0, 0, 0, static_cast<Rider *>(nullptr), false, [](float) { return 0.f; },
        [](float, float) { return 0.f; });
    pose.blendTo(idle, .2f);
    auto palm = pose.grip(1, 1.4f, 2.f, -.3f);
    assert(std::isfinite(palm.z) && palm.y > .4f);
    DisplayList<int, int, Humanoid> cache;
    SavedFace storage[1]{};
    int asset = 0;
    assert(!cache.begin(&asset, 1, pose, storage));
    assert(cache.begin(&asset, 1, pose, storage));
    assert(cache.append({}));
    cache.finish();
    assert(cache.valid() && !cache.begin(&asset, 1, pose, storage));
    assert(!cache.begin(&asset, 2, pose, storage) && !cache.valid());
    assert(cache.begin(&asset, 2, pose, storage));
    assert(cache.append({}) && !cache.append({}));
    cache.finish();
    assert(!cache.valid());

    FaceBatch<3> batch{};
    unsigned emitted = 0;
    auto emit = [&](const SavedFace &piece) { assert(piece.material == ++emitted); };
    for (auto available : {111u,112u,1024u}) {
        batch.begin(available);
        emitted = 0;
        batch.append({{},0,1});
        batch.append({{},0,2});
        assert(batch.bytes() == 112);
        assert(batch.publish(emit) == (available >= 112));
        assert(emitted == (available >= 112 ? 2u : 0u));
        batch.append({});
        batch.append({});
        assert(!batch.fits() && !batch.publish(emit));
    }
    FaceCache walls{};
    auto put = [&](uint16_t face, int pieces) {
        for (int i=0; i<pieces; ++i)
            walls.append({{}, 0, uint8_t(i), true, false});
        walls.commit(face);
    };
    put(7, 3);
    assert(walls.find(7).size()==3 && walls.find(7)[2].material==2);
    put(7+2048, 4);
    assert(walls.find(7).empty() && walls.find(2055).size()==4);
    walls.clear();
    // An old slot can now point inside a longer, unrelated run.
    put(1, 8);
    assert(walls.find(2055).empty() && walls.find(0).empty());
    put(2, 129);
    assert(walls.find(2).empty());
    for (int i=3; i<=5; ++i) put(i, 128);
    put(6, 121);
    assert(walls.find(6).empty() && !walls.full());
    put(6, 120);
    assert(walls.find(6).size()==120 && walls.full() && walls.find(1).size()==8);
    walls.clear();
    assert(walls.find(6).empty() && !walls.full());
}
