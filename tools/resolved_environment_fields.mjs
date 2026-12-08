// Discover actual .env records inside the local LibGGPK3 override. Never scan unrelated
// bytes in a mixed archive. Entries are exact-byte/hash pinned like the stock terrain rows.
import fs from 'node:fs';
import path from 'node:path';
import {createHash} from 'node:crypto';
import {fileURLToPath} from 'node:url';
import {readIndexBundle,decompressSliceInBundle,decompressedBundleSize,getFileInfo} from './node_modules/pathofexile-dat/dist/bundles.js';
const here=path.dirname(fileURLToPath(import.meta.url));
export function resolvedEnvironmentRows(root){
 const index=path.join(root,'_.index.bin'); const original=index+'.poe2tpc-sky-original';
 const packed=fs.readFileSync(fs.existsSync(original)?original:index); const raw=Buffer.alloc(decompressedBundleSize(packed));decompressSliceInBundle(packed,0,raw);
 const {bundlesInfo,filesInfo}=readIndexBundle(raw);const groups=new Map();
 const inventory=JSON.parse(fs.readFileSync(path.join(here,'sky-inventory/sky-weathers.json'),'utf8'));
 for(const [name] of inventory){
  const info=getFileInfo(name,bundlesInfo,filesInfo);
  if(!info || !/^LibGGPK3\/\d+\.bundle\.bin$/i.test(info.bundle))continue;
  let group=groups.get(info.bundle);
  if(!group){const p=path.join(root,info.bundle),backup=p+'.poe2tpc-terrain-original';const file=fs.readFileSync(fs.existsSync(backup)?backup:p);group={file,slots:new Map(),lowest:Infinity};groups.set(info.bundle,group);}
  const bytes=Buffer.alloc(info.size);decompressSliceInBundle(group.file,info.offset,bytes);
  const wide=bytes[0]===255||bytes[1]===0, enc=wide?'utf16le':'utf8', text=bytes.toString(enc);const obj=JSON.parse(text.replace(/^\uFEFF/,''));
  if(!obj.camera)continue;
  const camera=/"camera"\s*:\s*\{([^{}]*)\}/.exec(text);if(!camera)throw Error('Unexpected camera object: '+name);
  for(const m of camera[1].matchAll(/"(far_plane(?:_zoomed)?)"\s*:([ \t]*\d+(?:\.\d+)?)(?=\s*[,} ]|\s*$)/g)){
   const val=Number(m[2]);if(val!==obj.camera[m[1]]||val<=0)throw Error('Invalid camera distance: '+name); if(m[2].length<5||m[2].length>64||val>=19800)continue;
   const charAt=camera.index+camera[0].indexOf('{')+1+m.index+m[0].length-m[2].length;
   const byteAt=Buffer.byteLength(text.slice(0,charAt),enc);const span=Buffer.from(m[2],enc);if(!bytes.subarray(byteAt,byteAt+span.length).equals(span))throw Error('Field position mismatch');
   const offset=info.offset+byteAt;group.slots.set(offset,`${offset}:${m[2].length}:${wide?2:1}`);group.lowest=Math.min(group.lowest,val);
  }
 }
 return [...groups].filter(([,g])=>g.slots.size).map(([rel,g])=>[rel,createHash('sha256').update(g.file).digest('hex'),String(g.lowest),[...g.slots].sort((a,b)=>a[0]-b[0]).map(([,v])=>v).join(',')]);
}
