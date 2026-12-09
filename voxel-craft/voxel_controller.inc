    // Touch and controller share actions, while each held mine has one owner.
    static constexpr int controller_mine=-2;
    void begin_mining(int owner,std::uint64_t now,bool direct=false)noexcept {
        if(mine_pointer!=-1)return;
        ui_dirty=true;mine_pointer=owner;mining=true;direct_mine=direct;
        mine_down_us=mine_sample_us=now;mine_long_pressed=creature_gesture=false;first_contact_key=0;digging.reset();
        const auto ray=action_direction(direct);
        const auto hit=target(ray);
        if(auto* mob=aimed_creature(hit,ray)){
            // A free touch may turn into a camera drag. Dedicated action buttons
            // can strike now, except when a short tap would collect or shear.
            if(!direct && !can_use_creature(*mob)){
                creature_gesture=mine_long_pressed=true;attack(*mob);
            }
        }else if(hit.hit){
            const auto block=world.at(hit.x,hit.y,hit.z),item=selected_block();
            prepare_break(block);
            if(!direct && block!=voxel::kTable && block!=voxel::kFurnace && voxel::mining_seconds(block)>0 &&
               (!item||voxel::tool_life(item))){
                strike_block(block,hit);
                first_contact_key=voxel::MiningProgress::target_key(hit,block,item);
            }
        }
    }
    float touch_slop(std::uint64_t now)const noexcept {
        const bool holding=mine_long_pressed||(mine_down_us&&now>=mine_down_us&&now-mine_down_us>=kHoldUs);
        return std::max(3.f,(holding?12.f:5.f)*controls.scale);
    }
    void finish_mining(bool use,bool finger=false,std::uint64_t now=0)noexcept {
        const bool pad_use=mine_pointer==controller_mine;
        if(now&&now<mine_down_us)use=false;
        if(use&&now)sample_mining(now);
        use=use&&!mine_long_pressed;
        ui_dirty=true;mining=direct_mine=false;mine_pointer=-1;mine_long_pressed=false;digging.reset();
        if(use){
            const auto ray=action_direction(finger);
            const auto hit=target(ray);
            if(auto* mob=aimed_creature(hit,ray)){interact_creature(*mob);}
            else if(hit.hit&&world.at(hit.x,hit.y,hit.z)==voxel::kFurnace)show(voxel::Screen::furnace);
            else if(hit.hit&&world.at(hit.x,hit.y,hit.z)==voxel::kTable)show(voxel::Screen::workbench);
            else if((pad_use||finger)&&(hit.hit||voxel::nutrition(selected_block()))){
                if(hit.hit && (!selected_block()||voxel::tool_life(selected_block()))){
                    const auto block=world.at(hit.x,hit.y,hit.z);
                    if(!first_contact_key && voxel::mining_seconds(block)>0)strike_block(block,hit);
                }else if(finger || !voxel::uses_dual_stick_bindings(pad_map, stick_presence) ||
                         voxel::nutrition(selected_block())) place(finger);
            }
        }
    }
    void controller_back(pxa::Context& context) {
        if(on_back()==pxa::BackAction::close)(void)context.window().request_back();
    }
    void step_menu_direction(std::uint32_t held) noexcept {
        using namespace pxa::input;
        const int dx=int(bool(held&controller_right))-int(bool(held&controller_left));
        const int dy=int(bool(held&controller_down))-int(bool(held&controller_up));
        const int next=voxel::menu_neighbor(std::span{menu_hits}.first(menu_hit_count),menu_focus,dx,dy);
        if(next!=menu_focus){menu_focus=next;ui_dirty=true;}
    }
    void repeat_menu_direction(std::uint64_t now) noexcept {
        if(busy||!controller_navigation||!menu_hit_count||!menu_repeat_us||now<menu_repeat_us)return;
        step_menu_direction((controller.buttons()&~controller_blocked)|stick_menu_dir);
        menu_repeat_us=now+100000;
    }
    void on_controller_axes(pxa::Context&,const pxa::input::ControllerAxes& axes) noexcept {
        using namespace pxa::input;
        if(axes.controller)return;
        const bool used_dual_bindings = voxel::uses_dual_stick_bindings(pad_map, stick_presence);
        stick_presence=axes.sticks;
        left_stick = axes.sticks & 1u ? voxel::stick_vector(axes.lx, axes.ly) : voxel::StickVector{};
        right_stick = axes.sticks & 2u ? voxel::stick_vector(axes.rx, axes.ry) : voxel::StickVector{};
        if (used_dual_bindings != voxel::uses_dual_stick_bindings(pad_map, stick_presence)) {
            // A held button keeps its old meaning until the player releases it.
            controller_blocked |= controller.buttons();
            pad_actions = chord_suppressed = 0;
            controller_yaw.reset();
            controller_pitch.reset();
            if (place_pointer < 0) place_repeat_seconds = 0;
            if (mine_pointer == controller_mine) finish_mining(false);
            if (screen == voxel::Screen::pad_capture) {
                capture_keys = 0;
                capture_invalid = false;
            }
            refresh_pad_help();
            ui_dirty = true;
        }
        if(!left_stick.x&&!left_stick.y)stick_quarantine&=~1u;
        if(!right_stick.x&&!right_stick.y)stick_quarantine&=~2u;
        if(pad_map.sticks==voxel::StickMode::off){
            if(stick_menu_dir){stick_menu_dir=0;menu_repeat_us=0;}
            return;
        }
        if(busy||initializing)return;
        if((left_stick.x||left_stick.y||right_stick.x||right_stick.y)&&touch_input){touch_input=false;ui_dirty=true;}
        if(screen==voxel::Screen::game||screen==voxel::Screen::pad_capture)return;
        unsigned direction=0;
        if(!(stick_quarantine&1)){
            if(std::fabs(left_stick.x)>std::fabs(left_stick.y)){
                if(std::fabs(left_stick.x)>.45f)direction=left_stick.x>0?controller_right:controller_left;
            }else if(std::fabs(left_stick.y)>.45f)direction=left_stick.y>0?controller_down:controller_up;
        }
        if(direction==stick_menu_dir)return;
        stick_menu_dir=direction;
        if(direction){controller_navigation=true;step_menu_direction(direction);menu_repeat_us=axes.timestamp_us+350000;ui_dirty=true;}
        else menu_repeat_us=0;
    }
    void on_controller(pxa::Context& context,const pxa::input::ControllerState& state) {
        using namespace pxa::input;
        using enum voxel::Screen;
        if(!controller.update(state))return;
        controller_blocked&=controller.buttons();
        if(!state.connected){
            controller_yaw.reset();controller_pitch.reset();place_repeat_seconds=0;
            pad_actions=chord_suppressed=stick_menu_dir=stick_quarantine=capture_keys=0;capture_invalid=false;
            left_stick=right_stick={};stick_presence=0;
            refresh_pad_help();
            if(mine_pointer==controller_mine)finish_mining(false);
            controller_wait_release=true;controller_navigation=false;menu_repeat_us=0;ui_dirty=true;return;
        }
        if(controller_wait_release){controller_blocked=controller.buttons();controller_wait_release=false;}
        if(busy||initializing){controller_blocked|=controller.buttons();return;}
        const auto buttons=controller.buttons()&~controller_blocked;

        auto pressed=[&](std::uint32_t mask){return controller.pressed(mask&~controller_blocked);};
        if(touch_input&&pressed(controller_button_mask)){touch_input=false;ui_dirty=true;}
        if(screen==pad_capture){
            if(buttons){
                if(!capture_keys){capture_invalid=false;capture_start=state.timestamp_us;}
                capture_keys|=buttons;
                if(std::popcount(capture_keys)>2)capture_invalid=true;
                ui_dirty=true;
            }else if(capture_keys){
                if(capture_keys==controller_b&&state.timestamp_us>=capture_start+800000){
                    menu_action(voxel::UiAction::back);return;
                }
                if(!capture_invalid){
                    pad_map = voxel::gameplay_bindings(pad_map, stick_presence);
                    voxel::rebind(pad_map,bind_index,std::uint16_t(capture_keys));
                    custom_pad=pad_map;refresh_pad_help();show(bind_index<8?pad_move:pad_buttons);
                    menu_focus=bind_index<8?bind_index:bind_index-8;
                }
                capture_keys=0;
            }
            return;
        }
        if(screen!=game){
            if(!buttons&&!stick_menu_dir)menu_repeat_us=0;
            else if(!controller_navigation){controller_navigation=true;ui_dirty=true;}
            if(pressed(controller_b)||(screen==pause&&pressed(controller_start))||
               ((screen==inventory||screen==workbench||screen==furnace)&&pressed(controller_y))){controller_back(context);return;}
            if(!menu_hit_count)return;
            if(menu_focus<0||unsigned(menu_focus)>=menu_hit_count)menu_focus=0;
            constexpr auto directions=controller_up|controller_down|controller_left|controller_right;
            const auto held=buttons&directions;
            if(pressed(directions)){
                step_menu_direction(held);
                menu_repeat_us=state.timestamp_us+350000;
            }else if(!held&&!stick_menu_dir)menu_repeat_us=0;
            const bool station=screen==inventory||screen==workbench||screen==furnace;
            if(station&&(buttons&controller_select)&&pressed(controller_l|controller_r)){
                const int delta=int(pressed(controller_r))-int(pressed(controller_l));
                if(delta&&!smelt_duration){
                    menu_action(voxel::UiAction::recipe,delta);
                    for(unsigned i=0;i<menu_hit_count;++i)
                        if(menu_hits[i].action==voxel::UiAction::craft){menu_focus=i;break;}
                }
                return;
            }
            if(pressed(controller_l|controller_r)){
                const int delta=int(pressed(controller_r))-int(pressed(controller_l));
                menu_focus=(menu_focus+delta+int(menu_hit_count))%int(menu_hit_count);ui_dirty=true;
            }
            if(pressed(controller_a)){
                const auto hit=menu_hits[menu_focus];menu_action(hit.action,hit.argument);
            }else if(pressed(controller_x)&&(screen==inventory||screen==workbench||screen==furnace)){
                inventory_source=-1;ui_dirty=true;
                const auto hit=menu_hits[menu_focus];
                if(hit.action==voxel::UiAction::craft_cell)menu_action(hit.action,hit.argument);
            }
            return;
        }
        using P=voxel::PadAction;
        const auto bindings = voxel::gameplay_bindings(pad_map, stick_presence);
        const auto previous=pad_actions;
        pad_actions=voxel::resolve_pad(bindings,buttons,chord_suppressed);
        const unsigned rising=pad_actions&~previous;
        const auto started=[&](P a){return bool(rising&voxel::action_bit(a));};
        if(started(P::pause)){controller_navigation=true;show(pause);return;}
        if(started(P::bag)){controller_navigation=true;show(inventory);return;}
        if((previous&~pad_actions&voxel::action_bit(P::use))&&mine_pointer==controller_mine){
            // A more specific chord may have consumed the use key mid-press.
            const unsigned use_binding = bindings.keys[unsigned(P::use)];
            const unsigned used=use_binding&~voxel::pad_shift;
            const bool still_held=(buttons&used)==used&&(!(use_binding&voxel::pad_shift)||
                                   (buttons&(controller_l|controller_select)));
            finish_mining(!still_held,false,state.timestamp_us);
            if(screen!=game)return;
        }
        if(started(P::use))begin_mining(controller_mine,state.timestamp_us);
        if(started(P::jump))jump();
        if(started(P::place)&&place_pointer<0){(void)place();place_repeat_seconds=.35f;}
        if(place_pointer<0&&!(pad_actions&voxel::action_bit(P::place)))place_repeat_seconds=0;
        const int slot=int(started(P::next))-int(started(P::previous));
        if(slot){cycle_hotbar(slot);dirty_save=true;}
    }
