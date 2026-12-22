#include "pet_http.hpp"

#include "bars_scene.hpp"
#include "clock_scene.hpp"
#include "shift_scene.hpp"
#include "count_scene.hpp"
#include "firefly_scene.hpp"
#include "gif_header.hpp"
#include "flame_scene.hpp"
#include "flower_scene.hpp"
#include "mochi_scene.hpp"
#include "pendulum_scene.hpp"
#include "photo_scene.hpp"
#include "tank.hpp"
#include "tank_care.hpp"
#include "wifi_provision.hpp"
#include "wifi_time.hpp"

#include <esp_http_server.h>
#include <esp_log.h>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <atomic>
#include <cstdlib>
#include <cstdio>
#include <cstring>

namespace {

constexpr const char* kTag = "pet";

httpd_handle_t s_server = nullptr;
std::atomic<uint8_t> s_scene{0};

const char* SceneLabel(uint8_t scene) {
    switch (scene) {
        case 0:
            return "鱼缸";
        case 1:
            return "时间";
        case 2:
            return "树";
        case 3:
            return "律动";
        case 4:
            return "篝火";
        case 5:
            return "雪景球";
        case 6:
            return "烟花";
        case 7:
            return "动图";
        case 8:
            return "太阳系";
        case 9:
            return "蒲公英";
        case 10:
            return "落花";
        case 11:
            return "钟表";
        case 13:
            return "庆祝";
        case 14:
            return "庆祝";
        case 15:
            return "照片";
        case 16:
            return "配网";
        case 17:
            return "夜雨";
        case 18:
            return "穿梭";
        case 19:
            return "激光";
        case 20:
            return "极光";
        case 21:
            return "等离子";
        case 22:
            return "花朵";
        case 23:
            return "团子";
        case 24:
            return "摆";
        case 25:
            return "下班";
        default:
            return "画面";
    }
}

constexpr char kPage[] =
    "<!DOCTYPE html><html><head><meta charset=utf-8>"
    "<meta name=viewport content=\"width=device-width,initial-scale=1\">"
    "<title>桌面</title><style>"
    "body{margin:0;background:#14110e;color:#f3e6cf;font-family:sans-serif}"
    "main{max-width:380px;margin:0 auto;padding:28px 20px 40px}"
    "h1{font-size:28px;font-weight:600;margin:0}"
    ".sub{color:#b7aa96;margin:6px 0 18px}"
    ".line{font-size:22px;line-height:1.45;min-height:3.2em;margin:0 0 22px}"
    ".row{display:flex;justify-content:space-between;color:#b7aa96;font-size:13px;margin-top:12px}"
    ".bar{height:8px;background:#2a241e;border-radius:99px;overflow:hidden;margin-top:6px}"
    ".bar i{display:block;height:100%;width:0;background:#e7c99a}"
    "#mochi>button{display:block;width:100%;margin-top:14px;padding:16px;font-size:18px;border:0;"
    "border-radius:14px;background:#f3e6cf;color:#2a2118}"
    "#tank h1{padding-bottom:12px;border-bottom:1px solid #3a3228;margin-bottom:4px}"
    "#tank .tank_card{background:#2a241e;border-radius:18px;padding:16px 18px;margin-top:14px}"
    "#tank .tank_card h2,#tank_health{margin:0;font-size:22px;font-weight:600;color:#f3e6cf}"
    "#tank_line,#tank_why,#tank_env{margin:8px 0 0;color:#b7aa96;font-size:15px;line-height:1.5}"
    "#tank .tank_acts{display:grid;grid-template-columns:1fr 1fr;gap:10px;margin-top:14px}"
    "#tank .tank_acts button{margin:0;padding:15px 8px;font-size:17px;border:0;border-radius:14px;"
    "background:#f3e6cf;color:#2a2118}"
    "#tank .tank_acts button.wide{grid-column:1/-1}"
    "#tank_reel.hot{background:#e7a23a;color:#2a2118}"
    "#tank label{display:block;margin:0;color:#b7aa96;font-size:14px}"
    "#tank label+label{margin-top:14px}"
    "#tank select{display:block;width:100%;box-sizing:border-box;margin-top:8px;padding:12px 14px;"
    "border:1px solid #3a3228;border-radius:12px;background:#1c1814;color:#f3e6cf;font-size:18px}"
    "small{display:block;color:#8d8274;margin-top:18px;line-height:1.5}"
    "body.photo{background:#07090b;color:#f4efe6;font-family:Avenir Next,PingFang SC,sans-serif}"
    "body.photo main{max-width:880px;padding:28px 16px 48px}"
    "body.photo h1{font-family:Palatino,Songti SC,serif;font-weight:600;font-size:40px;text-align:center;margin:0}"
    ".tagline{margin:12px auto 22px;text-align:center;color:#9aa3ad;font-size:15px}"
    ".cols{display:grid;grid-template-columns:1fr;gap:16px}"
    ".panel{background:rgba(18,22,26,.92);border:1px solid rgba(244,239,230,.12);border-radius:18px;overflow:hidden;"
    "box-shadow:0 24px 60px rgba(0,0,0,.35)}"
    ".panel-bar{display:flex;align-items:center;justify-content:space-between;height:48px;padding:0 16px;"
    "border-bottom:1px solid rgba(244,239,230,.12)}"
    ".panel-bar h2{margin:0;font-size:15px;font-weight:600}"
    ".status{margin:0;color:#9aa3ad;font-size:12px}"
    ".device-idle small{color:#9aa3ad;margin-top:4px}"
    ".text-btn{border:0;background:transparent;color:#9aa3ad;padding:6px 8px;border-radius:8px;width:auto;margin:0}"
    ".viewport{position:relative;height:min(78vw,420px);background:#050607}"
    ".uploader{position:absolute;inset:14px;display:grid;place-content:center;text-align:center;gap:6px;cursor:pointer;"
    "border:1px dashed rgba(226,180,90,.35);border-radius:14px}"
    ".uploader strong{font-family:Palatino,Songti SC,serif;font-size:24px;font-weight:600}"
    ".uploader em{font-style:normal;color:#9aa3ad;font-size:14px}"
    ".cropper{position:absolute;inset:0;overflow:hidden;touch-action:none}"
    ".cropper img{position:absolute;max-width:none;pointer-events:none}"
    ".crop-frame{position:absolute;box-sizing:border-box;border:1.5px solid rgba(255,245,220,.95);"
    "box-shadow:0 0 0 9999px rgba(0,0,0,.58);touch-action:none}"
    ".rule{position:absolute;inset:0;pointer-events:none;background:"
    "linear-gradient(to right,transparent 33%,rgba(255,255,255,.28) 33%,rgba(255,255,255,.28) 33.5%,transparent 33.5%,transparent 66.5%,rgba(255,255,255,.28) 66.5%,rgba(255,255,255,.28) 67%,transparent 67%),"
    "linear-gradient(to bottom,transparent 33%,rgba(255,255,255,.28) 33%,rgba(255,255,255,.28) 33.5%,transparent 33.5%,transparent 66.5%,rgba(255,255,255,.28) 66.5%,rgba(255,255,255,.28) 67%,transparent 67%)}"
    ".knob{position:absolute;width:16px;height:16px;margin:0;padding:0;border:0;border-radius:3px;background:#e2b45a;"
    "box-shadow:0 0 0 2px #15110a}"
    ".tl{left:-8px;top:-8px}.tr{right:-8px;top:-8px}.bl{left:-8px;bottom:-8px}.br{right:-8px;bottom:-8px}"
    ".preview{display:grid;place-items:center}"
    ".device{position:relative;width:min(100% - 32px,360px);aspect-ratio:1;background:#000;border-radius:10px;overflow:hidden;"
    "box-shadow:inset 0 0 0 1px rgba(255,255,255,.08),0 18px 40px rgba(0,0,0,.45)}"
    "#prev{width:100%;height:100%;display:block;background:#000}"
    ".device-idle{position:absolute;inset:0;display:grid;place-content:center;text-align:center;color:#9aa3ad;"
    "background:repeating-linear-gradient(0deg,rgba(255,255,255,.03) 0 1px,transparent 1px 4px)}"
    ".device-idle.hide{display:none}"
    ".device-idle span{font-family:Palatino,Songti SC,serif;font-size:20px;color:rgba(244,239,230,.72)}"
    ".dock{margin-top:16px}"
    ".dock-card{padding:16px 18px;border-radius:18px;border:1px solid rgba(244,239,230,.12);background:rgba(18,22,26,.92)}"
    ".dock-row{display:grid;grid-template-columns:1fr;gap:14px;justify-items:center}"
    ".chip{width:min(100%,280px);display:grid;gap:6px;color:#9aa3ad;font-size:12px}"
    ".chip b{color:#e2b45a;font-weight:600}"
    ".chip input{width:100%;accent-color:#e2b45a}"
    ".cta{min-width:168px;margin:0;padding:14px 24px;border:0;border-radius:999px;font-weight:700;color:#1a1208;"
    "background:linear-gradient(180deg,#ecc36f,#b07d2c);box-shadow:0 10px 28px rgba(176,125,44,.28)}"
    ".cta:disabled{opacity:.38}"
    ".hint{margin:14px 0 0;text-align:center;color:#9aa3ad;font-size:14px}"
    "#count label{display:block;margin-top:14px;color:#b7aa96;font-size:14px}"
    "#count input[type=text],#count input[type=number]{display:block;width:100%;box-sizing:border-box;margin-top:6px;"
    "padding:12px;border:0;border-radius:12px;background:#2a241e;color:#f3e6cf;font-size:18px}"
    "#count input[type=color],#hue input[type=color],#bloom input[type=color],#swing input[type=color],#mochi input[type=color]{width:72px;height:40px;margin-top:8px;border:0;padding:0;background:transparent}"
    "#count .pair{display:flex;gap:12px}"
    "#count .pair label{flex:1}"
    ".swatches{display:flex;gap:8px;margin-top:10px}"
    ".swatches button{width:36px;height:36px;margin:0;padding:0;border-radius:50%;border:2px solid #3a3228}"
    "#count>button.save,#hue>button.save,#bloom button.save,#swing button.save,#clock button.save,#reel button.save,#reel label.save{display:block;width:100%;margin-top:14px;padding:16px;font-size:18px;border:0;text-align:center;box-sizing:border-box;"
    "border-radius:14px;background:#f3e6cf;color:#2a2118}"
    ".poster{margin-top:16px;height:148px;border-radius:14px;background:#000;display:flex;flex-direction:column;"
    "align-items:center;justify-content:center;gap:2px}"
    ".poster b{font-family:Arial Rounded MT Bold,Arial,sans-serif;font-size:28px;line-height:1.05}"
    ".blob{margin-top:16px;height:168px;border-radius:14px;background:#1a100c}"
    "#bloom h2,#swing h2,#clock h2,#shift h2{margin:22px 0 0;font-size:15px;font-weight:600;color:#f3e6cf}"
    "#bloom label,#swing label,#clock label,#shift label{display:block;margin-top:12px;color:#b7aa96;font-size:14px}"
    "#clock input[type=range]{display:block;width:100%;margin-top:8px;accent-color:#ff5d8f}"
    "#shift .days{display:flex;gap:8px;flex-wrap:wrap;margin-top:8px}"
    "#shift .days button{width:40px;height:40px;border:0;border-radius:10px;background:#3a3128;color:#f3e6cf}"
    "#shift .days button.on{background:#f3e6cf;color:#2a2118}"
    "#shift input[type=time]{display:block;width:100%;box-sizing:border-box;margin-top:6px;padding:12px;border:0;border-radius:10px;background:#2a241e;color:#f3e6cf;font-size:16px}"
    "#shift button.save{display:block;width:100%;margin-top:14px;padding:16px;font-size:18px;border:0;border-radius:14px;background:#f3e6cf;color:#2a2118;text-align:center;box-sizing:border-box}"
    "#clock .swatches button.on{border-color:#f3e6cf}"
    "#bloom_auto{display:block;width:100%;margin-top:4px;padding:16px;font-size:18px;border:0;border-radius:14px;"
    "background:#2a241e;color:#f3e6cf}"
    "#bloom_auto.on{background:#f3e6cf;color:#2a2118}"
    "#bloom .choices,#swing .choices{display:flex;flex-wrap:wrap;gap:8px;margin-top:10px}"
    "#bloom .choices button,#swing .choices button{flex:1;min-width:64px;margin:0;padding:12px 8px;border:0;border-radius:12px;"
    "background:#2a241e;color:#f3e6cf;font-size:16px}"
    "#bloom .choices button.on,#swing .choices button.on{background:#f3e6cf;color:#2a2118}"
    "#bloom .block.off{opacity:.38}"
    "#bloom .block.off .choices button{pointer-events:none}"
    "#reel_prev{display:block;width:180px;height:180px;margin:16px auto;background:#000;image-rendering:pixelated}"
    "#reel input[type=file]{display:none}"
    "</style></head><body><main>"
    "<section id=tank hidden><h1>鱼缸</h1>"
    "<div class=tank_card><h2>喂食</h2><p id=tank_line>……</p></div>"
    "<div class=tank_card><p id=tank_health>安稳</p><p id=tank_why></p><p id=tank_env></p></div>"
    "<div class=tank_card>"
    "<label>一次投喂<select id=tank_pellets>"
    "<option value=2>2</option><option value=4 selected>4</option><option value=6>6</option>"
    "</select></label>"
    "<label>吓跑灵敏度<select id=tank_sense>"
    "<option value=0>低</option><option value=1 selected>中</option><option value=2>高</option>"
    "</select></label></div>"
    "<div class=tank_acts>"
    "<button type=button onclick=\"act('feed')\">喂鱼</button>"
    "<button type=button onclick=\"airNow()\">增氧</button>"
    "<button type=button class=wide onclick=\"fishAct('add')\">添加鱼</button>"
    "<button type=button onclick=\"fishAct('cast')\">钓鱼</button>"
    "<button type=button id=tank_reel onclick=\"fishAct('reel')\">抬杆</button>"
    "</div>"
    "<small>屏幕停在鱼缸时，饲料从水面落下。长按机身按键也同样喂一次。健康、温度和氧气只显示在这里。</small></section>"
    "<section id=photo hidden>"
    "<header class=hero><h1>像素照片</h1><p class=tagline>裁切预览，生成后交给板子</p></header>"
    "<div class=cols>"
    "<article class=panel><header class=panel-bar><h2>原图裁切</h2>"
    "<button type=button class=text-btn id=reupload>换图</button></header>"
    "<div class=viewport id=vp>"
    "<label class=uploader id=drop><input id=file type=file accept='image/*' hidden>"
    "<strong>放入一张照片</strong><em>点这里选择 · JPG / PNG</em></label>"
    "<div class=cropper id=cropper hidden><img id=cimg alt='' draggable=false>"
    "<div class=crop-frame id=cframe><span class=rule></span>"
    "<button type=button class='knob tl' data-k=tl></button>"
    "<button type=button class='knob tr' data-k=tr></button>"
    "<button type=button class='knob bl' data-k=bl></button>"
    "<button type=button class='knob br' data-k=br></button></div></div></div></article>"
    "<article class=panel><header class=panel-bar><h2>屏幕预览</h2><p class=status id=meta>120 × 120</p></header>"
    "<div class='viewport preview'><div class=device>"
    "<canvas id=prev width=120 height=120></canvas>"
    "<div class=device-idle id=idle><span>等待生成</span><small>裁好后点下方按钮</small></div>"
    "</div></div></article></div>"
    "<section class=dock><div class=dock-card><div class=dock-row>"
    "<label class='chip gain'><span>增益 <b id=gain_n>1.10</b></span>"
    "<input id=gain type=range min=70 max=160 value=110></label>"
    "<button type=button class=cta id=send disabled>交给板子</button>"
    "</div><p class=hint id=photo_line>先裁切，看过右边的预览，再交给板子。</p></div></section></section>"
    "<section id=count hidden><h1>庆祝</h1>"
    "<p class=line id=count_line>英文会按屏幕宽度排成一行或两行。</p>"
    "<div class=poster><b id=pv1>Happy</b><b id=pv2>New Year</b></div>"
    "<label>祝福<input id=words type=text maxlength=16 value='Happy New Year' autocomplete=off></label>"
    "<label>颜色<input id=ink type=color value='#FFC14A'></label>"
    "<div class=swatches>"
    "<button type=button class=swatch data-c='#FFC14A' style='background:#FFC14A'></button>"
    "<button type=button class=swatch data-c='#FF7EB0' style='background:#FF7EB0'></button>"
    "<button type=button class=swatch data-c='#FFF6E8' style='background:#FFF6E8'></button>"
    "<button type=button class=swatch data-c='#7EC8FF' style='background:#7EC8FF'></button>"
    "<button type=button class=swatch data-c='#7DDE9A' style='background:#7DDE9A'></button>"
    "<button type=button class=swatch data-c='#FF5A5A' style='background:#FF5A5A'></button>"
    "</div>"
    "<div class=pair><label>从<input id=from type=number min=0 max=60 value=10></label>"
    "<label>到<input id=to type=number min=0 max=60 value=1></label></div>"
    "<button type=button class=save id=count_save>用这句</button>"
    "<small>最多 16 个英文字母和标点。放不下的句子会分成两行，比如 Happy / New Year。</small></section>"
    "<section id=hue hidden><h1 id=hue_name>篝火</h1>"
    "<p class=line id=ink_line>火从底部这个颜色烧上去。</p>"
    "<div class=blob id=ink_prev></div>"
    "<label>颜色<input id=look type=color value='#FF1E00'></label>"
    "<div class=swatches id=sw_flame>"
    "<button type=button class=look data-c='#FF1E00' style='background:#FF1E00'></button>"
    "<button type=button class=look data-c='#FF8A1A' style='background:#FF8A1A'></button>"
    "<button type=button class=look data-c='#FFC14A' style='background:#FFC14A'></button>"
    "<button type=button class=look data-c='#3D8BFF' style='background:#3D8BFF'></button>"
    "<button type=button class=look data-c='#3DDC7A' style='background:#3DDC7A'></button>"
    "<button type=button class=look data-c='#E85AD0' style='background:#E85AD0'></button>"
    "</div>"
    "<div class=swatches id=sw_bars hidden>"
    "<button type=button class=look data-c='#5ADCFF' style='background:#5ADCFF'></button>"
    "<button type=button class=look data-c='#FFC14A' style='background:#FFC14A'></button>"
    "<button type=button class=look data-c='#FF7EB0' style='background:#FF7EB0'></button>"
    "<button type=button class=look data-c='#7DDE9A' style='background:#7DDE9A'></button>"
    "<button type=button class=look data-c='#FF8A3D' style='background:#FF8A3D'></button>"
    "<button type=button class=look data-c='#C9A6FF' style='background:#C9A6FF'></button>"
    "</div>"
    "<button type=button class=save id=ink_save>用这个颜色</button>"
    "<small id=ink_note>木柴和星星不动。越热的地方越接近白色。</small></section>"
    "<section id=mochi hidden><h1>团子</h1><p class=sub id=who>正在连接</p><p class=line id=line>……</p>"
    "<div class=row><span>精神</span><span id=en_n></span></div><div class=bar><i id=en></i></div>"
    "<div class=row><span>亲近</span><span id=bd_n></span></div><div class=bar><i id=bd></i></div>"
    "<button onclick=\"act('poke')\">摸摸</button>"
    "<button onclick=\"act('hello')\">说说话</button>"
    "<button onclick=\"act('night')\">晚安</button>"
    "<label>颜色<input id=skin type=color value='#F7C4C1'></label>"
    "<div class=swatches>"
    "<button type=button class=skin data-c='#F7C4C1' style='background:#F7C4C1'></button>"
    "<button type=button class=skin data-c='#FFECC4' style='background:#FFECC4'></button>"
    "<button type=button class=skin data-c='#C6E6D6' style='background:#C6E6D6'></button>"
    "<button type=button class=skin data-c='#FFE08A' style='background:#FFE08A'></button>"
    "<button type=button class=skin data-c='#FFFFFF' style='background:#FFFFFF'></button>"
    "</div>"
    "<button type=button class=save id=skin_save>用这个颜色</button>"
    "<small>这个页面开着，就是你在它身边。连着摸会让它不好意思。边框跟着脸的颜色变深，深色会反过来提亮。</small></section>"
    "<section id=bloom hidden><h1>花朵</h1>"
    "<p class=line id=bloom_line>按月份换季节，天气大约一分钟换一次。</p>"
    "<button type=button id=bloom_auto>自动</button>"
    "<div class=block id=bloom_season_box><h2>季节</h2><div class=choices id=bloom_season></div></div>"
    "<div class=block id=bloom_sky_box><h2>天气</h2><div class=choices id=bloom_sky></div></div>"
    "<div class=block><h2>颜色</h2>"
    "<label>花瓣<input id=bloom_ink type=color value='#D62A30'></label>"
    "<div class=swatches>"
    "<button type=button class=petal data-c='#D62A30' style='background:#D62A30'></button>"
    "<button type=button class=petal data-c='#FF5A7A' style='background:#FF5A7A'></button>"
    "<button type=button class=petal data-c='#FFC14A' style='background:#FFC14A'></button>"
    "<button type=button class=petal data-c='#E85AD0' style='background:#E85AD0'></button>"
    "<button type=button class=petal data-c='#7D6BFF' style='background:#7D6BFF'></button>"
    "<button type=button class=petal data-c='#F4F0E6' style='background:#F4F0E6'></button>"
    "</div>"
    "<button type=button class=save id=bloom_save>用这个颜色</button></div>"
    "<small>自动打开时，季节和天气不能改。花瓣颜色随时能换，叶子仍跟着季节。</small></section>"
    "<section id=swing hidden><h1>摆</h1>"
    "<p class=line id=swing_line>改节数或力度会从头甩一次。</p>"
    "<h2>节数</h2><div class=choices id=swing_n></div>"
    "<h2>力度</h2><div class=choices id=swing_f></div>"
    "<h2>轨迹</h2>"
    "<label>颜色<input id=swing_ink type=color value='#8CBEFF'></label>"
    "<div class=swatches>"
    "<button type=button class=trail data-c='#8CBEFF' style='background:#8CBEFF'></button>"
    "<button type=button class=trail data-c='#FFC14A' style='background:#FFC14A'></button>"
    "<button type=button class=trail data-c='#FF7EB0' style='background:#FF7EB0'></button>"
    "<button type=button class=trail data-c='#7DDE9A' style='background:#7DDE9A'></button>"
    "<button type=button class=trail data-c='#C9A6FF' style='background:#C9A6FF'></button>"
    "<button type=button class=trail data-c='#F4F0E6' style='background:#F4F0E6'></button>"
    "</div>"
    "<button type=button class=save id=swing_save>用这个颜色</button>"
    "<small>适中就是现在这版。轨迹颜色马上换，杆和球不变。</small></section>"
    "<section id=reel hidden><h1>动图</h1>"
    "<p class=line id=reel_line>选一张 GIF，转成大像素后在屏幕中间循环。</p>"
    "<canvas id=reel_prev width=180 height=180></canvas>"
    "<label class=save for=reel_file>选择 GIF</label>"
    "<input id=reel_file type=file accept='image/gif,.gif'>"
    "<button type=button class=save id=reel_send disabled>交给板子</button>"
    "<small>长宽不一就居中裁成正方形，再收成 30×30。最多 12 帧。</small></section>"
    "<section id=clock hidden><h1>钟表</h1>"
    "<p class=line id=clock_line>粒子跟着声音动。主题、抖动和灵敏度可以改。</p>"
    "<h2>主题</h2>"
    "<div class=swatches id=clock_theme>"
    "<button type=button class=clocksw data-t=0 style='background:linear-gradient(135deg,#ffe9d2 50%,#ff5d8f 50%)'></button>"
    "<button type=button class=clocksw data-t=1 style='background:linear-gradient(135deg,#eaffe2 50%,#37e0a0 50%)'></button>"
    "<button type=button class=clocksw data-t=2 style='background:linear-gradient(135deg,#e6ecff 50%,#5d8bff 50%)'></button>"
    "<button type=button class=clocksw data-t=3 style='background:linear-gradient(135deg,#ffe6c2 50%,#ff7a4d 50%)'></button>"
    "</div>"
    "<label>抖动幅度 <b id=clock_amp_n>5</b><input id=clock_amp type=range min=0 max=10 value=5></label>"
    "<label>灵敏度 <b id=clock_gain_n>100</b><input id=clock_gain type=range min=50 max=200 value=100></label>"
    "<button type=button class=save id=clock_save>用这组</button>"
    "<small>有麦克风时跟着声音走。没有麦克风时，粒子自己打着拍子。</small></section>"
    "<section id=shift hidden><h1>下班</h1>"
    "<p class=line id=shift_line>亮的是上班，暗的是休息。上下班时间也可以改。</p>"
    "<h2>上班日</h2>"
    "<div class=days id=shift_days>"
    "<button type=button data-d=0>一</button><button type=button data-d=1>二</button>"
    "<button type=button data-d=2>三</button><button type=button data-d=3>四</button>"
    "<button type=button data-d=4>五</button><button type=button data-d=5>六</button>"
    "<button type=button data-d=6>日</button></div>"
    "<label>上班时间<input id=shift_on type=time value='09:00'></label>"
    "<label>下班时间<input id=shift_off type=time value='18:00'></label>"
    "<button type=button class=save id=shift_save>用这组</button></section>"
    "<section id=other hidden><h1 id=other_name>画面</h1>"
    "<p class=line>这个画面看着就好。要改的时候，短按换到鱼缸、庆祝、照片、篝火、律动或团子。</p></section>"
    "</main><script>"
    "var seen=-1;"
    "function show(id){['tank','count','photo','hue','mochi','bloom','swing','reel','clock','shift','other'].forEach(function(n){"
    "document.getElementById(n).hidden=n!==id})}"
    "function paint(j){"
    "document.body.className=j.scene===15?'photo':'';"
    "document.title=j.name;"
    "if(j.scene===0){show('tank');"
    "var play=j.play||'idle';window.tankPlay=play;"
    "var playText={idle:(j.fish||0)+' 条鱼在缸里。最多 5 条。',"
    "drop:'鱼钩正在往下放。',wait:'鱼钩在水里，等鱼咬钩。',"
    "bite:(j.bite||'有鱼')+'咬钩了，快抬杆。',lift:'正在抬杆。',"
    "caught:'钓上来了。',miss:'鱼吐钩跑了。',early:'抬早了，鱼还没咬钩。',"
    "empty:'没有鱼咬钩。',slip:'鱼挣脱了。'};"
    "document.getElementById('tank_line').textContent=j.food>0&&play==='idle'?'饲料正从水面往下沉。':(playText[play]||playText.idle);"
    "var hs={calm:'安稳',hungry:'饿了',lowair:'缺氧',cold:'偏冷',hot:'偏热',scare:'刚受惊'};"
    "document.getElementById('tank_health').textContent=hs[j.health]||'安稳';"
    "var reel=document.getElementById('tank_reel');"
    "if(play==='bite'){reel.className='hot';reel.textContent='快抬杆'}"
    "else{reel.className='';reel.textContent='抬杆'}"
    "var why=j.fed_min+' 分钟没吃到饲料 | 氧气 '+j.oxygen;"
    "if(j.temp==null)why+=' | 温度还没读到';"
    "else why+=' | '+(j.temp/10).toFixed(1)+'°C';"
    "if(j.hear==='scare')why+=' | 刚被吓到';"
    "else if(j.hear==='loud')why+=' | 有点吵';"
    "document.getElementById('tank_why').textContent=why;"
    "var env='';"
    "if(j.temp==null)env='温度还没读到';"
    "else env=(j.temp/10).toFixed(1)+'°C '+(j.climate==='cold'?'凉':j.climate==='hot'?'暖':'正好');"
    "if(j.humid==null)env+=' · 湿度还没读到';"
    "else env+=' · 湿度 '+j.humid+'%';"
    "var hear={none:'没听到麦克风',quiet:'安静',loud:'有点吵',scare:'刚被吓到'};"
    "env+=' · '+(hear[j.hear]||'没听到麦克风');"
    "document.getElementById('tank_env').textContent=env;"
    "document.getElementById('tank_pellets').value=String(j.pellets);"
    "document.getElementById('tank_sense').value=j.sense==='low'?'0':j.sense==='high'?'2':'1'}"
    "else if(j.scene===3||j.scene===4){show('hue')}"
    "else if(j.scene===13||j.scene===14){show('count')}"
    "else if(j.scene===15){show('photo')}"
    "else if(j.scene===22){show('bloom')}"
    "else if(j.scene===24){show('swing')}"
    "else if(j.scene===7){show('reel')}"
    "else if(j.scene===11){show('clock')}"
    "else if(j.scene===25){show('shift')}"
    "else if(j.scene===23){show('mochi');"
    "document.getElementById('line').textContent=j.line;"
    "document.getElementById('who').textContent=j.asleep?'在睡觉':(j.company?'你在身边':'自己待着');"
    "document.getElementById('en').style.width=j.energy+'%';"
    "document.getElementById('bd').style.width=j.bond+'%';"
    "document.getElementById('en_n').textContent=j.energy;"
    "document.getElementById('bd_n').textContent=j.bond}"
    "else{show('other');document.getElementById('other_name').textContent=j.name}}"
    "var pulling=false;"
    "function pull(){if(pulling)return Promise.resolve();pulling=true;"
    "return fetch('/status').then(function(r){return r.json()}).then(function(j){"
    "if(j.scene===23&&seen!==23)fetch('/wake',{method:'POST'});"
    "var enter=seen!==j.scene;seen=j.scene;paint(j);"
    "if(enter&&(j.scene===13||j.scene===14))cheerFill(j);"
    "if(enter&&(j.scene===3||j.scene===4))lookFill(j);"
    "if(enter&&j.scene===22)document.getElementById('bloom_ink').value='#'+(j.petal||'D62A30');"
    "if(j.scene===22)bloomFill(j);"
    "if(enter&&j.scene===23)document.getElementById('skin').value='#'+(j.skin||'F7C4C1');"
    "if(enter&&j.scene===24)document.getElementById('swing_ink').value='#'+(j.trail||'8CBEFF');"
    "if(j.scene===24)swingFill(j);"
    "if(j.scene===11)clockFill(j);"
    "if(j.scene===25)shiftFill(j)}).catch(fail).then(function(){pulling=false})}"
    "function fail(){var w=document.getElementById('who');if(w)w.textContent='没连上'}"
    "function act(n){fetch('/'+n,{method:'POST'}).then(function(){setTimeout(pull,350)}).catch(fail)}"
    "function airNow(){fetch('/air',{method:'POST'}).then(function(){setTimeout(pull,350)}).catch(fail)}"
    "function fishAct(act){fetch('/fish',{method:'POST',headers:{'Content-Type':'application/json'},"
    "body:JSON.stringify({act:act})}).then(function(r){return r.text().then(function(t){"
    "if(!r.ok)document.getElementById('tank_line').textContent=t||'没做成';"
    "setTimeout(pull,200)})}).catch(fail)}"
    "function tankSave(){fetch('/tank',{method:'POST',headers:{'Content-Type':'application/json'},"
    "body:JSON.stringify({pellets:+document.getElementById('tank_pellets').value,"
    "sense:+document.getElementById('tank_sense').value})}).then(function(){setTimeout(pull,350)}).catch(fail)}"
    "document.getElementById('tank_pellets').onchange=tankSave;"
    "document.getElementById('tank_sense').onchange=tankSave;"
    "document.querySelectorAll('.skin').forEach(function(b){b.addEventListener('click',function(){"
    "document.getElementById('skin').value=b.dataset.c})});"
    "document.getElementById('skin_save').addEventListener('click',function(){"
    "var color=document.getElementById('skin').value.replace('#','').toUpperCase();"
    "document.getElementById('line').textContent='正在换颜色…';"
    "fetch('/mochi',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({color:color})})"
    ".then(function(r){return r.text().then(function(t){if(!r.ok)throw new Error(t||'没换上');"
    "document.getElementById('line').textContent='换好了，看屏幕。';pull()})})"
    ".catch(function(e){document.getElementById('line').textContent=e.message||'没换上'})});"
    "function schedule(){var fishing=seen===0&&window.tankPlay&&window.tankPlay!=='idle';"
    "setTimeout(function(){if(pulling){schedule();return}if(seen===23)fetch('/here');"
    "pull().then(schedule).catch(function(){fail();schedule()})},fishing?300:2500)}"
    "schedule();"
    "var phImg=null,phNat={w:0,h:0},phCrop={x:0,y:0,s:0},phDrag=null;"
    "function phSay(t){document.getElementById('photo_line').textContent=t}"
    "function phFit(){var vp=document.getElementById('vp');var cw=vp.clientWidth,ch=vp.clientHeight;"
    "var sc=Math.min(cw/phNat.w,ch/phNat.h);return {l:(cw-phNat.w*sc)/2,t:(ch-phNat.h*sc)/2,sc:sc}}"
    "function phClamp(){var m=Math.min(phNat.w,phNat.h);"
    "phCrop.s=Math.max(32,Math.min(phCrop.s|0,m));"
    "phCrop.x=Math.max(0,Math.min(phCrop.x,phNat.w-phCrop.s));"
    "phCrop.y=Math.max(0,Math.min(phCrop.y,phNat.h-phCrop.s))}"
    "function phFrame(){var f=phFit(),im=document.getElementById('cimg'),fr=document.getElementById('cframe');"
    "im.style.left=f.l+'px';im.style.top=f.t+'px';im.style.width=(phNat.w*f.sc)+'px';im.style.height=(phNat.h*f.sc)+'px';"
    "fr.style.left=(f.l+phCrop.x*f.sc)+'px';fr.style.top=(f.t+phCrop.y*f.sc)+'px';"
    "fr.style.width=(phCrop.s*f.sc)+'px';fr.style.height=(phCrop.s*f.sc)+'px'}"
    "function phPreview(){phClamp();var c=document.getElementById('prev'),g=c.getContext('2d');"
    "g.fillStyle='#000';g.fillRect(0,0,120,120);"
    "g.drawImage(phImg,phCrop.x,phCrop.y,phCrop.s,phCrop.s,0,0,120,120);"
    "var d=g.getImageData(0,0,120,120),p=d.data,gain=document.getElementById('gain').value/100,sum=0;"
    "for(var i=0;i<p.length;i+=4)sum+=0.299*p[i]+0.587*p[i+1]+0.114*p[i+2];"
    "var mean=sum/14400;"
    "for(var i=0;i<p.length;i+=4){var r=p[i]*gain+mean*(1-gain),gg=p[i+1]*gain+mean*(1-gain),b=p[i+2]*gain+mean*(1-gain);"
    "var y=0.299*r+0.587*gg+0.114*b;r=y*(1-gain)+r*gain;gg=y*(1-gain)+gg*gain;b=y*(1-gain)+b*gain;"
    "p[i]=r<0?0:r>255?255:r;p[i+1]=gg<0?0:gg>255?255:gg;p[i+2]=b<0?0:b>255?255:b;p[i+3]=255}"
    "g.putImageData(d,0,0);document.getElementById('idle').classList.add('hide');return d}"
    "function phPoint(e){var r=document.getElementById('vp').getBoundingClientRect(),t=e.touches?e.touches[0]:e;"
    "return {x:t.clientX-r.left,y:t.clientY-r.top}}"
    "function phDown(e){if(!phImg)return;e.preventDefault();var f=phFit();"
    "var knob=e.target&&e.target.dataset?e.target.dataset.k:'';"
    "phDrag={knob:knob||'',p:phPoint(e),o:{x:phCrop.x,y:phCrop.y,s:phCrop.s},sc:f.sc}}"
    "function phMove(e){if(!phDrag)return;e.preventDefault();var p=phPoint(e),o=phDrag.o;"
    "var dx=(p.x-phDrag.p.x)/phDrag.sc,dy=(p.y-phDrag.p.y)/phDrag.sc;"
    "if(!phDrag.knob){phCrop.x=o.x+dx;phCrop.y=o.y+dy}"
    "else{var delta=Math.abs(dx)>Math.abs(dy)?dx:dy,nx=o.x,ny=o.y,ns=o.s;"
    "if(phDrag.knob==='br')ns=o.s+delta;"
    "else if(phDrag.knob==='tl'){ns=o.s-delta;nx=o.x+(o.s-ns);ny=o.y+(o.s-ns)}"
    "else if(phDrag.knob==='tr'){ns=o.s+(Math.abs(dx)>Math.abs(dy)?dx:-dy);ny=o.y+(o.s-ns)}"
    "else{ns=o.s+(Math.abs(dx)>Math.abs(dy)?-dx:dy);nx=o.x+(o.s-ns)}"
    "phCrop.x=nx;phCrop.y=ny;phCrop.s=ns}phClamp();phFrame()}"
    "function phUp(){if(!phDrag)return;phDrag=null;try{phPreview()}catch(err){phSay('预览失败')}}"
    "document.getElementById('cframe').addEventListener('mousedown',phDown);"
    "document.getElementById('cframe').addEventListener('touchstart',phDown,{passive:false});"
    "window.addEventListener('mousemove',phMove,{passive:false});"
    "window.addEventListener('touchmove',phMove,{passive:false});"
    "window.addEventListener('mouseup',phUp);window.addEventListener('touchend',phUp);"
    "document.getElementById('gain').addEventListener('input',function(){"
    "document.getElementById('gain_n').textContent=(this.value/100).toFixed(2);"
    "if(phImg){try{phPreview()}catch(err){phSay('预览失败')}}});"
    "document.getElementById('reupload').addEventListener('click',function(){document.getElementById('file').click()});"
    "document.getElementById('file').addEventListener('change',function(){"
    "var f=this.files&&this.files[0];this.value='';if(!f)return;"
    "var im=new Image();"
    "im.onload=function(){phImg=im;phNat={w:im.naturalWidth,h:im.naturalHeight};"
    "var side=Math.min(phNat.w,phNat.h);phCrop={x:(phNat.w-side)/2,y:(phNat.h-side)/2,s:side};"
    "document.getElementById('cimg').src=im.src;document.getElementById('drop').hidden=true;"
    "document.getElementById('cropper').hidden=false;document.getElementById('send').disabled=false;"
    "phSay('拖动方框，或拉四个角。满意后交给板子。');phFrame();try{phPreview()}catch(err){phSay('预览失败')}};"
    "im.onerror=function(){phSay('这张图打不开')};im.src=URL.createObjectURL(f)});"
    "document.getElementById('send').addEventListener('click',function(){"
    "var btn=this;if(!phImg||btn.disabled)return;var d;try{d=phPreview().data}catch(err){phSay('预览失败');return}"
    "var out=new Uint8Array(28800);"
    "for(var i=0,j=0;i<d.length;i+=4,j+=2){var rgb=((d[i]&248)<<8)|((d[i+1]&252)<<3)|(d[i+2]>>3);"
    "out[j]=rgb&255;out[j+1]=(rgb>>8)&255}"
    "btn.disabled=true;btn.textContent='发送中…';phSay('正在交给板子…');"
    "fetch('/photo',{method:'POST',headers:{'Content-Type':'application/octet-stream'},body:out})"
    ".then(function(r){return r.text().then(function(t){if(!r.ok)throw new Error(t||'没传上');phSay('换好了，看屏幕。')})})"
    ".catch(function(e){phSay(e.message||'没传上')})"
    ".then(function(){btn.disabled=false;btn.textContent='交给板子'})});"
    "function cheerClean(s){return (s||'').replace(/[^A-Za-z !?.,'&-]/g,'').replace(/\\s+/g,' ')"
    ".replace(/^\\s+|\\s+$/g,'').slice(0,16)}"
    "function cheerLines(text){var c=document.createElement('canvas').getContext('2d');"
    "c.font=\"36px 'Arial Rounded MT Bold',Arial,sans-serif\";"
    "function w(s){return c.measureText(s).width}"
    "text=cheerClean(text);if(!text)text='Happy New Year';"
    "if(w(text)<=216)return [text,''];var best=-1,gap=1e9;"
    "for(var i=0;i<text.length;i++){if(text.charAt(i)!==' ')continue;"
    "var L=text.slice(0,i),R=text.slice(i+1),lw=w(L),rw=w(R);"
    "if(lw<=216&&rw<=216&&Math.abs(lw-rw)<gap){gap=Math.abs(lw-rw);best=i}}"
    "if(best<0)return [text,''];return [text.slice(0,best),text.slice(best+1)]}"
    "function cheerPaint(){var lines=cheerLines(document.getElementById('words').value);"
    "var col=document.getElementById('ink').value;"
    "var a=document.getElementById('pv1'),b=document.getElementById('pv2');"
    "a.textContent=lines[0];b.textContent=lines[1];a.style.color=col;b.style.color=col;b.hidden=!lines[1]}"
    "function cheerFill(j){document.getElementById('words').value=j.words||'Happy New Year';"
    "document.getElementById('ink').value='#'+(j.color||'FFC14A');"
    "document.getElementById('from').value=j.from;document.getElementById('to').value=j.to;cheerPaint()}"
    "document.getElementById('words').addEventListener('input',cheerPaint);"
    "document.getElementById('ink').addEventListener('input',cheerPaint);"
    "document.querySelectorAll('.swatch').forEach(function(b){b.addEventListener('click',function(){"
    "document.getElementById('ink').value=b.dataset.c;cheerPaint()})});"
    "document.getElementById('count_save').addEventListener('click',function(){"
    "var words=cheerClean(document.getElementById('words').value);"
    "if(!words){document.getElementById('count_line').textContent='写一句英文';return}"
    "var from=Math.max(0,Math.min(60,parseInt(document.getElementById('from').value,10)||0));"
    "var to=Math.max(0,Math.min(60,parseInt(document.getElementById('to').value,10)||0));"
    "var color=document.getElementById('ink').value.replace('#','').toUpperCase();"
    "document.getElementById('words').value=words;cheerPaint();"
    "document.getElementById('count_line').textContent='正在换上…';"
    "fetch('/count',{method:'POST',headers:{'Content-Type':'application/json'},"
    "body:JSON.stringify({words:words,color:color,from:from,to:to})})"
    ".then(function(r){return r.text().then(function(t){if(!r.ok)throw new Error(t||'没换上');"
    "document.getElementById('count_line').textContent='换好了，看屏幕。'})})"
    ".catch(function(e){document.getElementById('count_line').textContent=e.message||'没换上'})});"
    "function lookPaint(){var col=document.getElementById('look').value;"
    "var prev=document.getElementById('ink_prev');"
    "if(seen===3){prev.style.background='radial-gradient(circle,'+col+' 0 16%,transparent 17% 30%,'+col+"
    "' 31% 36%,transparent 37% 46%,'+col+' 47% 54%,#14110e 55%)';return}"
    "prev.style.background='radial-gradient(circle at 50% 78%,#fff 0 8%,'+col+' 28%,#120804 72%)'}"
    "function lookFill(j){var flame=j.scene===4;"
    "document.getElementById('hue_name').textContent=flame?'篝火':'律动';"
    "document.getElementById('ink_line').textContent=flame?'火从底部这个颜色烧上去，越热越接近白。':'圆圈和光晕跟着这个颜色。';"
    "document.getElementById('ink_note').textContent=flame?'木柴和星星保持原来的颜色。':'没有麦克风时，圆圈自己打着拍子。';"
    "document.getElementById('sw_flame').style.display=flame?'flex':'none';"
    "document.getElementById('sw_bars').style.display=flame?'none':'flex';"
    "document.getElementById('look').value='#'+(flame?(j.flame||'FF1E00'):(j.ring||'5ADCFF'));lookPaint()}"
    "document.getElementById('look').addEventListener('input',lookPaint);"
    "document.querySelectorAll('.look').forEach(function(b){b.addEventListener('click',function(){"
    "document.getElementById('look').value=b.dataset.c;lookPaint()})});"
    "document.getElementById('ink_save').addEventListener('click',function(){"
    "var color=document.getElementById('look').value.replace('#','').toUpperCase();"
    "var path=seen===4?'/flame':'/bars';"
    "document.getElementById('ink_line').textContent='正在换上…';"
    "fetch(path,{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({color:color})})"
    ".then(function(r){return r.text().then(function(t){if(!r.ok)throw new Error(t||'没换上');"
    "document.getElementById('ink_line').textContent='换好了，看屏幕。'})})"
    ".catch(function(e){document.getElementById('ink_line').textContent=e.message||'没换上'})});"
    "var bloomSky=[["
    "'晴','多云','大风','下雨','打雷'],["
    "'晴','多云','大风','下雨','打雷'],["
    "'晴','多云','大风','下雨','打雷'],["
    "'晴','多云','大风','下雪']];"
    "function bloomSend(body,line){"
    "document.getElementById('bloom_line').textContent=line||'正在换上…';"
    "fetch('/flower',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(body)})"
    ".then(function(r){return r.text().then(function(t){if(!r.ok)throw new Error(t||'没换上');"
    "document.getElementById('bloom_line').textContent='换好了，看屏幕。';pull()})})"
    ".catch(function(e){document.getElementById('bloom_line').textContent=e.message||'没换上'})}"
    "function bloomFill(j){"
    "var names=['春','夏','秋','冬'];"
    "var season=j.season|0;if(season<0||season>3)season=0;"
    "var wet=bloomSky[season];"
    "var auto=j.mode===0;"
    "document.getElementById('bloom_auto').className=auto?'on':'';"
    "document.getElementById('bloom_season_box').className=auto?'block off':'block';"
    "document.getElementById('bloom_sky_box').className=auto?'block off':'block';"
    "var seasonBox=document.getElementById('bloom_season');"
    "var skyBox=document.getElementById('bloom_sky');"
    "seasonBox.innerHTML='';skyBox.innerHTML='';"
    "function add(box,text,on,fn){var b=document.createElement('button');b.type='button';b.textContent=text;"
    "if(on)b.className='on';b.addEventListener('click',fn);box.appendChild(b)}"
    "names.forEach(function(name,i){add(seasonBox,name,season===i,function(){"
    "var list=bloomSky[i];var next=j.sky>=list.length?list.length-1:j.sky;bloomSend({mode:1,season:i,sky:next})})});"
    "wet.forEach(function(name,i){add(skyBox,name,j.sky===i,function(){bloomSend({mode:1,season:season,sky:i})})});"
    "document.getElementById('bloom_auto').onclick=function(){"
    "if(auto)bloomSend({mode:1,season:season,sky:j.sky|0});else bloomSend({mode:0})};"
    "document.getElementById('bloom_line').textContent=auto?'季节和天气都按自动。大约一分钟换一种天气。':'这一季的天气固定了。'}"
    "document.querySelectorAll('.petal').forEach(function(b){b.addEventListener('click',function(){"
    "document.getElementById('bloom_ink').value=b.dataset.c})});"
    "document.getElementById('bloom_save').addEventListener('click',function(){"
    "var color=document.getElementById('bloom_ink').value.replace('#','').toUpperCase();"
    "bloomSend({color:color},'正在换颜色…')});"
    "function swingSend(body,line){"
    "document.getElementById('swing_line').textContent=line||'正在换上…';"
    "fetch('/pendulum',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(body)})"
    ".then(function(r){return r.text().then(function(t){if(!r.ok)throw new Error(t||'没换上');"
    "document.getElementById('swing_line').textContent='换好了，看屏幕。';pull()})})"
    ".catch(function(e){document.getElementById('swing_line').textContent=e.message||'没换上'})}"
    "function swingFill(j){"
    "var links=j.links|0;if(links<2||links>4)links=4;"
    "var force=j.force|0;if(force<0||force>2)force=1;"
    "var nBox=document.getElementById('swing_n');"
    "var fBox=document.getElementById('swing_f');"
    "nBox.innerHTML='';fBox.innerHTML='';"
    "function add(box,text,on,fn){var b=document.createElement('button');b.type='button';b.textContent=text;"
    "if(on)b.className='on';b.addEventListener('click',fn);box.appendChild(b)}"
    "['两节','三节','四节'].forEach(function(name,i){add(nBox,name,links===i+2,function(){swingSend({links:i+2})})});"
    "['轻','适中','用力'].forEach(function(name,i){add(fBox,name,force===i,function(){swingSend({force:i})})});"
    "document.getElementById('swing_line').textContent='改节数或力度会从头甩一次。'}"
    "document.querySelectorAll('.trail').forEach(function(b){b.addEventListener('click',function(){"
    "document.getElementById('swing_ink').value=b.dataset.c})});"
    "document.getElementById('swing_save').addEventListener('click',function(){"
    "var color=document.getElementById('swing_ink').value.replace('#','').toUpperCase();"
    "swingSend({color:color},'正在换颜色…')});"
    "function clockFill(j){"
    "var theme=j.theme|0;if(theme<0||theme>3)theme=0;"
    "var amp=j.amp|0;if(amp<0||amp>10)amp=5;"
    "var gain=j.gain|0;if(gain<50||gain>200)gain=100;"
    "document.getElementById('clock_amp').value=amp;"
    "document.getElementById('clock_gain').value=gain;"
    "document.getElementById('clock_amp_n').textContent=amp;"
    "document.getElementById('clock_gain_n').textContent=gain;"
    "document.querySelectorAll('.clocksw').forEach(function(b){b.className=b.className.replace(/\\bon\\b/,'').trim();"
    "if((b.dataset.t|0)===theme)b.className+=' on'})}"
    "function clockSend(){"
    "var theme=0;document.querySelectorAll('.clocksw').forEach(function(b){if(/\\bon\\b/.test(b.className))theme=b.dataset.t|0});"
    "var amp=document.getElementById('clock_amp').value|0;"
    "var gain=document.getElementById('clock_gain').value|0;"
    "document.getElementById('clock_line').textContent='正在换上…';"
    "fetch('/clock',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({theme:theme,amp:amp,gain:gain})})"
    ".then(function(r){return r.text().then(function(t){if(!r.ok)throw new Error(t||'没换上');"
    "document.getElementById('clock_line').textContent='换好了，看屏幕。';pull()})})"
    ".catch(function(e){document.getElementById('clock_line').textContent=e.message||'没换上'})}"
    "document.querySelectorAll('.clocksw').forEach(function(b){b.addEventListener('click',function(){"
    "document.querySelectorAll('.clocksw').forEach(function(o){o.className=o.className.replace(/\\bon\\b/,'').trim()});"
    "b.className+=' on';clockSend()})});"
    "document.getElementById('clock_amp').addEventListener('input',function(){"
    "document.getElementById('clock_amp_n').textContent=this.value});"
    "document.getElementById('clock_gain').addEventListener('input',function(){"
    "document.getElementById('clock_gain_n').textContent=this.value});"
    "document.getElementById('clock_save').addEventListener('click',clockSend);"
    "function shiftFill(j){"
    "var days=j.days|0;"
    "document.querySelectorAll('#shift_days button').forEach(function(b){"
    "b.className=(days&(1<<(b.dataset.d|0)))?'on':''});"
    "if(j.on)document.getElementById('shift_on').value=j.on;"
    "if(j.off)document.getElementById('shift_off').value=j.off}"
    "document.querySelectorAll('#shift_days button').forEach(function(b){b.addEventListener('click',function(){"
    "b.className=b.className==='on'?'':'on'})});"
    "document.getElementById('shift_save').addEventListener('click',function(){"
    "var days=0;document.querySelectorAll('#shift_days button').forEach(function(b){if(b.className==='on')days|=1<<(b.dataset.d|0)});"
    "var on=document.getElementById('shift_on').value;var off=document.getElementById('shift_off').value;"
    "if(!days){document.getElementById('shift_line').textContent='至少留一天上班';return}"
    "if(!on||!off||off<=on){document.getElementById('shift_line').textContent='下班要晚于上班';return}"
    "document.getElementById('shift_line').textContent='正在换上…';"
    "fetch('/shift',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({days:days,on:on,off:off})})"
    ".then(function(r){return r.text().then(function(t){if(!r.ok)throw new Error(t||'没换上');"
    "document.getElementById('shift_line').textContent='换好了，看屏幕。';pull()})})"
    ".catch(function(e){document.getElementById('shift_line').textContent=e.message||'没换上'})});"
    "var reelFrames=[],reelDelay=90,reelTimer=0,reelAt=0;"
    "function reelSay(t){document.getElementById('reel_line').textContent=t}"
    "function gifLzw(min,data,count){var out=new Uint8Array(count),bit=0;"
    "function read(n){var v=0,i,bi;for(i=0;i<n;i++){bi=bit>>3;if(bi>=data.length)return -1;"
    "if(data[bi]&(1<<(bit&7)))v|=1<<i;bit++}return v}"
    "var clear=1<<min,eoi=clear+1,size=min+1,dict=[],prev=-1,oi=0;"
    "function reset(){dict=[];var i;for(i=0;i<clear;i++)dict.push([i]);dict.push([]);dict.push([]);size=min+1}"
    "reset();while(oi<count){var code=read(size);if(code<0||code===eoi)break;if(code===clear){reset();prev=-1;continue}"
    "var entry;if(code<dict.length)entry=dict[code];else if(code===dict.length&&prev>=0)entry=dict[prev].concat(dict[prev][0]);"
    "else break;for(var k=0;k<entry.length&&oi<count;k++)out[oi++]=entry[k];"
    "if(prev>=0&&dict.length<4096){dict.push(dict[prev].concat(entry[0]));if(dict.length===(1<<size)&&size<12)size++}"
    "prev=code}return out}"
    "function gifDecode(u8){var p=0,sig=String.fromCharCode(u8[0],u8[1],u8[2],u8[3],u8[4],u8[5]);"
    "if(sig!=='GIF87a'&&sig!=='GIF89a')throw new Error('不是 GIF');p=6;"
    "function u16(){return u8[p++]|(u8[p++]<<8)}var sw=u16(),sh=u16(),packed=u8[p++],bg=u8[p++];p++;"
    "var gct=null;if(packed&128){var n=3*(1<<((packed&7)+1));gct=u8.subarray(p,p+n);p+=n}"
    "var canvas=new Uint8ClampedArray(sw*sh*4);"
    "function color(ct,k){if(!ct||k*3+2>=ct.length)return [0,0,0];return [ct[k*3],ct[k*3+1],ct[k*3+2]]}"
    "function fill(x,y,w,h,rgb){for(var yy=y;yy<y+h;yy++)for(var xx=x;xx<x+w;xx++){"
    "if(xx<0||yy<0||xx>=sw||yy>=sh)continue;var i=(yy*sw+xx)*4;canvas[i]=rgb[0];canvas[i+1]=rgb[1];canvas[i+2]=rgb[2];canvas[i+3]=255}}"
    "fill(0,0,sw,sh,color(gct,bg));var frames=[],delay=9,disposal=0,trans=-1;"
    "var prevDisp=0,prevRect=null,prevCanvas=null,started=false;"
    "function skip(){while(p<u8.length){var n=u8[p++];if(!n)break;p+=n}}"
    "while(p<u8.length){var b=u8[p++];if(b===59)break;if(b===33){var label=u8[p++];"
    "if(label===249){p++;var gp=u8[p++];delay=u16();var ti=u8[p++];trans=gp&1?ti:-1;disposal=(gp>>2)&7;p++}"
    "else skip();continue}if(b!==44)continue;var ix=u16(),iy=u16(),iw=u16(),ih=u16(),ip=u8[p++],ct=gct;"
    "if(ip&128){var cn=3*(1<<((ip&7)+1));ct=u8.subarray(p,p+cn);p+=cn}var min=u8[p++],bytes=[];"
    "while(p<u8.length){var bn=u8[p++];if(!bn)break;for(var bi=0;bi<bn;bi++)bytes.push(u8[p++])}"
    "var idx=gifLzw(min,Uint8Array.from(bytes),iw*ih),rows=[],o=0,y;"
    "if(started){if(prevDisp===2&&prevRect)fill(prevRect[0],prevRect[1],prevRect[2],prevRect[3],prevRect[4]);"
    "else if(prevDisp===3&&prevCanvas)canvas.set(prevCanvas)}"
    "var saved=disposal===3?canvas.slice():null;"
    "if(ip&64){for(y=0;y<ih;y+=8)rows[o++]=y;for(y=4;y<ih;y+=8)rows[o++]=y;for(y=2;y<ih;y+=4)rows[o++]=y;"
    "for(y=1;y<ih;y+=2)rows[o++]=y}else{for(y=0;y<ih;y++)rows[y]=y}"
    "var matte=trans>=0?[0,0,0]:color(gct,bg);"
    "for(y=0;y<ih;y++){var dy=iy+rows[y];if(dy<0||dy>=sh)continue;"
    "for(var x=0;x<iw;x++){var dx=ix+x;if(dx<0||dx>=sw)continue;var kk=idx[y*iw+x],pi=(dy*sw+dx)*4;"
    "if(kk===trans){if(!started){canvas[pi]=matte[0];canvas[pi+1]=matte[1];canvas[pi+2]=matte[2];canvas[pi+3]=255}continue}"
    "var rgb=color(ct,kk);canvas[pi]=rgb[0];canvas[pi+1]=rgb[1];canvas[pi+2]=rgb[2];canvas[pi+3]=255}}"
    "frames.push({rgba:canvas.slice(),w:sw,h:sh,delay:delay});"
    "prevCanvas=saved;prevDisp=disposal;prevRect=[ix,iy,iw,ih,matte];started=true}"
    "if(!frames.length)throw new Error('没有画面');return frames}"
    "function reelSample(canvas){var side=Math.min(canvas.width,canvas.height);"
    "var c=document.createElement('canvas');c.width=30;c.height=30;var g=c.getContext('2d');"
    "g.drawImage(canvas,(canvas.width-side)/2,(canvas.height-side)/2,side,side,0,0,30,30);"
    "return g.getImageData(0,0,30,30)}"
    "function reelFromRgba(frame){var c=document.createElement('canvas');c.width=frame.w;c.height=frame.h;"
    "c.getContext('2d').putImageData(new ImageData(frame.rgba,frame.w,frame.h),0,0);return c}"
    "function reelPick(list){if(list.length<=12)return list;var out=[];"
    "for(var i=0;i<12;i++)out.push(list[Math.floor(i*list.length/12)]);return out}"
    "function reelDraw(){var view=document.getElementById('reel_prev'),g=view.getContext('2d');"
    "g.imageSmoothingEnabled=false;var src=document.createElement('canvas');src.width=30;src.height=30;"
    "src.getContext('2d').putImageData(reelFrames[reelAt],0,0);g.drawImage(src,0,0,180,180)}"
    "function reelPlay(){clearInterval(reelTimer);reelAt=0;reelDraw();"
    "reelTimer=setInterval(function(){reelAt=(reelAt+1)%reelFrames.length;reelDraw()},reelDelay)}"
    "async function reelLoad(file){var buf=new Uint8Array(await file.arrayBuffer());"
    "var frames=reelPick(gifDecode(buf)),delay=Math.round((frames[0].delay||9)*10);"
    "var raw=frames.map(function(f){return reelSample(reelFromRgba(f))});"
    "if(delay<60)delay=60;if(delay>250)delay=250;reelFrames=raw;reelDelay=delay;reelPlay();"
    "document.getElementById('reel_send').disabled=false;"
    "reelSay('共 '+raw.length+' 帧。看过预览再交给板子。')}"
    "document.getElementById('reel_file').addEventListener('change',function(){"
    "var f=this.files&&this.files[0];this.value='';if(!f)return;reelSay('正在转成像素…');"
    "reelLoad(f).catch(function(e){reelSay(e.message||'这张 GIF 打不开')})});"
    "document.getElementById('reel_send').addEventListener('click',function(){"
    "var btn=this;if(!reelFrames.length||btn.disabled)return;var n=reelFrames.length;"
    "var out=new Uint8Array(4+n*1800);out[0]=n&255;out[1]=n>>8;out[2]=reelDelay&255;out[3]=reelDelay>>8;var o=4;"
    "for(var f=0;f<n;f++){var d=reelFrames[f].data;"
    "for(var i=0;i<d.length;i+=4){var rgb=((d[i]&248)<<8)|((d[i+1]&252)<<3)|(d[i+2]>>3);"
    "out[o++]=rgb&255;out[o++]=(rgb>>8)&255}}btn.disabled=true;btn.textContent='发送中…';reelSay('正在交给板子…');"
    "fetch('/gif',{method:'POST',headers:{'Content-Type':'application/octet-stream'},body:out})"
    ".then(function(r){return r.text().then(function(t){if(!r.ok)throw new Error(t||'没传上');reelSay('换好了，看屏幕。')})})"
    ".catch(function(e){reelSay(e.message||'没传上')})"
    ".then(function(){btn.disabled=false;btn.textContent='交给板子'})});"
    "cheerPaint();"
    "pull().catch(fail);"
    "</script></body></html>";

esp_err_t SendOk(httpd_req_t* req) {
    httpd_resp_set_type(req, "text/plain; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, "ok");
}

esp_err_t RootGet(httpd_req_t* req) {
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    // 整页一次从 Flash 发出去时，链路稍抖就会卡在响应头之后。
    // 先拷到内存再按小块送出，并让出 CPU，Wi-Fi 才能把确认收回来。
    const size_t total = std::strlen(kPage);
    char chunk[768];
    size_t off = 0;
    while (off < total) {
        size_t n = total - off;
        if (n > sizeof(chunk)) {
            n = sizeof(chunk);
        }
        std::memcpy(chunk, kPage + off, n);
        if (httpd_resp_send_chunk(req, chunk, static_cast<ssize_t>(n)) != ESP_OK) {
            httpd_resp_send_chunk(req, nullptr, 0);
            return ESP_FAIL;
        }
        off += n;
        vTaskDelay(1);
    }
    return httpd_resp_send_chunk(req, nullptr, 0);
}

esp_err_t HereGet(httpd_req_t* req) {
    mochi_pet(MochiPet::Here);
    return SendOk(req);
}

esp_err_t StatusGet(httpd_req_t* req) {
    const uint8_t scene = s_scene.load();
    MochiStatus status = {};
    mochi_status(&status);
    CountShown cheer = {};
    count_status(&cheer);
    char color[8];
    std::snprintf(color, sizeof(color), "%02X%02X%02X", cheer.r, cheer.g, cheer.b);
    uint8_t fr = 0, fg = 0, fb = 0, br = 0, bg = 0, bb = 0;
    flame_color(&fr, &fg, &fb);
    bars_color(&br, &bg, &bb);
    char flame[8];
    char ring[8];
    std::snprintf(flame, sizeof(flame), "%02X%02X%02X", fr, fg, fb);
    std::snprintf(ring, sizeof(ring), "%02X%02X%02X", br, bg, bb);
    int grow = 0;
    int bloom_season = 0;
    int bloom_sky = 0;
    flower_status(&grow, &bloom_season, &bloom_sky);
    uint8_t pr = 0;
    uint8_t pg = 0;
    uint8_t pb = 0;
    flower_ink(&pr, &pg, &pb);
    char petal[8];
    std::snprintf(petal, sizeof(petal), "%02X%02X%02X", pr, pg, pb);
    int links = 4;
    int swing = 1;
    uint8_t tr = 0;
    uint8_t tg = 0;
    uint8_t tb = 0;
    pendulum_status(&links, &swing, &tr, &tg, &tb);
    char trail[8];
    std::snprintf(trail, sizeof(trail), "%02X%02X%02X", tr, tg, tb);
    char temp[12] = "null";
    char humid[8] = "null";
    if (tank_care_climate_ready()) {
        std::snprintf(temp, sizeof(temp), "%d", tank_care_temp_tenths());
        std::snprintf(humid, sizeof(humid), "%d", tank_care_humid());
    }
    uint8_t sr = 0;
    uint8_t sg = 0;
    uint8_t sb = 0;
    mochi_skin(&sr, &sg, &sb);
    char skin[8];
    std::snprintf(skin, sizeof(skin), "%02X%02X%02X", sr, sg, sb);
    uint8_t theme = 0;
    uint8_t amp = 5;
    uint8_t gain = 100;
    clock_status(&theme, &amp, &gain);
    uint8_t shift_days = 31;
    char shift_on[8] = "09:00";
    char shift_off[8] = "18:00";
    shift_status(&shift_days, shift_on, sizeof(shift_on), shift_off, sizeof(shift_off));
    char body[1800];
    std::snprintf(body, sizeof(body),
                  "{\"scene\":%u,\"name\":\"%s\",\"food\":%d,\"line\":\"%s\","
                  "\"energy\":%u,\"bond\":%u,\"social\":%u,\"company\":%u,\"asleep\":%u,"
                  "\"words\":\"%s\",\"color\":\"%s\",\"from\":%u,\"to\":%u,"
                  "\"flame\":\"%s\",\"ring\":\"%s\",\"mode\":%d,\"season\":%d,\"sky\":%d,\"petal\":\"%s\","
                  "\"links\":%d,\"force\":%d,\"trail\":\"%s\",\"skin\":\"%s\","
                  "\"health\":\"%s\",\"oxygen\":%d,\"fed_min\":%d,\"temp\":%s,\"humid\":%s,"
                  "\"climate\":\"%s\",\"air\":%d,\"hear\":\"%s\",\"pellets\":%d,\"sense\":\"%s\","
                  "\"fish\":%d,\"fish_max\":%d,\"play\":\"%s\",\"bite\":\"%s\","
                  "\"theme\":%u,\"amp\":%u,\"gain\":%u,"
                  "\"days\":%u,\"on\":\"%s\",\"off\":\"%s\"}",
                  scene, SceneLabel(scene), tank_food_count(), status.line, status.energy, status.bond,
                  status.social, status.company, status.asleep, cheer.words, color, cheer.from_n,
                  cheer.to_n, flame, ring, grow, bloom_season, bloom_sky, petal, links, swing, trail, skin,
                  tank_care_health(), tank_care_oxygen(), tank_care_fed_min(), temp, humid,
                  tank_care_climate(), tank_care_airing() ? 1 : 0, tank_care_hear(),
                  tank_care_pellets(), tank_care_sense_name(), tank_fish_count(), tank_fish_max(),
                  tank_play_name(), tank_bite_name(), theme, amp, gain, shift_days, shift_on, shift_off);
    httpd_resp_set_type(req, "application/json; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, body);
}

int GrabNum(const char* json, const char* key, int fallback);
bool GrabQuoted(const char* json, const char* key, char* out, size_t n);
bool ParseColor(const char* text, uint8_t* r, uint8_t* g, uint8_t* b);

esp_err_t FlowerPost(httpd_req_t* req) {
    if (req->content_len == 0 || req->content_len > 96) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "格式不对");
    }
    char buf[97] = {};
    int got = 0;
    const int need = static_cast<int>(req->content_len);
    while (got < need) {
        const int r = httpd_req_recv(req, buf + got, need - got);
        if (r == HTTPD_SOCK_ERR_TIMEOUT) {
            continue;
        }
        if (r <= 0) {
            httpd_resp_set_status(req, "400 Bad Request");
            return httpd_resp_sendstr(req, "没传完");
        }
        got += r;
    }
    buf[got] = 0;
    bool used = false;
    char color[8] = {};
    if (GrabQuoted(buf, "color", color, sizeof(color))) {
        uint8_t r = 0;
        uint8_t g = 0;
        uint8_t b = 0;
        if (!ParseColor(color, &r, &g, &b)) {
            httpd_resp_set_status(req, "400 Bad Request");
            return httpd_resp_sendstr(req, "颜色不对");
        }
        flower_ink_apply(r, g, b);
        used = true;
    }
    if (std::strstr(buf, "\"mode\"") != nullptr) {
        flower_apply(GrabNum(buf, "mode", 0), GrabNum(buf, "season", 0), GrabNum(buf, "sky", 0));
        used = true;
    }
    if (!used) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "格式不对");
    }
    return SendOk(req);
}

