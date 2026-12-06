import array, time
N = 8388608
t0 = time.perf_counter()
a = array.array('q', ((i * 7 + 3) % 1000 for i in range(N)))
for i in range(N):
    a[i] = a[i] * 3 + 1
s = sum(a)
elapsed = time.perf_counter() - t0
print(f"Python\tbandwidth\t{s}\t{elapsed:.6f}")
