import { readFileSync, existsSync } from 'node:fs';
import assert from 'node:assert/strict';
import vm from 'node:vm';

const read = p => readFileSync(new URL('../' + p, import.meta.url));
const html = read('新手指南.html').toString();
const nodes = Object.fromEntries([...html.matchAll(/ id="([^"]+)"/g)].map(m => [m[1], {}]));
const context = { crypto, document: { getElementById: id => nodes[id] } };
vm.runInNewContext(html.split('<script>')[1].split('</script>')[0], context);

// 1. State routing for stock 4.00 / already-installed / incompatible
nodes.bodyState.onchange({ target: { value: 'stock400' } });
assert.equal(nodes.install.hidden, false);
assert.equal(nodes.card.hidden, false);

nodes.bodyState.onchange({ target: { value: 'installed' } });
assert.equal(nodes.install.hidden, true);
assert.equal(nodes.card.hidden, false);

for (const value of ['other', '']) {
  nodes.bodyState.onchange({ target: { value } });
  assert.equal(nodes.install.hidden, true);
  assert.equal(nodes.card.hidden, true);
}

// 2. HUD 5-stop cycle and long-press toggle
function checkHud(ms) {
  assert.equal(nodes.hud.src, 'images/precap-' + ms + '.svg');
  assert.ok(existsSync(new URL('../' + nodes.hud.src, import.meta.url)));
}
nodes.reset.onclick();
checkHud(500);
for (const ms of [700, 1000, 100, 300, 500]) {
  nodes.short.onclick();
  checkHud(ms);
}
nodes.long.onclick();
checkHud(0);
nodes.short.onclick();
checkHud(0);
nodes.long.onclick();
checkHud(500);

// 3. Browser Web Crypto SHA-256 verification (positive + 6 negative cases)
const makeFile = name => new File([read('card-files/' + name)], name);
const so = makeFile('A1PLUGIN.SO');
const sha = makeFile('A1PLUGIN.SHA');
assert.match(await context.inspect([sha, so]), /^通过/);

const badSets = [
  [],
  [so],
  [so, sha, new File([], 'A1PLUGIN.OFF')],
  [so, sha, new File([], 'PRECAP.OFF')],
  [new File([new Uint8Array(45208)], so.name), sha],
  [so, new File([new Uint8Array(65)], sha.name)],
  [so, new File([], sha.name)],
];
for (const bad of badSets) {
  assert.doesNotMatch(await context.inspect(bad), /^通过/);
}

console.log('PASS: stock-4.00 state routing, HUD 5-stop cycle, Web Crypto valid + 7 negative cases');