esp_err_t PendulumPost(httpd_req_t* req) {
    if (req->content_len == 0 || req->content_len > 96) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "格式不对");
    }
    char buf[97] = {};
    int got = 0;
    const int need = static_cast<int>(req->content_len);
    while (got < need) {
        const int r = httpd_req_recv(req, buf + got, need - got);
        if (r == HTTPD_SOCK_ERR_TIMEOUT) {
            continue;
        }
        if (r <= 0) {
            httpd_resp_set_status(req, "400 Bad Request");
            return httpd_resp_sendstr(req, "没传完");
        }
        got += r;
    }
    buf[got] = 0;
    bool used = false;
    char color[8] = {};
    if (GrabQuoted(buf, "color", color, sizeof(color))) {
        uint8_t r = 0;
        uint8_t g = 0;
        uint8_t b = 0;
        if (!ParseColor(color, &r, &g, &b)) {
            httpd_resp_set_status(req, "400 Bad Request");
            return httpd_resp_sendstr(req, "颜色不对");
        }
        pendulum_trail_apply(r, g, b);
        used = true;
    }
    const bool has_links = std::strstr(buf, "\"links\"") != nullptr;
    const bool has_force = std::strstr(buf, "\"force\"") != nullptr;
    if (has_links || has_force) {
        pendulum_set(has_links ? GrabNum(buf, "links", 4) : -1, has_force ? GrabNum(buf, "force", 1) : -1);
        used = true;
    }
    if (!used) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "格式不对");
    }
    return SendOk(req);
}

