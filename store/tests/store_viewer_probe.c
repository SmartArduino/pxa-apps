/* Deterministic production AOT + Host/LVGL/assets test with HTTP and installer fixtures. */
#define _POSIX_C_SOURCE 200809L
#undef NDEBUG
#define PXSYS_PRODUCT_RUNNER_LIBRARY 1
#define pxsys_desktop_net_backend viewer_net_backend
#define pxa_service_register viewer_register
#include PXA_PRODUCT_RUNNER
#undef pxa_service_register
#include <assert.h>

#define DEMO_KEY "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"
#define DEMO_IDENTITY "\"app_id\":\"demo\",\"lineage_root_key_id\":\"" DEMO_KEY "\""
static const char catalog[] = "{\"payload\":{\"items\":[{" DEMO_IDENTITY ",\"name\":\"预览测试\",\"version\":\"1.0\",\"size\":65536,"
    "\"summary\":\"预览说明 Cover layout jump glyphs, images and full-height lines\","
    "\"icon_url\":\"/media/apps/1/4\"}],\"next_cursor\":null}}";
static const char detail[] = "{\"payload\":{\"item\":{" DEMO_IDENTITY ",\"name\":\"预览测试\",\"version\":\"1.0\",\"size\":65536,"
    "\"sha256\":\"" DEMO_KEY "\",\"download_ticket_url\":\"/api/v2/artifacts/1/download?expires=1930000000&signature=" DEMO_KEY "\",\"screenshots\":["
    "{\"url\":\"/media/apps/1/1\",\"width\":120,\"height\":240},"
    "{\"url\":\"/media/apps/1/2\",\"width\":240,\"height\":120},"
    "{\"url\":\"/media/apps/1/3\",\"width\":240,\"height\":240}]}}}";
static const char *json_body;
static size_t json_offset;
static bool pending;
static bool hold_network;
static bool fail_network;
static unsigned search_requests;
static bool offer_update, pause_second_lookup;
static lv_obj_t *scan_list;
static unsigned cancelled_lookups, installed_lookups;
static const char wrong_publisher[] = "{\"payload\":{\"item\":{\"app_id\":\"installed-0\","
    "\"lineage_root_key_id\":\"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\","
    "\"version\":\"2.0\"}}}";
static unsigned detail_requests;
static char last_url[512];
static lv_obj_t *editing_input;
static pxsys_desktop_net_notify_fn notify_ready;
static void *notify_context;
static unsigned char *png[3];
static size_t png_size[3];
static unsigned exchanges, peak_exchanges, image_requests, icon_requests;
static unsigned install_attempts, accepted_installs;
typedef struct {unsigned image;size_t offset;} exchange_t;

pxa_status_t pxa_service_register(pxa_runtime_t *, const pxa_service_ops_t *);

static pxa_status_t installer_fixture(void *context, pxa_runtime_t *runtime,
                                    pxa_component_t component, const pxa_message_view_t *message) {
    if (offer_update && message->opcode == 4u) {
        uint8_t rows[1024] = {8};
        size_t at = 1;
        for (unsigned i = 0; i < rows[0]; ++i) {
            char id[16], identity[96];
            if (i == 7) strcpy(id, "demo"); else snprintf(id, sizeof(id), "installed-%u", i);
            snprintf(identity, sizeof(identity), "%s:%s", DEMO_KEY, id);
            rows[at++] = strlen(id); rows[at++] = 3; rows[at++] = strlen(identity);
            at += 9;
            memcpy(rows + at, id, strlen(id)); at += strlen(id);
            memcpy(rows + at, "0.5", 3); at += 3;
            memcpy(rows + at, identity, strlen(identity)); at += strlen(identity);
        }
        assert(!pxa_request_begin_reserved(runtime, component, message->request_token,
            message->service, message->opcode, 0, at));
        assert(!pxa_request_commit(runtime, component, message->request_token));
        return pxa_request_complete(runtime, component, message->request_token, PXA_STATUS_OK, rows, at);
    }
    if (message->opcode != 12u)
        return store_installer_sim_control(context, runtime, component, message);
    if (++install_attempts <= 2) return PXA_STATUS_BUSY;
    ++accepted_installs;
    assert(pxa_request_begin_reserved(runtime, component, message->request_token,
        message->service, message->opcode, 0, 0) == PXA_STATUS_OK);
    assert(pxa_request_commit(runtime, component, message->request_token) == PXA_STATUS_OK);
    return pxa_request_complete(runtime, component, message->request_token, PXA_STATUS_OK, NULL, 0);
}

