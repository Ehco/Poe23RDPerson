// Compile the original artwork and discover named map records in a local Steam install.
import fs from 'node:fs';
import path from 'node:path';
import assert from 'node:assert/strict';
import {createHash} from 'node:crypto';
import {pathToFileURL} from 'node:url';
import {areaTables, atlasLandscape, readAreaEnvironments} from './area_environments.mjs';
const [root, project, moduleRoot, expectedIndex] = process.argv.slice(2);
if (!root || !project || !moduleRoot) throw Error('Expected Bundles2, project and pathofexile-dat module directories');
const load = file => import(pathToFileURL(path.join(moduleRoot,'dist',file)).href);
const {decompressedBundleSize,decompressSliceInBundle,readIndexBundle}=await load('bundles.js');
const {unpackPaths}=await load('bundles/index-paths.js');
const {murmur64a}=await load('utils/murmur2.js');
const sha=bytes=>createHash('sha256').update(bytes).digest('hex');
const id=s=>Buffer.from(murmur64a(s.toLowerCase())).toString('hex');
const mesh='Art/Models/Terrain/Maps/Arenas/Divinity/DivinityBossRoom_SkyBox_01.fmt';
const material='Art/Models/Terrain/Maps/Arenas/Divinity/Textures/LightWhiteCloudsOnBlueSky_01c.mat';
const graph='Metadata/Terrain/Gallows/EndGame/Divinity/Tiles/vfx/DivinityBossRoom_SkyBox_01/graph/CUSTOM_BG_LERP.fxgraph';
const deco='metadata/miscellaneousobjects/doodad.ot';
const propNames=['tileupperdoodad','tileupperdoodad_extenddistance','animatedtiledoodad',
    'doodadnoblocking','doodadnoblocking_nowobble','doodadlayerdoodad','doodadlockedheight',
    ...['2','3','4','5','max'].map(s=>'doodad_distant_'+s)]
    .map(s=>'metadata/miscellaneousobjects/'+s+'.ot');
const namespace='metadata/poe2tpcskies';
const unpack=bytes=>{const raw=Buffer.alloc(decompressedBundleSize(bytes));decompressSliceInBundle(bytes,0,raw);return raw;};
const original=fs.readFileSync(path.join(root,'_.index.bin'));
assert.equal(sha(original),expectedIndex ?? 'c64db2d2c98d8fa6e4353eace74dce3afe68dbdeeb15bd34f46f28cbe70c8ec0',
    'The asset index differs from the expected input. Run verify_steam.py on a newer Steam build.');
