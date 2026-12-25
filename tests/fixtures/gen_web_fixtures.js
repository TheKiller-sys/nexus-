// Regenerates the fixture files used by tests/test_web_extract.cpp.
//   node tests/fixtures/gen_web_fixtures.js
// Writes: simple.pdf, flate.pdf, cmap.pdf and zlib_sample.bin next to this file.
'use strict';

const fs = require('fs');
const path = require('path');
const zlib = require('zlib');

const dir = __dirname;

function build(objects) {
  let out = '%PDF-1.4\n';
  objects.forEach((body, i) => {
    out += `${i + 1} 0 obj\n${body}\nendobj\n`;
  });
  return out + 'trailer\n<< /Root 1 0 R >>\n%%EOF\n';
}

function streamObject(data, extraDict) {
  return `<< /Length ${Buffer.byteLength(data, 'binary')}${extraDict || ''} >>\nstream\n${data}\nendstream`;
}

const catalog = '<< /Type /Catalog /Pages 2 0 R >>';
const pages = '<< /Type /Pages /Kids [3 0 R] /Count 1 >>';
const page = '<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Contents 4 0 R /Resources << /Font << /F1 5 0 R >> >> >>';
const helvetica = '<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>';

// 1) Plain, uncompressed content stream.
const plainContent = 'BT /F1 12 Tf 72 720 Td (Hola mundo desde Nexus.) Tj ET';
fs.writeFileSync(path.join(dir, 'simple.pdf'),
  build([catalog, pages, page, streamObject(plainContent), helvetica]), 'binary');

// 2) FlateDecode content stream with two lines.
const twoLines = 'BT /F1 12 Tf 72 720 Td (Primera linea del documento.) Tj ' +
                 '0 -18 Td (Segunda linea del documento.) Tj ET';
const deflated = zlib.deflateSync(Buffer.from(twoLines, 'binary'));
fs.writeFileSync(path.join(dir, 'flate.pdf'),
  build([catalog, pages, page,
    streamObject(deflated.toString('binary'), ' /Filter /FlateDecode'),
    helvetica]), 'binary');

// 3) Composite font with a ToUnicode CMap (Identity-H, 2-byte codes).
const cmap = [
  '/CIDInit /ProcSet findresource begin',
  '12 dict begin',
  'begincmap',
  '1 begincodespacerange',
  '<0000> <FFFF>',
  'endcodespacerange',
  '2 beginbfchar',
  '<0001> <004E>',
  '<0002> <0058>',
  'endbfchar',
  '1 beginbfrange',
  '<0003> <0005> <0061>',
  'endbfrange',
  'endcmap',
  'end',
  'end'
].join('\n');
const type0Font = '<< /Type /Font /Subtype /Type0 /BaseFont /ABCDEF+Arial /Encoding /Identity-H /ToUnicode 6 0 R >>';
const cmapContent = 'BT /F1 12 Tf 72 720 Td <000100020003000400050003> Tj ET';
fs.writeFileSync(path.join(dir, 'cmap.pdf'),
  build([catalog, pages, page,
    streamObject(cmapContent),
    type0Font,
    streamObject(cmap)]), 'binary');

// 4) Raw zlib stream for the inflate unit test.
const sample = 'El sustrato neuronal aprende del texto que lee.\n'.repeat(12);
const compressed = zlib.deflateSync(Buffer.from(sample, 'utf8'));
fs.writeFileSync(path.join(dir, 'zlib_sample.bin'), compressed);
fs.writeFileSync(path.join(dir, 'zlib_sample.txt'), sample, 'utf8');

console.log('fixtures written in', dir);
