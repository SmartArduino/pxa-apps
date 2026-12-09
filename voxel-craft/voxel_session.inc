    static constexpr int kQuickCount=voxel::kQuickCount;
    voxel::Inventory inventory;
    voxel::CraftingGrid crafting;
    int inventory_source=-1,recipe_index=-1;
    std::uint64_t smelt_start=0;
    unsigned smelt_duration=0,smelt_stage=0;
    pxa::Context* app_context=nullptr;
    pxa::ui::DisplayMetrics display,display_environment;
    pxa::WindowMetrics window_metrics;
    std::uint64_t surface_retry_at=0;
    bool orientation_requested=false,bootstrapped=false;
    voxel::ControlLayout controls=voxel::ControlLayout::make(display);
    voxel::Settings settings;
    voxel::Screen screen=(VOXEL_BENCH_SCENE||VOXEL_BENCH_DISTANCE)?voxel::Screen::game:voxel::Screen::title;
    voxel::Screen settings_return=voxel::Screen::title,slots_return=voxel::Screen::title;
    std::array<voxel::MenuHit,48> menu_hits{};
    unsigned menu_hit_count=0;
    int ui_pointer=-1,ui_pressed=-1,pending_slot=0;
    std::uint32_t world_seed=0x5ae1;
    std::array<std::uint32_t,voxel::kSaveSlots> slot_generations{};
    int font_size=10;
    bool mine_long_pressed=false;
    bool session_ready=false,ui_dirty=true,busy=false,dirty_save=false,catalog_ready=false;
    const char* ui_status="";
    const char* action_hint="";
    float action_hint_seconds=0;

    void apply_display(pxa::ui::DisplayMetrics value)noexcept {
        display=value;controls=voxel::ControlLayout::make(value,VOXEL_BENCH_SCENE?8:kQuickCount);
        hud.width=controls.width();hud.height=controls.height();hud.slot=controls.slot;hud.slot_gap=controls.gap;
        hud.hotbar_x=controls.hotbar.x;hud.hotbar_y=controls.hotbar.y;hud.button=controls.actions[0].w;
        hud.button_gap=std::max(2,int(6*controls.scale));hud.button_x=controls.actions[0].x;hud.button_y=controls.actions[0].y;
        cancel_controls();menu_hit_count=0;menu_focus=-1;ui_dirty=true;
    }
    void cancel_controls()noexcept {
        controller_blocked=controller.buttons();menu_repeat_us=0;pad_actions=chord_suppressed=0;
        stick_quarantine=(left_stick.x||left_stick.y?1u:0u)|(right_stick.x||right_stick.y?2u:0u);
        stick_menu_dir=capture_keys=0;capture_invalid=false;
        controller_yaw.reset();controller_pitch.reset();place_repeat_seconds=action_hint_seconds=0;
        shore_top=-1;look_dragged=touch_sprinting=false;last_jump_tap=0;
        stick_active=look_active=mining=up_held=down_held=swim_held=false;
        stick_pointer=look_pointer=mine_pointer=up_pointer=down_pointer=place_pointer=swim_pointer=-1;
        move_right=move_forward=0;direct_mine=mine_long_pressed=false;digging.reset();last_draw_tick_us=0;ui_pointer=ui_pressed=-1;
    }
    void show(voxel::Screen next)noexcept {
        cancel_controls();inventory_source=recipe_index=-1;smelt_duration=0;crafting.clear();screen=next;ui_dirty=true;menu_hit_count=0;menu_focus=-1;ui_status="";
        fps_window_frames=fps_window_us=0;
    }
    void new_game(voxel::GameMode mode=voxel::GameMode::sandbox)noexcept {
        world_seed=next_random();
        reset_view_budget();
        if constexpr(VOXEL_PLAYTEST_SCENE||VOXEL_BENCH_SCENE||VOXEL_BENCH_DISTANCE)world.generate(world_seed);
        else world.start_stream(world_seed);
        respawn();
        survival={.mode=mode};reset_creatures();
        flying=!survival.enabled()&&settings.flight;on_ground=false;inventory={};hotbar=0;
        if constexpr(VOXEL_PLAYTEST_SCENE){
            settings.tap_blocks=false;
            auto empty=world.load_staging();std::fill(empty.begin(),empty.end(),std::byte{});world.finish_load(true);
            for(int z=0;z<voxel::kWorldZ;++z)for(int x=0;x<voxel::kWorldX;++x)world.set(x,0,z,voxel::kStone);
            constexpr std::uint8_t blocks[]={voxel::kBush,voxel::kLeaves,voxel::kDirt,voxel::kWood,voxel::kStone};
            for(int i=0;i<5;++i){world.set(32,1,34+i,voxel::kDirt);world.set(32,2,34+i,blocks[i]);}
            camera={32.5f,1.05f,32.5f,0,0};flying=false;
            if constexpr(VOXEL_PLAYTEST_TOOLS){
                constexpr std::uint8_t targets[]={voxel::kTable,voxel::kStone,voxel::kStone,voxel::kWood,voxel::kDirt,voxel::kDirt};
                for(int i=0;i<6;++i){world.set(32,1,34+i,voxel::kDirt);world.set(32,2,34+i,targets[i]);}
                inventory.slots[0]={voxel::kStone,32};inventory.slots[1]={voxel::kPlank,32};inventory.slots[2]={voxel::kStick,32};
            }
        }
        for(auto& p:particles.items())p.life=0;
        session_ready=true;dirty_save=true;reset_view_budget();show(voxel::Screen::game);
    }
    void begin(pxa::Task<void> task) {
        if(!app_context)return;
        busy=true;ui_dirty=true;auto started=app_context->tasks().start(std::move(task));
        if(!started){busy=false;ui_status="失败";ui_dirty=true;}
    }
    pxa::Task<void> read_catalog() {
        std::array<std::byte,8> cfg{};
        auto saved=co_await app_context->storage().get("voxel.settings.v1",cfg);
        if(saved&&*saved==cfg.size())settings=voxel::decode_settings(cfg);
        std::array<std::byte,voxel::PadBytes{}.size()+2> pad_bytes{};
        auto stored=co_await app_context->storage().get("voxel.pad.v1",pad_bytes);
        if(stored&&*stored==pad_bytes.size()){
            voxel::PadBytes custom{};
            std::copy_n(pad_bytes.begin()+2,custom.size(),custom.begin());
            auto decoded=voxel::unpack_pad(custom);
            if(decoded.layout==voxel::PadLayout::custom)custom_pad=decoded;
            if(pad_bytes[0]<std::byte(voxel::PadLayout::custom))pad_map=voxel::preset(voxel::PadLayout(pad_bytes[0]));
            else if(pad_bytes[0]==std::byte(voxel::PadLayout::custom)&&custom_pad)pad_map=*custom_pad;
            if(pad_bytes[1]<=std::byte(voxel::StickMode::off))pad_map.sticks=voxel::StickMode(pad_bytes[1]);
        }
        refresh_pad_help();reset_view_budget();
        for(int i=0;i<voxel::kSaveSlots;++i){
            char key[24];std::snprintf(key,sizeof(key),"voxel.slot.%d",i);
            voxel::SaveHeader header{};auto got=co_await app_context->storage().get(key,header);
            if(got&&*got==header.size())if(auto state=voxel::decode_save(header))slot_generations[i]=state->generation;
        }
        catalog_ready=true;busy=false;ui_dirty=true;co_return pxa::Result<void>{};
    }
    pxa::Task<void> write_settings() {
        const auto cfg=voxel::encode_settings(settings);
        auto result=co_await app_context->storage().set("voxel.settings.v1",cfg);
        if(result){
            std::array<std::byte,voxel::PadBytes{}.size()+2> bindings{std::byte(pad_map.layout),std::byte(pad_map.sticks)};
            if(custom_pad){
                auto custom=voxel::pack_pad(*custom_pad);std::copy(custom.begin(),custom.end(),bindings.begin()+2);
            }
            result=co_await app_context->storage().set("voxel.pad.v1",bindings);
        }
        busy=false;ui_status=result?"保存成功":"保存失败";ui_dirty=true;co_return pxa::Result<void>{};
    }
    static void save_path(char* out,std::size_t n,int slot,std::uint32_t generation)noexcept {
        std::snprintf(out,n,"voxel-slot-%d-%c.bin",slot,(generation&1)?'b':'a');
    }
    static pxa::Result<void> write_all(pxa::File& file,std::span<const std::byte> bytes)noexcept {
        while(!bytes.empty()){auto n=file.write(bytes);if(!n)return std::unexpected(n.error());if(!*n)return std::unexpected(pxa::Error::internal);bytes=bytes.subspan(*n);}return {};
    }
    static pxa::Result<void> read_all(pxa::File& file,std::span<std::byte> bytes)noexcept {
        while(!bytes.empty()){auto n=file.read(bytes);if(!n)return std::unexpected(n.error());if(!*n)return std::unexpected(pxa::Error::protocol_error);bytes=bytes.subspan(*n);}return {};
    }
    static constexpr std::size_t kSaveChunkBytes=1024;
    // The read buffer belongs to the synchronous call, outside the SDK's
    // fixed-size coroutine slot used by save_slot().
    [[gnu::noinline]] static pxa::Result<void> verify_save_chunk(
            pxa::File& file,std::span<const std::byte> expected)noexcept {
        std::array<std::byte,kSaveChunkBytes> chunk;
        const auto observed=std::span{chunk}.first(expected.size());
        auto read=read_all(file,observed);
        if(read&&std::memcmp(observed.data(),expected.data(),expected.size())!=0)
            return std::unexpected(pxa::Error::protocol_error);
        return read;
    }
    pxa::Task<void> save_slot(int slot) {
        if(slot<0||slot>=voxel::kSaveSlots||!session_ready){busy=false;co_return std::unexpected(pxa::Error::bad_state);}
        std::uint32_t generation=slot_generations[slot]+1;if(!generation)generation=2;
        voxel::SaveState state;state.camera=camera;state.velocity=velocity_y;state.seed=world_seed;state.generation=generation;state.streaming=world.streaming();state.rich_terrain=world.rich_terrain();state.terrain_bytes=world.saved_blocks().size();state.blocks_hash=voxel::checksum(world.saved_blocks());state.inventory=inventory;state.selected=std::uint8_t(hotbar);state.flying=flying;state.survival=survival;
        auto header=voxel::encode_save(state);char path[32],key[24];save_path(path,sizeof(path),slot,generation);
        std::snprintf(key,sizeof(key),"voxel.slot.%d",slot);
        bool success=false,no_space=false;
        auto file=co_await app_context->fs().open(path,pxa::OpenMode::write|pxa::OpenMode::create|pxa::OpenMode::truncate);
        if(!file)no_space=file.error()==pxa::Error::quota_exceeded;
        if(file){
            auto written=write_all(*file,header);
            auto blocks=world.saved_blocks();
            for(std::size_t at=0;written&&at<blocks.size();at+=kSaveChunkBytes){
                written=write_all(*file,blocks.subspan(at,std::min(kSaveChunkBytes,blocks.size()-at)));
                {auto yielded=co_await app_context->clock().now();if(!yielded){written=std::unexpected(yielded.error());break;}}
            }
            if(written)written=write_all(*file,std::as_bytes(std::span{inventory.slots}));
            if (auto closed = file->close(); !closed) written = std::unexpected(closed.error());
            if(!written)no_space=written.error()==pxa::Error::quota_exceeded;
            if(written){
                // Verify each block range against the paused world before
                // atomically publishing the generation in Storage.
                auto verify=co_await app_context->fs().open(path);
                if(verify){
                    voxel::SaveHeader observed{};
                    auto read=read_all(*verify,observed);
                    for(std::size_t at=0;read&&at<blocks.size();at+=kSaveChunkBytes){
                        const auto expected=blocks.subspan(at,std::min(kSaveChunkBytes,blocks.size()-at));
                        read=verify_save_chunk(*verify,expected);
                        {auto yielded=co_await app_context->clock().now();if(!yielded){read=std::unexpected(yielded.error());break;}}
                    }
                    voxel::Inventory observed_inventory;
                    if(read)read=read_all(*verify,std::as_writable_bytes(std::span{observed_inventory.slots}));
                    std::byte extra{};auto eof=verify->read({&extra,1});
                    success=read&&observed==header&&observed_inventory==inventory&&eof&&!*eof;
                    if (auto closed = verify->close(); !closed) success = false;
                }
                if(success){auto committed=co_await app_context->storage().set(key,header);success=bool(committed);}
            }
        }
        if(success){slot_generations[slot]=generation;dirty_save=false;}
        busy=false;ui_dirty=true;ui_status=success?"保存成功":no_space?"空间不足":"保存失败";
        if(app_context){char msg[80];std::snprintf(msg,sizeof(msg),"VOXEL-SAVE slot=%d generation=%u ok=%u",slot,generation,unsigned(success));(void)app_context->log().write(pxa::LogLevel::info,msg);}
        co_return pxa::Result<void>{};
    }
    pxa::Task<void> load_slot(int slot) {
        bool success=false;
        if(slot>=0&&slot<voxel::kSaveSlots&&slot_generations[slot]){
            char path[32],key[24];save_path(path,sizeof(path),slot,slot_generations[slot]);std::snprintf(key,sizeof(key),"voxel.slot.%d",slot);
            voxel::SaveHeader committed{},header{};auto record=co_await app_context->storage().get(key,committed);
            auto file=co_await app_context->fs().open(path);
            if(record&&*record==committed.size()&&file){
                auto staged=world.load_staging();auto read=read_all(*file,header);
                auto state=voxel::decode_save(header);
                if(state)staged=staged.first(state->terrain_bytes);
                for(std::size_t at=0;read&&state&&header==committed&&at<staged.size();at+=kSaveChunkBytes){
                    read=read_all(*file,staged.subspan(at,std::min(kSaveChunkBytes,staged.size()-at)));
                    {auto yielded=co_await app_context->clock().now();if(!yielded){read=std::unexpected(yielded.error());break;}}
                }
                voxel::Inventory loaded_inventory;
                if(read&&state&&!state->legacy){auto payload=std::as_writable_bytes(std::span{loaded_inventory.slots}).first(state->inventory_bytes);read=read_all(*file,payload);if(read&&!voxel::decode_inventory(*state,payload))read=std::unexpected(pxa::Error::protocol_error);}
                std::byte extra{};auto eof=file->read({&extra,1});
                success=read&&state&&header==committed&&eof&&!*eof&&(state->streaming?voxel::World::valid_changes(staged):voxel::valid_saved_blocks(staged))&&voxel::checksum(staged)==state->blocks_hash;
                if (auto closed = file->close(); !closed) success = false;
                if(success&&state->streaming){
                    world.start_stream(state->seed,staged,state->rich_terrain);
                }else world.finish_load(success);

                if(success){camera=state->camera;velocity_y=state->velocity;world_seed=state->seed;inventory=state->inventory;hotbar=state->selected;survival=state->survival;reset_creatures();reset_view_budget();update_stream(true);flying=state->flying;if(!survival.enabled())settings.flight=flying;on_ground=false;session_ready=true;dirty_save=false;for(auto& p:particles.items())p.life=0;show(voxel::Screen::game);}
            }
        }
        busy=false;ui_dirty=true;ui_status=success?"":"存档损坏或读取失败";
        if(app_context){char msg[64];std::snprintf(msg,sizeof(msg),"VOXEL-LOAD slot=%d ok=%u",slot,unsigned(success));(void)app_context->log().write(pxa::LogLevel::info,msg);}
        co_return pxa::Result<void>{};
    }
    void menu_action(voxel::UiAction action,int argument=0) {
        using enum voxel::Screen;using A=voxel::UiAction;
        if(busy||initializing)return;
        switch(action){
        case A::new_game:
            if constexpr(VOXEL_PLAYTEST_SCENE)new_game();
            else show(new_mode);
            break;
        case A::sandbox:new_game(voxel::GameMode::sandbox);break;
        case A::survival:new_game(voxel::GameMode::survival);break;
        case A::pad_settings:show(pad_page);break;
        case A::pad_move:show(pad_move);break;
        case A::pad_buttons:show(pad_buttons);break;
        case A::pad_layout:{
            auto sticks=pad_map.sticks;
            auto next=(unsigned(pad_map.layout)+1)%(custom_pad?4u:3u);
            pad_map=next==unsigned(voxel::PadLayout::custom)?*custom_pad:voxel::preset(voxel::PadLayout(next));
            pad_map.sticks=sticks;refresh_pad_help();ui_dirty=true;break;
        }
        case A::stick_mode:
            pad_map.sticks=voxel::StickMode((unsigned(pad_map.sticks)+1)%5);
            cancel_controls();refresh_pad_help();ui_dirty=true;break;
        case A::bind_key:bind_index=argument;show(pad_capture);break;
        case A::graphics:show(graphics_page);break;
        case A::load_slots:slots_return=screen;show(load_slots);break;
        case A::save_slots:slots_return=pause;show(save_slots);break;
        case A::settings:settings_return=screen;show(settings_page);break;
        case A::resume:show(game);break;
        case A::title:show(dirty_save?confirm_title:title);break;
        case A::slot:
            if(screen==load_slots){if(slot_generations[argument]){ui_status="正在读取";begin(load_slot(argument));}}
            else{pending_slot=argument;if(slot_generations[argument])show(confirm_overwrite);else{ui_status="正在保存";begin(save_slot(argument));}}break;
        case A::confirm:
            if(screen==confirm_title){session_ready=false;show(title);}
            else{show(save_slots);ui_status="正在保存";begin(save_slot(pending_slot));}break;
        case A::back:
            if(screen==settings_page){show(settings_return);begin(write_settings());}
            else if(screen==pad_page){show(settings_page);begin(write_settings());}
            else if(screen==graphics_page)show(settings_page);
            else if(screen==pad_move||screen==pad_buttons)show(pad_page);
            else if(screen==pad_capture)show(bind_index<8?pad_move:pad_buttons);
            else if(screen==new_mode)show(title);
            else if(screen==load_slots||screen==save_slots)show(slots_return);
            else if(screen==confirm_overwrite)show(save_slots);
            else if(screen==confirm_title)show(pause);
            else show(game);break;
        case A::fly:if(session_ready&&survival.enabled())break;settings.flight=!settings.flight;if(session_ready){flying=settings.flight;velocity_y=0;dirty_save=true;}ui_dirty=true;break;
        case A::touch_mode:settings.tap_blocks=!settings.tap_blocks;ui_dirty=true;break;
        case A::sensitivity:settings.sensitivity=(settings.sensitivity+1)%3;ui_dirty=true;break;
        case A::invert:settings.invert_y=!settings.invert_y;ui_dirty=true;break;
        case A::distance:settings.auto_distance=!settings.auto_distance;reset_view_budget();ui_dirty=true;break;
        case A::quality:settings.quality=(settings.quality+1)%3;reset_view_budget();ui_dirty=true;break;
        case A::visibility:settings.view_range=(settings.view_range+1)%voxel::Settings::distances.size();reset_view_budget();ui_dirty=true;break;
        case A::effects:
            settings.effects=!settings.effects;
            if(!settings.effects)for(auto& p:particles.items())p.life=0;
            ui_dirty=true;break;
        case A::sound:settings.sound=!settings.sound;if(!settings.sound)stop_cues();ui_dirty=true;break;
        case A::auto_jump:settings.auto_jump=!settings.auto_jump;ui_dirty=true;break;
        case A::defaults:settings={};custom_pad.reset();pad_map=voxel::preset(voxel::PadLayout::xbox);refresh_pad_help();if(session_ready){flying=false;velocity_y=0;}reset_view_budget();ui_dirty=true;break;
        case A::quick_slot:hotbar=argument;ui_dirty=true;break;
        case A::recipe:{
            if(smelt_duration)break;
            const bool kiln=screen==furnace;
            const int count=kiln?std::size(voxel::smelting_inputs):std::size(voxel::recipes);
            const int step=argument<0?-1:1;
            if(recipe_index<0&&step<0)recipe_index=0;
            do{recipe_index=(recipe_index+count+step)%count;}
            while(!kiln&&screen==inventory&&(voxel::recipes[recipe_index].width>2||voxel::recipes[recipe_index].height()>2));
            crafting.clear();inventory_source=-1;ui_status="";ui_dirty=true;break;
        }
        case A::item:
            if(smelt_duration)break;
            recipe_index=-1;
            if(argument<0||argument>=voxel::kInventorySlots)break;
            if(inventory_source==argument)inventory_source=-1;
            else if(inventory_source<0||std::any_of(crafting.sources.begin(),crafting.sources.end(),[](int slot){return slot>=0;})){
                if(crafting.available(this->inventory,argument))inventory_source=argument;
            }else{if(this->inventory.transfer(inventory_source,argument))dirty_save=true;inventory_source=-1;}
            if(argument<kQuickCount)hotbar=argument;ui_dirty=true;break;
        case A::craft_cell:
            if(smelt_duration||argument<0||argument>=9||(screen!=inventory&&screen!=workbench&&screen!=furnace))break;
            if(screen==furnace&&argument!=0&&argument!=3)break;
            recipe_index=-1;
            if(inventory_source<0)crafting.sources[argument]=-1;
            else{
                (void)crafting.put(this->inventory,argument,inventory_source);
                if(!crafting.available(this->inventory,inventory_source))inventory_source=-1;
            }
            ui_status="";ui_dirty=true;break;
        case A::craft:{
            if(smelt_duration)break;
            if(recipe_index>=0&&!crafting.reserve_recipe(this->inventory,recipe_index,screen==furnace)){
                ui_status="物品不足";ui_dirty=true;break;
            }
            if(screen==furnace){
                if(crafting.smelt_result(this->inventory).count){
                    smelt_start=0;smelt_stage=0;smelt_duration=crafting.ingredient(this->inventory,3).block==voxel::kCoal?2000000u:3500000u;
                    ui_status="熔炼中";inventory_source=-1;
                }else ui_status="物品不足";
                ui_dirty=true;break;
            }
            const int side=screen==workbench?3:2;
            if(crafting.take_result(this->inventory,side)){dirty_save=true;inventory_source=-1;ui_status="完成";play_cue(voxel::Cue::craft);}
            else ui_status="物品不足或背包已满";
            ui_dirty=true;break;
        }
        default:break;
        }
    }
    void tick_furnace(std::uint64_t now)noexcept {
        if(!smelt_duration||!now)return;
        if(!smelt_start)smelt_start=now;
        if(now<smelt_start)return;
        const auto elapsed=now-smelt_start;
        if(elapsed>=smelt_duration){
            if(crafting.take_smelt(inventory)){dirty_save=true;ui_status="完成";play_cue(voxel::Cue::furnace);}
            else ui_status="物品不足或背包已满";
            smelt_duration=0;ui_dirty=true;
        }else{
            const auto stage=unsigned(elapsed*16/smelt_duration);
            if(stage!=smelt_stage){smelt_stage=stage;ui_dirty=true;}
        }
    }
    pxa::BackAction on_back() {
        using enum voxel::Screen;
        if(busy)return pxa::BackAction::stay;
        if(screen==title)return pxa::BackAction::close;
        if(screen==game)show(pause);
        else if(screen==pause)show(game);
        else menu_action(voxel::UiAction::back);
        return pxa::BackAction::stay;
    }
    pxa::Result<void> on_start(pxa::Context& ctx,std::span<const std::byte> config) {
        app_context=&ctx;
        if(auto metrics=pxa::ui::decode_start_display(config))display_environment=*metrics;
        apply_display(display_environment);
        return {};
    }
    pxa::Result<bool> on_event(pxa::Context&,const pxa::Event& event) {
        if(event.service==11&&event.opcode==0x8001){
            auto revoked=pxa::decode_permission_revoked(event);
            if(!revoked)return std::unexpected(revoked.error());
            if(revoked->name=="audio.playback"){audio.reset();audio_permission.reset();used_sound_tracks=0;pending_voice=wanted_break=cached_break=voxel::Cue::count;pending_strike=voxel::kAir;for(auto& clip:sound_assets)clip.reset();return true;}
        }
        if(event.service==3&&event.opcode==0x8002&&event.token==0){
            auto metrics=pxa::ui::decode_display_metrics(event.payload);
            if(!metrics)return std::unexpected(metrics.error());
            display_environment=*metrics;
            refresh_layout();return true;
        }return false;
    }
    void request_layout_orientation() noexcept {
        if constexpr(VOXEL_BENCH_SCENE||VOXEL_BENCH_DISTANCE)return;
        if(!app_context||orientation_requested||!voxel::needs_landscape(window_metrics))return;
        orientation_requested=bool(app_context->window().request_orientation(
            pxa::OrientationPreference::landscape));
    }

    void refresh_layout() noexcept {
        auto updated=display_environment;
        const auto merge=[](pxa::Insets& dst,const pxa::Insets& src){
            dst.left=std::max(dst.left,src.left);dst.top=std::max(dst.top,src.top);
            dst.right=std::max(dst.right,src.right);dst.bottom=std::max(dst.bottom,src.bottom);
        };
        if(window_metrics.logical_width&&window_metrics.logical_height){
            if(updated.width!=window_metrics.logical_width||updated.height!=window_metrics.logical_height){
                // Window and UI geometry events are separate. Old insets
                // cannot be applied to the newly rotated coordinate space.
                updated.safe={};updated.system_bars={};updated.system_gestures={};
                updated.corners={};updated.shape=0;
            }
            updated.width=window_metrics.logical_width;updated.height=window_metrics.logical_height;
            merge(updated.safe,window_metrics.safe_insets);
            merge(updated.safe,window_metrics.system_bar_insets);
        }
        merge(updated.safe,updated.system_bars);
        merge(updated.safe,updated.system_gestures);
        if(updated!=display)apply_display(updated);
    }

    void on_window_changed(const pxa::WindowMetrics& window) noexcept {
        if(window.revision<window_metrics.revision)return;
        window_metrics=window;
        refresh_layout();
        request_layout_orientation();
    }

    bool surface_matches_window() const noexcept {
        if(!renderer)return false;
        if constexpr(!VOXEL_BENCH_SCENE&&!VOXEL_BENCH_DISTANCE){
            if(font_size!=voxel::select_font_size(controls.text_scale))return false;
        }
        const auto& info=renderer->info();
        return !window_metrics.pixel_width||!window_metrics.pixel_height||
            (info.render_width==window_metrics.pixel_width&&info.render_height==window_metrics.pixel_height);
    }