esp_err_t MochiPost(httpd_req_t* req) {
    if (req->content_len == 0 || req->content_len > 48) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "格式不对");
    }
    char buf[49] = {};
    int got = 0;
    const int need = static_cast<int>(req->content_len);
    while (got < need) {
        const int r = httpd_req_recv(req, buf + got, need - got);
        if (r == HTTPD_SOCK_ERR_TIMEOUT) {
            continue;
        }
        if (r <= 0) {
            httpd_resp_set_status(req, "400 Bad Request");
            return httpd_resp_sendstr(req, "没传完");
        }
        got += r;
    }
    buf[got] = 0;
    char color[8] = {};
    if (!GrabQuoted(buf, "color", color, sizeof(color))) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "格式不对");
    }
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;
    if (!ParseColor(color, &r, &g, &b)) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "颜色不对");
    }
    mochi_skin_apply(r, g, b);
    return SendOk(req);
}

esp_err_t WakePost(httpd_req_t* req) {
    mochi_pet(MochiPet::Wake);
    return SendOk(req);
}

esp_err_t PokePost(httpd_req_t* req) {
    mochi_pet(MochiPet::Poke);
    return SendOk(req);
}

esp_err_t HelloPost(httpd_req_t* req) {
    mochi_pet(MochiPet::Hello);
    return SendOk(req);
}

