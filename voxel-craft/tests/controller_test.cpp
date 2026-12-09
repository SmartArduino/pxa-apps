#include "pxa_control_capture.h"
#include "../main.cpp"
#include <pxa/raster.h>
#include <cassert>

static std::array<std::uint16_t,320*240> pixels{};
static std::array<std::uint16_t,4096> palette{};
static std::array<std::uint8_t,256*256> texture{};
extern "C" std::int32_t pxa_test_control(const std::uint8_t*,std::uint32_t){return 0;}
extern "C" std::int32_t pxa_io(std::uint64_t handle,std::uint32_t opcode,std::uint8_t* data,std::uint32_t size){
    assert(handle==77&&opcode==0x101);
    pxa_raster_target_t target{};target.pixels=pixels.data();target.width=target.stride_pixels=320;target.height=240;
    pxa_raster_resources_t resources{};resources.capabilities=PXA_RASTER_CAP_KNOWN_MASK;
    resources.palette=palette.data();resources.palette_light_levels=16;
    for(auto& slot:resources.textures)slot={texture.data(),256,256};
    pxa_raster_draw_list_view_t view{};
    assert(pxa_raster_validate_draw_list(data,size,&target,&resources,&view)==PXA_STATUS_OK);
    pxa_raster_execute_draw_list(data,&view,&target,&resources,nullptr);return size;
}
template<class T>concept HasView=requires(T& app){app.view();};
static_assert(!HasView<VoxelCraft>);
static_assert(pxa::detail::AppInput<VoxelCraft>::mask==((1u<<10)|(1u<<9)|(1u<<6)));

static void check_look_ramp(){
    voxel::ControllerLookAxis fine,coarse;
    float a=0,b=0;
    for(int i=0;i<60;++i)a+=fine.step(1,1.f/60,2.f);
    for(int i=0;i<20;++i)b+=coarse.step(1,.05f,2.f);
    assert(std::fabs(a-b)<.00001f);
    const float full=fine.step(1,.016f,2.f);
    assert(std::fabs(full-.032f)<.00001f);
    const float reverse=fine.step(-1,.016f,2.f);
    assert(reverse<0&&-reverse<full*.5f);
    assert(fine.step(0,.016f,2.f)==0);
    const float restart=fine.step(1,.016f,2.f);
    assert(std::fabs(restart+reverse)<.00001f);
    fine.reset();assert(std::fabs(fine.step(1,.016f,2.f)-restart)<.00001f);
}

