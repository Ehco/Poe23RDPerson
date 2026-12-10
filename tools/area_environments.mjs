// Named columns from the community dat-schema for PoE2 0.5.5h. These tables
// join the area's displayed name and Atlas terrain to its local lighting file.
// They are read only while rebuilding the recipe, never during a player launch.
const table = name => 'data/balance/' + name + '.datc64';
export const areaTables = ['worldareas', 'environments', 'endgamemaps', 'endgamemapbiomes',
    'endgamemaplocations'].map(table);

export async function readAreaEnvironments(load, asset) {
    const {readDatFile, readColumn} = await load('dat.js');
    const string = {string: {}}, foreign = {key: {foreign: true}};
    function columns(name, rowSize, fields) {
        const file = table(name);
        const dat = readDatFile(file, asset(file).bytes);
        if (dat.rowLength !== rowSize) throw Error('Update the asset schema for ' + file);
        return fields.map(([offset, type]) => readColumn({offset, type}, dat));
    }
    const [areaIds, areaNames, environments] = columns('worldareas', 736,
        [[0, string], [8, string], [440, foreign]]);
    const [base, variants] = columns('environments', 117,
        [[8, string], [16, {...string, array: true}]]);
    const [world] = columns('endgamemaps', 241, [[0, foreign]]);
    const [biomeIds] = columns('endgamemapbiomes', 160, [[0, string]]);
    const [map, biomes] = columns('endgamemaplocations', 72,
        [[0, foreign], [20, {...foreign, array: true}]]);
    const byArea = new Map();
    for (let i = 0; i < map.length; ++i) {
        const area = world[map[i]];
        if (area == null) continue;
        if (!byArea.has(area)) byArea.set(area, new Set());
        for (const key of biomes[i]) if (biomeIds[key]) byArea.get(area).add(biomeIds[key]);
    }
    const byFile = new Map();
    for (let area = 0; area < areaIds.length; ++area) {
        const env = environments[area];
        if (env == null) continue;
        for (const file of [base[env], ...(variants[env] ?? [])]) {
            if (!file || !file.toLowerCase().endsWith('.env')) continue;
            const key = file.replaceAll('\\', '/').toLowerCase();
            if (!byFile.has(key)) byFile.set(key, {ids: new Set(), names: new Set(), biomes: new Set(), isBase: false});
            const entry = byFile.get(key);
            if (file === base[env]) entry.isBase = true;
            entry.ids.add(areaIds[area]);
            entry.names.add(areaNames[area]);
            for (const biome of byArea.get(area) ?? []) entry.biomes.add(biome);
        }
    }
    return byFile;
}

export function atlasLandscape(area) {
    // A biome describes possible Atlas locations. Indoor maps can spawn in
    // those same locations. Select only landscapes with a visible exterior.
    if (!area || ![...area.ids].some(id =>
        /^Map(?:PrecursorTower(?:Grass|Mountain|Forest|Desert|Swamp)|Mesa|AridPlains|Plantation|Ravine|Bluff|BurialBog|Mire|Port|Terrace|Rockpools|SteamingSprings|OrbalasCrossing|Rustbowl|UniqueCastaway|UniqueLake|UniqueUntaintedParadise)$/.test(id)))
        return '';
    if (area.biomes.has('Water') || area.biomes.has('Ocean') || area.biomes.has('Swamp')) return 'coast';
    if (area.biomes.has('Desert')) return 'dreadnought';
    if (area.biomes.has('Forest') || area.biomes.has('Grass')) return 'red-vale';
    if (area.biomes.has('Mountain')) return 'alpine';
    return '';
}
