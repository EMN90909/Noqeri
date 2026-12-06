const N = 512;
const A = new Int32Array(N * N);
const B = new Int32Array(N * N);
const C = new Float64Array(N * N);
for (let i = 0; i < N; i++) {
    for (let j = 0; j < N; j++) {
        A[i * N + j] = (i + j) % 100;
        B[i * N + j] = (i * j + 1) % 100;
    }
}
for (let i = 0; i < N; i++) {
    for (let k = 0; k < N; k++) {
        const r = A[i * N + k];
        for (let j = 0; j < N; j++) C[i * N + j] += r * B[k * N + j];
    }
}
let total = 0;
for (let idx = 0; idx < N * N; idx++) total += C[idx];
console.log(total);