esp_err_t NightPost(httpd_req_t* req) {
    mochi_pet(MochiPet::Night);
    return SendOk(req);
}

esp_err_t FeedPost(httpd_req_t* req) {
    tank_request_feed();
    return SendOk(req);
}

int HexNibble(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

bool ParseColor(const char* text, uint8_t* r, uint8_t* g, uint8_t* b) {
    if (text == nullptr || text[0] == 0) {
        return false;
    }
    const char* hex = text[0] == '#' ? text + 1 : text;
    int nib[6];
    for (int i = 0; i < 6; ++i) {
        nib[i] = HexNibble(hex[i]);
        if (nib[i] < 0) {
            return false;
        }
    }
    *r = static_cast<uint8_t>((nib[0] << 4) | nib[1]);
    *g = static_cast<uint8_t>((nib[2] << 4) | nib[3]);
    *b = static_cast<uint8_t>((nib[4] << 4) | nib[5]);
    return true;
}

bool GrabQuoted(const char* json, const char* key, char* out, size_t n) {
    char pat[24];
    std::snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char* p = std::strstr(json, pat);
    if (p == nullptr) {
        return false;
    }
    p += std::strlen(pat);
    while (*p == ' ' || *p == ':') {
        ++p;
    }
    if (*p != '"') {
        return false;
    }
    ++p;
    size_t i = 0;
    while (*p != 0 && *p != '"' && i + 1 < n) {
        out[i++] = *p++;
    }
    out[i] = 0;
    return i > 0;
}

int GrabNum(const char* json, const char* key, int fallback) {
    char pat[24];
    std::snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char* p = std::strstr(json, pat);
    if (p == nullptr) {
        return fallback;
    }
    p += std::strlen(pat);
    while (*p == ' ' || *p == ':') {
        ++p;
    }
    return std::atoi(p);
}

esp_err_t AirPost(httpd_req_t* req) {
    if (s_scene.load() != 0) {
        httpd_resp_set_status(req, "409 Conflict");
        httpd_resp_set_type(req, "text/plain; charset=utf-8");
        return httpd_resp_sendstr(req, "现在不在鱼缸");
    }
    tank_request_air();
    return SendOk(req);
}

esp_err_t FishPost(httpd_req_t* req) {
    if (s_scene.load() != 0) {
        httpd_resp_set_status(req, "409 Conflict");
        httpd_resp_set_type(req, "text/plain; charset=utf-8");
        return httpd_resp_sendstr(req, "现在不在鱼缸");
    }
    if (req->content_len == 0 || req->content_len > 64) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "格式不对");
    }
    char buf[65] = {};
    int got = 0;
    const int need = static_cast<int>(req->content_len);
    while (got < need) {
        const int r = httpd_req_recv(req, buf + got, need - got);
        if (r == HTTPD_SOCK_ERR_TIMEOUT) {
            continue;
        }
        if (r <= 0) {
            httpd_resp_set_status(req, "400 Bad Request");
            return httpd_resp_sendstr(req, "没传完");
        }
        got += r;
    }
    buf[got] = 0;
    char act[12] = {};
    if (!GrabQuoted(buf, "act", act, sizeof(act))) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "格式不对");
    }
    httpd_resp_set_type(req, "text/plain; charset=utf-8");
    const char* play = tank_play_name();
    if (std::strcmp(act, "add") == 0) {
        if (std::strcmp(play, "idle") != 0) {
            httpd_resp_set_status(req, "409 Conflict");
            return httpd_resp_sendstr(req, "正在钓鱼");
        }
        if (tank_fish_count() >= tank_fish_max()) {
            httpd_resp_set_status(req, "409 Conflict");
            return httpd_resp_sendstr(req, "鱼缸满了");
        }
        tank_request_add();
        return httpd_resp_sendstr(req, "加了一条鱼");
    }
    if (std::strcmp(act, "cast") == 0) {
        if (std::strcmp(play, "idle") != 0) {
            httpd_resp_set_status(req, "409 Conflict");
            return httpd_resp_sendstr(req, "已经在钓鱼");
        }
        if (tank_fish_count() <= 0) {
            httpd_resp_set_status(req, "409 Conflict");
            return httpd_resp_sendstr(req, "缸里没有鱼");
        }
        tank_request_cast();
        return httpd_resp_sendstr(req, "鱼钩放下了");
    }
    if (std::strcmp(act, "reel") == 0) {
        if (std::strcmp(play, "drop") != 0 && std::strcmp(play, "wait") != 0 &&
            std::strcmp(play, "bite") != 0) {
            httpd_resp_set_status(req, "409 Conflict");
            return httpd_resp_sendstr(req, "还没下钩");
        }
        tank_request_reel();
        return httpd_resp_sendstr(req, "抬杆了");
    }
    httpd_resp_set_status(req, "400 Bad Request");
    return httpd_resp_sendstr(req, "格式不对");
}

