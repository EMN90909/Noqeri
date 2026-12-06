const N = 8000;
const arr = new Int32Array(N);
let seed = 12345n;
for (let i = 0; i < N; i++) {
    seed = (seed * 1103515245n + 12345n) % 2147483648n;
    arr[i] = Number(seed % 100000n);
}
for (let j = 1; j < N; j++) {
    const key = arr[j];
    let k = j - 1;
    while (k >= 0 && arr[k] > key) { arr[k + 1] = arr[k]; k--; }
    arr[k + 1] = key;
}
let cs = 0;
for (let idx = 0; idx < N; idx++) {
    if (idx < N - 1 && arr[idx] > arr[idx + 1]) { console.log(-1); process.exit(0); }
    cs += arr[idx] * (idx + 1);
}
console.log(cs);
