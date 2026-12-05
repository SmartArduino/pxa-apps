    voxel::Survival survival;
    std::array<voxel::Creature,8> creatures{};
    float creature_spawn = 0;
    bool swim_held = false;
    int swim_pointer = -1;

    bool water_at(float x,float y,float z)const noexcept {
        const int level=int(std::floor(y));
        return y-level<world.water_height(int(std::floor(x)),level,int(std::floor(z)));
    }

    float swim_surface() const noexcept {
        const int x=int(std::floor(camera.x)),z=int(std::floor(camera.z));
        int y=int(std::floor(camera.y+.45f));
        float depth=world.water_height(x,y,z);
        while(depth==1.f && y+1<voxel::kWorldY){
            const float above=world.water_height(x,y+1,z);
            if(above==0)break;
            ++y;depth=above;
        }
        return y+depth;
    }

    void reset_creatures() noexcept {
        pending_voice=voxel::Cue::count;creatures={};creature_spawn=0;step_distance=water_tick=splash_wait=0;water_known=false;animal_call_in=5;
    }

    void update_creatures(float dt) noexcept {
        if constexpr(VOXEL_PLAYTEST_SCENE)return;
        using namespace voxel;
        const bool hostile=survival.enabled()&&survival.night();
        const auto height_at=[&](int x,int z) {
            const int y=world.highest_block(x,z);
            const auto ground=world.at(x,y,z);
            if(ground==kAir||ground==kWood||ground==kLeaves||ground==kCactus||
                world.at(x,y+1,z)!=kAir||y+2>=kWorldY)return -1;
            return y+1;
        };
        for(auto& mob:creatures){
            mob.flash=std::max(0.f,mob.flash-dt);
            if(!mob.active()&&!mob.loot)continue;
            const float dx=camera.x-mob.x,dz=camera.z-mob.z,distance=dx*dx+dz*dz;
            if(mob.loot){
                if(distance>28*28)mob={};
                else if(distance<1.4f*1.4f && std::abs(camera.y-mob.y)<1.6f && collect(mob.loot)){
                    mob={};dirty_save=true;
                }
                continue;
            }
            const bool crawler=mob.kind==CreatureKind::crawler;
            if(distance>28*28||(crawler&&!hostile)){mob={};continue;}
            mob.produce_wait=std::max(0.f,mob.produce_wait-dt);
            mob.recoil=std::max(0.f,mob.recoil-dt);
            const bool chasing=crawler&&distance<100&&std::fabs(camera.y-mob.y)<2.1f;
            const bool fleeing=!crawler&&mob.recoil>0;
            mob.stride=std::max(0.f,mob.stride-6.f*dt);
            if(chasing||fleeing)mob.rest=0;
            else if(mob.rest>0){mob.rest=std::max(0.f,mob.rest-dt);continue;}
            if(mob.recoil>0&&!fleeing)continue;
            if((chasing||fleeing)&&distance>.01f){
                const float inv=(fleeing?-1.f:1.f)/std::sqrt(distance);
                mob.dx=dx*inv;mob.dz=dz*inv;
            }else if((mob.think-=dt)<=0){
                constexpr float diagonal=.70710678f;
                constexpr float headings[8][2]={{1,0},{-1,0},{0,1},{0,-1},
                    {diagonal,diagonal},{-diagonal,diagonal},{diagonal,-diagonal},{-diagonal,-diagonal}};
                const auto choice=next_random();
                const auto& heading=headings[choice&7];
                mob.dx=heading[0];mob.dz=heading[1];
                mob.think=1.2f+random_unit()*2.4f;
                if(!crawler && (choice&24)==0){mob.rest=.65f+float((choice>>5)&3)*.22f;continue;}
            }
            if(chasing&&distance<.95f*.95f&&std::fabs(camera.y-mob.y)<1.1f){
                survival.damage(1);
                continue;
            }
            const float speed=(chasing?2.f:fleeing?1.75f:.72f)*dt;
            const float x=mob.x+mob.dx*speed,z=mob.z+mob.dz*speed;
            constexpr float radius=.35f;
            if(x<radius||x>=world.chunks_across()*kChunkSize-radius||z<radius||z>=world.chunks_across()*kChunkSize-radius){mob.think=0;continue;}
            const int y=height_at(int(x),int(z));
            if(y<0||std::fabs(float(y)-mob.y)>1.01f){mob.think=0;continue;}
            bool blocked=false;
            for(int bz=int(z-radius);bz<=int(z+radius);++bz)
                for(int bx=int(x-radius);bx<=int(x+radius);++bx)
                    blocked|=world.solid(bx,y,bz)||world.at(bx,y,bz)==kWater;
            if(!blocked){
                mob.x=x;mob.y=float(y);mob.z=z;
                mob.gait+=speed*(mob.kind==CreatureKind::hen?2.6f:1.45f);
                mob.gait-=std::floor(mob.gait);
                mob.stride=std::min(1.f,mob.stride+12.f*dt);
            }
            else mob.think=0;
        }
        if(audio&&settings.sound&&(animal_call_in-=dt)<=0){
            animal_call_in=9;
            const Creature* nearby=nullptr;
            float closest=16.f*16.f;
            for(const auto& mob:creatures){
                if(!mob.active()||(mob.kind!=CreatureKind::sheep&&mob.kind!=CreatureKind::hen))continue;
                const float dx=mob.x-camera.x,dy=mob.y+.5f-camera.y-kEyeHeight,dz=mob.z-camera.z;
                const float distance=dx*dx+dy*dy+dz*dz;
                if(distance<closest){closest=distance;nearby=&mob;}
            }
            if(nearby)play_cue(nearby->kind==CreatureKind::sheep?Cue::sheep:Cue::hen,voxel::distance_attenuation(closest,16.f));
        }
        creature_spawn-=dt;
        if(creature_spawn>0)return;
        creature_spawn=.7f;
        if(!world.in_bounds(int(std::floor(camera.x)),0,int(std::floor(camera.z))))return;
        const auto free=std::find_if(creatures.begin(),creatures.end(),[](const auto& m){return !m.active()&&!m.loot&&m.flash<=0;});
        if(free==creatures.end())return;
        constexpr CreatureKind passive[]={CreatureKind::grazer,CreatureKind::sheep,CreatureKind::pig,CreatureKind::hen};
        const auto choice=next_random();
        const auto kind=hostile&&(choice&4)?CreatureKind::crawler:passive[choice&3];
        const auto count=std::count_if(creatures.begin(),creatures.end(),[&](const auto& m){return m.active()&&m.kind==kind;});
        if(count>=4)return;
        for(int i=0;i<12;++i){
            const int x=int(camera.x)+int(next_random()%25)-12;
            const int z=int(camera.z)+int(next_random()%25)-12;
            if(!world.in_bounds(x,0,z))continue;
            const float dx=x+.5f-camera.x,dz=z+.5f-camera.z;
            const float min_range=kind==CreatureKind::crawler?7.f:4.f;
            if(dx*dx+dz*dz<min_range*min_range)continue;
            const int y=height_at(x,z);
            if(y<0||std::fabs(float(y)-camera.y)>5.f)continue;
            *free={.kind=kind,.x=x+.5f,.y=float(y),.z=z+.5f,.health=std::uint8_t(kind==CreatureKind::crawler?3:2)};
            break;
        }
    }

    voxel::Creature* aimed_creature(const voxel::RayHit& block,pxa::game3d::Vec3 direction) noexcept {
        const pxa::game3d::Vec3 eye{camera.x,camera.y+kEyeHeight,camera.z};
        constexpr float reach=3.4f;
        float limit=block.hit?std::min(reach,block.distance):reach;
        voxel::Creature* result=nullptr;
        for(auto& mob:creatures)if(mob.active()){
            if(std::fabs(mob.x-eye.x)>4.2f||std::fabs(mob.z-eye.z)>4.2f)continue;
            for(auto box:voxel::creature_boxes(mob)){
                constexpr float pad=.11f;
                box.lo.x-=pad;box.hi.x+=pad;box.lo.z-=pad;box.hi.z+=pad;
                box.lo.y-=.04f;box.hi.y+=pad;
                const float distance=voxel::creature_ray(box,eye,direction,limit);
                if(distance<limit){limit=distance;result=&mob;}
            }
        }
        return result;
    }

    bool can_use_creature(const voxel::Creature& mob)const noexcept {
        using namespace voxel;
        return (mob.kind==CreatureKind::sheep&&selected_block()==kShears)||
               (mob.kind==CreatureKind::hen&&(!selected_block()||selected_block()==kEgg));
    }
    void interact_creature(voxel::Creature& mob) noexcept {
        using namespace voxel;
        const bool shear=mob.kind==CreatureKind::sheep&&selected_block()==kShears;
        if(can_use_creature(mob)){
            if(mob.produce_wait>0)return;
            if(!collect(shear?std::uint8_t(kWool):std::uint8_t(kEgg))){hint("背包已满");return;}
            if(shear)inventory.damage(hotbar);
            mob.produce_wait=shear?45.f:30.f;dirty_save=true;
            if(shear){
                emit_chips(mob.x,mob.y+.6f,mob.z,kWool,4+2*settings.quality,.65f);
                play_cue(Cue::shears,sound_loss({mob.x,mob.y+.5f,mob.z},12.f));
            }
            play_cue(shear?Cue::sheep:Cue::hen,sound_loss({mob.x,mob.y+.5f,mob.z},16.f));animal_call_in=9;
        }else attack(mob);
    }

    void attack(voxel::Creature& mob) noexcept {
        if(!mob.active()||mob.recoil>0)return;
        const int loss=sound_loss({mob.x,mob.y+.5f,mob.z},10.f);
        if(loss>=0 && !play_cue(voxel::Cue::hit_animal,loss))play_effect(voxel::kWood,0,loss);
        mob.flash=.24f;ui_dirty=true;animal_call_in=9;hurt_voice(mob);
        const unsigned damage=voxel::tool_kind(selected_block())==voxel::Tool::axe?2:1;
        const auto drop=mob.kind==voxel::CreatureKind::crawler?std::uint8_t(voxel::kBerry):std::uint8_t(voxel::kMeat);
        if(mob.health<=damage){
            if(!collect(drop)){mob.loot=drop;hint("背包已满");}
            mob.health=0;
        }else{
            mob.health-=damage;
            mob.recoil=.50f;
        }
        inventory.damage(hotbar);dirty_save=true;
        emit_chips(mob.x,mob.y+.45f,mob.z,voxel::kWool,3+settings.quality,.65f,0,1,0);
    }
