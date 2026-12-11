#include "kh3ap/features/player/characters/character_swap.h"
#include "kh3ap/features/player/characters/character_swap_internal.h"
#include "kh3ap/core/input/options_input_ownership.h"
#include "kh3ap/core/input/runtime_controller_input.h"
#include "kh3ap/features/kh02/runtime/kh02_world_context.h"
#include "kh3ap/features/kh02/ui/kh02_inventory_menu.h"
#include "kh3ap/features/player/characters/character_exploration.h"
#include "kh3ap/features/player/characters/character_camera.h"
#include "kh3ap/features/player/characters/character_pawn_pool.h"
#include "kh3ap/features/player/characters/character_swap_assets.h"
#include "kh3ap/features/player/characters/character_swap_effects.h"
#include "kh3ap/features/player/characters/character_swap_stats.h"
#include "kh3ap/features/player/characters/character_swap_timing.h"
#include "kh3ap/features/player/characters/character_unlocks.h"
#include "kh3ap/features/player/combat/character_magic.h"
#include "kh3ap/features/player/combat/character_shotlock.h"
#include "kh3ap/features/player/combat/character_union_cross.h"
#include "kh3ap/features/player/combat/kairi_shining_hud.h"
#include "kh3ap/features/player/combat/combat_target_handoff.h"
#include "kh3ap/features/player/movement/character_traversal.h"
#include "kh3ap/features/player/movement/character_rails.h"
#include "kh3ap/features/ui/options_menu.h"
#include "kh3ap/features/world/garden_return/garden_return_service.h"
#include "kh3ap/features/world/space/space_service.h"
#include <DynamicOutput/DynamicOutput.hpp>
#include <array>
#include <cstring>
#include <stdexcept>
#include <utility>
#include <vector>

namespace kh3ap::character_swap
{
    using namespace RC::Unreal;
    using namespace detail;

    namespace detail
    {
        struct Choice
        {
            const wchar_t* label;
            int id;
        };

        // ETresPlayerUniqueID: Ventus has no ordinary player pawn implementation.
        constexpr std::array choices{Choice{L"Off", -1},
                                     Choice{L"Aqua", player_id_value(PlayerId::Aqua)},
                                     Choice{L"Kairi", player_id_value(PlayerId::Kairi)},
                                     Choice{L"Roxas", player_id_value(PlayerId::Roxas)},
                                     Choice{L"Riku", player_id_value(PlayerId::Riku)}};
        size_t selected{};
        std::function<bool(int)> persist_selection;
        bool restored_selection_preload_pending{};
        RuntimeOptionsInputOwnership input;

        bool shared_support_prepared{};
        bool shared_support_pending{};
        Clock::time_point shared_support_deadline{};

        bool swap_preparation_pending(int target)
        {
            return shared_support_pending || character_swap_assets::preparation_pending(target) ||
                   (target == player_id_value(PlayerId::Kairi) &&
                    kairi_shining_hud::preparation_pending());
        }

        bool prepare_shared_support(int player_id)
        {
            if (shared_support_prepared)
            {
                return true;
            }
            const CharacterSwapOperationTimer timer{L"shared_prepare", player_id, true};
            if (!character_exploration::prepare() || !character_traversal::initialize() ||
                !character_shotlock::initialize() || !character_magic::initialize())
            {
                return false;
            }
            Kh02InventoryMenu::install_shared();
            CharacterSwapStats::install_boost_sharing();
            character_union_cross::initialize();
            install_cinematic_return_hook();
            shared_support_prepared = true;
            return true;
        }

        void request_asset_preload(int player_id)
        {
            character_pawn_pool::clear();
            character_swap_assets::select(player_id);
            kairi_shining_hud::select(player_id);
            character_swap_effects::select(player_id >= 0);
            shared_support_pending = player_id >= 0 && !shared_support_prepared;
            shared_support_deadline = Clock::now() + character_swap_prepare_timeout;
        }

        void tick_shared_support(Clock::time_point now)
        {
            if (!shared_support_pending)
            {
                return;
            }

            try
            {
                if (now >= shared_support_deadline)
                {
                    shared_support_pending = false;
                }
                else if (player() && !kh02_current_story_world() &&
                         !RuntimeSpaceService::is_space_active())
                {
                    shared_support_pending = !prepare_shared_support(choices[selected].id);
                }
            }
            catch (const std::exception& failure)
            {
                shared_support_pending = false;
                RC::Output::send<RC::LogLevel::Warning>(
                    STR("[KH3APProbeCpp] Character shared preparation failed: {}\n"),
                    std::wstring(failure.what(), failure.what() + std::strlen(failure.what())));
            }
        }

        int selected_character()
        {
            return choices[selected].id;
        }

        void reset_selection_preload()
        {
            restored_selection_preload_pending = selected != 0;
        }