esp_err_t TankPost(httpd_req_t* req) {
    if (req->content_len == 0 || req->content_len > 96) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "格式不对");
    }
    char buf[97] = {};
    int got = 0;
    const int need = static_cast<int>(req->content_len);
    while (got < need) {
        const int r = httpd_req_recv(req, buf + got, need - got);
        if (r == HTTPD_SOCK_ERR_TIMEOUT) {
            continue;
        }
        if (r <= 0) {
            httpd_resp_set_status(req, "400 Bad Request");
            return httpd_resp_sendstr(req, "没传完");
        }
        got += r;
    }
    buf[got] = 0;
    const int pellets = GrabNum(buf, "pellets", -1);
    const int sense = GrabNum(buf, "sense", -1);
    if (!tank_care_set(pellets, sense)) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "格式不对");
    }
    return SendOk(req);
}

esp_err_t CountPost(httpd_req_t* req) {
    if (req->content_len == 0 || req->content_len > 160) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "格式不对");
    }
    char buf[161] = {};
    int got = 0;
    const int need = static_cast<int>(req->content_len);
    while (got < need) {
        const int r = httpd_req_recv(req, buf + got, need - got);
        if (r == HTTPD_SOCK_ERR_TIMEOUT) {
            continue;
        }
        if (r <= 0) {
            httpd_resp_set_status(req, "400 Bad Request");
            return httpd_resp_sendstr(req, "没传完");
        }
        got += r;
    }
    buf[got] = 0;
    char words[24] = {};
    char color[8] = {};
    if (!GrabQuoted(buf, "words", words, sizeof(words)) || !GrabQuoted(buf, "color", color, sizeof(color))) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "格式不对");
    }
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;
    if (!ParseColor(color, &r, &g, &b)) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "颜色不对");
    }
    int from = GrabNum(buf, "from", 10);
    int to = GrabNum(buf, "to", 1);
    if (from < 0) {
        from = 0;
    }
    if (to < 0) {
        to = 0;
    }
    if (from > 60) {
        from = 60;
    }
    if (to > 60) {
        to = 60;
    }
    count_apply(words, r, g, b, static_cast<uint8_t>(from), static_cast<uint8_t>(to));
    return SendOk(req);
}

