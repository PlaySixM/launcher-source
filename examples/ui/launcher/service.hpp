#pragma once
// Whose services this launcher uses. All of it comes from service.json (service.cmake). A test built without CMake gets the
// neutral values below: no account service, no list, no updates.
#if __has_include("launcher_service.hpp")
#include "launcher_service.hpp"
#else
#define SERVICE_PRODUCT "SixM community build"
#define SERVICE_FOLDER "SixM-community"
#define SERVICE_ACCOUNTS ""
#define SERVICE_WEBSITE ""
#define SERVICE_HAS_STAGING 0
#define SERVICE_ACCOUNTS_STAGING ""
#define SERVICE_WEBSITE_STAGING ""
#define SERVICE_AUTH_NAME "the account service"
#define SERVICE_SITE_NAME "the website"
#define SERVICE_CHAT_NAME "your community's pages"
#define SERVICE_SOURCE_REPOSITORY ""
#define SERVICE_UPDATE_FEED ""
#define SERVICE_PHONE_MARKET ""
#define SERVICE_HAS_OFFICIAL_SERVER 0
#define SERVICE_OFFICIAL_SERVER {"", "", "", 0, "", ""}
#define SERVICE_STARTING_SAVES
#endif
