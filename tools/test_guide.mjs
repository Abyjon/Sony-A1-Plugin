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

// 2. Native Extension menu QEMU PNGs & V2.50 Pre-Capture C-key / duration toggle
for (const img of ['menu-group-zh.png', 'menu-extension-zh.png', 'menu-duration-zh.png', 'menu-subject-zh.png', 'menu-extension-en.png']) {
  assert.ok(existsSync(new URL('../images/' + img, import.meta.url)));
}
nodes.reset.onclick();
assert.equal(nodes.durSelect.value, '0');
assert.match(nodes.meaning.textContent, /预拍已关闭/);
nodes.toggleC.onclick();
assert.equal(nodes.durSelect.value, '500');
assert.match(nodes.meaning.textContent, /0\.5 秒/);
nodes.durSelect.onchange({ target: { value: '1000' } });
assert.equal(nodes.durSelect.value, '1000');
assert.match(nodes.meaning.textContent, /1\.0 秒/);
nodes.toggleC.onclick();
assert.equal(nodes.durSelect.value, '0');
nodes.toggleC.onclick();
assert.equal(nodes.durSelect.value, '1000');

// 3. Browser Web Crypto SHA-256 verification (positive + 7 negative cases)
const makeFile = name => new File([read('card-files/' + name)], name);
const so = makeFile('A1PLUGIN.SO');
const sha = makeFile('A1PLUGIN.SHA');
assert.match(await context.inspect([sha, so]), /^通过/);

const badSets = [
  [],
  [so],
  [so, sha, new File([], 'A1PLUGIN.OFF')],
  [so, sha, new File([], 'PRECAP.OFF')],
  [new File([new Uint8Array(1037144)], so.name), sha],
  [so, new File([new Uint8Array(65)], sha.name)],
  [so, new File([], sha.name)],
];
for (const bad of badSets) {
  assert.doesNotMatch(await context.inspect(bad), /^通过/);
}

console.log('PASS: stock-4.00 state routing, V2.50 menu/C-key preview, Web Crypto valid + 7 negative cases');
