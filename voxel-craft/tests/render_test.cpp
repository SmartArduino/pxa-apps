#include "../voxel_atmosphere.hpp"
#include "pxa_control_capture.h"
#include "../voxel_draw_path.hpp"
#include "../voxel_mesher.hpp"
#include "../voxel_survival.hpp"
#include <pxa/game3d_camera.hpp>
#include <pxa/raster.h>

#include <array>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <filesystem>

static unsigned allocations;
void* operator new(std::size_t size) {
    ++allocations;
    if (auto* p = std::malloc(size)) return p;
    std::abort();
}
void* operator new[](std::size_t size) { return ::operator new(size); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }
static std::array<std::uint8_t, 49152> commands{};
static std::size_t command_size;
extern "C" std::int32_t pxa_test_control(const std::uint8_t*, std::uint32_t) { return 0; }
extern "C" std::int32_t pxa_io(std::uint64_t handle, std::uint32_t op,
                                  std::uint8_t* bytes, std::uint32_t size) {
    assert(handle == 77 && op == 0x101 && size <= commands.size());
    std::memcpy(commands.data(), bytes, size);
    command_size = size;
    return size;
}

static voxel::World world;
static pxa::game::DrawBuffer<49152> buffer;
static std::array<std::uint16_t, 296 * 240> pixels{}, depth{};

