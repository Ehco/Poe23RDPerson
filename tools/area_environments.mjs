// Named columns from poe-tool-dev/dat-schema, checked against Steam 1.0.0. These tables
// join the area's displayed name and Atlas terrain to its local lighting file.
// They are read only while rebuilding the recipe, never during a player launch.
const table = name => 'data/balance/' + name + '.datc64';
export const areaTables = ['worldareas', 'environments', 'endgamemaps', 'endgamemapbiomes',
    'endgamemaplocations'].map(table);

// The two Atlas tables grew together in 1.0. Their leading keys stayed put.
// Match a complete layout before decoding a column, including variable-length arrays.
const layouts = new Map([
    ['736/117/249/164/72', '1.0.0']
]);

export function areaVersion(widths) {
    const version = layouts.get(widths.join('/'));
    if (!version) throw Error('Unknown area schema. Row sizes in bytes: ' +
        areaTables.map((file, i) => file.split('/').at(-1) + '=' + widths[i]).join(', '));
    return version;
}

export async function readAreaEnvironments(load, asset) {
    const {readDatFile, readColumn} = await load('dat.js');
    const string = {string: {}}, foreign = {key: {foreign: true}};
    const tables = new Map(areaTables.map(file => [file, readDatFile(file, asset(file).bytes)]));
    const version = areaVersion([...tables.values()].map(dat => dat.rowLength));
    function columns(name, fields) {
        const dat = tables.get(table(name));
        return fields.map(([offset, type]) => readColumn({offset, type}, dat));
    }
    const [areaIds, areaNames, environments] = columns('worldareas',
        [[0, string], [8, string], [440, foreign]]);
    const [base, variants] = columns('environments',
        [[8, string], [16, {...string, array: true}]]);
    const [world] = columns('endgamemaps', [[0, foreign]]);
    const [biomeIds] = columns('endgamemapbiomes', [[0, string]]);
    const [map, biomes] = columns('endgamemaplocations',
        [[0, foreign], [20, {...foreign, array: true}]]);
    function checkKeys(keys, target, field) {
        for (const key of keys) {
            if (key !== null && (!Number.isInteger(key) || key < 0 || key >= target.length))
                throw Error(field + ' points outside the target table at row ' + key);
        }
    }
    checkKeys(environments, base, 'WorldAreas.Environment');
    checkKeys(world, areaIds, 'EndgameMaps.WorldArea');
    checkKeys(map, world, 'EndgameMapLocations.Map');
    checkKeys(biomes.flat(), biomeIds, 'EndgameMapLocations.Biomes');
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
    return {version, areas: byFile};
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
