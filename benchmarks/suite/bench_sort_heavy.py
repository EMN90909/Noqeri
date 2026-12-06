import time
N = 8000
t0 = time.perf_counter()
arr = [0] * N
seed = 12345
for i in range(N):
    seed = (seed * 1103515245 + 12345) % 2147483648
    arr[i] = seed % 100000
for j in range(1, N):
    key = arr[j]
    k = j - 1
    while k >= 0 and arr[k] > key:
        arr[k + 1] = arr[k]
        k -= 1
    arr[k + 1] = key
cs = 0
for idx in range(N):
    if idx < N - 1 and arr[idx] > arr[idx + 1]:
        cs = -1
        break
    cs += arr[idx] * (idx + 1)
elapsed = time.perf_counter() - t0
print(f"Python\tsort_heavy\t{cs}\t{elapsed:.6f}")
