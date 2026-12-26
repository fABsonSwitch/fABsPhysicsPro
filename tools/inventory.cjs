const fs = require('node:fs');
const assert = require('node:assert/strict');
const read = f => fs.readFileSync('build/' + f,'utf8').replace(/\r/g,'');
const write = (f, contents) => fs.writeFileSync('reference/' + f, contents + '\n');
const sources = JSON.parse(read('sources.json'));
const packages = new Map();
const register = (jar, entry) => {
    const name = entry.replace(/^mixins\//,'').replaceAll('/','.');
    return ['mixins','client','server'].filter(type=>jar[type].includes(name)).join('+') || 'class';
};
const names = [...new Set([...sources.fabric.classes,...sources.forge.classes])].sort();
const rows = ['Class relative to net/diebuddies\tFabric\tForge'];
for (const entry of names) {
    const name = entry.slice(0,entry.lastIndexOf('/'));
    if (!packages.has(name)) packages.set(name,[0,0]);
    const cells = [entry];
    for (const [i,jar] of [sources.fabric,sources.forge].entries()) {
        if (jar.classes.includes(entry)) {
            packages.get(name)[i]++;
            cells.push(register(jar,entry));
        } else cells.push('-');
    }
    rows.push(cells.join('\t'));
}
write('CLASSES.tsv', rows.join('\n'));
const inventory=['# Java module inventory','',
    'Counts include nested classes and bundled utilities under the mod namespace. See [individual classes](CLASSES.tsv) for loader differences. A mixin registration records its declared side. Compatibility conditions can prevent it from loading.','','| Loader | Classes | Common mixins | Client mixins | Server mixins |','|---|---:|---:|---:|---:|'];
for (const [loader,jar] of Object.entries(sources)) {
    for (const mixin of [...jar.client,...jar.server,...jar.mixins])
        assert.ok(jar.classes.includes('mixins/'+mixin.replaceAll('.','/')), mixin);
    inventory.push('| '+[loader,jar.classes.length,jar.mixins.length,jar.client.length,jar.server.length].join(' | ')+' |');
}
inventory.push('','| Package | Fabric | Forge |','|---|---:|---:|');
for (const [pkg,count] of packages) inventory.push('| '+pkg+' | '+count.join(' | ')+' |');
write('MODULES.md',inventory.join('\n'));

function parse(loader) {
    const units = new Map();
    for (const part of read('settings-'+loader+'.txt').split('Compiled from "').slice(1))
        units.set(part.split('.java"')[0],part);
    const custom = {
        cpuThreads:'max(1, floor(available processors / 4))',
        clothThreads:'max(1, floor(available processors / 8))',
        blockSetting:'FRACTURED, lifetime 4, variance 3, scale 1, default animation',
        mobSetting:'RAGDOLL, lifetime 4, variance 3, default animation',
        customizedGravities:'Per-dimension map, fallback (0, −9.81, 0)',
        customizedBuoyancies:'Per-dimension map, fallback (0, 2, 0)',
        fftOcean:'See FFT settings below',
        spectrumRevision:'Internal revision counter',
    };
    function value(line, name, type) {
        if (name in custom) return custom[name];
        if (/getstatic/.test(line)) return line.match(/Field (?:[^:]+\/)?([^:]+):/)[1];
        const token = line.match(/\b[ifdl]const_(m1|\d+)\b/)?.[1] ??
            line.match(/\b(?:bi|si)push\s+(-?\d+)/)?.[1] ??
            line.match(/\/\/ (?:double|float|int|long) (-?[0-9.E+-]+)/)?.[1];
        if (token == null) throw Error(name + ' ← ' + line);
        if (type==='Z') return token==='1';
        return token==='m1' ? -1 : Number(token);
    }
    const results = {};
    for (const key of ['ConfigClient','ConfigServer','FftOceanSettings']) {
        const text = units.get(key);
        const fields = {};
        const reset = {};
        const isFft = key==='FftOceanSettings';
        const lines = text.split('\n');
        let source = '';
        for (let i=0; i<lines.length; i++) {
            const line = lines[i];
            if (/^  \S/.test(line)) source = line.trim();
            const ref = line.match(/put(?:field|static)\s+#\d+\s+\/\/ Field ([\w$]+):(\S+)/);
            if (!ref) continue;
            const [,name,type] = ref;
            if (/^(?:stored|verificationCode)/.test(name)) continue;
            if (isFft && source==='public void reset();') fields[name]=value(lines[i-1],name,type);
            else if (!isFft && source==='static {};' && !(name in fields)) fields[name]=value(lines[i-1],name,type);
            else if (key==='ConfigClient' && /^public static void reset\w+Settings/.test(source))
                reset[name]=value(lines[i-1],name,type);
        }
        for (const line of lines) {
            const match = line.match(/^  public (static )?(?:volatile )?(boolean|float|int|byte|double) (\w+);$/);
            if (!match || !!match[1]===isFft || match[3].startsWith('stored')) continue;
            const [, ,type, name] = match;
            if (!(name in fields)) {
                assert.ok(['quickSetupNormalComplete','quickSetupProComplete','spectrumRevision'].includes(name),name);
                fields[name]=type==='boolean'?false:custom[name];
            }
        }
        results[key]={fields, reset};
    }
    const constants = [...units.get('ConfigClient').matchAll(/public static final int (\w+) = (\d+);/g)];
    results.codes=Object.fromEntries(constants.map(m=>[m[1],Number(m[2])]));
    results.files={};
    for (const [key,unit] of units) if (key.startsWith('Config')) {
        results.files[key] = [...unit.matchAll(/private static final java.lang.String \w+ = "([^"]+\.json)";/g)].map(m=>m[1]);
    }
    assert.match(units.get('DynamicsWorld'),/float -9\.81f/);
    assert.match(units.get('ConfigClient'),/BlockPhysicsType\.FRACTURED/);
    assert.match(units.get('ConfigClient'),/MobPhysicsType\.RAGDOLL/);
    assert.match(units.get('ConfigAnimations'),/CurveType\.Linear/);
    for (const cls of ['ConfigSnow','ConfigVines','ConfigBlocks','ConfigMobs']) {
        const ids=[...units.get(cls).matchAll(/(?:Blocks|EntityType)\.([A-Z_]+):/g)].map(m=>m[1]);
        results[cls]=[...new Set(ids)].sort();
    }
    return results;
}
const data = parse('fabric');
assert.deepEqual(data, parse('forge'));
const lines=['# Physics Pro v190b for Java 26.4','',
    'Fabric and Forge agree on the entries below. Values come from class initializers before user files or quick setup, and the FFT constructor reset. A blank reset column means no differing reset value was found. Internal toggle backups and account-related fields are excluded.','',
    'The default animation uses the linear curve and 0.5. The active snow block set is '+data.ConfigSnow.join(', ')+'.',''];
for (const key of ['ConfigClient','ConfigServer','FftOceanSettings']) {
    const {fields,reset}=data[key];
    lines.push('## '+key+' ('+Object.keys(fields).length+')','','| Field | Initial value | Different reset value |','|---|---|---|');
    for (const [name,initial] of Object.entries(fields)) {
        const changed=name in reset && reset[name] !== initial ? reset[name] : '';
        lines.push('| '+name+' | '+initial+' | '+changed+' |');
    }
    lines.push('');
}
lines.push('## Named constants','','| Name | Value |','|---|---|');
for (const [name,code] of Object.entries(data.codes)) lines.push('| '+name+' | '+code+' |');
lines.push('','## Configuration files','','| Class | File under config/physicsmod |','|---|---|');
for (const [name,paths] of Object.entries(data.files)) lines.push('| '+name+' | '+paths.join(', ')+' |');
for (const cls of ['ConfigBlocks','ConfigMobs','ConfigVines']) {
    lines.push('','## '+cls+' registry references','',data[cls].join(', ') || 'Registry entries are resolved dynamically.');
}
lines.push('','These registry references do not establish every per-object override. Cloth assignments, customized animations, dynamic associations and generated profile settings need separate runtime comparison.');
write('DEFAULTS.md',lines.join('\n'));
write('defaults.json',JSON.stringify(data,null,2));
console.log('Compared '+names.length+' class names and '+Object.keys(data.ConfigClient.fields).length+' client defaults.');
