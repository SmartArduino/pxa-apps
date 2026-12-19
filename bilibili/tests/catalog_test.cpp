// SPDX-License-Identifier: MIT
#include "../catalog.hpp"
#include <cassert>
#include <fstream>
#include <iterator>
#include <cstdio>
int main(int argc,char **argv) {
    bili::SearchHistory searches;
    for(unsigned i=0;i<10;++i)searches.put("搜索 "+std::to_string(i));
    searches.put("搜索 8");assert(searches.terms.size()==8&&searches.terms.front()=="搜索 8");
    auto search_bytes=searches.encode();assert(search_bytes.size()<=bili::library_budget);bili::SearchHistory restored_searches;
    assert(restored_searches.decode(search_bytes.data(),search_bytes.size())&&restored_searches.terms==searches.terms);
    search_bytes[8]=0;assert(!restored_searches.decode(search_bytes.data(),search_bytes.size())&&restored_searches.terms==searches.terms);
    searches.terms.clear();search_bytes=searches.encode();assert(restored_searches.decode(search_bytes.data(),search_bytes.size())&&restored_searches.terms.empty());
    char id[13]{};assert(bili::extract_id("https://www.bilibili.com/video/BV1J4411v7g6?p=1",id));
    assert(!std::strcmp(id,"BV1J4411v7g6"));assert(!bili::extract_id("BV1J4411v7g6x",id));
    assert(!bili::video_id("BV1J4411v7g!"));
    assert(bili::plain_title("<em class=\"keyword\">ESP32</em> &amp; PXA") == "ESP32 & PXA");
    assert(bili::seconds(" 829:29")==49769 && bili::seconds("1:02:03")==3723);
    assert(!bili::seconds("1:2:3:4") && !bili::seconds("999999999999999999"));
    char url[320];assert(bili::picture_url("//i0.hdslb.com/bfs/archive/test.jpg",url,sizeof(url)));
    assert(!std::strcmp(url,"https://i0.hdslb.com/bfs/archive/test.jpg@320w_180h_1c.jpg"));
    assert(bili::picture_url("//i0.hdslb.com/bfs/archive/test.jpg",url,sizeof(url),bili::PictureSize::small));
    assert(!std::strcmp(url,"https://i0.hdslb.com/bfs/archive/test.jpg@160w_90h_1c.jpg"));
    assert(bili::picture_url("//i0.hdslb.com/bfs/archive/test.jpg",url,sizeof(url),bili::PictureSize::compact_card));
    assert(!std::strcmp(url,"https://i0.hdslb.com/bfs/archive/test.jpg@144w_80h_1c.jpg"));
    assert(bili::picture_url("http://i1.hdslb.com/bfs/face/up.png",url,sizeof(url),bili::PictureSize::avatar));
    assert(!std::strcmp(url,"https://i1.hdslb.com/bfs/face/up.png@64w_64h_1c.jpg"));
    assert(bili::picture_url("http://i0.hdslb.com/bfs/a.jpg",url,sizeof(url)));
    assert(!bili::picture_url("https://i0.hdslb.com.evil/a.jpg",url,sizeof(url)));
    assert(!bili::picture_url("https://a@i0.hdslb.com/a.jpg",url,sizeof(url)));
    assert(!bili::picture_url("file:///tmp/a",url,sizeof(url)));
    assert(!bili::picture_url("https://i0.hdslb.com/a\r\nb",url,sizeof(url)));
    const char json[]=R"({"code":0,"data":{"result":[{"bvid":"BV1J4411v7g6","title":"<em>测试</em> &amp; 视频","author":"UP","pic":"//i0.hdslb.com/a.jpg","upic":"//i2.hdslb.com/face.png","duration":"1:02","play":12345}]}})";
    auto list=bili::parse_list({reinterpret_cast<const uint8_t*>(json),sizeof(json)-1},true);
    assert(list.size()==1 && list[0].duration==62 && list[0].views==12345 && !std::strcmp(list[0].title,"测试 & 视频"));
    assert(!std::strcmp(list[0].avatar,"https://i2.hdslb.com/face.png"));
    bili::Library library;for(unsigned i=0;i<10;++i){auto video=list[0];video.bvid[11]=char('0'+i);video.cid=1000+i;library.put(video,i*10);}
    assert(library.records.size()==6 && library.records.front().position==90);
    auto bytes=library.encode();assert(bytes.size()<=bili::library_budget);
    bili::Library restored;assert(restored.decode(bytes.data(),bytes.size()) && restored.records.size()==6);
    assert(restored.records.front().video.cid==1009 && restored.records.front().position==90 && restored.find("BV1J4411v7g9"));
    for(int version:{1,2}){
        const size_t stride=version==1?293:301;
        std::vector<uint8_t> legacy(8+stride);
        std::memcpy(legacy.data(),version==1?"BLY1":"BLY2",4);legacy[4]=1;
        std::memcpy(legacy.data()+8,bytes.data()+8,21);
        std::memcpy(legacy.data()+8+21,"archived",9);
        if(version==2)legacy[8+293]=42;
        bili::Library migrated;assert(migrated.decode(legacy.data(),legacy.size()));
        assert(migrated.records.front().video.cid==(version==1?0:42));
        assert(migrated.encode().size()<=bili::library_budget);
    }
    bili::Library covers;
    auto sample=list.front();
    std::strcpy(sample.pic,"https://i2.hdslb.com/bfs/archive/0123456789abcdef0123456789abcdef01234567.webp");
    for(unsigned i=0;i<6;++i){sample.bvid[11]=char('0'+i);covers.put(sample,10+i);}
    auto packed=covers.encode();
    assert(packed.size()==920&&covers.decode(packed.data(),packed.size()));
    assert(covers.records.size()==6&&!std::strcmp(covers.records[5].video.pic,sample.pic));
    for(unsigned i=0;i<8;++i)searches.put(std::string(191,char('a'+i)));
    auto full=searches.encode();assert(full.size()<=bili::library_budget&&restored_searches.decode(full.data(),full.size()));
    assert(restored_searches.terms.size()==4&&restored_searches.terms.front()==searches.terms.front());
    std::vector<uint8_t> old_terms(8+192);std::memcpy(old_terms.data(),"BSH1",4);old_terms[4]=1;old_terms[8]='a';
    assert(restored_searches.decode(old_terms.data(),old_terms.size())&&restored_searches.terms.front()=="a");
    std::memset(bytes.data()+8+21,'x',96);assert(!restored.decode(bytes.data(),bytes.size()));
    assert(restored.records.size()==6);assert(!restored.decode(bytes.data(),7));
    assert(restored.erase("BV1J4411v7g9") && !restored.find("BV1J4411v7g9"));
    for(int i=1;i<argc;++i){std::ifstream f(argv[i],std::ios::binary);assert(f);std::string data((std::istreambuf_iterator<char>(f)),{});
        auto videos=bili::parse_list({reinterpret_cast<const uint8_t*>(data.data()),data.size()},i==2);
        assert(!videos.empty() && videos.size()<=24);for(auto& v:videos)assert(bili::video_id(v.bvid) && *v.title);
        std::printf("API fixture %d: %zu videos\n",i,videos.size());}
    std::puts("Catalog, title sanitation, URL bounds, durations and persistent library passed");
}
