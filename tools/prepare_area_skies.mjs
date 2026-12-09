// Build-time only. Players receive original artwork and a copy/edit recipe for their own assets.
import fs from 'node:fs';
import path from 'node:path';
import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import { pathToFileURL } from 'node:url';
const [root, project, moduleRoot, inventory, trialDir, expectedHash] = process.argv.slice(2);
const lib = pathToFileURL(path.join(moduleRoot, 'dist/bundles.js')).href;
const {decompressedBundleSize, decompressSliceInBundle, readIndexBundle, getFileInfo} = await import(lib);
const {murmur64a} = await import(pathToFileURL(path.join(moduleRoot,'dist/utils/murmur2.js')).href);
const sha = b => createHash('sha256').update(b).digest('hex');
const u32 = n => {const b=Buffer.alloc(4); b.writeUInt32LE(n); return b;};
// The stock asset index. A running modded session replaces _.index.bin with the
// patched copy and keeps the pristine one beside it, so prefer the backup when it
// exists; both are the same stock revision this recipe is pinned to.
const stockPath = fs.existsSync(path.join(root,'_.index.bin.poe2tpc-sky-original'))
    ? '_.index.bin.poe2tpc-sky-original' : '_.index.bin';
const stock = fs.readFileSync(path.join(root,stockPath));
// Every run names its variant by the stock index hash and appends it to variants.txt
// (see below), so each machine contributes its own index revision to the one exe.
// Pass a 6th argument to pin the run to an expected stock-index hash (regression guard).
// History: the December 8 game revision re-compressed _.index.bin (151,260,338 bytes
// of content, 122,107,222 on disk); a single hard pin - 88cd8911... or the older
// 47c172b3... - made every launch on the other revision report "Area skies
// unavailable on this asset index."
if(expectedHash) assert.equal(sha(stock),expectedHash);
const raw=Buffer.alloc(decompressedBundleSize(stock)); decompressSliceInBundle(stock,0,raw);
const idx=readIndexBundle(raw), ns='metadata/poe2tpcskies', gameName='Poe2TpcSkies';
const output=path.join(project,'src/launcher/skies/recipe'); fs.mkdirSync(output,{recursive:true});
const assets=new Map(), cache=new Map(), reference=new Map(), literal=[], bundleOps=[], indexOps=[];
let literalSize=0;
function source(name) {
    name=name.toLowerCase();
    if(reference.has(name)) return reference.get(name);
    const info=getFileInfo(name,idx.bundlesInfo,idx.filesInfo); assert(info,name);
    if(!cache.has(info.bundle)) {
        if(cache.size>=4) cache.delete(cache.keys().next().value);
        const p=path.join(root,info.bundle), pristine=p+'.poe2tpc-terrain-original';
        cache.set(info.bundle,fs.readFileSync(fs.existsSync(pristine)?pristine:p));
    }
    const bytes=Buffer.alloc(info.size); decompressSliceInBundle(cache.get(info.bundle),info.offset,bytes);
    const value={...info,bytes}; reference.set(name,value); return value;
}
function filePart(rel, data) {
    // External asset: the bytes stay a loose file beside the exe and scenery copies them
    // into the bundle at apply time, so the exe never carries the (uncompressed) skies.
    if(!Buffer.isBuffer(data)) data=Buffer.from(data);
    return {bytes:data, line:['F',rel].join('\t')};
}
function lit(data) {
    if(!Buffer.isBuffer(data)) data=Buffer.from(data);
    const part={bytes:data,line:['L',literalSize,data.length].join('\t')};
    literal.push(data);literalSize+=data.length;return part;
}
function copy(src,start,end) {
    return {bytes:src.bytes.subarray(start,end),line:['C',src.bundle,src.offset+start,end-start].join('\t')};
}
function edited(src,edits) {
    const parts=[];let at=0;
    for(const [pos,len,value] of edits.sort((a,b)=>a[0]-b[0])) {
        assert(pos>=at && pos+len<=src.bytes.length);
        if(pos>at)parts.push(copy(src,at,pos));
        if(value.length)parts.push(lit(value));at=pos+len;
    }
    if(at<src.bytes.length)parts.push(copy(src,at,src.bytes.length));
    return parts;
}
function change(src,before,after,enc='utf16le') {
    const a=Buffer.from(before,enc),at=src.bytes.indexOf(a);
    assert(at>=0 && src.bytes.indexOf(a,at+1)<0, before);
    return [at,a.length,Buffer.from(after,enc)];
}
function packed(b) {
    const block=262144, n=Math.ceil(b.length/block),h=Buffer.alloc(60+4*n);stock.copy(h,0,0,60);
    for(const [p,v] of [[0,b.length],[4,b.length+2*n],[8,48+4*n],[20,b.length],[28,b.length+2*n],[36,n],[40,block]])h.writeUInt32LE(v,p);
    const chunks=[h];for(let k=0;k<n;k++){const c=b.subarray(k*block,(k+1)*block);h.writeUInt32LE(c.length+2,60+4*k);chunks.push(Buffer.from([204,12]),c);}return Buffer.concat(chunks);
}
const mesh='Art/Models/Terrain/Maps/Arenas/Divinity/DivinityBossRoom_SkyBox_01.fmt';
const material='Art/Models/Terrain/Maps/Arenas/Divinity/Textures/LightWhiteCloudsOnBlueSky_01c.mat';
const graph='Metadata/Terrain/Gallows/EndGame/Divinity/Tiles/vfx/DivinityBossRoom_SkyBox_01/graph/CUSTOM_BG_LERP.fxgraph';
const weather=JSON.parse(fs.readFileSync(inventory)), assignments=new Map(), OWNER=new Map();
const terrain=JSON.parse(fs.readFileSync(path.join(path.dirname(inventory),'terrain-audit.json')));
const environments=new Set([...weather.map(row=>row[0]),...terrain.map(row=>row.name)]);
// Palette pack join: area-id -> colour category, and category -> sky stem (area-skybox.csv).
const CAT2SKY=new Map(),ID2CAT=new Map();
// The palette atlas historically lived beside the project root; the tracked in-repo
// copy (src/launcher/skies/area-skybox.csv, shipped to players) is the fallback so any
// checkout can regenerate its own variant. Try the known shapes, outermost first.
const ATLAS=(()=>{const here=path.dirname(decodeURIComponent(new URL(import.meta.url).pathname).replace(/^\//,''));
 for(const c of [path.join(project,'..','..','Area Skyboxes','Palette Pack','area-skybox.csv'),
                 path.join(here,'..','..','Area Skyboxes','Palette Pack','area-skybox.csv'),
                 path.join(here,'..','..','..','Area Skyboxes','Palette Pack','area-skybox.csv'),
                 path.join(here,'..','src','launcher','skies','area-skybox.csv')])
  if(fs.existsSync(c))return c;
 throw new Error('area-skybox.csv not found; tried '+[path.join(project,'..','..','Area Skyboxes'),path.join(here,'..','..','Area Skyboxes'),path.join(here,'..','src','launcher','skies')].join(' and '));})();
for(const line of fs.readFileSync(ATLAS,'utf8').split('\n').slice(1)){
 const f=(()=>{const out=[];let cur='',q=false;for(let i=0;i<line.length;i++){const ch=line[i];if(q){if(ch==='"'){if(line[i+1]==='"'){cur+='"';i++;}else q=false;}else cur+=ch;}else if(ch==='"')q=true;else if(ch===','){out.push(cur);cur='';}else cur+=ch;}out.push(cur);return out;})();if(f.length<6)continue;
 const g=f.map(x=>x.trim());
 if(g[1])for(const id of g[1].split(' | '))ID2CAT.set(id.toLowerCase().replace(/[^a-z0-9]/g,''),g[3]);
 if(g[3]&&g[5]&&g[5]!=='(reference)')CAT2SKY.set(g[3],g[5]);
}
const CATS=[...CAT2SKY.keys()];
const NAME2CAT=new Map();
for(const line of fs.readFileSync(ATLAS,'utf8').split('\n').slice(1)){
 const f=(()=>{const out=[];let cur='',q=false;for(let i=0;i<line.length;i++){const ch=line[i];if(q){if(ch==='"'){if(line[i+1]==='"'){cur+='"';i++;}else q=false;}else cur+=ch;}else if(ch==='"')q=true;else if(ch===','){out.push(cur);cur='';}else cur+=ch;}out.push(cur);return out;})();
 const nn=x=>String(x).toLowerCase().replace(/[^a-z0-9]/g,'');
 if(f.length>=6&&f[3])NAME2CAT.set(nn(f[0]),f[3]);}
function nameCat(stem){if(stem.length<4)return '';let best='';
 for(const [n,cat] of NAME2CAT){if(n===stem||(stem.length>=5&&n.includes(stem))||(n.length>=5&&stem.includes(n))){if(n.length>best.length)best=n;}}
 return best?NAME2CAT.get(best):'';}
const norm=s=>String(s).toLowerCase().replace(/[^a-z0-9]/g,'');
const STRIP=x=>['we','w','boss','phase2','top','inside','outside','exit','intro','boat','alt','ao'].reduce((a,x)=>a.replace(new RegExp(x+'$'),''),x);
const base=x=>x.replace(/^(g|map|p)/,'');
function stemOf(key){const parts=key.split('/');const last=parts[parts.length-1];return norm(last.startsWith('weather_attachment')?parts[parts.length-2]:last.replace(/\.ao$/,''));}
function envCat(name){const n=norm(name.split('/').pop().replace(/\.env$/i,''));
 const bases=[n,...['we','w','boss','phase2','top','inside','outside','exit','intro','boat','alt','ao'].map(x=>n.replace(new RegExp(x+'$'),''))];
 for(const b of bases)for(const cand of [b,'g'+b,'map'+b,'p'+b]){const c=ID2CAT.get(cand);if(c)return c;}
 return '';}
function biome(row) { // keyword fallback -> palette category
    const s=row.join(' ').toLowerCase();
    if(/cave|cavern|tunnel|crypt|tomb|cellar|interior|inside|dungeon|vault|catacomb|sanctum|temple|laboratory|prison|sewer|mausoleum|bossroom|citadel|monastery|cathedral|barracks|chamber|stronghold|underground|undercity|manor|trial|halls|confinement|machinarium|warrens|burrow|\/league/.test(s))return 'Charcoal / soot';
    if(/graveyard|cemetery/.test(s))return 'Charcoal / soot';
    if(/dreadnought|desert|badland|wasteland|dune|sandstorm|caravan|savanna|steppe|canyon|sandspit|quarry|salt.?flat|oasis/.test(s))return 'Sand / ochre';
    if(/alpin|glaci|frozen|snow|tundra|icy|frost|blankmountain|mountain|ridge|ranges|plateau|summit/.test(s))return 'Glacial blue';
    if(/marsh|swamp|wetland|mangrove|bayou|carvers.?bog/.test(s))return 'Moss / olive';
    if(/lagoon|reef|atoll|coral|tropical/.test(s))return 'Lagoon / teal';
    if(/coast|beach|shore|island|isle|ocean|riverbank|seaside|kedge.?bay/.test(s))return 'Storm blue / slate';
    if(/moon|night|twilight|starfall/.test(s))return 'Midnight blue';
    if(/red.?vale|grelwood|clearfell|forest|woodland|jungle|orchard|grove|meadow|overgrown|grassland|hunting.ground|prairie|pasture|woods|lowlands|highlands|foothill/.test(s))return 'Moss / olive';
    return '';
}
const SIB=[['_boss_defeat',''],['_boss',''],['_defeat',''],['_dark',''],['_login',''],['_indoor',''],['_outside',''],['_entrance_audio',''],['_entrance',''],['_alt',''],['_audio',''],['_musiconly',''],['_cloudy',''],['_2',''],['_3','']];
const nativeCache=new Map();
function nativeOf(n){if(nativeCache.has(n))return nativeCache.get(n);const b=source(n).bytes;let c=null;
 try{c=JSON.parse(b.toString(b[1]===0||b[0]===255?'utf16le':'utf8').replace(/^\uFEFF/,''));}catch(e){c=null;}
 const v=c?(c.area?.player_environment_ao||c.audio?.audio_environment_ao||''):'';nativeCache.set(n,v);return v;}
function siblingNative(name){const stem=name.split('/').pop().replace(/\.env$/i,'');
 for(const [a,b] of SIB){if(stem.endsWith(a)){const cand=name.slice(0,name.length-a.length-b.length)+'.env';
   const full=[...name.split('/').slice(0,-1),cand].join('/');if(environments.has(full)&&nativeOf(full))return nativeOf(full);}}
 return '';}
const orphans=[];
const WB='metadata/effects/weather_attachments/poe2tpc_base/weather_attachment.ao';
for(const name of environments){
    const envBytes=source(name).bytes;
    let config;try{config=JSON.parse(envBytes.toString(envBytes[1]===0||envBytes[0]===255?'utf16le':'utf8').replace(/^\uFEFF/,''));}catch(e){continue;}
    const nat0=config.area?.player_environment_ao || config.audio?.audio_environment_ao || '';
    const sib=nat0?'':siblingNative(name);
    const native=nat0||sib||WB;
    if(!nat0&&!sib)orphans.push(name);
    const row=[name,native,config.audio?.env_event_name||''];
    const key=native.toLowerCase();const list=assignments.get(key)||[];const cat=envCat(name)||biome(row);list.push(cat);assignments.set(key,list);
    const estem=base(STRIP(norm(name.split('/').pop().replace(/\.env$/i,''))));if(cat&&!OWNER.has(estem))OWNER.set(estem,cat);
}
function emitSky(type,base=ns+'/'+type) {
    const key=(base+'/').padEnd(material.length-4,'s')+'.mat';
    assert.equal(key.length,material.length);
    assets.set(base+'.ao',[lit(Buffer.from('version 3\r\nextends "Metadata/FmtParent"\r\nclient\r\n{\r\n FixedMesh\r\n {\r\n  fixed_mesh = "'+base+'.fmt"\r\n }\r\n}\r\n','utf16le'))]);
    for(const ext of ['','.header']) {
        const src=source(mesh+ext);assets.set(base+'.fmt'+ext,edited(src,[change(src,material,key,ext?'utf8':'utf16le')]));
    }
    const mat=source(material);
    const swaps=[[graph,base+'.fxgraph'],['[1.0,0.959999978542328]','[0.0,0.0]'],['[3.0,2.0]','[1.0,1.0]'],['0.0560000017285347','0.25']];
    assets.set(key,edited(mat,swaps.map(([a,b])=>change(mat,a,b))));
    const fx=source(graph);assets.set(base+'.fxgraph',edited(fx,['01','02'].map(i=>change(fx,'Art/Models/Terrain/Maps/Arenas/Divinity/Textures/LightWhiteCloudsOnBlueSky_'+i+'_colour.dds',base+'.dds'))));
    for(const ext of ['.dds','.dds.header'])assets.set(base+ext,[filePart(type+ext, fs.readFileSync(path.join(project,'src/launcher/skies/panoramas',type+ext)))]);
}
for(const type of [...new Set([...CAT2SKY.values(),'red-vale'])]) emitSky(type);
emitSky('red-vale',ns+'/poe2tpc_base');
// Every area gets one of the five skies. A unanimous keyword match wins; mixed
// matches resolve by keyword precedence; indoor/fog/unmatched environments take
// SKY_FALLBACK so no area keeps the game's stock sky. (The player asked for all
// areas to receive a sky; previously only unanimous matches were attached.)
const SKY_FALLBACK='red-vale';
// Shared weather attachments carry many areas' categories at once. The owning area (env whose
// stem equals the weather stem) decides; otherwise majority vote; ties and empties fall through
// to the fallback so a shared fog file never keeps the stock sky.
function resolveSky(key,types){
    const present=types.filter(Boolean);
    if(present.length){
        const owner=OWNER.get(base(stemOf(key)))||nameCat(base(stemOf(key)));
        if(owner&&present.includes(owner))return CAT2SKY.get(owner);
        const counts=new Map();for(const t of present)counts.set(t,(counts.get(t)||0)+1);
        let best=null,bestN=-1;for(const cat of CATS){const c=counts.get(cat)||0;if(c>bestN){bestN=c;best=cat;}}
        if(best)return CAT2SKY.get(best);
    }
    return SKY_FALLBACK;
}
const selected=[];
const perType={};
const fogThinned=[];
for(const name of orphans){
    const src=source(name),enc=src.bytes[1]===0||src.bytes[0]===255?'utf16le':'utf8';
    const str=src.bytes.toString(enc);
    if(/player_environment_ao/i.test(str))continue;
    const upd=str.replace(/^\s*\{/,'{\r\n\t"player_environment_ao": "'+WB+'",');
    assets.set(name,[lit(Buffer.from(upd,enc))]);
}
for(const [name,types] of assignments){
    const type=name===WB?SKY_FALLBACK:resolveSky(name,types);
    perType[type]=(perType[type]||0)+1;
    let src=null;try{src=source(name);}catch(e){}
    const enc=src&&src.bytes[1]===0||src&&src.bytes[0]===255?'utf16le':'utf8';
    const string=src?src.bytes.toString(enc):'',attach='\r\n\tattached_object = "<root> '+ns+'/'+type+'.ao"\r\n';
    const match=/^AttachedAnimatedObject\s*\{/mi.exec(string), before=/^client\s*\{/mi.exec(string);
    const pos=match?match.index+match[0].length:(before?before.index:string.trimEnd().length);
    const add=match?attach:'AttachedAnimatedObject\r\n{'+attach+'}\r\n\r\n';
    // Second render pass: the dome mesh alone never shows through fog/canopy areas, so the
    // sky material also draws as the weather's first fullscreen pass (view-direction
    // projection via SkyboxProjection), behind the stock fog passes.
    const keyMat=(ns+'/'+type+'/').padEnd(material.length-4,'s')+'.mat';
    const passAt=string.indexOf('"passes": [');
    let final=string;
    if(passAt>=0){const ins='\n\t\t\t\t\t{\n\t\t\t\t\t\t"is_main": false,\n\t\t\t\t\t\t"type": "Append",\n\t\t\t\t\t\t"filename": "'+keyMat+'"\n\t\t\t\t\t},\n\t\t\t\t';
        final=final.slice(0,passAt+11)+ins+final.slice(passAt+11);}
    else{
        // Fog-only weathers carry an AnimatedRender block with no passes at all; give them
        // one containing only the fullscreen sky pass so every area paints its panorama.
        const arRe=/AnimatedRender\s*\{\s*cannot_be_disabled\s*=\s*true\s*\}/;
        if(arRe.test(final))final=final.replace(arRe,'AnimatedRender\n\t{\n\t\tcannot_be_disabled = true\n\t\tRenderPasses = \n\t\t\'{\n\t\t\t"passes": [\n\t\t\t\t{\n\t\t\t\t\t"is_main": false,\n\t\t\t\t\t"type": "Append",\n\t\t\t\t\t"filename": "'+keyMat+'"\n\t\t\t\t}\n\t\t\t]\n\t\t}\'\n\t}');
    }
    const m2=/^AttachedAnimatedObject\s*\{/mi.exec(final), b2=/^client\s*\{/mi.exec(final);
    const pos2=m2?m2.index+m2[0].length:(b2?b2.index:final.trimEnd().length);
    final=final.slice(0,pos2)+add+final.slice(pos2);
    assets.set(name,[lit(Buffer.from(final,enc))]);
    // Dense-fog weathers (7 screenfog layers) veil the dome to a flat colour; thin the
    // fog slabs so the sky reads through. Mat name = weather dir + stem - leaves + _ao_pass0.mat.
    const wdir=name.slice(0,name.lastIndexOf('/')+1);
    const wstem=name.slice(name.lastIndexOf('/')+1).replace(/\.ao$/i,'').replace(/(withleaves|leaves)$/i,'');
    const matPath=wdir+wstem+'_ao_pass0.mat';
    let msrc=null;try{msrc=source(matPath);}catch(e){}
    if(msrc){const menc=msrc.bytes[1]===0||msrc.bytes[0]===255?'utf16le':'utf8';
        let mstr=msrc.bytes.toString(menc);
        const m=/"name": "Layers count",\s*"parameters":\s*\[\s*\{\s*"value":\s*(\d+)/.exec(mstr);
        if(m&&+m[1]>5){const thin=mstr.slice(0,m.index)+m[0].replace(/(\d+)$/,4)+mstr.slice(m.index+m[0].length);
            assets.set(matPath,edited(msrc,[[0,msrc.bytes.length,Buffer.from(thin,menc)]]));
            perType[type]=(perType[type]||0);fogThinned.push(matPath);}}
    selected.push([name,type,types.length]);
}
assert(selected.some(r=>r[0].includes('hideout_dreadnought')) && selected.some(r=>r[0].includes('red_vale')));
const n=raw.readUInt32LE(0),head=4+idx.bundlesInfo.length,count=raw.readUInt32LE(head),fileStart=head+4,end=fileStart+20*count;
const files=raw.subarray(fileStart,end), extras=[], changes=[], contents=[];let total=0;
for(const [name,parts] of assets){
    const data=Buffer.concat(parts.map(p=>p.bytes)),row=Buffer.alloc(20);Buffer.from(murmur64a(name)).copy(row);row.writeUInt32LE(n,8);row.writeUInt32LE(total,12);row.writeUInt32LE(data.length,16);
    const info=getFileInfo(name,idx.bundlesInfo,idx.filesInfo);
    if(info){const k=files.indexOf(row.subarray(0,8));assert(k>=0&&k%20===0);changes.push([fileStart+k+8,12,row.subarray(8)]);}
    else extras.push(row);
    total+=data.length;contents.push(data);bundleOps.push(...parts.map(p=>p.line));
}
const bundle=packed(Buffer.concat(contents));
const descriptor=Buffer.concat([u32(gameName.length),Buffer.from(gameName),u32(total),u32(count+extras.length)]);
const segments=edited({bytes:raw,bundle:'_.index.bin',offset:0},[[0,4,u32(n+1)],[head,4,descriptor],...changes,[end,0,Buffer.concat(extras)]]);
const target=Buffer.concat(segments.map(p=>p.bytes)), index=packed(target);
indexOps.push(...segments.map(p=>p.line));
const checked=readIndexBundle(target);
for(const [name,parts] of assets){const rec=getFileInfo(name,checked.bundlesInfo,checked.filesInfo);assert.equal(rec.bundle,gameName+'.bundle.bin');assert.equal(rec.size,parts.reduce((n,p)=>n+p.bytes.length,0));}
const stockHash=sha(stock);
for(const stale of ['index.tsv','bundle.tsv','hashes.txt','literals.bin'])fs.rmSync(path.join(output,stale),{force:true});
fs.mkdirSync(path.join(output,stockHash),{recursive:true});
fs.writeFileSync(path.join(output,stockHash,'literals.bin'),Buffer.concat(literal));
fs.writeFileSync(path.join(output,stockHash,'index.tsv'),indexOps.join('\n')+'\n');
fs.writeFileSync(path.join(output,stockHash,'bundle.tsv'),bundleOps.join('\n')+'\n');
fs.writeFileSync(path.join(output,stockHash,'hashes.txt'),[stockHash,sha(index),sha(bundle)].join('\n')+'\n');
// variants.txt: <stock index hash>\t<variant dir>. Another machine running this script against
// its own Bundles2 appends its variant. Literals are PER-VARIANT on purpose: the .env blobs
// are read out of the stock index itself and differ between revisions (fog/ssf params, JSON
// re-serialization), and every tsv L-offset points into that variant's own literals.bin.
const variantsPath=path.join(output,'variants.txt');
const known=fs.existsSync(variantsPath)?fs.readFileSync(variantsPath,'utf8').split('\n').filter(l=>l.trim()):[];
const lines=known.filter(l=>!l.startsWith(stockHash+'\t'));
lines.push(stockHash+'\t'+stockHash);
fs.writeFileSync(variantsPath,lines.join('\n')+'\n');
// coverage.json is merged across variants on purpose: the assignments come from the .env files,
// not from the index, so every variant would produce the identical list.
fs.writeFileSync(path.join(project,'qa/sky-area-coverage.json'),JSON.stringify(selected,null,2));
if(trialDir){fs.writeFileSync(path.join(trialDir,'sky-overlay-trial.index'),index);fs.writeFileSync(path.join(trialDir,'sky-overlay-content.bin'),bundle);}
console.log(selected.length,'weather attachments for',selected.reduce((acc,r)=>acc+r[2],0),'environments;',assets.size,'assets;',literalSize,'bytes of distributed art and edits');
console.log('sky distribution:',JSON.stringify(perType),'| fallback:',SKY_FALLBACK);
console.log('fog thinned mats:',fogThinned.length);
