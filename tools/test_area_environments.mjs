import test from 'node:test';
import assert from 'node:assert/strict';
import {areaTables, areaVersion, atlasLandscape, readAreaEnvironments} from './area_environments.mjs';

const old=[736,117,241,160,72], current=[736,117,249,164,72];

test('Only complete known layouts are accepted',()=>{
    assert.throws(()=>areaVersion(old),/Unknown area schema/);
    assert.equal(areaVersion(current),'1.0.0');
    for(const row of [[736,117,241,164,72],[736,117,249,160,72],current.slice(0,-1),[...old,0]]){
        assert.throws(()=>areaVersion(row),/Unknown area schema/);
    }
    for(const [i] of current.entries()){
        const row=[...current]; row[i]++;
        assert.throws(()=>areaVersion(row),/Unknown area schema/);
    }
});

function fixture(layout, alter=()=>{}) {
    const tables=[
        {0:['MapMesa','Hub'],8:['Mesa','Hub'],440:[0,null]},
        {8:['Metadata\\EnvironmentSettings\\Mesa.env'],16:[['metadata/ENVIRONMENTSETTINGS/mesa-night.env','ignored.txt']]},
        {0:[0,null]},
        {0:['Desert','Mountain']},
        {0:[0,1],20:[[0,1],[]]}
    ];
    alter(tables);
    let reads=0;
    const load=async name=>{
        assert.equal(name,'dat.js');
        return {
            readDatFile(file,bytes) {
                const i=areaTables.indexOf(file);assert.equal(i,bytes);
                return {rowLength:layout[i], rows:tables[i]};
            },
            readColumn({offset},dat) {
                reads++;
                assert(Reflect.has(dat.rows,offset));
                return dat.rows[offset];
            }
        };
    };
    return {read:()=>readAreaEnvironments(load,name=>({bytes:areaTables.indexOf(name)})),reads:()=>reads};
}

test('An unknown layout fails before the first column is decoded',async()=>{
    const f=fixture([736,117,249,160,72]);
    await assert.rejects(f.read(),/Unknown area schema/);
    assert.equal(f.reads(),0);
});

test('Steam 1.0 tables resolve base areas, variants and Atlas biomes',async()=>{
    const {version,areas}=await fixture(current).read();
    assert.equal(version,areaVersion(current));
    assert.equal(areas.size,2);
    const main=areas.get('metadata/environmentsettings/mesa.env');
    assert.equal(main.isBase,true);
    assert.equal(areas.get('metadata/environmentsettings/mesa-night.env').isBase,false);
    assert.deepEqual([...main.biomes],['Desert','Mountain']);
    assert.equal(atlasLandscape(main),'dreadnought');
});

test('Foreign keys outside the corresponding table cannot silently change a sky',async()=>{
    for(const change of [
        t=>t[0][440][0]=1, t=>t[2][0][0]=-1, t=>t[4][0][0]=2, t=>t[4][20][0][0]=0.5
    ])await assert.rejects(fixture(current,change).read(),/outside the target/);
});