static void check_controller_placement(){
    using namespace pxa::input;
    static VoxelCraft app;
    pxa::Context context;context.transport().phase(pxa::Phase::event);
    pxa::game::RenderInfo info;info.capabilities=PXA_RASTER_CAP_KNOWN_MASK;
    info.render_width=320;info.render_height=240;
    app.renderer.emplace(context.transport(),77,info);
    std::uint64_t now=1000000;
    auto pad=[&](std::uint32_t buttons,bool connected=true){
        now+=50000;app.on_controller(context,{.buttons=buttons,.timestamp_us=now,.connected=connected});
    };
    auto step=[&](unsigned ticks){for(unsigned i=0;i<ticks;++i){now+=16000;app.on_update(context,16000);app.sample_mining(now);}};
    auto scene=[&]{
        pad(0);app.cancel_controls();
        auto data=app.world.load_staging();std::fill(data.begin(),data.end(),std::byte{});app.world.finish_load(true);
        app.screen=voxel::Screen::game;app.camera={20.5f,1.05f,20.5f};app.velocity_y=0;
        app.flying=true;app.inventory={};app.hotbar=0;app.world.set(20,2,25,voxel::kStone);
    };
    scene();pad(controller_l|controller_r);
    assert(app.world.at(20,2,24)==voxel::kAir&&app.action_hint_seconds>0);
    assert(std::string_view(app.action_hint)=="空手 先挖掘方块");pad(0);
    // Real pad R mining populates the quickbar; an empty selected slot follows
    // the collected material. L+R then consumes it at the selected face.
    app.hotbar=3;app.world.set(20,2,22,voxel::kBush);app.world.set(20,2,23,voxel::kDirt);
    pad(controller_r);step(35);pad(0);
    assert(app.world.at(20,2,22)==voxel::kAir&&app.inventory.count(voxel::kBush)==1);
    assert(app.hotbar==0&&app.selected_block()==voxel::kBush);
    pad(controller_l|controller_r);
    assert(app.world.at(20,2,22)==voxel::kBush&&app.inventory.count(voxel::kBush)==0);
    assert(app.action_hint_seconds==0);pad(0);

    scene();app.inventory.slots[0]={voxel::kPlank,4};pad(controller_l|controller_r);
    assert(app.world.at(20,2,24)==voxel::kPlank&&app.inventory.count(voxel::kPlank)==3);
    pad(controller_l|controller_r);step(20); // full-state refresh is not another press
    assert(app.inventory.count(voxel::kPlank)==3);
    step(4);assert(app.world.at(20,2,23)==voxel::kPlank&&app.inventory.count(voxel::kPlank)==2);
    step(12);assert(app.world.at(20,2,22)==voxel::kPlank&&app.inventory.count(voxel::kPlank)==1);
    pad(0);step(40);assert(app.inventory.count(voxel::kPlank)==1&&!app.place_repeat_seconds);
    // Select+B remains item selection. Releasing Select while holding B must
    // not place from the newly selected slot, nor start a delayed repeat.
    app.inventory.slots[1]={voxel::kDirt,4};pad(controller_select|controller_b);
    assert(app.hotbar==1);pad(controller_b);step(40);
    assert(app.inventory.count(voxel::kDirt)==4&&!app.place_repeat_seconds);pad(0);
    pad(controller_l|controller_r);assert(app.world.at(20,2,21)==voxel::kDirt&&app.inventory.count(voxel::kDirt)==3);
    pad(0);pad(controller_l|controller_r); // next cell would intersect the player
    assert(app.inventory.count(voxel::kDirt)==3&&app.world.at(20,2,20)==voxel::kAir);
    assert(std::string_view(app.action_hint)=="此处无法放置");pad(0);

    scene();app.inventory.slots[0]={voxel::kWoodPickaxe,1,60};pad(controller_l|controller_r);
    assert(std::string_view(app.action_hint)=="请选择方块"&&app.inventory.slots[0].wear==60);pad(0);
    app.world.set(20,2,22,voxel::kBush);assert(app.mine(app.target()));
    assert(app.hotbar==0&&app.selected_block()==voxel::kWoodPickaxe); // equipped tools stay selected
    scene();app.inventory.slots[0]={voxel::kDirt,4};app.camera.pitch=-1.3f;pad(controller_l|controller_r);
    assert(std::string_view(app.action_hint)=="准星未指向方块"&&app.inventory.count(voxel::kDirt)==4);pad(0);
    app.camera.pitch=0;step(120);assert(app.action_hint_seconds==0);
    // Lifecycle transitions cancel repeats and quarantine a held key until up.
    pad(controller_l|controller_r);const auto count=app.inventory.count(voxel::kDirt);
    pad(0,false);step(40);assert(!app.place_repeat_seconds&&app.inventory.count(voxel::kDirt)==count);
    pad(controller_l|controller_r);step(40);assert(app.inventory.count(voxel::kDirt)==count);pad(0);
    pad(controller_l|controller_r);const auto before_pause=app.inventory.count(voxel::kDirt);
    pad(controller_l|controller_r|controller_start);assert(app.screen==voxel::Screen::pause&&!app.place_repeat_seconds);
    pad(0);pad(controller_start);pad(0);step(40);
    assert(app.screen==voxel::Screen::game&&app.inventory.count(voxel::kDirt)==before_pause);
    pad(controller_l|controller_r);const auto before_background=app.inventory.count(voxel::kDirt);
    app.on_background(context);pad(controller_l|controller_r);step(40);
    assert(!app.place_repeat_seconds&&app.inventory.count(voxel::kDirt)==before_background);pad(0);
    app.renderer.reset();
}

