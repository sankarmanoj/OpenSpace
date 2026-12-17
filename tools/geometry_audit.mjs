#!/usr/bin/env node
// Geometry winding/normal regression audit. The geometry primitives are now
// implemented in C++; this harness compiles and runs the native C++ audit so
// the existing `node tools/geometry_audit.mjs` command keeps working.
import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const cxx = process.env.CXX || 'c++';
const out = path.join(fs.mkdtempSync(path.join(os.tmpdir(), 'pookoo-geometry-')), 'geometry_audit');
try {
  execFileSync(cxx, [
    '-std=c++20', '-O2',
    `-I${path.join(root, 'pookoo-cpp', 'include')}`,
    path.join(root, 'pookoo-cpp', 'src', 'geometry.cpp'),
    path.join(root, 'pookoo-cpp', 'tests', 'geometry_audit.cpp'),
    '-o', out,
  ], { stdio: ['ignore', 'inherit', 'inherit'] });
  execFileSync(out, { stdio: 'inherit' });
} catch (err) {
  process.exitCode = err.status ?? 1;
} finally {
  fs.rmSync(path.dirname(out), { recursive: true, force: true });
}
