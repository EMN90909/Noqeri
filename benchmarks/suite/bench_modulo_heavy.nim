import std/[monotimes, times, strformat]

proc benchModulo(iterations: int64): int64 {.noinline.} =
  var sum: int64 = 0
  for i in 1'i64 .. iterations:
    sum += (i * 37 + 13) mod 997
  return sum

let t0 = getMonoTime()
let res = benchModulo(100000000'i64)
let elapsed = float64(inNanoseconds(getMonoTime() - t0)) / 1e9
echo fmt"Nim	modulo_heavy	{res}	{elapsed:.6f}"
