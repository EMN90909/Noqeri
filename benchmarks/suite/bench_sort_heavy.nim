import std/[monotimes, times, strformat]

proc benchSort(): int64 {.noinline.} =
  var arr: array[8000, int64]
  var seed: int64 = 12345
  for i in 0 ..< 8000:
    seed = (seed * 1103515245 + 12345) mod 2147483648
    arr[i] = seed mod 100000
  for j in 1 ..< 8000:
    let key = arr[j]
    var k = j - 1
    while k >= 0 and arr[k] > key:
      arr[k + 1] = arr[k]
      dec k
    arr[k + 1] = key
  var cs: int64 = 0
  for idx in 0 ..< 8000:
    if idx < 8000 - 1 and arr[idx] > arr[idx + 1]: return -1
    cs += arr[idx] * int64(idx + 1)
  return cs

let t0 = getMonoTime()
let res = benchSort()
let elapsed = float64(inNanoseconds(getMonoTime() - t0)) / 1e9
echo fmt"Nim	sort_heavy	{res}	{elapsed:.6f}"
