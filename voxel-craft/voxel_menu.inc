    void draw_menu(pxa::game::Renderer& target_renderer)noexcept {
        using enum voxel::Screen;using A=voxel::UiAction;
        auto frame=target_renderer.frame(commands);frame.clear({0x08e3});
        const float sx=float(target_renderer.info().render_width)/hud.width*16.f;
        const float sy=float(target_renderer.info().render_height)/hud.height*16.f;
        auto qx=[sx](float x){return std::int16_t(std::lround(x*sx));};
        auto qy=[sy](float y){return std::int16_t(std::lround(y*sy));};
        auto rectangle=[&](voxel::Rect r,std::uint16_t color){
            if(r.w<=0||r.h<=0)return;
            frame.quad({qx(r.x),qy(r.y),qx(r.x+r.w),qy(r.y),qx(r.x+r.w),qy(r.y+r.h),qx(r.x),qy(r.y+r.h)},{color});
        };
        auto picture=[&](voxel::Rect r,int u,int v,int w,int h){
            const pxa::game::Sprite sprite{
                std::int16_t(qx(r.x)/16),std::int16_t(qy(r.y)/16),
                std::uint16_t(std::max(1,int(qx(r.x+r.w)/16-qx(r.x)/16))),
                std::uint16_t(std::max(1,int(qy(r.y+r.h)/16-qy(r.y)/16))),
                std::uint16_t(u),std::uint16_t(v),std::uint16_t(w),std::uint16_t(h)};
            frame.sprites({kHudTexture},{&sprite,1},{.transparent_index0=true});
        };
        auto text=[&](std::string_view message,float x,float y,float scale){
            draw_text(frame,message,x,y,scale,sx,sy);
        };
        const int margin=std::max(4,int(7*controls.scale));
        const int safe_height=hud.height-int(display.safe.top+display.safe.bottom);
        const float font=controls.text_scale;
        const int footer_space=margin+int(std::ceil(12*font*.85f));
        const int gap=std::max(3,int(6*controls.scale));
        const int button_h=std::max(20,int(29*controls.scale));
        const int wanted=std::min(int(190*controls.scale),hud.width-2*margin);
        const int row_count=screen==settings_page?9:screen==pad_move?8:screen==pad_buttons?7:4;
        const int spacing=std::max(2,gap/2);
        const int head=std::max(int(32*controls.scale),int(std::ceil(17*font))+margin);
        const int small_h=std::max(10,std::min(int(28*controls.scale),
            (safe_height-2*margin-head-button_h-gap-(row_count-1)*spacing)/row_count));
        const int list_head=int((screen==title?66:screen==new_mode?45:43)*controls.scale);
        int group_h=0;
        switch(screen){
        case title:case new_mode:group_h=list_head+3*button_h+2*gap+margin;break;
        case pause:case load_slots:case save_slots:group_h=list_head+4*button_h+3*gap+margin;break;
        case pad_capture:group_h=head+2*button_h+gap+margin;break;
        case settings_page:case graphics_page:case pad_page:case pad_move:case pad_buttons:
            group_h=head+row_count*small_h+(row_count-1)*spacing+gap+button_h+margin;break;
        case confirm_title:case confirm_overwrite:
            group_h=head+int(24*font)+gap+2*button_h+gap+margin;break;
        default:break;
        }
        int top=controls.menu_top(group_h);
        const int bottom=hud.height-int(display.safe.bottom);
        menu_hit_count=0;
        const std::uint16_t panel=0x1126,edge=0x2b0a;
        const int stroke=std::max(1,int(std::lround(controls.scale)));
        voxel::Rect card;
        auto draw_card=[&](int height,int width){
            top=controls.menu_top(height);
            card=controls.menu_row(top,height,width);
            rectangle(card,panel);
            rectangle({card.x,card.y,card.w,stroke},edge);
        };
        if(group_h)draw_card(group_h,wanted+4*margin);
        auto row=[&](int y,int h){
            const int w=std::max(1,std::min(wanted,card.w-2*margin));
            return voxel::Rect{card.x+(card.w-w)/2,y,w,h};
        };
        auto centered=[&](std::string_view value,int y,float scale){
            const float available=std::max(1,card.w-2*margin);
            const float wanted_width=text_width(value,scale);
            if(wanted_width>available)scale*=available/wanted_width;
            text(value,card.x+(card.w-text_width(value,scale))/2.f,float(y),scale);
        };
        auto button=[&](voxel::Rect r,std::string_view label,A action,int arg=0,bool enabled=true,std::string_view value={}){
            enabled=enabled&&!busy&&!initializing;
            const bool pressed=enabled&&ui_pressed>=0&&unsigned(ui_pressed)==menu_hit_count;
            const bool primary=action==A::new_game||action==A::resume;
            const int border=std::max(1,std::min({stroke,r.w/4,r.h/4}));
            rectangle({r.x,r.y+border,r.w,r.h},0x0821);
            rectangle(r,enabled?(primary?0x452d:0x3a8d):0x2186);
            rectangle({r.x+border,r.y+border,r.w-2*border,r.h-2*border},
                enabled?(pressed?0x2b6c:primary?0x2369:0x1a49):0x1145);
            rectangle({r.x+border,r.y+r.h-2*border,r.w-2*border,border},enabled?0x1166:0x0904);
            const int icon=std::min(r.h-4*border,int(20*controls.scale));
            const bool decorated=icon>=12&&r.w>=5*icon&&(action==A::new_game||action==A::sandbox||action==A::survival||
                action==A::load_slots||action==A::save_slots||action==A::settings||action==A::resume);
            const int inset=std::max(3*border,int(9*controls.scale));
            const int icon_gap=decorated?std::max(2,int(4*controls.scale)):0;
            const float room=std::max(1,r.w-2*inset-(decorated?icon+icon_gap:0));
            const float units=text_width(label,1)+text_width(value,1)+(value.empty()?0:8);
            const float label_scale=std::min({font,std::max(1,r.h-4*border)/12.f,room/std::max(1.f,units)});
            const float label_w=text_width(label,label_scale);
            const float start_x=r.x+(r.w-label_w-(decorated?icon+icon_gap:0))/2.f;
            const float label_y=r.y+(r.h-12*label_scale)/2.f;
            if(decorated){
                const int index=(action==A::new_game||action==A::sandbox)?1:action==A::survival?0:
                    action==A::settings?5:action==A::resume?2:6;
                picture({int(std::lround(start_x)),r.y+(r.h-icon)/2,icon,icon},
                    (index%4)*32,32+(index/4)*32,32,32);
            }
            const auto ink=enabled?0xf7ff:0x8c95;
            if(value.empty()){
                draw_text(frame,label,start_x+(decorated?icon+icon_gap:0),label_y,label_scale,sx,sy,ink);
            }else{
                draw_text(frame,label,r.x+inset,label_y,label_scale,sx,sy,ink);
                draw_text(frame,value,r.x+r.w-inset-text_width(value,label_scale),label_y,label_scale,
                    sx,sy,enabled&&value!="关"?0xb752:0x8c95);
            }
            if(enabled&&!busy&&menu_hit_count<menu_hits.size())menu_hits[menu_hit_count++]={r,action,arg};
        };
        auto heading=[&](std::string_view name){centered(name,top+int(8*controls.scale),font*1.35f);};
        if(screen==title){
            const int y=top+int(66*controls.scale);
            const auto box=row(y,button_h);
            constexpr int logo_width=216,logo_height=48;
            const int logo_w=std::min(box.w,std::max(1,(y-top-2*stroke)*logo_width/logo_height));
            const int logo_h=std::max(1,(logo_w*logo_height+logo_width/2)/logo_width);
            picture({box.cx()-logo_w/2,top+(y-top-logo_h)/2,logo_w,logo_h},0,128,logo_width,logo_height);
            button(box,"新游戏",A::new_game);
            button(row(y+button_h+gap,button_h),"加载存档",A::load_slots);
            button(row(y+2*(button_h+gap),button_h),"设置",A::settings);
        }else if(screen==new_mode){
            int y=top+int(45*controls.scale);
            heading("选择模式");
            button(row(y,button_h),"沙盒模式",A::sandbox);y+=button_h+gap;
            button(row(y,button_h),"生存模式",A::survival);y+=button_h+gap;
            button(row(y,button_h),"返回",A::back);
        }else if(screen==pause){
            heading("游戏菜单");int y=top+list_head;
            for(auto entry:std::array{std::pair{"继续",A::resume},std::pair{"保存游戏",A::save_slots},std::pair{"设置",A::settings},std::pair{"返回标题",A::title}}){button(row(y,button_h),entry.first,entry.second);y+=button_h+gap;}
        }else if(screen==settings_page){
            heading("设置");
            int y=top+head;
            auto choice=[&](const char* label,A action,std::string_view value={},bool enabled=true){
                button(row(y,small_h),label,action,0,enabled,value);y+=small_h+spacing;
            };
            choice("画质设置",A::graphics);
            choice("手柄设置",A::pad_settings);
            const bool can_fly=!session_ready||!survival.enabled();
            choice("飞行模式",A::fly,can_fly?(settings.flight?"开":"关"):"生存模式",can_fly);
            choice("视角灵敏度",A::sensitivity,settings.sensitivity==0?"低":settings.sensitivity==1?"中":"高");
            choice("反转上下",A::invert,settings.invert_y?"开":"关");
            choice("触摸操作",A::touch_mode,settings.tap_blocks?"点按方块":"准星按键");
            choice("自动跳跃",A::auto_jump,settings.auto_jump?"开":"关");
            choice("音效",A::sound,settings.sound?"开":"关");
            choice("恢复默认",A::defaults);
            button(row(y-spacing+gap,button_h),"返回",A::back);
        }else if(screen==pad_page||screen==pad_move||screen==pad_buttons){
            int y=top+head;
            auto choice=[&](const char* label,A act,int arg=0,const char* value=""){
                button(row(y,small_h),label,act,arg,true,value);y+=small_h+spacing;
            };
            if(screen==pad_page){
                heading("手柄设置");
                constexpr const char* layouts[]={"Xbox","Switch","八键","自定"};
                constexpr const char* sticks[]={"左移右看","左看右移","左杆移动","左杆视角","关"};
                choice("按键布局",A::pad_layout,0,layouts[unsigned(pad_map.layout)]);
                choice("摇杆",A::stick_mode,0,sticks[unsigned(pad_map.sticks)]);
                choice("移动与视角",A::pad_move);
                choice("操作映射",A::pad_buttons);
            }else{
                heading(screen==pad_move?"移动与视角":"操作映射");
                const unsigned first=screen==pad_move?0:8,last=screen==pad_move?8:voxel::pad_count;
                const auto bindings = voxel::gameplay_bindings(pad_map, stick_presence);
                for(unsigned i=first;i<last;++i){char keys[40];voxel::binding_name(bindings.keys[i],keys);
                    choice(voxel::pad_labels[i],A::bind_key,i,keys);}
            }
            button(row(y-spacing+gap,button_h),"返回",A::back);
        }else if(screen==pad_capture){
            heading(voxel::pad_labels[bind_index]);
            centered(capture_invalid?"最多两个键 请重试":"按一个或两个键后松开",top+head,font*.9f);
            button(row(top+head+button_h+gap,button_h),"长按B取消",A::back);
        }else if(screen==graphics_page){
            heading("画质设置");
            int y=top+head;
            const char* quality[]={"流畅","均衡","精细"};
            char visibility[24];std::snprintf(visibility,sizeof(visibility),"%d 格",int(settings.max_distance()));
            auto choice=[&](const char* label,A action,std::string_view value){
                button(row(y,small_h),label,action,0,true,value);y+=small_h+spacing;
            };
            choice("画质",A::quality,quality[settings.quality]);
            choice("视距",A::visibility,visibility);
            choice("自动视距",A::distance,settings.auto_distance?"开":"关");
            choice("画面特效",A::effects,settings.effects?"开":"关");
            button(row(y-spacing+gap,button_h),"返回",A::back);
        }else if(screen==load_slots||screen==save_slots){
            heading(screen==load_slots?"加载存档":"保存游戏");int y=top+int(43*controls.scale);
            if(screen==save_slots&&world.streaming()){
                char usage[64];
                const auto bytes=world.saved_blocks().size();
                std::snprintf(usage,sizeof(usage),"已修改 %u 格  上限 %u",unsigned((bytes-8)/sizeof(voxel::TerrainEdit)),unsigned(voxel::kEditLimit));
                centered(usage,top+int(28*controls.scale),font*.85f);
            }
            for(int i=0;i<voxel::kSaveSlots;++i){char label[80];std::snprintf(label,sizeof(label),"存档 %d  %s",i+1,slot_generations[i]?"已有世界":"空槽位");button(row(y,button_h),label,A::slot,i,screen==save_slots||slot_generations[i]);y+=button_h+gap;}
            button(row(y,button_h),"返回",A::back);
        }else if(screen==confirm_title||screen==confirm_overwrite){
            heading(screen==confirm_title?"未保存更改":"覆盖存档");
            centered(screen==confirm_title?"放弃更改返回标题":"确定覆盖此存档",top+head,font);
            int y=top+head+int(24*font)+gap;
            button(row(y,button_h),screen==confirm_title?"放弃更改":"覆盖存档",A::confirm);y+=button_h+gap;
            button(row(y,button_h),"取消",A::back);
        }else if(screen==inventory||screen==workbench||screen==furnace){
            // Compact touch crafting: choose a stack, tap ingredient cells,
            // then take the preview. No inventory cache or extra Surface.
            const int side=screen==workbench?3:2;
            const int space=std::max(1,int(2*controls.scale));
            const int column_gap=int(24*controls.scale);
            const int header=std::max(int(40*controls.scale),int(std::ceil(30*font))+margin);
            const bool wide=hud.width>=600&&hud.width*4>hud.height*5;
            int cell=std::max(8,int((wide?29:22)*controls.scale));
            int bag_width,craft_width,columns,bag_offset,height;
            bool two_columns;
            for(;;){
                bag_width=9*cell+8*space;craft_width=(side+3)*(cell+space)-space;
                columns=craft_width+column_gap+bag_width;
                two_columns=wide&&columns+4*margin<=hud.width-int(display.safe.left+display.safe.right);
                bag_offset=two_columns?0:side*(cell+space)+margin;
                height=header+bag_offset+4*(cell+space)+space+2*margin;
                const auto bounds=controls.menu_row(controls.menu_top(height),height,
                    (two_columns?columns:bag_width)+4*margin);
                if(cell<=8||(height<=safe_height-2*footer_space&&bounds.w>=(two_columns?columns:bag_width)+2*margin))break;
                --cell;
            }
            draw_card(height,(two_columns?columns:bag_width)+4*margin);
            const int grid_y=top+header;
            auto icon=[&](voxel::ItemStack stack,voxel::Rect r,bool selected){
                rectangle(r,selected?0xef08:0x3a8a);
                rectangle({r.x+1,r.y+1,r.w-2,r.h-2},0x1126);
                if(stack.count){
                    if(stack.block>=voxel::kStick)voxel::draw_tool_icon(frame,stack.block,r.x+2,r.y+2,r.w-4,r.h-4);
                    else{
                    const auto texture=voxel::block_info(stack.block).texture[1];
                    std::array<pxa::game::Vertex,4> q{{
                        {.x_q4=qx(r.x+3),.y_q4=qy(r.y+3),.u_q4=0,.v_q4=0,.light=0,.depth_q8=1},
                        {.x_q4=qx(r.x+r.w-3),.y_q4=qy(r.y+3),.u_q4=256,.v_q4=0,.light=0,.depth_q8=1},
                        {.x_q4=qx(r.x+r.w-3),.y_q4=qy(r.y+r.h-3),.u_q4=256,.v_q4=256,.light=0,.depth_q8=1},
                        {.x_q4=qx(r.x+3),.y_q4=qy(r.y+r.h-3),.u_q4=0,.v_q4=256,.light=0,.depth_q8=1}}};
                    frame.textured_quad({texture},q,{.affine_uv=true,.painter=true,.transparent_index0=true});
                    }
                    if(stack.wear){const int width=std::max(1,int((r.w-4)*unsigned(stack.wear)/voxel::tool_life(stack.block)));rectangle({r.x+2,r.y+r.h-3,r.w-4,1},0x4208);rectangle({r.x+2,r.y+r.h-3,width,1},0x87e0);}
                    if(stack.count>1){char count[4];std::snprintf(count,sizeof(count),"%u",unsigned(stack.count));float small=font*.68f;text(count,r.x+r.w-text_width(count,small)-2,r.y+r.h-12*small,small);}
                }
            };
            auto hit=[&](voxel::Rect r,A action,int index){if(menu_hit_count<menu_hits.size())menu_hits[menu_hit_count++]={r,action,index};};
            const int craft_x=card.x+(card.w-(two_columns?columns:craft_width))/2;
            const int bag_x=two_columns?craft_x+craft_width+column_gap:card.x+(card.w-bag_width)/2;
            const int bag_y=grid_y+bag_offset;
            const int quick_y=bag_y+3*(cell+space)+space;
            const bool kiln=screen==furnace;
            heading(kiln?"熔炉":screen==workbench?"工作台":"背包");
            const float caption=font*.8f,caption_y=grid_y-12*caption-std::max(1,space);
            text(kiln?"熔炼":"合成",craft_x+(side*(cell+space)-space-text_width("合成",caption))/2.f,caption_y,caption);
            for(int y=0;y<side;++y)for(int x=0;x<side;++x){
                voxel::Rect r{craft_x+x*(cell+space),grid_y+y*(cell+space),cell,cell};
                if(kiln&&x==1){
                    text(y==0?"原料":"燃料",r.x,r.cy()-6*caption,caption);continue;
                }
                auto stack=crafting.ingredient(this->inventory,y*3+x);
                if(recipe_index>=0&&!smelt_duration){
                    const auto id=kiln?(y==0?voxel::smelting_inputs[recipe_index]:std::uint8_t(voxel::kCoal)):voxel::recipes[recipe_index].cell(x,y);
                    stack={id,std::uint8_t(id!=0)};
                }
                icon(stack,r,false);hit(r,A::craft_cell,y*3+x);
            }
            const int middle=grid_y+(side*(cell+space)-space-cell)/2;
            voxel::Rect output{craft_x+(side+2)*(cell+space),middle,cell,cell};
            const int arrow_cx=(craft_x+side*(cell+space)-space+output.x)/2;
            const int unit=std::max(1,cell/12),arrow_y=middle+cell/2;
            rectangle({arrow_cx-4*unit,arrow_y-unit,6*unit,2*unit},0xad55);
            for(int i=0;i<3;++i)
                rectangle({arrow_cx+(i+1)*unit,arrow_y-(3-i)*unit,unit,2*(3-i)*unit},0xad55);
            auto product=kiln?crafting.smelt_result(this->inventory):crafting.result(this->inventory,side);
            if(recipe_index>=0)product=kiln?voxel::ItemStack{voxel::smelted(voxel::smelting_inputs[recipe_index]),1}:voxel::recipes[recipe_index].product();
            const char* output_name=product.count?voxel::item_name(product.block):"产物";
            text(output_name,output.cx()-text_width(output_name,caption)/2,caption_y,caption);
            icon(product,output,false);hit(output,A::craft,0);
            if(kiln&&smelt_duration&&settings.effects){
                for(int i=0;i<3;++i){
                    const int phase=(int(smelt_stage)+5*i)%12;
                    const int x=arrow_cx+(i-1)*3*unit;
                    rectangle({x,arrow_y-(4+phase/2)*unit,unit,unit},phase<6?0xffad:0xfd03);
                }
            }
            if(smelt_duration)rectangle({output.x,output.y+output.h-3,output.w*int(smelt_stage)/16,3},0xfd20);
            rectangle({bag_x-space-2,bag_y-space-2,9*cell+10*space+4,4*(cell+space)+space+4},0x1025);
            const char* bag_name=inventory_source>=0?voxel::item_name(this->inventory.slots[inventory_source].block):"";
            if(two_columns){
                const char* label=*bag_name?bag_name:"物品";
                text(label,bag_x+(bag_width-text_width(label,caption))/2.f,caption_y,caption);
            }
            else if(inventory_source>=0&&*bag_name)centered(bag_name,quick_y+cell+space,caption);
            for(int i=0;i<voxel::kBagCount;++i){
                const int index=i+kQuickCount;auto stack=this->inventory.slots[index];stack.count=crafting.available(this->inventory,index);
                voxel::Rect r{bag_x+(i%9)*(cell+space),bag_y+(i/9)*(cell+space),cell,cell};
                icon(stack,r,index==inventory_source);hit(r,A::item,index);
            }
            const int quick_x=bag_x;
            for(int i=0;i<kQuickCount;++i){
                auto stack=this->inventory.slots[i];stack.count=crafting.available(this->inventory,i);
                voxel::Rect r{quick_x+i*(cell+space),quick_y,cell,cell};
                icon(stack,r,i==inventory_source||i==hotbar);hit(r,A::item,i);
            }
            const int close_w=std::max(24,int(36*controls.scale)),close_h=std::max(16,int(20*controls.scale));
            const voxel::Rect close{card.x+card.w-margin-close_w,top+std::max(2,margin/2),close_w,close_h};
            button(close,"返回",A::back);
            button({card.x+margin,close.y,close.w,close.h},"配方",A::recipe);
#if VOXEL_VALIDATE
            if(app_context){char msg[240];std::snprintf(msg,sizeof(msg),"VOXEL-CRAFT side=%d cell=%d space=%d grid=%d,%d bag=%d,%d quick=%d,%d output=%d,%d back=%d,%d",side,cell,space,craft_x,grid_y,bag_x,bag_y,quick_x,quick_y,output.cx(),output.cy(),close.cx(),close.cy());(void)app_context->log().write(pxa::LogLevel::info,msg);}
#endif
        }
        const int footer_y=std::min(bottom-footer_space,card.y+card.h+gap);
        if(busy||*ui_status)centered(ui_status,footer_y,font*.85f);
        else if(controller_navigation&&(screen==inventory||screen==workbench||screen==furnace))
            centered(pad_map.layout==voxel::PadLayout::compact?"方向键选配方 A确定":"SELECT L R  配方",footer_y,font*.85f);
        // Draw last, entirely inside the target: all four edges remain visible.
        if(menu_hit_count&&(menu_focus<0||unsigned(menu_focus)>=menu_hit_count))
            menu_focus=(screen==confirm_title||screen==confirm_overwrite)?int(menu_hit_count)-1:0;
        if(controller_navigation&&menu_hit_count){
            const voxel::Rect r=menu_hits[menu_focus].rect;
            const int stroke=std::min({2,r.w/2,r.h/2});
            rectangle({r.x,r.y,r.w,stroke},0xfd20);
            rectangle({r.x,r.y+r.h-stroke,r.w,stroke},0xfd20);
            rectangle({r.x,r.y,stroke,r.h},0xfd20);
            rectangle({r.x+r.w-stroke,r.y,stroke,r.h},0xfd20);
        }
        const auto submitted=frame.submit();ui_dirty=!submitted;
        if(!submitted&&submitted.error()!=pxa::Error::would_block&&app_context){char error[80];std::snprintf(error,sizeof(error),"Menu draw failed: %d bytes=%u",int(submitted.error()),unsigned(frame.bytes_used()));(void)app_context->log().write(pxa::LogLevel::error,error);}
#if VOXEL_VALIDATE
        if(app_context&&menu_hit_count){
            const auto first=menu_hits[0].rect,last=menu_hits[menu_hit_count-1].rect;
            char metrics[200];std::snprintf(metrics,sizeof(metrics),"VOXEL-DISPLAY pixels=%d,%d density=%u scale_milli=%d title_top=%d first=%d,%d last=%d,%d",
                hud.width,hud.height,unsigned(display.density_q16),int(controls.scale*1000),controls.title_top(),first.cx(),first.cy(),last.cx(),last.cy());
            (void)app_context->log().write(pxa::LogLevel::info,metrics);
        }
        if(app_context){char message[200];int n=std::snprintf(message,sizeof(message),"VOXEL-UI screen=%u busy=%u slots=%u fly=%u font=%d button=%d menu=%d,%d bag=%d,%d hits=%u audio=%u",unsigned(screen),unsigned(busy),unsigned(bool(slot_generations[0]))|(unsigned(bool(slot_generations[1]))<<1)|(unsigned(bool(slot_generations[2]))<<2),unsigned(flying),font_size,hud.button,controls.menu.cx(),controls.menu.cy(),controls.bag.cx(),controls.bag.cy(),menu_hit_count,unsigned(bool(audio)));if(n>0&&n<int(sizeof(message)))(void)app_context->log().write(pxa::LogLevel::info,std::string_view(message,n));}
#endif
    }