pxa_status_t viewer_register(pxa_runtime_t *runtime, const pxa_service_ops_t *service) {
    if (service->service_id != PXA_STORE_INSTALLER_SERVICE_ID)
        return pxa_service_register(runtime, service);
    pxa_service_ops_t simulated = *service;
    simulated.minor = 8;
    simulated.control = installer_fixture;
    return pxa_service_register(runtime, &simulated);
}
static pxa_status_t start(void *c,const pxa_net_request_t *r,uint64_t *op) {
    (void)c;
    char url[512];assert(r->url.size<sizeof(url));memcpy(url,r->url.data,r->url.size);url[r->url.size]=0;
    if (strstr(url,"/likes?") || strstr(url,"/api/v1/device/")) return PXA_STATUS_NOT_FOUND;
    assert(!pending);pending=true;json_offset=0;
    strcpy(last_url,url);if(strstr(url,"&q="))++search_requests;
    bool is_detail = strstr(url, "/api/v2/apps/") != NULL;
    if (is_detail) ++detail_requests;
    json_body=strstr(url,"&q=no-matches")?"{\"payload\":{\"items\":[],\"next_cursor\":null}}":
        is_detail?detail:catalog;
    if (strstr(url, "/api/v2/apps/installed-")) {
        assert(strstr(url, "&check_only=true"));
        ++installed_lookups;
        if (strstr(url, "/installed-0?")) json_body = wrong_publisher;
        if (pause_second_lookup && strstr(url, "/installed-1?")) hold_network = true;
    }
    *op=1;notify_ready(notify_context);return 0;
}
static pxa_status_t poll(void *c,uint64_t op,pxa_net_response_t *r) {
    (void)c;assert(op==1 && pending);pending=false;
    if(hold_network){pending=true;return PXA_STATUS_WOULD_BLOCK;}
    r->struct_size=sizeof(*r);r->status_code=fail_network?500:
        (strstr(last_url, "/apps/installed-") && json_body != wrong_publisher ? 404 : 200);fail_network=false;r->body_stream=(void *)json_body;
    r->content_type=(pxa_bytes_t){(const uint8_t *)"application/json",16};
    r->body_length=strlen(json_body);r->flags=PXA_NET_RESPONSE_BODY_PRESENT|PXA_NET_RESPONSE_BODY_LENGTH_KNOWN;return 0;
}
static void cancel(void *c,uint64_t op) {
    (void)c;(void)op;
    if (pending && strstr(last_url,"/apps/installed-")) ++cancelled_lookups;
    pending=false;
}
static pxa_status_t read_body(void *c,void *s,uint8_t *out,size_t cap,size_t *size) {
    (void)c;assert(s==json_body);*size=strlen(json_body)-json_offset;if(*size>cap)*size=cap;
    memcpy(out,json_body+json_offset,*size);json_offset+=*size;return 0;
}
static void close_body(void *c,void *s) {(void)c;(void)s;}
static pxa_status_t open_exchange(void *c,const pxa_net_request_t *r,void **out) {
    (void)c;char url[512];assert(r->url.size<sizeof(url));memcpy(url,r->url.data,r->url.size);url[r->url.size]=0;
    const char *slash=strrchr(url,'/');assert(slash);int image=atoi(slash+1)-1;assert(image>=0 && image<=3);
    if (image == 3) { ++icon_requests; image = 1; }
    exchange_t *e=calloc(1,sizeof(*e));assert(e);e->image=(unsigned)image;*out=e;
    ++image_requests;++exchanges;if(exchanges>peak_exchanges)peak_exchanges=exchanges;
    notify_ready(notify_context);return 0;
}
static int32_t exchange_io(void *c,void *context,uint32_t op,uint8_t *out,size_t size) {
    (void)c;exchange_t *e=context;
    if(op==3)return PXA_READY_READ|PXA_READY_HEADERS|(e->offset==png_size[e->image]?PXA_READY_END:0);
    if(op==5)return 16;
    if(op==4){assert(size>=16);memset(out,0,16);pxa_write_u16(out,200);pxa_write_u16(out+2,1);pxa_write_u64(out+8,png_size[e->image]);return 16;}
    assert(op==1);size_t n=png_size[e->image]-e->offset;if(n>size)n=size;
    memcpy(out,png[e->image]+e->offset,n);e->offset+=n;return (int32_t)n;
}
static void close_exchange(void *c,void *e) {(void)c;assert(exchanges);--exchanges;free(e);}
int viewer_net_backend(pxa_net_backend_t *out,pxsys_desktop_net_notify_fn notify,void *context) {
    notify_ready=notify;notify_context=context;memset(out,0,sizeof(*out));out->struct_size=sizeof(*out);
    out->start=start;out->poll=poll;out->cancel=cancel;out->read_body=read_body;out->close_body=close_body;
    out->open_exchange=open_exchange;out->exchange_io=exchange_io;out->close_exchange=close_exchange;return 1;
}
typedef struct {product_host_t *host;const char *directory;unsigned step,debug_step;uint64_t began,changed;int32_t detail_scroll;bool done, checked_cached_icon;} probe_t;
static void bind_probe(void *c,void (*focus)(void *,bool),void (*exit_app)(void *),void *host) {
    (void)focus;(void)exit_app;((probe_t *)c)->host=host;
}
static lv_obj_t *label(lv_obj_t *root,const char *text) {
    if(lv_obj_check_type(root,&lv_label_class) && !strcmp(lv_label_get_text(root),text))return root;
    for(unsigned i=0;i<lv_obj_get_child_count(root);++i){lv_obj_t *r=label(lv_obj_get_child(root,i),text);if(r)return r;}return NULL;
}
static lv_obj_t *image(lv_obj_t *root) {
    if(lv_obj_check_type(root,&lv_image_class))return root;
    for(unsigned i=0;i<lv_obj_get_child_count(root);++i){lv_obj_t *r=image(lv_obj_get_child(root,i));if(r)return r;}return NULL;
}
static lv_obj_t *editor(lv_obj_t *root) {
    if(lv_obj_check_type(root,&lv_textarea_class))return root;
    for(unsigned i=0;i<lv_obj_get_child_count(root);++i){lv_obj_t *r=editor(lv_obj_get_child(root,i));if(r)return r;}return NULL;
}
static void back(probe_t *p) {
    assert(!pxa_window_queue_back(p->host->window,p->host->active_component));
    dispatch_component_events(p->host);
}
static uint64_t commits(product_host_t *host) {
    pxa_ui_memory_snapshot_t state;
    assert(!pxa_ui_memory_snapshot(host->ui,host->active_component,&state));
    return state.commit_count;
}
static void click(probe_t *p,uint32_t node);
static void search_text(probe_t *p,const char *text,bool submit) {
    click(p,60);lv_obj_t *input=editor(p->host->content_parent);assert(input);
    assert(lv_textarea_get_one_line(input));
    lv_textarea_set_text(input,text);dispatch_component_events(p->host);
    if(submit){lv_obj_send_event(input,LV_EVENT_READY,NULL);dispatch_component_events(p->host);}
}
static void click(probe_t *p,uint32_t node) {
    assert(!pxa_ui_queue_event(p->host->ui,p->host->active_component,PXA_UI_PRIMARY_SURFACE,node,
        PXA_UI_EVENT_ACTION,PXA_UI_EVENT_FLAG_RELIABLE,now_us(NULL),NULL,0));dispatch_component_events(p->host);
}
static void point_node(probe_t *p,uint32_t node,unsigned phase,int32_t x,int32_t y,uint64_t when) {
    uint8_t data[12]={0};data[1]=(uint8_t)phase;pxa_write_u32(data+4,(uint32_t)x);pxa_write_u32(data+8,(uint32_t)y);
    assert(!pxa_ui_queue_event(p->host->ui,p->host->active_component,PXA_UI_PRIMARY_SURFACE,node,
        PXA_UI_EVENT_POINTER,PXA_UI_EVENT_FLAG_RELIABLE,when,data,sizeof(data)));dispatch_component_events(p->host);
}
static void point(probe_t *p,unsigned phase,int32_t x,int32_t y,uint64_t when) {
    point_node(p,1620,phase,x,y,when);
}
static void snapshot(probe_t *p,const char *name);

