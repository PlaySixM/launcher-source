# The services of this distribution (service.json): read once here, written to generated/launcher_service.hpp for the C++ code
# and generated/service.js for the page. No other file of the launcher names an address, a folder or a server of its own;
# launcher/tests/service_places_test.cjs checks that.
get_filename_component(_launcher_root "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
include("${_launcher_root}/official/settings.cmake" OPTIONAL)
set(SIXM_LAUNCHER_SERVICE_FILE "${CMAKE_CURRENT_LIST_DIR}/service.json" CACHE FILEPATH "The services this launcher uses (service.json)")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${SIXM_LAUNCHER_SERVICE_FILE}")
file(READ "${SIXM_LAUNCHER_SERVICE_FILE}" _service)
function(_launcher_service_get out)
  string(JSON _value ERROR_VARIABLE _error GET "${_service}" ${ARGN})
  if(_error)
    message(FATAL_ERROR "${SIXM_LAUNCHER_SERVICE_FILE}: ${ARGN}: ${_error}")
  endif()
  if(_value MATCHES "[\"\\\\'\n]")
    message(FATAL_ERROR "${SIXM_LAUNCHER_SERVICE_FILE}: ${ARGN} holds a character it may not")
  endif()
  set(${out} "${_value}" PARENT_SCOPE)
endfunction()
foreach(_field IN ITEMS product folder accounts website accounts_staging website_staging chat source_repository update_feed phone_market)
  _launcher_service_get(_s_${_field} ${_field})
endforeach()
foreach(_field IN ITEMS accounts website accounts_staging website_staging phone_market)
  if(_s_${_field} AND NOT _s_${_field} MATCHES "^https://[a-z0-9.-]+(:[0-9]+)?$")
    message(FATAL_ERROR "${SIXM_LAUNCHER_SERVICE_FILE}: ${_field} must be an https:// address without a path, or empty")
  endif()
endforeach()
foreach(_field IN ITEMS chat source_repository update_feed)
  if(_s_${_field} AND NOT _s_${_field} MATCHES "^https://")
    message(FATAL_ERROR "${SIXM_LAUNCHER_SERVICE_FILE}: ${_field} must be an https:// address, or empty")
  endif()
endforeach()
if(NOT _s_product OR NOT _s_folder MATCHES "^[A-Za-z0-9 ._-]+$")
  message(FATAL_ERROR "${SIXM_LAUNCHER_SERVICE_FILE}: product and folder may not be empty")
endif()
# How the texts name them, also when there is none.
foreach(_pair IN ITEMS "accounts|the account service" "website|the website" "phone_market|")
  string(REPLACE "|" ";" _pair "${_pair}")
  list(GET _pair 0 _field)
  list(GET _pair 1 _none)
  string(REGEX REPLACE "^https://" "" _n_${_field} "${_s_${_field}}")
  if(NOT _n_${_field})
    set(_n_${_field} "${_none}")
  endif()
endforeach()
set(_n_chat "${_s_chat}")
if(NOT _n_chat)
  set(_n_chat "your community's pages")
endif()
set(_has_staging 0)
if(_s_accounts_staging AND _s_website_staging)
  set(_has_staging 1)
endif()
foreach(_key IN ITEMS larpcity vodka_continued vodka_rdna)
  _launcher_service_get(_page_${_key} port_pages ${_key})
  if(NOT _page_${_key} STREQUAL "" AND NOT _page_${_key} MATCHES "^https://[^/]+/")
    message(FATAL_ERROR "${SIXM_LAUNCHER_SERVICE_FILE}: port_pages ${_key} must be an https:// address, or empty")
  endif()
endforeach()
set(_official "")
set(_has_official 0)
string(JSON _type TYPE "${_service}" official_server)
if(_type STREQUAL "OBJECT")
  set(_has_official 1)
  foreach(_key IN ITEMS id name host port mode pin)
    _launcher_service_get(_o_${_key} official_server ${_key})
  endforeach()
  set(_official "{\"${_o_id}\", \"${_o_name}\", \"${_o_host}\", ${_o_port}, \"${_o_mode}\", \"${_o_pin}\"}")
else()
  set(_official "{\"\", \"\", \"\", 0, \"\", \"\"}")
endif()
set(_saves "")
string(JSON _count LENGTH "${_service}" starting_saves)
if(_count GREATER 0)
  math(EXPR _last "${_count} - 1")
  foreach(_i RANGE ${_last})
    foreach(_key IN ITEMS id label detail url sha256 size)
      _launcher_service_get(_v_${_key} starting_saves ${_i} ${_key})
    endforeach()
    string(APPEND _saves " \\\n    {\"${_v_id}\", \"${_v_label}\", \"${_v_detail}\", \"${_v_url}\", \"${_v_sha256}\", ${_v_size}},")
  endforeach()
endif()
set(SIXM_LAUNCHER_GENERATED "${CMAKE_CURRENT_BINARY_DIR}/launcher_generated")
file(CONFIGURE OUTPUT "${SIXM_LAUNCHER_GENERATED}/launcher_service.hpp" CONTENT [[
// Written by launcher/service.cmake from service.json. Do not edit.
#pragma once
#define SERVICE_PRODUCT "@_s_product@"
#define SERVICE_FOLDER "@_s_folder@"                     // below %LOCALAPPDATA%
#define SERVICE_ACCOUNTS "@_s_accounts@"                 // the account service ("" = none)
#define SERVICE_WEBSITE "@_s_website@"                   // "" = none
#define SERVICE_HAS_STAGING @_has_staging@
#define SERVICE_ACCOUNTS_STAGING "@_s_accounts_staging@"
#define SERVICE_WEBSITE_STAGING "@_s_website_staging@"
#define SERVICE_AUTH_NAME "@_n_accounts@"                // in a sentence
#define SERVICE_SITE_NAME "@_n_website@"                 // in a sentence
#define SERVICE_CHAT_NAME "@_n_chat@"                    // in a sentence
#define SERVICE_SOURCE_REPOSITORY "@_s_source_repository@"
#define SERVICE_UPDATE_FEED "@_s_update_feed@"           // "" = no updates
#define SERVICE_PHONE_MARKET "@_n_phone_market@"         // the phone's market page ("" = none)
#define SERVICE_PAGE_LARPCITY "@_page_larpcity@"          // where a player gets a port ("" = no link)
#define SERVICE_PAGE_VODKA_CONTINUED "@_page_vodka_continued@"
#define SERVICE_PAGE_VODKA_RDNA "@_page_vodka_rdna@"
#define SERVICE_HAS_OFFICIAL_SERVER @_has_official@
#define SERVICE_OFFICIAL_SERVER @_official@
#define SERVICE_STARTING_SAVES@_saves@
]] @ONLY)
file(CONFIGURE OUTPUT "${SIXM_LAUNCHER_GENERATED}/service.js" CONTENT [[
// Written by launcher/service.cmake from service.json. Do not edit.
globalThis.LAUNCHER_SERVICE = { accounts: '@_s_accounts@', website: '@_s_website@', accountsStaging: '@_s_accounts_staging@', websiteStaging: '@_s_website_staging@', auth: '@_n_accounts@', site: '@_n_website@', chat: "@_n_chat@", source: '@_s_source_repository@' };
]] @ONLY)
message(STATUS "Launcher services: ${SIXM_LAUNCHER_SERVICE_FILE} (accounts: ${_s_accounts})")