assert(!fs.existsSync(path.join(root,'poe2tpc-skies.session')));
assert(!fs.existsSync(path.join(root,'_.index.bin.poe2tpc-sky-original')));
const index=readIndexBundle(unpack(original)), dirs=Buffer.from(index.dirsInfo), reps=unpack(index.pathRepsBundle);
const names=new Set(),fogCandidates=new Set();
for(let off=0;off<dirs.length;off+=20) {
    const start=dirs.readUInt32LE(off+8),length=dirs.readUInt32LE(off+12);
    for(const raw of unpackPaths(reps.subarray(start,start+length))) {
        const name=raw.toLowerCase();
        if(name.endsWith('.ao') && (name.startsWith('metadata/effects/weather_attachments/') || (name.startsWith('metadata/terrain/') && name.includes('fog')))) fogCandidates.add(name);
        if(name.startsWith('metadata/environmentsettings/') && name.endsWith('.env')) names.add(name);
    }
}
const character='metadata/characters/character.ao';
const requested=[...names,...fogCandidates,...propNames,...areaTables,mesh,mesh+'.header',material,deco,character];
const wanted=new Set(requested.map(name=>BigInt('0x'+id(name))));
const entries=new Map(),bundles=[],info=Buffer.from(index.bundlesInfo),files=Buffer.from(index.filesInfo);
for(let at=0;at<info.length;) {
    const n=info.readUInt32LE(at); bundles.push(info.toString('utf8',at+4,at+4+n)+'.bundle.bin'); at+=8+n;
}
for(let at=0;at<files.length;at+=20) {
    const key=files.readBigUInt64BE(at);
    if(wanted.has(key)) entries.set(key,{archive:bundles[files.readUInt32LE(at+8)],off:files.readUInt32LE(at+12),length:files.readUInt32LE(at+16)});
}
const cache=new Map();
function asset(name) {
    const key=id(name), rec=entries.get(BigInt('0x'+key));assert(rec,name);
    if(!cache.has(rec.archive)) {
        if(cache.size>=4)cache.delete(cache.keys().next().value);
        const file=path.join(root,rec.archive);
        cache.set(rec.archive,fs.readFileSync(file));
    }
    const bytes=Buffer.alloc(rec.length);decompressSliceInBundle(cache.get(rec.archive),rec.off,bytes);return {key,bytes};
}
const envText=bytes=>bytes.toString(bytes[0]===255||bytes[1]===0?'utf16le':'utf8').replace(/^\uFEFF/,'');
const {version,areas}=await readAreaEnvironments(load,asset);
assert.equal(version,'1.0.0');
const excluded=/charactercreate|characterselect|charactercreation|characterselection|login|worldmap|microtransaction|mtxpreview|cinematic|cutscene|showcase|(?:^|[/_])test(?:[_./]|area)|designlite|designertest/i;
const enclosed=/cave|cavern|grotto|tunnel|crypt|tomb|cellar|basement|interior|inside|dungeon|vault|catacomb|sanctum|temple|laboratory|prison|sewer|mausoleum|boss.?room|story.?room|monastery|cathedral|barracks|chamber|stronghold|underground|undercity|manor|trial|halls|confinement|machinarium|warrens|burrow|foundry|factory|library|workshop|basilica|sanctuary|hideoutvillagehut|grim.?tangle|mine.?shaft|cistern|oubliette|subarea|simulacrum|delirium|incursion/i;
function skyFor(name,env,area) {
    const native=[name,env.area?.player_environment_ao,env.audio?.env_event_name,env.audio?.audio_environment_ao,
        env.audio?.ambient_sound].filter(x=>typeof x==='string').join(' ').toLowerCase();
    if(/indoor/.test(native))return '';
    if(/hideoutexilecon/.test(name))return '';
    // The exterior and interior use separate records but share the manor's name.
    if(name.endsWith('/hideoutvampiremanor.env') && /vampireinterlude_outside/.test(native))return 'night';
    if(area?.ids.has('G1_14') && /g1_14_courtyard/.test(native))return 'night';
    const s=native+' '+[...(area?.names??[])].join(' ').toLowerCase();
    if(enclosed.test(s)) return '';
    // Keth's surface and its underground city have similar native names.
    if (['G2_4_1','G2_8','G2_9_1','G2_9_2'].some(id=>area?.ids.has(id))) return 'dreadnought';
    if (area?.ids.has('MapPrecipice') && /village_embers/.test(native)) return 'ash';
    if (area?.ids.has('MapTerrace') && native.includes('the_village_road')) return 'red-vale';
    if (area?.ids.has('MapUniqueMerchant03_Raft')) return 'coast';
    // Only base exteriors. The tower, dream introductions and transitions
    // have authored vistas, and subscenes inherit their own atmosphere.
    if (area?.isBase) {
        if (area.ids.has('G5_2')) return 'coast';
        if (area.ids.has('G5_9') || area.ids.has('G5_10')) return 'red-vale';
        if (area.ids.has('G5_15') || area.ids.has('G5_16')) return 'night';
        if (area.ids.has('G6_6_2') || area.ids.has('G6_7')) return '';
    }
    if(/\/hideoutblank(?:grass|clouds)\.env$/.test(name))return name.endsWith('grass.env')?'red-vale':'coast';
    if(name.endsWith('/hideoutblanksea.env'))return 'coast';
    if(name.endsWith('/gallows/1_13fire.env'))return 'ash';
    if(/farmlands?|felled.?grove|ziggurat.?encampment/.test(s))return 'red-vale';
    if(/halani.?gates|valley.?of.?(?:the.?)?titans|bone.?pits|vastiri.?racecourse/.test(s))return 'dreadnought';
    if(/kingsmarch|plunder.?s.?point|waterfront/.test(s))return 'coast';
    if(/caldera|hideoutblankfire|wildfire|isle.?of.?kin|ashlands|burnt.?forest/.test(s))return 'ash';
    if(name.endsWith('/hideoutblankice.env'))return 'alpine';
    if(/\/hideout(?:ship|shipwreck)\.env$/.test(name))return 'coast';
    if(/\/hideout(?:verdant|sacrifice)\.env$/.test(name))return 'red-vale';
    if(name.endsWith('/hideoutcolossaltitan.env'))return 'dreadnought';
    if(/night|twilight|moonlit|moonlight|starfall|graveyard|cemetery/.test(s))return 'night';
    if(/dreadnought|desert|badland|wasteland|dune|sandstorm|caravan|savanna|steppe|canyon|sandspit|quarry|salt.?flat|oasis|mastodon|vastiri.?outskirts|expedition_wastes/.test(s))return 'dreadnought';
    if(/alpin|glaci|frozen|snow|tundra|icy|frost|mountain|ridge|ranges|plateau|summit|winter/.test(s))return 'alpine';
    if(/coast|beach|shore|island|isle|ocean|riverbank|marsh|swamp|wetland|lagoon|mangrove|bayou|seaside|kedge.?bay|tropical|carvers.?bog|reef|peninsula|archipelago|salt.?marsh|harbou?r|shipyard/.test(s))return 'coast';
    if(/red.?vale|grelwood|clearfell|forest|woodland|jungle|orchard|grove|meadow|overgrown|grassland|hunting.?ground|prairie|pasture|woods|lowlands|highlands|foothill|wildwood|canopy|thicket|coppice|ogh[a]?m.?village/.test(s))return 'red-vale';
    return atlasLandscape(area);
}
const scenes=[], counts={};
for(const name of [...names].sort((a,b)=>entries.get(BigInt('0x'+id(a)))?.archive.localeCompare(entries.get(BigInt('0x'+id(b)))?.archive)||a.localeCompare(b))) {
    const gameplay=!excluded.test(name);
    const source=envText(asset(name).bytes);
    const env=JSON.parse(source.replace(/"(?:\\.|[^"\\])*"|,(\s*[}\]])/g,(match,close)=>close??match));
    const distances=[env.camera?.far_plane,env.camera?.far_plane_zoomed];
    const area=areas.get(name);
    const worldCamera=!(env.camera?.orthographic_scale>0) ||
        (area?.ids.has('ExpeditionSubArea_MedvedBoss') && env.camera?.near_plane>0);
    const inheritedTerrain=!!(gameplay && worldCamera && area?.isBase && env.camera &&
        distances.every(d=>d===undefined));
    const terrain=gameplay&&worldCamera&&(inheritedTerrain||distances.some(d=>Number.isFinite(d)&&d>0));
    const part=name.split('/')[2];
    const playable=['gallows','maps','hideouts','endgame'].includes(part) || !!area;
    // Audio, boss and lighting overrides can inherit their base map's weather.
    // Adding a new attachment there would replace the inherited weather and sky.
    const ownsWeather=area?.isBase || Object.hasOwn(env.area??{},'player_environment_ao') ||
        (!area && env.area && env.directional_light && env.environment_mapping);
    const sky=gameplay&&playable&&ownsWeather?skyFor(name,env,area):'';
    let weather=(env.area?.player_environment_ao||'').toLowerCase();
    if(weather&&!weather.endsWith('.ao'))weather='';
    const wrapped=weather?path.posix.join(path.posix.dirname(weather),'poe2tpc_'+sky+'_'+id(weather)+'.ao'):'';
    const record={name,id:id(name),terrain,sky};
    if(inheritedTerrain)record.inherited_terrain=true;
    if(sky && weather)Object.assign(record,{weather,weather_id:id(weather),wrapped,wrapped_id:id(wrapped)});
    scenes.push(record);if(sky)counts[sky]=(counts[sky]||0)+1;
}
scenes.sort((a,b)=>a.name.localeCompare(b.name,'en'));
const inputs=new Map(),assets=[],chunks=[];let literalLength=0;
function literal(bytes){const offset=literalLength;literalLength+=bytes.length;chunks.push(bytes);return {literal:offset,length:bytes.length};}
function edited(name,replacements) {
    const {key,bytes}=asset(name);
    inputs.set(key,{id:key,name,sha256:sha(bytes)});
    const edits=replacements.map(([old,value,enc])=>{
        const search=Buffer.from(old,enc),at=bytes.indexOf(search);
        assert(at>=0 && bytes.indexOf(search,at+1)===-1,old);return [at,search.length,Buffer.from(value,enc)];
    }).sort((a,b)=>a[0]-b[0]);
    let end=0;const parts=[];
    for(const [pos,len,value] of edits) {
        assert(pos>=end);
        if(pos>end)parts.push({source:key,offset:end,length:pos-end});
        parts.push(literal(value));end=pos+len;
    }
    if(end<bytes.length)parts.push({source:key,offset:end,length:bytes.length-end});
    return parts;
}
function add(name,parts){assets.push({name,id:id(name),parts});}
const horizon=namespace+'/horizon.fxgraph';
const horizonGraph=JSON.parse(fs.readFileSync(path.join(project,'src/launcher/skies/horizon.fxgraph'),'utf8'));
add(horizon,[literal(Buffer.from(JSON.stringify(horizonGraph),'utf16le'))]);
const panoramaGraph=JSON.parse(fs.readFileSync(path.join(project,'src/launcher/skies/panorama.fxgraph'),'utf8'));
for(const type of ['dreadnought','red-vale','alpine','coast','night','ash']) {
    const base=namespace+'/'+type, key=(base+'/').padEnd(material.length-4,'s')+'.mat';
    add(base+'.ao',[literal(Buffer.from('version 3\r\nextends "Metadata/FmtParent"\r\nclient\r\n{\r\n FixedMesh\r\n {\r\n  fixed_mesh = "'+base+'.fmt"\r\n }\r\n}\r\n','utf16le'))]);
    for(const ext of ['','.header']) add(base+'.fmt'+ext,edited(mesh+ext,[[material,key,ext?'utf8':'utf16le']]));
    // Give only the panorama the far depth. The map retains its own projection and distance.
    add(key,edited(material,[['"graphinstances":[','"graphinstances":[{"parent":"'+horizon+'"},'],
        [graph,base+'.fxgraph'],['[1.0,0.959999978542328]','[0.0,0.0]'],['[3.0,2.0]','[1.0,1.0]'],['0.0560000017285347','0.8']].map(([a,b])=>[a,b,'utf16le'])));
    // The screen-space longitude wraps at one meridian. Implicit sampling selected
    // a coarse mip there, even though every texture level had matching edges.
    const sampler=structuredClone(panoramaGraph);
    const texture=sampler.nodes.find(node=>node.type==='InputTexture').parameters[0];
    assert.equal(texture.path,'panorama.dds');
    texture.path=base+'.dds';
    add(base+'.fxgraph',[literal(Buffer.from(JSON.stringify(sampler),'utf16le'))]);
    for(const ext of ['.dds','.dds.header'])add(base+ext,[literal(fs.readFileSync(path.join(project,'src/launcher/skies/panoramas',type+ext)))]);
}
const output=path.join(project,'src/launcher/skies/recipe');
fs.mkdirSync(output,{recursive:true});
assert(scenes.some(s=>s.name.endsWith('/gallows/1_5.env')&&s.sky==='red-vale'&&s.terrain),'Red Vale must have both distance and sky');
assert(scenes.some(s=>s.name.includes('hideoutblankmountain')&&s.sky==='alpine'));
assert(scenes.some(s=>s.name.endsWith('/gallows/2_3_boss.env')&&s.terrain),'Zoom-only camera overrides must receive the terrain setting');
assert.deepEqual(scenes.filter(s=>s.inherited_terrain).map(s=>s.name.split('/').at(-1)).sort(),
    ['hideoutarenagraveyardtrio.env','slick.env']);
{
    for (const [file,sky] of [['5_1','coast'],['5_2','coast'],['5_5','red-vale'],['5_9','red-vale'],
        ['5_10','red-vale'],['5_10_indoor',''],['5_12',''],['5_13',''],['5_15','night'],
        ['5_15_inside',''],['5_16','night'],['5_16_boss',''],['5_town_worldmap',''],
        ['6_1',''],['6_5','night'],['6_5_intro',''],['6_6_2',''],['6_7','']]) {
        assert.equal(scenes.find(s=>s.name.endsWith('/gallows/'+file+'.env'))?.sky,sky,file);
    }
}
for(const [suffix,expected] of [['expedition_reef.env','coast'],['expedition_tundra.env','alpine'],
    ['expedition_prairie.env','red-vale'],['expedition_laboratory_subarea.env',''],['gallows/1_9.env',''],
    ['hideoutblankice.env','alpine'],['hideoutship.env','coast'],['hideoutshipinterior.env',''],
    ['hideoutvampiremanor.env','night'],['hideoutvampiremanor_indoor.env',''],['hideoutsummit_indoor.env',''],
    ['azmerianranges_indoors.env',''],['hideoutblankfire.env','ash'],['maps/caldera.env','ash'],
    ['hideoutblankvolcaniccave.env',''],['hideoutfelledgrove.env','red-vale'],
    ['hideoutblankdesert.env','dreadnought'],['hideoutblanksnow.env','alpine'],
    ['hideoutblanksea.env','coast'],['gallows/1_13_1.env','red-vale'],['gallows/1_14.env','night'],
    ['maps/mesa.env','dreadnought'],['maps/plantation.env','red-vale'],['maps/augury.env',''],
    ['maps/icecave.env',''],['maps/ornatechambers.env',''],['gallows/2_4_1_intro.env','dreadnought'],
    ['gallows/2_4_1.env',''],['gallows/2_4_2.env',''],['gallows/2_8.env','dreadnought'],
    ['gallows/2_9_1.env','dreadnought'],['gallows/2_9_2.env','dreadnought'],['gallows/2_9_1_alt.env',''],
    ['gallows/1_5_boss.env',''],['gallows/1_town_music_change.env',''],['maps/rustbowl.env','dreadnought'],
    ['maps/orbalascrossing.env','dreadnought'],['maps/rockpools.env','coast'],
    ['maps/steamingsprings.env','red-vale'],
    ['maps/terraces.env','red-vale'],['maps/uniquemerchant02_farmland.env','red-vale'],
    ['maps/uniquemerchant03_raft.env','coast']]) {
    assert.equal(scenes.find(s=>s.name.endsWith('/'+suffix))?.sky,expected,suffix);
}
// Steam 1.0.0c removed the precipice env and added ten new maps.
assert(!scenes.some(s=>s.name.endsWith('/maps/precipice.env')),'precipice removed in 1.0.0c');
const fog_weather=[];
for(const name of [...fogCandidates].sort((a,b)=>entries.get(BigInt('0x'+id(a)))?.archive.localeCompare(entries.get(BigInt('0x'+id(b)))?.archive)||a.localeCompare(b))) {
    const text=envText(asset(name).bytes).toLowerCase();
    if(text.includes('art/models/effects/enviro_effects/fogs/screenspaceweathereffect.fmt') && text.includes('animatedrender') &&
       !/rain|lightning|meteor|snowflake|ashfall|bloodrain/.test(name.split('/').at(-1)))fog_weather.push({name,id:id(name)});
}
const decoration=asset(deco).bytes;
for(const text of ['extends "nothing"','no_serialise = true','blocking = false','static = true'])
    assert(envText(decoration).includes(text),'Build from the original decoration definition');
