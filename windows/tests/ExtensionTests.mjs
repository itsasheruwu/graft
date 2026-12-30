import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import { readFileSync, statSync } from 'node:fs';
import { join } from 'node:path';

const root = process.argv[2];
const manifest = JSON.parse(readFileSync(join(root, 'manifest.json'), 'utf8'));
const identity = readFileSync(new URL('../src/ExtensionIdentity.h', import.meta.url), 'utf8');
const id = createHash('sha256').update(Buffer.from(manifest.key, 'base64'))
  .digest('hex').slice(0, 32).replace(/./g, digit => String.fromCharCode(97 + parseInt(digit, 16)));
assert.equal(id, identity.match(/BundledExtensionId\[\] = L"([a-p]{32})"/)?.[1]);
assert.equal(manifest.version, '1.0.4');
assert.ok(manifest.permissions.includes('nativeMessaging'));
assert.ok(manifest.content_scripts.length > 0, 'Use the generated Chrome manifest');
const worker = readFileSync(join(root, manifest.background.service_worker), 'utf8');
assert.ok(worker.includes('com.itsasheruwu.graft'));
const files = [manifest.options_page, manifest.action.default_popup, ...Object.values(manifest.icons),
  ...manifest.content_scripts.flatMap(script => [...(script.js ?? []), ...(script.css ?? [])])];
for (const file of files) assert.ok(statSync(join(root, file)).size > 0, file);
console.log('Verified Graft extension', id, 'and browser entry points.');
