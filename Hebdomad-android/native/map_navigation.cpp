#include "port.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace {
template<class T>T &at(uintptr_t p,unsigned o){return *reinterpret_cast<T*>(p+o);}
__attribute__((naked)) void original_map(uintptr_t){__asm__ volatile("push {r4-r11,lr}\nsub sp,sp,#0x84\nldr pc,1f\n1:.word 0xf9648\n");}
void rect(float x,float y,float w,float h,const float *color){reinterpret_cast<void(*)(float,float,float,float,const float*)>(0x106748)(x,y,w,h,color);}
bool project(uintptr_t game,int room,const float *p,float &x,float &y){
    if(at<int>(game,0xea4)==6)return reinterpret_cast<bool(*)(int,float*,float*)>(0xfd2ec)(room,&x,&y);
    const auto r=reinterpret_cast<uintptr_t(*)(int)>(0xfd120)(room);
    if(!r||!at<unsigned char>(game,0x1d0))return false;
    int ax=0,ay=2;unsigned char flipx=0,flipy=0;
    reinterpret_cast<void(*)(int,int*,int*,unsigned char*,unsigned char*)>(0xfd164)(room,&ax,&ay,&flipx,&flipy);
    if(ax<0||ax>2||ay<0||ay>2)return false;
    auto fraction=[&](int a){float lo=at<float>(game,0x1b8+a*4),hi=at<float>(game,0x1c4+a*4);return hi>lo?(p[a]-lo)/(hi-lo):.5f;};
    float u=fraction(ax),v=fraction(ay);if(ax!=1)u=1-u;if(ay!=1)v=1-v;if(flipx)u=1-u;if(flipy)v=1-v;
    x=at<int>(r,0xc)+at<int>(r,4)*(1-u);y=at<int>(r,0x10)+at<int>(r,8)*v;
    return std::isfinite(x)&&std::isfinite(y);
}
int door_state(uintptr_t game,int id){
    auto node=at<uintptr_t>(game,0x24);int guard=0;
    while(node&&++guard<1024){int key=at<int>(node,0x10);if(key==id)return at<int>(node,0x14);node=at<uintptr_t>(node,key<id?0xc:8);}
    return 0;
}
void lock_icon(float x,float y,int state){
    const float dark[]={.03f,.04f,.05f,1},green[]={.05f,1.f,.25f,1},red[]={1.f,.12f,.08f,1},orange[]={1.f,.65f,.05f,1},cyan[]={.15f,.85f,1.f,1};
    const float *c=state==1?green:state==3?red:state==2?orange:cyan;
    rect(x-5,y-5,10,10,dark);
    if(state==1){ // discovered/open
        rect(x-3,y-3,2,7,c);rect(x-1,y-3,5,2,c);rect(x-1,y+2,5,2,c);
    }else if(state==2){ // temporarily unavailable
        rect(x-3,y-1,6,4,c);rect(x-2,y-4,1,3,c);rect(x+1,y-4,1,3,c);rect(x-1,y-5,2,1,c);
    }else if(state==3){ // permanently unavailable
        rect(x-3,y-3,2,6,c);rect(x+1,y-3,2,6,c);rect(x-2,y-1,4,2,c);
    }else{ // door without a saved state
        rect(x-3,y-3,6,2,c);rect(x-3,y+1,6,2,c);rect(x-3,y-1,2,2,c);
    }
}
void player_icon(float x,float y){
    const float halo[]={.02f,.04f,.08f,1},white[]={1.f,1.f,1.f,1},blue[]={.1f,.8f,1.f,1};
    rect(x-6,y-6,12,12,halo);rect(x-4,y-4,8,8,white);
    rect(x-2,y-3,4,6,blue);rect(x-1,y-5,2,2,blue);
}
void render(uintptr_t ui){
    original_map(ui);
    auto game=reinterpret_cast<uintptr_t(*)()>(0xd9a24)();
    int room=reinterpret_cast<int(*)()>(0xf7a7c)();
    int floor=reinterpret_cast<int(*)()>(0xf7ad4)();
    if(at<int>(ui,0x13c)!=floor)return;
    // Keep the original engine's map offset and viewport clipping. Its center
    // routine uses room-specific map coordinates and must not be replaced by
    // offsets derived from the door legend atlas.
    constexpr int mapw=320,maph=240;
    const auto begin=at<uintptr_t*>(game,0xd04+4*12),end=at<uintptr_t*>(game,0xd08+4*12);
    if(!begin||end<begin||end-begin>4096)return;
    static int logged_room=-1;
    const bool first_room_frame=logged_room!=room;
    if(first_room_frame)logged_room=room;
    int count=0;
    for(auto it=begin;it!=end;++it){auto door=*it;if(!door)continue;
        int id=at<int>(door,4);if(id<10000||id>20000)continue;
        float p[3];for(int a=0;a<3;++a)p[a]=(at<float>(door,0x10+a*4)+at<float>(door,0x1c+a*4))*.5f;
        float x,y;if(!project(game,room,p,x,y))continue;
        x-=at<int>(ui,0x140);y-=at<int>(ui,0x144);
        int state=door_state(game,id);
        // Include inactive exits too: they are precisely the doors whose
        // unavailable state the map needs to communicate.
        const int enabled=at<unsigned char>(door,0x2c);
        const int active=at<unsigned char>(door,0xc);
        if(!enabled)state=3;
        if(x>4&&x<mapw-4&&y>5&&y<maph-5){
            lock_icon(x,y,state);
            if(first_room_frame)port_log("Map door id=%d state=%d enabled=%d active=%d at=(%.1f,%.1f)",id,state,enabled,active,x,y);
        }
        ++count;
    }
    float px,py;
    if(project(game,room,reinterpret_cast<float*>(game+0x7bc),px,py)){
        px-=at<int>(ui,0x140);py-=at<int>(ui,0x144);
        if(px>6&&px<mapw-6&&py>6&&py<maph-6)player_icon(px,py);
        static int last_player_log_room=-1;
        if(last_player_log_room!=room){last_player_log_room=room;port_log("Map player room=%d at=(%.1f,%.1f) offset=(%d,%d)",room,px,py,at<int>(ui,0x140),at<int>(ui,0x144));}
    }
    static int last=-1;if(last!=room){last=room;port_log("Map live door markers room=%d count=%d",room,count);}
}
}
void install_map_navigation(){
    port_patch(0xf9640,reinterpret_cast<void*>(render));
    port_log("Map player centering and live door lock markers installed");
}
