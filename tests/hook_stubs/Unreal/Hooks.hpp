#pragma once
#include <functional>

namespace RC::Unreal
{
    class UnrealScriptFunctionCallableContext {};
    class UObject;
    class UFunction;
    namespace Hook
    {
        using ProcessEventCallback = std::function<void(UObject*, UFunction*, void*)>;
        void RegisterProcessEventPreCallback(ProcessEventCallback callback);
        void RegisterProcessEventPostCallback(ProcessEventCallback callback);
    }
}