esp_err_t InkPost(httpd_req_t* req, bool flame) {
    if (req->content_len == 0 || req->content_len > 48) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "格式不对");
    }
    char buf[49] = {};
    int got = 0;
    const int need = static_cast<int>(req->content_len);
    while (got < need) {
        const int n = httpd_req_recv(req, buf + got, need - got);
        if (n == HTTPD_SOCK_ERR_TIMEOUT) {
            continue;
        }
        if (n <= 0) {
            httpd_resp_set_status(req, "400 Bad Request");
            return httpd_resp_sendstr(req, "没传完");
        }
        got += n;
    }
    buf[got] = 0;
    char color[8] = {};
    if (!GrabQuoted(buf, "color", color, sizeof(color))) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "格式不对");
    }
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;
    if (!ParseColor(color, &r, &g, &b)) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "颜色不对");
    }
    if (flame) {
        flame_apply(r, g, b);
    } else {
        bars_apply(r, g, b);
    }
    return SendOk(req);
}

esp_err_t FlamePost(httpd_req_t* req) { return InkPost(req, true); }

esp_err_t BarsPost(httpd_req_t* req) { return InkPost(req, false); }

esp_err_t ClockPost(httpd_req_t* req) {
    if (req->content_len == 0 || req->content_len > 64) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "格式不对");
    }
    char buf[65] = {};
    int got = 0;
    const int need = static_cast<int>(req->content_len);
    while (got < need) {
        const int n = httpd_req_recv(req, buf + got, need - got);
        if (n == HTTPD_SOCK_ERR_TIMEOUT) {
            continue;
        }
        if (n <= 0) {
            httpd_resp_set_status(req, "400 Bad Request");
            return httpd_resp_sendstr(req, "没传完");
        }
        got += n;
    }
    buf[got] = 0;
    int theme = GrabNum(buf, "theme", 0);
    int amp = GrabNum(buf, "amp", 5);
    int gain = GrabNum(buf, "gain", 100);
    if (theme < 0) {
        theme = 0;
    }
    if (theme > 3) {
        theme = 3;
    }
    if (amp < 0) {
        amp = 0;
    }
    if (amp > 10) {
        amp = 10;
    }
    if (gain < 50) {
        gain = 50;
    }
    if (gain > 200) {
        gain = 200;
    }
    clock_apply(static_cast<uint8_t>(theme), static_cast<uint8_t>(amp), static_cast<uint8_t>(gain));
    return SendOk(req);
}