int main(int argc, char** argv) {
    assert(argc == 1 || argc == 2); // Optional existing directory for pixel A/B checks.
    using voxel::DrawPath;
    std::array<pxa::game::Vertex, 4> quad{{
        {.x_q4=0,.y_q4=0,.depth_q8=4096},
        {.x_q4=64,.y_q4=0,.depth_q8=4096},
        {.x_q4=64,.y_q4=64,.depth_q8=4096},
        {.x_q4=0,.y_q4=64,.depth_q8=4096}}};
    assert(voxel::choose_draw_path(quad, 1, false) == DrawPath::affine);
    quad[1].x_q4 = quad[2].x_q4 = 63;
    assert(voxel::choose_draw_path(quad, 1, false) == DrawPath::solid);
    assert(voxel::choose_draw_path(quad, 1, true) == DrawPath::affine);
    quad[1].x_q4 = quad[2].x_q4 = 64;
    quad[1].depth_q8 = quad[2].depth_q8 = 4606;
    assert(voxel::choose_draw_path(quad, 1, false) == DrawPath::affine);
    assert(voxel::choose_draw_path(quad, 2, false) == DrawPath::perspective);
    ++quad[1].depth_q8;
    assert(voxel::choose_draw_path(quad, 1, false) == DrawPath::perspective);
    quad[0].depth_q8 = 64; // A clipped near-plane crossing is not an affine face.
    assert(voxel::choose_draw_path(quad, 8, true) == DrawPath::perspective);
    quad[0].depth_q8 = 0;
    assert(voxel::choose_draw_path(quad, 1, false) == DrawPath::perspective);

    world.generate(0x5ae1);
    auto projector = pxa::game3d::Projector::create(296, 240, 1.15f, 0.25f, 64);
    assert(projector);
    pxa::Transport transport;
    transport.phase(pxa::Phase::event);
    pxa::game::Renderer renderer(transport, 77, PXA_RASTER_CAP_KNOWN_MASK);
    std::array<std::uint16_t, 16 * 256> palette{};
    for (int level = 0; level < 16; ++level) palette[level * 256 + 1] = 0x07e0;
    const std::array<std::uint8_t, 4> texture{1, 0, 0, 1};
    pxa_raster_resources_t resources{};
    resources.capabilities = renderer.capabilities();
    resources.palette = palette.data();
    resources.palette_light_levels = 16;
    for (auto& slot : resources.textures) slot = {texture.data(), 2, 2};
    pxa_raster_target_t target{};
    target.pixels = pixels.data();
    target.depth_pixels = depth.data();
    target.width = target.stride_pixels = target.depth_stride_pixels = 296;
    target.height = 240;
    target.scratch_mode = PXA_RASTER_SCRATCH_DEPTH16;
    voxel::Camera camera{32.5f, float(world.highest_block(32,32)) + 2.6f, 32.5f};
    voxel::DrawBudget budget;
    budget.focal = 240 / (2 * std::tan(1.15f * 0.5f));
    budget.max_distance = 24;
    unsigned affine = 0, solid = 0, snapshot = 0;
    for (const float yaw : {0.0f, 1.0f, 2.4f, -1.1f}) {
        camera.yaw = yaw;
        camera.pitch = yaw == 1.0f ? -0.4f : 0.0f;
        std::uint32_t original_faces = 0;
        for (bool cheap : {false, true}) {
            budget.cheap_paths = cheap;
            const auto before = allocations;
            auto frame = renderer.frame(buffer);
            frame.clear({0x001f});
            const auto stats = voxel::draw_world(frame, *projector, world, camera, budget);
            assert(!stats.exhausted && stats.faces_drawn > 0);
            assert(frame.submit());
            assert(allocations == before);
            if (!cheap) original_faces = stats.faces_drawn;
            else assert(stats.faces_drawn == original_faces);
            affine += stats.affine_faces;
            solid += stats.solid_faces;
            pxa_raster_draw_list_view_t view{};
            assert(pxa_raster_validate_draw_list(commands.data(), command_size, &target,
                                                  &resources, &view) == PXA_STATUS_OK);
            pxa_raster_execute_draw_list(commands.data(), &view, &target, &resources, nullptr);
            if (argc == 2) {
                char path[1024];
                const int size = std::snprintf(path, sizeof(path), "%s/%u.rgb565-depth16", argv[1], snapshot++);
                assert(size > 0 && size < int(sizeof(path)));
                auto* file = std::fopen(path, "wb");
                assert(file);
                assert(std::fwrite(pixels.data(), sizeof(pixels), 1, file) == 1);
                assert(std::fwrite(depth.data(), sizeof(depth), 1, file) == 1);
                assert(std::fclose(file) == 0);
            }
#if VOXEL_PROFILE
            const auto previous=commands;
            const auto previous_size=command_size;
            auto staged=renderer.frame(buffer);
            staged.clear({0x001f});
            budget.staging=buffer.bytes().subspan(staged.bytes_used());
            const auto staged_stats=voxel::draw_world(staged,*projector,world,camera,budget);
            assert(!staged_stats.exhausted && staged_stats.faces_drawn==stats.faces_drawn);
            assert(staged.submit() && command_size==previous_size && allocations==before);
            budget.staging={};
            for(std::size_t i=0;i<command_size;++i)
                if(i<20 || i>=28) assert(commands[i]==previous[i]);
#endif
            // Every textured cutout retains index-0 transparency in both paths.
            for (std::size_t offset = 32; offset < command_size;) {
                const auto* record = commands.data() + offset;
                const auto flags = record[1];
                if ((record[0] == 3 || record[0] == 6) && !(flags & 1)) {
                    bool matched=false;
                    for(unsigned id=1;id<voxel::kBlockCount;++id){
                        const auto& material=voxel::block_info(id);
                        if(std::find(std::begin(material.texture),std::end(material.texture),record[4])!=std::end(material.texture)){
                            assert(bool(flags&8)==material.cutout);matched=true;
                        }
                    }
                    assert(matched);
                }
                offset += std::uint16_t(record[2]) | std::uint16_t(record[3]) << 8;
            }
        }
    }
    assert(affine && solid);
    // A fixed pool has nonempty storage even with no live effects. An idle
    // pool must emit no commands; live debris must share terrain depth.
    std::array<voxel::Particle, 64> effects{};
    auto idle = renderer.frame(buffer);
    idle.clear({0});
    const auto allocations_before_effects = allocations;
    voxel::draw_particles(idle, *projector, {}, effects);
    assert(idle.bytes_used() == 40 && idle.submit());
    effects[0].z = 10;
    effects[0].life = 1;
    effects[0].slot=4;effects[0].patch=0x30;
    auto live = renderer.frame(buffer);
    live.clear({0});
    voxel::draw_particles(live, *projector, {}, effects);
    assert(live.bytes_used() > 40 && live.submit());
    assert(allocations == allocations_before_effects);
    pxa_raster_draw_list_view_t effects_view{};
    assert(pxa_raster_validate_draw_list(commands.data(), command_size, &target,
                                       &resources, &effects_view) == PXA_STATUS_OK);
    assert(effects_view.uses_depth);
    pxa_raster_execute_draw_list(commands.data(), &effects_view, &target, &resources, nullptr);
    assert(std::find(pixels.begin(), pixels.end(), 0x07e0) != pixels.end());
    for(auto kind:{voxel::ParticleKind::drop,voxel::ParticleKind::spark}){
        effects[0].kind=kind;
        auto colored=renderer.frame(buffer);
        colored.clear({0});
        voxel::draw_particles(colored,*projector,{},effects);
        assert(colored.submit());
        assert(pxa_raster_validate_draw_list(commands.data(),command_size,&target,&resources,&effects_view)==PXA_STATUS_OK);
        assert(effects_view.uses_depth);
        pxa_raster_execute_draw_list(commands.data(),&effects_view,&target,&resources,nullptr);
        const auto expected=kind==voxel::ParticleKind::drop?0x54de:0xffad;
        assert(std::find(pixels.begin(),pixels.end(),expected)!=pixels.end());
    }
    assert(allocations==allocations_before_effects);
    auto limited=renderer.frame(buffer);limited.clear({0});
    voxel::draw_particles(limited,*projector,{},effects,false,limited.bytes_used());
    assert(limited.bytes_used()==40&&limited.submit());
    // A tiny list budget must stop cleanly, including pending triangle bytes.
    budget.max_bytes = 512;
    auto bounded = renderer.frame(buffer);
    bounded.clear({0});
    assert(voxel::draw_world(bounded, *projector, world, camera, budget).exhausted);
    assert(bounded.bytes_used() <= budget.max_bytes);
    assert(bounded.submit());
    // A nearby wall covers distant geometry. Verify identical raster pixels
    // and depths with the host's actual scanline kernel.
    auto staging=world.load_staging();
    std::fill(staging.begin(),staging.end(),std::byte{});
    world.finish_load(true);
    for(int x=22;x<30;++x)for(int y=0;y<16;++y)
        world.set(x,y,26,voxel::kStone);
    for(int x=12;x<38;x+=2)for(int y=0;y<20;y+=2)
        world.set(x,y,34,voxel::kGrass);
    const voxel::Camera wall_view{26.f,5.f,24.5f,0,0};
    budget.max_bytes=44000;
    budget.cheap_paths=false;
    static decltype(pixels) old_pixels,old_depth;
    for(bool occlusion:{false,true}){
        budget.occlusion=occlusion;
        auto frame=renderer.frame(buffer);
        frame.clear({0x1234});
        const auto stats=voxel::draw_world(frame,*projector,world,wall_view,budget);
        assert(!stats.exhausted&&frame.submit());
        pxa_raster_draw_list_view_t view{};
        assert(pxa_raster_validate_draw_list(commands.data(),command_size,&target,&resources,&view)==PXA_STATUS_OK);
        pxa_raster_execute_draw_list(commands.data(),&view,&target,&resources,nullptr);
        if(occlusion){assert(stats.occluded_faces>0&&pixels==old_pixels&&depth==old_depth);}
        else{old_pixels=pixels;old_depth=depth;}
    }
    // Creature geometry is encoded and depth tested through the same Host.
    static std::array<std::uint8_t,128*128> skin;
    auto file=std::fopen((std::filesystem::path(__FILE__).parent_path()/"../resources/survival-atlas.index8").c_str(),"rb");
    assert(file&&std::fread(skin.data(),1,skin.size(),file)==skin.size());std::fclose(file);
    auto animal_resources=resources;
    animal_resources.textures[voxel::kSurvivalAtlas]={skin.data(),128,128};
    std::array<std::uint16_t,16*256> skin_palette;
    for(int n=0;n<int(skin_palette.size());++n)skin_palette[n]=n%256;
    animal_resources.palette=skin_palette.data();
    auto mobs=renderer.frame(buffer);
    mobs.clear({0});
    const std::array animals{voxel::Creature{.x=26,.y=4.55f,.z=30,.health=2}};
    voxel::draw_creatures(mobs,*projector,wall_view,animals,budget,44000);
    assert(mobs.bytes_used()>40&&mobs.submit());
    pxa_raster_draw_list_view_t animal_view{};
    assert(pxa_raster_validate_draw_list(commands.data(),command_size,&target,&animal_resources,&animal_view)==PXA_STATUS_OK);
    pxa_raster_execute_draw_list(commands.data(),&animal_view,&target,&animal_resources,nullptr);
    assert(animal_view.uses_depth&&std::any_of(pixels.begin(),pixels.end(),[](auto c){return c!=0;}));
    // Read the shipped palette so this also covers palette layout and the GPU command flags.
    static std::array<std::uint16_t,(voxel::kHurtPaletteRow+4)*256> game_palette;
    auto palette_file=std::fopen((std::filesystem::path(__FILE__).parent_path()/"../assets/palette-world.pxr").c_str(),"rb");
    assert(palette_file&&std::fseek(palette_file,32,SEEK_SET)==0);
    assert(std::fread(game_palette.data(),sizeof(std::uint16_t),game_palette.size(),palette_file)==game_palette.size());std::fclose(palette_file);
    animal_resources.palette=game_palette.data();animal_resources.palette_light_levels=voxel::kHurtPaletteRow+4;
    auto injured=animals;
    for(int remaining:{2,0}){
        injured[0].health=remaining;injured[0].flash=.18f;
        auto hit_frame=renderer.frame(buffer);hit_frame.clear({0});
        voxel::draw_creatures(hit_frame,*projector,wall_view,injured,budget,44000);
        assert(hit_frame.submit()&&pxa_raster_validate_draw_list(commands.data(),command_size,&target,&animal_resources,&animal_view)==PXA_STATUS_OK);
        pxa_raster_execute_draw_list(commands.data(),&animal_view,&target,&animal_resources,nullptr);
        assert(std::count_if(pixels.begin(),pixels.end(),[](unsigned c){return (c>>11)>((c>>5)&63)/2+8;})>50);
    }
    // A grazing view of a trunk beside a raised patch of grass. The old
    // integer reciprocal step lets the grass win pixels inside the trunk.
    auto tree_staging=world.load_staging();
    std::fill(tree_staging.begin(),tree_staging.end(),std::byte{});
    world.finish_load(true);
    for(int y=10;y<14;++y)world.set(35,y,41,voxel::kWood);
    world.set(35,9,41,voxel::kGrass);
    world.set(35,9,42,voxel::kGrass);
    world.set(36,9,42,voxel::kGrass);
    world.set(34,9,41,voxel::kSand);
    constexpr unsigned tree_width=480,tree_height=600;
    static std::array<std::uint16_t,tree_width*tree_height> tree_pixels,tree_depth;
    auto tree_target=target;
    tree_target.pixels=tree_pixels.data();tree_target.depth_pixels=tree_depth.data();
    tree_target.width=tree_target.stride_pixels=tree_target.depth_stride_pixels=tree_width;
    tree_target.height=tree_height;
    auto tree_projection=pxa::game3d::Projector::create(tree_width,tree_height,1.15f,.25f,18.f);
    assert(tree_projection);
    auto tree_budget=budget;
    tree_budget.width=tree_width;tree_budget.height=tree_height;
    tree_budget.focal=tree_projection->focal_length();tree_budget.max_distance=18.f;
    constexpr voxel::Camera tree_camera{33.199951f,10.555783f,37.021328f,.156f,-.186667f};
    const std::array<std::uint8_t,4> grass_tex{1,1,1,1},wood_tex{2,2,2,2};
    auto tree_resources=resources;
    for(int level=0;level<16;++level)palette[level*256+2]=0x7800;
    for(int face=0;face<3;++face){
        tree_resources.textures[voxel::block_info(voxel::kWood).texture[face]]={wood_tex.data(),2,2};
        tree_resources.textures[voxel::block_info(voxel::kGrass).texture[face]]={grass_tex.data(),2,2};
    }
    for(bool precise:{false,true}){
        tree_budget.precise_depth=precise;
        auto frame=renderer.frame(buffer);
        frame.clear({0x001f});
        assert(voxel::draw_world(frame,*tree_projection,world,tree_camera,tree_budget).faces_drawn>0);
        assert(frame.submit());
        pxa_raster_draw_list_view_t view{};
        assert(pxa_raster_validate_draw_list(commands.data(),command_size,&tree_target,&tree_resources,&view)==PXA_STATUS_OK);
        pxa_raster_execute_draw_list(commands.data(),&view,&tree_target,&tree_resources,nullptr);
        assert(tree_pixels[437*tree_width+349]==(precise?0x7800:0x07e0));
    }
    // At oblique angles a merged wall contains many repeats, so a small
    // scanline-depth error turns into a visible shift. Sample its actual
    // texture coordinates against independent world-space ray intersections.
    constexpr unsigned wide=854,tall=480;
    static std::array<std::uint16_t,wide*tall> wall_pixels,wall_depth;
    auto wall_target=target;
    wall_target.pixels=wall_pixels.data();wall_target.depth_pixels=wall_depth.data();
    wall_target.width=wall_target.stride_pixels=wall_target.depth_stride_pixels=wide;
    wall_target.height=tall;
    auto wall_projection=pxa::game3d::Projector::create(wide,tall,1.024f,.25f,26);
    assert(wall_projection);
    auto wall_budget=budget;
    wall_budget.width=wide;wall_budget.height=tall;
    wall_budget.focal=wall_projection->focal_length();wall_budget.max_distance=26;
    wall_budget.cheap_paths=false;wall_budget.precise_depth=true;
    auto wall_resources=resources;
    std::array<std::uint8_t,256> coordinates;
    std::array<std::uint16_t,16*256> coordinate_palette;
    for(unsigned texel=0;texel<coordinates.size();++texel){
        coordinates[texel]=texel;
        for(unsigned row=0;row<16;++row)coordinate_palette[row*256+texel]=texel+1;
    }
    wall_resources.palette=coordinate_palette.data();
    for(auto& slot:wall_resources.textures)slot={coordinates.data(),16,16};
    const auto wrapped_delta=[](int a,int b){const auto d=std::abs(a-b);return std::min(d,16-d);};
    for(bool floor:{false,true}){
        auto staging=world.load_staging();
        std::fill(staging.begin(),staging.end(),std::byte{});
        world.finish_load(true);
        for(int x=24;x<40;++x)for(int j=0;j<16;++j){
            // Unequal greedy runs meet at T-junctions and chunk boundaries.
            const auto material=(x<32 && j%5<2)?voxel::kDirt:voxel::kStone;
            if(floor)world.set(x,7,24+j,material);
            else world.set(x,8+j,32,material);
        }
        wall_budget.cheap_paths=floor;
        wall_budget.solid_extent_q4=0;
        const std::array<voxel::Camera,2> views=floor?
            std::array{voxel::Camera{30.11f,8.45f,31.17f,.65f,.70f},voxel::Camera{30.11f,11.1f,31.17f,.51f,.95f}}:
            std::array{voxel::Camera{30.11f,14.17f,31.14f,.89f,.40f},voxel::Camera{30.11f,14.17f,14.f,.51f,.22f}};
        for(const auto& view_camera:views){
            auto frame=renderer.frame(buffer);
            frame.clear({0});
            const auto stats=voxel::draw_world(frame,*wall_projection,world,view_camera,wall_budget);
            assert(!stats.exhausted&&stats.faces_drawn&&frame.submit());
            pxa_raster_draw_list_view_t view{};
            assert(pxa_raster_validate_draw_list(commands.data(),command_size,&wall_target,&wall_resources,&view)==PXA_STATUS_OK);
            pxa_raster_execute_draw_list(commands.data(),&view,&wall_target,&wall_resources,nullptr);
            const auto basis=pxa::game3d::CameraBasis::from_pose({},view_camera.yaw,view_camera.pitch);
            unsigned sampled=0,large_error=0,holes=0;
            for(unsigned y=2;y<tall-2;++y)for(unsigned x=2;x<wide-2;++x){
                const float dx=(x+.5f-wide*.5f)/wall_budget.focal,dy=(y+.5f-tall*.5f)/wall_budget.focal;
                const auto along=[&](auto axis){return axis.x*dx+axis.y*dy+axis.z;};
                const float ray=along(basis.axes[floor?1:2]);
                if(std::abs(ray)<1e-5f)continue;
                const float z=(floor?8-view_camera.y:32-view_camera.z)/ray;
                const float wx=view_camera.x+z*along(basis.axes[0]);
                const float other=floor?view_camera.z+z*along(basis.axes[2]):view_camera.y+z*along(basis.axes[1]);
                const float low=floor?24.f:8.f;
                if(z<=.255f||z>=25.995f||wx<24.01f||wx>39.99f||other<low+.01f||other>low+15.99f)continue;
                holes+=wall_pixels[y*wide+x]==0;
                if(x%3||y%3)continue;
                const float u=16*wx,v=-16*other;
                if(std::abs(u-std::round(u))<.07f||std::abs(v-std::round(v))<.07f)continue;
                ++sampled;
                const auto pixel=wall_pixels[y*wide+x];
                assert(pixel);
                const auto error=std::max(wrapped_delta((pixel-1)&15,int(std::floor(u))&15),
                                          wrapped_delta((pixel-1)>>4,int(std::floor(v))&15));
                large_error+=error>2;
            }
            std::fprintf(stderr,"Surface coverage floor=%d yaw=%.2f holes=%u\n",floor,view_camera.yaw,holes);
            assert(holes==0 && sampled>9000 && large_error*1000<sampled);
        }
    }
    // One isolated cube viewed along all six face normals catches rotated,
    // flipped and shifted UVs. Compare encoded corners against the independent
    // scalar camera transform, allowing only one fixed-point rounding unit.
    for (int x=0; x<voxel::kWorldX; ++x)
        for (int y=0; y<voxel::kWorldY; ++y)
            for (int z=0; z<voxel::kWorldZ; ++z) world.set(x,y,z,voxel::kAir);
    world.set(32,12,32,voxel::kStone);
    const std::array<voxel::Camera, 6> views{{
        {32.5f,20,32.5f,0,1.570796327f},
        {40,12.5f,32.5f,-1.570796327f,0},
        {32.5f,12.5f,25,0,0},
        {32.5f,6,32.5f,0,-1.570796327f},
        {25,12.5f,32.5f,1.570796327f,0},
        {32.5f,12.5f,40,3.141592654f,0}}};
    const float corners[6][4][3] = {
        {{32,13,32},{33,13,32},{33,13,33},{32,13,33}},
        {{33,12,32},{33,12,33},{33,13,33},{33,13,32}},
        {{32,12,32},{33,12,32},{33,13,32},{32,13,32}},
        {{32,12,32},{33,12,32},{33,12,33},{32,12,33}},
        {{32,12,32},{32,12,33},{32,13,33},{32,13,32}},
        {{32,12,33},{33,12,33},{33,13,33},{32,13,33}}};
    budget.max_bytes = 44000;
    budget.cheap_paths = false;
    for (unsigned face = 0; face < 6; ++face) {
        std::array<pxa::game3d::MeshVertex, 4> source{};
                for (unsigned corner = 0; corner < 4; ++corner) {
            const auto& p = corners[face][corner];
            views[face].to_camera(p[0],p[1],p[2],source[corner].position);
            source[corner].u = corner == 1 || corner == 2 ? 16 : 0;
            source[corner].v = corner >= 2 ? 0 : 16;
        }
        std::array<pxa::game::Vertex, 10> expected{};
        const auto count = projector->project_polygon(source,expected);
        assert(count && *count == 4);
        const auto before = allocations;
        auto cube = renderer.frame(buffer);
        cube.clear({0});
        const auto stats = voxel::draw_world(cube,*projector,world,views[face],budget);
        assert(stats.faces_drawn == 1 && cube.submit());
#if VOXEL_PROFILE
        const auto previous_size=command_size;
        auto previous=commands;
        auto staged=renderer.frame(buffer);
        staged.clear({0});
        budget.staging=buffer.bytes().subspan(staged.bytes_used());
        const auto staged_stats=voxel::draw_world(staged,*projector,world,views[face],budget);
        assert(staged_stats.faces_drawn==stats.faces_drawn && staged.submit());
        budget.staging={};
        assert(command_size==previous_size);
        // Frame ids necessarily differ; every command and all other header
        // bytes must match the ordinary path's validated packet exactly.
        for(std::size_t i=0;i<command_size;++i)
            if(i<20 || i>=28) assert(commands[i]==previous[i]);
#endif
        assert(allocations == before && command_size == 32 + 8 + 56);
        const auto* record = reinterpret_cast<const std::byte*>(commands.data()) + 40;
        assert(record[0] == std::byte{3});
        const auto slot=voxel::block_info(voxel::kStone).texture[face==0?voxel::kFaceTop:face==3?voxel::kFaceBottom:voxel::kFaceSide];
        assert(record[4] == std::byte(slot));
        for (unsigned corner = 0; corner < 4; ++corner) {
            const auto* encoded = record + 8 + corner * 12;
            const auto& v = expected[corner];
            assert(std::abs(int(std::int16_t(pxa::wire::get16(encoded))) - v.x_q4) <= 1);
            assert(std::abs(int(std::int16_t(pxa::wire::get16(encoded+2))) - v.y_q4) <= 1);
            assert(std::int16_t(pxa::wire::get16(encoded+4)) == v.u_q4);
            assert(std::int16_t(pxa::wire::get16(encoded+6)) == v.v_q4);
            assert(std::abs(int(pxa::wire::get16(encoded+10)) - v.depth_q8) <= 1);
        }
    }
    // This chunk centre lies outside the old radial reach, while its nearest
    // corner intersects the 24-block far plane. It must remain visible.
    world.set(32,12,32,voxel::kAir);
    world.set(40,8,32,voxel::kWood);
    auto corner_projector=pxa::game3d::Projector::create(296,240,1.221451928f,0.25f,24);
    assert(corner_projector);
    const voxel::Camera corner_camera{18.5f,9.6f,18.5f,0.7f,-0.15f};
    // This particular centre demonstrates the old eight-block-chunk bug.
    // Sixteen-block chunks have a different centre/radial bound, but must
    // still render the same in-frustum corner below.
    if constexpr(voxel::kChunkSize==8)
        assert(25.5f*25.5f+2.4f*2.4f+17.5f*17.5f>
               (24+voxel::kChunkSize*.87f)*(24+voxel::kChunkSize*.87f));
    budget.focal=corner_projector->focal_length();
    budget.max_distance=24;
    auto corner_frame=renderer.frame(buffer);
    corner_frame.clear({0x001f});
    const auto corner_stats=voxel::draw_world(corner_frame,*corner_projector,world,corner_camera,budget);
    assert(corner_stats.faces_drawn>0 && corner_frame.submit());
    assert(pxa_raster_validate_draw_list(commands.data(),command_size,&target,&resources,&effects_view)==PXA_STATUS_OK);
    pxa_raster_execute_draw_list(commands.data(),&effects_view,&target,&resources,nullptr);
    assert(std::any_of(depth.begin(),depth.end(),[](auto z){return z!=0;}));
    world.set(40,8,32,voxel::kAir);
    world.set(56,11,48,voxel::kWood);
    auto beyond=renderer.frame(buffer);
    beyond.clear({0x001f});
    assert(voxel::draw_world(beyond,*corner_projector,world,corner_camera,budget).faces_drawn==0);
    assert(beyond.submit() && command_size==40);
    std::printf("Voxel render: affine=%u solid=%u; same faces, frustum corners, zero frame allocations OK\n", affine, solid);
}
