import time
t0 = time.perf_counter()
s = 0
for i in range(1, 100000000 + 1):
    s += (i * 37 + 13) % 997
elapsed = time.perf_counter() - t0
print(f"Python\tmodulo_heavy\t{s}\t{elapsed:.6f}")
