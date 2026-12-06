package main
import (
    "fmt"
    "time"
)
func benchImage() int64 {
    pixels := make([]int64, 1048576)
    for y := 0; y < 1024; y++ {
        for x := 0; x < 1024; x++ {
            r := int64((x + y*3) % 256)
            g := int64((x*7 + y*13) % 256)
            b := int64((x + y) % 256)
            pixels[y*1024+x] = (r * 65536) + (g * 256) + b
        }
    }
    var cs int64 = 0
    for _, p := range pixels { cs += p }
    return cs
}
func main() {
    s := time.Now()
    res := benchImage()
    fmt.Printf("Go\timage_heavy\t%d\t%.6f\n", res, time.Since(s).Seconds())
}
