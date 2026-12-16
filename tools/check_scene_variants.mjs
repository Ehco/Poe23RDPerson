// Exercise portable map lookup without changing the installed game. The scratch directory must be new, on its drive.
import fs from 'node:fs';
import path from 'node:path';
import {spawnSync} from 'node:child_process';
import {createHash} from 'node:crypto';
import {pathToFileURL} from 'node:url';
import assert from 'node:assert/strict';
const [game, recipeDir, helper, moduleRoot, scratchBase, reportFile, version, launcherTests, expectedIndex]=process.argv.slice(2);
assert.equal(version,'1.0.0','Expected a Steam 1.0.0 recipe');
const filename='scenes-1.0.0.json';
const {murmur64a}=await import(pathToFileURL(path.join(moduleRoot,'dist/utils/murmur2.js')));
const cursors=new Map();
for (const [suffix,width,height] of [['',128,128],['_48x48',48,48],['_32x32',25,32]]) {
    for (const state of ['','_click','_hover']) {
        const name='art/2dart/cursors/default'+suffix+state+'.bmp';
        cursors.set(Buffer.from(murmur64a(name)).toString('hex'),[width,height]);
    }
}
assert.equal(cursors.size,9);
const {readIndexBundle,decompressSliceInBundle,decompressedBundleSize}=await import(pathToFileURL(path.join(moduleRoot,'dist/bundles.js')));
const digest=b=>createHash('sha256').update(b).digest('hex');
const parse=b=>{const out=Buffer.alloc(decompressedBundleSize(b));decompressSliceInBundle(b,0,out);return out;};
const stockIndex=path.join(game,'_.index.bin');
const stock=fs.readFileSync(stockIndex);
assert.equal(digest(stock),expectedIndex ?? 'c64db2d2c98d8fa6e4353eace74dce3afe68dbdeeb15bd34f46f28cbe70c8ec0',
    'The input index changed during the offline checks');
