// Prueba aislada del extractor TSX sobre un archivo real del barbershop.
const fs = require('fs');
const path = 'D:/SandBox Aether/projects/barber-shop-3de070/app/page.tsx';
const src = fs.readFileSync(path, 'utf8');
console.log('=== primeras 15 lineas de', path, '===');
console.log(src.split('\n').slice(0, 15).map((l, i) => `${i + 1}: ${l}`).join('\n'));
console.log('\n=== lineas que empiezan con export/use client ===');
src.split('\n').forEach((l, i) => {
  const t = l.trim();
  if (t.startsWith('export') || t.startsWith("'use client'") || t.startsWith('"use client"')) {
    console.log(`${i + 1}: ${t.slice(0, 80)}`);
  }
});
