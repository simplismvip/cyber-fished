#include "pet_http.hpp"

#include "count_scene.hpp"
#include "mochi_scene.hpp"
#include "photo_scene.hpp"
#include "tank.hpp"
#include "wifi_provision.hpp"
#include "wifi_time.hpp"

#include <esp_http_server.h>
#include <esp_log.h>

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
            return "太阳系";
        case 6:
            return "烟花";
        case 7:
            return "萤火虫";
        case 8:
            return "月相";
        case 9:
            return "旋花";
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
    "#tank>button,#mochi>button{display:block;width:100%;margin-top:14px;padding:16px;font-size:18px;border:0;"
    "border-radius:14px;background:#f3e6cf;color:#2a2118}"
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
    "#prev{width:100%;height:100%;display:block}"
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
    "#count input[type=color]{width:72px;height:40px;margin-top:8px;border:0;padding:0;background:transparent}"
    "#count .pair{display:flex;gap:12px}"
    "#count .pair label{flex:1}"
    ".swatches{display:flex;gap:8px;margin-top:10px}"
    ".swatches button{width:36px;height:36px;margin:0;padding:0;border-radius:50%;border:2px solid #3a3228}"
    "#count>button.save{display:block;width:100%;margin-top:14px;padding:16px;font-size:18px;border:0;border-radius:14px;"
    "background:#f3e6cf;color:#2a2118}"
    ".poster{margin-top:16px;height:148px;border-radius:14px;background:#000;display:flex;flex-direction:column;"
    "align-items:center;justify-content:center;gap:2px}"
    ".poster b{font-family:Arial Rounded MT Bold,Arial,sans-serif;font-size:28px;line-height:1.05}"
    "</style></head><body><main>"
    "<section id=tank hidden><h1>鱼缸</h1><p class=line id=tank_line>……</p>"
    "<button onclick=\"act('feed')\">喂鱼</button>"
    "<small>屏幕停在鱼缸时，饲料从水面落下。长按机身按键也同样喂一次。</small></section>"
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
    "<section id=mochi hidden><h1>团子</h1><p class=sub id=who>正在连接</p><p class=line id=line>……</p>"
    "<div class=row><span>精神</span><span id=en_n></span></div><div class=bar><i id=en></i></div>"
    "<div class=row><span>亲近</span><span id=bd_n></span></div><div class=bar><i id=bd></i></div>"
    "<button onclick=\"act('poke')\">摸摸</button>"
    "<button onclick=\"act('hello')\">说说话</button>"
    "<button onclick=\"act('night')\">晚安</button>"
    "<small>这个页面开着，就是你在它身边。连着摸会让它不好意思。</small></section>"
    "<section id=other hidden><h1 id=other_name>画面</h1>"
    "<p class=line>这个画面看着就好，没有要在手机上做的事。要互动时，短按换到鱼缸、庆祝、照片或团子。</p></section>"
    "</main><script>"
    "var seen=-1;"
    "function show(id){['tank','count','photo','mochi','other'].forEach(function(n){"
    "document.getElementById(n).hidden=n!==id})}"
    "function paint(j){"
    "document.body.className=j.scene===15?'photo':'';"
    "document.title=j.name;"
    "if(j.scene===0){show('tank');"
    "document.getElementById('tank_line').textContent=j.food>0?'饲料正从水面往下沉。':'三条鱼在缸里。点一下，撒一把饲料。'}"
    "else if(j.scene===13||j.scene===14){show('count')}"
    "else if(j.scene===15){show('photo')}"
    "else if(j.scene===23){show('mochi');"
    "document.getElementById('line').textContent=j.line;"
    "document.getElementById('who').textContent=j.asleep?'在睡觉':(j.company?'你在身边':'自己待着');"
    "document.getElementById('en').style.width=j.energy+'%';"
    "document.getElementById('bd').style.width=j.bond+'%';"
    "document.getElementById('en_n').textContent=j.energy;"
    "document.getElementById('bd_n').textContent=j.bond}"
    "else{show('other');document.getElementById('other_name').textContent=j.name}}"
    "function pull(){return fetch('/status').then(function(r){return r.json()}).then(function(j){"
    "if(j.scene===23&&seen!==23)fetch('/wake',{method:'POST'});"
    "var enter=seen!==j.scene;seen=j.scene;paint(j);"
    "if(enter&&(j.scene===13||j.scene===14))cheerFill(j)})}"
    "function fail(){var w=document.getElementById('who');if(w)w.textContent='没连上'}"
    "function act(n){fetch('/'+n,{method:'POST'}).then(function(){setTimeout(pull,350)}).catch(fail)}"
    "setInterval(function(){if(seen===23)fetch('/here');pull().catch(fail)},2500);"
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
    "g.drawImage(phImg,phCrop.x,phCrop.y,phCrop.s,phCrop.s,0,0,120,120);"
    "var d=g.getImageData(0,0,120,120),p=d.data,gain=document.getElementById('gain').value/100,sum=0;"
    "for(var i=0;i<p.length;i+=4)sum+=0.299*p[i]+0.587*p[i+1]+0.114*p[i+2];"
    "var mean=sum/14400;"
    "for(var i=0;i<p.length;i+=4){var r=p[i]*gain+mean*(1-gain),gg=p[i+1]*gain+mean*(1-gain),b=p[i+2]*gain+mean*(1-gain);"
    "var y=0.299*r+0.587*gg+0.114*b;r=y*(1-gain)+r*gain;gg=y*(1-gain)+gg*gain;b=y*(1-gain)+b*gain;"
    "p[i]=r<0?0:r>255?255:r;p[i+1]=gg<0?0:gg>255?255:gg;p[i+2]=b<0?0:b>255?255:b}"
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
    return httpd_resp_send(req, kPage, HTTPD_RESP_USE_STRLEN);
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
    char body[480];
    std::snprintf(body, sizeof(body),
                  "{\"scene\":%u,\"name\":\"%s\",\"food\":%d,\"line\":\"%s\","
                  "\"energy\":%u,\"bond\":%u,\"social\":%u,\"company\":%u,\"asleep\":%u,"
                  "\"words\":\"%s\",\"color\":\"%s\",\"from\":%u,\"to\":%u}",
                  scene, SceneLabel(scene), tank_food_count(), status.line, status.energy, status.bond,
                  status.social, status.company, status.asleep, cheer.words, color, cheer.from_n,
                  cheer.to_n);
    httpd_resp_set_type(req, "application/json; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, body);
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
    const char* hex = color[0] == '#' ? color + 1 : color;
    int nib[6];
    for (int i = 0; i < 6; ++i) {
        nib[i] = HexNibble(hex[i]);
        if (nib[i] < 0) {
            httpd_resp_set_status(req, "400 Bad Request");
            return httpd_resp_sendstr(req, "颜色不对");
        }
    }
    const uint8_t r = static_cast<uint8_t>((nib[0] << 4) | nib[1]);
    const uint8_t g = static_cast<uint8_t>((nib[2] << 4) | nib[3]);
    const uint8_t b = static_cast<uint8_t>((nib[4] << 4) | nib[5]);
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

esp_err_t PhotoPost(httpd_req_t* req) {
    constexpr int kHeader = 12;
    constexpr int kBytes = 120 * 120 * 2;
    if (req->content_len != static_cast<size_t>(kBytes)) {
        ESP_LOGW(kTag, "照片长度 %u", static_cast<unsigned>(req->content_len));
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "尺寸不对");
    }
    uint8_t* blob = static_cast<uint8_t*>(std::malloc(static_cast<size_t>(kHeader + kBytes)));
    if (blob == nullptr) {
        ESP_LOGE(kTag, "照片缓冲分配失败");
        httpd_resp_set_status(req, "503 Service Unavailable");
        return httpd_resp_sendstr(req, "内存不够");
    }
    int got = 0;
    int timeouts = 0;
    while (got < kBytes) {
        int chunk = kBytes - got;
        if (chunk > 4096) {
            chunk = 4096;
        }
        const int r = httpd_req_recv(req, reinterpret_cast<char*>(blob + kHeader + got), chunk);
        if (r == HTTPD_SOCK_ERR_TIMEOUT) {
            if (++timeouts > 30) {
                std::free(blob);
                httpd_resp_set_status(req, "408 Request Timeout");
                return httpd_resp_sendstr(req, "没传完");
            }
            continue;
        }
        if (r <= 0) {
            ESP_LOGW(kTag, "照片接收中断 %d，已有 %d", r, got);
            std::free(blob);
            httpd_resp_set_status(req, "400 Bad Request");
            return httpd_resp_sendstr(req, "没传完");
        }
        timeouts = 0;
        got += r;
    }
    ESP_LOGI(kTag, "照片已收满 %d", got);
    if (!photo_commit_upload(blob)) {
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
    config.max_open_sockets = 3;
    config.max_uri_handlers = 12;
    config.lru_purge_enable = true;
    config.stack_size = 4096;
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
    const httpd_uri_t count = {
        .uri = "/count", .method = HTTP_POST, .handler = CountPost, .user_ctx = nullptr};
    httpd_register_uri_handler(s_server, &root);
    httpd_register_uri_handler(s_server, &here);
    httpd_register_uri_handler(s_server, &status);
    httpd_register_uri_handler(s_server, &wake);
    httpd_register_uri_handler(s_server, &poke);
    httpd_register_uri_handler(s_server, &hello);
    httpd_register_uri_handler(s_server, &night);
    httpd_register_uri_handler(s_server, &feed);
    httpd_register_uri_handler(s_server, &photo);
    httpd_register_uri_handler(s_server, &count);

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