assert(!fs.existsSync(stockIndex+'.poe2tpc-sky-original'));
assert(!fs.existsSync(path.join(game,'poe2tpc-skies.session')));
const pristine=parse(stock), catalog=JSON.parse(fs.readFileSync(path.join(recipeDir,filename)));
const wanted=new Set([...cursors.keys(),catalog.camera.id,catalog.decoration.id,...catalog.props.map(s=>s.id),...catalog.sources.map(s=>s.id),...catalog.assets.map(s=>s.id),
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
const before=directory(pristine);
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
assert.equal(catalog.version,version);
assert.deepEqual(inherited.map(s=>path.posix.basename(s.name)).sort(),
    ['hideoutarenagraveyardtrio.env','slick.env']);
const terrace=sceneEnding('maps/terraces.env'), farmland=sceneEnding('maps/uniquemerchant02_farmland.env');
const raft=sceneEnding('maps/uniquemerchant03_raft.env');
const sample=[red,house,interior,menu,grove,mesa,expedition,keth,lostCity,rockpools,bossLight,...inherited,terrace,farmland,raft];
const releaseCases = [
    ['gallows/5_1.env','coast',5000], ['gallows/5_9.env','red-vale',4400],
    ['gallows/5_15.env','night',12000], ['gallows/5_12.env','',5200],
    ['gallows/5_16_boss.env','',null], ['gallows/6_1.env','',150000],
    ['gallows/6_5.env','night',10000], ['gallows/6_5_intro.env','',140000],
    ['hideoutcave.env','',3500], ['hideoutolrotharena.env','',4000],
    ['hideoutatziriboss1.env','',3500]
];
for(const [suffix] of releaseCases){
    const scene=sceneEnding(suffix);
    assert(scene,suffix);
    sample.push(scene);
}
const table=[];
// Archives are read-only. Sandboxed Windows sessions and some file systems
// restrict hard links. A private copy has the same isolation in that case.
function shareArchive(source,destination) {
    try { fs.linkSync(source,destination); }
    catch (e) {
        if (!['EPERM','EACCES','EXDEV','ENOTSUP'].includes(e.code)) throw e;
        fs.copyFileSync(source,destination,fs.constants.COPYFILE_EXCL);
    }
}
const scratch=fs.mkdtempSync(path.join(path.resolve(scratchBase),'poe2-scene-qa-'));
try {
    for(const i of new Set([...before.records.values()].map(r=>r.group))){
        const rel=before.names[i],source=path.join(game,rel),to=path.join(scratch,rel);
        assert(rel.endsWith('.bundle.bin') && !path.isAbsolute(rel) && !rel.split(/[\\/]/).includes('..'));
        fs.mkdirSync(path.dirname(to),{recursive:true});
        shareArchive(source,to);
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
        const useView=mode!=='game-distance';
        const viewOptions=useView?['26','0','20','1']:['0','0','100','1'];
        const p=spawnSync(helper,['view',scratch,recipeDir,outIndex,outBundle,String(distance),'5',fog?'1':'0',...viewOptions],{encoding:'utf8'});
        assert.equal(p.status,0,p.stderr);assert.equal(digest(fs.readFileSync(inputPath)),digest(input));
        const after=directory(parse(fs.readFileSync(outIndex))), contents=parse(fs.readFileSync(outBundle));const rows={};
        {
            const asset=catalog.camera,ref=before.records.get(asset.id),edited=after.records.get(asset.id);
            if(useView){
                const original=Buffer.alloc(ref.length);
                decompressSliceInBundle(fs.readFileSync(path.join(scratch,before.names[ref.group])),ref.offset,original);
                assert.equal(digest(original),asset.sha256);
                assert.equal(after.names[edited.group],'Poe2TpcSkies.bundle.bin');
                const b=contents.subarray(edited.offset,edited.offset+edited.length);
                const t=original.toString('utf16le'), at=t.indexOf('{',t.indexOf('client'))+1;
                assert(at>0 && b.length>original.length);
                assert(original.subarray(0,at*2).equals(b.subarray(0,at*2)));
                assert(original.subarray(at*2).equals(b.subarray(b.length-original.length+at*2)));
                const insert=b.subarray(at*2,b.length-original.length+at*2).toString('utf16le');
                assert.equal(insert.match(/CreateCameraRotationNode\(/g)?.length,1);
                assert.equal(insert.match(/CreateCameraZoomNode\(/g)?.length,1);
                assert.match(insert,/on_area_load_complete[\s\S]*if\( game_object == GetLocalPlayer\(\) \)[\s\S]*0\.20, poe2tpc_zoom/);
                assert.equal(insert.match(/\{/g).length,insert.match(/\}/g).length);
            }else{
                assert.equal(edited.group,ref.group);
                assert.match(p.stdout,/Camera: original/);
            }
        }
        for(const s of sample){
            const e=after.records.get(s.id);assert(e,s.name);
            if(after.names[e.group]!=='Poe2TpcSkies.bundle.bin'){rows[s.name]={original:true};continue;}
            const body=contents.subarray(e.offset,e.offset+e.length),env=jsonAsset(body);
            rows[s.name]={hash:digest(body),far:env.camera?.far_plane,sky:env.area?.player_environment_ao??'',fogAlpha:env.screenspace_fog?.ssf_color_alpha};
            if(fog){assert.equal(env.fog.exp_fog_is_enabled,false);assert.equal(env.fog.linear_fog_is_enabled,false);assert.equal(env.screenspace_fog.ssf_color_alpha,0);}
        }
        assert.equal(rows[red.name].far,distance || 3400);
        assert.equal(rows[expedition.name].far,distance || 5500);
        for(const [suffix,theme,far] of releaseCases){
            const s=sceneEnding(suffix),row=rows[s.name];
            assert.equal(s.sky,theme,suffix);
            if(row.original){
                assert(!fog && (!theme || mode==='missing-sky-material') && (!far || far>=distance),suffix);
                continue;
            }
            assert.equal(row.far,far===null?undefined:Math.max(far,distance),suffix);
            const assigned=!!theme && mode!=='missing-sky-material';
            assert.equal(row.sky.includes('poe2tpc'),assigned,suffix);
            if(assigned)assert(row.sky.includes(theme),suffix);
        }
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
        assert.match(p.stdout,/Local map definitions absent: 0\./);
        if(mode!=='missing-sky-material'){
            const expected=catalog.scenes.filter(s=>s.sky).length;
            assert(p.stdout.includes('Area skies: '+expected+' environments.'),p.stdout);
            if(!fog)assert(!p.stdout.includes('Scenery note:'),p.stdout);
        }
        if(mode==='standard') assert(rows[house.name].sky.includes('alpine') && !rows[interior.name].sky?.includes('poe2tpc'));
        if(mode==='reordered')assert.deepEqual(rows,table[0].rows);
        if(fog)assert.equal(rows[menu.name].fogAlpha,0);
        table.push({mode,inputSha256:digest(input),rows,log:p.stdout.trim()});console.log(mode,p.stdout.split(/\r?\n/)[0]);
        for(const name of [inputPath,outIndex,outBundle])fs.unlinkSync(name);
    }
    assert.notEqual(table[0].inputSha256,table[1].inputSha256);
    for(const mode of ['invalid-unrelated-row','changed-camera','changed-cursor']){
        const raw=Buffer.from(pristine), first=before.firstFile;
        let expected;
        if(mode==='invalid-unrelated-row'){
            let at=first;
            while(wanted.has(raw.readBigUInt64BE(at)))at+=20;
            assert(at<first+before.filesLength);
            raw.writeUInt32LE(before.names.length,at+8);
            expected=/asset range is outside/;
        }else{
            // Substitute another valid archive entry in the disposable index
            // so the identity check sees different input with a legal range.
            const key=mode==='changed-camera'?catalog.camera.id:cursors.keys().next().value;
            const src=first+redRef.row+8, to=first+before.records.get(key).row+8;
            raw.copy(raw,to,src,src+12);
            expected=mode==='changed-camera'?/character template differs/:/Default cursor differs/;
        }
        const input=path.join(scratch,'_.index.bin'), idx=path.join(scratch,'bad.index'), bundle=path.join(scratch,'bad.bundle');
        const bytes=store(raw);
        fs.writeFileSync(input,bytes,{flag:'wx'});
        const test=spawnSync(helper,['view',scratch,recipeDir,idx,bundle,'0','0','0','22','0','65','0','orbit-reticle'],{encoding:'utf8'});
        assert.equal(test.status,1,test.stderr);assert.match(test.stderr,expected);
        assert(!fs.existsSync(idx)&&!fs.existsSync(bundle));
        assert.equal(digest(fs.readFileSync(input)),digest(bytes));
        table.push({mode,log:test.stderr.trim()});console.log(mode,'rejected');
        fs.unlinkSync(input);
    }
    {
        const input=path.join(scratch,'_.index.bin'), idx=path.join(scratch,'view.index'), bundle=path.join(scratch,'view.bundle');
        fs.writeFileSync(input,stock,{flag:'wx'});
        const args=['view',scratch,scratch,idx,bundle,'0','0','0','20','90','45','0'];
        for(const [mode,recipe,expected] of [
            ['wrong-template',{...catalog,camera:{...catalog.camera,sha256:'0'.repeat(64)}},/character template differs/],
            ['wrong-version',{...catalog,version:'0.5.5h'},/Steam 1\.0\.0 scene catalog/],
            ['no-camera',{...catalog,camera:null},/Missing camera recipe/]
        ]){
            fs.writeFileSync(path.join(scratch,filename),JSON.stringify(recipe));
            const p=spawnSync(helper,args,{encoding:'utf8'});
            assert.equal(p.status,1,p.stderr);assert.match(p.stderr,expected);
            assert(!fs.existsSync(idx)&&!fs.existsSync(bundle));
            table.push({mode,log:p.stderr.trim()});console.log(mode,'rejected');
        }
        fs.writeFileSync(path.join(scratch,filename),JSON.stringify(catalog));
        const p=spawnSync(helper,args,{encoding:'utf8'});
        assert.equal(p.status,0,p.stderr);
        const after=directory(parse(fs.readFileSync(idx)));
        const edits=[...after.records].filter(([,r])=>after.names[r.group]==='Poe2TpcSkies.bundle.bin');
        assert.deepEqual(edits.map(([id])=>id),[catalog.camera.id]);
        assert.equal(parse(fs.readFileSync(bundle)).length,edits[0][1].length);
        assert.equal(digest(fs.readFileSync(input)),digest(stock));
        assert.match(p.stdout,/Map records written: 0\./);
        table.push({mode:'camera-only',log:p.stdout.trim()});console.log('camera-only',p.stdout.split(/\r?\n/)[0]);
        fs.unlinkSync(idx);fs.unlinkSync(bundle);
        const orbit=spawnSync(helper,[...args,'orbit'],{encoding:'utf8'});
        assert.equal(orbit.status,0,orbit.stderr);
        assert.match(orbit.stdout,/Camera: WASD mouse orbit\./);
        const orbitIndex=directory(parse(fs.readFileSync(idx)));
        const changes=[...orbitIndex.records].filter(([,r])=>orbitIndex.names[r.group]==='Poe2TpcSkies.bundle.bin');
        assert.deepEqual(changes.map(([id])=>id),[catalog.camera.id]);
        const payload=parse(fs.readFileSync(bundle));
        assert.equal(payload.length,changes[0][1].length);
        const text=payload.toString(payload[0]===255||payload[1]===0?'utf16le':'utf8');
        assert.match(text,/on_area_load_complete[\s\S]*game_object == GetLocalPlayer\(\)[\s\S]*this\.poe2tpc_ready = true/);
        assert.match(text,/CreateCameraZoomNode\( 4117\.25, 4171\.75, 0\.45, tpczoom \)/);
        assert.match(text,/CreateCameraLookAtNode\( 4127\.25, 4181\.75, 90, 90, 0, tpcaxis \)/);
        assert.match(text,/CreateCameraPanNode\( 4137\.25, 4191\.75, 0\.01, tpcpan, 0\.0, false \)/);
        assert.match(text,/CreateCameraRotationNode\( 4147\.25, 4201\.75, [\d., -]+, tpctilt \)/);
        assert.equal(text.match(/CreateCameraLookAtNode\(/g)?.length,1);
        assert.equal(text.match(/CreateCameraPanNode\(/g)?.length,1);
        assert.doesNotMatch(text,/on_movement_stop|(?:Get|Set)Orientation\(|GetAnimatedBearing|Poe2TpcAim|Log\(|Delay\(|DodgeRoll/);
        assert.equal(text.match(/CreateCameraRotationNode\(/g)?.length,1);
        assert.equal(text.match(/CreateCameraZoomNode\(/g)?.length,1);
        assert.equal(digest(fs.readFileSync(input)),digest(stock));
        table.push({mode:'orbit-only',log:orbit.stdout.trim()});console.log('orbit-only',orbit.stdout.split(/\r?\n/)[0]);
        fs.unlinkSync(idx);fs.unlinkSync(bundle);
        const sight=spawnSync(helper,[...args,'orbit-reticle'],{encoding:'utf8'});
        assert.equal(sight.status,0,sight.stderr);
        assert.match(sight.stdout,/Pointer: steady reticle/);
        const sightIndex=directory(parse(fs.readFileSync(idx))), data=parse(fs.readFileSync(bundle));
        const replaced=[...sightIndex.records].filter(([,r])=>sightIndex.names[r.group]==='Poe2TpcSkies.bundle.bin');
        assert.deepEqual(replaced.map(([id])=>id).sort(),[catalog.camera.id,...cursors.keys()].sort());
        assert.equal(replaced.reduce((n,[,r])=>n+r.length,0),data.length);
        for(const [id,r] of replaced){
            const b=data.subarray(r.offset,r.offset+r.length);
            if(id===catalog.camera.id) { assert(b.equals(payload));continue; }
            assert.equal(b.toString('ascii',0,2),'BM');
            assert.equal(b.readUInt32LE(2),b.length);
            assert.equal(b.readUInt32LE(10),138);
            assert.equal(b.readUInt16LE(28),32);
            const [w,h]=cursors.get(id);
            assert.deepEqual([b.readUInt32LE(18),b.readUInt32LE(22)],[w,h]);
            assert.equal(b.length,138+w*h*4);
            let visible=0;
            for(let at=141;at<b.length;at+=4) if(b[at])visible++;
            assert(visible>0 && visible<w*h/20);
        }
        assert.equal(digest(fs.readFileSync(input)),digest(stock));
        table.push({mode:'orbit-reticle',log:sight.stdout.trim()});console.log('orbit-reticle',replaced.length+' overlay entries');
        if(launcherTests) {
            const fixture=path.join(scratch,'session'),archives=path.join(fixture,'Bundles2');
            const release=path.join(fixture,'release'),bin=path.join(release,'bin'),sky=path.join(release,'skies');
            for(const dir of [archives,bin,sky])fs.mkdirSync(dir,{recursive:true});
            fs.writeFileSync(path.join(fixture,'fixture-only.flag'),'test');
            for(const i of new Set([...before.records.values()].map(r=>r.group))){
                const rel=before.names[i],dest=path.join(archives,rel);
                fs.mkdirSync(path.dirname(dest),{recursive:true});
                shareArchive(path.join(scratch,rel),dest);
            }
            const localIndex=path.join(archives,'_.index.bin');
            fs.writeFileSync(localIndex,stock,{flag:'wx'});
            fs.copyFileSync(helper,path.join(bin,'poe2-scenery.exe'));
            for(const file of [filename,'scene-art.bin'])fs.copyFileSync(path.join(recipeDir,file),path.join(sky,file));
            const files=fs.readdirSync(archives);
            const t=spawnSync(launcherTests,[fixture,release],{encoding:'utf8'});
            assert.equal(t.status,0,t.stderr+' '+t.stdout);
            assert.deepEqual(fs.readdirSync(archives),files);
            assert.equal(digest(fs.readFileSync(localIndex)),digest(stock));
            table.push({mode:'launcher-session',log:t.stdout.trim()});console.log('launcher-session',t.stdout.trim());
        }
    }
    assert.equal(digest(fs.readFileSync(stockIndex)),digest(stock));
    fs.writeFileSync(reportFile,JSON.stringify(table,null,2));
}finally{
    if(path.dirname(scratch)!==path.resolve(scratchBase)||!path.basename(scratch).startsWith('poe2-scene-qa-'))throw Error('Unexpected fixture location');
    fs.rmSync(scratch,{recursive:true,force:true});
}
