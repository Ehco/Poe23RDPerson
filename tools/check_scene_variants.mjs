// Exercise portable map lookup without changing the installed game. The scratch directory must be new, on its drive.
import fs from 'node:fs';
import path from 'node:path';
import {spawnSync} from 'node:child_process';
import {createHash} from 'node:crypto';
import {pathToFileURL} from 'node:url';
import assert from 'node:assert/strict';
const [game, recipeDir, helper, moduleRoot, scratchBase, reportFile]=process.argv.slice(2);
const {readIndexBundle,decompressSliceInBundle,decompressedBundleSize}=await import(pathToFileURL(path.join(moduleRoot,'dist/bundles.js')));
const digest=b=>createHash('sha256').update(b).digest('hex');
const parse=b=>{const out=Buffer.alloc(decompressedBundleSize(b));decompressSliceInBundle(b,0,out);return out;};
const stockIndex=path.join(game,'_.index.bin'), previous=stockIndex+'.poe2tpc-sky-original';
const stock=fs.readFileSync(fs.existsSync(previous)?previous:stockIndex);
const pristine=parse(stock), catalog=JSON.parse(fs.readFileSync(path.join(recipeDir,'scenes.json')));
const wanted=new Set([catalog.decoration.id,...catalog.props.map(s=>s.id),...catalog.sources.map(s=>s.id),...catalog.assets.map(s=>s.id),
    ...catalog.scenes.flatMap(s=>[s.id,s.weather_id,s.wrapped_id]),...catalog.fog_weather.map(s=>s.id)].filter(Boolean).map(id=>BigInt('0x'+id)));
