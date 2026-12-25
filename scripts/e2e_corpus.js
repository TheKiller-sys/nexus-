// Prueba end-to-end del corpus: ingiere los 4 proyectos en una sesión,
// guarda el estado, y en otra sesión carga y genera código.
const { spawnSync } = require('child_process');
const fs = require('fs');

const projects = [
  ['barber-shop-3de070', 'D:/SandBox Aether/projects/barber-shop-3de070'],
  ['la-cubana-6a413c', 'D:/SandBox Aether/projects/la-cubana-6a413c'],
  ['generador-de-imagenes-8fb567', 'D:/SandBox Aether/projects/generador-de-imagenes-8fb567'],
  ['nexus-315ca3', 'D:/SandBox Aether/projects/nexus-315ca3'],
];

const cli = './build/nexus_cli.exe';

function run(args, input) {
  const r = spawnSync(cli, args, {
    encoding: 'utf8',
    maxBuffer: 128 * 1024 * 1024,
    input,
  });
  if (r.error) throw r.error;
  return r;
}

// 1) Ingerir los 4 proyectos y guardar.
console.log('=== FASE 1: ingesta ===');
let totalPatterns = 0;
let totalErrors = 0;
for (const [name, root] of projects) {
  const r = run(['ingest', name, root]);
  process.stdout.write(r.stdout || '');
  if (r.stderr && r.stderr.trim()) process.stderr.write(r.stderr);
  const m = (r.stdout || '').match(/patrones:\s+(\d+)/);
  if (m) totalPatterns += Number(m[1]);
  const e = (r.stdout || '').match(/errores:\s+(\d+)/);
  if (e) totalErrors += Number(e[1]);
}
console.log(`\ntotal extraído en esta sesión: ${totalPatterns} patrones, ${totalErrors} errores`);

// 2) El CLI no persiste el corpus entre invocaciones todavía. Verificamos
//    qué pasa al pedir 'domain' en una sesión nueva.
console.log('\n=== FASE 2: domain en sesión nueva ===');
const d = run(['domain']);
process.stdout.write(d.stdout || '');

// 3) Generar con el corpus vacío: debe fallar limpiamente, no crashear.
console.log('\n=== FASE 3: generate sin corpus ===');
const g = run(['generate', 'tsx', 'crear componente contador']);
process.stdout.write(g.stdout || '');
if (g.stderr && g.stderr.trim()) process.stderr.write(g.stderr);
console.log('exit:', g.status);

// 4) Ontología: learning path y gaps funcionan sin corpus.
console.log('\n=== FASE 4: ontología ===');
const lp = run(['learn-path', 'polimorfismo']);
process.stdout.write(lp.stdout || '');
const lg = run(['learn-gaps', 'polimorfismo']);
process.stdout.write(lg.stdout || '');