static void check_dual_stick_actions(){
    using namespace pxa::input;
    using enum voxel::Screen;
    static VoxelCraft app;
    pxa::Context context;
    auto data = app.world.load_staging();
    std::fill(data.begin(), data.end(), std::byte{});
    app.world.finish_load(true);
    app.show(game);
    app.camera = {20.5f, 1.05f, 20.5f};
    app.world.set(20, 2, 24, voxel::kStone);
    app.inventory.slots[0] = {voxel::kPlank, 4};
    std::uint64_t now = 1000000;
    auto pad = [&](std::uint32_t buttons){
        now += 50000;
        app.on_controller(context, {.buttons=buttons,.timestamp_us=now,.connected=true});
    };
    auto capability = [&](std::uint8_t sticks){
        app.on_controller_axes(context, {.sticks=sticks,.timestamp_us=++now});
    };
    auto tap = [&](std::uint32_t button){pad(button);pad(0);};
    pad(0);
    capability(3);
    assert(std::string_view(app.use_help) == "X 操作" && std::string_view(app.bag_help) == "Y 背包");
    app.on_ground = true;
    pad(controller_a);
    assert(app.velocity_y == kJumpSpeed && (app.pad_actions & voxel::action_bit(voxel::PadAction::jump)));
    pad(0);
    pad(controller_x);
    assert(app.mining);
    pad(0);
    assert(!app.mining && app.inventory.count(voxel::kPlank) == 4);
    pad(controller_b);
    assert(app.world.at(20, 2, 23) == voxel::kPlank && app.place_repeat_seconds > 0);
    capability(1);
    assert(!app.place_repeat_seconds && !app.pad_actions && (app.controller_blocked & controller_b));
    pad(controller_b);
    assert(!app.pad_actions);
    pad(0);
    pad(controller_b);
    assert(app.pad_actions == voxel::action_bit(voxel::PadAction::look_right));
    pad(0);
    capability(3);
    app.inventory.slots[1] = {voxel::kStone, 1};
    tap(controller_r);
    assert(app.hotbar == 1);
    tap(controller_l);
    assert(app.hotbar == 0);
    tap(controller_y);
    assert(app.screen == inventory);
    tap(controller_y);
    assert(app.screen == game);
    auto custom = voxel::gameplay_bindings(voxel::preset(voxel::PadLayout::nintendo), 3);
    voxel::rebind(custom, unsigned(voxel::PadAction::use), controller_b);
    assert(voxel::unpack_pad(voxel::pack_pad(custom)).keys == custom.keys);
    app.pad_map = custom;
    capability(1);
    assert(voxel::gameplay_bindings(app.pad_map, app.stick_presence).keys == custom.keys);
}

