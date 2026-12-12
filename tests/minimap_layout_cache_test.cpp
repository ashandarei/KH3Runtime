#include "kh3ap/features/ui/map_overlay/minimap_layout_cache.h"
#include "kh3ap/features/ui/map_overlay/minimap_ancestry_cache.h"
#include <Unreal/Runtime.hpp>
#include <cassert>
#include <limits>
using namespace kh3ap;
using namespace RC::Unreal;
auto kh3ap::make_uobject_weak(UObject* object)->FWeakObjectPtr {FWeakObjectPtr weak;if(is_uobject_valid_fast(object))weak=object;return weak;}
int main() {
    UClass type;type.index=0;type.type=&type;UObjectArray::items.push_back({&type,true,1});
    UObject hud,map,canvas,texture,icons,bitmap,stage;
    for(auto* p:{&hud,&map,&canvas,&texture,&icons,&bitmap,&stage}) {
        p->type=&type;p->index=UObjectArray::GetNumElements();UObjectArray::items.push_back({p,true,1});
    }
    MinimapLayoutCache cache;
    const MinimapLayoutCache::Owners owners{&hud,&map,&canvas,&texture,&icons};
    int object_reads=0,image_reads=0,stage_reads=0;
    double view_w=1920,view_h=1080;
    auto bind=[&]{return cache.object(MinimapLayoutCache::Bitmap,[&]{++object_reads;return &bitmap;});};
    auto image=[&]{return cache.image_size([&]{++image_reads;return std::array{300.,300.};});};
    auto stages=[&]{return cache.stage_sizes([&]{++stage_reads;return std::array{view_w,view_h,view_w,view_h,view_w,view_h};});};
    for(int frame=0;frame<10000;++frame) {
        cache.sync(owners,MinimapLayoutCache::Viewport{1920,1080});
        assert(bind()==&bitmap&&image()&&stages());
    }
    assert(object_reads==1&&image_reads==1&&stage_reads==1);
    view_w=1280;view_h=720;
    cache.sync(owners,MinimapLayoutCache::Viewport{1280,720});
    assert(bind()&&image()&&stages()&&object_reads==2&&stage_reads==2); // resize
    assert((*stages())[0]==1280&&(*stages())[1]==720&&stage_reads==2);
    ++UObjectArray::items[hud.index].serial; // Same address, rebuilt HUD identity.
    cache.sync(owners,MinimapLayoutCache::Viewport{1280,720});
    assert(bind()&&image()&&stages()&&object_reads==3&&stage_reads==3);
    ++UObjectArray::items[bitmap.index].serial; // A cached wrapper was collected/replaced.
    assert(bind()&&image()&&stages()&&object_reads==4&&stage_reads==4);
    cache.clear(); // menu, texture or map transition
    cache.sync(owners,MinimapLayoutCache::Viewport{1280,720});assert(bind());
    assert(!cache.image_size([]{return std::array{0.,300.};})); // async bitmap not ready
    assert(!cache.image_size([]{return std::array{std::numeric_limits<double>::quiet_NaN(),300.};}));
    assert(image()&&stages()&&stage_reads==5); // Failed reads never poison the cache.
    for(int frame=0;frame<2;++frame) {
        cache.sync(owners,std::nullopt);assert(bind()&&image()&&stages());
    }
    assert(stage_reads==7); // Unknown viewport always reads live.
    auto absent=owners;absent[3]=nullptr;cache.sync(absent,MinimapLayoutCache::Viewport{1280,720});
    assert(bind()&&image()&&stages()&&stage_reads==8);
    MinimapAncestryCache ancestry;
    const auto now=MinimapAncestryCache::Clock::now();
    int parent_reads=0,visibility_reads=0;
    bool reparented=false,shown=true;
    auto parent=[&](UObject* p)->UObject* {++parent_reads;return p==&bitmap&&!reparented?&stage:nullptr;};
    auto visit = [&](int ms) {
        return ancestry.visit(&bitmap, &hud, now + std::chrono::milliseconds(ms), parent,
                              [&](UObject* node) {
                                  assert(node == (visibility_reads % 2 == 0 ? &bitmap : &stage) ||
                                         reparented);
                                  ++visibility_reads;
                                  return shown;
                              });
    };
    assert(visit(0) && parent_reads == 2);
    const auto weak_reads = FWeakObjectPtr::get_calls;
    for (int i = 1; i < 6; ++i) {
        assert(visit(i * 16));
    }
    // One resolution each for root, head and parent, with live visibility on both nodes.
    assert(FWeakObjectPtr::get_calls - weak_reads == 5 * 3);
    assert(parent_reads == 2 && visibility_reads == 12);
    ++UObjectArray::items[stage.index].serial;
    assert(visit(81) && parent_reads == 4 && visibility_reads == 14);
    shown = false;
    assert(!visit(82) && visibility_reads == 15); // Hidden before the next parent check.
    shown = true;
    reparented = true;
    visibility_reads = 0;
    assert(visit(181) && parent_reads == 5 && visibility_reads == 1);
    ++UObjectArray::items[bitmap.index].serial;
    assert(visit(182) && parent_reads == 6);
    ++UObjectArray::items[hud.index].serial;
    assert(visit(183) && parent_reads == 7);
    assert(!ancestry.visit(nullptr, &hud, now, parent, [](UObject*){ return true; }));
    assert(visit(184) && parent_reads == 8);
    ancestry.clear();
    assert(!ancestry.visit(&bitmap, &hud, now, [](UObject* node){ return node; },
                           [](UObject*){ return true; })); // Bound a cyclic chain.
    assert(visit(185) && parent_reads == 9);
}
