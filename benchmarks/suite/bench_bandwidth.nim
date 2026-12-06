import std/[monotimes, times, strformat]

proc benchBandwidth(n: int): int64 {.noinline.} =
  var a = newSeq[int64](n)
  for i in 0 ..< n:
    a[i] = int64((i * 7 + 3) mod 1000)
  for i in 0 ..< n:
    a[i] = a[i] * 3 + 1
  var sum: int64 = 0
  for i in 0 ..< n:
    sum += a[i]
  return sum

let t0 = getMonoTime()
let res = benchBandwidth(8388608)
let elapsed = float64(inNanoseconds(getMonoTime() - t0)) / 1e9
echo fmt"Nim	bandwidth	{res}	{elapsed:.6f}"
