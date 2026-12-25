// Model-local, non-overlapping close-up UVs. This is an offline transfer,
// with one source chart and one destination chart on every triangle.
#include <iostream>
#include <map>

static void bakeActor(std::string name, const char *detailPath) {
    constexpr int W = 128, H = 188, S = 4;
    const Source detail(detailPath);
    if (detail.image.width != W || detail.image.height != H)
        throw std::runtime_error("cloth bake dimensions do not match HarbourUV");
    struct Vertex { float x,y,u,v,px,py,pz,nx,ny,nz,ao; };
    struct Sample { float rgb[3]{}; float distance = 1.e6f; bool skin = false; };
    std::vector<Sample> pixels(W*H*S*S);
    std::map<std::string, Source> materials;
    int id, bw, bh;
    std::cin >> id >> bw >> bh;
    std::string mat;
    int feature, joint, fabric;
    while (std::cin >> mat >> feature >> joint >> fabric) {
        Vertex a,b,c;
        for (auto p : {&a,&b,&c}) {
            std::cin >> p->x >> p->y >> p->u >> p->v >> p->px >> p->py >> p->pz
                     >> p->nx >> p->ny >> p->nz >> p->ao;
            p->x=std::round(p->x*16)/16;
            p->y=std::round(p->y*16)/16;
        }
        assert(std::cin);
        auto &src=materials.try_emplace(mat,("art/baked/"+mat+".png").c_str()).first->second;
        int side=src.image.width;
        const float d=(b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);
        assert(d!=0);
        // Dilate in atlas coordinates, never sampling a different garment
        // at the outside of an island. Interior samples have first claim.
        int x0=std::max(0,int(S*std::min({a.x,b.x,c.x}))-S-1);
        int x1=std::min(W*S,int(S*std::max({a.x,b.x,c.x}))+S+2);
        int y0=std::max(0,int(S*std::min({a.y,b.y,c.y}))-S-1);
        int y1=std::min(H*S,int(S*std::max({a.y,b.y,c.y}))+S+2);
        for (int iy=y0;iy<y1;++iy) for(int ix=x0;ix<x1;++ix) {
            float x=(ix+.5f)/S, y=(iy+.5f)/S;
            if ((y<64) != (a.y<64)) continue;
            float s=((x-a.x)*(c.y-a.y)-(y-a.y)*(c.x-a.x))/d;
            float t=((b.x-a.x)*(y-a.y)-(b.y-a.y)*(x-a.x))/d;
            float r=1-s-t;
            auto &dst=pixels[iy*W*S+ix];
            if (dst.distance==0) continue;
            if (std::min({r,s,t})<0) {
                // Exact closest point on the three edges for thin islands.
                float best=dst.distance;
                auto edge=[&](const Vertex &p,const Vertex &q,int k) {
                    float dx=q.x-p.x, dy=q.y-p.y;
                    float f=std::clamp(((x-p.x)*dx+(y-p.y)*dy)/(dx*dx+dy*dy),0.f,1.f);
                    float u=x-p.x-f*dx, v=y-p.y-f*dy;
                    if (u*u+v*v>=best) return;
                    best=u*u+v*v;
                    r=k==0?1-f:k==2?f:0; s=k==1?1-f:k==0?f:0; t=1-r-s;
                };
                edge(a,b,0); edge(b,c,1); edge(c,a,2);
                if (best>=dst.distance || best>2.25f) continue;
                dst.distance=best;
            } else dst.distance=0;
            auto mix=[&](float Vertex::*p){return r*(a.*p)+s*(b.*p)+t*(c.*p);};
            float nx=mix(&Vertex::nx),ny=mix(&Vertex::ny),nz=mix(&Vertex::nz);
            float length=std::sqrt(std::max(.001f,nx*nx+ny*ny+nz*nz));
            nx/=length; ny/=length; nz/=length;
            // Soft overhead sky and fabric sheen, in bind space. Direct
            // light, moving lights and rim are still evaluated in the game.
            float occlusion=mix(&Vertex::ao);
            float gain=occlusion*(1.015f+.12f*nz+.075f*(std::abs(ny)-.45f));
            float u=mix(&Vertex::u), v=mix(&Vertex::v);
            if (mat=="HAIR") {
                // Anisotropic band follows hair flow, not world height.
                float h=(v-.36f-.055f*std::sin(u*6.283185f))*5.f;
                gain=occlusion*(.94f+.18f*nz+.29f*std::max(0.f,1-h*h));
            }
            if (mat=="SKIN") {
                u=(id%2+.035f+.93f*u)/2; v=(id/2+.035f+.93f*v)/2;
                // Match albedo along shared cheek edges. Reintroduce soft
                // occlusion only inside the pinna, below the jaw and collar.
                // The animated arm already receives directional light in
                // the renderer. Bake only contact shadow into its albedo.
                gain=joint==9 ? 1.f-.16f*std::max(0.f,-nz) : std::sqrt(occlusion);
                if (feature==2) {
                    float y=mix(&Vertex::py)*48.f, z=(mix(&Vertex::pz)-1.651f)*35.f;
                    gain=.99f-.23f*std::max(0.f,1.f-y*y-z*z)+.05f*z;
                } else if (feature==3)
                    gain=(.91f+.07f*nz)*std::sqrt(occlusion);
            }
            if(fabric) {
                // Residual high-poly shading is centred at 128. Never sample
                // this chart for skin, hair or the shared portrait quadrant.
                gain*=detail.pixels[3*((iy/S)*W+ix/S)]*(1.f/128.f);
            }
            int tx=std::clamp(int(side*u),0,side-1),ty=std::clamp(int(side*v),0,side-1);
            dst.skin=mat=="SKIN" && feature!=1;
            for (int k=0;k<3;k++) {
                float base=src.pixels[3*(ty*side+tx)+k];
                if (feature==1) base=(205-k*18)*(1+.23f*nz);
                dst.rgb[k]=std::clamp(base*gain,0.f,255.f);
            }
        }
    }
    Source face("art/baked/HEAD.png");
    Bytes rgb(W*H*3), skin(W*H), body, hair;
    for (int y=0;y<H;y++) for (int x=0;x<W;x++) {
        auto *pixel=rgb.data()+3*(y*W+x);
        if (y<64 && x<64) {
            std::copy_n(&face.pixels[3*((y+64*(id/2))*128+x+64*(id%2))],3,pixel);
            continue;
        }
        float value[3]{}, n=0, exposed=0;
        for(int j=0;j<S;j++) for(int i=0;i<S;i++) {
            auto &p=pixels[(y*S+j)*W*S+x*S+i];
            if (p.distance>2.25f) continue;
            float weight=p.distance==0?8.f:1.f;
            if (p.skin) exposed+=weight;
            for(int k=0;k<3;k++) value[k]+=weight*p.rgb[k];
            n+=weight;
        }
        for(int k=0;k<3;k++) pixel[k]=int(.5f+value[k]/std::max(1.f,n));
        skin[y*W+x]=exposed*2>n;
        (y<64 ? hair : body).push_back(skin[y*W+x] ? skinInk(pixel) : n ? nearestInk(pixel) : 1);
    }
    png_image page{};
    page.version=PNG_IMAGE_VERSION; page.format=PNG_FORMAT_RGB;
    page.width=W; page.height=H;
    if(!png_image_write_to_file(&page,("art/baked/"+name+"_UV.png").c_str(),0,rgb.data(),0,nullptr))
        std::exit(1);
    // Resample only the body for the smaller resident pages. All atlas
    // positions are generated from the very same rectangle in Blender.
    if (bw!=128 || bh!=124) {
        body.clear();
        for (int y=0;y<bh;++y) for (int x=0;x<bw;++x) {
            int sum[3]{},weight=0,exposed=0;
            for (int j=0;j<4;++j) for (int i=0;i<4;++i) {
                int a=(8*x+2*i+1)*128/(bw*8), b=64+(8*y+2*j+1)*124/(bh*8);
                auto p=&rgb[3*(b*W+a)];
                if (!(p[0]|p[1]|p[2])) continue;
                exposed+=skin[b*W+a];
                for(int k=0;k<3;++k) sum[k]+=p[k];
                ++weight;
            }
            unsigned char result[3]{};
            for(int k=0;k<3;++k) result[k]=(sum[k]+weight/2)/std::max(weight,1);
            body.push_back(exposed*2>weight ? skinInk(result) : weight ? nearestInk(result) : 1);
        }
    } else {
    printf("static const unsigned char %sHair[]={\n",name.c_str()); emit(hair,true);
    }
    printf("static const unsigned char %sBody[]={\n",name.c_str()); emit(body,true);
}
