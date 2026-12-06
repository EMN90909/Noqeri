import std/[monotimes, times, strformat]

proc benchMatrix(): int64 {.noinline.} =
  var a = newSeq[int64](262144)
  var b = newSeq[int64](262144)
  var c = newSeq[int64](262144)
  for i in 0 ..< 512:
    for j in 0 ..< 512:
      a[i * 512 + j] = int64((i + j) mod 100)
      b[i * 512 + j] = int64((i * j + 1) mod 100)
  for i in 0 ..< 512:
    for k in 0 ..< 512:
      let r = a[i * 512 + k]
      for j in 0 ..< 512:
        c[i * 512 + j] += r * b[k * 512 + j]
  var total: int64 = 0
  for v in c: total += v
  return total

let t0 = getMonoTime()
let res = benchMatrix()
let elapsed = float64(inNanoseconds(getMonoTime() - t0)) / 1e9
echo fmt"Nim	matrix_heavy	{res}	{elapsed:.6f}"
