package main
import (
    "fmt"
    "time"
)
func benchSort() int64 {
    var arr [8000]int64
    var seed int64 = 12345
    for i := 0; i < 8000; i++ {
        seed = (seed*1103515245 + 12345) % 2147483648
        arr[i] = seed % 100000
    }
    for j := 1; j < 8000; j++ {
        key := arr[j]
        k := j - 1
        for k >= 0 && arr[k] > key {
            arr[k+1] = arr[k]
            k--
        }
        arr[k+1] = key
    }
    var cs int64 = 0
    for idx := 0; idx < 8000; idx++ {
        if idx < 8000-1 && arr[idx] > arr[idx+1] { return -1 }
        cs += arr[idx] * int64(idx+1)
    }
    return cs
}
func main() {
    s := time.Now()
    res := benchSort()
    fmt.Printf("Go\tsort_heavy\t%d\t%.6f\n", res, time.Since(s).Seconds())
}
