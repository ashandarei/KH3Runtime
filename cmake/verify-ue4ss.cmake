include("${CMAKE_CURRENT_LIST_DIR}/write-if-different.cmake")
find_package(Git REQUIRED)
execute_process(
    COMMAND "${GIT_EXECUTABLE}" rev-parse HEAD
    WORKING_DIRECTORY "${UE4SS_SRC}"
    RESULT_VARIABLE _ue4ss_revision_result
    OUTPUT_VARIABLE _ue4ss_revision
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET)
if(NOT _ue4ss_revision_result EQUAL 0)
    message(FATAL_ERROR "UE4SS_SRC is not a Git checkout, so its pinned revision cannot be verified")
endif()

if(NOT "${_ue4ss_revision}" STREQUAL "${KH3AP_PINNED_UE4SS_COMMIT}")
    if(KH3AP_ALLOW_UNPINNED_UE4SS)
        message(WARNING
            "Using unpinned UE4SS revision ${_ue4ss_revision}; "
            "release builds require ${KH3AP_PINNED_UE4SS_COMMIT}")
    else()
        message(FATAL_ERROR
            "UE4SS_SRC is at ${_ue4ss_revision}; expected reviewed ue4ss-goa revision "
            "${KH3AP_PINNED_UE4SS_COMMIT}. Set KH3AP_ALLOW_UNPINNED_UE4SS=ON only for local research.")
    endif()
else()
    message(STATUS
        "Verified ue4ss-goa revision ${KH3AP_PINNED_UE4SS_COMMIT} "
        "(${KH3AP_PINNED_UE4SS_REPOSITORY})")
endif()

set(_uepseudo_path "${UE4SS_SRC}/deps/first/Unreal")
if(NOT EXISTS "${_uepseudo_path}/.git")
    message(FATAL_ERROR "Official UEPseudo checkout is missing. Run scripts/setup.ps1.")
endif()
execute_process(
    COMMAND "${GIT_EXECUTABLE}" rev-parse HEAD
    WORKING_DIRECTORY "${_uepseudo_path}"
    RESULT_VARIABLE _uepseudo_revision_result
    OUTPUT_VARIABLE _uepseudo_revision
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET)
if(NOT _uepseudo_revision_result EQUAL 0 OR NOT _uepseudo_revision STREQUAL KH3AP_PINNED_UEPSEUDO_COMMIT)
    message(FATAL_ERROR "Expected official UEPseudo revision ${KH3AP_PINNED_UEPSEUDO_COMMIT}, found '${_uepseudo_revision}'. Run scripts/setup.ps1.")
endif()
execute_process(
    COMMAND "${GIT_EXECUTABLE}" status --porcelain --untracked-files=all --ignore-submodules=none
    WORKING_DIRECTORY "${_uepseudo_path}"
    RESULT_VARIABLE _uepseudo_status_result
    OUTPUT_VARIABLE _uepseudo_status
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET)
if(NOT _uepseudo_status_result EQUAL 0 OR _uepseudo_status)
    message(FATAL_ERROR "The official UEPseudo checkout has local changes or could not be inspected. Use a clean checkout of the pinned revision.")
endif()

execute_process(
    COMMAND "${GIT_EXECUTABLE}" status --porcelain --untracked-files=no --ignore-submodules=none
    WORKING_DIRECTORY "${UE4SS_SRC}"
    RESULT_VARIABLE _ue4ss_status_result
    OUTPUT_VARIABLE _ue4ss_status
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET)
if(NOT _ue4ss_status_result EQUAL 0)
    message(FATAL_ERROR "Unable to inspect the ue4ss-goa dependency worktree")
endif()
# Only the verified UEPseudo worktree may differ from the UE4SS gitlink.
# A staged change to that gitlink still appears in the first status column.
string(REGEX REPLACE "(^|\n) M deps/first/Unreal(\n|$)" "\\1" _ue4ss_status "${_ue4ss_status}")
if(_ue4ss_status)
    if(KH3AP_ALLOW_UNPINNED_UE4SS)
        message(WARNING "ue4ss-goa has tracked local changes; this is not a release build")
    else()
        message(FATAL_ERROR
            "ue4ss-goa has tracked local changes. Release builds require the clean pinned checkout; "
            "set KH3AP_ALLOW_UNPINNED_UE4SS=ON only for local research.")
    endif()
endif()

execute_process(
    COMMAND "${GIT_EXECUTABLE}" submodule status --recursive -- . ":(exclude)deps/first/Unreal"
    WORKING_DIRECTORY "${UE4SS_SRC}"
    RESULT_VARIABLE _ue4ss_submodule_result
    OUTPUT_VARIABLE _ue4ss_submodule_status
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET)
if(NOT _ue4ss_submodule_result EQUAL 0 OR _ue4ss_submodule_status MATCHES "(^|\n)[-+U]")
    message(FATAL_ERROR
        "ue4ss-goa submodules are missing or do not match the pinned revision. Run scripts/setup.ps1.")
endif()

set(_dirty false)
if(_ue4ss_status)
    set(_dirty true)
endif()
set(_research false)
if(KH3AP_ALLOW_UNPINNED_UE4SS)
    set(_research true)
endif()
set(_release_eligible false)
if(NOT _dirty AND NOT _research AND _ue4ss_revision STREQUAL KH3AP_PINNED_UE4SS_COMMIT)
    set(_release_eligible true)
endif()
if(DEFINED PROVENANCE_FILE)
    kh3ap_write_if_different("${PROVENANCE_FILE}"
        "{\n  \"ue4ss_revision\": \"${_ue4ss_revision}\",\n  \"uepseudo_revision\": \"${_uepseudo_revision}\",\n  \"ue4ss_dirty\": ${_dirty},\n  \"allow_unpinned_ue4ss\": ${_research},\n  \"release_eligible\": ${_release_eligible}\n}\n")
endif()
