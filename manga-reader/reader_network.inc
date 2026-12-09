    std::vector<std::byte> source_bytes,wire_bytes;
    std::optional<HttpResponse> wire_response;std::string wire_url;
    struct DownloadSlice {
        unsigned bytes=0;
        decltype(profile_short_tick()) started=profile_short_tick();
        bool due(unsigned received,bool touching){
            bytes+=received;const auto now=profile_short_tick();
            if(!touching&&bytes<32768&&profile_short_us(started,now)<1500)return false;
            bytes=0;started=now;return true;
        }
    };
    bool wire_running=false,wire_ready=false;std::uint64_t wire_generation=0;
    void clear_wire(){++wire_generation;wire_response.reset();wire_url.clear();wire_running=wire_ready=false;std::vector<std::byte>{}.swap(wire_bytes);std::vector<std::byte>{}.swap(source_bytes);}
    Task<void> spool_source(){auto pause=co_await metadata_pause();if(!pause)co_return std::unexpected(pause.error());co_return co_await write_file("manga-source.tmp",source_bytes);}
    Task<void> warm_network(std::string url,std::uint64_t generation,unsigned index){
        struct End {Reader* app;std::uint64_t generation;~End(){if(app->wire_generation==generation)app->wire_running=false;}} end{this,generation};
        sync_clock();auto started=now_us;auto r=co_await request(url,4*1024*1024,manga::referrer(book));if(!r)co_return Result<void>{};sync_clock();auto headers_us=now_us-started;
        auto chunk=std::make_unique<std::array<std::byte,16384>>();wire_bytes.clear();bool complete=false;
        if(r->body_length)wire_bytes.reserve(std::min<std::uint64_t>(*r->body_length,262144));
        DownloadSlice slice;
        while(wire_bytes.size()<262144){auto n=co_await r->body.read_some(std::span{*chunk}.first(std::min<std::size_t>(chunk->size(),262144-wire_bytes.size())));if(!n){wire_bytes.clear();co_return Result<void>{};}if(!*n){complete=true;break;}wire_bytes.insert(wire_bytes.end(),chunk->begin(),chunk->begin()+*n);if(slice.due(*n,interacting())){auto y=co_await yield_work();if(!y)co_return std::unexpected(y.error());}}
        if(wire_generation==generation){if(!complete)wire_response.emplace(std::move(*r));wire_ready=true;sync_clock();(void)ctx->log().write(LogLevel::info,"MANGA wire_prefetched="+std::to_string(index)+" bytes="+std::to_string(wire_bytes.size())+" headers_us="+std::to_string(headers_us)+" elapsed_us="+std::to_string(now_us-started));}co_return Result<void>{};
    }
    const std::string& preferred_image_url(unsigned index)const{
        if(book.source.empty() && originals.size()==pages.size() && !originals[index].empty())return originals[index];
        return pages[index];
    }
    std::string image_cache_key(unsigned index,bool legacy=false)const{
        auto key=manga::page_cache_key(book,index);
        if(!key.empty() && key.size()+5<=1024)return key+(legacy?":rgb3":":hq04");
        return legacy?pages[index]:preferred_image_url(index);
    }
    void schedule_wire(unsigned index){
        if(index>=pages.size()||wire_running||wire_ready||manga::source_kind(book.source)==manga::SourceKind::town)return;
        if(cache.find(image_cache_key(index))>=0)return;
        wire_url=preferred_image_url(index);wire_ready=false;wire_running=true;auto generation=++wire_generation;
        auto r=ctx->foreground_tasks().start(warm_network(wire_url,generation,index));if(!r){wire_running=false;wire_url.clear();}
    }
