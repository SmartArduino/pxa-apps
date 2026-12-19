// SPDX-License-Identifier: MIT
#include "../sections.hpp"
#include <cassert>
#include <fstream>
#include <iostream>
media::json::Value json(const std::string& s){return {reinterpret_cast<const uint8_t*>(s.data()),s.size()};}
int main(int argc,char **argv){using namespace bili;
    char duration[32];duration_text(24977,duration,sizeof(duration));assert(!std::strcmp(duration,"6:56:17"));duration_text(3599,duration,sizeof(duration));assert(!std::strcmp(duration,"59:59"));duration_text(3600,duration,sizeof(duration));assert(!std::strcmp(duration,"1:00:00"));
    assert(md5("")=="d41d8cd98f00b204e9800998ecf8427e");assert(md5("abc")=="900150983cd24fb0d6963f7d28e17f72");
    assert(md5("message digest")=="f96b697d7cb7938d525a2f31aaf161d0");assert(md5(std::string(1000,'a'))=="cabe45dcc9ae5b66ba86600cca6b8ba8");
    auto key=mixin_key("https://i0.hdslb.com/bfs/wbi/7cd084941338484aae1ad9425b84077c.png","https://i0.hdslb.com/bfs/wbi/4932caff0ff746eab6f01bf08b70ac45.png");assert(key=="ea1db124af3c7062474693fa704f4ff8");
    auto q=wbi_query({{"foo","114"},{"bar","514"},{"baz","1919810"}},key,1702204169);assert(q=="bar=514&baz=1919810&foo=114&wts=1702204169&w_rid=6149fdadf571698ca7e6a567265cd0ee");
    assert(url_decode("a%2Bb+c")=="a+b c");assert(url_decode("%0d%0a").empty());assert(url_decode("%xy").empty());
    Account a;assert(!a.accept_url("https://evil.example/crossDomain?DedeUserID=1&SESSDATA=fake&bili_jct=test"));
    assert(a.accept_url("https://passport.biligame.com/crossDomain?DedeUserID=123&SESSDATA=fake%252Ctoken&bili_jct=test"));
    Account from_headers;assert(from_headers.accept_cookie_headers("SESSDATA=fake%2Ctoken; bili_jct=test; DedeUserID=123;"));assert(from_headers.cookie()==a.cookie());
    auto cookie=a.cookie();assert(cookie=="SESSDATA=fake%2Ctoken; bili_jct=test; DedeUserID=123");auto bytes=a.encode();Account b;assert(b.decode(bytes.data(),bytes.size())&&b.cookie()==cookie);
    bytes[4]='\n';assert(!b.decode(bytes.data(),bytes.size()));assert(b.cookie()==cookie);
    assert(!a.accept_url("https://passport.biligame.com/crossDomain?DedeUserID=123&SESSDATA=bad%3Bheader&bili_jct=test"));assert(a.cookie()==cookie);
    std::string view=R"({"data":{"pages":[{"cid":1,"part":"第一集","duration":10},{"cid":2,"part":"第二集","duration":20}]}})";Video parent;std::snprintf(parent.bvid,sizeof(parent.bvid),"BV1J4411v7g6");auto parts=video_parts(json(view).get("data"),parent);assert(parts.size()==2&&parts[1].cid==2&&parts[1].duration==20);
    SectionData data;std::string h=R"({"data":{"list":[{"title":"历史视频","cover":"https://i0.hdslb.com/a.jpg","author_face":"//i0.hdslb.com/face.jpg","author_name":"UP","duration":99,"history":{"bvid":"BV1J4411v7g6","cid":22}}],"cursor":{"max":10,"view_at":20,"business":"archive"}}})";
    data.parse(json(h),Section::cloud_history,parent);assert(data.videos.size()==1&&data.videos[0].duration==99&&data.videos[0].cid==22&&data.more&&data.next=="max=10&view_at=20&business=archive");
    assert(!std::strcmp(data.videos[0].avatar,"https://i0.hdslb.com/face.jpg"));
    std::string dynamic=R"({"data":{"items":[{"modules":{"module_author":{"name":"UP","mid":42,"face":"//i0.hdslb.com/dynamic.jpg"},"module_dynamic":{"major":{"archive":{"bvid":"BV1J4411v7g6","title":"动态视频","duration_text":"1:35"}}}}}]}})";
    data.parse(json(dynamic),Section::dynamic,parent);
    assert(data.videos.size()==1&&data.videos[0].mid==42&&data.videos[0].duration==95&&
           !std::strcmp(data.videos[0].avatar,"https://i0.hdslb.com/dynamic.jpg"));
    std::string c=R"({"data":{"replies":[{"rpid":1,"rcount":23,"member":{"uname":"测试"},"content":{"message":"一条评论🙂"},"replies":[{"member":{"uname":"回复"},"content":{"message":"二级"}}]}],"page":{"num":1,"count":21}}})";
    data.parse(json(c),Section::comments,parent);
    assert(data.entries.size()==1&&data.more&&data.entries[0].opens_thread());
    assert(data.entries[0].replies==23&&std::strstr(data.entries[0].subtitle,"查看 23 条回复"));
    assert(!std::strcmp(data.entries[0].body,"一条评论🙂"));
    std::string replies=R"({"data":{"root":{"rpid":1},"replies":[{"rpid":2,"rcount":5,"member":{"uname":"回复"},"content":{"message":"二级"}}],"page":{"num":2,"size":10,"count":20}}})";
    data.parse(json(replies),Section::replies,parent);
    assert(data.entries.size()==1&&!data.entries[0].opens_thread()&&!data.more);
    assert(!std::strcmp(data.entries[0].body,"二级"));
    std::string missing=R"({"data":{"replies":[{"rcount":9,"content":{"message":"无 ID"}},{"rpid":7,"rcount":0,"content":{"message":"无回复"}}]}})";
    data.parse(json(missing),Section::comments,parent);
    assert(data.entries.size()==2&&!data.entries[0].opens_thread()&&!data.entries[1].opens_thread());
    data.parse(json(R"({"data":{"replies":null}})"),Section::replies,parent);
    assert(data.entries.empty()&&!data.more);
    const std::string pinned=R"({"data":{"top":{"upper":{"rpid":7,"rcount":3,"content":{"message":"楼主置顶"}},
        "admin":{"rpid":7,"content":{"message":"重复置顶"}}},"replies":[
        {"rpid":7,"content":{"message":"列表里的置顶"}},{"rpid":9,"content":{"message":"其他评论"}},
        {"rpid":9,"content":{"message":"重复评论"}}],"page":{"size":20,"acount":25}}})";
    data.parse(json(pinned),Section::comments,parent);
    assert(data.entries.size()==2&&data.more&&data.entries[0].pinned&&data.entries[0].opens_thread());
    assert(!std::strcmp(data.entries[0].body,"楼主置顶")&&!data.entries[1].pinned&&data.entries[1].id==9);
    data.parse(json(pinned),Section::comments,parent,2);
    assert(data.entries.size()==1&&!data.more&&!data.entries[0].pinned&&data.entries[0].id==9);
    auto folders=std::string(R"({"data":{"list":[{"id":17,"attr":1,"title":"私密"},{"id":18,"attr":0,"title":"公开"},
        {"id":19,"is_public":false,"title":"隐藏"}],"has_more":true}})");
    data.parse(json(folders),Section::author_folders,parent);
    assert(data.more&&data.private_content&&data.entries.size()==1&&data.entries.front().id==18);
    data.parse(json(folders),Section::folders,parent);
    assert(data.entries.size()==3&&!data.private_content);
    auto count_only=std::string(R"({"data":{"list":[],"count":22}})");
    data.parse(json(count_only),Section::author_folders,parent);
    assert(data.more&&data.entries.empty());
    data.parse(json(count_only),Section::author_folders,parent,2);
    assert(!data.more);
    const auto media=std::string(R"({"data":{"info":{"attr":1},"medias":[{"bvid":"BV1J4411v7g6","title":"私密视频"}]}})");
    data.parse(json(media),Section::author_favorites,parent);
    assert(data.private_content&&data.videos.empty());
    data.parse(json(media),Section::favorites,parent);
    assert(data.videos.size()==1);
    assert(api_code(json(std::string("-403")))==-403);
    assert(api_code(json(std::string("0")))==0);
    std::string qr=R"({"url":"https://passport.bilibili.com/h5-app/passport/login/scan?navhide=1&qrcode_key=0123456789abcdef0123456789abcdef&from=main-fe-header","qrcode_key":"0123456789abcdef0123456789abcdef"})";
    LoginCode login;assert(login.generate(json(qr),1000));assert(login.valid&&login.expires==181000&&qrcodegen_getSize(login.pixels)<=49);
    if(argc>1){std::ifstream input(argv[1]);std::string body((std::istreambuf_iterator<char>(input)),{});assert(login.generate(json(body).get("data"),2000));}
    if(argc>2){int n=qrcodegen_getSize(login.pixels);std::ofstream f(argv[2],std::ios::binary);f<<"P5\n"<<(n+8)*6<<" "<<(n+8)*6<<"\n255\n";
    for(int y=-4;y<n+4;++y)for(int sy=0;sy<6;++sy)for(int x=-4;x<n+4;++x)for(int sx=0;sx<6;++sx)f.put(qrcodegen_getModule(login.pixels,x,y)?0:255);}
    std::cout<<"Account persistence, cookie isolation inputs, MD5/WBI, parts, history, comments and QR passed\n";
}
