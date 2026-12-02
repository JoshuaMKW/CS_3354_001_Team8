#include "user/SecurityRoutes.h"
#include "common/Http.h"
#include "common/Json.h"
#include "user/Totp.h"
#include "user/Crypto.h"
#include <ctime>
namespace cramberry {void registerSecurityRoutes(drogon::HttpAppFramework& app,const data::Database& db,const AuthGuard& guard){using namespace drogon;
    app.registerHandler("/api/mfa",guard([&db](const http::HttpRequestPtr&,const std::string& id){
        auto rows=db.exec("SELECT enabled FROM mfa WHERE student_id=$1",id);Json::Value v;v["enabled"]=!rows.empty()&&rows[0]["enabled"].as<int>()==1;return http::json(v);
    }),{Get});
    app.registerHandler("/api/mfa/setup",guard([&db](const http::HttpRequestPtr&,const std::string& id){
        auto rows=db.exec("SELECT enabled FROM mfa WHERE student_id=$1",id);
        if(!rows.empty()&&rows[0]["enabled"].as<int>()==1)return http::error(k409Conflict,"MFA is already enabled");
        auto secret=newTotpSecret();db.exec("INSERT INTO mfa(student_id,secret,enabled,last_step) VALUES($1,$2,0,-1) ON CONFLICT(student_id) DO UPDATE SET secret=excluded.secret,last_step=-1 WHERE mfa.enabled=0",id,secret);
        Json::Value v;v["secret"]=secret;v["uri"]="otpauth://totp/Cramberry:"+id+"?secret="+secret+"&issuer=Cramberry";return http::json(v);
    }),{Post});
    app.registerHandler("/api/mfa/enable",guard([&db](const http::HttpRequestPtr& req,const std::string& id){
        auto b=http::body(req);if(!b||!(*b)["code"].isString())return http::badBody();
        auto rows=db.exec("SELECT secret FROM mfa WHERE student_id=$1 AND enabled=0",id);if(rows.empty())return http::error(k409Conflict,"Start MFA setup first");
        auto step=verifyTotp(rows[0]["secret"].as<std::string>(),(*b)["code"].asString(),std::time(nullptr));
        if(step<0)return http::error(k400BadRequest,"Invalid authenticator code");
        auto tx=db.begin();tx.exec("UPDATE mfa SET enabled=1,last_step=$1 WHERE student_id=$2",step,id);tx.exec("DELETE FROM sessions WHERE student_id=$1",id);tx.commit();
        return http::noContent();
    }),{Post});
    app.registerHandler("/api/mfa",guard([&db](const http::HttpRequestPtr& req,const std::string& id){
        auto b=http::body(req);if(!b||!(*b)["code"].isString()||!(*b)["password"].isString())return http::badBody();
        auto rows=db.exec("SELECT m.secret,s.password_hash FROM mfa m JOIN students s ON s.id=m.student_id WHERE m.student_id=$1",id);
        if(rows.empty()||!crypto::verifyPassword((*b)["password"].asString(),rows[0]["password_hash"].as<std::string>())||verifyTotp(rows[0]["secret"].as<std::string>(),(*b)["code"].asString(),std::time(nullptr))<0)return http::error(k401Unauthorized,"Password or code is incorrect");
        auto tx=db.begin();tx.exec("DELETE FROM mfa WHERE student_id=$1",id);tx.exec("DELETE FROM sessions WHERE student_id=$1",id);tx.commit();return http::noContent();
    },AuthGuard::Speed::Slow),{Delete});

}}
