#!/usr/bin/env node
// Fails loudly unless the `bun` that npm scripts will run is a working bun.
//
// npm puts node_modules/.bin first on PATH. If the `bun` devDependency was
// installed without its postinstall (e.g. --ignore-scripts), that entry is a
// 0-byte placeholder that prints nothing and exits 0, so every `bun run ...`
// step would silently "pass" without doing anything.
'use strict';
const { spawnSync } = require('child_process');

const r = spawnSync('bun', ['--version'], { encoding: 'utf8' });
const version = (r.stdout || '').trim();

if (r.error || r.status !== 0 || !/^\d+\.\d+\.\d+/.test(version)) {
  const why = r.error
    ? r.error.code === 'ENOENT' ? 'bun was not found on PATH' : String(r.error)
    : `\`bun --version\` exited ${r.status} and printed ${JSON.stringify(version)}`;
  console.error(`checkBun: no working bun (${why}).`);
  console.error('If node_modules/.bin/bun is the empty placeholder from the `bun` npm package,');
  console.error('its postinstall was skipped; repair it with:  npm rebuild bun');
  process.exit(1);
}