esp_err_t ShiftPost(httpd_req_t* req) {
    if (req->content_len == 0 || req->content_len > 80) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "格式不对");
    }
    char buf[81] = {};
    int got = 0;
    const int need = static_cast<int>(req->content_len);
    while (got < need) {
        const int n = httpd_req_recv(req, buf + got, need - got);
        if (n == HTTPD_SOCK_ERR_TIMEOUT) {
            continue;
        }
        if (n <= 0) {
            httpd_resp_set_status(req, "400 Bad Request");
            return httpd_resp_sendstr(req, "没传完");
        }
        got += n;
    }
    buf[got] = 0;
    char on[8] = {};
    char off[8] = {};
    const int days = GrabNum(buf, "days", 0);
    if (!GrabQuoted(buf, "on", on, sizeof(on)) || !GrabQuoted(buf, "off", off, sizeof(off)) ||
        !shift_apply(static_cast<uint8_t>(days), on, off)) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "班次不对");
    }
    return SendOk(req);
}

esp_err_t GifPost(httpd_req_t* req) {
    if (req->content_len < static_cast<size_t>(GifUploadBytes(1)) ||
        req->content_len > static_cast<size_t>(GifUploadBytes(kGifMaxFrames))) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "尺寸不对");
    }
    uint8_t head[4] = {};
    int got = 0;
    int timeouts = 0;
    while (got < 4) {
        const int r = httpd_req_recv(req, reinterpret_cast<char*>(head + got), 4 - got);
        if (r == HTTPD_SOCK_ERR_TIMEOUT) {
            if (++timeouts > 30) {
                httpd_resp_set_status(req, "408 Request Timeout");
                return httpd_resp_sendstr(req, "没传完");
            }
            continue;
        }
        if (r <= 0) {
            httpd_resp_set_status(req, "400 Bad Request");
            return httpd_resp_sendstr(req, "没传完");
        }
        timeouts = 0;
        got += r;
    }
    const int frames = head[0] | (head[1] << 8);
    const int delay = head[2] | (head[3] << 8);
    if (!GifFramesOk(frames) || req->content_len != static_cast<size_t>(GifUploadBytes(frames))) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "尺寸不对");
    }
    if (!firefly_store_begin(frames, delay)) {
        httpd_resp_set_status(req, "409 Conflict");
        return httpd_resp_sendstr(req, "没写上");
    }
    uint8_t chunk[1024];
    const int need = frames * kGifFrameBytes;
    got = 0;
    timeouts = 0;
    while (got < need) {
        int want = need - got;
        if (want > static_cast<int>(sizeof(chunk))) {
            want = static_cast<int>(sizeof(chunk));
        }
        const int r = httpd_req_recv(req, reinterpret_cast<char*>(chunk), want);
        if (r == HTTPD_SOCK_ERR_TIMEOUT) {
            if (++timeouts > 30) {
                firefly_store_abort();
                httpd_resp_set_status(req, "408 Request Timeout");
                return httpd_resp_sendstr(req, "没传完");
            }
            continue;
        }
        if (r <= 0) {
            firefly_store_abort();
            httpd_resp_set_status(req, "400 Bad Request");
            return httpd_resp_sendstr(req, "没传完");
        }
        timeouts = 0;
        if (!firefly_store_write(static_cast<size_t>(got), chunk, static_cast<size_t>(r))) {
            firefly_store_abort();
            httpd_resp_set_status(req, "409 Conflict");
            return httpd_resp_sendstr(req, "没写上");
        }
        got += r;
    }
    if (!firefly_store_finish()) {
        firefly_store_abort();
        httpd_resp_set_status(req, "409 Conflict");
        return httpd_resp_sendstr(req, "没写上");
    }
    return SendOk(req);
}

