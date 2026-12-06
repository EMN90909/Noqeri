import time
N = 1024
t0 = time.perf_counter()
pixels = [0] * (N * N)
for y in range(N):
    y3 = y * 3
    y13 = y * 13
    row = y * N
    for x in range(N):
        r = (x + y3) % 256
        g = (x * 7 + y13) % 256
        b = (x + y) % 256
        pixels[row + x] = (r * 65536) + (g * 256) + b
cs = sum(pixels)
elapsed = time.perf_counter() - t0
print(f"Python\timage_heavy\t{cs}\t{elapsed:.6f}")
