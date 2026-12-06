import time
N = 512
t0 = time.perf_counter()
A = [[(i + j) % 100 for j in range(N)] for i in range(N)]
B = [[(i * j + 1) % 100 for j in range(N)] for i in range(N)]
C = [[0] * N for _ in range(N)]
for i in range(N):
    ai = A[i]
    ci = C[i]
    for k in range(N):
        r = ai[k]
        bk = B[k]
        for j in range(N):
            ci[j] += r * bk[j]
total = sum(sum(row) for row in C)
elapsed = time.perf_counter() - t0
print(f"Python\tmatrix_heavy\t{total}\t{elapsed:.6f}")