esp_err_t PhotoPost(httpd_req_t* req) {
    constexpr int kBytes = 120 * 120 * 2;
    if (req->content_len != static_cast<size_t>(kBytes)) {
        ESP_LOGW(kTag, "照片长度 %u", static_cast<unsigned>(req->content_len));
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "尺寸不对");
    }
    if (!photo_store_begin()) {
        httpd_resp_set_status(req, "409 Conflict");
        return httpd_resp_sendstr(req, "没写上");
    }
    uint8_t chunk[1024];
    int got = 0;
    int timeouts = 0;
    while (got < kBytes) {
        int want = kBytes - got;
        if (want > static_cast<int>(sizeof(chunk))) {
            want = static_cast<int>(sizeof(chunk));
        }
        const int r = httpd_req_recv(req, reinterpret_cast<char*>(chunk), want);
        if (r == HTTPD_SOCK_ERR_TIMEOUT) {
            if (++timeouts > 30) {
                photo_store_abort();
                httpd_resp_set_status(req, "408 Request Timeout");
                return httpd_resp_sendstr(req, "没传完");
            }
            continue;
        }
        if (r <= 0) {
            ESP_LOGW(kTag, "照片接收中断 %d，已有 %d", r, got);
            photo_store_abort();
            httpd_resp_set_status(req, "400 Bad Request");
            return httpd_resp_sendstr(req, "没传完");
        }
        timeouts = 0;
        if (!photo_store_write(static_cast<size_t>(got), chunk, static_cast<size_t>(r))) {
            photo_store_abort();
            httpd_resp_set_status(req, "409 Conflict");
            return httpd_resp_sendstr(req, "没写上");
        }
        got += r;
    }
    ESP_LOGI(kTag, "照片已收满 %d", got);
    if (!photo_store_finish()) {
        photo_store_abort();
        httpd_resp_set_status(req, "409 Conflict");
        return httpd_resp_sendstr(req, "没写上");
    }
    return SendOk(req);
}

bool StartServer() {
    if (s_server != nullptr) {
        return true;
    }
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.server_port = 80;
    config.max_open_sockets = 7;
    config.send_wait_timeout = 10;
    config.max_uri_handlers = 22;
    config.lru_purge_enable = true;
    config.stack_size = 6144;
    config.recv_wait_timeout = 15;
    if (httpd_start(&s_server, &config) != ESP_OK) {
        ESP_LOGE(kTag, "页面服务启动失败");
        s_server = nullptr;
        return false;
    }

    const httpd_uri_t root = {.uri = "/", .method = HTTP_GET, .handler = RootGet, .user_ctx = nullptr};
    const httpd_uri_t here = {
        .uri = "/here", .method = HTTP_GET, .handler = HereGet, .user_ctx = nullptr};
    const httpd_uri_t status = {
        .uri = "/status", .method = HTTP_GET, .handler = StatusGet, .user_ctx = nullptr};
    const httpd_uri_t wake = {
        .uri = "/wake", .method = HTTP_POST, .handler = WakePost, .user_ctx = nullptr};
    const httpd_uri_t poke = {
        .uri = "/poke", .method = HTTP_POST, .handler = PokePost, .user_ctx = nullptr};
    const httpd_uri_t hello = {
        .uri = "/hello", .method = HTTP_POST, .handler = HelloPost, .user_ctx = nullptr};
    const httpd_uri_t night = {
        .uri = "/night", .method = HTTP_POST, .handler = NightPost, .user_ctx = nullptr};
    const httpd_uri_t feed = {
        .uri = "/feed", .method = HTTP_POST, .handler = FeedPost, .user_ctx = nullptr};
    const httpd_uri_t photo = {
        .uri = "/photo", .method = HTTP_POST, .handler = PhotoPost, .user_ctx = nullptr};
    const httpd_uri_t gif = {
        .uri = "/gif", .method = HTTP_POST, .handler = GifPost, .user_ctx = nullptr};
    const httpd_uri_t count = {
        .uri = "/count", .method = HTTP_POST, .handler = CountPost, .user_ctx = nullptr};
    const httpd_uri_t flame = {
        .uri = "/flame", .method = HTTP_POST, .handler = FlamePost, .user_ctx = nullptr};
    const httpd_uri_t bars = {
        .uri = "/bars", .method = HTTP_POST, .handler = BarsPost, .user_ctx = nullptr};
    const httpd_uri_t clock = {
        .uri = "/clock", .method = HTTP_POST, .handler = ClockPost, .user_ctx = nullptr};
    const httpd_uri_t shift = {
        .uri = "/shift", .method = HTTP_POST, .handler = ShiftPost, .user_ctx = nullptr};
    const httpd_uri_t flower = {
        .uri = "/flower", .method = HTTP_POST, .handler = FlowerPost, .user_ctx = nullptr};
    const httpd_uri_t pendulum = {
        .uri = "/pendulum", .method = HTTP_POST, .handler = PendulumPost, .user_ctx = nullptr};
    const httpd_uri_t air = {
        .uri = "/air", .method = HTTP_POST, .handler = AirPost, .user_ctx = nullptr};
    const httpd_uri_t tank = {
        .uri = "/tank", .method = HTTP_POST, .handler = TankPost, .user_ctx = nullptr};
    const httpd_uri_t fish = {
        .uri = "/fish", .method = HTTP_POST, .handler = FishPost, .user_ctx = nullptr};
    const httpd_uri_t mochi = {
        .uri = "/mochi", .method = HTTP_POST, .handler = MochiPost, .user_ctx = nullptr};
    httpd_register_uri_handler(s_server, &root);
    httpd_register_uri_handler(s_server, &here);
    httpd_register_uri_handler(s_server, &status);
    httpd_register_uri_handler(s_server, &wake);
    httpd_register_uri_handler(s_server, &poke);
    httpd_register_uri_handler(s_server, &hello);
    httpd_register_uri_handler(s_server, &night);
    httpd_register_uri_handler(s_server, &feed);
    httpd_register_uri_handler(s_server, &photo);
    httpd_register_uri_handler(s_server, &gif);
    httpd_register_uri_handler(s_server, &count);
    httpd_register_uri_handler(s_server, &flame);
    httpd_register_uri_handler(s_server, &bars);
    httpd_register_uri_handler(s_server, &clock);
    httpd_register_uri_handler(s_server, &shift);
    httpd_register_uri_handler(s_server, &flower);
    httpd_register_uri_handler(s_server, &pendulum);
    httpd_register_uri_handler(s_server, &air);
    httpd_register_uri_handler(s_server, &tank);
    httpd_register_uri_handler(s_server, &fish);
    httpd_register_uri_handler(s_server, &mochi);

    char ip[16] = {};
    if (wifi_ip(ip, sizeof(ip))) {
        ESP_LOGI(kTag, "打开 http://%s/", ip);
    }
    return true;
}

}  // namespace

void desk_note_scene(uint8_t scene) { s_scene.store(scene); }

void pet_http_stop() {
    if (s_server == nullptr) {
        return;
    }
    httpd_stop(s_server);
    s_server = nullptr;
}

void pet_http_poll() {
    const bool want = wifi_connected() && wifi_provision_state() == ProvState::Idle;
    if (!want) {
        pet_http_stop();
        return;
    }
    StartServer();
}