        void selection_player_started()
        {
            if (restored_selection_preload_pending)
            {
                restored_selection_preload_pending = false;
                request_asset_preload(selected_character());
            }
        }

        void tick_selection(Clock::time_point now)
        {
            if (session.selection_preload_pending && !session.pending)
            {
                session.selection_preload_pending = false;
                request_asset_preload(selected_character());
            }
            tick_shared_support(now);
        }

        bool selection_update_pending()
        {
            return session.selection_preload_pending || shared_support_pending;
        }
    } // namespace detail

    void restore_selection(int player_id, std::function<bool(int)> persist)
    {
        persist_selection = std::move(persist);
        selected = 0;
        for (size_t index = 0; index < choices.size(); ++index)
        {
            if (choices[index].id == player_id && character_unlocks::enabled(player_id))
            {
                selected = index;
                break;
            }
        }
        // Start the bounded preload on the existing player-start event, not
        // while the user may spend an arbitrary time at the title screen.
        restored_selection_preload_pending = selected != 0;
        RC::Output::send<RC::LogLevel::Normal>(
            STR("[KH3APProbeCpp] Combat ally restored id={}\n"), choices[selected].id);
    }

    void append_menu(RuntimeOptionsPageBuilder& page)
    {
        std::vector<RuntimeOptionsChoice> entries;
        for (const auto& choice : choices)
        {
            entries.push_back({std::to_wstring(choice.id), choice.label, [player_id = choice.id]
                               {
                                   return character_unlocks::available(player_id);
                               }});
        }
        page.choice(
            L"character_swap", L"Combat Ally", std::move(entries),
            []
            {
                return selected;
            },
            [](size_t choice)
            {
                if (manual_swaps_blocked() || choice >= choices.size() ||
                    !character_unlocks::available(choices[choice].id))
                {
                    return;
                }
                auto* pawn = player();
                const bool controlled_alternate = owns_swap_pawn(pawn) && !sora_variant(pawn);
                if (has_doom(pawn) || (session.pending && !controlled_alternate))
                {
                    return;
                }
                if (choice != selected && controlled_alternate)
                {
                    session.return_requested = true;
                }
                selected = choice;
                if (persist_selection && !persist_selection(choices[selected].id))
                {
                    RC::Output::send<RC::LogLevel::Warning>(
                        STR("[KH3APProbeCpp] Combat ally selection could not be saved\n"));
                }
                ascension.clear();
                session.travel_character_id = -1;
                // Keep the incoming pawn's assets pinned until its handoff settles.
                session.selection_preload_pending = session.pending;
                if (!session.selection_preload_pending)
                {
                    request_asset_preload(choices[selected].id);
                }
            },
            {},
            []
            {
                return std::wstring{L"R2 swaps Sora with one selected character, carrying movement "
                                    L"and normal combos. "
                                    L"Map zoom takes priority."};
            },
            []
            {
                return std::wstring{
                    L"AP unlocks: Aqua after 0.2, Roxas after Keyblade Graveyard with Oblivion and "
                    L"Oathkeeper owned (any order), Kairi after Re "
                    L"Mind, Riku after all 13 Data battles. "
                    L"Changing selection returns to Sora first."};
            });
    }

    bool route(int controller, std::wstring_view key, int event, bool gamepad)
    {
        if (character_rails::route(controller, key, event, gamepad) ||
            character_traversal::route(controller, key, event, gamepad) ||
            character_camera::route(controller, key, event, gamepad))
        {
            return true;
        }
        if (!gamepad || key != L"Gamepad_RightTrigger")
        {
            return false;
        }
        if (manual_swaps_blocked())
        {
            return true;
        }
        return input.route(controller, std::wstring(key), event,
                           [&]
                           {
                               if (event != 0)
                               {
                                   return true;
                               }
                               if (session.pending)
                               {
                                   return true;
                               }
                               if (!selected && !session.owned_hero.Get())
                               {
                                   return false;
                               }
                               try
                               {
                                   auto* pawn = player();
                                   return RuntimeGardenReturnService::request_experimental_swap(
                                       pawn);
                               }
                               catch (...)
                               {
                                   session.party_handoff.reset();
                                   combat_target_handoff::cancel();
                                   session.pending = false;
                                   return false;
                               }
                           });
    }

#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
    bool diagnostic_select(int player_id, bool preload, bool persist)
    {
        if (manual_swaps_blocked() || session.pending || session.owned_hero.Get() ||
            !character_unlocks::available(player_id))
        {
            return false;
        }
        for (size_t index = 0; index < choices.size(); ++index)
        {
            if (choices[index].id == player_id)
            {
                selected = index;
                if (persist && (!persist_selection || !persist_selection(player_id)))
                {
                    return false;
                }
                // Diagnostic-only cold-load control for comparable A/B captures.
                request_asset_preload(preload ? player_id : -1);
                return true;
            }
        }
        return false;
    }
#endif
} // namespace kh3ap::character_swap