static void read_contact(lv_indev_t *input, lv_indev_data_t *data) {
    const lv_indev_data_t *sample = lv_indev_get_user_data(input);
    data->point = sample->point;
    data->state = sample->state;
}

static void contact(product_host_t *h, lv_indev_t *input, int x, int y, lv_indev_state_t state) {
    lv_indev_data_t *sample = lv_indev_get_user_data(input);
    sample->point = (lv_point_t){x, y};
    sample->state = state;
    lv_indev_read(input);
    dispatch_component_events(h);
    lv_obj_update_layout(h->content_parent);
}

static void check_pinch(probe_t *p) {
    product_host_t *h = p->host;
    lv_obj_t *shot = image(h->content_parent);
    assert(shot != NULL);
    const int fit = lv_obj_get_width(shot);
    lv_area_t area;
    lv_obj_get_coords(lv_obj_get_parent(lv_obj_get_parent(shot)), &area);
    lv_area_t photo;
    lv_obj_get_coords(shot, &photo);
    assert(photo.x1 >= area.x1 && photo.x2 <= area.x2 &&
           photo.y1 >= area.y1 && photo.y2 <= area.y2);
    const int x = (area.x1 + area.x2) / 2, y = (area.y1 + area.y2) / 2;
    lv_indev_data_t samples[2] = {0};
    lv_indev_t *fingers[2] = {lv_indev_create(), lv_indev_create()};
    for (unsigned i = 0; i < 2; ++i) {
        assert(fingers[i] != NULL);
        lv_indev_set_type(fingers[i], LV_INDEV_TYPE_POINTER);
        lv_indev_set_display(fingers[i], lv_obj_get_display(shot));
        lv_indev_set_mode(fingers[i], LV_INDEV_MODE_EVENT);
        lv_indev_set_user_data(fingers[i], &samples[i]);
        lv_indev_set_read_cb(fingers[i], read_contact);
    }
    contact(h, fingers[0], x - 25, y, LV_INDEV_STATE_PRESSED);
    contact(h, fingers[1], x + 25, y, LV_INDEV_STATE_PRESSED);
    contact(h, fingers[0], x - 50, y, LV_INDEV_STATE_PRESSED);
    contact(h, fingers[1], x + 50, y, LV_INDEV_STATE_PRESSED);
    contact(h, fingers[1], x + 50, y, LV_INDEV_STATE_RELEASED);
    contact(h, fingers[0], x - 50, y, LV_INDEV_STATE_RELEASED);
    assert(image(h->content_parent) == shot && lv_obj_get_width(shot) > fit * 3 / 2);
    assert(label(h->content_parent, "截图 1 / 3"));
    snapshot(p, "pinch-zoom");
    contact(h, fingers[1], x + 50, y, LV_INDEV_STATE_PRESSED);
    contact(h, fingers[0], x - 50, y, LV_INDEV_STATE_PRESSED);
    contact(h, fingers[1], x + 23, y, LV_INDEV_STATE_PRESSED);
    contact(h, fingers[0], x - 23, y, LV_INDEV_STATE_PRESSED);
    contact(h, fingers[0], x - 23, y, LV_INDEV_STATE_RELEASED);
    contact(h, fingers[1], x + 23, y, LV_INDEV_STATE_RELEASED);
    assert(image(h->content_parent) == shot && lv_obj_get_width(shot) == fit);
    assert(label(h->content_parent, "截图 1 / 3"));
    for (unsigned i = 0; i < 2; ++i) lv_indev_delete(fingers[i]);
}
static void snapshot(probe_t *p,const char *name) {
    lv_obj_update_layout(p->host->content_parent);lv_refr_now(lv_display_get_default());
    lv_draw_buf_t *shot=lv_snapshot_take(p->host->content_parent,LV_COLOR_FORMAT_ARGB8888);assert(shot);
    char path[2048];snprintf(path,sizeof(path),"%s/%s.bgra",p->directory,name);FILE *f=fopen(path,"wb");
    assert(f && fwrite(shot->data,1,shot->header.stride*shot->header.h,f)==shot->header.stride*shot->header.h && !fclose(f));
    snprintf(path,sizeof(path),"%s/%s.json",p->directory,name);f=fopen(path,"w");assert(f);
    fprintf(f,"{\"width\":%u,\"height\":%u,\"stride\":%u}\n",shot->header.w,shot->header.h,shot->header.stride);fclose(f);lv_draw_buf_destroy(shot);
}
static void check_controls(probe_t *p) {
    lv_obj_t *root=p->host->content_parent,*button=lv_obj_get_parent(label(root,"放大"));assert(button);
    lv_obj_t *controls=lv_obj_get_parent(button);lv_area_t parent,previous={0};lv_obj_get_coords(controls,&parent);
    for(unsigned i=0;i<lv_obj_get_child_count(controls);++i){lv_area_t a;lv_obj_get_coords(lv_obj_get_child(controls,i),&a);
        assert(a.x1>=parent.x1 && a.x2<=parent.x2 && a.y1>=parent.y1 && a.y2<=parent.y2);
        if(i)assert(a.x1>previous.x2);previous=a;}
}
static void check_install_action(probe_t *p) {
    lv_obj_t *root=p->host->content_parent,*text=label(root,"安装");assert(text);
    lv_obj_t *button=lv_obj_get_parent(text),*footer=lv_obj_get_parent(button);
    assert(lv_obj_get_child_count(footer)==1 && lv_obj_get_child(footer,0)==button);
    assert(!label(root,"下载") && !label(root,"更多") && !label(root,"仅下载，稍后安装"));
}
static lv_obj_t *installed_list(product_host_t *host) {
    lv_obj_t *obj = label(host->content_parent, "demo");
    while (obj && !(lv_obj_has_flag(obj, LV_OBJ_FLAG_SCROLLABLE) &&
           (lv_obj_get_scroll_y(obj) > 0 || lv_obj_get_scroll_bottom(obj) > 0)))
        obj = lv_obj_get_parent(obj);
    assert(obj);
    return obj;
}
static int installed_offset;
static void check_update_action(probe_t *p) {
    click(p,15);click(p,81);lv_obj_update_layout(p->host->content_parent);
    lv_obj_t *root=p->host->content_parent,*text=label(root,"\xef\x80\xa1");
    if(text) {
        const lv_font_t *font=lv_obj_get_style_text_font(text,0);lv_font_glyph_dsc_t glyph={0};
        assert(font && font->get_glyph_dsc(font,&glyph,0xf021,0) && glyph.box_w && glyph.box_h);
        int top=font->line_height-font->base_line-glyph.box_h-glyph.ofs_y;
        assert(top>=0 && top+glyph.box_h<=lv_obj_get_height(text));
    } else text=label(root,"检查更新");
    assert(text);lv_area_t a,b;lv_obj_get_coords(text,&a);lv_obj_get_coords(lv_obj_get_parent(text),&b);
    assert(a.x1>=b.x1 && a.x2<=b.x2 && a.y1>=b.y1 && a.y2<=b.y2);
    snapshot(p,"installed");
}
static void pump_probe(void *context) {
    probe_t *p=context;product_host_t *h=p->host;if(p->done || !h || !h->active_component)return;
    uint64_t now=now_us(NULL);assert(now-p->began<UINT64_C(30000000));
    if(now-p->changed<UINT64_C(180000))return;lv_obj_update_layout(h->content_parent);
    if(now-p->began>UINT64_C(1000000) && p->debug_step!=p->step+1) {
        char name[32];snprintf(name,sizeof(name),"debug-%u",p->step);snapshot(p,name);
        fprintf(stderr,"Viewer probe step=%u image_requests=%u\n",p->step,image_requests);p->debug_step=p->step+1;
    }
    if(p->step==0){
        lv_obj_t *title = label(h->content_parent, "预览测试");
        if (!title || !image(lv_obj_get_parent(lv_obj_get_parent(title)))) return;
        lv_obj_t *summary = label(h->content_parent, "预览说明 Cover layout jump glyphs, images and full-height lines");
        if (summary) {
            const lv_font_t *font = lv_obj_get_style_text_font(summary, 0);
            assert(lv_obj_get_content_height(summary) >= font->line_height);
        }
        assert(icon_requests == 1);
        if (!p->checked_cached_icon) {
            p->checked_cached_icon = true;
            click(p,81);click(p,63);p->changed=now;return;
        }
        click(p,200);}
    else if(p->step==1){if(!image(h->content_parent))return;
        check_install_action(p);snapshot(p,"detail");
        point_node(p,1611,0,80,10,now);point_node(p,1611,1,80,60,now+1000);point_node(p,1611,2,80,60,now+2000);click(p,1611);
        check_install_action(p);assert(!label(h->content_parent,"截图 1 / 3"));}
    else if(p->step==2){check_install_action(p);
        lv_obj_t *scroll=lv_obj_get_parent(lv_obj_get_parent(image(h->content_parent)));
        lv_obj_scroll_to_y(scroll,40,LV_ANIM_OFF);dispatch_component_events(h);p->detail_scroll=lv_obj_get_scroll_y(scroll);
        click(p,1611);}
    else if(p->step==3){assert(label(h->content_parent,"截图 1 / 3"));check_controls(p);snapshot(p,"fit");check_pinch(p);click(p,1627);}
    else if(p->step==4){assert(label(h->content_parent,"2×"));snapshot(p,"zoom");
        lv_obj_t *shot=image(h->content_parent);
        lv_area_t start,end;lv_obj_get_coords(shot,&start);
        pxa_ui_memory_snapshot_t before,after;assert(!pxa_ui_memory_snapshot(h->ui,h->active_component,&before));
        point(p,0,100,80,now);
        for(unsigned i=0;i<60;++i)point(p,1,100,80-(int)i,now+i*1000);
        point(p,2,100,20,now+61000);
        lv_obj_update_layout(h->content_parent);lv_obj_get_coords(shot,&end);
        assert(image(h->content_parent)==shot && end.y1<start.y1);
        assert(!pxa_ui_memory_snapshot(h->ui,h->active_component,&after));
        assert(after.commit_count>before.commit_count && after.commit_count-before.commit_count<=3);
        snapshot(p,"pan");click(p,1629);}
    else if(p->step==5){if(!image(h->content_parent))return;assert(label(h->content_parent,"截图 2 / 3"));check_controls(p);snapshot(p,"second");
        point(p,0,130,70,now);point(p,1,70,72,now+10000);point(p,2,20,72,now+30000);}
    else if(p->step==6){if(!image(h->content_parent))return;assert(label(h->content_parent,"截图 3 / 3"));snapshot(p,"third");
        click(p,1629);assert(label(h->content_parent,"截图 3 / 3"));
        point(p,0,80,70,now);point(p,2,80,70,now+1000);point(p,0,80,70,now+100000);point(p,2,80,70,now+101000);}
    else if(p->step==7){assert(label(h->content_parent,"2×"));click(p,1627);assert(label(h->content_parent,"3×"));click(p,1627);assert(label(h->content_parent,"放大"));click(p,15);}
    else if(p->step==8){check_install_action(p);
        lv_obj_t *scroll=lv_obj_get_parent(lv_obj_get_parent(image(h->content_parent)));
        assert(abs(lv_obj_get_scroll_y(scroll)-p->detail_scroll)<=2);
        snapshot(p,"returned");
        const unsigned before = detail_requests;
        click(p,15);click(p,200);
        assert(detail_requests == before);
        assert(label(h->content_parent,"预览测试"));
        assert(peak_exchanges==1);check_update_action(p);
        click(p,63);hold_network=true;search_text(p,"天气",true);}
    else if(p->step==9){if(search_requests<1)return;
        assert(strstr(last_url,"&q=%E5%A4%A9%E6%B0%94"));
        assert(!editor(h->content_parent));
        search_text(p,"中",false);
        lv_obj_t *input=editor(h->content_parent);
        const uint64_t before=commits(h);
        for(const char **word=(const char *[]){"中文","浏览","浏览器",NULL};*word;++word){
            lv_textarea_set_text(input,*word);dispatch_component_events(h);
        }
        assert(commits(h)==before && editor(h->content_parent)==input);
        snapshot(p,"search");
        click(p,56);assert(!editor(h->content_parent));assert(search_requests==1);
        hold_network=false;notify_ready(notify_context);}
    else if(p->step==10){if(search_requests<2 || pending)return;
        assert(search_requests==2 && strstr(last_url,"&q=%E6%B5%8F%E8%A7%88%E5%99%A8"));
        search_text(p,"weather",false);click(p,56);}
    else if(p->step==11){if(search_requests<3 || pending)return;
        assert(search_requests==3 && strstr(last_url,"&q=weather"));
        assert(!editor(h->content_parent) && label(h->content_parent,"weather"));snapshot(p,"search-results");
        hold_network=true;search_text(p,"first",true);}
    else if(p->step==12){if(search_requests<4)return;
        search_text(p,"draft",false);editing_input=editor(h->content_parent);
        hold_network=false;notify_ready(notify_context);}
    else if(p->step==13){if(pending)return;
        assert(search_requests==4 && editor(h->content_parent)==editing_input);
        assert(!strcmp(lv_textarea_get_text(editing_input),"draft"));
        hold_network=true;lv_textarea_set_text(editing_input,"failure");dispatch_component_events(h);
        lv_obj_send_event(editing_input,LV_EVENT_READY,NULL);dispatch_component_events(h);}
    else if(p->step==14){if(search_requests<5)return;
        search_text(p,"weather",false);click(p,56);
        assert(search_requests==5);fail_network=true;hold_network=false;notify_ready(notify_context);}
    else if(p->step==15){if(search_requests<6 || pending)return;
        assert(search_requests==6 && strstr(last_url,"&q=weather"));
        assert(!editor(h->content_parent));
        fail_network=true;search_text(p,"retry",true);}
    else if(p->step==16){if(search_requests<8 || pending)return;
        assert(search_requests==8 && strstr(last_url,"&q=retry"));
        hold_network=true;
        search_text(p,"obsolete",true);
        search_text(p,"intermediate",true);
        click(p,60);assert(!strcmp(lv_textarea_get_text(editor(h->content_parent)),"intermediate"));
        lv_textarea_set_text(editor(h->content_parent),"no-matches");dispatch_component_events(h);
        click(p,56);
        assert(label(h->content_parent,"no-matches") && !label(h->content_parent,"预览测试"));
        hold_network=false;notify_ready(notify_context);}
    else if(p->step==17){
        if(!label(h->content_parent,"没有找到匹配的应用或游戏"))return;
        assert(search_requests==10 && strstr(last_url,"&q=no-matches"));
        click(p,57);}
    else if(p->step==18){
        if(pending || !label(h->content_parent,"预览测试"))return;
        assert(!strstr(last_url,"&q="));
        search_text(p,"天气",true);back(p);}
    else if(p->step==19){
        if(pending || !label(h->content_parent,"预览测试"))return;
        assert(!strstr(last_url,"&q="));click(p,200);}
    else if(p->step==20){if(!image(h->content_parent))return;
        check_install_action(p);click(p,18);click(p,18);}
    else if(p->step==21){
        if(!accepted_installs || !label(h->content_parent,"可在已安装页查看和打开此应用"))return;
        offer_update=true;click(p,1504);click(p,15);click(p,81);}
    else if(p->step==22){
        if(!label(h->content_parent,"更新"))return;
        lv_obj_t *list = installed_list(h);
        lv_obj_scroll_to_y(list, lv_obj_get_scroll_bottom(list), LV_ANIM_OFF);
        dispatch_component_events(h);
        installed_offset = lv_obj_get_scroll_y(list);assert(installed_offset > 0);
        click(p,1189);}
    else if(p->step==23){
        if(!image(h->content_parent))return;
        assert(label(h->content_parent,"更新"));click(p,15);
        assert(label(h->content_parent,"打开"));lv_obj_update_layout(h->content_parent);
        assert(abs(lv_obj_get_scroll_y(installed_list(h))-installed_offset)<=2);click(p,1189);}
    else if(p->step==24){
        if(!image(h->content_parent))return;
        back(p);assert(label(h->content_parent,"打开"));lv_obj_update_layout(h->content_parent);
        assert(abs(lv_obj_get_scroll_y(installed_list(h))-installed_offset)<=2);}
    else if (p->step == 25) {
        pause_second_lookup = true;
        click(p,88);
        lv_obj_update_layout(h->content_parent);
        scan_list = installed_list(h);
    }
    else if (p->step == 26) {
        if (!label(h->content_parent, "正在检查 1/8")) return;
        assert(installed_list(h) == scan_list && installed_lookups == 2);
        click(p,88);
        assert(label(h->content_parent, "已停止 · 已检查 1/8"));
        notify_ready(notify_context);
    }
    else if (p->step == 27) {
        // The Host releases a cancelled network operation on its next poll.
        if (pending) return;
        assert(cancelled_lookups == 1);
        click(p,88);
    }
    else if (p->step == 28) {
        if (!pending) return;
        click(p,83);
        assert(label(h->content_parent, "暂无下载记录") || !label(h->content_parent, "打开"));
        click(p,81);
        assert(label(h->content_parent, "已停止 · 已检查 0/8"));
        notify_ready(notify_context);
    }
    else if (p->step == 29) {
        if (pending) return;
        assert(cancelled_lookups == 2);
        pause_second_lookup = hold_network = false;
        click(p,88);
    }
    else if (p->step == 30) {
        if (!label(h->content_parent, "可更新 1 项 · 1 项检查失败")) return;
        assert(label(h->content_parent, "更新") && installed_lookups == 10);
    }
    else {
        assert(accepted_installs==1 && install_attempts==3 && search_requests==11);
pxa_ui_memory_snapshot_t ui;assert(!pxa_ui_memory_snapshot(h->ui,h->active_component,&ui));
        char path[2048];snprintf(path,sizeof(path),"%s/report.json",p->directory);FILE *f=fopen(path,"w");assert(f);
        fprintf(f,"{\"passed\":true,\"search_requests\":11,\"editing_patch_count\":0,\"clear_search\":true,\"update_back\":true,\"scan_cancel_restart\":true,\"scan_retained_list\":true,\"scan_identity_check\":true,\"queued_failure_recovery\":true,\"editor_preserved\":true,\"pinch\":true,\"cached_icon\":true,\"install_attempts\":%u,\"accepted_installs\":%u,\"peak_http_exchanges\":%u,\"image_requests\":%u,\"ui_nodes\":%zu,\"ui_current\":%zu,\"ui_peak\":%zu}\n",install_attempts,accepted_installs,peak_exchanges,image_requests,ui.node_count,ui.current_bytes,ui.peak_bytes);fclose(f);

        fprintf(stderr,"Search: native submit, magnifier, queued UTF-8, preserved editor and failure recovery passed\n");
        p->done=true;h->exit_requested=true;return;}
    ++p->step;p->changed=now;
}
int main(int argc,char **argv) {
    assert(argc==6);setenv("SDL_VIDEODRIVER","dummy",1);setenv("SDL_AUDIODRIVER","dummy",1);
    for(unsigned i=0;i<3;++i){char path[2048];snprintf(path,sizeof(path),"%s/%u.png",argv[4],i+1);FILE *f=fopen(path,"rb");assert(f);fseek(f,0,SEEK_END);png_size[i]=(size_t)ftell(f);rewind(f);png[i]=malloc(png_size[i]);assert(png[i]);assert(fread(png[i],1,png_size[i],f)==png_size[i]);fclose(f);}
    options_t options={0};options.package_path=argv[1];options.publisher_key=argv[2];options.state_root=argv[5];
    options.width=480;options.height=480;options.density_dpi=305;options.display_shape=1;options.locale="zh-CN";
    options.corner_radius=40;
    if(getenv("STORE_PROBE_DPI"))options.density_dpi=(unsigned)atoi(getenv("STORE_PROBE_DPI"));
    if(getenv("STORE_PROBE_WIDTH"))options.width=(unsigned)atoi(getenv("STORE_PROBE_WIDTH"));
    if(getenv("STORE_PROBE_HEIGHT"))options.height=(unsigned)atoi(getenv("STORE_PROBE_HEIGHT"));
    if(getenv("STORE_PROBE_SHAPE"))options.display_shape=(unsigned)atoi(getenv("STORE_PROBE_SHAPE"));
    if(getenv("STORE_PROBE_RADIUS"))options.corner_radius=(unsigned)atoi(getenv("STORE_PROBE_RADIUS"));
    probe_t p={0};p.directory=argv[3];p.began=now_us(NULL);
    assert(!run_product_simulator(&options,NULL,NULL,pump_probe,&p,NULL,&p,bind_probe,NULL,NULL,NULL));
    assert(p.done && !p.host && !exchanges);for(unsigned i=0;i<3;++i)free(png[i]);return 0;
}
