// SPDX-License-Identifier: MIT
#include "../episodes.hpp"
#include <cassert>
#include <iostream>
using namespace bili;
static JsonValue json(std::string_view s){return {reinterpret_cast<const uint8_t*>(s.data()),s.size()};}
int main(){
    Video parent;
    std::strcpy(parent.bvid,"BV1J4411v7g6");std::strcpy(parent.title,"正片");
    parent.cid=3;parent.duration=120;
    apply_access(parent,json(R"({"redirect_url":"https://www.bilibili.com/bangumi/play/ep424866?theme=movie","rights":{"pay":1}})"));
    assert(parent.ep_id==424866&&parent.paid);
    assert(!redirected_episode(json(R"({"redirect_url":"https://other.invalid/bangumi/play/ep99"})")));
    assert(!redirected_episode(json(R"({"redirect_url":"https://www.bilibili.com/bangumi/play/ep42a"})")));
    auto trial=json(R"({"code":0,"result":{"status":13,"has_paid":false,"is_preview":1,"durl":[{}]}})");
    assert(std::strstr(playback_restriction(trial,parent,true),"当前账号"));
    assert(std::strstr(playback_restriction(trial,parent,false),"登录"));
    auto member=json(R"({"code":0,"result":{"status":13,"has_paid":false,"is_preview":0,"dash":{}}})");
    assert(!playback_restriction(member,parent,true));
    assert(!playback_restriction(member,parent,false)); // Trust the play response, not a badge.
    assert(std::strstr(playback_restriction(json(R"({"code":0,"result":{"is_drm":true}})"),parent,true),"DRM"));
    assert(std::strstr(playback_restriction(json(R"({"code":-1,"message":"地区限制"})"),parent,true),"地区"));
    auto season=json(R"({"code":0,"result":{"title":"正片","episodes":[{"id":4,"cid":22,"bvid":"BV1J4411v7g6","title":"1","long_title":"初见","duration":48000},{"cid":0,"id":9}],"section":[)");
    auto episodes=parse_episodes(season_episodes(season));
    assert(episodes.size()==1&&episodes[0].duration==48&&episodes[0].id==4);
    assert(!season_episodes(json(R"({"code":0,"result":{"episodes":[{"id":1})")));
    assert(!season_episodes(json(R"({"code":-1,"result":{"episodes":[]}})")));
    std::vector<Video> rows;
    episodes.resize(37,episodes.front());
    assert(episode_page(episodes,1,rows)&&rows.size()==32);
    assert(!episode_page(episodes,2,rows)&&rows.size()==5&&rows[0].ep_id==4);
    assert(!episode_page(episodes,0,rows)&&rows.empty());
    parent.ep_id=0;
    rows=video_parts(json(R"({"pages":[{"cid":3,"part":"上"},{"cid":4,"part":"下"}],"ugc_season":{"sections":[{"episodes":[{"bvid":"BV1J4411v7g6","cid":3,"title":"重复"},{"bvid":"BV15eUezZEN6","cid":7,"title":"番外"}]}]}})"),parent);
    assert(rows.size()==3&&rows[2].cid==7&&!std::strcmp(rows[2].bvid,"BV15eUezZEN6"));
    add_chapters(rows,json(R"({"cid":3,"view_points":[{"from":0,"content":"片头"},{"from":19,"content":"第一章"},{"from":19,"content":"重复"},{"from":135,"content":"越界"}]})"),parent);
    assert(rows.size()==5&&rows[3].chapter&&!rows[3].start_sec&&rows[4].start_sec==19);
    add_chapters(rows,json(R"({"cid":44,"view_points":[{"from":1,"content":"其他分 P"}]})"),parent);
    assert(rows.size()==5);
    std::cout<<"Episode selection, chapters and account playback restrictions passed\n";
}