const props=propNames.map(name=>{
    const bytes=asset(name).bytes, text=envText(bytes);
    assert(text.includes('no_serialise = true') && text.includes('blocking = false') && text.includes('Render'),name);
    return {name,id:id(name),sha256:sha(bytes)};
});
const catalog={version,fog_weather,sources:[...inputs.values()],assets,scenes,props,decoration:{id:id(deco),sha256:sha(decoration)}};
// A camera recipe contains only asset identity, never game content.
{
    const {key,bytes}=asset(character);
    assert.equal(sha(bytes),'0a55da3a84822bd6bb48a4bd429f3ad57042b09e0b63833c4d9274a67e037480',
        'The installed character template differs from the Steam 1.0.0 template');
    catalog.camera={name:character,id:key,sha256:sha(bytes)};
}
const suffix='-'+version;
fs.writeFileSync(path.join(output,'scenes'+suffix+'.json'),JSON.stringify(catalog));
fs.writeFileSync(path.join(output,'scene-art.bin'),Buffer.concat(chunks));
fs.mkdirSync(path.join(project,'qa'),{recursive:true});
fs.writeFileSync(path.join(project,'qa','scene-assignments'+suffix+'.json'),JSON.stringify(scenes.map(({name,sky,terrain,weather})=>({name,sky,terrain,weather})),null,2));
console.log('PoE2',version,names.size,'environments examined;',scenes.filter(s=>s.terrain).length,'terrain definitions;',fog_weather.length,'screen-fog attachments;',counts);
