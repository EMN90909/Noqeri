const N = 1024;
const pixels = new Int32Array(N * N);
for (let y = 0; y < N; y++) {
    for (let x = 0; x < N; x++) {
        const r = (x + y * 3) % 256;
        const g = (x * 7 + y * 13) % 256;
        const b = (x + y) % 256;
        pixels[y * N + x] = (r * 65536) + (g * 256) + b;
    }
}
let cs = 0;
for (let i = 0; i < N * N; i++) cs += pixels[i];
console.log(cs);
