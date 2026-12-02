#pragma once
#include <drogon/drogon.h>
#include "data-api/Database.h"
#include "user/AuthGuard.h"
namespace cramberry {void registerSecurityRoutes(drogon::HttpAppFramework&,const data::Database&,const AuthGuard&);}
