#include "kh3ap/hooks/process_event_callbacks.h"
#include <Unreal/Hooks.hpp>

namespace kh3ap::process_events
{
    namespace
    {
        Listeners pre;
        Listeners post;
    }

    void install()
    {
        // UE4SS iterates its callback vectors directly. Register both relays
        // during C++ mod construction, before UE4SS hooks UObject::ProcessEvent.
        // Appending during on_unreal_init can move a live std::function.
        using namespace RC::Unreal;
        static std::once_flag installed;
        std::call_once(installed, [] {
            Hook::RegisterProcessEventPreCallback([](UObject* object, UFunction* function, void* params) {
                pre.dispatch(object, function, params);
            });
            Hook::RegisterProcessEventPostCallback([](UObject* object, UFunction* function, void* params) {
                post.dispatch(object, function, params);
            });
        });
    }

    void subscribe_pre(Callback callback)
    {
        pre.add(callback);
    }

    void subscribe_post(Callback callback)
    {
        post.add(callback);
    }
}