function directory(raw) {
    const index=readIndexBundle(raw), names=[],records=new Map(),groups=Buffer.from(index.bundlesInfo),files=Buffer.from(index.filesInfo);
    let pos=0;while(pos<groups.length){const n=groups.readUInt32LE(pos);names.push(groups.toString('utf8',pos+4,pos+4+n)+'.bundle.bin');pos+=8+n;}
    for(let i=0;i<files.length;i+=20){const h=files.readBigUInt64BE(i);if(wanted.has(h))records.set(h.toString(16).padStart(16,'0'),{group:files.readUInt32LE(i+8),offset:files.readUInt32LE(i+12),length:files.readUInt32LE(i+16),row:i});}
    return {names,records,firstFile:4+groups.length+4,filesLength:files.length};
}
function store(raw) {
    const size=262144,count=Math.ceil(raw.length/size),hdr=Buffer.alloc(60+4*count);stock.copy(hdr,0,0,60);
    for(const [p,v] of [[0,raw.length],[4,raw.length+2*count],[8,48+4*count],[20,raw.length],[28,raw.length+2*count],[36,count],[40,size]])hdr.writeUInt32LE(v,p);
    const chunks=[hdr];
    for(let i=0;i<count;i++){const chunk=raw.subarray(size*i,size*(i+1));hdr.writeUInt32LE(chunk.length+2,60+i*4);chunks.push(Buffer.from([0xcc,0x0c]),chunk);}
    return Buffer.concat(chunks);
}
function jsonAsset(buf){return JSON.parse(buf.toString(buf[0]===255||buf[1]===0?'utf16le':'utf8').replace(/^\uFEFF/,''));}
const before=directory(pristine),scratch=fs.mkdtempSync(path.join(path.resolve(scratchBase),'poe2-scene-qa-'));
const red=catalog.scenes.find(s=>s.name.endsWith('/gallows/1_5.env'));
const house=catalog.scenes.find(s=>s.name.includes('hideoutblankmountain'));
const interior=catalog.scenes.find(s=>!s.sky&&s.terrain&&/crypt|cave|prison|temple/.test(s.name));
const menu=catalog.scenes.find(s=>/characterselect/.test(s.name));
const grove=catalog.scenes.find(s=>s.name.endsWith('/hideoutfelledgrove.env'));
const mesa=catalog.scenes.find(s=>s.name.endsWith('/maps/mesa.env'));
const expedition=catalog.scenes.find(s=>s.name.endsWith('/expedition_medved_entrance.env'));
const sceneEnding=suffix=>catalog.scenes.find(s=>s.name.endsWith('/'+suffix));
const keth=sceneEnding('gallows/2_4_1_intro.env'), lostCity=sceneEnding('gallows/2_4_1.env');
const rockpools=sceneEnding('maps/rockpools.env'), bossLight=sceneEnding('gallows/1_5_boss.env');
const inherited=catalog.scenes.filter(s=>s.inherited_terrain);
assert.equal(inherited.length,4);
const terrace=sceneEnding('maps/terraces.env'), farmland=sceneEnding('maps/uniquemerchant02_farmland.env');
const raft=sceneEnding('maps/uniquemerchant03_raft.env');
const sample=[red,house,interior,menu,grove,mesa,expedition,keth,lostCity,rockpools,bossLight,...inherited,terrace,farmland,raft];
const table=[];
try {
    for(const i of new Set([...before.records.values()].map(r=>r.group))){
        const rel=before.names[i],source=path.join(game,rel),to=path.join(scratch,rel);
        fs.mkdirSync(path.dirname(to),{recursive:true});
        const backup=[source+'.poe2tpc-original',source+'.poe2tpc-terrain-original',source].find(p=>fs.existsSync(p));
        fs.linkSync(backup,to);
    }
    const redRef=before.records.get(red.id);
    const redOrg=Buffer.alloc(redRef.length);decompressSliceInBundle(fs.readFileSync(path.join(scratch,before.names[redRef.group])),redRef.offset,redOrg);
    assert.equal(jsonAsset(redOrg).camera.far_plane,3400);
    for(const [mode,fog,distance] of [['standard',false,19800],['reordered',false,19800],
        ['reordered-fog',true,19800],['missing-sky-material',false,19800],['game-distance',false,0]]){
        let input=stock;
        if(mode.startsWith('reordered')||mode==='missing-sky-material'){
            const raw=Buffer.from(pristine);let first=before.firstFile;const redRow=first+redRef.row;
            const temp=Buffer.from(raw.subarray(redRow,redRow+20));raw.copy(raw,redRow,first,first+20);temp.copy(raw,first);
            if(mode==='missing-sky-material'){
                const mat=catalog.sources.find(s=>s.name.toLowerCase().endsWith('.mat'));
                const r=before.records.get(mat.id);assert(r.row!==redRef.row&&r.row!==0);raw[first+r.row]^=0x80;
            }
            input=store(raw);
        }
        const inputPath=path.join(scratch,'_.index.bin'),outIndex=path.join(scratch,'overlay.index'),outBundle=path.join(scratch,'overlay.bundle');
        fs.writeFileSync(inputPath,input,{flag:'wx'});
        const p=spawnSync(helper,['scenes',scratch,recipeDir,outIndex,outBundle,String(distance),'5',fog?'1':'0'],{encoding:'utf8'});
        assert.equal(p.status,0,p.stderr);assert.equal(digest(fs.readFileSync(inputPath)),digest(input));
        const after=directory(parse(fs.readFileSync(outIndex))), contents=parse(fs.readFileSync(outBundle));const rows={};
        for(const s of sample){
            const e=after.records.get(s.id);assert(e,s.name);
            if(after.names[e.group]!=='Poe2TpcSkies.bundle.bin'){rows[s.name]={original:true};continue;}
            const body=contents.subarray(e.offset,e.offset+e.length),env=jsonAsset(body);
            rows[s.name]={hash:digest(body),far:env.camera?.far_plane,sky:env.area?.player_environment_ao??'',fogAlpha:env.screenspace_fog?.ssf_color_alpha};
            if(fog){assert.equal(env.fog.exp_fog_is_enabled,false);assert.equal(env.fog.linear_fog_is_enabled,false);assert.equal(env.screenspace_fog.ssf_color_alpha,0);}
        }
        assert.equal(rows[red.name].far,distance || 3400);
        assert.equal(rows[expedition.name].far,distance || 5500);
        if(mode!=='missing-sky-material'){
            assert(rows[grove.name].sky.includes('red-vale'));
            assert(rows[mesa.name].sky.includes('dreadnought'));
            assert(rows[keth.name].sky.includes('dreadnought'));
            assert(rows[rockpools.name].sky.includes('coast'));
            assert(rows[terrace.name].sky.includes('red-vale'));
            assert(rows[farmland.name].sky.includes('red-vale'));
            assert(rows[raft.name].sky.includes('coast'));
        }
        assert(!rows[lostCity.name].sky?.includes('poe2tpc'));
        assert(fog ? rows[bossLight.name].sky==='' : rows[bossLight.name].original);
        for(const scene of inherited)assert.equal(rows[scene.name].far,distance||undefined,scene.name);
        if(mode!=='missing-sky-material'){
            const horizon=catalog.assets.find(a=>a.name.endsWith('/horizon.fxgraph'));
            const readOverlay=a=>{
                const e=after.records.get(a.id);
                assert.equal(after.names[e.group],'Poe2TpcSkies.bundle.bin');
                return jsonAsset(contents.subarray(e.offset,e.offset+e.length));
            };
            assert(readOverlay(horizon).nodes.some(n=>n.type==='VertexProjectedPosition'));
            const materials=catalog.assets.filter(a=>a.name.endsWith('.mat'));
            assert.equal(materials.length,6);
            for(const mat of materials)assert(readOverlay(mat).graphinstances.some(g=>g.parent===horizon.name));
            for(const material of materials){
                const folder=path.posix.dirname(material.name);
                const shader=catalog.assets.find(a=>a.name===folder+'.fxgraph');
                const sampler=readOverlay(shader);
                const texture=sampler.nodes.find(n=>n.type==='InputTexture');
                assert.equal(texture.parameters[0].path,folder+'.dds');
                const level=sampler.links.find(l=>l.dst.type==='SampleInputTextureLod' && l.dst.variable==='lod');
                assert(level,shader.name);
                const constant=sampler.nodes.find(n=>n.type===level.src.type && n.index===level.src.index);
                assert.equal(constant.parameters[0].value,0);
                assert(sampler.links.some(l=>l.src.type==='SampleInputTextureLod' && l.dst.type==='AlbedoColor'));
            }
        }
        for(const prop of catalog.props) {
            const e=after.records.get(prop.id);
            if(prop.name.endsWith('doodad_distant_max.ot')){assert.equal(e.group,before.records.get(prop.id).group);continue;}
            assert.equal(after.names[e.group],'Poe2TpcSkies.bundle.bin',prop.name);
            const b=contents.subarray(e.offset,e.offset+e.length);
            assert.match(b.toString(b[0]===255||b[1]===0?'utf16le':'utf8'),/SetExtraTileActivationDistance\(\s*15\s*[,)]/);
        }
        assert.equal(rows[red.name].sky.includes('poe2tpc'),mode!=='missing-sky-material');
        if(mode==='standard') assert(rows[house.name].sky.includes('alpine') && !rows[interior.name].sky?.includes('poe2tpc'));
        if(mode==='reordered')assert.deepEqual(rows,table[0].rows);
        if(fog)assert.equal(rows[menu.name].fogAlpha,0);
        table.push({mode,inputSha256:digest(input),rows,log:p.stdout.trim()});console.log(mode,p.stdout.split(/\r?\n/)[0]);
        for(const name of [inputPath,outIndex,outBundle])fs.unlinkSync(name);
    }
    assert.notEqual(table[0].inputSha256,table[1].inputSha256);
    fs.writeFileSync(reportFile,JSON.stringify(table,null,2));
}finally{
    if(path.dirname(scratch)!==path.resolve(scratchBase)||!path.basename(scratch).startsWith('poe2-scene-qa-'))throw Error('Unexpected fixture location');
    fs.rmSync(scratch,{recursive:true,force:true});
}
