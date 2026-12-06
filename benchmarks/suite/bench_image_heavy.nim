import std/[monotimes, times, strformat]

proc benchImage(): int64 {.noinline.} =
  var pixels = newSeq[int64](1048576)
  for y in 0 ..< 1024:
    for x in 0 ..< 1024:
      let r = int64((x + y * 3) mod 256)
      let g = int64((x * 7 + y * 13) mod 256)
      let b = int64((x + y) mod 256)
      pixels[y * 1024 + x] = (r * 65536) + (g * 256) + b
  var cs: int64 = 0
  for p in pixels: cs += p
  return cs

let t0 = getMonoTime()
let res = benchImage()
let elapsed = float64(inNanoseconds(getMonoTime() - t0)) / 1e9
echo fmt"Nim	image_heavy	{res}	{elapsed:.6f}"
