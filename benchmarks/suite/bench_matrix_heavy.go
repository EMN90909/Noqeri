package main
import (
    "fmt"
    "time"
)
func benchMatrix() int64 {
    a := make([]int64, 262144)
    b := make([]int64, 262144)
    c := make([]int64, 262144)
    for i := 0; i < 512; i++ {
        for j := 0; j < 512; j++ {
            a[i*512+j] = int64((i + j) % 100)
            b[i*512+j] = int64((i*j + 1) % 100)
        }
    }
    for i := 0; i < 512; i++ {
        for k := 0; k < 512; k++ {
            r := a[i*512+k]
            for j := 0; j < 512; j++ {
                c[i*512+j] += r * b[k*512+j]
            }
        }
    }
    var total int64 = 0
    for _, v := range c { total += v }
    return total
}
func main() {
    s := time.Now()
    res := benchMatrix()
    fmt.Printf("Go\tmatrix_heavy\t%d\t%.6f\n", res, time.Since(s).Seconds())
}
