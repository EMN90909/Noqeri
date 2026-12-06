package main
import (
    "fmt"
    "time"
)
func benchModulo(iterations int64) int64 {
    var sum int64 = 0
    for i := int64(1); i <= iterations; i++ { sum += (i*37 + 13) % 997 }
    return sum
}
func main() {
    s := time.Now()
    res := benchModulo(100000000)
    fmt.Printf("Go\tmodulo_heavy\t%d\t%.6f\n", res, time.Since(s).Seconds())
}
