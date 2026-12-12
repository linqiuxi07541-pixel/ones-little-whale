#pragma once
inline constexpr char pet_html[] =
    R"HTML(<!doctype html><html lang="zh-CN"><meta charset="utf-8"><meta name="viewport" content="width=device-width"><title>大肥鱼的小书包</title>
<style>body{font:17px system-ui;background:#d9e4fa;color:#253454;max-width:680px;margin:35px auto;padding:20px}button,a{display:inline-block;padding:12px;margin:8px;background:#fffdf4;color:#253454;border:2px solid #5265a3;border-radius:6px}pre{white-space:pre-wrap}p{line-height:1.7}</style>
<style>
body{background:#f6f6ed;line-height:1.55;margin:15px auto;color:#343e67}h1{font-size:26px;margin:0 0 10px}
h2{font-size:19px}section{padding:14px 17px;background:#fffdf6;border:1px solid #d0dce7;border-radius:15px;margin:10px 0}
section.ket{background:#e9f1ff;border-color:#9ab2dc}small{display:block;color:#536589;font-size:14px}
section b{font-size:17px}section span{float:right;font-size:14px;color:#835171}
progress{display:block;width:100%;height:10px;accent-color:#945675;margin:7px 0}
button,a{font:inherit;font-size:15px;margin:6px 4px 6px 0;padding:7px 12px;cursor:pointer;text-decoration:none;color:#35486e;border:1px solid #9db3ca}
summary{cursor:pointer;font-weight:bold;padding:10px 0}input{max-width:100%}
</style>
<h1>小鲸的单词书包</h1>
<div id="summary">正在读取学习进度…</div><div id="groups"></div>
<small>学过指已经答过的不同单词。掌握需要间隔复习并通过英译中和中译英。词组之间有重叠，全部单词按词条去重。KET 核心指本机与剑桥 A2 Key 词表匹配的选词。</small>
<button id="refresh">刷新进度</button>
<script>
async function reloadBook(){
 const area=document.getElementById('groups'), title=document.getElementById('summary');
 try{
 const response=await fetch('/api/pet/status',{cache:'no-store'}), data=await response.json();
 const names=['全部单词','少儿起步 · Starters','少儿进阶 · Movers','KET 核心 · A2 Key','拓展词汇'];
 if(!Array.isArray(data.vocab_groups))throw Error();
 title.textContent='等级 '+data.level+'　已领单词勋章 '+data.word_medals_collected+' / 24';
 area.replaceChildren();
 data.vocab_groups.forEach(({total,seen,passed},i)=>{
 const card=document.createElement('section');
 if(i===3)card.className='ket';
 const rate=n=>!total?'—':n&&n*100<total?'<1%':Math.floor(n*100/total)+'%';
 function add(tag,value){let e=document.createElement(tag);e.textContent=value;card.append(e);return e}
 add('span','掌握 '+rate(passed));add('b',names[i]);
 let bar=add('progress','');bar.max=total||1;bar.value=passed;
 add('small','学过 '+seen+' / '+total+'（'+rate(seen)+'）　掌握 '+passed+' / '+total);
 area.append(card);
 });
 }catch(e){title.textContent='暂时连不上小鲸，请确认设备在线后刷新。'}
}
document.getElementById('refresh').onclick=reloadBook;reloadBook();
</script>
<details><summary>下载或更换词包</summary>
<p>同一 Wi-Fi 下可以更换练习词包。鱼币、服装和已有学习记录会保留。先下载现有词包，照着里面的格式修改，再上传。</p>
<p>一包支持 6～3000 词，文件最大 256 KiB。已有学习记录和新词合计不能超过 3000，请保留本章必学词。英文词条不重复，至少有四种不同释义。英文用小写字母，最多24个字符；中文选项建议不超过6个字。正在答题时请先完成当前题。</p>
<p>en 是英文，zh 是简短释义，ex 是具体解释，eg 是英文例句，tr 是例句中文。内置词导出时省略已有解释和例句，导入时按英文和释义自动补齐。也可以添加自己的解释和例句，答错后会分页显示。</p>
<a href="/api/pet/words" download="words.json">下载现有词包</a><p><input type="file" id="file" accept=".json,application/json"></p><button id="upload">上传词包</button><pre id="result"></pre><p>小屋顶部的金色小点表示正在保存，等它消失后再关机。</p></details><a href="/">设备设置</a>
<script>document.querySelector('#upload').onclick=async()=>{const f=document.querySelector('#file').files[0];const r=document.querySelector('#result');if(!f)return r.textContent='请先选择 JSON 词包';if(f.size>262144)return r.textContent='文件太大，请控制在 256 KiB 内';try{const j=await (await fetch('/api/pet/words',{method:'POST',headers:{'Content-Type':'application/json'},body:await f.text()})).json();r.textContent=j.ok?'词包已更新':j.error}catch(e){r.textContent='连接中断，请确认设备在线后重试'}};</script></html>)HTML";
