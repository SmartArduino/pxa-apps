// Continuous coachwork sheets. Each 72-square page has the two flanks,
// then a plan view. All locations are in the car's bind pose, in metres.
static void bakeCoach() {
    struct Finish {
        const char *source;
        int r,g,b;
        float door;
        int stripe;
    };
    constexpr Finish car[] = {
        {"PAINT",133,24,32,-.465f,0}, {"TAXIDOOR",157,32,30,-.208f,1},
        {"VANDOOR",185,178,158,-.134f,2}, {"TEAL",44,90,83,-.735f,0},
        {"CITYDOOR",193,151,104,-.217f,0}, {"WAGONDOOR",64,82,105,-.218f,0},
        {"BUSSIDE",206,195,160,-.181f,3}, {"CITYDOOR",168,172,166,-.134f,2}};
    constexpr float rearCut[] = {-3,-1.154f,-1.34f,-3,-1.16f,-1.17f,-.907f,-3};
    constexpr float waist[] = {.83f,.891f,1.021f,.923f,.867f,.874f,1.111f,1.117f};
    // One pigment per body. The world palette can put a slightly darker
    // yellow on the brown ramp and a brighter patch on the gold ramp.
    constexpr int pigment[] = {6,6,0,7,11,2,11,8};
    static_assert(std::size(car)==std::size(pigment));
    for (int id=0; id<8; ++id) {
        auto &f=car[id];
        Source src(("art/baked/"+std::string(f.source)+".png").c_str());
        int n=src.image.width;
        Bytes rgb(72*72*3), indices;
        for (int y=0;y<72;++y) for (int x=0;x<72;++x) {
            bool top=y>=45;
            int side=y<23 ? 0 : 1;
            int row=std::clamp(y-(top?47:side?25:2),0,top?22:18);
            float u=std::clamp((x-2)/67.f,0.f,1.f), v=row/(top?22.f:18.f);
            float along=u*4.08f-2.005f, cross=2*v-1;
            int tx=int(u*(n-1)), ty=int(v*(n-1));
            auto texel=&src.pixels[3*(ty*n+tx)];
            float grain=std::clamp((texel[0]+texel[1]+texel[2])*.33f-124.f,-60.f,60.f);
            auto ridge=[](float a) {return std::max(0.f,1.f-std::abs(a));};
            float fading=std::sin(17.f*u+3.9f*v+id)+.5f*std::cos(33*u-14*v);
            float sheen=top ? 1.f-std::pow(std::abs(cross),4.f) : ridge((v-.16f)/.23f);
            float shade=top ? .87f+.15f*sheen : .98f+.10f*sheen-.16f*v;
            float brightness=grain*.075f+2.4f*fading+sheen*sheen*(top?10.f:18.f);
            float dust=top ? 0.f : std::max(0.f,(v-.70f)*3.f);
            if (top) {
                // Rolled bonnet edges, rain channels and boot shut lines.
                brightness+=13*ridge((std::abs(cross)-.81f)/.12f);
                if (std::abs(cross)>.86f) shade*=.83f;
                if (x==5 || x==66) shade*=.79f;
            } else {
                float axle=std::min(std::abs(along-1.237f),std::abs(along+1.238f));
                float radius=std::hypot(axle,(waist[id]-(waist[id]-.155f)*v)-.308f);
                shade-=.33f*ridge((radius-.361f)/.039f);
                brightness+=25.f*ridge((radius-.406f)/.048f);
                // The reveal is baked into both sides of the same chart:
                // no polygon laid over a door and no mirrored lettering.
                float reveal=std::min(std::abs(along-f.door),std::abs(along-.72f));
                float rear=rearCut[id]+.44f*std::max(0.f,v-.30f);
                if (std::min(reveal,std::abs(along-rear))<.0305f && row<16) {
                    shade*=.51f;
                    brightness*=.38f;
                }
                if (row==1 || row==16) shade*=.72f;
                if (row==11) brightness+=11;
                if (row==12) shade*=.45f;
                if (row>16) shade*=.52f;
                bool handle=(along>f.door+.061f && along<f.door+.269f) ||
                            (along>rearCut[id]+.073f && along<rearCut[id]+.267f);
                if (handle && (row==3 || row==4)) {
                    shade = row==3 ? .85f : .23f;
                    brightness = row==3 ? 57.f : 6.f;
                }
                if (along>1.58f && along<1.71f && row==5) brightness+=22;
            }
            for (int k=0;k<3;++k) {
                float a = k==0 ? f.r : k==1 ? f.g : f.b;
                if (!top && f.stripe==2 && row>=12 && row<=14)
                    a=row==14 ? (k==0?170:62) : 38+35*k;
                if (!top && f.stripe==3 && row>=8 && row<=13)
                    a=row==11 ? 184 : (k==0 ? 44 : k==1 ? 111 : 89);
                rgb[3*(y*72+x)+k]=std::clamp(int(a*shade+brightness+dust*(13-3*k)),1,255);
            }
            auto pixel=&rgb[3*(y*72+x)];
            bool marking=!top && ((f.stripe==2 && row>=12 && row<=14) ||
                                  (f.stripe==3 && row>=8 && row<=13));
            // Readable from the pavement on either side. Lettering, chrome
            // handles, repeaters and rub strips share the base colour map.
            if (!top) {
                auto ink=[&](int r,int g,int b) {
                    pixel[0]=r; pixel[1]=g; pixel[2]=b; marking=true;
                };
                if (row==12 && f.stripe!=2 && f.stripe!=3) ink(37,39,40);
                if (row==11 && (id==1 || id==5)) ink(161,163,160);
                if ((along<-1.75f || along>1.732f) && row>=11 && row<=13)
                    ink(row==11 ? 127:39,row==11 ? 128:41,row==11 ? 123:41);
                // Narrow fluted corner lens. Its lower edge lands on
                // the grille reveal, clear of the painted arch.
                float height=waist[id]-(waist[id]-.155f)*v;
                float lampTop=id==4?.618f:id==1||id==5?.674f:id==0?.590f:id==3?.740f:.787f;
                if (along>1.841f && height<lampTop && height>lampTop-.141f) {
                    bool amber=height<lampTop-.058f;
                    if (along<1.901f) ink(59,53,42);
                    else if (amber) ink(x%2?228:207,x%2?149:122,36);
                    else ink(225,217,177);
                }
                if (along<-1.822f && row>=3 && row<=7)
                    ink(row==3?191:125,row==3?40:17,row==3?31:20);
                if (row==3 && ((along>f.door+.061f && along<f.door+.269f) ||
                    (along>rearCut[id]+.073f && along<rearCut[id]+.267f)))
                    ink(184,181,163);
                if (row==8 && along<-1.822f) ink(55,41,34);
                if (row==7 && along<-1.822f) ink(235,149,54);
                if ((id==5 || id==0) && row>=13 && row<16)
                    ink(64+5*(15-row),69+5*(15-row),75+5*(15-row));
            }
            // On the taxi this portion of the plan island is under the
            // silver roof. Reuse it for a two-line door stencil and lamp.
            if (id==6 && top && x>=12 && x<=52) {
                pixel[0]=22+row/2; pixel[1]=107+int(21*sheen); pixel[2]=79+int(17*sheen);
                marking=true;
            }
            if (id==1 && x>=19 && x<=41 && y>=46) {
                constexpr int chars[][7]={{34,36,119,85,113,81,115},{8,8,8,127,8,8,62}};
                constexpr int roman[][5]={{7,2,2,2,2},{2,5,7,5,5},{5,5,2,5,5},{7,2,2,2,7}};
                bool box=y>=63;
                int col=x-23, row=y-(box?65:48);
                bool print=false;
                if (!box && row>=0 && row<7 && col>=0 && col<15 && col%8!=7)
                    print=(chars[col/8][row]>>(6-col%8))&1;
                row-=box?0:8;
                if (row>=0 && row<5 && col>=0 && col<15 && col%4!=3)
                    print=(roman[col/4][row]>>(2-col%4))&1;
                if (box || print) {
                    pixel[0]=box && print ? 30:234;
                    pixel[1]=box && print ? 29:228;
                    pixel[2]=box && print ? 26:box?175:215;
                    marking=true;
                } else {
                    pixel[0]=154; pixel[1]=32; pixel[2]=30;
                }
            }
            if (marking) {
                indices.push_back(nearestInk(pixel));
            } else {
                int base=pigment[id]*16;
                int luma=3*pixel[0]+6*pixel[1]+pixel[2];
                int white=3*tide::paletteRGB(base+15,0)+6*tide::paletteRGB(base+15,1)+
                          tide::paletteRGB(base+15,2);
                indices.push_back(base+std::clamp((luma*15+white/2)/white,1,15));
            }
        }
        png_image img{}; img.version=PNG_IMAGE_VERSION; img.width=img.height=72; img.format=PNG_FORMAT_RGB;
        auto name="COACH"+std::to_string(id);
        if (!png_image_write_to_file(&img,("art/baked/"+name+".png").c_str(),0,rgb.data(),0,nullptr))
            std::exit(1);
        printf("static const unsigned char tile_%s[]={\n",name.c_str());
        emit(indices,true);
    }
}
