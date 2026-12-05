#include "pxa_control_capture.h"
#include "../main.cpp"
#include <cassert>
#include <cstdio>
#include <pxa/raster.h>
static std::array<std::uint16_t,296*240> pixels{},depth{};
static std::array<std::uint16_t,133*256> palette{};
static std::array<std::uint8_t,256*256> texture{};
static std::array<std::uint8_t,216*176> damage_atlas{};
static bool use_damage_atlas=false,check_font_slots=false;
static bool pending_frame = false;
static unsigned draw_submissions = 0;
static std::array<std::uint8_t,49152> last_draw{};
static unsigned last_draw_size=0;
extern "C" std::int32_t pxa_test_control(const std::uint8_t*,std::uint32_t){return 0;}
extern "C" std::int32_t pxa_io(std::uint64_t handle,std::uint32_t opcode,std::uint8_t* data,std::uint32_t size){
    assert(handle==77);
    if (opcode==0x102) {
        assert(size==104);std::fill_n(data,size,0);
        pxa::wire::put64(reinterpret_cast<std::byte*>(data),1);
        pxa::wire::put64(reinterpret_cast<std::byte*>(data)+88,pending_frame?0:1);
        return size;
    }
    assert(opcode==0x101);++draw_submissions;
    assert(size<=last_draw.size());std::copy_n(data,size,last_draw.data());last_draw_size=size;
    pxa_raster_target_t target{};target.pixels=pixels.data();target.depth_pixels=depth.data();
    target.width=target.stride_pixels=target.depth_stride_pixels=296;target.height=240;target.scratch_mode=PXA_RASTER_SCRATCH_DEPTH16;
    pxa_raster_resources_t resources{};resources.capabilities=PXA_RASTER_CAP_KNOWN_MASK;
    resources.palette=palette.data();resources.palette_light_levels=palette.size()/256;
    for(auto& slot:resources.textures)slot={texture.data(),256,256};
    if(check_font_slots){
        resources.textures[voxel::kDenseLeavesSlot]={texture.data(),16,16};
        resources.textures[kHudTexture]={texture.data(),216,248};
    }
    if(use_damage_atlas)resources.textures[kHudTexture]={damage_atlas.data(),216,176};
    pxa_raster_draw_list_view_t view{};
    assert(pxa_raster_validate_draw_list(data,size,&target,&resources,&view)==PXA_STATUS_OK);
    pxa_raster_execute_draw_list(data,&view,&target,&resources,nullptr);
    return size;
}
int main(int argc,char** argv){
    using enum voxel::Screen;
    static VoxelCraft app;app.apply_display({});assert(app.screen==title);assert(!app.settings.flight&&!app.settings.invert_y&&app.settings.auto_jump);
    assert(app.save_slot(0).valid()); // Save readback must fit the SDK task slot.
    pxa::WindowMetrics fullscreen;
    fullscreen.pixel_width=800;fullscreen.pixel_height=480;
    fullscreen.logical_width=800;fullscreen.logical_height=480;
    fullscreen.system_bar_insets={16,24,0,28};
    app.on_window_changed(fullscreen);
    assert(app.controls.width()==800&&app.controls.height()==480);
    assert(app.controls.bag.y+app.controls.bag.h<=452);
    assert(app.controls.menu.y>=24);
    pxa::WindowMetrics portrait;
    portrait.pixel_width=portrait.logical_width=296;
    portrait.pixel_height=portrait.logical_height=240;
    portrait.revision=2;
    app.on_window_changed(portrait);
    app.on_window_changed(fullscreen); // Late portrait/landscape events cannot restore old geometry.
    assert(app.controls.width()==296&&app.controls.height()==240&&app.controls.menu.y<24);
    app.new_game();assert(app.screen==voxel::Screen::game&&app.session_ready);
    auto pose=app.camera;auto old=app.world.at(10,2,10);app.show(pause);
    pxa::Context ctx;app.velocity_y=7;app.move_forward=1;
    app.on_update(ctx,16000);assert(app.camera.x==pose.x&&app.camera.y==pose.y&&app.velocity_y==7);
    app.menu_action(voxel::UiAction::title);assert(app.screen==confirm_title);
    app.menu_action(voxel::UiAction::back);assert(app.screen==pause);
    app.menu_action(voxel::UiAction::settings);assert(app.screen==settings_page);
    app.menu_action(voxel::UiAction::fly);assert(app.flying);app.menu_action(voxel::UiAction::fly);assert(!app.flying);
    app.menu_action(voxel::UiAction::auto_jump);assert(!app.settings.auto_jump);app.menu_action(voxel::UiAction::auto_jump);assert(app.settings.auto_jump);
    app.show(voxel::Screen::game);app.on_ground=false;
    pxa::ui::CanvasPointer p;p.phase=0;p.pointer_id=1;p.x=app.controls.actions[2].cx();p.y=app.controls.actions[2].cy();
    app.velocity_y=0;app.on_pointer(p);assert(app.velocity_y==0);
    p.phase=pxa::ui::pointer_phase_up;app.on_pointer(p);p.phase=pxa::ui::pointer_phase_down; // no mid-air jumps
    app.on_ground=true;app.on_pointer(p);assert(app.velocity_y>7);
    p.x=app.controls.menu.cx();p.y=app.controls.menu.cy();app.on_pointer(p);assert(app.screen==pause);
    assert(!app.stick_active&&!app.look_active&&!app.mining);
    app.show(voxel::Screen::game);p.x=app.controls.bag.cx();p.y=app.controls.bag.cy();app.on_pointer(p);assert(app.screen==inventory);
    assert(app.inventory.count(voxel::kTable)==0);
    app.inventory.slots[9]={voxel::kTable,3};
    app.menu_action(voxel::UiAction::item,9);app.menu_action(voxel::UiAction::item,2);
    assert(app.selected_block()==voxel::kTable&&app.inventory.slots[2].count==3&&!app.inventory.slots[9].count);
    app.inventory.slots[9]={voxel::kWood,2};
    app.menu_action(voxel::UiAction::item,9);app.menu_action(voxel::UiAction::craft_cell,4);
    assert(app.crafting.result(app.inventory,2)==voxel::ItemStack(voxel::kPlank,4));
    app.menu_action(voxel::UiAction::item,2); // switching ingredient must not transfer reserved stacks
    assert(app.inventory.slots[9]==voxel::ItemStack(voxel::kWood,2)&&app.crafting.sources[4]==9);
    app.menu_action(voxel::UiAction::back);
    assert(app.inventory.count(voxel::kWood)==2&&app.crafting.sources[4]==-1); // close never loses materials
    pxa::ui::DisplayMetrics dense;dense.width=dense.height=412;dense.density_q16=131072;
    app.apply_display(dense);app.show(game);
    p.x=app.controls.menu.cx()/2;p.y=app.controls.menu.cy()/2;app.on_pointer(p);assert(app.screen==pause);
    app.apply_display({});
    voxel::SaveState state;state.camera=pose;state.generation=3;state.inventory=app.inventory;state.blocks_hash=voxel::checksum(app.world.saved_blocks());
    auto header=voxel::encode_save(state);auto decoded=voxel::decode_save(header);assert(decoded&&decoded->generation==3&&decoded->quick[2]==voxel::kTable);
    auto saved_items=std::as_bytes(std::span{state.inventory.slots});
    assert(voxel::decode_inventory(*decoded,saved_items)&&decoded->inventory==app.inventory);
    auto corrupt_items=state.inventory;corrupt_items.slots[2].count^=1;
    assert(!voxel::decode_inventory(*decoded,std::as_bytes(std::span{corrupt_items.slots})));
    // v2 two-byte stacks migrate without changing quantities or inventing wear.
    std::array<std::byte,voxel::kInventorySlots*2> v2items{};
    for(int i=0;i<voxel::kInventorySlots;++i){v2items[i*2]=std::byte(state.inventory.slots[i].block);v2items[i*2+1]=std::byte(state.inventory.slots[i].count);}
    auto v2header=header;pxa::wire::put16(v2header.data()+4,2);pxa::wire::put16(v2header.data()+66,v2items.size());
    pxa::wire::put32(v2header.data()+62,voxel::checksum(v2items));pxa::wire::put32(v2header.data()+76,voxel::checksum(std::span{v2header}.first(76)));
    auto v2=voxel::decode_save(v2header);assert(v2&&voxel::decode_inventory(*v2,v2items)&&v2->inventory==state.inventory);
    auto tools=state;tools.inventory.slots[0]={voxel::kStonePickaxe,1,93};
    auto saved_tool=voxel::decode_save(voxel::encode_save(tools));assert(saved_tool&&voxel::decode_inventory(*saved_tool,std::as_bytes(std::span{tools.inventory.slots}))&&saved_tool->inventory.slots[0].wear==93);
    for(const bool rich:{false,true}){
        auto stream=state;stream.streaming=true;stream.rich_terrain=rich;stream.terrain_bytes=8;
        stream.inventory.slots[0]={voxel::kShears,1,17};stream.inventory.slots[3]={voxel::kSoup,3};
        auto restored=voxel::decode_save(voxel::encode_save(stream));
        assert(restored&&restored->streaming&&restored->rich_terrain==rich);
        assert(voxel::decode_inventory(*restored,std::as_bytes(std::span{stream.inventory.slots}))&&restored->inventory==stream.inventory);
    }
    auto legacy=header;pxa::wire::put16(legacy.data()+4,1);
    for(int i=0;i<voxel::kHeaderQuickCount;++i)legacy[52+i]=std::byte(voxel::kDirt);
    pxa::wire::put32(legacy.data()+76,voxel::checksum(std::span{legacy}.first(76)));
    auto migrated=voxel::decode_save(legacy);assert(migrated&&migrated->legacy&&migrated->inventory.count(voxel::kDirt)==8);
    auto outside=state;outside.camera={-2.f,256.f,70.f,0.f,0.f};outside.flying=true;
    auto recovered=voxel::decode_save(voxel::encode_save(outside));assert(recovered&&recovered->camera.y==256.f&&recovered->camera.z==70.f);
    outside.camera.x=2097152.f;assert(!voxel::decode_save(voxel::encode_save(outside)));
    for(std::size_t i=0;i<header.size();++i){auto broken=header;broken[i]^=std::byte{1};assert(!voxel::decode_save(broken));}
    auto staged=app.world.load_staging();std::fill(staged.begin(),staged.end(),std::byte{voxel::kGrass});
    app.world.finish_load(false);assert(app.world.at(10,2,10)==old);
    staged=app.world.load_staging();std::fill(staged.begin(),staged.end(),std::byte{voxel::kAir});staged[10]=std::byte{voxel::kTable};
    assert(voxel::valid_saved_blocks(staged));app.world.finish_load(true);assert(app.world.at(10,0,0)==voxel::kTable);
    const auto& rebuilt=app.world.chunk_mesh(10/voxel::kChunkSize,0,0);assert(rebuilt.count==6); // caches reset after staging
    pxa::Transport transport;transport.phase(pxa::Phase::event);
    pxa::game::RenderInfo info;info.capabilities=PXA_RASTER_CAP_KNOWN_MASK;info.render_width=296;info.render_height=240;info.max_textures=48;info.max_draw_bytes=49152;
    pxa::game::Renderer renderer(transport,77,info);
    // A HUD is an ordered overlay. Its optimized scanlines must preserve
    // cutouts and palette rows while leaving world depth values untouched.
    // The two fixed-point interpolators can resolve exact texel boundaries
    // differently; the synthetic gradient bounds this to adjacent samples.
    for(int i=0;i<voxel::kQuickCount;++i)app.inventory.slots[i]={voxel::kDirt,64};
    for(unsigned y=0;y<256;++y)for(unsigned x=0;x<256;++x)
        texture[y*256+x]=((x/3+y/5)%3==0)?0:std::uint8_t(1+(x+y)%15);
    for(unsigned i=0;i<palette.size();++i)palette[i]=std::uint16_t(i*127);
    std::fill(pixels.begin(),pixels.end(),0x1234);
    std::fill(depth.begin(),depth.end(),0x4321);
    auto hud_frame=renderer.frame(app.commands);app.draw_hud(hud_frame,296,240);
    assert(hud_frame.submit());
    assert(std::all_of(depth.begin(),depth.end(),[](auto v){return v==0x4321;}));
    static auto scanline_pixels=pixels;
    unsigned control_batches=0;
    for(unsigned at=PXA_RASTER_DRAW_HEADER_BYTES;at<last_draw_size;at+=pxa::wire::get16(reinterpret_cast<const std::byte*>(last_draw.data()+at+2))){
        if(last_draw[at]==PXA_RASTER_RECORD_TEXTURED_QUAD)
            last_draw[at+1]=(last_draw[at+1]&~PXA_RASTER_QUAD_PAINTER)|PXA_RASTER_QUAD_LIT_PALETTE;
        if(last_draw[at]==PXA_RASTER_RECORD_SPRITE_BATCH&&last_draw[at+4]==kHudTexture){
            ++control_batches;
            assert(pxa::wire::get16(reinterpret_cast<const std::byte*>(last_draw.data()+at+8))==23); // Direct touch only needs jump, leaving the terrain visible.
        }
    }
    assert(control_batches==1);
    std::fill(pixels.begin(),pixels.end(),0x1234);
    pxa_raster_target_t hud_target{};hud_target.pixels=pixels.data();hud_target.depth_pixels=depth.data();
    hud_target.width=hud_target.stride_pixels=hud_target.depth_stride_pixels=296;hud_target.height=240;hud_target.scratch_mode=PXA_RASTER_SCRATCH_DEPTH16;
    pxa_raster_resources_t hud_resources{};hud_resources.capabilities=PXA_RASTER_CAP_KNOWN_MASK;hud_resources.palette=palette.data();hud_resources.palette_light_levels=palette.size()/256;
    for(auto& slot:hud_resources.textures)slot={texture.data(),256,256};
    pxa_raster_draw_list_view_t hud_view{};
    assert(pxa_raster_validate_draw_list(last_draw.data(),last_draw_size,&hud_target,&hud_resources,&hud_view)==PXA_STATUS_OK);
    pxa_raster_execute_draw_list(last_draw.data(),&hud_view,&hud_target,&hud_resources,nullptr);
    unsigned changed=0;
    for(unsigned i=0;i<pixels.size();++i)if(pixels[i]!=scanline_pixels[i]){
        assert(pixels[i]!=0x1234&&scanline_pixels[i]!=0x1234); // Same coverage/cutouts.
        const int difference=std::abs(int(pixels[i])-int(scanline_pixels[i]));
        assert(difference==127||difference==14*127); // Adjacent texels, including wrap.
        ++changed;
    }
    assert(changed<=64); // <0.1% of the viewport; catches broad UV/palette shifts.
    std::printf("HUD: depth untouched; %u adjacent-texel tie differences from legacy\n",changed);
    assert(voxel::select_font_size(1.f)==10&&voxel::select_font_size(1.4f)==14&&voxel::select_font_size(1.5f)==18&&voxel::select_font_size(2.f)==18);
    check_font_slots=true;
    const auto previous_font=app.font_size;
    app.font_size=18;
    for(auto page:{pad_page,pad_move,pad_buttons,pad_capture}){
        app.show(page);app.draw_menu(renderer);assert(!app.ui_dirty&&app.menu_hit_count);
    }
    app.font_size=previous_font;check_font_slots=false;
    for(auto page:{title,new_mode,pause,settings_page,graphics_page,load_slots,save_slots,inventory,workbench,confirm_title,confirm_overwrite}){
        app.show(page);app.draw_menu(renderer);assert(!app.ui_dirty);
        assert(pixels[120*296+148]!=0); // cleared visible frame
        assert(app.menu_hit_count<=app.menu_hits.size());
        // The complete panel, including its header and bottom padding, sits
        // on the same centerline as its controls. Inspect the raster output.
        int left=296,right=-1,top=240,bottom=-1;
        for(int y=0;y<240;++y)for(int x=0;x<296;++x){
            if(pixels[y*296+x]==0x08e3)continue;
            left=std::min(left,x);right=std::max(right,x);
            top=std::min(top,y);bottom=std::max(bottom,y);
        }
        assert(std::abs(left+right-295)<=1&&std::abs(top+bottom-239)<=1);
        if(page==confirm_title||page==confirm_overwrite)
            assert(app.menu_hits[app.menu_focus].action==voxel::UiAction::back);
        if(page==inventory||page==workbench)for(unsigned i=0;i<app.menu_hit_count;++i){
            voxel::Rect r=app.menu_hits[i].rect;auto [l,right]=app.controls.horizontal(r.y,r.h);
            assert(r.x>=l&&r.x+r.w<=right&&r.y>=int(app.display.safe.top)&&r.y+r.h<=int(app.display.height-app.display.safe.bottom));
        }
    }
    std::printf("Session storage %zu B; inventory %zu B; crafting %zu B; hit table %zu B\n",sizeof(VoxelCraft),sizeof(app.inventory),sizeof(app.crafting),sizeof(app.menu_hits));
    for(auto& stack:app.inventory.slots)stack={voxel::kStonePickaxe,1,132};
    for(auto page:{inventory,workbench}){app.show(page);app.draw_menu(renderer);assert(last_draw_size<PXA_RASTER_MAX_DRAW_BYTES);}
    app.renderer.emplace(transport,77,info);
    auto projection=pxa::game3d::Projector::create(296,240,1.15f,.25f,64.f);
    assert(projection);app.projector=*projection;app.settings.auto_distance=false;
    // An offscreen sun still leaves a valid packet with the sky background.
    const auto saved_camera=app.camera;
    app.camera.yaw=-.55f;
    auto sky=renderer.frame(app.commands);
    app.draw_sky(sky,296,240,0);
    assert(sky.submit());
    app.sky_texture_available=true;app.settings.effects=true;
    for(unsigned darkness:{0u,3u,6u}){
        const auto phase=voxel::sky_phase(darkness);
        for(float pitch:{-1.35f,1.35f}){
            app.camera.pitch=pitch;
            auto frame=renderer.frame(app.commands);
            app.draw_sky(frame,296,240,darkness);
            assert(frame.submit());
            const auto base=pitch<0?voxel::kZenithColors[phase]:voxel::kFogColors[phase];
            assert(last_draw[PXA_RASTER_DRAW_HEADER_BYTES]==PXA_RASTER_RECORD_CLEAR_RGB565);
            assert(pxa::wire::get16(reinterpret_cast<const std::byte*>(last_draw.data()+PXA_RASTER_DRAW_HEADER_BYTES+4))==base);
            assert(std::count(pixels.begin(),pixels.end(),base)>pixels.size()/2);
        }
    }
    app.sky_texture_available=false;
    app.camera=saved_camera;
    // Frame ticks may interleave with asynchronous texture/font loading.
    // Keep the pending first menu until every resource is ready, so its hit
    // table cannot get stuck empty after an early disabled redraw.
    app.show(title);app.initializing=true;
    const auto startup_submissions=draw_submissions;
    app.on_frame(ctx,{60000,16000,16000,1});
    assert(draw_submissions==startup_submissions&&app.ui_dirty&&app.menu_hit_count==0);
    app.initializing=false;
    app.on_frame(ctx,{76000,16000,16000,1});
    assert(draw_submissions==startup_submissions+1&&!app.ui_dirty&&app.menu_hit_count==3);
    app.show(game);app.hud_window_us=0;
    const auto before=draw_submissions;
    pending_frame=true;app.on_frame(ctx,{100000,16000,16000,1});
    assert(draw_submissions==before&&app.frames==0);
    pending_frame=false;app.on_frame(ctx,{116000,16000,16000,1});
    assert(draw_submissions==before+1&&app.frames==1);
    pending_frame=true;app.on_frame(ctx,{132000,16000,16000,1});
    assert(draw_submissions==before+1&&app.frames==1);
    pending_frame=false;app.on_frame(ctx,{148000,16000,16000,1});
    assert(draw_submissions==before+1); // Nothing changed while the last image was visible.
    app.world.set(0,23,0,voxel::kStone);
    app.on_frame(ctx,{164000,16000,16000,1});
    assert(app.frames==2&&app.hud_window_us==64000); // Includes the skipped interval.
    app.renderer.reset();
    assert(argc==2);
    auto* atlas=std::fopen(argv[1],"rb");assert(atlas);
    assert(std::fread(damage_atlas.data(),1,damage_atlas.size(),atlas)==damage_atlas.size());std::fclose(atlas);
    // A unique test colour identifies actual crack texels against the test terrain.
    for(auto& texel:damage_atlas)if(texel)texel=230;
    palette[230]=0x2104;use_damage_atlas=true;
    // Mining cracks share world depth. A nearer wall blocks them completely,
    // and cutout targets keep their holes without an opaque crack decal.
    app.inventory={};
    auto empty_world=app.world.load_staging();std::fill(empty_world.begin(),empty_world.end(),std::byte{});app.world.finish_load(true);
    app.camera={20.5f,1.f,20.5f,0,0};app.world.set(20,2,22,voxel::kStone);
    auto eye=app.camera;eye.y+=kEyeHeight;
    app.mining=true;const auto hit=app.target();assert(hit.hit);
    assert(!app.digging.advance(hit,voxel::kStone,1.6f));
    auto occluded=renderer.frame(app.commands);occluded.clear({0x1234});
    std::array<pxa::game::Vertex,4> foreground{{
        {.x_q4=0,.y_q4=0,.depth_q8=128},{.x_q4=296*16,.y_q4=0,.depth_q8=128},
        {.x_q4=296*16,.y_q4=240*16,.depth_q8=128},{.x_q4=0,.y_q4=240*16,.depth_q8=128}}};
    occluded.solid_depth_quad(foreground,{0x1234});app.draw_mining_cracks(occluded,eye,hit);assert(occluded.submit());
    assert(std::all_of(pixels.begin(),pixels.end(),[](auto pixel){return pixel==0x1234;}));
    auto visible=renderer.frame(app.commands);visible.clear({0x1234});app.draw_mining_cracks(visible,eye,hit);assert(visible.submit());
    assert(std::any_of(pixels.begin(),pixels.end(),[](auto pixel){return pixel==0x2104;}));
    const auto middle=std::count(pixels.begin(),pixels.end(),0x2104);
    assert(!app.digging.advance(hit,voxel::kStone,1.35f));
    auto late=renderer.frame(app.commands);late.clear({0x1234});app.draw_mining_cracks(late,eye,hit);assert(late.submit());
    assert(std::count(pixels.begin(),pixels.end(),0x2104)>middle);
    app.world.set(20,2,22,voxel::kAir);app.world.set(20,2,25,voxel::kStone);app.digging.reset();
    const auto far_hit=app.target();assert(far_hit.hit);
    assert(!app.digging.advance(far_hit,voxel::kStone,1.6f));
    auto far_cracks=renderer.frame(app.commands);far_cracks.clear({0x1234});app.draw_mining_cracks(far_cracks,eye,far_hit);assert(far_cracks.submit());
    assert(std::count(pixels.begin(),pixels.end(),0x2104)>=15);
    // A decal must survive the real textured block's quantized Z, not only
    // draw against cleared depth. This caught invisible far-range cracks.
    auto on_block=renderer.frame(app.commands);on_block.clear({0x1234});
    voxel::DrawBudget block_budget;block_budget.max_distance=32;
    const auto drawn=voxel::draw_world(on_block,*app.projector,app.world,eye,block_budget);
    assert(drawn.faces_drawn);app.draw_mining_cracks(on_block,eye,far_hit);assert(on_block.submit());
    assert(std::count(pixels.begin(),pixels.end(),0x2104)>=15);
    app.world.set(20,2,22,voxel::kLeaves);app.digging.reset();assert(!app.digging.advance(hit,voxel::kLeaves,.2f));
    auto transparent=renderer.frame(app.commands);app.draw_mining_cracks(transparent,eye,hit);assert(transparent.bytes_used()==PXA_RASTER_DRAW_HEADER_BYTES);
    // The new mode uses the old save size and verifies all added fields.
    app.show(title);
    app.menu_action(voxel::UiAction::new_game);assert(app.screen==new_mode);
    app.settings.flight=true;
    app.menu_action(voxel::UiAction::survival);
    assert(app.screen==game&&app.survival.enabled()&&!app.flying);
    app.menu_action(voxel::UiAction::fly);assert(!app.flying);
    state.survival={.mode=voxel::GameMode::survival,.health=4,.hunger=7,.time=100.f};
    state.flying=false;
    auto survival_save=voxel::encode_save(state);
    auto loaded=voxel::decode_save(survival_save);
    assert(loaded&&loaded->survival.enabled()&&loaded->survival.night());
    assert(loaded->survival.health==4&&loaded->survival.hunger==7);
    assert(loaded->survival.submerged_ms==0);
    for(bool streaming:{false,true}){
        auto dive=state;dive.streaming=dive.rich_terrain=streaming;
        dive.terrain_bytes=streaming?8:voxel::kLegacyBytes;
        dive.survival.submerged_ms=voxel::kAirMs+voxel::kDrownIntervalMs-16;
        auto restored=voxel::decode_save(voxel::encode_save(dive));
        assert(restored&&restored->streaming==streaming&&restored->rich_terrain==streaming);
        assert(restored->survival.submerged_ms==dive.survival.submerged_ms);
        restored->survival.breathe(16,true);
        assert(restored->survival.health==3&&restored->survival.air_segments()==0);
        restored->survival.breathe(1500,false);
        assert(restored->survival.air_segments()==5);
        restored->survival.breathe(1500,false);
        assert(restored->survival.submerged_ms==0);
        dive.survival.submerged_ms=voxel::kAirMs+voxel::kDrownIntervalMs;
        assert(!voxel::decode_save(voxel::encode_save(dive)));
    }
    pxa::wire::put16(survival_save.data()+4,3);
    pxa::wire::put32(survival_save.data()+76,voxel::checksum(std::span{survival_save}.first(76)));
    assert(!voxel::decode_save(survival_save)->survival.enabled());
    state.survival.time=181.f;
    assert(!voxel::decode_save(voxel::encode_save(state)));
    app.survival.hunger=6;
    assert(app.inventory.add(voxel::kBerry,2));
    assert(app.place()&&app.survival.hunger==9&&app.inventory.count(voxel::kBerry)==1);
    assert(app.place()&&app.survival.hunger==10&&!app.inventory.count(voxel::kBerry));
    app.survival.advance(22.f,true);
    assert(app.survival.hunger==9);
    app.survival.damage(3);assert(app.survival.health==7);
    app.camera={20.5f,1.f,20.5f,0,.48f};
    auto blank=app.world.load_staging();std::fill(blank.begin(),blank.end(),std::byte{});app.world.finish_load(true);
    app.creatures[0]={.kind=voxel::CreatureKind::grazer,.x=20.5f,.y=1.f,.z=22.5f,.health=1};
    app.world.set(20,2,21,voxel::kStone);
    assert(!app.aimed_creature(app.target(),app.action_direction(false)));
    app.world.set(20,2,21,voxel::kAir);
    assert(app.aimed_creature(app.target(),app.action_direction(false))==&app.creatures[0]);
    app.begin_mining(0,1000000);app.finish_mining(true);
    assert(!app.creatures[0].active()&&app.inventory.count(voxel::kMeat)==1);
    app.survival.mode=voxel::GameMode::sandbox;
    app.inventory={};app.hotbar=0;
    auto& target_mob=app.creatures[0];
    target_mob={.kind=voxel::CreatureKind::grazer,.x=20.5f,.y=1,.z=22.5f,.health=2};
    app.begin_mining(-2,2'000'000);
    assert(target_mob.health==1 && app.creature_gesture);
    app.sample_mining(2'310'000);assert(target_mob.health==1);
    target_mob.recoil=0;app.sample_mining(2'530'000);
    assert(!target_mob.active()&&app.inventory.count(voxel::kMeat)==1);
    app.world.set(20,1,23,voxel::kStone);
    app.sample_mining(6'000'000);app.finish_mining(true);
    assert(app.world.at(20,1,23)==voxel::kStone && app.inventory.count(voxel::kMeat)==1);
    app.inventory={};target_mob={.kind=voxel::CreatureKind::hen,.x=20.5f,.y=1,.z=22.5f,.health=2};
    app.camera.pitch=.58f;
    app.begin_mining(-2,7'000'000);app.finish_mining(true,false,7'100'000);
    assert(target_mob.health==2&&app.inventory.count(voxel::kEgg)==1);
    app.begin_mining(-2,8'000'000);app.sample_mining(8'310'000);app.finish_mining(true);
    assert(target_mob.health==1&&app.inventory.count(voxel::kEgg)==1);
    app.inventory={};
    for(auto& slot:app.inventory.slots)slot={voxel::kStone,64};
    target_mob.recoil=0;app.attack(target_mob);
    assert(!target_mob.active()&&target_mob.loot==voxel::kMeat);
    app.inventory.slots[0]={};app.camera.z=22.f;app.update_creatures(.016f);
    assert(!target_mob.loot&&app.inventory.count(voxel::kMeat)==1);
    app.survival.mode=voxel::GameMode::survival;
    {
        using namespace voxel;
        using A=UiAction;
        app.show(furnace);app.inventory={};app.hotbar=0;
        assert(app.inventory.add(kIronOre,2)&&app.inventory.add(kCoal,2));
        app.menu_action(A::recipe);app.menu_action(A::recipe);app.menu_action(A::craft);
        assert(app.smelt_duration==2000000);app.tick_furnace(100);app.tick_furnace(2000099);
        assert(app.inventory.count(kIronOre)==2&&!app.inventory.count(kIronIngot));
        app.tick_furnace(2000100);
        assert(app.inventory.count(kIronIngot)==1&&app.inventory.count(kIronOre)==1&&app.inventory.count(kCoal)==1);
        app.menu_action(A::craft);assert(app.smelt_duration);app.menu_action(A::back);app.tick_furnace(9000000);
        assert(!app.smelt_duration&&app.inventory.count(kCoal)==1);
        app.inventory={};app.survival.hunger=3;assert(app.inventory.add(kSoup));
        assert(app.place()&&app.survival.hunger==9&&app.inventory.count(kBowl)==1);
        app.inventory={};assert(app.inventory.add(kCookedMeat));app.survival.hunger=kVitalsMax;
        assert(!app.place()&&app.inventory.count(kCookedMeat)==1);
        app.inventory={};assert(app.inventory.add(kShears));
        Creature sheep{.kind=CreatureKind::sheep,.health=3};
        for(auto& particle:app.particles.items())particle.life=0;
        const auto active=[&](ParticleKind kind){
            return std::count_if(app.particles.items().begin(),app.particles.items().end(),
                [kind](const auto& p){return p.life>0&&p.kind==kind;});
        };
        app.interact_creature(sheep);app.interact_creature(sheep);
        assert(active(ParticleKind::chip)==4+2*app.settings.quality);
        app.spawn_debris(1,1,1,kIronOre);
        assert(active(ParticleKind::spark)==2+app.settings.quality);
        const auto before=active(ParticleKind::chip);
        app.settings.effects=false;app.spawn_debris(1,1,1,kCopperOre);app.settings.effects=true;
        assert(active(ParticleKind::chip)==before&&active(ParticleKind::spark)==2+app.settings.quality);
        assert(sheep.health==3&&sheep.produce_wait>0&&app.inventory.count(kWool)==1&&app.inventory.slots[0].wear==tool_life(kShears)-1);
        app.hotbar=8;Creature hen{.kind=CreatureKind::hen,.health=2};
        app.interact_creature(hen);app.interact_creature(hen);
        assert(hen.health==2&&hen.produce_wait>0&&app.inventory.count(kEgg)==1);
    }
    app.menu_action(voxel::UiAction::quality);
    app.menu_action(voxel::UiAction::visibility);
    app.menu_action(voxel::UiAction::effects);
    app.menu_action(voxel::UiAction::sound);
    const auto config=voxel::decode_settings(voxel::encode_settings(app.settings));
    assert(config.quality==2&&config.max_distance()==36.f&&!config.effects&&!config.sound);
    std::puts("Session: title/pause/navigation, grounded jump, inventory, corrupt headers, transactional mesh staging and all menu commands validated/rasterized OK");
}