int main(){
    check_look_ramp();
    check_controller_placement();
    check_dual_stick_actions();
    using namespace pxa::input;
    using enum voxel::Screen;
    static VoxelCraft app;
    pxa::Context context;context.transport().phase(pxa::Phase::event);
    pxa::ui::DisplayMetrics display;display.width=320;display.height=240;app.apply_display(display);
    pxa::game::RenderInfo info;info.capabilities=PXA_RASTER_CAP_KNOWN_MASK;
    info.render_width=320;info.render_height=240;
    app.renderer.emplace(context.transport(),77,info);
    std::uint64_t now=1000000;
    auto pad=[&](std::uint32_t buttons,bool connected=true,std::uint8_t id=0){
        now+=50000;app.on_controller(context,{.buttons=buttons,.timestamp_us=now,.controller=id,.connected=connected});
    };
    auto tap=[&](std::uint32_t button){pad(0);pad(button);pad(0);};
    auto draw=[&]{app.draw_menu(*app.renderer);};
    auto border=[&]{
        const voxel::Rect r=app.menu_hits[app.menu_focus].rect;
        assert(r.x>=0&&r.y>=0&&r.x+r.w<=320&&r.y+r.h<=240);
        for(int x=r.x;x<r.x+r.w;++x){assert(pixels[r.y*320+x]==0xfd20);assert(pixels[(r.y+r.h-1)*320+x]==0xfd20);}
        for(int y=r.y;y<r.y+r.h;++y){assert(pixels[y*320+r.x]==0xfd20);assert(pixels[y*320+r.x+r.w-1]==0xfd20);}
    };
    auto focus=[&](voxel::UiAction action,int argument=0){
        int wanted=-1;
        for(unsigned i=0;i<app.menu_hit_count;++i)
            if(app.menu_hits[i].action==action&&app.menu_hits[i].argument==argument)wanted=int(i);
        assert(wanted>=0);
        for(unsigned i=0;app.menu_focus!=wanted&&i<=app.menu_hit_count;++i)tap(controller_r);
        assert(app.menu_focus==wanted);draw();border();
    };
    draw();pad(controller_down);draw();border();
    const int first_focus=app.menu_focus;
    app.repeat_menu_direction(now+349999);assert(app.menu_focus==first_focus);
    app.repeat_menu_direction(now+350000);assert(app.menu_hits[app.menu_focus].action==voxel::UiAction::settings);
    pad(0);app.repeat_menu_direction(now+1000000);
    assert(app.menu_hits[app.menu_focus].action==voxel::UiAction::settings);
    tap(controller_up);draw();border();
    assert(app.menu_hits[app.menu_focus].action==voxel::UiAction::load_slots);
    tap(controller_a);draw();assert(app.screen==load_slots&&app.menu_hit_count==1);
    assert(app.menu_hits[0].action==voxel::UiAction::back);tap(controller_b);draw();
    focus(voxel::UiAction::settings);tap(controller_a);draw();assert(app.screen==settings_page);
    focus(voxel::UiAction::invert);tap(controller_a);assert(app.settings.invert_y);
    app.settings.invert_y=false;tap(controller_b);draw();assert(app.screen==title);
    focus(voxel::UiAction::new_game);tap(controller_a);draw();assert(app.screen==new_mode);
    focus(voxel::UiAction::sandbox);tap(controller_a);assert(app.screen==game&&app.session_ready);
    // Full-state repeats cannot repeat jump/menu actions or carry a held key through a screen change.
    app.on_ground=true;pad(controller_l|controller_y);const float velocity=app.velocity_y;
    app.on_ground=true;pad(controller_l|controller_y);assert(app.velocity_y==velocity&&app.on_ground);pad(0);
    auto empty=app.world.load_staging();std::fill(empty.begin(),empty.end(),std::byte{});app.world.finish_load(true);
    for(int x=0;x<voxel::kWorldX;++x)for(int z=0;z<voxel::kWorldZ;++z)app.world.set(x,0,z,voxel::kStone);
    app.camera={20.5f,1.05f,20.5f};app.velocity_y=0;app.settings.auto_jump=false;
    pad(controller_up|controller_right);
    for(int i=0;i<60;++i)app.on_update(context,16000);
    float dx=app.camera.x-20.5f,dz=app.camera.z-20.5f;
    assert(std::fabs(std::sqrt(dx*dx+dz*dz)-4.4f*.96f)<.002f);pad(0);
    const auto position=app.camera;pad(controller_b);
    app.on_update(context,16000);assert(app.camera.yaw>position.yaw);pad(0);
    pad(controller_y);app.on_update(context,16000);
    assert(app.camera.pitch<0);pad(0);
    app.on_update(context,16000);
    const auto looking=app.camera;
    pad(controller_a);app.on_update(context,16000);
    assert(app.camera.pitch>looking.pitch&&app.camera.x==looking.x&&app.camera.z==looking.z);
    pad(0);const float released_pitch=app.camera.pitch;app.on_update(context,16000);
    assert(app.camera.pitch==released_pitch);
    app.settings.invert_y=true;
    pad(controller_a);app.on_update(context,16000);
    assert(app.camera.pitch<released_pitch);pad(0);app.settings.invert_y=false;
    const int previous=app.hotbar;tap(controller_select|controller_b);assert(app.hotbar==(previous+1)%app.kQuickCount);
    tap(controller_select|controller_x);assert(app.hotbar==previous);
    app.flying=true;app.velocity_y=0;
    pad(controller_select|controller_y);const float height=app.camera.y;
    pad(controller_y);app.on_update(context,16000);assert(app.camera.y==height);pad(0);
    pad(controller_l|controller_y);app.on_update(context,16000);assert(app.camera.y>height);
    const float raised=app.camera.y;pad(controller_l|controller_y|controller_down);app.on_update(context,16000);
    assert(app.camera.y<raised);pad(0);app.flying=false;

    app.camera={20.5f,1.05f,20.5f};app.velocity_y=0;
    app.world.set(20,2,22,voxel::kTable);
    tap(controller_r);assert(app.screen==workbench&&app.world.at(20,2,22)==voxel::kTable);
    tap(controller_b);assert(app.screen==game);
    pad(controller_r);for(int i=0;i<150;++i){now+=16000;app.on_update(context,16000);app.sample_mining(now);}
    assert(app.world.at(20,2,22)==voxel::kAir&&app.inventory.count(voxel::kTable)==1);
    pad(0);assert(app.screen==game&&!app.mining);
    app.world.set(20,2,22,voxel::kTable);pad(controller_r);pad(0,false);
    assert(app.screen==game&&!app.mining);pad(0);
    // A controller cannot steal/release a real finger's mining action.
    pxa::input::Pointer touch{.pointer_id=7,.phase=pointer_phase_down};
    app.settings.tap_blocks=false;
    touch.x=app.controls.actions[0].cx();touch.y=app.controls.actions[0].cy();app.on_pointer(touch);
    pad(controller_r);pad(0,false);assert(app.mining&&app.mine_pointer==7);
    touch.phase=pointer_phase_cancel;app.on_pointer(touch);pad(0);
    assert(!app.mining&&app.screen==game);

    tap(controller_l|controller_a);draw();assert(app.screen==inventory);
    app.inventory.slots[9]={voxel::kWood,2};
    focus(voxel::UiAction::item,9);tap(controller_a);assert(app.inventory_source==9);
    focus(voxel::UiAction::craft_cell,0);tap(controller_a);
    assert(app.crafting.result(app.inventory,2)==voxel::ItemStack(voxel::kPlank,4));
    focus(voxel::UiAction::craft);tap(controller_a);
    assert(app.inventory.count(voxel::kPlank)==4&&app.inventory.count(voxel::kWood)==1);
    focus(voxel::UiAction::craft_cell,0);tap(controller_x);assert(app.crafting.sources[0]==-1);
    focus(voxel::UiAction::item,8);draw();border(); // Bottom edge remains inside the inventory cell.
    tap(controller_b);assert(app.screen==game);
    app.show(furnace);draw();
    assert(app.inventory.add(voxel::kEgg)&&app.inventory.add(voxel::kCoal));
    tap(controller_select|controller_l);draw();
    assert(app.recipe_index==int(voxel::smelting_inputs.size())-1&&app.menu_hits[app.menu_focus].action==voxel::UiAction::craft);
    tap(controller_select|controller_r);assert(app.recipe_index==0);
    tap(controller_select|controller_l);tap(controller_a);
    assert(app.smelt_duration&&app.crafting.ingredient(app.inventory,0).block==voxel::kEgg);
    tap(controller_select|controller_r);assert(app.recipe_index==int(voxel::smelting_inputs.size())-1);
    tap(controller_b);assert(!app.smelt_duration&&app.inventory.count(voxel::kEgg)==1);
    tap(controller_start);draw();assert(app.screen==pause);
    focus(voxel::UiAction::save_slots);tap(controller_a);app.slot_generations[0]=1;draw();
    focus(voxel::UiAction::slot,0);tap(controller_a);draw();assert(app.screen==confirm_overwrite);
    tap(controller_b);draw();assert(app.screen==save_slots);
    tap(controller_b);draw();assert(app.screen==pause);
    focus(voxel::UiAction::title);tap(controller_a);draw();assert(app.screen==confirm_title);
    tap(controller_b);draw();assert(app.screen==pause);
    tap(controller_start);assert(app.screen==game);
    pad(controller_up|controller_r);app.on_background(context);
    assert(!app.controller.buttons()&&!app.mining&&!app.move_forward);
    pad(controller_up|controller_r);assert(!app.mining&&!(app.controller.buttons()&~app.controller_blocked));
    pad(0);pad(controller_a,true,1);assert(!app.controller.buttons());
    // Capture through the actual settings menu, including B as a gameplay binding.
    app.show(settings_page);draw();focus(voxel::UiAction::pad_settings);tap(controller_a);draw();
    focus(voxel::UiAction::pad_buttons);tap(controller_a);draw();
    focus(voxel::UiAction::bind_key,8);tap(controller_a);draw();assert(app.screen==pad_capture);
    tap(controller_b);draw();assert(app.screen==pad_buttons&&app.pad_map.keys[8]==controller_b);
    const auto stored=voxel::pack_pad(app.pad_map);
    assert(voxel::pack_pad(voxel::unpack_pad(stored))==stored);
    app.pad_map=voxel::preset(voxel::PadLayout::compact);
    app.show(game);pad(controller_down|controller_a);assert(app.mining);
    pad(controller_down);assert(app.screen==workbench&&!app.mining);pad(0);
    tap(controller_b);tap(controller_up|controller_y);assert(app.screen==pause);
    tap(controller_b);tap(controller_down|controller_y);assert(app.screen==inventory);tap(controller_b);
    app.pad_map=voxel::preset(voxel::PadLayout::xbox);
    auto axes=[&](int lx,int ly,int rx,int ry){
        app.on_controller_axes(context,{.sticks=3,.lx=std::int16_t(lx),.ly=std::int16_t(ly),
            .rx=std::int16_t(rx),.ry=std::int16_t(ry),.timestamp_us=++now});
    };
    app.camera={30.5f,1.05f,30.5f};app.flying=true;
    const auto initial=app.camera;axes(1200,1200,2000,-900);app.on_update(context,16000);
    assert(app.camera==initial);axes(0,-18000,16000,0);app.on_update(context,16000);
    assert(app.camera.z>initial.z&&app.camera.z-initial.z<.07f&&app.camera.yaw>0);
    app.camera=initial;
    axes(8000,-16000,0,0);app.on_update(context,16000);
    const float partial_x=app.camera.x-initial.x,partial_z=app.camera.z-initial.z;
    assert(partial_x>0&&std::fabs(partial_z/partial_x-2.f)<.01f);
    app.camera=initial;
    axes(16000,-32000,0,0);app.on_update(context,16000);
    assert(app.camera.x-initial.x>partial_x&&app.camera.z-initial.z>partial_z);
    app.camera=initial;
    axes(0,0,-8000,16000);app.on_update(context,16000);
    const float partial_yaw=app.camera.yaw-initial.yaw,partial_pitch=app.camera.pitch-initial.pitch;
    assert(partial_yaw<0&&std::fabs(partial_pitch/partial_yaw+2.f)<.001f);
    assert(app.camera.x==initial.x&&app.camera.z==initial.z);
    app.camera=initial;
    axes(0,0,-16000,32000);app.on_update(context,16000);
    assert(app.camera.yaw-initial.yaw<partial_yaw&&app.camera.pitch-initial.pitch>partial_pitch);
    axes(0,0,0,0);app.pad_map.sticks=voxel::StickMode::look;
    const auto stayed=app.camera;axes(23000,0,0,0);app.on_update(context,16000);
    assert(app.camera.x==stayed.x&&app.camera.z==stayed.z&&app.camera.yaw>stayed.yaw);
    app.pad_map.sticks=voxel::StickMode::off;const auto off=app.camera;app.on_update(context,16000);assert(app.camera==off);
    // Swimming uses actual eye depth. A one-block lip is climbable while a
    // taller retaining wall and a low overhang still stop the player.
    axes(0,0,0,0);pad(0);app.flying=false;app.settings.auto_jump=true;
    for(int x=18;x<=22;++x)for(int z=15;z<=21;++z)
        for(int y=1;y<=3;++y)app.world.set(x,y,z,z==21?voxel::kStone:y<3?voxel::kWater:voxel::kAir);
    app.camera={20.5f,1.02f,18.5f,0,0};app.velocity_y=0;app.swim_held=true;
    assert(app.water_at(app.camera.x,app.camera.y+kEyeHeight,app.camera.z));
    for(int i=0;i<25;++i)app.on_update(context,16000);
    assert(app.camera.y>1.7f && !app.water_at(app.camera.x,app.camera.y+kEyeHeight,app.camera.z));
    app.swim_held=false;
    auto approach=[&]{
        app.camera={20.5f,2.32f,20.65f,0,0};app.velocity_y=0;pad(controller_up);
        for(int i=0;i<38;++i){
            const auto before=app.camera.y;app.on_update(context,16000);
            assert(app.camera.y-before<.10f);
        }
        pad(0);
    };
    approach();assert(app.camera.y>=4.f && app.camera.z>21.f);
    for(int x=18;x<=22;++x)app.world.set(x,4,21,voxel::kStone);
    approach();assert(app.camera.y<3.f && app.camera.z<21.f);
    for(int x=18;x<=22;++x){app.world.set(x,4,21,voxel::kAir);app.world.set(x,5,20,voxel::kStone);}
    approach();assert(app.camera.y<3.f && app.camera.z<21.f);
    app.camera={20.5f,1.01f,16.3f,0,0};app.velocity_y=0;pad(controller_up);
    for(int i=0;i<70;++i)app.on_update(context,16000);
    assert(app.camera.y>1.53f && !app.water_at(app.camera.x,app.camera.y+kEyeHeight,app.camera.z));
    app.camera.pitch=1.f;
    for(int i=0;i<18;++i)app.on_update(context,16000);
    assert(app.water_at(app.camera.x,app.camera.y+kEyeHeight,app.camera.z));pad(0);
    app.on_update(context,16000);
    assert(!app.survival.submerged_ms); // Sandbox can explore underwater indefinitely.
    app.survival.mode=voxel::GameMode::survival;
    app.survival.hunger=6;
    for(int i=0;i<937;++i)app.on_update(context,16000);
    assert(app.survival.air_segments()==1&&app.survival.health==voxel::kVitalsMax);
    app.on_update(context,16000);
    assert(app.survival.air_segments()==0&&app.survival.health==voxel::kVitalsMax);
    app.show(voxel::Screen::pause);
    auto held_breath=app.survival.submerged_ms;
    for(int i=0;i<130;++i)app.on_update(context,16000);
    assert(app.survival.submerged_ms==held_breath);
    app.show(voxel::Screen::game);
    for(int i=0;i<125;++i)app.on_update(context,16000);
    assert(app.survival.health==voxel::kVitalsMax-1);
    app.camera.y=4;app.swim_held=true;
    app.on_update(context,16000);
    assert(app.survival.submerged_ms<voxel::kAirMs);
    app.swim_held=false;app.camera.y=1.01f;
    app.survival.submerged_ms=voxel::kAirMs+voxel::kDrownIntervalMs-16;
    app.survival.health=1;app.survival.hurt=0;
    app.survival.recovery=5;app.survival.hunger=10;
    app.on_update(context,16000);
    assert(app.survival.health==voxel::kVitalsMax&&app.survival.submerged_ms==0);
    app.survival={};
    voxel::Creature hen{.kind=voxel::CreatureKind::hen,.health=1};
    const auto rest=voxel::creature_boxes(hen);
    hen.gait=.5f;hen.stride=1.f;
    const auto stride=voxel::creature_boxes(hen);
    assert(stride[2].lo.z>rest[2].lo.z && stride[3].lo.z<rest[3].lo.z && stride[1].hi.y>rest[1].hi.y);
    hen.stride=0;hen.rest=1;
    assert(voxel::creature_boxes(hen)[1].hi.y<rest[1].hi.y);
    app.renderer.reset();
    std::puts("Voxel controller: movement/look/flight, mining/use/place/repeat, menu/save/settings, inventory/craft, four-edge focus, lifecycle/ownership OK");
}
