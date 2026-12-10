// Build-time only. Players receive original artwork and a copy/edit recipe for their own assets.
import fs from 'node:fs';
import path from 'node:path';
import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import { pathToFileURL } from 'node:url';
const [root, project, moduleRoot, inventory, trialDir] = process.argv.slice(2);
const lib = pathToFileURL(path.join(moduleRoot, 'dist/bundles.js')).href;
const {decompressedBundleSize, decompressSliceInBundle, readIndexBundle, getFileInfo} = await import(lib);
const {murmur64a} = await import(pathToFileURL(path.join(moduleRoot,'dist/utils/murmur2.js')).href);
const sha = b => createHash('sha256').update(b).digest('hex');
const u32 = n => {const b=Buffer.alloc(4); b.writeUInt32LE(n); return b;};
const stock = fs.readFileSync(path.join(root,'_.index.bin'));
assert.equal(sha(stock),'47c172b3aa044ce79409f5b719d57e9048e6f6ae1368f34a3ea6e583a1c94402');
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
const weather=JSON.parse(fs.readFileSync(inventory)), assignments=new Map();
const terrain=JSON.parse(fs.readFileSync(path.join(path.dirname(inventory),'terrain-audit.json')));
const environments=new Set([...weather.map(row=>row[0]),...terrain.map(row=>row.name)]);
function biome(row) {
    const s=row.join(' ').toLowerCase();
    if(/cave|cavern|tunnel|crypt|tomb|cellar|interior|inside|dungeon|vault|catacomb|sanctum|temple|laboratory|prison|sewer|mausoleum|bossroom|citadel|monastery|cathedral|barracks|chamber|stronghold|underground|undercity|manor|trial|halls|confinement|machinarium|warrens|burrow|\/league/.test(s))return '';
    if(/dreadnought|desert|badland|wasteland|dune|sandstorm|caravan|savanna|steppe|canyon|sandspit|quarry|salt.?flat|oasis/.test(s))return 'dreadnought';
    if(/alpin|glaci|frozen|snow|tundra|icy|frost|blankmountain|mountain|ridge|ranges|plateau|summit/.test(s))return 'alpine';
    if(/coast|beach|shore|island|isle|ocean|riverbank|marsh|swamp|wetland|lagoon|mangrove|bayou|seaside|kedge.?bay|tropical|carvers.?bog/.test(s))return 'coast';
    if(/moon|night|twilight|starfall|graveyard|cemetery/.test(s))return 'night';
    if(/red.?vale|grelwood|clearfell|forest|woodland|jungle|orchard|grove|meadow|overgrown|grassland|hunting.ground|prairie|pasture|woods|lowlands|highlands|foothill/.test(s))return 'red-vale';
    return '';
}
for(const name of environments){
    const envBytes=source(name).bytes;
    const config=JSON.parse(envBytes.toString(envBytes[1]===0||envBytes[0]===255?'utf16le':'utf8').replace(/^\uFEFF/,''));
    const native=config.area?.player_environment_ao || config.audio?.audio_environment_ao;
    if(!native)continue;
    const row=[name,native,config.audio?.env_event_name||''];
    const key=native.toLowerCase();const list=assignments.get(key)||[];list.push(biome(row));assignments.set(key,list);
}
for(const type of ['dreadnought','red-vale','alpine','coast','night']) {
    const base=ns+'/'+type, key=(base+'/').padEnd(material.length-4,'s')+'.mat';
    assert.equal(key.length,material.length);
    assets.set(base+'.ao',[lit(Buffer.from('version 3\r\nextends "Metadata/FmtParent"\r\nclient\r\n{\r\n FixedMesh\r\n {\r\n  fixed_mesh = "'+base+'.fmt"\r\n }\r\n}\r\n','utf16le'))]);
    for(const ext of ['','.header']) {
        const src=source(mesh+ext);assets.set(base+'.fmt'+ext,edited(src,[change(src,material,key,ext?'utf8':'utf16le')]));
    }
    const mat=source(material);
    const swaps=[[graph,base+'.fxgraph'],['[1.0,0.959999978542328]','[0.0,0.0]'],['[3.0,2.0]','[1.0,1.0]'],['0.0560000017285347','0.8']];
    assets.set(key,edited(mat,swaps.map(([a,b])=>change(mat,a,b))));
    const fx=source(graph);assets.set(base+'.fxgraph',edited(fx,['01','02'].map(i=>change(fx,'Art/Models/Terrain/Maps/Arenas/Divinity/Textures/LightWhiteCloudsOnBlueSky_'+i+'_colour.dds',base+'.dds'))));
    for(const ext of ['.dds','.dds.header'])assets.set(base+ext,[lit(fs.readFileSync(path.join(project,'src/launcher/skies/panoramas',type+ext)))]);
}
const selected=[];
for(const [name,types] of assignments){
    const type=types[0];if(!type || !types.every(t=>t===type))continue;
    const src=source(name),enc=src.bytes[1]===0||src.bytes[0]===255?'utf16le':'utf8';
    const string=src.bytes.toString(enc),attach='\r\n\tattached_object = "<root> '+ns+'/'+type+'.ao"\r\n';
    const match=/^AttachedAnimatedObject\s*\{/mi.exec(string), before=/^client\s*\{/mi.exec(string);
    const pos=match?match.index+match[0].length:(before?before.index:string.trimEnd().length);
    const add=match?attach:'AttachedAnimatedObject\r\n{'+attach+'}\r\n\r\n';
    assets.set(name,edited(src,[[Buffer.byteLength(string.slice(0,pos),enc),0,Buffer.from(add,enc)]]));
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
fs.writeFileSync(path.join(output,'literals.bin'),Buffer.concat(literal));
fs.writeFileSync(path.join(output,'index.tsv'),indexOps.join('\n')+'\n');
fs.writeFileSync(path.join(output,'bundle.tsv'),bundleOps.join('\n')+'\n');
fs.writeFileSync(path.join(output,'hashes.txt'),[sha(stock),sha(index),sha(bundle)].join('\n')+'\n');
fs.writeFileSync(path.join(project,'qa/sky-area-coverage.json'),JSON.stringify(selected,null,2));
if(trialDir){fs.writeFileSync(path.join(trialDir,'sky-overlay-trial.index'),index);fs.writeFileSync(path.join(trialDir,'sky-overlay-content.bin'),bundle);}
console.log(selected.length,'weather attachments for',selected.reduce((acc,r)=>acc+r[2],0),'environments;',assets.size,'assets;',literalSize,'bytes of distributed art and edits');
