const N = 8388608;
const a = new Float64Array(N);
for (let i = 0; i < N; i++) a[i] = (i * 7 + 3) % 1000;
for (let i = 0; i < N; i++) a[i] = a[i] * 3 + 1;
let sum = 0;
for (let i = 0; i < N; i++) sum += a[i];
console.log(sum);
