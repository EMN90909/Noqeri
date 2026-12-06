package main
import (
    "fmt"
    "time"
)
func benchBandwidth(n int) int64 {
    a := make([]int64, n)
    for i := 0; i < n; i++ {
        a[i] = int64((i*7 + 3) % 1000)
    }
    for i := 0; i < n; i++ {
        a[i] = a[i]*3 + 1
    }
    var sum int64 = 0
    for i := 0; i < n; i++ {
        sum += a[i]
    }
    return sum
}
func main() {
    s := time.Now()
    res := benchBandwidth(8388608)
    elapsed := time.Since(s).Seconds()
    fmt.Printf("Go\tbandwidth\t%d\t%.6f\n", res, elapsed)
}
