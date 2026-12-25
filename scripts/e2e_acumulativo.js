// Prueba end-to-end acumulativa: cada ingest carga el corpus previo y guarda.
const { spawnSync } = require('child_process');
const fs = require('fs');

const projects = [
  ['barber-shop-3de070', 'D:/SandBox Aether/projects/barber-shop-3de070'],
  ['la-cubana-6a413c', 'D:/SandBox Aether/projects/la-cubana-6a413c'],
  ['generador-de-imagenes-8fb567', 'D:/SandBox Aether/projects/generador-de-imagenes-8fb567'],
  ['nexus-315ca3', 'D:/SandBox Aether/projects/nexus-315ca3'],
];

const cli = './build/nexus_cli.exe';
const corpus = 'corpus.txt';

function run(args) {
  const r = spawnSync(cli, args, { encoding: 'utf8', maxBuffer: 256 * 1024 * 1024 });
  if (r.error) throw r.error;
  return r;
}

if (fs.existsSync(corpus)) fs.unlinkSync(corpus);

console.log('=== FASE 1: ingesta acumulativa ===');
projects.forEach(([name, root], i) => {
  const args = ['ingest', name, root];
  if (i > 0) args.push('--load', corpus);
  args.push('--save', corpus);
  const r = run(args);
  process.stdout.write(r.stdout || '');
  if (r.stderr && r.stderr.trim()) process.stderr.write(r.stderr);
});

console.log('\n=== FASE 2: domain --load ===');
const d = run(['domain', '--load', corpus]);
process.stdout.write(d.stdout || '');

console.log('\n=== FASE 3: patterns tsx --load ===');
const p = run(['patterns', '--load', corpus, 'tsx']);
const plines = (p.stdout || '').split('\n').filter(Boolean);
console.log(plines.slice(0, 20).join('\n'));
console.log(`... (${plines.length} líneas)`);

console.log('\n=== FASE 4: generate --load tsx ===');
const g = run(['generate', '--load', corpus, 'tsx', 'crear componente contador']);
process.stdout.write(g.stdout || '');
if (g.stderr && g.stderr.trim()) process.stderr.write(g.stderr);
console.log('exit:', g.status);
