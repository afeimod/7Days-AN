#include "port.h"
#include "cover_geometry.h"

namespace {
template<class T>T &field(uintptr_t p,unsigned offset){return *reinterpret_cast<T*>(p+offset);}
bool furniture_blocks(uintptr_t game,uintptr_t player,uintptr_t attacker){
    // Game::things is type 2 (c29f4/d9a34). Thing inherits Unit's world AABB,
    // visibility and solidity; broken is serialized at Thing+0x138 (d6564).
    static bool dumped_collections=false;
    if(!dumped_collections){
        dumped_collections=true;
        for(unsigned type=0;type<16;++type){
            const auto first=field<uintptr_t*>(game,0xd04+type*12);
            const auto last=field<uintptr_t*>(game,0xd08+type*12);
            if(first&&last>=first&&last-first<=4096&&last!=first)
                port_log("Cover collections type=%u count=%d",type,static_cast<int>(last-first));
        }
    }
    const auto begin=field<uintptr_t*>(game,0xd04+2*12);
    const auto end=field<uintptr_t*>(game,0xd08+2*12);
    if(!begin||end<begin||end-begin>4096)return false;
    // ba9c4 copies the attacker's hit-origin from +0x108..+0x110. The player
    // world position used by the map projection is player+0xec.
    const auto from=reinterpret_cast<const float*>(attacker+0x108);
    const auto to=reinterpret_cast<const float*>(player+0xec);
    for(auto it=begin;it!=end;++it){
        const auto thing=*it;
        if(!thing||!field<unsigned char>(thing,0xc)||!field<unsigned char>(thing,0xd)||field<unsigned char>(thing,0x138))continue;
        if(cover_intersects(from,to,reinterpret_cast<const float*>(thing+0x10))){
            static int last_thing=-1,last_attacker=-1;
            if(last_thing!=field<int>(thing,4)||last_attacker!=field<int>(attacker,4)){
                last_thing=field<int>(thing,4);last_attacker=field<int>(attacker,4);
                port_log("Cover blocked damage: attacker=%d thing=%d player=(%.2f,%.2f,%.2f)",
                    field<int>(attacker,4),last_thing,to[0],to[1],to[2]);
            }
            return true;
        }
    }
    return false;
}
void damage(uintptr_t player,int amount,uintptr_t attacker){
    if(field<unsigned char>(player,0x20)||field<int>(player,0x10))return;
    const auto game=reinterpret_cast<uintptr_t(*)()>(0xd9a24)();
    if(attacker&&game&&player==game+0x6d0&&furniture_blocks(game,player,attacker))return;
    // Original ba9c4 behavior, including god mode, hit feedback and death stats.
    if(attacker){
        const int hp_before=field<int>(player,0);
        for(unsigned i=0;i<3;++i)field<float>(player,0x1d8+i*4)=field<float>(attacker,0x108+i*4);
        field<unsigned char>(player,0x1e4)=1;
        if(amount<=0)amount=field<int>(attacker,0x64);
        if(amount<1)amount=1;
        if(!field<unsigned char>(player,0x38)){
            field<int>(player,0)-=amount;
            if(field<int>(player,0)<1){field<int>(player,0x10)=1;field<int>(player,0)=0;if(game)++field<int>(game,0xc58);}
            else field<unsigned char>(player,0x1ad)=1;
        }
        const int hp_after=field<int>(player,0);
        if(hp_after!=hp_before)port_log("Damage applied attacker=%d amount=%d hp=%d->%d",field<int>(attacker,4),amount,hp_before,hp_after);
        return;
    }
    if(amount<1)amount=1;
    if(!field<unsigned char>(player,0x38)){
        field<int>(player,0)-=amount;
        if(field<int>(player,0)<1){field<int>(player,0x10)=1;field<int>(player,0)=0;if(game)++field<int>(game,0xc58);}
        else field<unsigned char>(player,0x1ad)=1;
    }
}
}
void install_cover_damage(){
    port_patch(0xba9c4,reinterpret_cast<void*>(damage));
    port_log("World-space furniture cover damage check installed");
}
