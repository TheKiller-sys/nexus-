// Prueba end-to-end con persistencia: ingesta + save, luego load + generate.
const { spawnSync } = require('child_process');

const projects = [
  ['barber-shop-3de070', 'D:/SandBox Aether/projects/barber-shop-3de070'],
  ['la-cubana-6a413c', 'D:/SandBox Aether/projects/la-cubana-6a413c'],
  ['generador-de-imagenes-8fb567', 'D:/SandBox Aether/projects/generador-de-imagenes-8fb567'],
  ['nexus-315ca3', 'D:/SandBox Aether/projects/nexus-315ca3'],
];

const cli = './build/nexus_cli.exe';
const corpusFile = 'corpus.txt';

function run(args) {
  const r = spawnSync(cli, args, { encoding: 'utf8', maxBuffer: 256 * 1024 * 1024 });
  if (r.error) throw r.error;
  return r;
}

console.log('=== FASE 1: ingesta con --save ===');
let total = 0;
projects.forEach(([name, root], i) => {
  const last = i === projects.length - 1;
  const args = ['ingest', name, root];
  if (last) args.push('--save', corpusFile);
  const r = run(args);
  process.stdout.write(r.stdout || '');
  if (r.stderr && r.stderr.trim()) process.stderr.write(r.stderr);
  const m = (r.stdout || '').match(/patrones:\s+(\d+)/);
  if (m) total += Number(m[1]);
});
console.log(`\ntotal en esta sesión: ${total} patrones`);

console.log('\n=== FASE 2: domain --load (sesión nueva) ===');
const d = run(['domain', '--load', corpusFile]);
process.stdout.write(d.stdout || '');
if (d.stderr && d.stderr.trim()) process.stderr.write(d.stderr);

console.log('\n=== FASE 3: patterns --load ===');
const p = run(['patterns', '--load', corpusFile]);
const plines = (p.stdout || '').split('\n').filter(Boolean);
console.log(plines.slice(0, 12).join('\n'));
console.log(`... (${plines.length} líneas)`);

console.log('\n=== FASE 4: generate --load tsx ===');
const g = run(['generate', '--load', corpusFile, 'tsx', 'crear componente contador']);
process.stdout.write(g.stdout || '');
if (g.stderr && g.stderr.trim()) process.stderr.write(g.stderr);
console.log('exit:', g.status);
