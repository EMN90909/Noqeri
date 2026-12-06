import std/[monotimes, times, strformat]

proc benchMatrix(): int64 {.noinline.} =
  var a = newSeq[int64](65536)
  var b = newSeq[int64](65536)
  var c = newSeq[int64](65536)
  for i in 0 ..< 256:
    for j in 0 ..< 256:
      a[i * 256 + j] = int64((i + j) mod 100)
      b[i * 256 + j] = int64((i * j + 1) mod 100)
  for i in 0 ..< 256:
    for k in 0 ..< 256:
      let r = a[i * 256 + k]
      for j in 0 ..< 256:
        c[i * 256 + j] += r * b[k * 256 + j]
  var total: int64 = 0
  for v in c: total += v
  return total

let t0 = getMonoTime()
let res = benchMatrix()
let elapsed = float64(inNanoseconds(getMonoTime() - t0)) / 1e9
echo fmt"Nim	matrix	{res}	{elapsed:.6f}"
