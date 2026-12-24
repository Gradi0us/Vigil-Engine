const o = []; for (let i = 0; i < 20000; i++) o.push({ k: (i * 7919) % 10007, s: "x" + i }); o.sort((a, b) => a.k - b.k || (a.s < b.s ? -1 : 1));
console.log(o[0].s, o[19999].s, JSON.stringify(o.slice(5, 8)), 2n ** 200n, [1, 2, 3].includes(2), 0.1 + 0.2, 1e21, (1234.5678).toFixed(2), parseFloat("1e-7"));
console.log("việt nam".toUpperCase(), "a-b-c".replace(/-(\w)/g, (_, c) => c.toUpperCase()), /(?<n>\d+)/.exec("ab12").groups.n, [..."ệ😀"].length, new Date(0).toISOString(), Math.hypot(3, 4), Math.pow(2, .5), Math.fround(.1));
function* g() { let i = 0; while (i < 5) yield i++; } console.log([...g()].join()); class A { #x = 1; get x() { return this.#x; } } console.log(new A().x);
let s = 0; for (let i = 0; i < 2e6; i++) s = (s * 31 + i) | 0; console.log(s); try { null.x } catch (e) { console.log(e.message) } try { (function f() { f() })() } catch (e) { console.log(e.name) }
const f = new Float64Array([1.5, -2, 3e300]), u = new Uint8Array(f.buffer); console.log(u.join(), new DataView(f.buffer).getFloat32(4)); Promise.resolve(3).then(v => console.log("hua", v)); console.log([3, 1, 2].map(String).sort().reverse() + "");
